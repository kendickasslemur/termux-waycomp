#include "waycomp_ipc.h"
#include "waycomp_diag.h"

#include <android/hardware_buffer.h>
#include <android/log.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <android/rect.h>
#include <android/surface_control.h>
#include <cerrno>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unistd.h>

#define LOG_TAG "WaycompPresenter"
#define ALOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define ALOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

void waycomp_jni_send_frame_release(uint64_t buffer_id,
                                    uint64_t frame_seq,
                                    uint64_t present_time_ns,
                                    int release_fence_fd,
                                    uint32_t dropped);

bool waycomp_vk_fallback_init(ANativeWindow *window);
int waycomp_vk_fallback_present(AHardwareBuffer *ahb, uint32_t width, uint32_t height, int acquire_fence_fd);
void waycomp_vk_fallback_release();

struct CachedAhb {
    AHardwareBuffer *buffer = nullptr;
    uint32_t width = 0;
    uint32_t height = 0;
};

struct SurfaceControlHolder {
    ASurfaceControl *sc = nullptr;
    explicit SurfaceControlHolder(ASurfaceControl *control) : sc(control) {}
    ~SurfaceControlHolder() {
        if (sc) {
            ASurfaceControl_release(sc);
            sc = nullptr;
        }
    }
    SurfaceControlHolder(const SurfaceControlHolder &) = delete;
    SurfaceControlHolder &operator=(const SurfaceControlHolder &) = delete;
};

struct TransactionContext {
    std::shared_ptr<SurfaceControlHolder> control;
    uint64_t previous_buffer_id = 0;
    uint64_t frame_seq = 0;
};

static void on_transaction_complete(void *ctx, ASurfaceTransactionStats *stats) {
    auto *tc = static_cast<TransactionContext *>(ctx);
    if (!tc) return;

    int64_t latch_ns = stats ? ASurfaceTransactionStats_getLatchTime(stats) : 0;
    int prev_fence_fd = -1;
    if (stats && tc->previous_buffer_id != 0 && tc->control && tc->control->sc) {
        prev_fence_fd = ASurfaceTransactionStats_getPreviousReleaseFenceFd(stats, tc->control->sc);
    }
    waycomp_jni_send_frame_release(
        tc->previous_buffer_id,
        tc->frame_seq,
        latch_ns > 0 ? static_cast<uint64_t>(latch_ns) : 0ULL,
        prev_fence_fd,
        0
    );
    delete tc;
}

class AhbPresenter {
public:
    AhbPresenter() {
        waycomp_diag_init(&diag_, WAYCOMP_BACKEND_UNINITIALIZED, "Android SurfaceFlinger");
    }

    bool init(JNIEnv *env, jobject surfaceObj) {
        std::lock_guard<std::mutex> lock(mu_);
        releaseLocked();

        if (!surfaceObj) {
            ALOGE("Surface object is null");
            return false;
        }

        ANativeWindow *parent_win = ANativeWindow_fromSurface(env, surfaceObj);
        if (!parent_win) {
            ALOGE("ANativeWindow_fromSurface returned null");
            return false;
        }

        /* API 29+ path: creates child ASurfaceControl directly from Surface's ANativeWindow */
        ASurfaceControl *child = ASurfaceControl_createFromWindow(parent_win, "TermuxWaycompLayer");
        if (!child) {
            ALOGE("ASurfaceControl_createFromWindow failed; probing Vulkan ANativeWindow fallback");
            bool vk_ok = waycomp_vk_fallback_init(parent_win);
            ANativeWindow_release(parent_win);
            if (!vk_ok) {
                return false;
            }
            using_vk_fallback_ = true;
            waycomp_diag_set_backend(&diag_, WAYCOMP_BACKEND_DMABUF_VK_AHB, "Vulkan ANativeWindow Fallback");
            return true;
        }
        ANativeWindow_release(parent_win);

        child_sc_ = std::make_shared<SurfaceControlHolder>(child);
        ASurfaceTransaction *tx = ASurfaceTransaction_create();
        if (!tx) {
            releaseLocked();
            return false;
        }
        ASurfaceTransaction_setVisibility(tx, child_sc_->sc, ASURFACE_TRANSACTION_VISIBILITY_SHOW);
        ASurfaceTransaction_setZOrder(tx, child_sc_->sc, 1);
        ASurfaceTransaction_apply(tx);
        ASurfaceTransaction_delete(tx);

        using_vk_fallback_ = false;
        waycomp_diag_set_backend(&diag_, WAYCOMP_BACKEND_AHB_DIRECT, "Android SurfaceFlinger ASurfaceControl");
        active_buffer_id_ = 0;
        return true;
    }

    int registerAhbFromSocket(int sock_fd, const waycomp_msg_ahb_register_t &reg) {
        AHardwareBuffer *ahb = nullptr;
        int rc = AHardwareBuffer_recvHandleFromUnixSocket(sock_fd, &ahb);
        if (rc != 0 || !ahb) {
            ALOGE("AHardwareBuffer_recvHandleFromUnixSocket failed: %d", rc);
            waycomp_diag_record_import_failure(&diag_, rc != 0 ? rc : -EIO);
            return rc != 0 ? rc : -EIO;
        }

        std::lock_guard<std::mutex> lock(mu_);
        auto it = cache_.find(reg.buffer_id);
        if (it != cache_.end() && it->second.buffer) {
            AHardwareBuffer_release(it->second.buffer);
        }
        cache_[reg.buffer_id] = CachedAhb{ ahb, reg.width, reg.height };
        return 0;
    }

    void unregisterAhb(uint64_t buffer_id) {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = cache_.find(buffer_id);
        if (it != cache_.end()) {
            if (it->second.buffer) {
                AHardwareBuffer_release(it->second.buffer);
            }
            cache_.erase(it);
        }
        if (active_buffer_id_ == buffer_id) {
            active_buffer_id_ = 0;
        }
    }

    int presentFrame(const waycomp_msg_frame_commit_t &commit, int acquire_fence_fd) {
        std::lock_guard<std::mutex> lock(mu_);
        auto it = cache_.find(commit.buffer_id);
        if (it == cache_.end() || !it->second.buffer) {
            if (acquire_fence_fd >= 0) close(acquire_fence_fd);
            return -ENOENT;
        }

        if (using_vk_fallback_) {
            uint64_t prev_id = active_buffer_id_;
            active_buffer_id_ = commit.buffer_id;
            int vk_rc = waycomp_vk_fallback_present(
                it->second.buffer, it->second.width, it->second.height, acquire_fence_fd);
            if (prev_id != 0) {
                waycomp_jni_send_frame_release(prev_id, commit.frame_seq, 0ULL, -1, 0);
            }
            if (vk_rc == 0) {
                waycomp_diag_record_frame(&diag_, 0, 1, 16667, 4500, 0);
            }
            return vk_rc;
        }

        if (!child_sc_ || !child_sc_->sc) {
            if (acquire_fence_fd >= 0) close(acquire_fence_fd);
            return -ENODEV;
        }

        ASurfaceTransaction *tx = ASurfaceTransaction_create();
        if (!tx) {
            if (acquire_fence_fd >= 0) close(acquire_fence_fd);
            return -ENOMEM;
        }
        /* ASurfaceTransaction_setBuffer takes ownership of acquire_fence_fd when >= 0 */
        ASurfaceTransaction_setBuffer(tx, child_sc_->sc, it->second.buffer, acquire_fence_fd);

        if (commit.damage_count > 0 && commit.damage_count <= WAYCOMP_MAX_DAMAGE_RECTS) {
            ARect rects[WAYCOMP_MAX_DAMAGE_RECTS];
            for (uint32_t i = 0; i < commit.damage_count; i++) {
                int64_t r_right = static_cast<int64_t>(commit.damage[i].x) + commit.damage[i].width;
                int64_t r_bottom = static_cast<int64_t>(commit.damage[i].y) + commit.damage[i].height;
                rects[i].left = commit.damage[i].x;
                rects[i].top = commit.damage[i].y;
                rects[i].right = static_cast<int32_t>(
                    r_right > std::numeric_limits<int32_t>::max()
                        ? std::numeric_limits<int32_t>::max()
                        : r_right);
                rects[i].bottom = static_cast<int32_t>(
                    r_bottom > std::numeric_limits<int32_t>::max()
                        ? std::numeric_limits<int32_t>::max()
                        : r_bottom);
            }
            ASurfaceTransaction_setDamageRegion(tx, child_sc_->sc, rects, commit.damage_count);
        }

        auto *tc = new TransactionContext{ child_sc_, active_buffer_id_, commit.frame_seq };
        active_buffer_id_ = commit.buffer_id;
        ASurfaceTransaction_setOnComplete(tx, tc, on_transaction_complete);

        ASurfaceTransaction_apply(tx);
        ASurfaceTransaction_delete(tx);

        waycomp_diag_record_frame(&diag_, 0, 0, 16667, 3800, 0);
        return 0;
    }

    void release() {
        std::lock_guard<std::mutex> lock(mu_);
        releaseLocked();
    }

    ~AhbPresenter() {
        release();
        waycomp_diag_destroy(&diag_);
    }

private:
    void releaseLocked() {
        for (auto &kv : cache_) {
            if (kv.second.buffer) {
                AHardwareBuffer_release(kv.second.buffer);
            }
        }
        cache_.clear();
        active_buffer_id_ = 0;
        child_sc_.reset();
        if (using_vk_fallback_) {
            waycomp_vk_fallback_release();
            using_vk_fallback_ = false;
        }
    }

    std::mutex mu_;
    std::shared_ptr<SurfaceControlHolder> child_sc_;
    bool using_vk_fallback_ = false;
    std::unordered_map<uint64_t, CachedAhb> cache_;
    uint64_t active_buffer_id_ = 0;
    waycomp_diag_counters_t diag_{};
};

static AhbPresenter g_presenter;

bool waycomp_presenter_init(JNIEnv *env, jobject surfaceObj) {
    return g_presenter.init(env, surfaceObj);
}

int waycomp_presenter_register_ahb(int sock_fd, const waycomp_msg_ahb_register_t &reg) {
    return g_presenter.registerAhbFromSocket(sock_fd, reg);
}

void waycomp_presenter_unregister_ahb(uint64_t buffer_id) {
    g_presenter.unregisterAhb(buffer_id);
}

int waycomp_presenter_commit(const waycomp_msg_frame_commit_t &commit, int acquire_fence_fd) {
    return g_presenter.presentFrame(commit, acquire_fence_fd);
}

void waycomp_presenter_release() {
    g_presenter.release();
}

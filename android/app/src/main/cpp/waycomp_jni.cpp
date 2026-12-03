#include "waycomp_ipc.h"

#include <jni.h>
#include <cstring>
#include <mutex>
#include <sys/socket.h>
#include <unistd.h>

bool waycomp_presenter_init(JNIEnv *env, jobject surfaceObj);
int waycomp_presenter_register_ahb(int sock_fd, const waycomp_msg_ahb_register_t &reg);
void waycomp_presenter_unregister_ahb(uint64_t buffer_id);
int waycomp_presenter_commit(const waycomp_msg_frame_commit_t &commit, int acquire_fence_fd);
void waycomp_presenter_release();

static std::mutex g_ipc_mu;
static int g_client_fd = -1;
static uint64_t g_seq = 1;
static waycomp_msg_output_config_t g_last_output_cfg{};
static bool g_has_output_cfg = false;

static std::mutex g_activity_mu;
static JavaVM *g_jvm = nullptr;
static jobject g_activity_ref = nullptr;
static jmethodID g_write_clip_mid = nullptr;

static void dispatch_clipboard_to_android(const char *utf8, size_t len) {
    if (!utf8 || len == 0) return;
    JavaVM *vm = nullptr;
    jobject act_local = nullptr;
    jmethodID mid = nullptr;
    JNIEnv *env = nullptr;
    bool attached = false;

    {
        std::lock_guard<std::mutex> lock(g_activity_mu);
        vm = g_jvm;
        if (!vm || !g_activity_ref || !g_write_clip_mid) return;
    }

    jint get_rc = vm->GetEnv(reinterpret_cast<void **>(&env), JNI_VERSION_1_6);
    if (get_rc == JNI_EDETACHED) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) {
            return;
        }
        attached = true;
    } else if (get_rc != JNI_OK) {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(g_activity_mu);
        if (g_activity_ref && g_write_clip_mid) {
            act_local = env->NewLocalRef(g_activity_ref);
            mid = g_write_clip_mid;
        }
    }
    if (act_local && mid) {
        jsize jlen = static_cast<jsize>(len);
        jbyteArray jbytes = env->NewByteArray(jlen);
        if (jbytes) {
            env->SetByteArrayRegion(jbytes, 0, jlen, reinterpret_cast<const jbyte *>(utf8));
            env->CallVoidMethod(act_local, mid, jbytes);
            env->DeleteLocalRef(jbytes);
        }
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
        }
    }
    if (act_local) env->DeleteLocalRef(act_local);
    if (attached) vm->DetachCurrentThread();
}

static void send_ipc_packet(waycomp_msg_type_t type,
                            const void *payload,
                            uint32_t size,
                            const int *fds = nullptr,
                            size_t fd_count = 0) {
    std::lock_guard<std::mutex> lock(g_ipc_mu);
    if (g_client_fd < 0) return;
    waycomp_ipc_header_t hdr{};
    hdr.magic = WAYCOMP_IPC_MAGIC;
    hdr.version = WAYCOMP_IPC_VERSION;
    hdr.type = static_cast<uint16_t>(type);
    hdr.payload_size = size;
    hdr.fd_count = static_cast<uint32_t>(fd_count);
    hdr.seq = g_seq++;
    waycomp_ipc_send_msg(g_client_fd, &hdr, payload, fds, fd_count);
}

void waycomp_jni_send_frame_release(uint64_t buffer_id,
                                    uint64_t frame_seq,
                                    uint64_t present_time_ns,
                                    int release_fence_fd,
                                    uint32_t dropped) {
    waycomp_msg_frame_release_t rel{};
    rel.buffer_id = buffer_id;
    rel.frame_seq = frame_seq;
    rel.present_time_ns = present_time_ns;
    rel.has_release_fence = (release_fence_fd >= 0) ? 1u : 0u;
    rel.dropped = dropped;
    send_ipc_packet(
        WAYCOMP_MSG_FRAME_RELEASE,
        &rel,
        sizeof(rel),
        (release_fence_fd >= 0) ? &release_fence_fd : nullptr,
        (release_fence_fd >= 0) ? 1u : 0u
    );
    if (release_fence_fd >= 0) close(release_fence_fd);
}

extern "C" {

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void * /*reserved*/) {
    std::lock_guard<std::mutex> lock(g_activity_mu);
    g_jvm = vm;
    return JNI_VERSION_1_6;
}

JNIEXPORT void JNICALL
Java_com_termux_waycomp_MainActivity_nativeRegisterActivity(
        JNIEnv *env, jobject thiz) {
    std::lock_guard<std::mutex> lock(g_activity_mu);
    if (g_activity_ref) {
        env->DeleteGlobalRef(g_activity_ref);
        g_activity_ref = nullptr;
    }
    g_activity_ref = env->NewGlobalRef(thiz);
    jclass cls = env->GetObjectClass(thiz);
    if (cls) {
        g_write_clip_mid = env->GetMethodID(
            cls, "writeClipboardTextFromNative", "([B)V");
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            g_write_clip_mid = nullptr;
        }
        env->DeleteLocalRef(cls);
    }
}

JNIEXPORT void JNICALL
Java_com_termux_waycomp_MainActivity_nativeUnregisterActivity(
        JNIEnv *env, jobject /*thiz*/) {
    std::lock_guard<std::mutex> lock(g_activity_mu);
    if (g_activity_ref) {
        env->DeleteGlobalRef(g_activity_ref);
        g_activity_ref = nullptr;
    }
    g_write_clip_mid = nullptr;
}

JNIEXPORT jboolean JNICALL
Java_com_termux_waycomp_WaycompSurfaceView_nativeInitSurfaceControl(
        JNIEnv *env, jobject /*thiz*/, jobject surface) {
    return waycomp_presenter_init(env, surface) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_termux_waycomp_WaycompSurfaceView_nativeDestroySurfaceControl(
        JNIEnv * /*env*/, jobject /*thiz*/) {
    waycomp_presenter_release();
}

JNIEXPORT void JNICALL
Java_com_termux_waycomp_WaycompSurfaceView_nativeSendOutputConfig(
        JNIEnv * /*env*/, jobject /*thiz*/,
        jint widthPx, jint heightPx, jint physWmm, jint physHmm,
        jint refreshMhz, jint scale120, jint transform) {
    waycomp_msg_output_config_t cfg{};
    cfg.width_px = static_cast<uint32_t>(widthPx > 0 ? widthPx : 0);
    cfg.height_px = static_cast<uint32_t>(heightPx > 0 ? heightPx : 0);
    cfg.physical_width_mm = static_cast<uint32_t>(physWmm > 0 ? physWmm : 0);
    cfg.physical_height_mm = static_cast<uint32_t>(physHmm > 0 ? physHmm : 0);
    cfg.refresh_mhz = static_cast<uint32_t>(refreshMhz > 0 ? refreshMhz : 60000);
    cfg.scale_120 = static_cast<uint32_t>(scale120 > 0 ? scale120 : 120);
    cfg.transform = static_cast<uint32_t>(transform);
    {
        std::lock_guard<std::mutex> lock(g_ipc_mu);
        g_last_output_cfg = cfg;
        g_has_output_cfg = (cfg.width_px > 0 && cfg.height_px > 0);
    }
    send_ipc_packet(WAYCOMP_MSG_OUTPUT_CONFIG, &cfg, sizeof(cfg));
}

JNIEXPORT void JNICALL
Java_com_termux_waycomp_WaycompSurfaceView_nativeSendTouchEvent(
        JNIEnv * /*env*/, jobject /*thiz*/,
        jint timeMs, jint op, jint slotId, jdouble x, jdouble y, jfloat pressure) {
    waycomp_msg_input_touch_t ev{};
    ev.time_ms = static_cast<uint32_t>(timeMs);
    ev.op = static_cast<uint32_t>(op);
    ev.slot_id = slotId;
    ev.x = x;
    ev.y = y;
    ev.pressure = pressure;
    send_ipc_packet(WAYCOMP_MSG_INPUT_TOUCH, &ev, sizeof(ev));
}

JNIEXPORT void JNICALL
Java_com_termux_waycomp_WaycompSurfaceView_nativeSendPointerEvent(
        JNIEnv * /*env*/, jobject /*thiz*/,
        jint timeMs, jint op, jdouble xOrDx, jdouble yOrDy, jint buttonOrAxis, jint state) {
    waycomp_msg_input_pointer_t ev{};
    ev.time_ms = static_cast<uint32_t>(timeMs);
    ev.op = static_cast<uint32_t>(op);
    ev.x_or_dx = xOrDx;
    ev.y_or_dy = yOrDy;
    ev.button_or_axis = static_cast<uint32_t>(buttonOrAxis);
    ev.state = static_cast<uint32_t>(state);
    send_ipc_packet(WAYCOMP_MSG_INPUT_POINTER, &ev, sizeof(ev));
}

JNIEXPORT void JNICALL
Java_com_termux_waycomp_WaycompSurfaceView_nativeSendKeyEvent(
        JNIEnv * /*env*/, jobject /*thiz*/,
        jint timeMs, jint evdevKeycode, jint state, jint modifiers) {
    waycomp_msg_input_key_t ev{};
    ev.time_ms = static_cast<uint32_t>(timeMs);
    ev.evdev_keycode = static_cast<uint32_t>(evdevKeycode);
    ev.state = static_cast<uint32_t>(state);
    ev.modifiers = static_cast<uint32_t>(modifiers);
    send_ipc_packet(WAYCOMP_MSG_INPUT_KEY, &ev, sizeof(ev));
}

JNIEXPORT void JNICALL
Java_com_termux_waycomp_WaycompSurfaceView_nativeSendVsyncTick(
        JNIEnv * /*env*/, jobject /*thiz*/,
        jlong vsyncTimeNs, jlong periodNs, jlong frameSeq) {
    waycomp_msg_vsync_tick_t tick{};
    tick.vsync_time_ns = static_cast<uint64_t>(vsyncTimeNs);
    tick.period_ns = static_cast<uint64_t>(periodNs);
    tick.frame_seq = static_cast<uint64_t>(frameSeq);
    send_ipc_packet(WAYCOMP_MSG_VSYNC_TICK, &tick, sizeof(tick));
}

JNIEXPORT void JNICALL
Java_com_termux_waycomp_MainActivity_nativeSendClipboardText(
        JNIEnv *env, jobject /*thiz*/, jstring text) {
    if (!text) return;
    const char *utf = env->GetStringUTFChars(text, nullptr);
    if (!utf) return;
    size_t len = std::strlen(utf);
    if (len > WAYCOMP_MAX_PAYLOAD_BYTES) {
        len = WAYCOMP_MAX_PAYLOAD_BYTES;
    }
    send_ipc_packet(WAYCOMP_MSG_CLIPBOARD_SET, utf, static_cast<uint32_t>(len));
    env->ReleaseStringUTFChars(text, utf);
}

JNIEXPORT void JNICALL
Java_com_termux_waycomp_WaycompService_nativeCloseActiveIpc(
        JNIEnv * /*env*/, jobject /*thiz*/) {
    std::lock_guard<std::mutex> lock(g_ipc_mu);
    if (g_client_fd >= 0) {
        /* Wake up reader thread via shutdown(); reader thread owns close(sockFd). */
        shutdown(g_client_fd, SHUT_RDWR);
        g_client_fd = -1;
    }
}

JNIEXPORT void JNICALL
Java_com_termux_waycomp_WaycompService_nativeAttachIpcFd(
        JNIEnv * /*env*/, jobject /*thiz*/, jint sockFd) {
    if (sockFd < 0) return;

    waycomp_msg_output_config_t initial_cfg{};
    bool send_initial_cfg = false;
    {
        std::lock_guard<std::mutex> lock(g_ipc_mu);
        if (g_client_fd >= 0 && g_client_fd != sockFd) {
            /* Signal prior reader thread to exit without racing close() during recvmsg */
            shutdown(g_client_fd, SHUT_RDWR);
        }
        g_client_fd = sockFd;
        if (g_has_output_cfg) {
            initial_cfg = g_last_output_cfg;
            send_initial_cfg = true;
        }
    }
    if (send_initial_cfg) {
        send_ipc_packet(WAYCOMP_MSG_OUTPUT_CONFIG, &initial_cfg, sizeof(initial_cfg));
    }

    waycomp_ipc_header_t hdr{};
    uint8_t payload[WAYCOMP_MAX_PAYLOAD_BYTES];
    int fds[WAYCOMP_MAX_FDS_PER_MSG];
    size_t fd_count = 0;

    /*
     * Wire sequence for AHB registration:
     * 1) Sender writes WAYCOMP_MSG_AHB_REGISTER header+payload (0 SCM_RIGHTS FDs)
     * 2) Sender immediately calls AHardwareBuffer_sendHandleToUnixSocket() under send_lock
     * 3) Receiver reads (1) then immediately calls AHardwareBuffer_recvHandleFromUnixSocket()
     */
    while (waycomp_ipc_recv_msg(sockFd, &hdr, payload, sizeof(payload),
                                fds, WAYCOMP_MAX_FDS_PER_MSG, &fd_count) == 0) {
        if (hdr.type == WAYCOMP_MSG_AHB_REGISTER &&
            hdr.payload_size == sizeof(waycomp_msg_ahb_register_t)) {
            waycomp_msg_ahb_register_t reg{};
            std::memcpy(&reg, payload, sizeof(reg));
            waycomp_presenter_register_ahb(sockFd, reg);
            for (size_t i = 0; i < fd_count; i++) close(fds[i]);
        } else if (hdr.type == WAYCOMP_MSG_AHB_UNREGISTER &&
                   hdr.payload_size == sizeof(uint64_t)) {
            uint64_t buf_id = 0;
            std::memcpy(&buf_id, payload, sizeof(buf_id));
            waycomp_presenter_unregister_ahb(buf_id);
            for (size_t i = 0; i < fd_count; i++) close(fds[i]);
        } else if (hdr.type == WAYCOMP_MSG_FRAME_COMMIT &&
                   hdr.payload_size == sizeof(waycomp_msg_frame_commit_t)) {
            waycomp_msg_frame_commit_t commit{};
            std::memcpy(&commit, payload, sizeof(commit));
            int fence_fd = (fd_count > 0) ? fds[0] : -1;
            waycomp_presenter_commit(commit, fence_fd);
            for (size_t i = 1; i < fd_count; i++) close(fds[i]);
        } else if (hdr.type == WAYCOMP_MSG_CLIPBOARD_SET &&
                   hdr.payload_size > 0 && hdr.payload_size <= WAYCOMP_MAX_PAYLOAD_BYTES) {
            dispatch_clipboard_to_android(
                reinterpret_cast<const char *>(payload), hdr.payload_size);
            for (size_t i = 0; i < fd_count; i++) close(fds[i]);
        } else if (hdr.type == WAYCOMP_MSG_HELLO) {
            for (size_t i = 0; i < fd_count; i++) close(fds[i]);
            waycomp_msg_output_config_t cfg_copy{};
            bool has_cfg = false;
            {
                std::lock_guard<std::mutex> lock(g_ipc_mu);
                if (g_has_output_cfg) {
                    cfg_copy = g_last_output_cfg;
                    has_cfg = true;
                }
            }
            if (has_cfg) {
                send_ipc_packet(WAYCOMP_MSG_OUTPUT_CONFIG, &cfg_copy, sizeof(cfg_copy));
            }
        } else {
            for (size_t i = 0; i < fd_count; i++) close(fds[i]);
        }
    }

    {
        std::lock_guard<std::mutex> lock(g_ipc_mu);
        if (g_client_fd == sockFd) {
            g_client_fd = -1;
        }
    }
    close(sockFd);
}

} /* extern "C" */

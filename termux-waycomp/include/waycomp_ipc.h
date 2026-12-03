#ifndef WAYCOMP_IPC_H
#define WAYCOMP_IPC_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WAYCOMP_IPC_MAGIC 0x57434D50u /* "WCMP" */
#define WAYCOMP_IPC_VERSION 1u
#define WAYCOMP_MAX_FDS_PER_MSG 4
#define WAYCOMP_MAX_DAMAGE_RECTS 16
#define WAYCOMP_MAX_PAYLOAD_BYTES 65536

typedef enum waycomp_msg_type {
    WAYCOMP_MSG_HELLO          = 1,
    WAYCOMP_MSG_OUTPUT_CONFIG  = 2,
    WAYCOMP_MSG_AHB_REGISTER   = 3, /* attaches 1 AHardwareBuffer FD via SCM_RIGHTS */
    WAYCOMP_MSG_AHB_UNREGISTER = 4,
    WAYCOMP_MSG_FRAME_COMMIT   = 5, /* attaches 0 or 1 acquire sync_fence FD */
    WAYCOMP_MSG_FRAME_RELEASE  = 6, /* attaches 0 or 1 release sync_fence FD */
    WAYCOMP_MSG_VSYNC_TICK     = 7,
    WAYCOMP_MSG_INPUT_KEY      = 8,
    WAYCOMP_MSG_INPUT_POINTER  = 9,
    WAYCOMP_MSG_INPUT_TOUCH    = 10,
    WAYCOMP_MSG_CLIPBOARD_SET  = 11,
    WAYCOMP_MSG_STATS_QUERY    = 12,
    WAYCOMP_MSG_STATS_REPLY    = 13,
    WAYCOMP_MSG_ERROR          = 14
} waycomp_msg_type_t;

typedef struct __attribute__((packed)) waycomp_ipc_header {
    uint32_t magic;
    uint16_t version;
    uint16_t type;
    uint32_t payload_size;
    uint32_t fd_count;
    uint64_t seq;
} waycomp_ipc_header_t;

typedef struct __attribute__((packed)) waycomp_rect {
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
} waycomp_rect_t;

typedef struct __attribute__((packed)) waycomp_msg_output_config {
    uint32_t width_px;
    uint32_t height_px;
    uint32_t physical_width_mm;
    uint32_t physical_height_mm;
    uint32_t refresh_mhz;
    uint32_t scale_120;   /* fractional scale * 120 (e.g. 240 = 2.0x) */
    uint32_t transform;   /* WL_OUTPUT_TRANSFORM_* */
} waycomp_msg_output_config_t;

typedef struct __attribute__((packed)) waycomp_msg_ahb_register {
    uint64_t buffer_id;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    uint32_t ahb_format;
    uint32_t drm_fourcc;
    uint64_t usage_flags;
} waycomp_msg_ahb_register_t;

typedef struct __attribute__((packed)) waycomp_msg_frame_commit {
    uint64_t buffer_id;
    uint64_t frame_seq;
    uint64_t commit_time_ns;
    uint32_t has_acquire_fence;
    uint32_t damage_count;
    waycomp_rect_t damage[WAYCOMP_MAX_DAMAGE_RECTS];
} waycomp_msg_frame_commit_t;

typedef struct __attribute__((packed)) waycomp_msg_frame_release {
    uint64_t buffer_id;
    uint64_t frame_seq;
    uint64_t present_time_ns;
    uint32_t has_release_fence;
    uint32_t dropped;
} waycomp_msg_frame_release_t;

typedef struct __attribute__((packed)) waycomp_msg_vsync_tick {
    uint64_t vsync_time_ns;
    uint64_t period_ns;
    uint64_t frame_seq;
} waycomp_msg_vsync_tick_t;

typedef struct __attribute__((packed)) waycomp_msg_input_key {
    uint32_t time_ms;
    uint32_t evdev_keycode;
    uint32_t state; /* 0 = released, 1 = pressed */
    uint32_t modifiers;
} waycomp_msg_input_key_t;

typedef enum waycomp_pointer_op {
    WAYCOMP_PTR_MOTION   = 1,
    WAYCOMP_PTR_RELATIVE = 2,
    WAYCOMP_PTR_BUTTON   = 3,
    WAYCOMP_PTR_AXIS     = 4
} waycomp_pointer_op_t;

typedef struct __attribute__((packed)) waycomp_msg_input_pointer {
    uint32_t time_ms;
    uint32_t op;
    double x_or_dx;
    double y_or_dy;
    uint32_t button_or_axis;
    uint32_t state;
} waycomp_msg_input_pointer_t;

typedef enum waycomp_touch_op {
    WAYCOMP_TOUCH_DOWN   = 1,
    WAYCOMP_TOUCH_UP     = 2,
    WAYCOMP_TOUCH_MOTION = 3,
    WAYCOMP_TOUCH_FRAME  = 4,
    WAYCOMP_TOUCH_CANCEL = 5
} waycomp_touch_op_t;

typedef struct __attribute__((packed)) waycomp_msg_input_touch {
    uint32_t time_ms;
    uint32_t op;
    int32_t slot_id;
    double x;
    double y;
    float pressure;
} waycomp_msg_input_touch_t;

int waycomp_ipc_send_msg(int sock_fd,
                         const waycomp_ipc_header_t *hdr,
                         const void *payload,
                         const int *fds,
                         size_t fd_count);

int waycomp_ipc_recv_msg(int sock_fd,
                         waycomp_ipc_header_t *out_hdr,
                         void *out_payload,
                         size_t max_payload,
                         int *out_fds,
                         size_t max_fds,
                         size_t *out_fd_count);

int waycomp_ipc_validate_header(const waycomp_ipc_header_t *hdr);

#ifdef __cplusplus
}
#endif

#endif /* WAYCOMP_IPC_H */

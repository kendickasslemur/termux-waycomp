#define _GNU_SOURCE
#include "waycomp_ipc.h"

#include <errno.h>
#include <stdbool.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

int waycomp_ipc_validate_header(const waycomp_ipc_header_t *hdr) {
    if (!hdr) return -EINVAL;
    if (hdr->magic != WAYCOMP_IPC_MAGIC) return -EPROTO;
    if (hdr->version != WAYCOMP_IPC_VERSION) return -EPROTONOSUPPORT;
    if (hdr->payload_size > WAYCOMP_MAX_PAYLOAD_BYTES) return -EMSGSIZE;
    if (hdr->fd_count > WAYCOMP_MAX_FDS_PER_MSG) return -EMSGSIZE;
    return 0;
}

static void close_fd_array(const int *fds, size_t count) {
    if (!fds) return;
    for (size_t i = 0; i < count; i++) {
        if (fds[i] >= 0) close(fds[i]);
    }
}

static int send_exact(int sock_fd, const void *buf, size_t len, const int *fds, size_t fd_count) {
    const uint8_t *p = (const uint8_t *)buf;
    size_t sent = 0;
    bool sent_fds = false;

    while (sent < len) {
        struct iovec iov = {
            .iov_base = (void *)(p + sent),
            .iov_len = len - sent
        };
        struct msghdr msg;
        memset(&msg, 0, sizeof(msg));
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;

        uint8_t cbuf[CMSG_SPACE(sizeof(int) * WAYCOMP_MAX_FDS_PER_MSG)];
        if (!sent_fds && fds && fd_count > 0) {
            if (fd_count > WAYCOMP_MAX_FDS_PER_MSG) return -EMSGSIZE;
            for (size_t i = 0; i < fd_count; i++) {
                if (fds[i] < 0) return -EBADF;
            }
            memset(cbuf, 0, sizeof(cbuf));
            msg.msg_control = cbuf;
            msg.msg_controllen = CMSG_SPACE(sizeof(int) * fd_count);
            struct cmsghdr *cmsg = CMSG_FIRSTHDR(&msg);
            cmsg->cmsg_level = SOL_SOCKET;
            cmsg->cmsg_type = SCM_RIGHTS;
            cmsg->cmsg_len = CMSG_LEN(sizeof(int) * fd_count);
            memcpy(CMSG_DATA(cmsg), fds, sizeof(int) * fd_count);
        }

        ssize_t n = sendmsg(sock_fd, &msg, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -errno;
        }
        if (n == 0) return -EPIPE;
        sent += (size_t)n;
        sent_fds = true;
    }
    return 0;
}

int waycomp_ipc_send_msg(int sock_fd,
                         const waycomp_ipc_header_t *hdr,
                         const void *payload,
                         const int *fds,
                         size_t fd_count) {
    if (sock_fd < 0 || !hdr) return -EINVAL;
    /* Check fd_count BEFORE narrowing cast to uint32_t to prevent truncation bypass. */
    if (fd_count > WAYCOMP_MAX_FDS_PER_MSG) return -EMSGSIZE;
    if (fd_count > 0 && !fds) return -EINVAL;

    waycomp_ipc_header_t wire = *hdr;
    wire.fd_count = (uint32_t)fd_count;
    int v = waycomp_ipc_validate_header(&wire);
    if (v != 0) return v;
    if (wire.payload_size > 0 && !payload) return -EINVAL;

    int rc = send_exact(sock_fd, &wire, sizeof(wire), fds, fd_count);
    if (rc != 0) return rc;

    if (wire.payload_size > 0) {
        rc = send_exact(sock_fd, payload, wire.payload_size, NULL, 0);
        if (rc != 0) return rc;
    }
    return 0;
}

static void drain_cmsg_fds(struct msghdr *msg,
                           int *out_fds,
                           size_t max_fds,
                           size_t *fds_received) {
    for (struct cmsghdr *cmsg = CMSG_FIRSTHDR(msg); cmsg; cmsg = CMSG_NXTHDR(msg, cmsg)) {
        if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SCM_RIGHTS) {
            if (cmsg->cmsg_len < CMSG_LEN(0)) continue;
            size_t data_len = cmsg->cmsg_len - CMSG_LEN(0);
            size_t count = data_len / sizeof(int);
            const int *rfds = (const int *)CMSG_DATA(cmsg);
            for (size_t i = 0; i < count; i++) {
                if (out_fds && *fds_received < max_fds) {
                    out_fds[(*fds_received)++] = rfds[i];
                } else if (rfds[i] >= 0) {
                    close(rfds[i]);
                }
            }
        }
    }
}

static int recv_exact(int sock_fd, void *buf, size_t len, int *out_fds, size_t max_fds, size_t *out_fd_count) {
    uint8_t *p = (uint8_t *)buf;
    size_t got = 0;
    size_t fds_received = 0;
    bool first_call = true;

    while (got < len) {
        struct iovec iov = {
            .iov_base = p + got,
            .iov_len = len - got
        };
        struct msghdr msg;
        memset(&msg, 0, sizeof(msg));
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;

        uint8_t cbuf[CMSG_SPACE(sizeof(int) * WAYCOMP_MAX_FDS_PER_MSG)];
        if (first_call) {
            memset(cbuf, 0, sizeof(cbuf));
            msg.msg_control = cbuf;
            msg.msg_controllen = sizeof(cbuf);
        }

        ssize_t n = recvmsg(sock_fd, &msg, MSG_CMSG_CLOEXEC);
        if (n < 0) {
            if (errno == EINTR) continue;
            close_fd_array(out_fds, fds_received);
            return -errno;
        }
        if (n == 0) {
            close_fd_array(out_fds, fds_received);
            return (got == 0) ? -ECONNRESET : -EPROTO;
        }

        if (first_call && msg.msg_controllen > 0) {
            drain_cmsg_fds(&msg, out_fds, max_fds, &fds_received);
            if (msg.msg_flags & MSG_CTRUNC) {
                close_fd_array(out_fds, fds_received);
                return -EMSGSIZE;
            }
        }
        first_call = false;
        got += (size_t)n;
    }

    if (out_fd_count) *out_fd_count = fds_received;
    return 0;
}

int waycomp_ipc_recv_msg(int sock_fd,
                         waycomp_ipc_header_t *out_hdr,
                         void *out_payload,
                         size_t max_payload,
                         int *out_fds,
                         size_t max_fds,
                         size_t *out_fd_count) {
    if (sock_fd < 0 || !out_hdr) return -EINVAL;
    size_t fds = 0;
    int rc = recv_exact(sock_fd, out_hdr, sizeof(*out_hdr), out_fds, max_fds, &fds);
    if (rc != 0) return rc;

    int v = waycomp_ipc_validate_header(out_hdr);
    if (v != 0) {
        close_fd_array(out_fds, fds);
        return v;
    }

    if (out_hdr->payload_size > max_payload) {
        close_fd_array(out_fds, fds);
        return -ENOBUFS;
    }

    if (out_hdr->payload_size > 0) {
        if (!out_payload) {
            close_fd_array(out_fds, fds);
            return -EINVAL;
        }
        rc = recv_exact(sock_fd, out_payload, out_hdr->payload_size, NULL, 0, NULL);
        if (rc != 0) {
            close_fd_array(out_fds, fds);
            return rc;
        }
    }

    if (out_fd_count) *out_fd_count = fds;
    return 0;
}

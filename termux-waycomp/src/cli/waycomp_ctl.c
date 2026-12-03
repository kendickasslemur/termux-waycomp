#define _GNU_SOURCE
#include "waycomp_drm_virt.h"
#include "waycomp_diag.h"
#include "waycomp_ipc.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

static const char *get_runtime_dir(void) {
    const char *env = getenv("XDG_RUNTIME_DIR");
    if (env && env[0]) return env;
    return "/data/data/com.termux/files/usr/tmp";
}

static bool build_runtime_path(char *buf, size_t sz, const char *filename) {
    if (!buf || sz == 0 || !filename) return false;
    int n = snprintf(buf, sz, "%s/%s", get_runtime_dir(), filename);
    return n > 0 && (size_t)n < sz;
}

static bool is_safe_identifier(const char *s) {
    if (!s || !s[0] || strlen(s) > 64) return false;
    for (size_t i = 0; s[i] != '\0'; i++) {
        unsigned char c = (unsigned char)s[i];
        if (!isalnum(c) && c != '-' && c != '_' && c != '.') {
            return false;
        }
    }
    return true;
}

static bool verify_pid_is_waycompd(int pid) {
    if (pid <= 0 || kill(pid, 0) != 0) return false;
    char comm_path[64];
    snprintf(comm_path, sizeof(comm_path), "/proc/%d/comm", pid);
    FILE *f = fopen(comm_path, "r");
    if (!f) {
        /* If /proc is hidden, fall back to kill(pid, 0) result */
        return errno != ESRCH;
    }
    char comm[64] = {0};
    bool match = false;
    if (fgets(comm, sizeof(comm), f)) {
        if (strstr(comm, "termux-waycomp") != NULL) {
            match = true;
        }
    }
    fclose(f);
    return match;
}

static int read_daemon_pid(void) {
    char path[512];
    if (!build_runtime_path(path, sizeof(path), "termux-waycompd.pid")) return -1;
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    FILE *f = fdopen(fd, "r");
    if (!f) {
        close(fd);
        return -1;
    }
    int pid = -1;
    if (fscanf(f, "%d", &pid) != 1) pid = -1;
    fclose(f);
    if (verify_pid_is_waycompd(pid)) {
        return pid;
    }
    return -1;
}

static bool command_exists_or_termux_bin(const char *cmd) {
    char termux_path[256];
    snprintf(termux_path, sizeof(termux_path), "/data/data/com.termux/files/usr/bin/%s", cmd);
    if (access(termux_path, X_OK) == 0) return true;
    const char *path_env = getenv("PATH");
    if (!path_env) return false;
    char copy[2048];
    snprintf(copy, sizeof(copy), "%s", path_env);
    char *saveptr = NULL;
    for (char *dir = strtok_r(copy, ":", &saveptr); dir; dir = strtok_r(NULL, ":", &saveptr)) {
        char cand[512];
        int n = snprintf(cand, sizeof(cand), "%s/%s", dir, cmd);
        if (n > 0 && (size_t)n < sizeof(cand) && access(cand, X_OK) == 0) {
            return true;
        }
    }
    return false;
}

static int cmd_doctor(void) {
    waycomp_drm_caps_t caps;
    waycomp_drm_probe_caps(&caps);

    const char *kgsl_status = "unavailable";
    if (caps.kgsl_node_accessible) {
        kgsl_status = "accessible (rw)";
    } else if (caps.kgsl_node_exists) {
        kgsl_status = "present but permission denied (check Termux/SELinux)";
    }

    const char *rdir = get_runtime_dir();
    bool rdir_ok = (access(rdir, W_OK | X_OK) == 0);
    bool proot_distro_ok = command_exists_or_termux_bin("proot-distro");
    char wl_sock[512];
    bool wl_sock_ready = build_runtime_path(wl_sock, sizeof(wl_sock), "wayland-host-0") &&
                         access(wl_sock, F_OK) == 0;

    printf("termux-waycomp doctor — Host Capability Report\n");
    printf("------------------------------------------------------------\n");
    printf("  proot container detected   : %s\n", caps.proot_detected ? "yes" : "no");
    printf("  /dev/kgsl-3d0 (Adreno GPU) : %s\n", kgsl_status);
    printf("  /dev/dri/renderD128        : %s\n", caps.drm_render_node_accessible ? "accessible (rw)" : "restricted/absent");
    printf("  DRM KMS Master             : %s (expected on Android)\n", caps.drm_kms_master_available ? "yes" : "no");
    printf("  Vulkan loader (libvulkan)  : %s\n", caps.vulkan_loader_found ? "found" : "not found");
    printf("  Mesa Turnip ICD (freedreno): %s\n", caps.turnip_icd_found ? "found" : "not found");
    printf("  memfd_create               : %s\n", caps.memfd_available ? "supported" : "unavailable");
    printf("  /dev/ashmem                : %s\n", caps.ashmem_accessible ? "accessible" : "unavailable");
    printf("  AHardwareBuffer NDK ABI    : %s\n", caps.ahb_export_supported ? "supported" : "non-android host build");
    printf("  DMA-BUF import path        : %s\n", caps.dmabuf_import_supported ? "available" : "unavailable");
    printf("  Active GPU candidate       : %s\n", caps.gpu_driver_name);
    printf("  XDG_RUNTIME_DIR            : %s (%s)\n", rdir, rdir_ok ? "writable" : "not created/writable");
    printf("  wayland-host-0 socket      : %s\n", wl_sock_ready ? "listening" : "not started");
    printf("  proot-distro CLI           : %s\n", proot_distro_ok ? "found" : "not installed");
    printf("  Supported DRM formats      : %zu (LINEAR)\n", caps.format_count);

    if (!caps.kgsl_node_accessible && !caps.drm_render_node_accessible) {
        fprintf(stderr,
                "\n[WARN] No hardware GPU node (/dev/kgsl-3d0 or /dev/dri/renderD128) is writable on this host.\n"
                "       Hardware acceleration requires /dev/kgsl-3d0 + Turnip on the Android device.\n"
                "       Software rendering will NOT be enabled silently.\n");
        return 1;
    }
    return 0;
}

static int cmd_status(void) {
    int pid = read_daemon_pid();
    if (pid <= 0) {
        printf("status: stopped\n");
        return 3;
    }
    printf("status: running (pid=%d)\n", pid);

    char sock_path[512];
    if (!build_runtime_path(sock_path, sizeof(sock_path), "waycomp-ctl.sock")) return 0;

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    if (strlen(sock_path) >= sizeof(addr.sun_path)) return 0;
    memcpy(addr.sun_path, sock_path, strlen(sock_path) + 1);

    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return 0;

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
        waycomp_ipc_header_t req = {
            .magic = WAYCOMP_IPC_MAGIC,
            .version = WAYCOMP_IPC_VERSION,
            .type = WAYCOMP_MSG_STATS_QUERY,
            .payload_size = 0,
            .fd_count = 0,
            .seq = 1
        };
        if (waycomp_ipc_send_msg(fd, &req, NULL, NULL, 0) == 0) {
            waycomp_ipc_header_t rep;
            char json_buf[2048];
            json_buf[0] = '\0';
            if (waycomp_ipc_recv_msg(fd, &rep, json_buf, sizeof(json_buf) - 1, NULL, 0, NULL) == 0 &&
                rep.type == WAYCOMP_MSG_STATS_REPLY &&
                rep.payload_size < sizeof(json_buf)) {
                json_buf[rep.payload_size] = '\0';
                printf("telemetry: %s\n", json_buf);
            }
        }
    }
    close(fd);
    return 0;
}

static void resolve_sibling_file(const char *name, char *out, size_t out_sz) {
    char self_exe[512];
    ssize_t len = readlink("/proc/self/exe", self_exe, sizeof(self_exe) - 1);
    if (len > 0) {
        self_exe[len] = '\0';
        char *slash = strrchr(self_exe, '/');
        if (slash) {
            *slash = '\0';
            int n = snprintf(out, out_sz, "%s/%s", self_exe, name);
            if (n > 0 && (size_t)n < out_sz && access(out, X_OK) == 0) {
                return;
            }
        }
    }
    snprintf(out, out_sz, "%s", name);
}

static void resolve_sibling_daemon(char *out, size_t out_sz) {
    resolve_sibling_file("termux-waycompd", out, out_sz);
}

static void get_proot_rootfs_dir(char *out, size_t out_sz) {
    const char *override = getenv("WAYCOMP_PROOT_ROOTFS_DIR");
    const char *prefix = getenv("PREFIX");
    if (override && override[0]) {
        snprintf(out, out_sz, "%s", override);
    } else if (prefix && prefix[0]) {
        snprintf(out, out_sz, "%s/var/lib/proot-distro/installed-rootfs", prefix);
    } else {
        snprintf(out, out_sz, "/data/data/com.termux/files/usr/var/lib/proot-distro/installed-rootfs");
    }
}

static int install_proot_profile_hooks(bool verbose) {
    static const char k_profile_hook[] =
        "# termux-waycomp auto-environment hook for proot-distro\n"
        "# Managed by termux-waycomp.\n\n"
        "_waycomp_find_host_sock() {\n"
        "    for _wc_cand in \\\n"
        "        \"/tmp/wayland-host-0\" \\\n"
        "        \"/tmp/.wc0\" \\\n"
        "        \"/tmp/waycomp-runtime/wayland-host-0\"; do\n"
        "        if [ -S \"$_wc_cand\" ]; then\n"
        "            printf '%s\\n' \"$_wc_cand\"\n"
        "            return 0\n"
        "        fi\n"
        "    done\n"
        "    return 1\n"
        "}\n\n"
        "_waycomp_prepare_env() {\n"
        "    _wc_sock=\"$(_waycomp_find_host_sock)\" || return 1\n"
        "    if [ -z \"${XDG_RUNTIME_DIR:-}\" ] || [ ! -d \"${XDG_RUNTIME_DIR:-}\" ]; then\n"
        "        XDG_RUNTIME_DIR=\"/tmp/waycomp-runtime-$(id -u)\"\n"
        "        mkdir -p \"$XDG_RUNTIME_DIR\"\n"
        "        chmod 700 \"$XDG_RUNTIME_DIR\" 2>/dev/null || true\n"
        "        export XDG_RUNTIME_DIR\n"
        "    fi\n"
        "    if [ \"$_wc_sock\" != \"$XDG_RUNTIME_DIR/wayland-host-0\" ]; then\n"
        "        ln -sf \"$_wc_sock\" \"$XDG_RUNTIME_DIR/wayland-host-0\" 2>/dev/null || true\n"
        "    fi\n"
        "    export GALLIUM_DRIVER=\"${GALLIUM_DRIVER:-zink}\"\n"
        "    export TU_DEBUG=\"${TU_DEBUG:-noconform}\"\n"
        "    return 0\n"
        "}\n\n"
        "_waycomp_exec_compositor() {\n"
        "    _wc_bin=\"$1\"\n"
        "    _wc_renderer=\"$2\"\n"
        "    shift 2\n"
        "    if [ -z \"${WAYLAND_DISPLAY:-}\" ] && _waycomp_prepare_env; then\n"
        "        WAYLAND_DISPLAY=wayland-host-0 \\\n"
        "        WLR_BACKENDS=wayland \\\n"
        "        WLR_RENDERER=\"${WLR_RENDERER:-$_wc_renderer}\" \\\n"
        "        AQ_BACKEND=\"${AQ_BACKEND:-wayland}\" \\\n"
        "        AQ_NO_MODIFIERS=\"${AQ_NO_MODIFIERS:-1}\" \\\n"
        "        HYPRLAND_NO_SD_NOTIFY=1 \\\n"
        "        command \"$_wc_bin\" \"$@\"\n"
        "        return $?\n"
        "    fi\n"
        "    command \"$_wc_bin\" \"$@\"\n"
        "}\n\n"
        "if [ -n \"${PS1:-}\" ] || [ -t 0 ]; then\n"
        "    _waycomp_prepare_env >/dev/null 2>&1 || true\n"
        "fi\n\n"
        "Hyprland() { _waycomp_exec_compositor Hyprland gles2 \"$@\"; }\n"
        "hyprland() { _waycomp_exec_compositor hyprland gles2 \"$@\"; }\n"
        "alias start-hyprland='_waycomp_exec_compositor start-hyprland gles2'\n"
        "swayfx() { _waycomp_exec_compositor swayfx gles2 \"$@\"; }\n"
        "wayfire() { _waycomp_exec_compositor wayfire gles2 \"$@\"; }\n"
        "labwc() { _waycomp_exec_compositor labwc vulkan \"$@\"; }\n"
        "sway() { _waycomp_exec_compositor sway vulkan \"$@\"; }\n"
        "mangowm() { _waycomp_exec_compositor mangowm vulkan \"$@\"; }\n"
        "mango() { _waycomp_exec_compositor mango vulkan \"$@\"; }\n";

    char rootfs_dir[512];
    get_proot_rootfs_dir(rootfs_dir, sizeof(rootfs_dir));
    DIR *dir = opendir(rootfs_dir);
    if (!dir) {
        if (verbose) {
            printf("No proot-distro installed-rootfs directory at %s (nothing to hook).\n", rootfs_dir);
        }
        return 0;
    }

    int count = 0;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        char etc_dir[1024];
        int ne = snprintf(etc_dir, sizeof(etc_dir), "%s/%s/etc", rootfs_dir, ent->d_name);
        if (ne <= 0 || (size_t)ne >= sizeof(etc_dir)) continue;
        struct stat st;
        if (stat(etc_dir, &st) != 0 || !S_ISDIR(st.st_mode)) continue;

        char prof_dir[1088];
        snprintf(prof_dir, sizeof(prof_dir), "%s/profile.d", etc_dir);
        mkdir(prof_dir, 0755);

        char hook_path[1152];
        snprintf(hook_path, sizeof(hook_path), "%s/termux-waycomp.sh", prof_dir);
        int fd = open(hook_path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
        if (fd < 0) continue;

        size_t len = sizeof(k_profile_hook) - 1;
        size_t written = 0;
        bool ok = true;
        while (written < len) {
            ssize_t w = write(fd, k_profile_hook + written, len - written);
            if (w <= 0) {
                ok = false;
                break;
            }
            written += (size_t)w;
        }
        close(fd);
        if (ok) {
            count++;
            if (verbose) {
                printf("Installed proot-distro auto-env hook: %s\n", hook_path);
            }
        }
    }
    closedir(dir);
    return count;
}

static int cmd_setup(void) {
    int n = install_proot_profile_hooks(true);
    printf("Configured %d proot-distro rootfs environment(s). Log in with 'proot-distro login <distro>' and run Hyprland/labwc/sway directly.\n", n);
    return 0;
}

static int cmd_start(bool foreground) {
    int hooked = install_proot_profile_hooks(false);
    if (hooked > 0) {
        printf("Updated proot-distro auto-env hook for %d distro(s).\n", hooked);
    }

    int pid = read_daemon_pid();
    if (pid > 0) {
        printf("termux-waycompd already running (pid=%d).\n", pid);
        return 0;
    }

    const char *rdir = get_runtime_dir();
    if (strlen(rdir) >= 440) {
        fprintf(stderr, "XDG_RUNTIME_DIR exceeds safe socket path length.\n");
        return 1;
    }
    mkdir(rdir, 0700);

    char daemon_bin[600];
    resolve_sibling_daemon(daemon_bin, sizeof(daemon_bin));

    if (foreground) {
        execlp(daemon_bin, "termux-waycompd", (char *)NULL);
        perror("Failed to exec termux-waycompd");
        return 127;
    }

    char log_path[512];
    if (!build_runtime_path(log_path, sizeof(log_path), "termux-waycompd.log")) {
        fprintf(stderr, "Log path too long.\n");
        return 1;
    }
    int log_fd = open(log_path, O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (log_fd < 0) {
        perror("open log file");
        return 1;
    }

    pid_t child = fork();
    if (child < 0) {
        perror("fork");
        close(log_fd);
        return 1;
    }
    if (child == 0) {
        setsid();
        int null_fd = open("/dev/null", O_RDONLY);
        if (null_fd >= 0) {
            (void)dup2(null_fd, STDIN_FILENO);
            if (null_fd > STDERR_FILENO) close(null_fd);
        }
        if (dup2(log_fd, STDOUT_FILENO) < 0 || dup2(log_fd, STDERR_FILENO) < 0) {
            _exit(126);
        }
        if (log_fd > STDERR_FILENO) close(log_fd);
        execlp(daemon_bin, "termux-waycompd", (char *)NULL);
        _exit(127);
    }
    close(log_fd);

    /* Wait briefly to confirm daemon did not exit immediately (e.g. missing GPU node). */
    for (int i = 0; i < 10; i++) {
        int status = 0;
        pid_t w = waitpid(child, &status, WNOHANG);
        if (w == child) {
            int code = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
            fprintf(stderr, "termux-waycompd exited immediately (code=%d). See %s\n", code, log_path);
            return code != 0 ? code : 1;
        }
        if (read_daemon_pid() == (int)child) {
            break;
        }
        usleep(25000);
    }

    printf("Started termux-waycompd (pid=%d, log=%s).\n", (int)child, log_path);
    return 0;
}

static int cmd_stop(void) {
    int pid = read_daemon_pid();
    if (pid <= 0) {
        printf("termux-waycompd is not running.\n");
        return 0;
    }
    if (kill(pid, SIGTERM) != 0) {
        perror("kill");
        return 1;
    }
    for (int i = 0; i < 40; i++) {
        if (kill(pid, 0) != 0 && errno == ESRCH) {
            printf("Stopped termux-waycompd (pid=%d).\n", pid);
            return 0;
        }
        usleep(50000);
    }
    printf("Sent SIGTERM to termux-waycompd (pid=%d).\n", pid);
    return 0;
}

static int cmd_logs(void) {
    char log_path[512];
    if (!build_runtime_path(log_path, sizeof(log_path), "termux-waycompd.log")) return 1;
    int fd = open(log_path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        fprintf(stderr, "No log file at %s\n", log_path);
        return 1;
    }
    FILE *f = fdopen(fd, "r");
    if (!f) {
        close(fd);
        return 1;
    }
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        fwrite(buf, 1, n, stdout);
    }
    fclose(f);
    return 0;
}

static int cmd_launch(const char *distro, const char *compositor) {
    if (!is_safe_identifier(distro) || !is_safe_identifier(compositor)) {
        fprintf(stderr, "Invalid distro or compositor identifier.\n");
        return 1;
    }
    char script_path[600];
    resolve_sibling_file("termux-waycomp-proot-env.sh", script_path, sizeof(script_path));
    execlp(script_path, "termux-waycomp-proot-env.sh", distro, compositor, (char *)NULL);
    perror("Failed to exec termux-waycomp-proot-env.sh");
    return 127;
}

static void print_usage(void) {
    printf("Usage: termux-waycomp <start [--foreground]|stop|status|doctor|setup|logs|launch <distro> <compositor>>\n");
}

int main(int argc, char **argv) {
    if (argc < 2) {
        print_usage();
        return 1;
    }

    const char *cmd = argv[1];
    if (strcmp(cmd, "doctor") == 0) return cmd_doctor();
    if (strcmp(cmd, "status") == 0) return cmd_status();
    if (strcmp(cmd, "stop") == 0) return cmd_stop();
    if (strcmp(cmd, "setup") == 0) return cmd_setup();
    if (strcmp(cmd, "logs") == 0) return cmd_logs();
    if (strcmp(cmd, "start") == 0) {
        bool fg = (argc >= 3 && strcmp(argv[2], "--foreground") == 0);
        return cmd_start(fg);
    }
    if (strcmp(cmd, "launch") == 0) {
        const char *distro = (argc >= 3) ? argv[2] : "archlinux";
        const char *comp = (argc >= 4) ? argv[3] : "labwc";
        return cmd_launch(distro, comp);
    }

    print_usage();
    return 1;
}

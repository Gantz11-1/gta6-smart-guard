#include "guard_config.h"
#include "guard_ipc.h"
#include "guard_logic.h"
#include "guard_natives.h"
#include "ps5_injector.h"

#include <errno.h>
#include <netinet/in.h>
#include <ps5/kernel.h>
#include <ps5/klog.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#define DATA_DIR    "/data/smart-guard"
#define LOG_PATH    DATA_DIR "/guard.log"
#define CONFIG_PATH DATA_DIR "/config.txt"
#define LOCK_PORT   47998
#define PROC_NAME   "SmartGuard.elf"

#define HOTKEY_TOGGLE (PS5_BTN_L1 | PS5_BTN_R1 | PS5_BTN_DPAD_DOWN)

typedef struct {
    char reserved[45];
    char message[3075];
} Ps5Notice;

int sceKernelSendNotificationRequest(int, Ps5Notice *, size_t, int);

static FILE *g_log_fp = NULL;
static volatile sig_atomic_t g_stop = 0;

static void handle_stop(int sig)
{
    (void)sig;
    g_stop = 1;
}

static uint64_t monotonic_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000L);
}

static void sleep_ms(unsigned ms)
{
    struct timespec ts = {(time_t)(ms / 1000u), (long)((ms % 1000u) * 1000000u)};
    while (nanosleep(&ts, &ts) < 0 && errno == EINTR && !g_stop)
        ;
}

static void plog(const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n < 0)
        return;

    uint64_t t = monotonic_ms();
    if (g_log_fp) {
        fprintf(g_log_fp, "[%llu.%03llu] %s\n",
                (unsigned long long)(t / 1000u),
                (unsigned long long)(t % 1000u), buf);
        fflush(g_log_fp);
    }
    klog_printf("[SmartGuard] %s\n", buf);
    printf("[SmartGuard] %s\n", buf);
    fflush(stdout);
}

static void announce(const char *fmt, ...)
{
    Ps5Notice notice;
    memset(&notice, 0, sizeof(notice));
    char body[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);
    snprintf(notice.message, sizeof(notice.message), "SmartGuard v1.2 | %s", body);
    plog("NOTIFY: %s", body);
    sceKernelSendNotificationRequest(0, &notice, sizeof(notice), 0);
}

static int acquire_instance_lock(void)
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return -1;
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_len = sizeof(sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons(LOCK_PORT);
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(fd, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

int main(void)
{
    signal(SIGPIPE, SIG_IGN);
    signal(SIGTERM, handle_stop);
    signal(SIGINT, handle_stop);

    syscall(SYS_thr_set_name, -1, PROC_NAME);
    ps5_injector_set_log(plog);
    ps5_injector_terminate_previous(PROC_NAME);

    int lock_fd = acquire_instance_lock();
    for (int retry = 0; lock_fd < 0 && retry < 10; ++retry) {
        sleep_ms(100u);
        lock_fd = acquire_instance_lock();
    }
    if (lock_fd < 0) {
        announce("Already running.");
        return 0;
    }

    mkdir(DATA_DIR, 0777);
    g_log_fp = fopen(LOG_PATH, "w");
    plog("SmartGuard v1.2 starting (PS5 fw=0x%08x)", kernel_get_fw_version());

    GuardConfig cfg;
    guard_config_defaults(&cfg);
    if (!guard_config_load_file(&cfg, CONFIG_PATH)) {
        if (guard_config_write_default_file(CONFIG_PATH))
            plog("Created default config at %s", CONFIG_PATH);
    } else {
        plog("Loaded config from %s (enabled=%d acc=%d leash=%.0fm tp=%.0fm)",
             CONFIG_PATH, cfg.enabled ? 1 : 0, cfg.accuracy,
             (double)cfg.max_combat_leash_m, (double)cfg.foot_tp_dist_m);
    }

    bool notified_waiting = false;
    pid_t failed_pid = -1;

    while (!g_stop) {
        Ps5GameSession sess;
        if (!ps5_injector_find_and_attach(&sess)) {
            if (sess.pid > 0 && sess.pid != failed_pid) {
                failed_pid = sess.pid;
                plog("Attach deferred pid=%d: %s", sess.pid, sess.last_error);
            }
            if (!notified_waiting) {
                announce("Ready. Load GTA VI story mode (works before/after LeonidaLoader).");
                notified_waiting = true;
            }
            sleep_ms(1000u);
            continue;
        }

        failed_pid = -1;
        notified_waiting = false;
        announce("Attached! Auto-upgrading bodyguards (L1+R1+Down to toggle).");

        GuardOps ops;
        GuardNativeCtx nctx;
        guard_natives_bind(&ops, &nctx, &sess, plog);

        GuardRuntime rt;
        guard_runtime_init(&rt);

        bool hotkey_was_down = false;
        bool user_override_off = false;
        bool logged_first_diag = false;
        uint32_t last_in_gameplay = 2u;
        uint64_t last_cfg_reload_ms = monotonic_ms();
        uint64_t last_heartbeat_ms = monotonic_ms();
        uint64_t last_tick_run_ms = 0u;

        GuardShared sh;
        memset(&sh, 0, sizeof(sh));

        while (!g_stop && ps5_injector_process_alive(&sess)) {
            uint64_t now = monotonic_ms();

            /* Hot-reload config.txt every 3 seconds */
            if (now - last_cfg_reload_ms >= 3000u) {
                GuardConfig reloaded;
                if (guard_config_load_file(&reloaded, CONFIG_PATH)) {
                    bool prev_enabled = cfg.enabled;
                    cfg = reloaded;
                    if (user_override_off)
                        cfg.enabled = false;
                    if (cfg.enabled != prev_enabled)
                        plog("Config reloaded: enabled=%d", cfg.enabled ? 1 : 0);
                }
                last_cfg_reload_ms = now;
            }

            if (!ps5_injector_read_shared(&sess, &sh)) {
                sleep_ms(50u);
                continue;
            }

            /* Edge-triggered L1 + R1 + D-Pad Down toggle */
            bool hk_down = (sh.pad_buttons & HOTKEY_TOGGLE) == HOTKEY_TOGGLE;
            if (hk_down && !hotkey_was_down) {
                cfg.enabled = !cfg.enabled;
                user_override_off = !cfg.enabled;
                announce(cfg.enabled ? "SmartGuard ENABLED" : "SmartGuard PAUSED");
            }
            hotkey_was_down = hk_down;

            if (sh.in_gameplay != last_in_gameplay) {
                last_in_gameplay = sh.in_gameplay;
                plog("in_gameplay=%u (ped=0x%llx veh=0x%llx frame=%u)",
                     sh.in_gameplay, (unsigned long long)sh.local_ped_ptr,
                     (unsigned long long)sh.local_veh_ptr, sh.frame_seq);
            }

            if (sh.in_gameplay && cfg.enabled &&
                (last_tick_run_ms == 0u || now - last_tick_run_ms >= cfg.tick_ms)) {
                guard_runtime_tick(&rt, &cfg, &ops, now);
                last_tick_run_ms = now;

                if (!logged_first_diag && ps5_injector_read_shared(&sess, &sh) &&
                    (sh.rpc_ok_count > 0u || sh.rpc_err_count > 0u)) {
                    plog("First RPC diag: status=%u ok=%u err=%u tls=0x%llx scrThread=0x%llx guards=%u",
                         nctx.last_batch_status, sh.rpc_ok_count, sh.rpc_err_count,
                         (unsigned long long)sh.last_tls_holder,
                         (unsigned long long)sh.last_borrowed_thread,
                         rt.active_guard_count);
                    logged_first_diag = true;
                }
            }

            if (now - last_heartbeat_ms >= 15000u) {
                plog("Status: in_game=%u enabled=%d guards=%u upg=%u warps=%u tp=%u unstuck=%u offtp=%u focus=%u defend=%u defsw=%u regen=%u wpn=%u rpc_ok=%u rpc_err=%u",
                     sh.in_gameplay, cfg.enabled ? 1 : 0, rt.active_guard_count,
                     rt.upgrades_applied, rt.vehicle_warps, rt.distance_teleports,
                     rt.unstuck_teleports, rt.offscreen_teleports, rt.focus_orders,
                     rt.defend_orders, rt.defensive_switches, rt.regen_ticks,
                     rt.weapon_switches, sh.rpc_ok_count, sh.rpc_err_count);
                last_heartbeat_ms = now;
            }

            sleep_ms(30u);
        }

        plog("Game exited or stop requested; detaching cleanly.");
        ps5_injector_detach(&sess);
        sleep_ms(1000u);
    }

    plog("SmartGuard exiting.");
    if (g_log_fp) {
        fclose(g_log_fp);
        g_log_fp = NULL;
    }
    close(lock_fd);
    return 0;
}

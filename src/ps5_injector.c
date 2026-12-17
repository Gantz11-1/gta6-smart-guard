#include "ps5_injector.h"
#include "gta6_offsets.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>

size_t ps5_find_zero_gap(const uint8_t *buf, size_t buf_len,
                         size_t need_bytes, size_t align, size_t margin_bytes)
{
    if (!buf || need_bytes == 0 || align == 0 || (align & (align - 1u)) != 0)
        return (size_t)-1;

    size_t i = 0;
    while (i < buf_len) {
        if (buf[i] != 0u) {
            i++;
            continue;
        }
        size_t run_start = i;
        while (i < buf_len && buf[i] == 0u)
            i++;
        size_t run_end = i;

        size_t cand = run_start + margin_bytes;
        cand = (cand + align - 1u) & ~(align - 1u);
        if (cand + need_bytes + margin_bytes <= run_end)
            return cand;
    }
    return (size_t)-1;
}

#ifdef __PROSPERO__

#include "guard_cave_blob.h"
#include <errno.h>
#include <ps5/kernel.h>
#include <ps5/klog.h>
#include <ps5/mdbg.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <time.h>
#include <unistd.h>

int sceKernelGetAppInfo(pid_t pid, void *info);

static void (*g_log_fn)(const char *fmt, ...) = NULL;

static void ilog(const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (g_log_fn)
        g_log_fn("%s", buf);
    else
        klog_printf("[SmartGuard] %s\n", buf);
}

void ps5_injector_set_log(void (*log_fn)(const char *fmt, ...))
{
    g_log_fn = log_fn;
}

static void set_err(Ps5GameSession *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s->last_error, sizeof(s->last_error), fmt, ap);
    va_end(ap);
    ilog("ERROR: %s", s->last_error);
}

void ps5_injector_terminate_previous(const char *comm_name)
{
    pid_t self = getpid();
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
    size_t sz = 0;
    if (sysctl(mib, 4, NULL, &sz, NULL, 0) != 0 || sz == 0)
        return;
    uint8_t *buf = (uint8_t *)malloc(sz);
    if (!buf)
        return;
    if (sysctl(mib, 4, buf, &sz, NULL, 0) == 0) {
        for (size_t off = 0; off < sz;) {
            struct kinfo_proc *ki = (struct kinfo_proc *)(buf + off);
            if (ki->ki_structsize <= 0)
                break;
            off += (size_t)ki->ki_structsize;
            if (ki->ki_pid <= 1 || ki->ki_pid == self)
                continue;
            if (strcmp(ki->ki_comm, comm_name) != 0)
                continue;
            ilog("Stopping previous instance pid=%d (%s)", ki->ki_pid, ki->ki_comm);
            kill(ki->ki_pid, SIGTERM);
            for (int w = 0; w < 30; ++w) {
                usleep(20000);
                if (kill(ki->ki_pid, 0) != 0 && errno == ESRCH)
                    break;
            }
            if (kill(ki->ki_pid, 0) == 0) {
                kill(ki->ki_pid, SIGKILL);
                usleep(50000);
            }
        }
    }
    free(buf);
}

/* Physical memory read/write via DMAP page-table walk (FW 3.xx-13.60 XO-safe). */
static bool init_phys_map(Ps5GameSession *s)
{
    s->cr3 = 0;
    s->dmap = 0;
    intptr_t proc = kernel_get_proc(s->pid);
    if (!proc || !KERNEL_OFFSET_VMSPACE_VM_PMAP)
        return false;
    uint64_t vms = (uint64_t)kernel_getlong(proc + KERNEL_OFFSET_PROC_P_VMSPACE);
    uint64_t d[2] = {0, 0};
    if (!vms || kernel_copyout((intptr_t)(vms + KERNEL_OFFSET_VMSPACE_VM_PMAP + 32), d, sizeof(d)) != 0)
        return false;
    if (d[0] <= d[1] || d[1] == 0)
        return false;
    s->dmap = d[0] - d[1];
    s->cr3 = d[1];
    return true;
}

static uint64_t v2p(const Ps5GameSession *s, uint64_t va, uint64_t *lim)
{
    if (!s->cr3 || !s->dmap)
        return UINT64_MAX;
    uint64_t e = s->cr3 & UINT64_C(0x000ffffffffff000);
    for (int sh = 39; sh >= 12; sh -= 9) {
        e = (uint64_t)kernel_getlong((intptr_t)(s->dmap + e + ((va >> sh) & 0x1ffu) * 8u));
        if (!(e & 1u))
            return UINT64_MAX;
        if ((e & 0x80u) || sh == 12) {
            e &= (UINT64_C(1) << 52) - (UINT64_C(1) << sh);
            e |= va & ((UINT64_C(1) << sh) - 1u);
            if (lim)
                *lim = (e | ((UINT64_C(1) << sh) - 1u)) + 1u;
            return e;
        }
        e &= UINT64_C(0x000ffffffffff000);
    }
    return UINT64_MAX;
}

static bool phys_rw(const Ps5GameSession *s, uint64_t va, void *buf, size_t len, bool wr)
{
    if (!s->cr3 || !s->dmap)
        return false;
    uint8_t *p = (uint8_t *)buf;
    while (len > 0) {
        uint64_t lim = 0;
        uint64_t pa = v2p(s, va, &lim);
        if (pa == UINT64_MAX)
            return false;
        size_t chunk = (size_t)(lim - pa);
        if (chunk > len)
            chunk = len;
        int rc = wr
                     ? kernel_copyin(p, (intptr_t)(s->dmap + pa), chunk)
                     : kernel_copyout((intptr_t)(s->dmap + pa), p, chunk);
        if (rc != 0)
            return false;
        va += chunk;
        p += chunk;
        len -= chunk;
    }
    return true;
}

static bool raw_read(const Ps5GameSession *s, uint64_t addr, void *dst, size_t len)
{
    if (s->pid <= 0 || !addr || !dst || len == 0)
        return false;
    if (phys_rw(s, addr, dst, len, false))
        return true;
    if (mdbg_copyout(s->pid, (intptr_t)addr, dst, len) == 0)
        return true;
    return kernel_proc_copyout(s->pid, (intptr_t)addr, dst, len) == 0;
}

static bool raw_write(const Ps5GameSession *s, uint64_t addr, const void *src, size_t len)
{
    if (s->pid <= 0 || !addr || !src || len == 0)
        return false;
    if (phys_rw(s, addr, (void *)src, len, true))
        return true;
    if (mdbg_copyin(s->pid, src, (intptr_t)addr, len) == 0)
        return true;
    return kernel_proc_copyin(s->pid, src, (intptr_t)addr, len) == 0;
}

static bool title_of_pid(pid_t pid, char out[16])
{
    uint8_t info[0x100];
    memset(info, 0, sizeof(info));
    if (sceKernelGetAppInfo(pid, info) != 0)
        return false;

    size_t letters = 0, digits = 0;
    for (size_t pos = 0; pos < sizeof(info); ++pos) {
        uint8_t ch = info[pos];
        if (ch >= 'A' && ch <= 'Z') {
            letters = digits ? 1 : letters + 1;
            digits = 0;
        } else if (letters >= 4 && ch >= '0' && ch <= '9') {
            if (++digits == 5) {
                memcpy(out, &info[pos - 8], 9);
                out[9] = '\0';
                return true;
            }
        } else {
            letters = digits = 0;
        }
    }
    return false;
}

static bool verify_game_version(const Ps5GameSession *s)
{
    static pid_t s_logged_pid = -1;
    uint64_t table[16];
    memset(table, 0, sizeof(table));
    if (!raw_read(s, s->eboot_base + GTA6_RVA_CHEAT_TABLE, table, sizeof(table)))
        return false;
    bool ok = (table[2] == s->eboot_base + GTA6_RVA_CHEAT_HEAL_REPAIR) &&
              (table[3] == s->eboot_base + GTA6_RVA_CHEAT_WANTED_UP) &&
              (table[4] == s->eboot_base + GTA6_RVA_CHEAT_WANTED_DOWN) &&
              (table[6] == s->eboot_base + GTA6_RVA_CHEAT_WEATHER);
    if (s->pid != s_logged_pid) {
        s_logged_pid = s->pid;
        ilog("CheatTable fingerprint pid=%d base=0x%llx -> %s (t2=0x%llx t3=0x%llx)",
             s->pid, (unsigned long long)s->eboot_base,
             ok ? "OK (01.002.001/002 eboot matched)" : "MISMATCH (unsupported eboot)",
             (unsigned long long)table[2], (unsigned long long)table[3]);
    }
    return ok;
}

static bool find_gta_process(Ps5GameSession *s)
{
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
    size_t sz = 0;
    if (sysctl(mib, 4, NULL, &sz, NULL, 0) != 0 || sz == 0)
        return false;
    uint8_t *buf = (uint8_t *)malloc(sz);
    if (!buf)
        return false;
    if (sysctl(mib, 4, buf, &sz, NULL, 0) != 0) {
        free(buf);
        return false;
    }

    bool found = false;
    for (size_t off = 0; off < sz;) {
        struct kinfo_proc *ki = (struct kinfo_proc *)(buf + off);
        if (ki->ki_structsize <= 0)
            break;
        off += (size_t)ki->ki_structsize;
        if (ki->ki_pid <= 1)
            continue;
        if (strncmp(ki->ki_comm, "eboot.bin", 9) != 0)
            continue;

        char tid[16] = {0};
        if (!title_of_pid(ki->ki_pid, tid) || strcmp(tid, GTA6_TITLE_ID) != 0)
            continue;

        uint32_t h = 0;
        uint64_t base = 0;
        if (kernel_dynlib_handle(ki->ki_pid, "eboot.bin", &h) == 0) {
            intptr_t mb = kernel_dynlib_mapbase_addr(ki->ki_pid, h);
            if (mb > 0)
                base = (uint64_t)mb;
        }
        if (!base)
            continue;

        Ps5GameSession probe;
        memset(&probe, 0, sizeof(probe));
        probe.pid = ki->ki_pid;
        probe.eboot_base = base;
        init_phys_map(&probe);
        if (verify_game_version(&probe)) {
            *s = probe;
            found = true;
            break;
        }
    }

    free(buf);
    return found;
}

static uint64_t mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000L);
}

static uint64_t find_zero_rw_in_range(const Ps5GameSession *s, uint64_t rva_lo,
                                      uint64_t rva_hi, size_t need_bytes)
{
    /* Hard safety fence: real GTA VI .bss globals end at 0x0E7C54E8. */
    if (rva_lo < GTA6_BSS_PAD_MIN || rva_hi <= rva_lo)
        return 0;
    size_t span = (size_t)(rva_hi - rva_lo);
    if (span < need_bytes + 32u)
        return 0;
    uint8_t *buf = (uint8_t *)malloc(span);
    if (!buf)
        return 0;
    uint64_t found = 0;
    if (raw_read(s, s->eboot_base + rva_lo, buf, span)) {
        size_t gap = ps5_find_zero_gap(buf, span, need_bytes, 16u, 16u);
        if (gap != (size_t)-1)
            found = s->eboot_base + rva_lo + (uint64_t)gap;
    }
    free(buf);
    return found;
}

static uint64_t find_zero_rw_block(const Ps5GameSession *s, size_t need_bytes)
{
    /* Pass 1: VI-Patch-free & flying-cars-safe window 0x0E7C5700..0x0E7C6000 (low-to-high). */
    uint64_t addr = find_zero_rw_in_range(s, GTA6_BSS_PREF_LO, GTA6_BSS_PREF_HI, need_bytes);
    if (addr)
        return addr;
    /* Pass 2: upper .bss page-padding fallback (still strictly >= GTA6_BSS_PAD_MIN). */
    return find_zero_rw_in_range(s, GTA6_BSS_PREF_HI, GTA6_BSS_FALLBACK_HI, need_bytes);
}

static void reclaim_detached_cave(const Ps5GameSession *s, uint64_t *out_shared)
{
    size_t span = (size_t)(GTA6_BSS_FALLBACK_HI - GTA6_BSS_PAD_MIN);
    if (span < sizeof(GuardShared))
        return;
    uint8_t *buf = (uint8_t *)malloc(span);
    if (!buf)
        return;
    if (!raw_read(s, s->eboot_base + GTA6_BSS_PAD_MIN, buf, span)) {
        free(buf);
        return;
    }

    const uint64_t img_end = s->eboot_base + GTA6_IMAGE_SIZE;
    for (size_t off = 0; off + sizeof(GuardShared) <= span; off += 16u) {
        uint32_t magic = 0, ready = 1;
        memcpy(&magic, buf + off + offsetof(GuardShared, magic), sizeof(magic));
        memcpy(&ready, buf + off + offsetof(GuardShared, ready), sizeof(ready));
        if (magic != GUARD_SHARED_MAGIC || ready != 0u)
            continue;

        GuardShared old_sh;
        memcpy(&old_sh, buf + off, sizeof(old_sh));
        if (old_sh.eboot_base != s->eboot_base)
            continue;

        uint64_t addr = s->eboot_base + GTA6_BSS_PAD_MIN + (uint64_t)off;
        if (old_sh.cave_addr >= s->eboot_base &&
            old_sh.cave_size > 0u && old_sh.cave_size <= 16384u &&
            old_sh.cave_addr + old_sh.cave_size <= img_end) {
            ilog("Reclaiming detached SGRD cave @ 0x%llx (%u B)",
                 (unsigned long long)old_sh.cave_addr, old_sh.cave_size);
            uint8_t *zbuf = (uint8_t *)calloc(1, old_sh.cave_size);
            if (zbuf) {
                raw_write(s, old_sh.cave_addr, zbuf, old_sh.cave_size);
                free(zbuf);
            }
        }
        GuardShared zsh;
        memset(&zsh, 0, sizeof(zsh));
        raw_write(s, addr, &zsh, sizeof(zsh));
        if (out_shared && *out_shared == 0)
            *out_shared = addr;
        break;
    }
    free(buf);
}

static uint64_t find_zero_code_in_range(const Ps5GameSession *s, uint64_t rva_lo,
                                        uint64_t rva_hi, size_t need_bytes)
{
    if (rva_hi <= rva_lo)
        return 0;
    size_t scan_len = (size_t)(rva_hi - rva_lo);
    if (scan_len < need_bytes + 32u)
        return 0;
    uint8_t *buf = (uint8_t *)malloc(scan_len);
    if (!buf)
        return 0;
    uint64_t found = 0;
    if (raw_read(s, s->eboot_base + rva_lo, buf, scan_len)) {
        size_t gap = ps5_find_zero_gap(buf, scan_len, need_bytes, 16u, 16u);
        if (gap != (size_t)-1)
            found = s->eboot_base + rva_lo + (uint64_t)gap;
    }
    free(buf);
    return found;
}

static uint64_t find_zero_code_cave(const Ps5GameSession *s, size_t need_bytes)
{
    /* Pass 1: Preferred gap 0x08F6A600..0x08F6AE00 (clear of weather fix & upper VI-Patches). */
    uint64_t pref = find_zero_code_in_range(s, GTA6_CAVE_PREF_START, GTA6_CAVE_PREF_END, need_bytes);
    if (pref)
        return pref;

    /* Pass 2: Full verified .text tail scan 0x08F6A000..0x08F6C000. */
    uint64_t full = find_zero_code_in_range(s, GTA6_CAVE_SCAN_START, GTA6_CAVE_SCAN_END, need_bytes);
    if (full)
        return full;

    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_VMMAP, s->pid};
    size_t vm_sz = 0;
    if (sysctl(mib, 4, NULL, &vm_sz, NULL, 0) != 0 || vm_sz == 0)
        return 0;
    uint8_t *vm_buf = (uint8_t *)malloc(vm_sz);
    if (!vm_buf)
        return 0;

    uint64_t found = 0;
    const uint64_t img_end = s->eboot_base + GTA6_IMAGE_SIZE;
    if (sysctl(mib, 4, vm_buf, &vm_sz, NULL, 0) == 0) {
        for (size_t off = 0; off < vm_sz && !found;) {
            struct kinfo_vmentry *vm = (struct kinfo_vmentry *)(vm_buf + off);
            if (vm->kve_structsize <= 0)
                break;
            off += (size_t)vm->kve_structsize;
            if (vm->kve_start < s->eboot_base || vm->kve_end > img_end)
                continue;
            if ((vm->kve_protection & KVME_PROT_EXEC) == 0)
                continue;
            uint64_t span = vm->kve_end - vm->kve_start;
            size_t tail = span > 65536u ? 65536u : (size_t)span;
            if (tail < need_bytes + 32u)
                continue;
            uint8_t *tbuf = (uint8_t *)malloc(tail);
            if (!tbuf)
                continue;
            uint64_t tstart = vm->kve_end - tail;
            if (raw_read(s, tstart, tbuf, tail)) {
                size_t gap = ps5_find_zero_gap(tbuf, tail, need_bytes, 16u, 16u);
                if (gap != (size_t)-1)
                    found = tstart + (uint64_t)gap;
            }
            free(tbuf);
        }
    }
    free(vm_buf);
    return found;
}

bool ps5_injector_find_and_attach(Ps5GameSession *s)
{
    static pid_t s_story_pid = -1;
    static uint64_t s_story_since_ms = 0u;

    memset(s, 0, sizeof(*s));
    s->pid = -1;

    if (!find_gta_process(s)) {
        s_story_pid = -1;
        s_story_since_ms = 0u;
        snprintf(s->last_error, sizeof(s->last_error),
                 "Waiting for GTA VI (%s %s).", GTA6_TITLE_ID, GTA6_VERSION_LABEL);
        return false;
    }

    uint64_t got_slot = s->eboot_base + GTA6_GOT_SCE_PAD_READ_STATE;
    uint64_t cur_got = 0;
    if (!raw_read(s, got_slot, &cur_got, sizeof(cur_got)) || cur_got < UINT64_C(0x100000)) {
        set_err(s, "GOT_scePadReadState not resolved yet (0x%llx).", (unsigned long long)cur_got);
        return false;
    }

    uint64_t cave_addr = 0;
    uint64_t shared_addr = 0;
    uint64_t orig_pad = cur_got;
    bool hot_reinject = false;

    /* Clean hot re-injection if GOT already points to our previous SGRD cave */
    if (cur_got >= s->eboot_base && cur_got < s->eboot_base + GTA6_IMAGE_SIZE) {
        uint64_t prev_cave = cur_got - GUARD_CAVE_PAD_HOOK_OFF;
        uint64_t prev_shared_addr = 0;
        if (raw_read(s, prev_cave + GUARD_CAVE_SHARED_IMM_OFF, &prev_shared_addr, sizeof(prev_shared_addr)) &&
            prev_shared_addr >= s->eboot_base + GTA6_BSS_PAD_MIN &&
            prev_shared_addr < s->eboot_base + GTA6_IMAGE_SIZE) {
            GuardShared prev_shared;
            memset(&prev_shared, 0, sizeof(prev_shared));
            if (raw_read(s, prev_shared_addr, &prev_shared, sizeof(prev_shared)) &&
                prev_shared.magic == GUARD_SHARED_MAGIC &&
                prev_shared.orig_pad_read_state != 0 &&
                prev_shared.orig_pad_read_state != cur_got) {
                ilog("Detected previous SGRD cave @ 0x%llx; replacing cleanly.",
                     (unsigned long long)prev_cave);
                uint32_t zero = 0;
                raw_write(s, prev_shared_addr + offsetof(GuardShared, ready), &zero, sizeof(zero));
                raw_write(s, got_slot, &prev_shared.orig_pad_read_state, sizeof(uint64_t));
                usleep(50000);
                orig_pad = prev_shared.orig_pad_read_state;
                if (prev_shared.cave_size >= GUARD_CAVE_BLOB_SIZE)
                    cave_addr = prev_cave;
                shared_addr = prev_shared_addr;
                hot_reinject = true;
            }
        }
    }

    /*
     * Do NOT touch GTA VI memory during boot / loading screen!
     * Wait until story mode free-roam is active (GameStateFlags == 0x30003 and valid CPed*),
     * then settle 2.5s so co-mods (e.g. LeonidaLoader + VI-Patch weather fix) finish patching first.
     */
    if (!hot_reinject) {
        uint32_t gsf = 0;
        uint64_t ped = 0;
        bool rd_ok = raw_read(s, s->eboot_base + GTA6_RVA_GAME_STATE_FLAGS, &gsf, sizeof(gsf)) &&
                     raw_read(s, s->eboot_base + GTA6_RVA_LOCAL_PLAYER_PED, &ped, sizeof(ped));
        if (!rd_ok || gsf != GTA6_GAME_STATE_FREE_ROAM || ped < UINT64_C(0x100000)) {
            if (s_story_pid == s->pid) {
                s_story_pid = -1;
                s_story_since_ms = 0u;
            }
            snprintf(s->last_error, sizeof(s->last_error),
                     "Waiting for story mode (gsf=0x%x ped=0x%llx).",
                     gsf, (unsigned long long)ped);
            return false;
        }

        uint64_t now_ms = mono_ms();
        if (s_story_pid != s->pid) {
            s_story_pid = s->pid;
            s_story_since_ms = now_ms;
            ilog("Story mode active (pid=%d gsf=0x%x ped=0x%llx); settling 2.5s for co-mods...",
                 s->pid, gsf, (unsigned long long)ped);
            snprintf(s->last_error, sizeof(s->last_error),
                     "Settling 2.5s in story mode for co-mods.");
            return false;
        }
        if (now_ms < s_story_since_ms + 2500u) {
            snprintf(s->last_error, sizeof(s->last_error),
                     "Settling 2.5s in story mode for co-mods.");
            return false;
        }

        /* Re-read GOT_scePadReadState after settle so we chain LeonidaLoader cleanly if it hooked. */
        if (!raw_read(s, got_slot, &cur_got, sizeof(cur_got)) || cur_got < UINT64_C(0x100000)) {
            set_err(s, "GOT_scePadReadState unreadable after settle (0x%llx).", (unsigned long long)cur_got);
            return false;
        }
        orig_pad = cur_got;
    }

    ilog("Found GTA VI pid=%d eboot=0x%llx cr3=0x%llx got_pad=0x%llx",
         s->pid, (unsigned long long)s->eboot_base,
         (unsigned long long)s->cr3, (unsigned long long)orig_pad);

    if (!cave_addr) {
        reclaim_detached_cave(s, &shared_addr);
        cave_addr = find_zero_code_cave(s, GUARD_CAVE_BLOB_SIZE);
        if (!cave_addr) {
            set_err(s, "No free %u-byte zero code cave found in eboot.bin.", GUARD_CAVE_BLOB_SIZE);
            return false;
        }
    }
    if (!shared_addr) {
        shared_addr = find_zero_rw_block(s, sizeof(GuardShared));
        if (!shared_addr) {
            set_err(s, "No free %zu-byte zero slot in .bss tail (0x%llx..0x%llx).",
                    sizeof(GuardShared),
                    (unsigned long long)GTA6_BSS_PREF_LO,
                    (unsigned long long)GTA6_BSS_FALLBACK_HI);
            return false;
        }
    }

    ilog("Installing XO cave @ 0x%llx (RVA +0x%llx, %u B), shared @ 0x%llx (RVA +0x%llx, %zu B), origPad=0x%llx",
         (unsigned long long)cave_addr,
         (unsigned long long)(cave_addr - s->eboot_base),
         GUARD_CAVE_BLOB_SIZE,
         (unsigned long long)shared_addr,
         (unsigned long long)(shared_addr - s->eboot_base),
         sizeof(GuardShared),
         (unsigned long long)orig_pad);

    GuardShared init_shared;
    memset(&init_shared, 0, sizeof(init_shared));
    init_shared.magic = GUARD_SHARED_MAGIC;
    init_shared.version = GUARD_CAVE_VERSION;
    init_shared.ready = 1u;
    init_shared.cave_size = GUARD_CAVE_BLOB_SIZE;
    init_shared.cave_addr = cave_addr;
    init_shared.eboot_base = s->eboot_base;
    init_shared.orig_pad_read_state = orig_pad;
    init_shared.primary_pad_handle = -1;

    if (!raw_write(s, shared_addr, &init_shared, sizeof(init_shared))) {
        set_err(s, "Failed writing GuardShared at 0x%llx.", (unsigned long long)shared_addr);
        return false;
    }

    uint8_t *blob = (uint8_t *)malloc(GUARD_CAVE_BLOB_SIZE);
    if (!blob) {
        set_err(s, "Out of memory preparing cave image.");
        return false;
    }
    memcpy(blob, kGuardCaveBlob, GUARD_CAVE_BLOB_SIZE);
    uint64_t expected = GUARD_SHARED_SENTINEL;
    if (memcmp(blob + GUARD_CAVE_SHARED_IMM_OFF, &expected, sizeof(expected)) != 0) {
        free(blob);
        set_err(s, "Internal error: cave sentinel mismatch.");
        return false;
    }
    memcpy(blob + GUARD_CAVE_SHARED_IMM_OFF, &shared_addr, sizeof(shared_addr));

    if (!raw_write(s, cave_addr, blob, GUARD_CAVE_BLOB_SIZE)) {
        free(blob);
        set_err(s, "Failed writing XO cave blob to 0x%llx.", (unsigned long long)cave_addr);
        return false;
    }

    uint8_t *verify = (uint8_t *)malloc(GUARD_CAVE_BLOB_SIZE);
    bool match = verify && raw_read(s, cave_addr, verify, GUARD_CAVE_BLOB_SIZE) &&
                 memcmp(verify, blob, GUARD_CAVE_BLOB_SIZE) == 0;
    free(verify);
    free(blob);
    if (!match) {
        set_err(s, "XO cave read-back verification failed at 0x%llx.", (unsigned long long)cave_addr);
        return false;
    }

    uint64_t hook_addr = cave_addr + GUARD_CAVE_PAD_HOOK_OFF;
    if (!raw_write(s, got_slot, &hook_addr, sizeof(hook_addr))) {
        set_err(s, "Failed patching GOT_scePadReadState.");
        return false;
    }
    uint64_t got_chk = 0;
    if (!raw_read(s, got_slot, &got_chk, sizeof(got_chk)) || got_chk != hook_addr) {
        set_err(s, "GOT_scePadReadState verify failed (got 0x%llx).", (unsigned long long)got_chk);
        return false;
    }

    s->cave_addr = cave_addr;
    s->shared_addr = shared_addr;
    s->orig_pad_read_state = orig_pad;
    s->attached = true;
    ilog("Attached cleanly (XO-safe)! GOT_scePadReadState -> 0x%llx", (unsigned long long)hook_addr);
    return true;
}

void ps5_injector_detach(Ps5GameSession *s)
{
    if (!s || !s->attached)
        return;
    if (ps5_injector_process_alive(s)) {
        uint32_t zero = 0;
        raw_write(s, s->shared_addr + offsetof(GuardShared, ready), &zero, sizeof(zero));
        uint64_t got_slot = s->eboot_base + GTA6_GOT_SCE_PAD_READ_STATE;
        uint64_t cur_got = 0;
        /* Only restore GOT directly if nobody else chained on top of us */
        if (raw_read(s, got_slot, &cur_got, sizeof(cur_got)) &&
            cur_got == s->cave_addr + GUARD_CAVE_PAD_HOOK_OFF) {
            raw_write(s, got_slot, &s->orig_pad_read_state, sizeof(uint64_t));
            usleep(100000);
            uint8_t *zbuf = (uint8_t *)calloc(1, GUARD_CAVE_BLOB_SIZE);
            if (zbuf) {
                raw_write(s, s->cave_addr, zbuf, GUARD_CAVE_BLOB_SIZE);
                free(zbuf);
            }
            GuardShared zshared;
            memset(&zshared, 0, sizeof(zshared));
            raw_write(s, s->shared_addr, &zshared, sizeof(zshared));
            ilog("Restored GOT_scePadReadState -> 0x%llx", (unsigned long long)s->orig_pad_read_state);
        } else {
            /* Another mod (e.g. LeonidaLoader) chained our cave: keep pass-through alive safely */
            ilog("GOT chained by another mod (0x%llx); disarmed ready=0 safely.",
                 (unsigned long long)cur_got);
        }
    }
    s->attached = false;
}

bool ps5_injector_process_alive(const Ps5GameSession *s)
{
    if (!s || s->pid <= 0)
        return false;
    return kill(s->pid, 0) == 0 || errno == EPERM;
}

bool ps5_injector_read_shared(const Ps5GameSession *s, GuardShared *out)
{
    if (!s || !s->attached || !out)
        return false;
    return raw_read(s, s->shared_addr, out, sizeof(*out));
}

bool ps5_injector_read_scratch(const Ps5GameSession *s, uint64_t out[8])
{
    if (!s || !s->attached || !out)
        return false;
    return raw_read(s, s->shared_addr + offsetof(GuardShared, rpc_scratch), out, sizeof(uint64_t) * 8u);
}

bool ps5_injector_write_scratch(const Ps5GameSession *s, const uint64_t in[8])
{
    if (!s || !s->attached || !in)
        return false;
    return raw_write(s, s->shared_addr + offsetof(GuardShared, rpc_scratch), in, sizeof(uint64_t) * 8u);
}

bool ps5_injector_exec_batch(const Ps5GameSession *s, GuardRpcEntry *items,
                             uint32_t count, uint32_t *out_status)
{
    if (!s || !s->attached || !items || count == 0u || count > GUARD_RPC_BATCH_MAX)
        return false;

    uint64_t rpc_addr = s->shared_addr + offsetof(GuardShared, rpc);
    uint32_t hdr[4] = {0, 0, 0, 0}; /* pending, seq, status, count */
    if (!raw_read(s, rpc_addr, hdr, sizeof(hdr)))
        return false;

    for (int wait = 0; wait < 200 && hdr[0] != GUARD_RPC_IDLE; ++wait) {
        usleep(1000);
        if (!raw_read(s, rpc_addr, hdr, sizeof(hdr)))
            return false;
    }
    if (hdr[0] != GUARD_RPC_IDLE)
        return false;

    uint32_t prev_seq = hdr[1];

    /* Write count and items first, then arm pending = GUARD_RPC_BATCH */
    if (!raw_write(s, rpc_addr + offsetof(GuardRpcBatch, count), &count, sizeof(count)))
        return false;
    if (!raw_write(s, rpc_addr + offsetof(GuardRpcBatch, items),
                   items, sizeof(GuardRpcEntry) * count))
        return false;

    uint32_t cmd = GUARD_RPC_BATCH;
    if (!raw_write(s, rpc_addr + offsetof(GuardRpcBatch, pending), &cmd, sizeof(cmd)))
        return false;

    /* Wait up to 400ms for PadReadStateHook to execute batch on the game thread */
    for (int wait = 0; wait < 400; ++wait) {
        usleep(1000);
        if (!raw_read(s, rpc_addr, hdr, sizeof(hdr)))
            return false;
        if (hdr[0] == GUARD_RPC_IDLE && hdr[1] != prev_seq) {
            if (out_status)
                *out_status = hdr[2];
            if (!raw_read(s, rpc_addr + offsetof(GuardRpcBatch, items),
                          items, sizeof(GuardRpcEntry) * count))
                return false;
            return hdr[2] == GUARD_RPC_OK;
        }
    }
    return false;
}

#endif /* __PROSPERO__ */

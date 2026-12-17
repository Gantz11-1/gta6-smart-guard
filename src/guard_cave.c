/*
 * Execute-Only (XO-safe) position-independent code cave for GTA VI PS5
 * (PPSA38500 v01.002.001 / v01.002.002).
 *
 * PS5 .text pages are hardware Execute-Only: any (%rip) data read or .rodata
 * load causes XO_VIOLATION. Every persistent state field and RPC buffer lives
 * in GuardShared (RW .bss), loaded via one patched 64-bit immediate sentinel.
 * scripts/bin2header.py enforces ZERO (%rip) reads at build time.
 */

#include "guard_ipc.h"
#include "gta6_offsets.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SCE_KERNEL_PROT_CPU_READ  0x1u
#define SCE_KERNEL_PROT_CPU_WRITE 0x2u

typedef struct {
    void    *start;
    void    *end;
    uint64_t offset;
    int32_t  protection;
    int32_t  memory_type;
    uint8_t  flags;
    char     name[32];
    uint8_t  pad[7];
} Ps5VirtualQueryInfo;

_Static_assert(sizeof(Ps5VirtualQueryInfo) == 0x48u, "Ps5VirtualQueryInfo size");

typedef struct {
    uint32_t buttons;
    uint8_t  lx, ly;
    uint8_t  rx, ry;
    uint8_t  l2, r2;
    uint8_t  pad0[0x42];
    uint8_t  connected;
    uint8_t  pad1[0x13];
} Ps5PadData;

_Static_assert(offsetof(Ps5PadData, connected) == 0x4Cu, "Ps5PadData.connected offset");

typedef int32_t  (*PadReadStateFn)(int32_t handle, Ps5PadData *data);
typedef int32_t  (*VirtualQueryFn)(const void *addr, int flags, Ps5VirtualQueryInfo *info, size_t size);
typedef void     (*NativeHandlerFn)(ScrNativeCallContext *ctx);

static inline GuardShared *get_shared_ptr(void)
{
    uint64_t addr;
    /* Patched by ps5_injector before writing cave bytes into eboot.bin */
    __asm__("movabsq $0x534D415254475244, %0" : "=r"(addr));
    return (GuardShared *)addr;
}

static __attribute__((noinline))
bool vma_ok(uint64_t base, GuardVmaCache *vc, uint64_t addr, uint64_t len, uint32_t prot)
{
    if (addr < UINT64_C(0x100000) || addr + len < addr)
        return false;
    if (prot == SCE_KERNEL_PROT_CPU_READ) {
        for (uint32_t i = 0u; i < vc->count && i < GUARD_VMA_CACHE_SIZE; ++i) {
            if (addr >= vc->start[i] && addr + len <= vc->end[i])
                return true;
        }
    }
    VirtualQueryFn vq = *(VirtualQueryFn const *)(base + GTA6_GOT_SCE_KERNEL_VQUERY);
    if (!vq)
        return false;
    Ps5VirtualQueryInfo info;
    if (vq((const void *)addr, 0, &info, sizeof(info)) < 0)
        return false;
    uint64_t st = (uint64_t)info.start;
    uint64_t en = (uint64_t)info.end;
    if (((uint32_t)info.protection & prot) != prot || st > addr || en < addr + len)
        return false;
    if (prot == SCE_KERNEL_PROT_CPU_READ) {
        uint32_t idx = (vc->count < GUARD_VMA_CACHE_SIZE)
                           ? vc->count++
                           : (vc->next++ & (GUARD_VMA_CACHE_SIZE - 1u));
        vc->start[idx] = st;
        vc->end[idx] = en;
    }
    return true;
}

static __attribute__((noinline))
uint64_t find_active_scr_thread(GuardShared *s, uint64_t base)
{
    uint64_t map_addr = base + GTA6_RVA_SCR_THREAD_MAP;
    if (!vma_ok(base, &s->vma, map_addr, 16u, SCE_KERNEL_PROT_CPU_READ))
        return 0u;
    uint32_t cap = *(const volatile uint32_t *)map_addr;
    uint64_t entries = *(const volatile uint64_t *)(map_addr + 8u);
    if (cap == 0u || cap > 65536u || entries < UINT64_C(0x100000))
        return 0u;
    if (!vma_ok(base, &s->vma, entries, (uint64_t)cap * 16u, SCE_KERNEL_PROT_CPU_READ))
        return 0u;

    for (uint32_t i = 0u; i < cap; ++i) {
        uint64_t ent_addr = entries + (uint64_t)i * 16u;
        uint32_t tid = *(const uint32_t *)ent_addr;
        uint64_t thr = *(const uint64_t *)(ent_addr + 8u);
        if (tid == 0u || thr < UINT64_C(0x100000))
            continue;
        if (!vma_ok(base, &s->vma, thr, GTA6_SCR_THREAD_STATE_OFF + 4u, SCE_KERNEL_PROT_CPU_READ))
            continue;
        uint8_t state = *(const uint8_t *)(thr + GTA6_SCR_THREAD_STATE_OFF);
        if (state == 7u) /* killed thread */
            continue;
        return thr;
    }
    return 0u;
}

static __attribute__((noinline))
void service_rpc_batch(GuardShared *s, uint64_t base)
{
    if (s->rpc.pending != GUARD_RPC_BATCH)
        return;

    uint32_t batch_status = GUARD_RPC_OK;
    if (!s->in_gameplay) {
        batch_status = GUARD_RPC_ERR_NOT_IN_GAME;
        s->rpc_err_count = s->rpc_err_count + 1u;
        goto finish;
    }

    uint64_t tcb = 0u;
    __asm__ volatile("movq %%fs:0, %0" : "=r"(tcb));
    if (tcb < UINT64_C(0x100000) ||
        !vma_ok(base, &s->vma, tcb - GTA6_PS5_TLS_SCR_HOLDER_OFF, 8u, SCE_KERNEL_PROT_CPU_READ)) {
        batch_status = GUARD_RPC_ERR_NO_TLS;
        s->rpc_err_count = s->rpc_err_count + 1u;
        goto finish;
    }

    uint64_t holder_addr = *(const uint64_t *)(tcb - GTA6_PS5_TLS_SCR_HOLDER_OFF);
    s->last_tls_holder = holder_addr;
    if (!vma_ok(base, &s->vma, holder_addr, 16u,
                SCE_KERNEL_PROT_CPU_READ | SCE_KERNEL_PROT_CPU_WRITE)) {
        batch_status = GUARD_RPC_ERR_NO_TLS;
        s->rpc_err_count = s->rpc_err_count + 1u;
        goto finish;
    }

    volatile uint64_t *holder = (volatile uint64_t *)holder_addr;
    bool borrowed = false;
    if (holder[1] == 0u) {
        uint64_t thr = find_active_scr_thread(s, base);
        if (thr == 0u) {
            batch_status = GUARD_RPC_ERR_NO_THREAD;
            s->rpc_err_count = s->rpc_err_count + 1u;
            goto finish;
        }
        holder[1] = thr;
        s->last_borrowed_thread = thr;
        borrowed = true;
    }

    uint32_t n = s->rpc.count;
    if (n > GUARD_RPC_BATCH_MAX)
        n = GUARD_RPC_BATCH_MAX;

    for (uint32_t i = 0u; i < n; ++i) {
        GuardRpcEntry *e = &s->rpc.items[i];
        uint64_t rva = e->handler_rva;
        if (rva == 0u || rva >= GTA6_IMAGE_SIZE) {
            e->status = GUARD_RPC_ERR_BAD_TARGET;
            s->rpc_err_count = s->rpc_err_count + 1u;
            continue;
        }

        uint32_t argc = e->arg_count;
        if (argc > GUARD_RPC_MAX_ARGS)
            argc = GUARD_RPC_MAX_ARGS;

        uint64_t local_args[GUARD_RPC_MAX_ARGS];
        for (uint32_t a = 0u; a < GUARD_RPC_MAX_ARGS; ++a)
            local_args[a] = (a < argc) ? e->args[a] : 0u;

        uint64_t local_ret[8] __attribute__((aligned(16)));
        for (uint32_t r = 0u; r < 8u; ++r)
            local_ret[r] = 0u;

        ScrNativeCallContext ctx;
        ctx.m_args = local_args;
        ctx.m_return_value = local_ret;
        ctx.m_arg_count = (int32_t)argc;
        ctx.m_reserved = 0u;

        NativeHandlerFn fn = (NativeHandlerFn)(base + rva);
        fn(&ctx);

        for (uint32_t r = 0u; r < 4u; ++r)
            e->ret[r] = local_ret[r];
        e->status = GUARD_RPC_OK;
        s->rpc_ok_count = s->rpc_ok_count + 1u;
    }

    if (borrowed)
        holder[1] = 0u;

finish:
    s->rpc.status = batch_status;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    s->rpc.seq = s->rpc.seq + 1u;
    s->rpc.pending = GUARD_RPC_IDLE;
}

__attribute__((section(".cave.entry"), used))
int32_t PadReadStateHook(int32_t handle, Ps5PadData *data)
{
    GuardShared *s = get_shared_ptr();
    PadReadStateFn orig = (PadReadStateFn)s->orig_pad_read_state;
    if (!orig)
        return -1;

    int32_t rc = orig(handle, data);
    if (!s->ready || s->magic != GUARD_SHARED_MAGIC || !s->eboot_base)
        return rc;

    if (rc == 0 && data && data->connected) {
        int32_t primary = s->primary_pad_handle;
        if (primary < 0) {
            s->primary_pad_handle = handle;
            primary = handle;
        } else if (handle != primary && data->buttons != 0u) {
            s->primary_pad_handle = handle;
            primary = handle;
        }

        if (handle == primary) {
            s->pad_buttons = data->buttons;

            if (__atomic_exchange_n(&s->in_tick, 1u, __ATOMIC_ACQ_REL) != 0u)
                return rc;

            uint64_t base = s->eboot_base;
            uint32_t gsf = *(const volatile uint32_t *)(base + GTA6_RVA_GAME_STATE_FLAGS);
            uint64_t ped = *(const volatile uint64_t *)(base + GTA6_RVA_LOCAL_PLAYER_PED);
            uint64_t veh = *(const volatile uint64_t *)(base + GTA6_RVA_LOCAL_PLAYER_VEH);
            s->local_ped_ptr = ped;
            s->local_veh_ptr = veh;
            s->in_gameplay = (gsf == GTA6_GAME_STATE_FREE_ROAM && ped >= UINT64_C(0x100000)) ? 1u : 0u;

            service_rpc_batch(s, base);

            __atomic_thread_fence(__ATOMIC_SEQ_CST);
            s->frame_seq = s->frame_seq + 1u;
            __atomic_store_n(&s->in_tick, 0u, __ATOMIC_RELEASE);
        }
    }

    return rc;
}

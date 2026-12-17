#ifndef GUARD_IPC_H
#define GUARD_IPC_H

#include <stddef.h>
#include <stdint.h>

/*
 * Shared ABI between SmartGuard.elf (external PS5 daemon) and the
 * XO-safe code cave injected into GTA VI eboot.bin (.text tail).
 */

#define GUARD_SHARED_MAGIC     UINT32_C(0x53475244) /* "SGRD" */
#define GUARD_CAVE_VERSION     UINT32_C(2)
#define GUARD_SHARED_SENTINEL  UINT64_C(0x534D415254475244) /* "SMARTGRD" */

#define GUARD_VMA_CACHE_SIZE   8u
#define GUARD_RPC_MAX_ARGS     12u
#define GUARD_RPC_BATCH_MAX    8u

/* DualSense ScePadData.buttons bitmask constants */
#define PS5_BTN_L1             UINT32_C(0x00000400)
#define PS5_BTN_R1             UINT32_C(0x00000800)
#define PS5_BTN_DPAD_UP        UINT32_C(0x00000010)
#define PS5_BTN_DPAD_RIGHT     UINT32_C(0x00000020)
#define PS5_BTN_DPAD_DOWN      UINT32_C(0x00000040)
#define PS5_BTN_DPAD_LEFT      UINT32_C(0x00000080)

/*
 * Verified GTA VI (RAGE 9) 24-byte native call context.
 * Confirmed against RAGEngineer/GTAVI-Native-Database (MIT) and x86-64 stubs.
 */
typedef struct {
    uint64_t *m_args;         /* +0x00: pointer to 64-bit arg slots */
    void     *m_return_value; /* +0x08: pointer to 16-byte aligned return buffer */
    int32_t   m_arg_count;    /* +0x10: total 64-bit slots pushed */
    uint32_t  m_reserved;     /* +0x14 */
} ScrNativeCallContext;

_Static_assert(sizeof(ScrNativeCallContext) == 24u, "ScrNativeCallContext must be 24 bytes");
_Static_assert(offsetof(ScrNativeCallContext, m_args) == 0x00u, "m_args offset");
_Static_assert(offsetof(ScrNativeCallContext, m_return_value) == 0x08u, "m_return_value offset");
_Static_assert(offsetof(ScrNativeCallContext, m_arg_count) == 0x10u, "m_arg_count offset");

typedef enum {
    GUARD_RPC_IDLE   = 0u,
    GUARD_RPC_BATCH  = 1u,
} GuardRpcCmd;

typedef enum {
    GUARD_RPC_OK              = 0u,
    GUARD_RPC_ERR_NOT_IN_GAME = 1u,
    GUARD_RPC_ERR_NO_TLS      = 2u,
    GUARD_RPC_ERR_NO_THREAD   = 3u,
    GUARD_RPC_ERR_BAD_TARGET  = 4u,
} GuardRpcStatus;

typedef struct {
    uint32_t count;
    uint32_t next;
    uint64_t start[GUARD_VMA_CACHE_SIZE];
    uint64_t end[GUARD_VMA_CACHE_SIZE];
} GuardVmaCache;

typedef struct {
    uint64_t handler_rva;               /* native handler RVA relative to eboot_base */
    uint32_t arg_count;                 /* number of 64-bit slots (<= GUARD_RPC_MAX_ARGS) */
    uint32_t status;                    /* GuardRpcStatus written by cave */
    uint64_t args[GUARD_RPC_MAX_ARGS];  /* input 64-bit slots */
    uint64_t ret[4];                    /* 32-byte return copy written by cave */
} GuardRpcEntry;

typedef struct {
    volatile uint32_t pending;          /* 0 = idle, 1 = batch queued */
    volatile uint32_t seq;              /* incremented by cave after batch completes */
    volatile uint32_t status;           /* overall GuardRpcStatus */
    uint32_t          count;            /* 1..GUARD_RPC_BATCH_MAX */
    GuardRpcEntry     items[GUARD_RPC_BATCH_MAX];
} GuardRpcBatch;

/*
 * Lives in verified-zero .bss page padding inside eboot.bin (RVA >= 0x0E7C5500).
 * All cave state, diagnostics, RPC buffers, and scratch out-params live here.
 */
typedef struct {
    uint32_t          magic;                /* +0x00: GUARD_SHARED_MAGIC */
    uint32_t          version;              /* +0x04: GUARD_CAVE_VERSION */
    volatile uint32_t ready;                /* +0x08: 1 = active, 0 = disarm */
    uint32_t          cave_size;            /* +0x0C */
    uint64_t          cave_addr;            /* +0x10 */
    uint64_t          eboot_base;           /* +0x18 */
    uint64_t          orig_pad_read_state;  /* +0x20 */

    volatile uint32_t in_tick;              /* atomic re-entrancy guard */
    volatile uint32_t frame_seq;            /* incremented every primary pad poll */
    volatile uint32_t in_gameplay;          /* 1 when GameStateFlags == FREE_ROAM && ped != NULL */
    volatile uint32_t pad_buttons;          /* latest buttons from primary pad */
    volatile int32_t  primary_pad_handle;   /* -1 until first connected pad */
    uint32_t          _pad0;
    volatile uint64_t local_ped_ptr;        /* latest CPed* */
    volatile uint64_t local_veh_ptr;        /* latest CVehicle* */

    /* Diagnostics for runtime verification on PS5 */
    volatile uint64_t last_tls_holder;
    volatile uint64_t last_borrowed_thread;
    volatile uint32_t rpc_ok_count;
    volatile uint32_t rpc_err_count;

    GuardVmaCache     vma;

    /* 64-byte in-game RW scratch area for native out-pointers (GET_GROUP_SIZE, aim target) */
    uint64_t          rpc_scratch[8];

    GuardRpcBatch     rpc;
} GuardShared;

_Static_assert(offsetof(GuardShared, magic) == 0x00u, "magic offset");
_Static_assert(offsetof(GuardShared, ready) == 0x08u, "ready offset");
_Static_assert(sizeof(GuardShared) <= 0x600u, "GuardShared must fit in 1536 bytes of .bss tail padding");

#endif /* GUARD_IPC_H */

#ifndef PS5_INJECTOR_H
#define PS5_INJECTOR_H

#include "guard_ipc.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __PROSPERO__
#include <sys/types.h>
#else
typedef int32_t pid_t;
#endif

typedef struct {
    pid_t    pid;
    uint64_t eboot_base;
    uint64_t cr3;
    uint64_t dmap;
    uint64_t cave_addr;
    uint64_t shared_addr;
    uint64_t orig_pad_read_state;
    bool     attached;
    char     last_error[256];
} Ps5GameSession;

/* Pure helper tested on host */
size_t ps5_find_zero_gap(const uint8_t *buf, size_t buf_len,
                         size_t need_bytes, size_t align, size_t margin_bytes);

#ifdef __PROSPERO__
void ps5_injector_set_log(void (*log_fn)(const char *fmt, ...));
void ps5_injector_terminate_previous(const char *comm_name);
bool ps5_injector_find_and_attach(Ps5GameSession *s);
void ps5_injector_detach(Ps5GameSession *s);
bool ps5_injector_process_alive(const Ps5GameSession *s);
bool ps5_injector_read_shared(const Ps5GameSession *s, GuardShared *out);
bool ps5_injector_read_scratch(const Ps5GameSession *s, uint64_t out[8]);
bool ps5_injector_write_scratch(const Ps5GameSession *s, const uint64_t in[8]);
bool ps5_injector_exec_batch(const Ps5GameSession *s, GuardRpcEntry *items,
                             uint32_t count, uint32_t *out_status);
#endif

#endif /* PS5_INJECTOR_H */

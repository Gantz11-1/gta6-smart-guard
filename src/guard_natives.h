#ifndef GUARD_NATIVES_H
#define GUARD_NATIVES_H

#include "guard_logic.h"
#include "ps5_injector.h"

#ifdef __PROSPERO__
typedef struct {
    const Ps5GameSession *sess;
    void (*log_fn)(const char *fmt, ...);
    uint32_t last_batch_status;
    uint32_t failed_calls;
} GuardNativeCtx;

void guard_natives_bind(GuardOps *ops, GuardNativeCtx *nctx,
                        const Ps5GameSession *sess,
                        void (*log_fn)(const char *fmt, ...));
#endif

#endif /* GUARD_NATIVES_H */

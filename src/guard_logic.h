#ifndef GUARD_LOGIC_H
#define GUARD_LOGIC_H

#include "guard_config.h"
#include <stdbool.h>
#include <stdint.h>

#define GUARD_MAX_TRACKED 12

typedef struct {
    uint64_t lo;
    uint64_t hi;
} GuardGuid;

typedef struct {
    float x;
    float y;
    float z;
} GuardVec3;

static inline bool guard_guid_valid(GuardGuid g)
{
    return g.lo != 0u || g.hi != 0u;
}

static inline bool guard_guid_eq(GuardGuid a, GuardGuid b)
{
    return a.lo == b.lo && a.hi == b.hi;
}

static inline GuardGuid guard_guid_null(void)
{
    GuardGuid g = {0u, 0u};
    return g;
}

/*
 * Platform-independent native operation table.
 * Implemented by guard_natives.c on PS5 and mocked in tests/test_guard_logic.c.
 */
typedef struct {
    void *ctx;

    GuardGuid (*player_ped_id)(void *ctx);
    GuardGuid (*get_ped_group_index)(void *ctx, GuardGuid ped);
    int       (*get_group_size)(void *ctx, GuardGuid group);
    GuardGuid (*get_ped_as_group_member)(void *ctx, GuardGuid group, int idx);
    bool      (*is_ped_group_member)(void *ctx, GuardGuid ped, GuardGuid group);
    void      (*set_group_separation_range)(void *ctx, GuardGuid group, float range);
    void      (*set_group_formation)(void *ctx, GuardGuid group, int formation, float spacing_m);

    bool      (*does_entity_exist)(void *ctx, GuardGuid e);
    bool      (*is_entity_a_ped)(void *ctx, GuardGuid e);
    bool      (*is_entity_dead)(void *ctx, GuardGuid e);
    bool      (*is_ped_dead_or_dying)(void *ctx, GuardGuid ped);
    bool      (*is_ped_on_foot)(void *ctx, GuardGuid ped);
    bool      (*is_ped_ragdoll)(void *ctx, GuardGuid ped);
    bool      (*is_ped_shooting)(void *ctx, GuardGuid ped);
    bool      (*is_ped_in_combat)(void *ctx, GuardGuid ped);
    bool      (*is_ped_sitting_in_any_vehicle)(void *ctx, GuardGuid ped);
    bool      (*is_ped_getting_into_vehicle)(void *ctx, GuardGuid ped);
    GuardGuid (*get_vehicle_ped_is_using)(void *ctx, GuardGuid ped);

    /* [v1.1] Damage / attacker detection */
    bool      (*has_entity_been_damaged_by_any_ped)(void *ctx, GuardGuid e);
    bool      (*has_entity_been_damaged_by_entity)(void *ctx, GuardGuid victim, GuardGuid attacker);
    void      (*clear_entity_last_damage)(void *ctx, GuardGuid e);
    GuardGuid (*get_melee_target_for_ped)(void *ctx, GuardGuid ped);
    bool      (*get_closest_ped)(void *ctx, GuardVec3 pos, float radius, GuardGuid *out_ped);

    /* [v1.1] Health, 6-zone armour & defensive combat movement */
    int32_t   (*get_entity_health)(void *ctx, GuardGuid e);
    int32_t   (*get_ped_max_health)(void *ctx, GuardGuid ped);
    void      (*set_entity_health)(void *ctx, GuardGuid e, int32_t hp);
    float     (*get_ped_total_armour)(void *ctx, GuardGuid ped);
    void      (*set_ped_total_armour)(void *ctx, GuardGuid ped, float total_armour);
    void      (*set_ped_combat_movement)(void *ctx, GuardGuid ped, int32_t movement);

    /* [v1.1] Drive-by weapon switching */
    uint32_t  (*get_current_ped_weapon)(void *ctx, GuardGuid ped);
    uint32_t  (*get_best_driveby_weapon)(void *ctx, GuardGuid ped);
    uint32_t  (*get_best_ped_weapon)(void *ctx, GuardGuid ped);
    void      (*set_current_ped_weapon)(void *ctx, GuardGuid ped, uint32_t wpn_hash);

    /* [v1.1] Camera visibility check for offscreen catch-up TP */
    bool      (*is_sphere_visible)(void *ctx, GuardVec3 pos, float radius);

    int       (*get_vehicle_max_passengers)(void *ctx, GuardGuid veh);
    bool      (*is_vehicle_seat_free)(void *ctx, GuardGuid veh, int seat);
    float     (*get_entity_speed)(void *ctx, GuardGuid e);
    GuardVec3 (*get_entity_coords)(void *ctx, GuardGuid e);
    GuardVec3 (*get_offset_from_entity_world)(void *ctx, GuardGuid e, GuardVec3 offset);
    void      (*set_entity_coords_no_offset)(void *ctx, GuardGuid e, GuardVec3 pos);

    bool      (*is_player_free_aiming)(void *ctx);
    bool      (*get_player_target_entity)(void *ctx, GuardGuid *out_target);

    /* Batched combat/cover/config-flag upgrade for a single bodyguard */
    void      (*apply_guard_profile)(void *ctx, GuardGuid ped, GuardGuid group,
                                     int preferred_seat, const GuardConfig *cfg);
    void      (*register_hated_targets)(void *ctx, GuardGuid ped, float radius);
    void      (*task_combat_ped)(void *ctx, GuardGuid ped, GuardGuid target);
    void      (*task_enter_vehicle)(void *ctx, GuardGuid ped, GuardGuid veh,
                                    int timeout_ms, int seat, float speed);
    void      (*warp_ped_into_vehicle)(void *ctx, GuardGuid ped, GuardGuid veh, int seat);
    void      (*task_leave_vehicle)(void *ctx, GuardGuid ped, GuardGuid veh);
    void      (*task_go_to_entity)(void *ctx, GuardGuid ped, GuardGuid target);
    void      (*clear_ped_tasks)(void *ctx, GuardGuid ped);

    void      (*log_event)(void *ctx, const char *fmt, ...);
} GuardOps;

typedef struct {
    bool      active;
    GuardGuid ped;
    bool      profile_applied;
    uint64_t  last_profile_ms;
    int       assigned_seat;

    GuardGuid enter_veh;
    uint64_t  enter_started_ms;
    uint64_t  last_warp_ms;
    uint64_t  last_leave_ms;

    bool      has_last_pos;
    GuardVec3 last_pos;
    uint32_t  stuck_ms;
    uint64_t  last_tp_ms;

    GuardGuid last_focus_target;
    uint64_t  last_focus_ms;
    uint64_t  last_leash_ms;

    /* [v1.1] Survival & weapon state */
    bool      defensive_mode;
    int32_t   last_hp;
    uint64_t  last_combat_ms;
    uint64_t  last_health_check_ms;
    uint64_t  last_regen_ms;

    bool      in_driveby_weapon_mode;
    uint32_t  saved_foot_weapon;
} GuardSlot;

typedef struct {
    GuardGuid last_group;
    uint64_t  last_group_cfg_ms;
    uint64_t  last_hated_scan_ms;
    uint64_t  last_tick_ms;

    bool      prev_player_in_veh;
    GuardGuid last_player_veh;
    int32_t   last_player_hp;

    GuardSlot slots[GUARD_MAX_TRACKED];

    /* Cumulative telemetry counters */
    uint32_t  active_guard_count;
    uint32_t  upgrades_applied;
    uint32_t  vehicle_warps;
    uint32_t  vehicle_dismounts;
    uint32_t  distance_teleports;
    uint32_t  unstuck_teleports;
    uint32_t  offscreen_teleports;
    uint32_t  focus_orders;
    uint32_t  defend_orders;
    uint32_t  defensive_switches;
    uint32_t  regen_ticks;
    uint32_t  weapon_switches;
    uint32_t  leash_recalls;
} GuardRuntime;

void guard_runtime_init(GuardRuntime *rt);
void guard_runtime_tick(GuardRuntime *rt, const GuardConfig *cfg,
                        const GuardOps *ops, uint64_t now_ms);

#endif /* GUARD_LOGIC_H */

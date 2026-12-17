#include "guard_config.h"
#include "guard_logic.h"
#include "ps5_injector.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    GuardGuid guid;
    bool      exists;
    bool      is_ped;
    bool      dead;
    bool      in_group;
    bool      in_veh;
    bool      entering_veh;
    bool      in_combat;
    bool      ragdoll;
    bool      shooting;
    GuardGuid veh;
    GuardVec3 pos;
} MockEntity;

typedef struct {
    GuardGuid  player;
    GuardGuid  group;
    GuardGuid  player_veh;
    int        veh_max_pass;
    bool       seat_free[8];
    float      veh_speed;

    bool       player_aiming;
    GuardGuid  aim_target;

    MockEntity ents[16];
    int        ent_count;
    GuardGuid  members[8];
    int        member_count;

    /* Recorded calls */
    int        profile_calls;
    int        last_preferred_seat;
    int        combat_calls;
    GuardGuid  last_combat_target;
    int        enter_veh_calls;
    int        last_enter_seat;
    int        warp_veh_calls;
    int        last_warp_seat;
    int        leave_veh_calls;
    int        tp_calls;
    GuardVec3  last_tp_pos;
    int        go_to_calls;
    int        clear_tasks_calls;
    float      last_sep_range;
} MockWorld;

static MockEntity *find_ent(MockWorld *w, GuardGuid g)
{
    for (int i = 0; i < w->ent_count; ++i) {
        if (guard_guid_eq(w->ents[i].guid, g))
            return &w->ents[i];
    }
    return NULL;
}

static GuardGuid m_player_ped_id(void *ctx) { return ((MockWorld *)ctx)->player; }
static GuardGuid m_get_ped_group_index(void *ctx, GuardGuid p) { (void)p; return ((MockWorld *)ctx)->group; }
static int m_get_group_size(void *ctx, GuardGuid g) { (void)g; return ((MockWorld *)ctx)->member_count; }
static GuardGuid m_get_ped_as_group_member(void *ctx, GuardGuid g, int idx)
{
    (void)g;
    MockWorld *w = (MockWorld *)ctx;
    if (idx < 0 || idx >= w->member_count)
        return guard_guid_null();
    return w->members[idx];
}
static bool m_is_ped_group_member(void *ctx, GuardGuid p, GuardGuid g)
{
    (void)g;
    MockEntity *e = find_ent((MockWorld *)ctx, p);
    return e && e->in_group;
}
static void m_set_group_sep(void *ctx, GuardGuid g, float r) { (void)g; ((MockWorld *)ctx)->last_sep_range = r; }
static bool m_exists(void *ctx, GuardGuid g) { MockEntity *e = find_ent((MockWorld *)ctx, g); return e && e->exists; }
static bool m_is_ped(void *ctx, GuardGuid g) { MockEntity *e = find_ent((MockWorld *)ctx, g); return e && e->is_ped; }
static bool m_is_dead(void *ctx, GuardGuid g) { MockEntity *e = find_ent((MockWorld *)ctx, g); return !e || e->dead; }
static bool m_is_dying(void *ctx, GuardGuid g) { return m_is_dead(ctx, g); }
static bool m_on_foot(void *ctx, GuardGuid g) { MockEntity *e = find_ent((MockWorld *)ctx, g); return e && !e->in_veh; }
static bool m_ragdoll(void *ctx, GuardGuid g) { MockEntity *e = find_ent((MockWorld *)ctx, g); return e && e->ragdoll; }
static bool m_shooting(void *ctx, GuardGuid g) { MockEntity *e = find_ent((MockWorld *)ctx, g); return e && e->shooting; }
static bool m_in_combat(void *ctx, GuardGuid g) { MockEntity *e = find_ent((MockWorld *)ctx, g); return e && e->in_combat; }
static bool m_in_veh(void *ctx, GuardGuid g) { MockEntity *e = find_ent((MockWorld *)ctx, g); return e && e->in_veh; }
static bool m_entering(void *ctx, GuardGuid g) { MockEntity *e = find_ent((MockWorld *)ctx, g); return e && e->entering_veh; }
static GuardGuid m_get_veh(void *ctx, GuardGuid g)
{
    MockEntity *e = find_ent((MockWorld *)ctx, g);
    return (e && e->in_veh) ? e->veh : guard_guid_null();
}
static int m_max_pass(void *ctx, GuardGuid v) { (void)v; return ((MockWorld *)ctx)->veh_max_pass; }
static bool m_seat_free(void *ctx, GuardGuid v, int seat)
{
    (void)v;
    MockWorld *w = (MockWorld *)ctx;
    if (seat < 0 || seat >= 8)
        return false;
    return w->seat_free[seat];
}
static float m_speed(void *ctx, GuardGuid e) { (void)e; return ((MockWorld *)ctx)->veh_speed; }
static GuardVec3 m_coords(void *ctx, GuardGuid g)
{
    MockEntity *e = find_ent((MockWorld *)ctx, g);
    if (e)
        return e->pos;
    GuardVec3 z = {0, 0, 0};
    return z;
}
static GuardVec3 m_offset(void *ctx, GuardGuid g, GuardVec3 off)
{
    GuardVec3 base = m_coords(ctx, g);
    GuardVec3 out = {base.x + off.x, base.y + off.y, base.z + off.z};
    return out;
}
static void m_set_coords(void *ctx, GuardGuid g, GuardVec3 pos)
{
    MockWorld *w = (MockWorld *)ctx;
    w->tp_calls++;
    w->last_tp_pos = pos;
    MockEntity *e = find_ent(w, g);
    if (e)
        e->pos = pos;
}
static bool m_aiming(void *ctx) { return ((MockWorld *)ctx)->player_aiming; }
static bool m_target_ent(void *ctx, GuardGuid *out)
{
    MockWorld *w = (MockWorld *)ctx;
    if (!guard_guid_valid(w->aim_target))
        return false;
    *out = w->aim_target;
    return true;
}
static void m_apply_profile(void *ctx, GuardGuid ped, GuardGuid group, int seat, const GuardConfig *cfg)
{
    (void)ped;
    (void)group;
    (void)cfg;
    MockWorld *w = (MockWorld *)ctx;
    w->profile_calls++;
    w->last_preferred_seat = seat;
}
static void m_reg_hated(void *ctx, GuardGuid ped, float r) { (void)ctx; (void)ped; (void)r; }
static void m_combat_ped(void *ctx, GuardGuid ped, GuardGuid tgt)
{
    (void)ped;
    MockWorld *w = (MockWorld *)ctx;
    w->combat_calls++;
    w->last_combat_target = tgt;
}
static void m_enter_veh(void *ctx, GuardGuid ped, GuardGuid veh, int timeout, int seat, float spd)
{
    (void)veh; (void)timeout; (void)spd;
    MockWorld *w = (MockWorld *)ctx;
    w->enter_veh_calls++;
    w->last_enter_seat = seat;
    MockEntity *e = find_ent(w, ped);
    if (e)
        e->entering_veh = true;
}
static void m_warp_veh(void *ctx, GuardGuid ped, GuardGuid veh, int seat)
{
    MockWorld *w = (MockWorld *)ctx;
    w->warp_veh_calls++;
    w->last_warp_seat = seat;
    if (seat >= 0 && seat < 8)
        w->seat_free[seat] = false;
    MockEntity *e = find_ent(w, ped);
    if (e) {
        e->in_veh = true;
        e->entering_veh = false;
        e->veh = veh;
    }
}
static void m_leave_veh(void *ctx, GuardGuid ped, GuardGuid veh)
{
    (void)veh;
    MockWorld *w = (MockWorld *)ctx;
    w->leave_veh_calls++;
    MockEntity *e = find_ent(w, ped);
    if (e) {
        e->in_veh = false;
        e->veh = guard_guid_null();
    }
}
static void m_go_to(void *ctx, GuardGuid ped, GuardGuid tgt) { (void)ped; (void)tgt; ((MockWorld *)ctx)->go_to_calls++; }
static void m_clear(void *ctx, GuardGuid ped) { (void)ped; ((MockWorld *)ctx)->clear_tasks_calls++; }

static void bind_mock(GuardOps *ops, MockWorld *w)
{
    memset(ops, 0, sizeof(*ops));
    ops->ctx = w;
    ops->player_ped_id = m_player_ped_id;
    ops->get_ped_group_index = m_get_ped_group_index;
    ops->get_group_size = m_get_group_size;
    ops->get_ped_as_group_member = m_get_ped_as_group_member;
    ops->is_ped_group_member = m_is_ped_group_member;
    ops->set_group_separation_range = m_set_group_sep;
    ops->does_entity_exist = m_exists;
    ops->is_entity_a_ped = m_is_ped;
    ops->is_entity_dead = m_is_dead;
    ops->is_ped_dead_or_dying = m_is_dying;
    ops->is_ped_on_foot = m_on_foot;
    ops->is_ped_ragdoll = m_ragdoll;
    ops->is_ped_shooting = m_shooting;
    ops->is_ped_in_combat = m_in_combat;
    ops->is_ped_sitting_in_any_vehicle = m_in_veh;
    ops->is_ped_getting_into_vehicle = m_entering;
    ops->get_vehicle_ped_is_using = m_get_veh;
    ops->get_vehicle_max_passengers = m_max_pass;
    ops->is_vehicle_seat_free = m_seat_free;
    ops->get_entity_speed = m_speed;
    ops->get_entity_coords = m_coords;
    ops->get_offset_from_entity_world = m_offset;
    ops->set_entity_coords_no_offset = m_set_coords;
    ops->is_player_free_aiming = m_aiming;
    ops->get_player_target_entity = m_target_ent;
    ops->apply_guard_profile = m_apply_profile;
    ops->register_hated_targets = m_reg_hated;
    ops->task_combat_ped = m_combat_ped;
    ops->task_enter_vehicle = m_enter_veh;
    ops->warp_ped_into_vehicle = m_warp_veh;
    ops->task_leave_vehicle = m_leave_veh;
    ops->task_go_to_entity = m_go_to;
    ops->clear_ped_tasks = m_clear;
}

static void init_world(MockWorld *w)
{
    memset(w, 0, sizeof(*w));
    w->player = (GuardGuid){100u, 1u};
    w->group  = (GuardGuid){200u, 2u};
    w->player_veh = (GuardGuid){300u, 3u};
    w->veh_max_pass = 3;
    for (int i = 0; i < 3; ++i)
        w->seat_free[i] = true;

    /* Player entity */
    w->ents[0].guid = w->player;
    w->ents[0].exists = true;
    w->ents[0].is_ped = true;
    w->ents[0].in_group = true;
    w->ents[0].pos = (GuardVec3){0.0f, 0.0f, 10.0f};

    /* Guard 0 */
    w->ents[1].guid = (GuardGuid){101u, 1u};
    w->ents[1].exists = true;
    w->ents[1].is_ped = true;
    w->ents[1].in_group = true;
    w->ents[1].pos = (GuardVec3){2.0f, -2.0f, 10.0f};

    /* Guard 1 */
    w->ents[2].guid = (GuardGuid){102u, 1u};
    w->ents[2].exists = true;
    w->ents[2].is_ped = true;
    w->ents[2].in_group = true;
    w->ents[2].pos = (GuardVec3){-2.0f, -2.0f, 10.0f};

    /* Hostile NPC */
    w->ents[3].guid = (GuardGuid){500u, 5u};
    w->ents[3].exists = true;
    w->ents[3].is_ped = true;
    w->ents[3].in_group = false;
    w->ents[3].pos = (GuardVec3){15.0f, 0.0f, 10.0f};

    w->ent_count = 4;
    w->members[0] = w->ents[1].guid;
    w->members[1] = w->ents[2].guid;
    w->member_count = 2;
}

static void test_profile_and_focus_fire(void)
{
    MockWorld w;
    init_world(&w);
    GuardOps ops;
    bind_mock(&ops, &w);
    GuardConfig cfg;
    guard_config_defaults(&cfg);
    GuardRuntime rt;
    guard_runtime_init(&rt);

    /* Tick 1: should upgrade both guards and configure separation range */
    guard_runtime_tick(&rt, &cfg, &ops, 1000u);
    assert(rt.active_guard_count == 2u);
    assert(w.profile_calls == 2);
    assert(w.last_preferred_seat == 1);
    assert(w.last_sep_range == 150.0f);
    assert(w.combat_calls == 0);

    /* Player shoots while targeting a friendly guard -> must NOT fire on ally! */
    w.ents[0].shooting = true;
    w.aim_target = w.ents[1].guid;
    guard_runtime_tick(&rt, &cfg, &ops, 1200u);
    assert(w.combat_calls == 0);

    /* Player shoots while targeting hostile NPC -> both guards focus fire! */
    w.aim_target = w.ents[3].guid;
    guard_runtime_tick(&rt, &cfg, &ops, 1400u);
    assert(w.combat_calls == 2);
    assert(guard_guid_eq(w.last_combat_target, w.ents[3].guid));
    printf("[PASS] test_profile_and_focus_fire\n");
}

static void test_vehicle_boarding_warp_and_dismount(void)
{
    MockWorld w;
    init_world(&w);
    GuardOps ops;
    bind_mock(&ops, &w);
    GuardConfig cfg;
    guard_config_defaults(&cfg);
    GuardRuntime rt;
    guard_runtime_init(&rt);

    /* Player enters stationary car -> guards begin normal sprint boarding (seat 0 & 1) */
    w.ents[0].in_veh = true;
    w.ents[0].veh = w.player_veh;
    w.veh_speed = 0.0f;
    guard_runtime_tick(&rt, &cfg, &ops, 1000u);
    assert(w.enter_veh_calls == 2);
    assert(w.warp_veh_calls == 0);

    /* Player floors the gas (> 8 m/s) -> both guards instantly warp into seats 0 & 1 */
    w.veh_speed = 12.0f;
    guard_runtime_tick(&rt, &cfg, &ops, 1400u);
    assert(w.warp_veh_calls == 2);
    assert(w.ents[1].in_veh && w.ents[2].in_veh);

    /* Player exits car -> synced dismount commands both guards out */
    w.ents[0].in_veh = false;
    w.ents[0].veh = guard_guid_null();
    w.veh_speed = 0.0f;
    guard_runtime_tick(&rt, &cfg, &ops, 2000u);
    assert(w.leave_veh_calls == 2);
    assert(!w.ents[1].in_veh && !w.ents[2].in_veh);
    printf("[PASS] test_vehicle_boarding_warp_and_dismount\n");
}

static void test_distance_and_wall_unstuck_tp(void)
{
    MockWorld w;
    init_world(&w);
    GuardOps ops;
    bind_mock(&ops, &w);
    GuardConfig cfg;
    guard_config_defaults(&cfg);
    GuardRuntime rt;
    guard_runtime_init(&rt);

    /* Guard 0 is 50m away -> immediate distance catch-up teleport behind player */
    w.ents[1].pos = (GuardVec3){50.0f, 0.0f, 10.0f};
    /* Guard 1 is 15m away -> mid-range, will be tested for wall-stuck */
    w.ents[2].pos = (GuardVec3){15.0f, 0.0f, 10.0f};

    guard_runtime_tick(&rt, &cfg, &ops, 1000u);
    assert(rt.distance_teleports == 1u);
    assert(rt.unstuck_teleports == 0u);

    /* Keep guard 1 frozen at 15m for 5 seconds (25 ticks * 200ms) -> wall-unstuck triggers */
    for (uint64_t t = 1200u; t <= 6200u; t += 200u)
        guard_runtime_tick(&rt, &cfg, &ops, t);
    assert(rt.unstuck_teleports == 1u);
    assert(fabsf(w.ents[2].pos.x - 0.0f) < 5.0f);
    printf("[PASS] test_distance_and_wall_unstuck_tp\n");
}

static void test_config_and_zero_gap_scanner(void)
{
    GuardConfig cfg;
    guard_config_defaults(&cfg);
    guard_config_parse_text(&cfg,
        "# custom\n"
        "accuracy = 99\n"
        "assist_on_aim = 1\n"
        "foot_tp_dist_m = 45.5\n"
        "veh_warp_speed_mps = 6.5\n");
    assert(cfg.accuracy == 99);
    assert(cfg.assist_on_aim == true);
    assert(fabsf(cfg.foot_tp_dist_m - 45.5f) < 0.01f);
    assert(fabsf(cfg.veh_warp_speed_mps - 6.5f) < 0.01f);

    uint8_t buf[256];
    memset(buf, 0xCC, sizeof(buf));
    memset(buf + 64, 0x00, 128);
    size_t gap = ps5_find_zero_gap(buf, sizeof(buf), 64u, 16u, 16u);
    assert(gap == 80u);
    printf("[PASS] test_config_and_zero_gap_scanner\n");
}

int main(void)
{
    test_profile_and_focus_fire();
    test_vehicle_boarding_warp_and_dismount();
    test_distance_and_wall_unstuck_tp();
    test_config_and_zero_gap_scanner();
    printf("All SmartGuard host tests PASSED!\n");
    return 0;
}

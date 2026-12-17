#include "gta6_offsets.h"
#include "guard_config.h"
#include "guard_ipc.h"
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
    int32_t   hp;
    int32_t   max_hp;
    float     armour;
    int32_t   combat_movement;
    uint32_t  cur_weapon;
    uint32_t  driveby_weapon;
    uint32_t  best_weapon;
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

    /* v1.1 mock world triggers */
    bool       player_damaged_by_any_ped;
    GuardGuid  player_damager;
    GuardGuid  player_melee_target;
    GuardGuid  closest_ped;
    bool       near_rear_visible; /* makes candidate #0 visible to test offscreen selection */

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
    int        clear_dmg_calls;
    int        formation_calls;
    int        last_formation;
    float      last_formation_spacing;
    int        movement_calls;
    int        weapon_set_calls;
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
static void m_set_group_form(void *ctx, GuardGuid g, int f, float sp)
{
    (void)g;
    MockWorld *w = (MockWorld *)ctx;
    w->formation_calls++;
    w->last_formation = f;
    w->last_formation_spacing = sp;
}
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
static bool m_damaged_any(void *ctx, GuardGuid e)
{
    MockWorld *w = (MockWorld *)ctx;
    return guard_guid_eq(e, w->player) && w->player_damaged_by_any_ped;
}
static bool m_damaged_by(void *ctx, GuardGuid victim, GuardGuid attacker)
{
    MockWorld *w = (MockWorld *)ctx;
    return guard_guid_eq(victim, w->player) && guard_guid_eq(attacker, w->player_damager);
}
static void m_clear_dmg(void *ctx, GuardGuid e)
{
    MockWorld *w = (MockWorld *)ctx;
    w->clear_dmg_calls++;
    if (guard_guid_eq(e, w->player)) {
        w->player_damaged_by_any_ped = false;
        w->player_damager = guard_guid_null();
    }
}
static GuardGuid m_melee_target(void *ctx, GuardGuid ped)
{
    MockWorld *w = (MockWorld *)ctx;
    return guard_guid_eq(ped, w->player) ? w->player_melee_target : guard_guid_null();
}
static bool m_closest_ped(void *ctx, GuardVec3 pos, float r, GuardGuid *out)
{
    (void)pos; (void)r;
    MockWorld *w = (MockWorld *)ctx;
    if (!guard_guid_valid(w->closest_ped))
        return false;
    *out = w->closest_ped;
    return true;
}
static int32_t m_get_hp(void *ctx, GuardGuid g)
{
    MockEntity *e = find_ent((MockWorld *)ctx, g);
    return e ? e->hp : 0;
}
static int32_t m_get_max_hp(void *ctx, GuardGuid g)
{
    MockEntity *e = find_ent((MockWorld *)ctx, g);
    return (e && e->max_hp > 0) ? e->max_hp : 200;
}
static void m_set_hp(void *ctx, GuardGuid g, int32_t hp)
{
    MockEntity *e = find_ent((MockWorld *)ctx, g);
    if (e)
        e->hp = hp;
}
static float m_get_armour(void *ctx, GuardGuid g)
{
    MockEntity *e = find_ent((MockWorld *)ctx, g);
    return e ? e->armour : 0.0f;
}
static void m_set_armour(void *ctx, GuardGuid g, float arm)
{
    MockEntity *e = find_ent((MockWorld *)ctx, g);
    if (e)
        e->armour = arm;
}
static void m_set_movement(void *ctx, GuardGuid g, int32_t mv)
{
    MockWorld *w = (MockWorld *)ctx;
    w->movement_calls++;
    MockEntity *e = find_ent(w, g);
    if (e)
        e->combat_movement = mv;
}
static uint32_t m_cur_wpn(void *ctx, GuardGuid g)
{
    MockEntity *e = find_ent((MockWorld *)ctx, g);
    return e ? e->cur_weapon : 0u;
}
static uint32_t m_best_db_wpn(void *ctx, GuardGuid g)
{
    MockEntity *e = find_ent((MockWorld *)ctx, g);
    return e ? e->driveby_weapon : 0u;
}
static uint32_t m_best_wpn(void *ctx, GuardGuid g)
{
    MockEntity *e = find_ent((MockWorld *)ctx, g);
    return e ? e->best_weapon : 0u;
}
static void m_set_wpn(void *ctx, GuardGuid g, uint32_t h)
{
    MockWorld *w = (MockWorld *)ctx;
    w->weapon_set_calls++;
    MockEntity *e = find_ent(w, g);
    if (e)
        e->cur_weapon = h;
}
static bool m_sphere_visible(void *ctx, GuardVec3 pos, float r)
{
    (void)r;
    MockWorld *w = (MockWorld *)ctx;
    /* When near_rear_visible is set, positions with y > -4.5 are treated as inside camera view */
    if (w->near_rear_visible && pos.y > -4.5f)
        return true;
    return false;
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
    (void)group;
    MockWorld *w = (MockWorld *)ctx;
    w->profile_calls++;
    w->last_preferred_seat = seat;
    MockEntity *e = find_ent(w, ped);
    if (e && cfg)
        e->combat_movement = cfg->combat_movement;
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
    ops->set_group_formation = m_set_group_form;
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
    ops->has_entity_been_damaged_by_any_ped = m_damaged_any;
    ops->has_entity_been_damaged_by_entity = m_damaged_by;
    ops->clear_entity_last_damage = m_clear_dmg;
    ops->get_melee_target_for_ped = m_melee_target;
    ops->get_closest_ped = m_closest_ped;
    ops->get_entity_health = m_get_hp;
    ops->get_ped_max_health = m_get_max_hp;
    ops->set_entity_health = m_set_hp;
    ops->get_ped_total_armour = m_get_armour;
    ops->set_ped_total_armour = m_set_armour;
    ops->set_ped_combat_movement = m_set_movement;
    ops->get_current_ped_weapon = m_cur_wpn;
    ops->get_best_driveby_weapon = m_best_db_wpn;
    ops->get_best_ped_weapon = m_best_wpn;
    ops->set_current_ped_weapon = m_set_wpn;
    ops->is_sphere_visible = m_sphere_visible;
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
    w->ents[0].hp = 200;
    w->ents[0].max_hp = 200;
    w->ents[0].pos = (GuardVec3){0.0f, 0.0f, 10.0f};

    /* Guard 0 */
    w->ents[1].guid = (GuardGuid){101u, 1u};
    w->ents[1].exists = true;
    w->ents[1].is_ped = true;
    w->ents[1].in_group = true;
    w->ents[1].hp = 200;
    w->ents[1].max_hp = 200;
    w->ents[1].armour = 100.0f;
    w->ents[1].cur_weapon = 0x11112222u;
    w->ents[1].best_weapon = 0x11112222u;
    w->ents[1].driveby_weapon = 0x33334444u;
    w->ents[1].pos = (GuardVec3){2.0f, -2.0f, 10.0f};

    /* Guard 1 */
    w->ents[2].guid = (GuardGuid){102u, 1u};
    w->ents[2].exists = true;
    w->ents[2].is_ped = true;
    w->ents[2].in_group = true;
    w->ents[2].hp = 200;
    w->ents[2].max_hp = 200;
    w->ents[2].armour = 100.0f;
    w->ents[2].cur_weapon = 0x11112222u;
    w->ents[2].best_weapon = 0x11112222u;
    w->ents[2].driveby_weapon = 0x55556666u;
    w->ents[2].pos = (GuardVec3){-2.0f, -2.0f, 10.0f};

    /* Hostile NPC */
    w->ents[3].guid = (GuardGuid){500u, 5u};
    w->ents[3].exists = true;
    w->ents[3].is_ped = true;
    w->ents[3].in_group = false;
    w->ents[3].hp = 200;
    w->ents[3].max_hp = 200;
    w->ents[3].pos = (GuardVec3){15.0f, 0.0f, 10.0f};

    /* Innocent Bystander */
    w->ents[4].guid = (GuardGuid){600u, 6u};
    w->ents[4].exists = true;
    w->ents[4].is_ped = true;
    w->ents[4].in_group = false;
    w->ents[4].hp = 200;
    w->ents[4].max_hp = 200;
    w->ents[4].pos = (GuardVec3){6.0f, 0.0f, 10.0f};

    w->ent_count = 5;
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

    w.ents[0].in_veh = true;
    w.ents[0].veh = w.player_veh;
    w.veh_speed = 0.0f;
    guard_runtime_tick(&rt, &cfg, &ops, 1000u);
    assert(w.enter_veh_calls == 2);
    assert(w.warp_veh_calls == 0);

    w.veh_speed = 12.0f;
    guard_runtime_tick(&rt, &cfg, &ops, 1400u);
    assert(w.warp_veh_calls == 2);
    assert(w.ents[1].in_veh && w.ents[2].in_veh);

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

    w.ents[1].pos = (GuardVec3){50.0f, 0.0f, 10.0f};
    w.ents[2].pos = (GuardVec3){15.0f, 0.0f, 10.0f};

    guard_runtime_tick(&rt, &cfg, &ops, 1000u);
    assert(rt.distance_teleports == 1u);
    assert(rt.unstuck_teleports == 0u);

    for (uint64_t t = 1200u; t <= 6200u; t += 200u)
        guard_runtime_tick(&rt, &cfg, &ops, t);
    assert(rt.unstuck_teleports == 1u);
    assert(fabsf(w.ents[2].pos.x - 0.0f) < 10.0f);
    printf("[PASS] test_distance_and_wall_unstuck_tp\n");
}

static void test_config_and_zero_gap_scanner(void)
{
    GuardConfig cfg;
    guard_config_defaults(&cfg);
    guard_config_parse_text(&cfg,
        "# custom v1.1\n"
        "accuracy = 99\n"
        "assist_on_aim = 1\n"
        "defend_player_on_hit = 0\n"
        "low_hp_defensive_pct = 50\n"
        "regen_out_of_combat = 0\n"
        "auto_driveby_weapon = 0\n"
        "group_formation = 1\n"
        "formation_spacing_m = 3.5\n"
        "offscreen_tp_only = 0\n"
        "foot_tp_dist_m = 45.5\n"
        "veh_warp_speed_mps = 6.5\n");
    assert(cfg.accuracy == 99);
    assert(cfg.assist_on_aim == true);
    assert(cfg.defend_player_on_hit == false);
    assert(cfg.low_hp_defensive_pct == 50);
    assert(cfg.regen_out_of_combat == false);
    assert(cfg.auto_driveby_weapon == false);
    assert(cfg.group_formation == 1);
    assert(fabsf(cfg.formation_spacing_m - 3.5f) < 0.01f);
    assert(cfg.offscreen_tp_only == false);
    assert(fabsf(cfg.foot_tp_dist_m - 45.5f) < 0.01f);
    assert(fabsf(cfg.veh_warp_speed_mps - 6.5f) < 0.01f);

    uint8_t buf[256];
    memset(buf, 0xCC, sizeof(buf));
    memset(buf + 64, 0x00, 128);
    size_t gap = ps5_find_zero_gap(buf, sizeof(buf), 64u, 16u, 16u);
    assert(gap == 80u);
    printf("[PASS] test_config_and_zero_gap_scanner\n");
}

/* [v1.1 #1] Auto-defend when player is hit, while ignoring innocent bystanders */
static void test_defend_player_on_hit(void)
{
    MockWorld w;
    init_world(&w);
    GuardOps ops;
    bind_mock(&ops, &w);
    GuardConfig cfg;
    guard_config_defaults(&cfg);
    GuardRuntime rt;
    guard_runtime_init(&rt);

    /* Case A: player damaged, but closest ped is an innocent bystander -> must NOT attack bystander */
    w.player_damaged_by_any_ped = true;
    w.closest_ped = w.ents[4].guid;
    w.player_damager = guard_guid_null();
    guard_runtime_tick(&rt, &cfg, &ops, 1000u);
    assert(w.clear_dmg_calls == 1);
    assert(rt.defend_orders == 0u);

    /* Case B: player ambushed by hostile NPC -> both guards counter-attack immediately */
    w.player_damaged_by_any_ped = true;
    w.closest_ped = w.ents[3].guid;
    w.player_damager = w.ents[3].guid;
    guard_runtime_tick(&rt, &cfg, &ops, 1400u);
    assert(w.clear_dmg_calls == 2);
    assert(rt.defend_orders == 2u);
    assert(guard_guid_eq(w.last_combat_target, w.ents[3].guid));
    printf("[PASS] test_defend_player_on_hit\n");
}

/* [v1.1 #2] Low-HP defensive cover switch + out-of-combat HP & 6-zone armour regen + recovery */
static void test_low_hp_defensive_and_regen(void)
{
    MockWorld w;
    init_world(&w);
    GuardOps ops;
    bind_mock(&ops, &w);
    GuardConfig cfg;
    guard_config_defaults(&cfg);
    GuardRuntime rt;
    guard_runtime_init(&rt);

    /* Guard 0 injured to 70/200 (35% <= 40%) and armour 20 while in combat */
    w.ents[1].in_combat = true;
    w.ents[1].hp = 70;
    w.ents[1].armour = 20.0f;
    guard_runtime_tick(&rt, &cfg, &ops, 1000u);
    assert(rt.defensive_switches == 1u);
    assert(w.ents[1].combat_movement == 1);
    assert(rt.regen_ticks == 0u);

    /* Combat ends at t=1200; for 4 seconds must NOT regen yet */
    w.ents[1].in_combat = false;
    guard_runtime_tick(&rt, &cfg, &ops, 4000u);
    assert(w.ents[1].hp == 70);
    assert(rt.regen_ticks == 0u);

    /* Advance past 5s delay -> gradual HP & armour regen brings guard back >= 65% and restores offense */
    for (uint64_t t = 6500u; t <= 16500u; t += 1000u)
        guard_runtime_tick(&rt, &cfg, &ops, t);
    assert(rt.regen_ticks >= 4u);
    assert(w.ents[1].hp > 150);
    assert(w.ents[1].armour > 70.0f);
    assert(w.ents[1].combat_movement == cfg.combat_movement);
    printf("[PASS] test_low_hp_defensive_and_regen\n");
}

/* [v1.1 #4] Auto-switch to SMG/pistol in vehicle & restore saved primary weapon on foot */
static void test_auto_driveby_weapon_switch(void)
{
    MockWorld w;
    init_world(&w);
    GuardOps ops;
    bind_mock(&ops, &w);
    GuardConfig cfg;
    guard_config_defaults(&cfg);
    GuardRuntime rt;
    guard_runtime_init(&rt);

    /* Player drives fast -> guards warp in and auto-equip their drive-by SMGs */
    w.ents[0].in_veh = true;
    w.ents[0].veh = w.player_veh;
    w.veh_speed = 14.0f;
    guard_runtime_tick(&rt, &cfg, &ops, 1000u);
    assert(w.ents[1].cur_weapon == 0x33334444u);
    assert(w.ents[2].cur_weapon == 0x55556666u);
    assert(rt.weapon_switches == 2u);

    /* Player exits -> guards dismount, next on-foot tick restores saved primary rifles */
    w.ents[0].in_veh = false;
    w.ents[0].veh = guard_guid_null();
    w.veh_speed = 0.0f;
    guard_runtime_tick(&rt, &cfg, &ops, 1600u);
    guard_runtime_tick(&rt, &cfg, &ops, 2000u);
    assert(w.ents[1].cur_weapon == 0x11112222u);
    assert(w.ents[2].cur_weapon == 0x11112222u);
    assert(rt.weapon_switches == 4u);
    printf("[PASS] test_auto_driveby_weapon_switch\n");
}

/* [v1.1 #5] Flank formation setup & offscreen-first teleport spot selection */
static void test_flank_formation_and_offscreen_tp(void)
{
    MockWorld w;
    init_world(&w);
    GuardOps ops;
    bind_mock(&ops, &w);
    GuardConfig cfg;
    guard_config_defaults(&cfg);
    GuardRuntime rt;
    guard_runtime_init(&rt);

    /* Near rear spot (y > -4.5) is visible to camera; deep rear flank (y <= -6.0) is hidden */
    w.near_rear_visible = true;
    w.ents[1].pos = (GuardVec3){55.0f, 0.0f, 10.0f};
    guard_runtime_tick(&rt, &cfg, &ops, 1000u);

    assert(w.formation_calls == 1);
    assert(w.last_formation == 3);
    assert(fabsf(w.last_formation_spacing - 2.5f) < 0.01f);
    assert(rt.distance_teleports == 1u);
    assert(rt.offscreen_teleports == 1u);
    /* Must have chosen deep rear flank (y <= -5.5), skipping visible candidate #0 */
    assert(w.last_tp_pos.y <= -5.5f);
    printf("[PASS] test_flank_formation_and_offscreen_tp\n");
}

/* [v1.2] Guard against .bss global overwrite & LeonidaLoader/VI-Patch cave collision */
static void test_memory_layout_coexistence(void)
{
    /* Real GTA VI .bss globals end at RVA 0x0E7C54E8; never allocate below 0x0E7C5500. */
    assert(GTA6_BSS_PAD_MIN >= UINT64_C(0x0E7C54E8));
    assert(GTA6_BSS_PREF_LO >= UINT64_C(0x0E7C56D0)); /* above VI-Patch hidden settings */
    assert(GTA6_BSS_PREF_HI <= UINT64_C(0x0E7C6000)); /* below VI-Patch custom radio */
    assert(sizeof(GuardShared) <= 0x600u);

    /* Simulate 0x0E7C5700..0x0E7C6000 with gta6-flying-cars occupying 0x0E7C5D00..0x0E7C5F80 */
    size_t bss_span = (size_t)(GTA6_BSS_PREF_HI - GTA6_BSS_PREF_LO);
    uint8_t bss_buf[0x900];
    assert(bss_span == sizeof(bss_buf));
    memset(bss_buf, 0x00, sizeof(bss_buf));
    memset(bss_buf + (0x0E7C5D00u - 0x0E7C5700u), 0x46, 0x280u); /* flying-cars FlightShared */
    size_t bss_off = ps5_find_zero_gap(bss_buf, sizeof(bss_buf), sizeof(GuardShared), 16u, 16u);
    assert(bss_off != (size_t)-1);
    assert(GTA6_BSS_PREF_LO + bss_off >= UINT64_C(0x0E7C5710));
    assert(GTA6_BSS_PREF_LO + bss_off + sizeof(GuardShared) <= UINT64_C(0x0E7C5D00));

    /* Preferred .text cave must start strictly past VI-Patch weather fix (0x08F6A400..0x08F6A5FA) */
    assert(GTA6_CAVE_PREF_START >= UINT64_C(0x08F6A600));
    assert(GTA6_CAVE_PREF_END <= UINT64_C(0x08F6AE00));
    assert(GTA6_CAVE_PREF_END - GTA6_CAVE_PREF_START >= 0x800u);
    printf("[PASS] test_memory_layout_coexistence (GuardShared=%zu B)\n", sizeof(GuardShared));
}

int main(void)
{
    test_profile_and_focus_fire();
    test_vehicle_boarding_warp_and_dismount();
    test_distance_and_wall_unstuck_tp();
    test_config_and_zero_gap_scanner();
    test_defend_player_on_hit();
    test_low_hp_defensive_and_regen();
    test_auto_driveby_weapon_switch();
    test_flank_formation_and_offscreen_tp();
    test_memory_layout_coexistence();
    printf("All 9 SmartGuard v1.2 host tests PASSED!\n");
    return 0;
}

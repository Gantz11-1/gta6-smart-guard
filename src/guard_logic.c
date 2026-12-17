#include "guard_logic.h"
#include "gta6_offsets.h"
#include <stddef.h>
#include <string.h>

#define PROFILE_REFRESH_MS      15000u
#define GROUP_CFG_REFRESH_MS    10000u
#define HATED_SCAN_INTERVAL_MS   2000u
#define HEALTH_CHECK_INTERVAL_MS  600u
#define REGEN_DELAY_MS           5000u
#define REGEN_STEP_MS            1000u
#define WARP_COOLDOWN_MS         1200u
#define LEAVE_COOLDOWN_MS        2000u
#define TP_COOLDOWN_MS           2500u
#define FOCUS_COOLDOWN_MS        1200u
#define LEASH_COOLDOWN_MS        2000u
#define STUCK_MOVE_EPS_M         0.60f

static float pure_sqrtf(float x)
{
    if (x <= 0.0f)
        return 0.0f;
    uint32_t i = 0u;
    memcpy(&i, &x, sizeof(i));
    i = (i >> 1) + UINT32_C(0x1FC00000);
    float y = 0.0f;
    memcpy(&y, &i, sizeof(y));
    y = 0.5f * (y + x / y);
    y = 0.5f * (y + x / y);
    y = 0.5f * (y + x / y);
    y = 0.5f * (y + x / y);
    return y;
}

static float dist3(GuardVec3 a, GuardVec3 b)
{
    float dx = a.x - b.x;
    float dy = a.y - b.y;
    float dz = a.z - b.z;
    return pure_sqrtf(dx * dx + dy * dy + dz * dz);
}

void guard_runtime_init(GuardRuntime *rt)
{
    if (!rt)
        return;
    memset(rt, 0, sizeof(*rt));
    for (int i = 0; i < GUARD_MAX_TRACKED; ++i)
        rt->slots[i].assigned_seat = -1;
}

static GuardSlot *find_or_alloc_slot(GuardRuntime *rt, GuardGuid ped)
{
    int free_idx = -1;
    for (int i = 0; i < GUARD_MAX_TRACKED; ++i) {
        if (rt->slots[i].active && guard_guid_eq(rt->slots[i].ped, ped))
            return &rt->slots[i];
        if (!rt->slots[i].active && free_idx < 0)
            free_idx = i;
    }
    if (free_idx < 0)
        return NULL;
    GuardSlot *s = &rt->slots[free_idx];
    memset(s, 0, sizeof(*s));
    s->active = true;
    s->ped = ped;
    s->assigned_seat = -1;
    return s;
}

static bool guid_in_list(const GuardGuid *list, int count, GuardGuid g)
{
    for (int i = 0; i < count; ++i) {
        if (guard_guid_eq(list[i], g))
            return true;
    }
    return false;
}

static bool is_valid_hostile_ped(const GuardOps *ops, GuardGuid cand,
                                 GuardGuid player, GuardGuid group)
{
    if (!guard_guid_valid(cand) || guard_guid_eq(cand, player))
        return false;
    if (!ops->does_entity_exist(ops->ctx, cand) ||
        !ops->is_entity_a_ped(ops->ctx, cand) ||
        ops->is_entity_dead(ops->ctx, cand) ||
        ops->is_ped_group_member(ops->ctx, cand, group))
        return false;
    return true;
}

/* [v1.1 #5] Flank-offset & offscreen-first teleport behind/beside player. */
static void teleport_guard_behind_player(GuardRuntime *rt, const GuardConfig *cfg,
                                         const GuardOps *ops, GuardGuid guard,
                                         GuardGuid player, int idx)
{
    float sp = cfg->formation_spacing_m;
    if (sp < 1.2f)
        sp = 1.2f;
    int row = idx / 2;
    float side = (idx % 2 == 0) ? -1.0f : 1.0f;

    GuardVec3 offsets[4];
    /* 0: Near rear flank */
    offsets[0].x = side * sp;
    offsets[0].y = -(3.0f + (float)row * sp);
    offsets[0].z = 0.25f;
    /* 1: Deep rear flank */
    offsets[1].x = side * (sp + 1.2f);
    offsets[1].y = -(6.0f + (float)row * sp);
    offsets[1].z = 0.25f;
    /* 2: Wide lateral blind-spot */
    offsets[2].x = side * (sp + 3.5f);
    offsets[2].y = -1.2f - (float)row * 1.2f;
    offsets[2].z = 0.25f;
    /* 3: Opposite forward diagonal (when player camera is looking backward) */
    offsets[3].x = -side * (sp + 1.5f);
    offsets[3].y = 5.5f + (float)row * 1.5f;
    offsets[3].z = 0.25f;

    GuardVec3 world[4];
    for (int k = 0; k < 4; ++k)
        world[k] = ops->get_offset_from_entity_world(ops->ctx, player, offsets[k]);

    GuardVec3 dest = world[0];
    if (cfg->offscreen_tp_only && ops->is_sphere_visible) {
        bool found_hidden = false;
        for (int k = 0; k < 4; ++k) {
            if (!ops->is_sphere_visible(ops->ctx, world[k], 1.0f)) {
                dest = world[k];
                found_hidden = true;
                rt->offscreen_teleports++;
                break;
            }
        }
        if (!found_hidden)
            dest = world[1]; /* fallback to deep flank rear so guard is never stranded */
    }

    ops->clear_ped_tasks(ops->ctx, guard);
    ops->set_entity_coords_no_offset(ops->ctx, guard, dest);
    ops->task_go_to_entity(ops->ctx, guard, player);
}

/* [v1.1 #4] Auto-switch to SMG/Pistol inside vehicles and restore primary weapon on foot. */
static void update_guard_driveby_weapon(GuardRuntime *rt, const GuardConfig *cfg,
                                        const GuardOps *ops, GuardSlot *s,
                                        GuardGuid g, bool in_vehicle, int idx)
{
    if (!cfg->auto_driveby_weapon || !ops->set_current_ped_weapon)
        return;

    if (in_vehicle) {
        if (!s->in_driveby_weapon_mode) {
            uint32_t cur = ops->get_current_ped_weapon ? ops->get_current_ped_weapon(ops->ctx, g) : 0u;
            if (cur != 0u && cur != GTA6_WEAPON_UNARMED)
                s->saved_foot_weapon = cur;

            uint32_t db = ops->get_best_driveby_weapon ? ops->get_best_driveby_weapon(ops->ctx, g) : 0u;
            if (db != 0u && db != GTA6_WEAPON_UNARMED && db != cur) {
                ops->set_current_ped_weapon(ops->ctx, g, db);
                rt->weapon_switches++;
                if (ops->log_event) {
                    ops->log_event(ops->ctx, "Drive-by weapon switch guard #%d -> 0x%08x", idx, db);
                }
            }
            s->in_driveby_weapon_mode = true;
        }
    } else {
        if (s->in_driveby_weapon_mode) {
            uint32_t restore = s->saved_foot_weapon;
            if ((restore == 0u || restore == GTA6_WEAPON_UNARMED) && ops->get_best_ped_weapon)
                restore = ops->get_best_ped_weapon(ops->ctx, g);
            if (restore != 0u && restore != GTA6_WEAPON_UNARMED) {
                ops->set_current_ped_weapon(ops->ctx, g, restore);
                rt->weapon_switches++;
                if (ops->log_event) {
                    ops->log_event(ops->ctx, "On-foot weapon restore guard #%d -> 0x%08x", idx, restore);
                }
            }
            s->in_driveby_weapon_mode = false;
        }
    }
}

/* [v1.1 #2] Low-HP defensive cover switch + out-of-combat gradual health & 6-zone armour regen. */
static void update_guard_survival(GuardRuntime *rt, const GuardConfig *cfg,
                                  const GuardOps *ops, GuardSlot *s,
                                  GuardGuid g, bool in_combat, uint64_t now_ms, int idx)
{
    if (!ops->get_entity_health)
        return;

    if (in_combat)
        s->last_combat_ms = now_ms;

    if (s->last_health_check_ms != 0u && now_ms - s->last_health_check_ms < HEALTH_CHECK_INTERVAL_MS)
        return;
    s->last_health_check_ms = now_ms;

    int32_t hp = ops->get_entity_health(ops->ctx, g);
    int32_t max_hp = ops->get_ped_max_health ? ops->get_ped_max_health(ops->ctx, g) : 200;
    if (max_hp <= 0)
        max_hp = 200;

    if (s->last_hp > 0 && hp < s->last_hp)
        s->last_combat_ms = now_ms;
    if (s->last_combat_ms == 0u)
        s->last_combat_ms = now_ms;

    /* Low-HP defensive cover transition with hysteresis */
    if (cfg->low_hp_defensive_pct > 0 && ops->set_ped_combat_movement && hp > 0) {
        int hp_pct = (int)((int64_t)hp * 100 / max_hp);
        if (!s->defensive_mode && hp_pct <= cfg->low_hp_defensive_pct) {
            ops->set_ped_combat_movement(ops->ctx, g, 1); /* Defensive cover */
            s->defensive_mode = true;
            rt->defensive_switches++;
            if (ops->log_event) {
                ops->log_event(ops->ctx, "Guard #%d low HP (%d/%d = %d%%) -> defensive cover",
                               idx, hp, max_hp, hp_pct);
            }
        } else if (s->defensive_mode) {
            int recover_pct = cfg->low_hp_defensive_pct + 25;
            if (recover_pct > 85)
                recover_pct = 85;
            if (hp_pct >= recover_pct) {
                ops->set_ped_combat_movement(ops->ctx, g, cfg->combat_movement);
                s->defensive_mode = false;
                if (ops->log_event) {
                    ops->log_event(ops->ctx, "Guard #%d recovered (%d%%) -> normal combat movement",
                                   idx, hp_pct);
                }
            }
        }
    }

    /* Out-of-combat gradual health & 6-zone armour regeneration */
    if (cfg->regen_out_of_combat && !in_combat && hp > 0 &&
        now_ms >= s->last_combat_ms + REGEN_DELAY_MS &&
        (s->last_regen_ms == 0u || now_ms - s->last_regen_ms >= REGEN_STEP_MS)) {
        bool did_regen = false;
        if (hp < max_hp && ops->set_entity_health) {
            int32_t step = max_hp / 10;
            if (step < 10)
                step = 10;
            int32_t next_hp = hp + step;
            if (next_hp > max_hp)
                next_hp = max_hp;
            ops->set_entity_health(ops->ctx, g, next_hp);
            hp = next_hp;
            did_regen = true;
        }
        if (ops->get_ped_total_armour && ops->set_ped_total_armour) {
            float arm = ops->get_ped_total_armour(ops->ctx, g);
            if (arm < 99.0f) {
                float next_arm = arm + 15.0f;
                if (next_arm > 100.0f)
                    next_arm = 100.0f;
                ops->set_ped_total_armour(ops->ctx, g, next_arm);
                did_regen = true;
            }
        }
        if (did_regen) {
            s->last_regen_ms = now_ms;
            rt->regen_ticks++;
        }
    }

    s->last_hp = hp;
}

/* [v1.1 #1] Detect if player was damaged by a hostile ped and identify attacker. */
static GuardGuid detect_player_attacker(GuardRuntime *rt, const GuardConfig *cfg,
                                        const GuardOps *ops, GuardGuid player,
                                        GuardGuid group, GuardVec3 player_pos,
                                        uint64_t now_ms)
{
    if (!cfg->defend_player_on_hit)
        return guard_guid_null();

    bool player_hit = false;
    if (ops->has_entity_been_damaged_by_any_ped &&
        ops->has_entity_been_damaged_by_any_ped(ops->ctx, player)) {
        player_hit = true;
    }
    if (ops->get_entity_health) {
        int32_t p_hp = ops->get_entity_health(ops->ctx, player);
        if (rt->last_player_hp > 0 && p_hp > 0 && p_hp < rt->last_player_hp)
            player_hit = true;
        rt->last_player_hp = p_hp;
    }

    if (!player_hit)
        return guard_guid_null();

    /* Immediately refresh game threat awareness around the player */
    ops->register_hated_targets(ops->ctx, player, 60.0f);
    rt->last_hated_scan_ms = now_ms;

    GuardGuid attacker = guard_guid_null();
    if (ops->get_melee_target_for_ped) {
        GuardGuid melee = ops->get_melee_target_for_ped(ops->ctx, player);
        if (is_valid_hostile_ped(ops, melee, player, group))
            attacker = melee;
    }

    if (!guard_guid_valid(attacker) && ops->get_closest_ped) {
        GuardGuid cand = guard_guid_null();
        if (ops->get_closest_ped(ops->ctx, player_pos, 45.0f, &cand) &&
            is_valid_hostile_ped(ops, cand, player, group)) {
            bool confirmed_hostile = false;
            if (ops->has_entity_been_damaged_by_entity &&
                ops->has_entity_been_damaged_by_entity(ops->ctx, player, cand)) {
                confirmed_hostile = true;
            } else if (ops->is_ped_shooting(ops->ctx, cand) ||
                       ops->is_ped_in_combat(ops->ctx, cand)) {
                confirmed_hostile = true;
            }
            if (confirmed_hostile)
                attacker = cand;
        }
    }

    if (ops->clear_entity_last_damage)
        ops->clear_entity_last_damage(ops->ctx, player);

    return attacker;
}

void guard_runtime_tick(GuardRuntime *rt, const GuardConfig *cfg,
                        const GuardOps *ops, uint64_t now_ms)
{
    if (!rt || !cfg || !ops || !cfg->enabled)
        return;

    uint32_t dt_ms = cfg->tick_ms;
    if (rt->last_tick_ms != 0u && now_ms > rt->last_tick_ms) {
        uint64_t diff = now_ms - rt->last_tick_ms;
        if (diff > 2000u)
            diff = 2000u;
        dt_ms = (uint32_t)diff;
    }
    rt->last_tick_ms = now_ms;

    GuardGuid player = ops->player_ped_id(ops->ctx);
    if (!guard_guid_valid(player) || ops->is_entity_dead(ops->ctx, player))
        return;

    GuardGuid group = ops->get_ped_group_index(ops->ctx, player);
    if (!guard_guid_valid(group)) {
        rt->active_guard_count = 0u;
        return;
    }

    if (!guard_guid_eq(group, rt->last_group) ||
        rt->last_group_cfg_ms == 0u ||
        now_ms - rt->last_group_cfg_ms >= GROUP_CFG_REFRESH_MS) {
        ops->set_group_separation_range(ops->ctx, group, 150.0f);
        if (ops->set_group_formation) {
            ops->set_group_formation(ops->ctx, group,
                                     cfg->group_formation, cfg->formation_spacing_m);
        }
        rt->last_group = group;
        rt->last_group_cfg_ms = now_ms;
    }

    /* 1. Discover alive bodyguards in the player's group (probe 0..max(size, 8)-1). */
    int reported = ops->get_group_size(ops->ctx, group);
    int probe_max = reported > 8 ? reported : 8;
    if (probe_max > GUARD_MAX_TRACKED)
        probe_max = GUARD_MAX_TRACKED;

    GuardGuid guards[GUARD_MAX_TRACKED];
    int guard_count = 0;
    for (int i = 0; i < probe_max && guard_count < GUARD_MAX_TRACKED; ++i) {
        GuardGuid m = ops->get_ped_as_group_member(ops->ctx, group, i);
        if (!guard_guid_valid(m) || guard_guid_eq(m, player))
            continue;
        if (guid_in_list(guards, guard_count, m))
            continue;
        if (!ops->does_entity_exist(ops->ctx, m) ||
            !ops->is_entity_a_ped(ops->ctx, m) ||
            ops->is_entity_dead(ops->ctx, m) ||
            ops->is_ped_dead_or_dying(ops->ctx, m))
            continue;
        guards[guard_count++] = m;
    }

    /* Drop stale tracking slots no longer in the active group. */
    for (int i = 0; i < GUARD_MAX_TRACKED; ++i) {
        if (rt->slots[i].active && !guid_in_list(guards, guard_count, rt->slots[i].ped)) {
            rt->slots[i].active = false;
            rt->slots[i].assigned_seat = -1;
        }
    }

    rt->active_guard_count = (uint32_t)guard_count;
    if (guard_count == 0)
        return;

    /* 2. Apply partner-grade combat/cover/config-flag profile to new or due guards. */
    for (int i = 0; i < guard_count; ++i) {
        GuardSlot *s = find_or_alloc_slot(rt, guards[i]);
        if (!s)
            continue;
        if (!s->profile_applied || (now_ms - s->last_profile_ms >= PROFILE_REFRESH_MS)) {
            GuardConfig eff_cfg = *cfg;
            if (s->defensive_mode)
                eff_cfg.combat_movement = 1; /* preserve low-HP cover posture */
            ops->apply_guard_profile(ops->ctx, guards[i], group, i, &eff_cfg);
            s->profile_applied = true;
            s->last_profile_ms = now_ms;
            rt->upgrades_applied++;
            if (ops->log_event) {
                ops->log_event(ops->ctx, "Upgraded guard #%d (guid=0x%llx:%llx seat=%d)",
                               i, (unsigned long long)guards[i].lo,
                               (unsigned long long)guards[i].hi, i);
            }
        }
    }

    /* 3. Periodic threat scan, player focus-fire, and [v1.1 #1] auto-defend attacker detection. */
    GuardVec3 player_pos = ops->get_entity_coords(ops->ctx, player);

    if (rt->last_hated_scan_ms == 0u || now_ms - rt->last_hated_scan_ms >= HATED_SCAN_INTERVAL_MS) {
        ops->register_hated_targets(ops->ctx, player, 60.0f);
        rt->last_hated_scan_ms = now_ms;
    }

    GuardGuid focus_target = guard_guid_null();
    bool focus_from_defend = false;
    bool want_focus = false;
    if (cfg->assist_on_aim && ops->is_player_free_aiming(ops->ctx))
        want_focus = true;
    else if (cfg->assist_on_shoot && ops->is_ped_shooting(ops->ctx, player))
        want_focus = true;

    if (want_focus) {
        GuardGuid cand = guard_guid_null();
        if (ops->get_player_target_entity(ops->ctx, &cand) &&
            is_valid_hostile_ped(ops, cand, player, group)) {
            focus_target = cand;
        }
    }

    GuardGuid attacker = detect_player_attacker(rt, cfg, ops, player, group, player_pos, now_ms);
    if (!guard_guid_valid(focus_target) && guard_guid_valid(attacker)) {
        focus_target = attacker;
        focus_from_defend = true;
    }

    /* 4. Check player vehicle state. */
    bool player_in_veh = ops->is_ped_sitting_in_any_vehicle(ops->ctx, player);
    GuardGuid player_veh = player_in_veh ? ops->get_vehicle_ped_is_using(ops->ctx, player) : guard_guid_null();
    if (!guard_guid_valid(player_veh))
        player_in_veh = false;

    bool player_on_foot = !player_in_veh && ops->is_ped_on_foot(ops->ctx, player);
    bool player_ragdoll = ops->is_ped_ragdoll(ops->ctx, player);

    /* 5A. Player IS inside a vehicle: fast passenger boarding + anti-drop warp + drive-by weapon. */
    if (player_in_veh) {
        rt->last_player_veh = player_veh;
        int max_pass = ops->get_vehicle_max_passengers(ops->ctx, player_veh);
        if (max_pass < 0) max_pass = 0;
        if (max_pass > 7) max_pass = 7;

        float veh_speed = ops->get_entity_speed(ops->ctx, player_veh);
        bool seat_claimed[8] = {false};

        for (int i = 0; i < guard_count; ++i) {
            GuardGuid g = guards[i];
            GuardSlot *s = find_or_alloc_slot(rt, g);
            if (!s)
                continue;

            bool in_combat = ops->is_ped_in_combat(ops->ctx, g);
            update_guard_survival(rt, cfg, ops, s, g, in_combat, now_ms, i);

            bool g_in_veh = ops->is_ped_sitting_in_any_vehicle(ops->ctx, g);
            GuardGuid g_veh = g_in_veh ? ops->get_vehicle_ped_is_using(ops->ctx, g) : guard_guid_null();
            if (g_in_veh && guard_guid_eq(g_veh, player_veh)) {
                /* Already seated safely inside player's vehicle */
                s->enter_started_ms = 0u;
                s->enter_veh = guard_guid_null();
                s->stuck_ms = 0u;
                update_guard_driveby_weapon(rt, cfg, ops, s, g, true, i);

                /* If player is attacked while driving, seated guards return drive-by fire */
                if (guard_guid_valid(focus_target) &&
                    (!guard_guid_eq(s->last_focus_target, focus_target) ||
                     now_ms - s->last_focus_ms >= FOCUS_COOLDOWN_MS)) {
                    ops->task_combat_ped(ops->ctx, g, focus_target);
                    s->last_focus_target = focus_target;
                    s->last_focus_ms = now_ms;
                    if (focus_from_defend)
                        rt->defend_orders++;
                    else
                        rt->focus_orders++;
                }
                continue;
            }

            /* Find first free passenger seat (0 = front passenger / copilot first). */
            int chosen_seat = -1;
            for (int seat = 0; seat < max_pass; ++seat) {
                if (seat_claimed[seat])
                    continue;
                if (ops->is_vehicle_seat_free(ops->ctx, player_veh, seat)) {
                    chosen_seat = seat;
                    seat_claimed[seat] = true;
                    break;
                }
            }
            if (chosen_seat < 0)
                continue; /* Vehicle full; extra guards remain tracked on foot */

            GuardVec3 g_pos = ops->get_entity_coords(ops->ctx, g);
            float d = dist3(player_pos, g_pos);

            bool timed_out = (s->enter_started_ms != 0u &&
                              guard_guid_eq(s->enter_veh, player_veh) &&
                              now_ms - s->enter_started_ms >= cfg->veh_enter_timeout_ms);
            bool need_warp = (veh_speed >= cfg->veh_warp_speed_mps) ||
                             (d >= cfg->veh_warp_dist_m) ||
                             timed_out;

            if (need_warp) {
                if (s->last_warp_ms == 0u || now_ms - s->last_warp_ms >= WARP_COOLDOWN_MS) {
                    ops->warp_ped_into_vehicle(ops->ctx, g, player_veh, chosen_seat);
                    s->last_warp_ms = now_ms;
                    s->enter_started_ms = 0u;
                    s->enter_veh = guard_guid_null();
                    s->assigned_seat = chosen_seat;
                    rt->vehicle_warps++;
                    update_guard_driveby_weapon(rt, cfg, ops, s, g, true, i);
                    if (ops->log_event) {
                        ops->log_event(ops->ctx, "Warped guard #%d into seat %d (spd=%.1f dist=%.1f timeout=%d)",
                                       i, chosen_seat, (double)veh_speed, (double)d, timed_out ? 1 : 0);
                    }
                }
            } else {
                bool entering = ops->is_ped_getting_into_vehicle(ops->ctx, g);
                if (!entering || !guard_guid_eq(s->enter_veh, player_veh) || s->enter_started_ms == 0u) {
                    ops->task_enter_vehicle(ops->ctx, g, player_veh,
                                            (int)cfg->veh_enter_timeout_ms, chosen_seat, 2.0f);
                    s->enter_veh = player_veh;
                    s->enter_started_ms = now_ms;
                    s->assigned_seat = chosen_seat;
                }
            }
        }
    } else {
        /* 5B. Player is ON FOOT: synced dismount + weapon restore + survival + focus/defend + offscreen TP. */
        for (int i = 0; i < guard_count; ++i) {
            GuardGuid g = guards[i];
            GuardSlot *s = find_or_alloc_slot(rt, g);
            if (!s)
                continue;

            s->enter_started_ms = 0u;
            s->enter_veh = guard_guid_null();

            /* Synced dismount if guard is still sitting in a vehicle while player exited */
            if (cfg->sync_vehicle_exit && ops->is_ped_sitting_in_any_vehicle(ops->ctx, g)) {
                GuardGuid g_veh = ops->get_vehicle_ped_is_using(ops->ctx, g);
                if (guard_guid_valid(g_veh) &&
                    (s->last_leave_ms == 0u || now_ms - s->last_leave_ms >= LEAVE_COOLDOWN_MS)) {
                    ops->task_leave_vehicle(ops->ctx, g, g_veh);
                    s->last_leave_ms = now_ms;
                    rt->vehicle_dismounts++;
                }
                continue;
            }

            /* Restore primary on-foot weapon after exiting vehicle */
            update_guard_driveby_weapon(rt, cfg, ops, s, g, false, i);

            bool in_combat = ops->is_ped_in_combat(ops->ctx, g);
            update_guard_survival(rt, cfg, ops, s, g, in_combat, now_ms, i);

            if (!player_on_foot || player_ragdoll || ops->is_ped_ragdoll(ops->ctx, g))
                continue;

            GuardVec3 g_pos = ops->get_entity_coords(ops->ctx, g);
            float d = dist3(player_pos, g_pos);

            /* Issue focus-fire or auto-defend order against confirmed hostile ped */
            if (guard_guid_valid(focus_target) && d <= cfg->max_combat_leash_m) {
                if (!guard_guid_eq(s->last_focus_target, focus_target) ||
                    now_ms - s->last_focus_ms >= FOCUS_COOLDOWN_MS) {
                    ops->task_combat_ped(ops->ctx, g, focus_target);
                    s->last_focus_target = focus_target;
                    s->last_focus_ms = now_ms;
                    if (focus_from_defend) {
                        rt->defend_orders++;
                        if (ops->log_event) {
                            ops->log_event(ops->ctx, "Defend-player order guard #%d -> attacker 0x%llx:%llx",
                                           i, (unsigned long long)focus_target.lo,
                                           (unsigned long long)focus_target.hi);
                        }
                    } else {
                        rt->focus_orders++;
                    }
                }
            }

            /* Distance catch-up teleport (prefers offscreen blind-spot behind/beside player) */
            if (d >= cfg->foot_tp_dist_m) {
                if (s->last_tp_ms == 0u || now_ms - s->last_tp_ms >= TP_COOLDOWN_MS) {
                    teleport_guard_behind_player(rt, cfg, ops, g, player, i);
                    s->last_tp_ms = now_ms;
                    s->stuck_ms = 0u;
                    s->has_last_pos = false;
                    rt->distance_teleports++;
                    if (ops->log_event) {
                        ops->log_event(ops->ctx, "Distance catch-up TP guard #%d (dist=%.1fm)",
                                       i, (double)d);
                    }
                    continue;
                }
            }

            /* Combat leash recall: pull back guards chasing an enemy too far away */
            if (in_combat && d > cfg->max_combat_leash_m) {
                if (s->last_leash_ms == 0u || now_ms - s->last_leash_ms >= LEASH_COOLDOWN_MS) {
                    ops->clear_ped_tasks(ops->ctx, g);
                    ops->task_go_to_entity(ops->ctx, g, player);
                    s->last_leash_ms = now_ms;
                    rt->leash_recalls++;
                }
            }

            /* Wall-stuck detector: out of combat, mid-range, barely moving for stuck_timeout_ms */
            if (!in_combat && d >= cfg->stuck_min_dist_m && d < cfg->foot_tp_dist_m) {
                if (s->has_last_pos) {
                    float moved = dist3(g_pos, s->last_pos);
                    if (moved < STUCK_MOVE_EPS_M) {
                        s->stuck_ms += dt_ms;
                    } else {
                        s->stuck_ms = 0u;
                    }
                    if (s->stuck_ms >= cfg->stuck_timeout_ms &&
                        (s->last_tp_ms == 0u || now_ms - s->last_tp_ms >= TP_COOLDOWN_MS)) {
                        teleport_guard_behind_player(rt, cfg, ops, g, player, i);
                        s->last_tp_ms = now_ms;
                        s->stuck_ms = 0u;
                        s->has_last_pos = false;
                        rt->unstuck_teleports++;
                        if (ops->log_event) {
                            ops->log_event(ops->ctx, "Wall-unstuck TP guard #%d (dist=%.1fm)",
                                           i, (double)d);
                        }
                        continue;
                    }
                }
            } else {
                s->stuck_ms = 0u;
            }

            s->last_pos = g_pos;
            s->has_last_pos = true;
        }
    }

    rt->prev_player_in_veh = player_in_veh;
}

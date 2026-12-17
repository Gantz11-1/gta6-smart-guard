#include "guard_logic.h"
#include <stddef.h>
#include <string.h>

#define PROFILE_REFRESH_MS     15000u
#define GROUP_CFG_REFRESH_MS   10000u
#define HATED_SCAN_INTERVAL_MS  2000u
#define WARP_COOLDOWN_MS        1200u
#define LEAVE_COOLDOWN_MS       2000u
#define TP_COOLDOWN_MS          2500u
#define FOCUS_COOLDOWN_MS       1200u
#define LEASH_COOLDOWN_MS       2000u
#define STUCK_MOVE_EPS_M        0.60f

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

static void teleport_guard_behind_player(const GuardOps *ops, GuardGuid guard,
                                         GuardGuid player, int idx)
{
    int row = idx / 3;
    int col = (idx % 3) - 1; /* -1, 0, +1 */
    GuardVec3 offset;
    offset.x = (float)col * 1.45f;
    offset.y = -2.60f - (float)row * 1.50f;
    offset.z = 0.25f;

    GuardVec3 dest = ops->get_offset_from_entity_world(ops->ctx, player, offset);
    ops->clear_ped_tasks(ops->ctx, guard);
    ops->set_entity_coords_no_offset(ops->ctx, guard, dest);
    ops->task_go_to_entity(ops->ctx, guard, player);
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
            ops->apply_guard_profile(ops->ctx, guards[i], group, i, cfg);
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

    /* 3. Periodic threat scan + focus-fire on player's aimed/shot target. */
    if (rt->last_hated_scan_ms == 0u || now_ms - rt->last_hated_scan_ms >= HATED_SCAN_INTERVAL_MS) {
        ops->register_hated_targets(ops->ctx, player, 60.0f);
        rt->last_hated_scan_ms = now_ms;
    }

    GuardGuid focus_target = guard_guid_null();
    bool want_focus = false;
    if (cfg->assist_on_aim && ops->is_player_free_aiming(ops->ctx))
        want_focus = true;
    else if (cfg->assist_on_shoot && ops->is_ped_shooting(ops->ctx, player))
        want_focus = true;

    if (want_focus) {
        GuardGuid cand = guard_guid_null();
        if (ops->get_player_target_entity(ops->ctx, &cand) &&
            guard_guid_valid(cand) &&
            !guard_guid_eq(cand, player) &&
            ops->does_entity_exist(ops->ctx, cand) &&
            ops->is_entity_a_ped(ops->ctx, cand) &&
            !ops->is_entity_dead(ops->ctx, cand) &&
            !ops->is_ped_group_member(ops->ctx, cand, group)) {
            focus_target = cand;
        }
    }

    /* 4. Check player vehicle state and coordinates. */
    bool player_in_veh = ops->is_ped_sitting_in_any_vehicle(ops->ctx, player);
    GuardGuid player_veh = player_in_veh ? ops->get_vehicle_ped_is_using(ops->ctx, player) : guard_guid_null();
    if (!guard_guid_valid(player_veh))
        player_in_veh = false;

    GuardVec3 player_pos = ops->get_entity_coords(ops->ctx, player);
    bool player_on_foot = !player_in_veh && ops->is_ped_on_foot(ops->ctx, player);
    bool player_ragdoll = ops->is_ped_ragdoll(ops->ctx, player);

    /* 5A. Player IS inside a vehicle: fast passenger boarding + anti-drop warp. */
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

            bool g_in_veh = ops->is_ped_sitting_in_any_vehicle(ops->ctx, g);
            GuardGuid g_veh = g_in_veh ? ops->get_vehicle_ped_is_using(ops->ctx, g) : guard_guid_null();
            if (g_in_veh && guard_guid_eq(g_veh, player_veh)) {
                /* Already seated safely inside player's vehicle */
                s->enter_started_ms = 0u;
                s->enter_veh = guard_guid_null();
                s->stuck_ms = 0u;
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
        /* 5B. Player is ON FOOT: synced vehicle dismount + focus-fire + catch-up + unstuck. */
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

            if (!player_on_foot || player_ragdoll || ops->is_ped_ragdoll(ops->ctx, g))
                continue;

            GuardVec3 g_pos = ops->get_entity_coords(ops->ctx, g);
            float d = dist3(player_pos, g_pos);
            bool in_combat = ops->is_ped_in_combat(ops->ctx, g);

            /* Issue focus-fire order if player is targeting a valid hostile ped */
            if (guard_guid_valid(focus_target) && d <= cfg->max_combat_leash_m) {
                if (!guard_guid_eq(s->last_focus_target, focus_target) ||
                    now_ms - s->last_focus_ms >= FOCUS_COOLDOWN_MS) {
                    ops->task_combat_ped(ops->ctx, g, focus_target);
                    s->last_focus_target = focus_target;
                    s->last_focus_ms = now_ms;
                    rt->focus_orders++;
                }
            }

            /* Distance catch-up teleport (prevents guards falling behind across blocks) */
            if (d >= cfg->foot_tp_dist_m) {
                if (s->last_tp_ms == 0u || now_ms - s->last_tp_ms >= TP_COOLDOWN_MS) {
                    teleport_guard_behind_player(ops, g, player, i);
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
                        teleport_guard_behind_player(ops, g, player, i);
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

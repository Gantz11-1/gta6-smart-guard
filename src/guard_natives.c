#include "guard_natives.h"

#ifdef __PROSPERO__

#include "gta6_offsets.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static uint64_t f32_slot(float f)
{
    uint32_t bits = 0;
    memcpy(&bits, &f, sizeof(bits));
    return (uint64_t)bits;
}

static float slot_f32(uint64_t slot)
{
    uint32_t bits = (uint32_t)(slot & UINT64_C(0xFFFFFFFF));
    float f = 0.0f;
    memcpy(&f, &bits, sizeof(f));
    return f;
}

static void pack_vec3(GuardVec3 v, uint64_t *lo, uint64_t *hi)
{
    uint64_t a = 0, b = 0;
    memcpy(&a, &v.x, 4);
    memcpy(((uint8_t *)&a) + 4, &v.y, 4);
    memcpy(&b, &v.z, 4);
    *lo = a;
    *hi = b;
}

static GuardVec3 unpack_vec3(const uint64_t ret[4])
{
    GuardVec3 v = {0.0f, 0.0f, 0.0f};
    memcpy(&v.x, &ret[0], 4);
    memcpy(&v.y, ((const uint8_t *)&ret[0]) + 4, 4);
    memcpy(&v.z, &ret[1], 4);
    return v;
}

static bool run_batch(GuardNativeCtx *nc, GuardRpcEntry *items, uint32_t count)
{
    if (!items || count == 0u)
        return false;
    uint32_t off = 0u;
    while (off < count) {
        uint32_t chunk = count - off;
        if (chunk > GUARD_RPC_BATCH_MAX)
            chunk = GUARD_RPC_BATCH_MAX;
        uint32_t st = 0u;
        bool ok = ps5_injector_exec_batch(nc->sess, items + off, chunk, &st);
        nc->last_batch_status = st;
        if (!ok) {
            nc->failed_calls++;
            return false;
        }
        off += chunk;
    }
    return true;
}

static bool call_one(GuardNativeCtx *nc, GuardRpcEntry *e)
{
    return run_batch(nc, e, 1u);
}

static GuardRpcEntry make_entry(uint64_t rva)
{
    GuardRpcEntry e;
    memset(&e, 0, sizeof(e));
    e.handler_rva = rva;
    return e;
}

static void push_u64(GuardRpcEntry *e, uint64_t v)
{
    if (e->arg_count < GUARD_RPC_MAX_ARGS)
        e->args[e->arg_count++] = v;
}

static void push_guid(GuardRpcEntry *e, GuardGuid g)
{
    push_u64(e, g.lo);
    push_u64(e, g.hi);
}

static void push_vec3(GuardRpcEntry *e, GuardVec3 v)
{
    uint64_t lo = 0, hi = 0;
    pack_vec3(v, &lo, &hi);
    push_u64(e, lo);
    push_u64(e, hi);
}

static GuardGuid op_player_ped_id(void *ctx)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_PLAYER_PED_ID);
    if (!call_one(nc, &e))
        return guard_guid_null();
    GuardGuid g = {e.ret[0], e.ret[1]};
    return g;
}

static GuardGuid op_get_ped_group_index(void *ctx, GuardGuid ped)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_GET_PED_GROUP_INDEX);
    push_guid(&e, ped);
    if (!call_one(nc, &e))
        return guard_guid_null();
    GuardGuid g = {e.ret[0], e.ret[1]};
    return g;
}

static int op_get_group_size(void *ctx, GuardGuid group)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    uint64_t zeros[8] = {0};
    ps5_injector_write_scratch(nc->sess, zeros);

    uint64_t scratch_va = nc->sess->shared_addr + offsetof(GuardShared, rpc_scratch);
    GuardRpcEntry e = make_entry(NAT_RVA_GET_GROUP_SIZE);
    push_guid(&e, group);
    push_u64(&e, scratch_va + 0u);  /* outUnk */
    push_u64(&e, scratch_va + 8u);  /* outSize */
    if (!call_one(nc, &e))
        return 0;

    uint64_t out[8] = {0};
    if (!ps5_injector_read_scratch(nc->sess, out))
        return 0;
    int32_t sz = (int32_t)(out[1] & UINT64_C(0xFFFFFFFF));
    if (sz < 0 || sz > 32)
        return 0;
    return (int)sz;
}

static GuardGuid op_get_ped_as_group_member(void *ctx, GuardGuid group, int idx)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_GET_PED_AS_GROUP_MEMBER);
    push_guid(&e, group);
    push_u64(&e, (uint64_t)(int64_t)idx);
    if (!call_one(nc, &e))
        return guard_guid_null();
    GuardGuid g = {e.ret[0], e.ret[1]};
    return g;
}

static bool op_is_ped_group_member(void *ctx, GuardGuid ped, GuardGuid group)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_IS_PED_GROUP_MEMBER);
    push_guid(&e, ped);
    push_guid(&e, group);
    push_u64(&e, 0u);
    return call_one(nc, &e) && ((e.ret[0] & 1u) != 0u);
}

static void op_set_group_separation_range(void *ctx, GuardGuid group, float range)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_SET_GROUP_SEPARATION_RANGE);
    push_guid(&e, group);
    push_u64(&e, f32_slot(range));
    call_one(nc, &e);
}

static void op_set_group_formation(void *ctx, GuardGuid group, int formation, float spacing_m)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry batch[2];
    batch[0] = make_entry(NAT_RVA_SET_GROUP_FORMATION);
    push_guid(&batch[0], group);
    push_u64(&batch[0], (uint64_t)(int64_t)formation);

    batch[1] = make_entry(NAT_RVA_SET_GROUP_FORMATION_SPACING);
    push_guid(&batch[1], group);
    push_u64(&batch[1], f32_slot(spacing_m));
    push_u64(&batch[1], f32_slot(1.0f));
    push_u64(&batch[1], f32_slot(1.0f));
    run_batch(nc, batch, 2u);
}

static bool op_bool_entity(void *ctx, uint64_t rva, GuardGuid ent)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(rva);
    push_guid(&e, ent);
    return call_one(nc, &e) && ((e.ret[0] & 1u) != 0u);
}

static bool op_does_entity_exist(void *ctx, GuardGuid e)
{
    return op_bool_entity(ctx, NAT_RVA_DOES_ENTITY_EXIST, e);
}

static bool op_is_entity_a_ped(void *ctx, GuardGuid e)
{
    return op_bool_entity(ctx, NAT_RVA_IS_ENTITY_A_PED, e);
}

static bool op_is_entity_dead(void *ctx, GuardGuid e)
{
    return op_bool_entity(ctx, NAT_RVA_IS_ENTITY_DEAD, e);
}

static bool op_is_ped_dead_or_dying(void *ctx, GuardGuid ped)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_IS_PED_DEAD_OR_DYING);
    push_guid(&e, ped);
    push_u64(&e, 1u);
    return call_one(nc, &e) && ((e.ret[0] & 1u) != 0u);
}

static bool op_is_ped_on_foot(void *ctx, GuardGuid ped)
{
    return op_bool_entity(ctx, NAT_RVA_IS_PED_ON_FOOT, ped);
}

static bool op_is_ped_ragdoll(void *ctx, GuardGuid ped)
{
    return op_bool_entity(ctx, NAT_RVA_IS_PED_RAGDOLL, ped);
}

static bool op_is_ped_shooting(void *ctx, GuardGuid ped)
{
    return op_bool_entity(ctx, NAT_RVA_IS_PED_SHOOTING, ped);
}

static bool op_is_ped_in_combat(void *ctx, GuardGuid ped)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_IS_PED_IN_COMBAT);
    push_guid(&e, ped);
    push_guid(&e, guard_guid_null());
    return call_one(nc, &e) && ((e.ret[0] & 1u) != 0u);
}

static bool op_is_ped_sitting_in_any_vehicle(void *ctx, GuardGuid ped)
{
    return op_bool_entity(ctx, NAT_RVA_IS_PED_SITTING_IN_ANY_VEHICLE, ped);
}

static bool op_is_ped_getting_into_vehicle(void *ctx, GuardGuid ped)
{
    return op_bool_entity(ctx, NAT_RVA_IS_PED_GETTING_INTO_A_VEHICLE, ped);
}

static GuardGuid op_get_vehicle_ped_is_using(void *ctx, GuardGuid ped)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_GET_VEHICLE_PED_IS_USING);
    push_guid(&e, ped);
    push_u64(&e, 0u);
    if (!call_one(nc, &e))
        return guard_guid_null();
    GuardGuid g = {e.ret[0], e.ret[1]};
    return g;
}

/* [v1.1 #1] Damage & attacker detection */
static bool op_has_entity_been_damaged_by_any_ped(void *ctx, GuardGuid e)
{
    return op_bool_entity(ctx, NAT_RVA_HAS_ENTITY_BEEN_DAMAGED_BY_ANY_PED, e);
}

static bool op_has_entity_been_damaged_by_entity(void *ctx, GuardGuid victim, GuardGuid attacker)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY);
    push_guid(&e, victim);
    push_guid(&e, attacker);
    push_u64(&e, 1u);
    push_u64(&e, 1u);
    return call_one(nc, &e) && ((e.ret[0] & 1u) != 0u);
}

static void op_clear_entity_last_damage(void *ctx, GuardGuid ent)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_CLEAR_ENTITY_LAST_DAMAGE_ENTITY);
    push_guid(&e, ent);
    call_one(nc, &e);
}

static GuardGuid op_get_melee_target_for_ped(void *ctx, GuardGuid ped)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_GET_MELEE_TARGET_FOR_PED);
    push_guid(&e, ped);
    if (!call_one(nc, &e))
        return guard_guid_null();
    GuardGuid g = {e.ret[0], e.ret[1]};
    return g;
}

static bool op_get_closest_ped(void *ctx, GuardVec3 pos, float radius, GuardGuid *out_ped)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    uint64_t zeros[8] = {0};
    ps5_injector_write_scratch(nc->sess, zeros);

    uint64_t scratch_va = nc->sess->shared_addr + offsetof(GuardShared, rpc_scratch);
    GuardRpcEntry e = make_entry(NAT_RVA_GET_CLOSEST_PED);
    push_vec3(&e, pos);
    push_u64(&e, f32_slot(radius));
    push_u64(&e, 1u);                        /* include non-mission peds */
    push_u64(&e, 1u);                        /* include mission peds */
    push_u64(&e, scratch_va);                /* Ped* outPed (16B) */
    push_u64(&e, 0u);                        /* exclude dead */
    push_u64(&e, 1u);                        /* include combat peds */
    push_u64(&e, (uint64_t)(int64_t)-1);     /* any ped type */
    push_u64(&e, 0u);
    if (!call_one(nc, &e) || (e.ret[0] & 1u) == 0u)
        return false;

    uint64_t out[8] = {0};
    if (!ps5_injector_read_scratch(nc->sess, out))
        return false;
    if (out[0] == 0u && out[1] == 0u)
        return false;
    out_ped->lo = out[0];
    out_ped->hi = out[1];
    return true;
}

/* [v1.1 #2] Health, 6-zone body armour & defensive combat movement */
static int32_t op_get_entity_health(void *ctx, GuardGuid ent)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_GET_ENTITY_HEALTH);
    push_guid(&e, ent);
    if (!call_one(nc, &e))
        return 0;
    return (int32_t)(e.ret[0] & UINT64_C(0xFFFFFFFF));
}

static int32_t op_get_ped_max_health(void *ctx, GuardGuid ped)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry batch[2];
    batch[0] = make_entry(NAT_RVA_GET_PED_MAX_HEALTH);
    push_guid(&batch[0], ped);
    batch[1] = make_entry(NAT_RVA_GET_ENTITY_MAX_HEALTH);
    push_guid(&batch[1], ped);
    if (!run_batch(nc, batch, 2u))
        return 200;
    int32_t mh = (int32_t)(batch[0].ret[0] & UINT64_C(0xFFFFFFFF));
    if (mh <= 0)
        mh = (int32_t)(batch[1].ret[0] & UINT64_C(0xFFFFFFFF));
    return mh > 0 ? mh : 200;
}

static void op_set_entity_health(void *ctx, GuardGuid ent, int32_t hp)
{
    if (hp < 0)
        hp = 0;
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    /* Verified 7-cell GTA VI ENTITY::SET_ENTITY_HEALTH ABI */
    GuardRpcEntry e = make_entry(NAT_RVA_SET_ENTITY_HEALTH);
    push_guid(&e, ent);
    push_u64(&e, (uint64_t)(int64_t)hp);
    push_guid(&e, guard_guid_null()); /* instigator */
    push_u64(&e, 0u);                 /* respectInvinc */
    push_u64(&e, 0u);                 /* p4 */
    call_one(nc, &e);
}

static float op_get_ped_total_armour(void *ctx, GuardGuid ped)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_GET_PED_TOTAL_ARMOUR);
    push_guid(&e, ped);
    if (!call_one(nc, &e))
        return 0.0f;
    return slot_f32(e.ret[0]);
}

static void op_set_ped_total_armour(void *ctx, GuardGuid ped, float total_armour)
{
    if (total_armour < 0.0f)
        total_armour = 0.0f;
    if (total_armour > 100.0f)
        total_armour = 100.0f;
    float per_zone = total_armour / 6.0f;

    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry batch[6];
    for (int z = 0; z < 6; ++z) {
        batch[z] = make_entry(NAT_RVA_FORCE_SET_PED_ARMOUR_ON_BODY_PART);
        push_guid(&batch[z], ped);
        push_u64(&batch[z], f32_slot(per_zone));
        push_u64(&batch[z], (uint64_t)(int64_t)z);
        push_u64(&batch[z], 0u); /* dmgMode = false (direct refill) */
    }
    run_batch(nc, batch, 6u);
}

static void op_set_ped_combat_movement(void *ctx, GuardGuid ped, int32_t movement)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_SET_PED_COMBAT_MOVEMENT);
    push_guid(&e, ped);
    push_u64(&e, (uint64_t)(int64_t)movement);
    call_one(nc, &e);
}

/* [v1.1 #4] Drive-by weapon switching */
static uint32_t op_get_current_ped_weapon(void *ctx, GuardGuid ped)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    uint64_t zeros[8] = {0};
    ps5_injector_write_scratch(nc->sess, zeros);

    uint64_t scratch_va = nc->sess->shared_addr + offsetof(GuardShared, rpc_scratch);
    GuardRpcEntry e = make_entry(NAT_RVA_GET_CURRENT_PED_WEAPON);
    push_guid(&e, ped);
    push_u64(&e, scratch_va);
    push_u64(&e, 0u);
    push_u64(&e, 0u);
    if (!call_one(nc, &e) || (e.ret[0] & 1u) == 0u)
        return 0u;

    uint64_t out[8] = {0};
    if (!ps5_injector_read_scratch(nc->sess, out))
        return 0u;
    return (uint32_t)(out[0] & UINT64_C(0xFFFFFFFF));
}

static uint32_t op_get_best_driveby_weapon(void *ctx, GuardGuid ped)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    static const uint32_t kDrivebyGroups[3] = {
        GTA6_WPN_GROUP_SMG,
        GTA6_WPN_GROUP_PISTOL,
        GTA6_WPN_GROUP_REVOLVER,
    };
    GuardRpcEntry batch[3];
    for (int i = 0; i < 3; ++i) {
        batch[i] = make_entry(NAT_RVA_GET_BEST_PED_WEAPON_IN_GROUP);
        push_guid(&batch[i], ped);
        push_u64(&batch[i], (uint64_t)kDrivebyGroups[i]);
        push_u64(&batch[i], 0u);
        push_u64(&batch[i], 0u);
    }
    if (!run_batch(nc, batch, 3u))
        return 0u;

    for (int i = 0; i < 3; ++i) {
        uint32_t h = (uint32_t)(batch[i].ret[0] & UINT64_C(0xFFFFFFFF));
        if (h != 0u && h != GTA6_WEAPON_UNARMED)
            return h;
    }
    return 0u;
}

static uint32_t op_get_best_ped_weapon(void *ctx, GuardGuid ped)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_GET_BEST_PED_WEAPON);
    push_guid(&e, ped);
    push_u64(&e, 0u);
    push_u64(&e, 0u);
    if (!call_one(nc, &e))
        return 0u;
    return (uint32_t)(e.ret[0] & UINT64_C(0xFFFFFFFF));
}

static void op_set_current_ped_weapon(void *ctx, GuardGuid ped, uint32_t wpn_hash)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    /* Verified 8-cell GTA VI WEAPON::SET_CURRENT_PED_WEAPON ABI */
    GuardRpcEntry e = make_entry(NAT_RVA_SET_CURRENT_PED_WEAPON);
    push_guid(&e, ped);
    push_u64(&e, (uint64_t)wpn_hash);
    push_u64(&e, 1u); /* forceInHand = true */
    push_u64(&e, 0u); /* attachPt = WEAPON_ATTACH_POINT_HAND_PRIMARY */
    push_u64(&e, 0u);
    push_u64(&e, 0u);
    push_u64(&e, 0u);
    call_one(nc, &e);
}

/* [v1.1 #5] Camera visibility check for offscreen blind-spot TP */
static bool op_is_sphere_visible(void *ctx, GuardVec3 pos, float radius)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_IS_SPHERE_VISIBLE);
    push_vec3(&e, pos);
    push_u64(&e, f32_slot(radius));
    return call_one(nc, &e) && ((e.ret[0] & 1u) != 0u);
}

static int op_get_vehicle_max_passengers(void *ctx, GuardGuid veh)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_GET_VEHICLE_MAX_PASSENGERS);
    push_guid(&e, veh);
    if (!call_one(nc, &e))
        return 0;
    return (int)(int32_t)(e.ret[0] & UINT64_C(0xFFFFFFFF));
}

static bool op_is_vehicle_seat_free(void *ctx, GuardGuid veh, int seat)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_IS_VEHICLE_SEAT_FREE);
    push_guid(&e, veh);
    push_u64(&e, (uint64_t)(int64_t)seat);
    return call_one(nc, &e) && ((e.ret[0] & 1u) != 0u);
}

static float op_get_entity_speed(void *ctx, GuardGuid ent)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_GET_ENTITY_SPEED);
    push_guid(&e, ent);
    if (!call_one(nc, &e))
        return 0.0f;
    return slot_f32(e.ret[0]);
}

static GuardVec3 op_get_entity_coords(void *ctx, GuardGuid ent)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_GET_ENTITY_COORDS);
    push_guid(&e, ent);
    push_u64(&e, 1u);
    if (!call_one(nc, &e)) {
        GuardVec3 z = {0.0f, 0.0f, 0.0f};
        return z;
    }
    return unpack_vec3(e.ret);
}

static GuardVec3 op_get_offset_from_entity_world(void *ctx, GuardGuid ent, GuardVec3 offset)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_GET_OFFSET_FROM_ENTITY_WORLD);
    push_guid(&e, ent);
    push_vec3(&e, offset);
    if (!call_one(nc, &e)) {
        GuardVec3 z = {0.0f, 0.0f, 0.0f};
        return z;
    }
    return unpack_vec3(e.ret);
}

static void op_set_entity_coords_no_offset(void *ctx, GuardGuid ent, GuardVec3 pos)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_SET_ENTITY_COORDS_NO_OFFSET);
    push_guid(&e, ent);
    push_vec3(&e, pos);
    push_u64(&e, 0u);
    push_u64(&e, 0u);
    push_u64(&e, 0u);
    push_u64(&e, f32_slot(-1.0f));
    call_one(nc, &e);
}

static bool op_is_player_free_aiming(void *ctx)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_IS_PLAYER_FREE_AIMING);
    push_u64(&e, 0u); /* local player 0 */
    return call_one(nc, &e) && ((e.ret[0] & 1u) != 0u);
}

static bool op_get_player_target_entity(void *ctx, GuardGuid *out_target)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    uint64_t zeros[8] = {0};
    ps5_injector_write_scratch(nc->sess, zeros);

    uint64_t scratch_va = nc->sess->shared_addr + offsetof(GuardShared, rpc_scratch);
    GuardRpcEntry batch[2];
    batch[0] = make_entry(NAT_RVA_GET_ENTITY_PLAYER_FREE_AIMING_AT);
    push_u64(&batch[0], 0u);
    push_u64(&batch[0], scratch_va + 0u); /* 16-byte Entity out */

    batch[1] = make_entry(NAT_RVA_GET_PLAYER_TARGET_ENTITY);
    push_u64(&batch[1], 0u);
    push_u64(&batch[1], scratch_va + 16u); /* 16-byte Entity out */

    if (!run_batch(nc, batch, 2u))
        return false;

    uint64_t out[8] = {0};
    if (!ps5_injector_read_scratch(nc->sess, out))
        return false;

    if ((batch[0].ret[0] & 1u) != 0u && (out[0] != 0u || out[1] != 0u)) {
        out_target->lo = out[0];
        out_target->hi = out[1];
        return true;
    }
    if ((batch[1].ret[0] & 1u) != 0u && (out[2] != 0u || out[3] != 0u)) {
        out_target->lo = out[2];
        out_target->hi = out[3];
        return true;
    }
    return false;
}

static void add_combat_attr(GuardRpcEntry *b, uint32_t *n, GuardGuid ped, int attr, int val)
{
    GuardRpcEntry e = make_entry(NAT_RVA_SET_PED_COMBAT_ATTRIBUTES);
    push_guid(&e, ped);
    push_u64(&e, (uint64_t)(int64_t)attr);
    push_u64(&e, (uint64_t)(int64_t)val);
    b[(*n)++] = e;
}

static void add_ped_int(GuardRpcEntry *b, uint32_t *n, uint64_t rva, GuardGuid ped, int val)
{
    GuardRpcEntry e = make_entry(rva);
    push_guid(&e, ped);
    push_u64(&e, (uint64_t)(int64_t)val);
    b[(*n)++] = e;
}

static void add_cfg_flag(GuardRpcEntry *b, uint32_t *n, GuardGuid ped, int flag, bool val)
{
    GuardRpcEntry e = make_entry(NAT_RVA_SET_PED_CONFIG_FLAG);
    push_guid(&e, ped);
    push_u64(&e, (uint64_t)(int64_t)flag);
    push_u64(&e, val ? 1u : 0u);
    b[(*n)++] = e;
}

static void op_apply_guard_profile(void *ctx, GuardGuid ped, GuardGuid group,
                                   int preferred_seat, const GuardConfig *cfg)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;

    /* Batch 1 (15 calls, auto-chunked into <= GUARD_RPC_BATCH_MAX): verified GTA VI eCombatAttributes */
    GuardRpcEntry b1[16];
    uint32_t n1 = 0u;
    add_combat_attr(b1, &n1, ped, GTA6_CA_ALWAYS_EQUIP_BEST_WEAPON, 1);
    add_combat_attr(b1, &n1, ped, GTA6_CA_ALWAYS_FIGHT, 1);
    add_combat_attr(b1, &n1, ped, GTA6_CA_ALWAYS_FLEE, 0);
    add_combat_attr(b1, &n1, ped, GTA6_CA_BLIND_FIRE_IN_COVER, 1);
    add_combat_attr(b1, &n1, ped, GTA6_CA_CAN_CHARGE, 1);
    add_combat_attr(b1, &n1, ped, GTA6_CA_CAN_FIGHT_ARMED_UNARMED, 1);
    add_combat_attr(b1, &n1, ped, GTA6_CA_DISABLE_BULLET_REACTIONS, 1);
    add_combat_attr(b1, &n1, ped, GTA6_CA_DISABLE_FLEE_FROM_COMBAT, 1);
    add_combat_attr(b1, &n1, ped, GTA6_CA_DO_DRIVEBYS, 1);
    add_combat_attr(b1, &n1, ped, GTA6_CA_LEAVE_VEHICLES, 1);
    add_combat_attr(b1, &n1, ped, GTA6_CA_PERFECT_ACCURACY, cfg->perfect_accuracy ? 1 : 0);
    add_combat_attr(b1, &n1, ped, GTA6_CA_USE_COVER, 1);
    add_combat_attr(b1, &n1, ped, GTA6_CA_USE_INFINITE_CLIPS, cfg->infinite_clips ? 1 : 0);
    add_combat_attr(b1, &n1, ped, GTA6_CA_USE_VEHICLE, 1);
    add_combat_attr(b1, &n1, ped, GTA6_CA_USE_VEHICLE_ATTACK, 1);
    run_batch(nc, b1, n1);

    /* Batch 2 (13 calls, auto-chunked): stats, flee off, config flags, inventory infinite clip, passenger slot */
    GuardRpcEntry b2[16];
    uint32_t n2 = 0u;
    add_ped_int(b2, &n2, NAT_RVA_SET_PED_COMBAT_ABILITY, ped, cfg->combat_ability);
    add_ped_int(b2, &n2, NAT_RVA_SET_PED_COMBAT_MOVEMENT, ped, cfg->combat_movement);
    add_ped_int(b2, &n2, NAT_RVA_SET_PED_COMBAT_RANGE, ped, cfg->combat_range);
    add_ped_int(b2, &n2, NAT_RVA_SET_PED_ACCURACY, ped, cfg->accuracy);
    add_ped_int(b2, &n2, NAT_RVA_SET_PED_SHOOT_RATE, ped, cfg->shoot_rate);
    add_ped_int(b2, &n2, NAT_RVA_SET_PED_TARGET_LOSS_RESPONSE, ped, 1); /* never lose target */
    {
        GuardRpcEntry e = make_entry(NAT_RVA_SET_PED_FLEE_ATTRIBUTES);
        push_guid(&e, ped);
        push_u64(&e, 0u);
        push_u64(&e, 0u);
        b2[n2++] = e;
    }
    add_cfg_flag(b2, &n2, ped, GTA6_PCF_SEATBELT, true);
    add_cfg_flag(b2, &n2, ped, GTA6_PCF_NO_AUTO_SHUFFLE_DRIVER, true);
    add_cfg_flag(b2, &n2, ped, GTA6_PCF_STAY_IN_CAR_ON_JACK, true);
    {
        GuardRpcEntry e = make_entry(NAT_RVA_SET_PED_INFINITE_AMMO_CLIP);
        push_guid(&e, ped);
        push_u64(&e, cfg->infinite_clips ? 1u : 0u);
        b2[n2++] = e;
    }
    {
        GuardRpcEntry e = make_entry(NAT_RVA_SET_PED_CAN_TP_TO_GROUP_LEADER);
        push_guid(&e, ped);
        push_guid(&e, group);
        push_u64(&e, 1u);
        b2[n2++] = e;
    }
    add_ped_int(b2, &n2, NAT_RVA_SET_PED_GROUP_PASSENGER_INDEX, ped, preferred_seat);
    run_batch(nc, b2, n2);
}

static void op_register_hated_targets(void *ctx, GuardGuid ped, float radius)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_REGISTER_HATED_TARGETS_AROUND_PED);
    push_guid(&e, ped);
    push_u64(&e, f32_slot(radius));
    push_u64(&e, 0u);
    call_one(nc, &e);
}

static void op_task_combat_ped(void *ctx, GuardGuid ped, GuardGuid target)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_TASK_COMBAT_PED);
    push_guid(&e, ped);
    push_guid(&e, target);
    push_u64(&e, 0u);
    push_u64(&e, 16u);
    push_u64(&e, 0u);
    push_u64(&e, 0u);
    call_one(nc, &e);
}

static void op_task_enter_vehicle(void *ctx, GuardGuid ped, GuardGuid veh,
                                  int timeout_ms, int seat, float speed)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_TASK_ENTER_VEHICLE);
    push_guid(&e, ped);
    push_guid(&e, veh);
    push_u64(&e, (uint64_t)(int64_t)timeout_ms);
    push_u64(&e, (uint64_t)(int64_t)seat);
    push_u64(&e, f32_slot(speed));
    push_u64(&e, 1u); /* normal enter flag */
    call_one(nc, &e);
}

static void op_warp_ped_into_vehicle(void *ctx, GuardGuid ped, GuardGuid veh, int seat)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry batch[2];
    batch[0] = make_entry(NAT_RVA_TASK_WARP_PED_INTO_VEHICLE);
    push_guid(&batch[0], ped);
    push_guid(&batch[0], veh);
    push_u64(&batch[0], (uint64_t)(int64_t)seat);

    batch[1] = make_entry(NAT_RVA_SET_PED_INTO_VEHICLE);
    push_guid(&batch[1], ped);
    push_guid(&batch[1], veh);
    push_u64(&batch[1], (uint64_t)(int64_t)seat);

    run_batch(nc, batch, 2u);
}

static void op_task_leave_vehicle(void *ctx, GuardGuid ped, GuardGuid veh)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_TASK_LEAVE_VEHICLE);
    push_guid(&e, ped);
    push_guid(&e, veh);
    push_u64(&e, 0u);
    push_guid(&e, guard_guid_null());
    push_u64(&e, 0u);
    push_u64(&e, 0u);
    call_one(nc, &e);
}

static void op_task_go_to_entity(void *ctx, GuardGuid ped, GuardGuid target)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    GuardRpcEntry e = make_entry(NAT_RVA_TASK_GO_TO_ENTITY);
    push_guid(&e, ped);
    push_guid(&e, target);
    push_u64(&e, (uint64_t)(int64_t)-1);
    push_u64(&e, f32_slot(3.0f));
    push_u64(&e, f32_slot(2.0f));
    call_one(nc, &e);
}

static void op_clear_ped_tasks(void *ctx, GuardGuid ped)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    /* Verified 3-cell GTA VI TASK::CLEAR_PED_TASKS ABI */
    GuardRpcEntry e = make_entry(NAT_RVA_CLEAR_PED_TASKS);
    push_guid(&e, ped);
    push_u64(&e, 1u);
    call_one(nc, &e);
}

static void op_log_event(void *ctx, const char *fmt, ...)
{
    GuardNativeCtx *nc = (GuardNativeCtx *)ctx;
    if (!nc->log_fn)
        return;
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    nc->log_fn("%s", buf);
}

void guard_natives_bind(GuardOps *ops, GuardNativeCtx *nctx,
                        const Ps5GameSession *sess,
                        void (*log_fn)(const char *fmt, ...))
{
    memset(nctx, 0, sizeof(*nctx));
    nctx->sess = sess;
    nctx->log_fn = log_fn;

    memset(ops, 0, sizeof(*ops));
    ops->ctx                               = nctx;
    ops->player_ped_id                     = op_player_ped_id;
    ops->get_ped_group_index               = op_get_ped_group_index;
    ops->get_group_size                    = op_get_group_size;
    ops->get_ped_as_group_member           = op_get_ped_as_group_member;
    ops->is_ped_group_member               = op_is_ped_group_member;
    ops->set_group_separation_range        = op_set_group_separation_range;
    ops->set_group_formation               = op_set_group_formation;
    ops->does_entity_exist                 = op_does_entity_exist;
    ops->is_entity_a_ped                   = op_is_entity_a_ped;
    ops->is_entity_dead                    = op_is_entity_dead;
    ops->is_ped_dead_or_dying              = op_is_ped_dead_or_dying;
    ops->is_ped_on_foot                    = op_is_ped_on_foot;
    ops->is_ped_ragdoll                    = op_is_ped_ragdoll;
    ops->is_ped_shooting                   = op_is_ped_shooting;
    ops->is_ped_in_combat                  = op_is_ped_in_combat;
    ops->is_ped_sitting_in_any_vehicle     = op_is_ped_sitting_in_any_vehicle;
    ops->is_ped_getting_into_vehicle       = op_is_ped_getting_into_vehicle;
    ops->get_vehicle_ped_is_using          = op_get_vehicle_ped_is_using;
    ops->has_entity_been_damaged_by_any_ped = op_has_entity_been_damaged_by_any_ped;
    ops->has_entity_been_damaged_by_entity = op_has_entity_been_damaged_by_entity;
    ops->clear_entity_last_damage          = op_clear_entity_last_damage;
    ops->get_melee_target_for_ped          = op_get_melee_target_for_ped;
    ops->get_closest_ped                   = op_get_closest_ped;
    ops->get_entity_health                 = op_get_entity_health;
    ops->get_ped_max_health                = op_get_ped_max_health;
    ops->set_entity_health                 = op_set_entity_health;
    ops->get_ped_total_armour              = op_get_ped_total_armour;
    ops->set_ped_total_armour              = op_set_ped_total_armour;
    ops->set_ped_combat_movement           = op_set_ped_combat_movement;
    ops->get_current_ped_weapon            = op_get_current_ped_weapon;
    ops->get_best_driveby_weapon           = op_get_best_driveby_weapon;
    ops->get_best_ped_weapon               = op_get_best_ped_weapon;
    ops->set_current_ped_weapon            = op_set_current_ped_weapon;
    ops->is_sphere_visible                 = op_is_sphere_visible;
    ops->get_vehicle_max_passengers        = op_get_vehicle_max_passengers;
    ops->is_vehicle_seat_free              = op_is_vehicle_seat_free;
    ops->get_entity_speed                  = op_get_entity_speed;
    ops->get_entity_coords                 = op_get_entity_coords;
    ops->get_offset_from_entity_world      = op_get_offset_from_entity_world;
    ops->set_entity_coords_no_offset       = op_set_entity_coords_no_offset;
    ops->is_player_free_aiming             = op_is_player_free_aiming;
    ops->get_player_target_entity          = op_get_player_target_entity;
    ops->apply_guard_profile               = op_apply_guard_profile;
    ops->register_hated_targets            = op_register_hated_targets;
    ops->task_combat_ped                   = op_task_combat_ped;
    ops->task_enter_vehicle                = op_task_enter_vehicle;
    ops->warp_ped_into_vehicle             = op_warp_ped_into_vehicle;
    ops->task_leave_vehicle                = op_task_leave_vehicle;
    ops->task_go_to_entity                 = op_task_go_to_entity;
    ops->clear_ped_tasks                   = op_clear_ped_tasks;
    ops->log_event                         = op_log_event;
}

#endif /* __PROSPERO__ */

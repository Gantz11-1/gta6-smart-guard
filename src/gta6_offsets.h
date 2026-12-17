#ifndef GTA6_OFFSETS_H
#define GTA6_OFFSETS_H

#include <stdint.h>

/*
 * Verified PS5 RVAs for Grand Theft Auto VI (PPSA38500, v01.002.001 & v01.002.002).
 * All RVAs are relative to eboot.bin load base (typically 0x400000).
 *
 * Cross-referenced from open-source PS5/GTA VI community research:
 *   - gabeparra/gta6-flying-cars (MIT / GPL-3.0)
 *   - HSgod/ViceTuner (GPL-3.0, PPSA38500 01.000.000-01.002.002)
 *   - voidgrain/vice-suite (CC BY-NC-SA 4.0)
 *   - RAGEngineer/GTAVI-Native-Database (MIT)
 *   - letilav0/VISE ped-flags-anims-tasks-1.0.2.1.md (MIT)
 *   - Kuroosh/vice-mod-menu-ps5 (PPSA38500 01.002.001 handler RVA map)
 */

#define GTA6_TITLE_ID                    "PPSA38500"
#define GTA6_VERSION_LABEL               "01.002.001 / 01.002.002"
#define GTA6_IMAGE_SIZE                  UINT64_C(0x0E7C8000)

/* GOT import slots inside eboot.bin (firmware-independent) */
#define GTA6_GOT_SCE_PAD_READ_STATE      UINT64_C(0x0A3EA780)
#define GTA6_GOT_SCE_KERNEL_VQUERY       UINT64_C(0x0A3EA9C0)

/* Runtime version fingerprint: CheatTable function pointers */
#define GTA6_RVA_CHEAT_TABLE             UINT64_C(0x09ECE1D0)
#define GTA6_RVA_CHEAT_HEAL_REPAIR       UINT64_C(0x053775C0)
#define GTA6_RVA_CHEAT_WANTED_UP         UINT64_C(0x05377AC0)
#define GTA6_RVA_CHEAT_WANTED_DOWN       UINT64_C(0x05377D50)
#define GTA6_RVA_CHEAT_WEATHER           UINT64_C(0x053780C0)

/* Core runtime state globals */
#define GTA6_RVA_GAME_STATE_FLAGS        UINT64_C(0x0AD94BA0) /* u32 == 0x30003 in free roam */
#define GTA6_GAME_STATE_FREE_ROAM        UINT32_C(0x00030003)
#define GTA6_RVA_LOCAL_PLAYER_PED        UINT64_C(0x0DCDBCB0) /* CPed* */
#define GTA6_RVA_LOCAL_PLAYER_VEH        UINT64_C(0x0DCEBCE0) /* CVehicle* */

/* Script thread hash table (for TLS active scrThread borrow on PS5) */
#define GTA6_RVA_SCR_THREAD_MAP          UINT64_C(0x0E546310)
#define GTA6_SCR_THREAD_STATE_OFF        0x34Cu               /* u8 == 7 means killed */
#define GTA6_PS5_TLS_SCR_HOLDER_OFF      384u                 /* [fs:0 - 384] -> ScrThreadHolder* */

/*
 * Dynamic zero-gap code cave scan ranges in eboot.bin .text tail (0x08F692DC..0x08F6C000).
 * VI-Patch / LeonidaLoader weather fix uses 0x08F6A400..0x08F6A5FA.
 * Preferred gap 0x08F6A600..0x08F6AE00 (2,048 B) avoids weather fix and upper VI-Patch caves.
 */
#define GTA6_CAVE_PREF_START             UINT64_C(0x08F6A600)
#define GTA6_CAVE_PREF_END               UINT64_C(0x08F6AE00)
#define GTA6_CAVE_SCAN_START             UINT64_C(0x08F6A000)
#define GTA6_CAVE_SCAN_END               UINT64_C(0x08F6C000)

/*
 * Verified .bss page-padding tail in eboot.bin (01.002.001 / 01.002.002):
 * Real game .bss globals end at RVA 0x0E7C54E8; NEVER write below GTA6_BSS_PAD_MIN.
 * Primary window 0x0E7C5700..0x0E7C6000 (2,304 B) sits cleanly above VI-Patch's
 * 0x0E7C5500..0x0E7C56D0 and below 0x0E7C6000..0x0E7C7F90, while leaving
 * 0x0E7C5D00..0x0E7C6000 free for gta6-flying-cars when scanning low-to-high.
 */
#define GTA6_BSS_PAD_MIN                 UINT64_C(0x0E7C5500)
#define GTA6_BSS_PREF_LO                 UINT64_C(0x0E7C5700)
#define GTA6_BSS_PREF_HI                 UINT64_C(0x0E7C6000)
#define GTA6_BSS_FALLBACK_HI             UINT64_C(0x0E7C7E00)

/* -------------------------------------------------------------------------- */
/* Verified PS5 01.002.001 / 01.002.002 Script Native Handler RVAs            */
/* -------------------------------------------------------------------------- */

/* PLAYER */
#define NAT_RVA_PLAYER_PED_ID                      UINT64_C(0x06C7C1D0) /* () -> Ped */
#define NAT_RVA_IS_PLAYER_FREE_AIMING              UINT64_C(0x06C7DB30) /* (bool) -> bool */
#define NAT_RVA_GET_ENTITY_PLAYER_FREE_AIMING_AT   UINT64_C(0x06C84830) /* (bool, Entity*) -> bool */
#define NAT_RVA_GET_PLAYER_TARGET_ENTITY           UINT64_C(0x06C7FC30) /* (bool, Entity*) -> bool */

/* ENTITY */
#define NAT_RVA_DOES_ENTITY_EXIST                  UINT64_C(0x06B5D230) /* (Entity) -> bool */
#define NAT_RVA_IS_ENTITY_A_PED                    UINT64_C(0x06B5B4F0) /* (Entity) -> bool */
#define NAT_RVA_IS_ENTITY_DEAD                     UINT64_C(0x06B5B5B0) /* (Entity) -> bool */
#define NAT_RVA_GET_ENTITY_COORDS                  UINT64_C(0x06B5D2E0) /* (Entity, bool) -> Vec3 */
#define NAT_RVA_GET_ENTITY_SPEED                   UINT64_C(0x06B5C270) /* (Entity) -> float */
#define NAT_RVA_GET_OFFSET_FROM_ENTITY_WORLD       UINT64_C(0x06B73DC0) /* (Entity, Vec3) -> Vec3 */
#define NAT_RVA_SET_ENTITY_COORDS_NO_OFFSET        UINT64_C(0x06B69AE0) /* (Entity, Vec3, bool, bool, int, float) */
#define NAT_RVA_GET_ENTITY_HEALTH                  UINT64_C(0x06B5D3F0) /* (Entity) -> int32 */
#define NAT_RVA_GET_ENTITY_MAX_HEALTH              UINT64_C(0x06B62670) /* (Entity) -> int32 */
#define NAT_RVA_SET_ENTITY_HEALTH                  UINT64_C(0x06B5E690) /* (Entity, i32, Entity inst, bool, bool) */
#define NAT_RVA_HAS_ENTITY_BEEN_DAMAGED_BY_ANY_PED UINT64_C(0x06B6FBF0) /* (Entity) -> bool */
#define NAT_RVA_HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY  UINT64_C(0x06B6FCF0) /* (Entity, Entity, bool, bool) -> bool */
#define NAT_RVA_CLEAR_ENTITY_LAST_DAMAGE_ENTITY    UINT64_C(0x06B6DC80) /* (Entity) -> void */

/* PED / GROUP */
#define NAT_RVA_GET_PED_GROUP_INDEX                UINT64_C(0x06C3DC40) /* (Ped) -> Group */
#define NAT_RVA_GET_GROUP_SIZE                     UINT64_C(0x06C36E40) /* (Group, int*, int*) */
#define NAT_RVA_GET_PED_AS_GROUP_MEMBER            UINT64_C(0x06C446B0) /* (Group, int) -> Ped */
#define NAT_RVA_IS_PED_GROUP_MEMBER                UINT64_C(0x06C3E330) /* (Ped, Group, int) -> bool */
#define NAT_RVA_SET_GROUP_SEPARATION_RANGE         UINT64_C(0x06C52FE0) /* (Group, float) */
#define NAT_RVA_SET_GROUP_FORMATION                UINT64_C(0x06C41980) /* (Group, int) */
#define NAT_RVA_SET_GROUP_FORMATION_SPACING        UINT64_C(0x06C55660) /* (Group, float, float, float) */
#define NAT_RVA_SET_PED_CAN_TP_TO_GROUP_LEADER     UINT64_C(0x06C62F70) /* (Ped, Group, bool) */
#define NAT_RVA_SET_PED_GROUP_PASSENGER_INDEX      UINT64_C(0x06AF59D0) /* (Ped, int) */

/* PED / COMBAT, HEALTH, ARMOUR & STATE */
#define NAT_RVA_IS_PED_DEAD_OR_DYING               UINT64_C(0x06C3DF50) /* (Ped, int) -> bool */
#define NAT_RVA_IS_PED_ON_FOOT                     UINT64_C(0x06C35ED0) /* (Ped) -> bool */
#define NAT_RVA_IS_PED_RAGDOLL                     UINT64_C(0x06C374D0) /* (Ped) -> bool */
#define NAT_RVA_IS_PED_SHOOTING                    UINT64_C(0x06C392E0) /* (Ped) -> bool */
#define NAT_RVA_IS_PED_IN_COMBAT                   UINT64_C(0x06B2CA30) /* (Ped, Entity) -> bool */
#define NAT_RVA_IS_PED_SITTING_IN_ANY_VEHICLE      UINT64_C(0x06AF26F0) /* (Ped) -> bool */
#define NAT_RVA_IS_PED_GETTING_INTO_A_VEHICLE      UINT64_C(0x06AF2460) /* (Ped) -> bool */
#define NAT_RVA_GET_VEHICLE_PED_IS_USING           UINT64_C(0x06AEEB50) /* (Ped, int) -> Vehicle */
#define NAT_RVA_GET_PED_MAX_HEALTH                 UINT64_C(0x06C3C8E0) /* (Ped) -> int32 */
#define NAT_RVA_GET_PED_TOTAL_ARMOUR               UINT64_C(0x06C40D20) /* (Ped) -> float (6-zone sum) */
#define NAT_RVA_FORCE_SET_PED_ARMOUR_ON_BODY_PART  UINT64_C(0x06C50880) /* (Ped, float, i32 zone, bool dmgMode) */
#define NAT_RVA_GET_CLOSEST_PED                    UINT64_C(0x06C385B0) /* (Vec3, f32, b, b, Ped*, b, b, i32, i32) -> bool */
#define NAT_RVA_GET_MELEE_TARGET_FOR_PED           UINT64_C(0x06C46CA0) /* (Ped) -> Ped */
#define NAT_RVA_SET_PED_COMBAT_ATTRIBUTES          UINT64_C(0x06B2FDA0) /* (Ped, int, int) */
#define NAT_RVA_SET_PED_COMBAT_ABILITY             UINT64_C(0x06B2E990) /* (Ped, int) */
#define NAT_RVA_SET_PED_COMBAT_MOVEMENT            UINT64_C(0x06B2F1E0) /* (Ped, int) */
#define NAT_RVA_SET_PED_COMBAT_RANGE               UINT64_C(0x06B2E230) /* (Ped, int) */
#define NAT_RVA_SET_PED_ACCURACY                   UINT64_C(0x06C3B740) /* (Ped, int) */
#define NAT_RVA_SET_PED_SHOOT_RATE                 UINT64_C(0x06B2D120) /* (Ped, int) */
#define NAT_RVA_SET_PED_TARGET_LOSS_RESPONSE       UINT64_C(0x06B30450) /* (Ped, int) */
#define NAT_RVA_SET_PED_FLEE_ATTRIBUTES            UINT64_C(0x06C49640) /* (Ped, int, int) */
#define NAT_RVA_SET_PED_CONFIG_FLAG                UINT64_C(0x06C3EE80) /* (Ped, int, bool) */
#define NAT_RVA_SET_PED_INTO_VEHICLE               UINT64_C(0x06AED140) /* (Ped, Vehicle, int) */
#define NAT_RVA_REGISTER_HATED_TARGETS_AROUND_PED  UINT64_C(0x06B32640) /* (Ped, float, bool) */

/* WEAPON */
#define NAT_RVA_GET_CURRENT_PED_WEAPON             UINT64_C(0x06D7D7E0) /* (Ped, u32*, i32, bool) -> bool */
#define NAT_RVA_GET_BEST_PED_WEAPON                UINT64_C(0x06D79E20) /* (Ped, bool, bool) -> u32 */
#define NAT_RVA_GET_BEST_PED_WEAPON_IN_GROUP       UINT64_C(0x06D83EA0) /* (Ped, u32 group, i32, i32) -> u32 */
#define NAT_RVA_SET_CURRENT_PED_WEAPON             UINT64_C(0x06D7EBC0) /* (Ped, u32, bool, i32, bool, bool, i32) */
#define NAT_RVA_SET_PED_INFINITE_AMMO_CLIP         UINT64_C(0x06D83800) /* (Ped, bool) */

/* CAMERA */
#define NAT_RVA_IS_SPHERE_VISIBLE                  UINT64_C(0x06B19990) /* (Vec3, float) -> bool */

/* VEHICLE */
#define NAT_RVA_GET_VEHICLE_MAX_PASSENGERS         UINT64_C(0x06DAB1D0) /* (Vehicle) -> int */
#define NAT_RVA_IS_VEHICLE_SEAT_FREE               UINT64_C(0x06D97C60) /* (Vehicle, int) -> bool */

/* TASK */
#define NAT_RVA_TASK_ENTER_VEHICLE                 UINT64_C(0x06AECBE0) /* (Ped, Veh, int, int, float, int) */
#define NAT_RVA_TASK_WARP_PED_INTO_VEHICLE         UINT64_C(0x06AF1830) /* (Ped, Veh, int) */
#define NAT_RVA_TASK_LEAVE_VEHICLE                 UINT64_C(0x06D25E90) /* (Ped, Veh, int, Entity, int, int) */
#define NAT_RVA_TASK_GO_TO_ENTITY                  UINT64_C(0x06D219A0) /* (Ped, Entity, int, float, float) */
#define NAT_RVA_TASK_COMBAT_PED                    UINT64_C(0x06D1BF30) /* (Ped, Entity, int, int, int, int) */
#define NAT_RVA_CLEAR_PED_TASKS                    UINT64_C(0x06D1DB30) /* (Ped, bool) */

/* -------------------------------------------------------------------------- */
/* Verified GTA VI (1.0.2.1 / 1.0.2.2) Weapon & Weapon Group JOAAT32 Hashes   */
/* Source: letilav0/VISE explosions-radio-weapons-1.0.2.1.md (MIT)            */
/* -------------------------------------------------------------------------- */

#define GTA6_WEAPON_UNARMED                        UINT32_C(0xA2719263)
#define GTA6_WPN_GROUP_SMG                         UINT32_C(0xC6E9A5C5)
#define GTA6_WPN_GROUP_PISTOL                      UINT32_C(0x18D5FA97)
#define GTA6_WPN_GROUP_REVOLVER                    UINT32_C(0xBE5B8969)

/* -------------------------------------------------------------------------- */
/* Verified GTA VI (1.0.2.1 / 1.0.2.2) eCombatAttributes & ePedConfigFlags    */
/* Source: letilav0/VISE ped-flags-anims-tasks-1.0.2.1.md (MIT)               */
/* -------------------------------------------------------------------------- */

#define GTA6_CA_ALWAYS_EQUIP_BEST_WEAPON     6
#define GTA6_CA_ALWAYS_FIGHT                 7
#define GTA6_CA_ALWAYS_FLEE                  8
#define GTA6_CA_BLIND_FIRE_IN_COVER         10
#define GTA6_CA_CAN_CHARGE                  16
#define GTA6_CA_CAN_FIGHT_ARMED_UNARMED     23
#define GTA6_CA_DISABLE_BULLET_REACTIONS    38
#define GTA6_CA_DISABLE_FLEE_FROM_COMBAT    43
#define GTA6_CA_DO_DRIVEBYS                 61
#define GTA6_CA_LEAVE_VEHICLES              75
#define GTA6_CA_PERFECT_ACCURACY            79
#define GTA6_CA_USE_COVER                  102
#define GTA6_CA_USE_INFINITE_CLIPS         107
#define GTA6_CA_USE_VEHICLE                115
#define GTA6_CA_USE_VEHICLE_ATTACK         116

#define GTA6_PCF_SEATBELT                    6 /* DisableExitThroughWindscreen (true = seatbelt ON) */
#define GTA6_PCF_NO_AUTO_SHUFFLE_DRIVER     51 /* PreventAutoShuffleToDriversSeat */
#define GTA6_PCF_STAY_IN_CAR_ON_JACK       215 /* StayInCarOnJack */

#endif /* GTA6_OFFSETS_H */

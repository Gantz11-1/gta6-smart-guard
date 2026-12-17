#ifndef GUARD_CONFIG_H
#define GUARD_CONFIG_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool     enabled;                 /* master enable (1 = on, 0 = off) */
    int32_t  accuracy;                /* 0..100, default 92 */
    int32_t  shoot_rate;              /* 0..200, default 110 */
    int32_t  combat_ability;          /* 0=Poor, 1=Average, 2=Professional */
    int32_t  combat_movement;         /* 0=Stationary, 1=Defensive, 2=Offensive, 3=Suicidal */
    int32_t  combat_range;            /* 0=Near, 1=Medium, 2=Far */
    bool     perfect_accuracy;        /* GTA6 eCombatAttributes 79 */
    bool     infinite_clips;          /* GTA6 eCombatAttributes 107 */
    bool     assist_on_aim;           /* focus fire when player aims (even before shooting) */
    bool     assist_on_shoot;         /* focus fire when player shoots while aiming */
    bool     defend_player_on_hit;    /* [v1.1] auto counter-attack whoever damages the player */
    int32_t  low_hp_defensive_pct;    /* [v1.1] switch guard to defensive cover below N% HP (0=off) */
    bool     regen_out_of_combat;     /* [v1.1] gradually heal HP & 6-zone armour out of combat */
    bool     auto_driveby_weapon;     /* [v1.1] auto-equip SMG/pistol in vehicles, restore on foot */
    int32_t  group_formation;         /* [v1.1] group formation (0=default, 1=circle, 3=flank/line) */
    float    formation_spacing_m;     /* [v1.1] spacing between flanking guards in meters (default 2.5) */
    bool     offscreen_tp_only;       /* [v1.1] prefer out-of-camera-view spots for catch-up/unstuck TP */
    float    max_combat_leash_m;      /* recall guard if chasing > N meters (default 35.0) */
    float    veh_warp_dist_m;         /* warp into passenger seat if distance > N m (default 26.0) */
    float    veh_warp_speed_mps;      /* warp into passenger seat if player speed > N m/s (default 8.0) */
    uint32_t veh_enter_timeout_ms;    /* warp into passenger seat if entering takes > N ms (default 4500) */
    bool     sync_vehicle_exit;       /* force guards out when player exits car */
    float    foot_tp_dist_m;          /* teleport behind player if on-foot dist > N m (default 38.0) */
    float    stuck_min_dist_m;        /* start stuck check if guard > N m away (default 10.0) */
    uint32_t stuck_timeout_ms;        /* teleport if guard moved < 0.6m for N ms (default 4500) */
    uint32_t tick_ms;                 /* poll interval in ms (default 200) */
} GuardConfig;

void guard_config_defaults(GuardConfig *cfg);
void guard_config_parse_text(GuardConfig *cfg, const char *text);
bool guard_config_load_file(GuardConfig *cfg, const char *path);
bool guard_config_write_default_file(const char *path);

#endif /* GUARD_CONFIG_H */

#include "guard_config.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void guard_config_defaults(GuardConfig *cfg)
{
    if (!cfg)
        return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->enabled              = true;
    cfg->accuracy             = 92;
    cfg->shoot_rate           = 110;
    cfg->combat_ability       = 2;
    cfg->combat_movement      = 2;
    cfg->combat_range         = 2;
    cfg->perfect_accuracy     = false; /* use high accuracy=92 by default for natural feel */
    cfg->infinite_clips       = true;
    cfg->assist_on_aim        = false; /* hold fire until shooting unless turned on */
    cfg->assist_on_shoot      = true;
    cfg->defend_player_on_hit = true;
    cfg->low_hp_defensive_pct = 40;
    cfg->regen_out_of_combat  = true;
    cfg->auto_driveby_weapon  = true;
    cfg->group_formation      = 3;     /* flank / line formation */
    cfg->formation_spacing_m  = 2.5f;
    cfg->offscreen_tp_only    = true;
    cfg->max_combat_leash_m   = 35.0f;
    cfg->veh_warp_dist_m      = 26.0f;
    cfg->veh_warp_speed_mps   = 8.0f;
    cfg->veh_enter_timeout_ms = 4500u;
    cfg->sync_vehicle_exit    = true;
    cfg->foot_tp_dist_m       = 38.0f;
    cfg->stuck_min_dist_m     = 10.0f;
    cfg->stuck_timeout_ms     = 4500u;
    cfg->tick_ms              = 200u;
}

static char *trim_inplace(char *s)
{
    while (*s && isspace((unsigned char)*s))
        s++;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1]))
        s[--len] = '\0';
    return s;
}

static int clamp_i(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static float clamp_f(float v, float lo, float hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

void guard_config_parse_text(GuardConfig *cfg, const char *text)
{
    if (!cfg || !text)
        return;

    const char *p = text;
    char line[256];
    while (*p) {
        size_t n = 0;
        while (*p && *p != '\n' && *p != '\r') {
            if (n + 1 < sizeof(line))
                line[n++] = *p;
            p++;
        }
        line[n] = '\0';
        while (*p == '\n' || *p == '\r')
            p++;

        char *hash = strchr(line, '#');
        if (hash)
            *hash = '\0';
        char *eq = strchr(line, '=');
        if (!eq)
            continue;
        *eq = '\0';
        char *k = trim_inplace(line);
        char *v = trim_inplace(eq + 1);
        if (!*k || !*v)
            continue;

        if (strcmp(k, "enabled") == 0) {
            cfg->enabled = (atoi(v) != 0);
        } else if (strcmp(k, "accuracy") == 0) {
            cfg->accuracy = clamp_i(atoi(v), 10, 100);
        } else if (strcmp(k, "shoot_rate") == 0) {
            cfg->shoot_rate = clamp_i(atoi(v), 20, 200);
        } else if (strcmp(k, "combat_ability") == 0) {
            cfg->combat_ability = clamp_i(atoi(v), 0, 2);
        } else if (strcmp(k, "combat_movement") == 0) {
            cfg->combat_movement = clamp_i(atoi(v), 0, 3);
        } else if (strcmp(k, "combat_range") == 0) {
            cfg->combat_range = clamp_i(atoi(v), 0, 2);
        } else if (strcmp(k, "perfect_accuracy") == 0) {
            cfg->perfect_accuracy = (atoi(v) != 0);
        } else if (strcmp(k, "infinite_clips") == 0) {
            cfg->infinite_clips = (atoi(v) != 0);
        } else if (strcmp(k, "assist_on_aim") == 0) {
            cfg->assist_on_aim = (atoi(v) != 0);
        } else if (strcmp(k, "assist_on_shoot") == 0) {
            cfg->assist_on_shoot = (atoi(v) != 0);
        } else if (strcmp(k, "defend_player_on_hit") == 0) {
            cfg->defend_player_on_hit = (atoi(v) != 0);
        } else if (strcmp(k, "low_hp_defensive_pct") == 0) {
            cfg->low_hp_defensive_pct = clamp_i(atoi(v), 0, 80);
        } else if (strcmp(k, "regen_out_of_combat") == 0) {
            cfg->regen_out_of_combat = (atoi(v) != 0);
        } else if (strcmp(k, "auto_driveby_weapon") == 0) {
            cfg->auto_driveby_weapon = (atoi(v) != 0);
        } else if (strcmp(k, "group_formation") == 0) {
            cfg->group_formation = clamp_i(atoi(v), 0, 4);
        } else if (strcmp(k, "formation_spacing_m") == 0) {
            cfg->formation_spacing_m = clamp_f((float)atof(v), 1.2f, 8.0f);
        } else if (strcmp(k, "offscreen_tp_only") == 0) {
            cfg->offscreen_tp_only = (atoi(v) != 0);
        } else if (strcmp(k, "max_combat_leash_m") == 0) {
            cfg->max_combat_leash_m = clamp_f((float)atof(v), 12.0f, 120.0f);
        } else if (strcmp(k, "veh_warp_dist_m") == 0) {
            cfg->veh_warp_dist_m = clamp_f((float)atof(v), 10.0f, 100.0f);
        } else if (strcmp(k, "veh_warp_speed_mps") == 0) {
            cfg->veh_warp_speed_mps = clamp_f((float)atof(v), 2.0f, 40.0f);
        } else if (strcmp(k, "veh_enter_timeout_ms") == 0) {
            cfg->veh_enter_timeout_ms = (uint32_t)clamp_i(atoi(v), 1500, 15000);
        } else if (strcmp(k, "sync_vehicle_exit") == 0) {
            cfg->sync_vehicle_exit = (atoi(v) != 0);
        } else if (strcmp(k, "foot_tp_dist_m") == 0) {
            cfg->foot_tp_dist_m = clamp_f((float)atof(v), 15.0f, 120.0f);
        } else if (strcmp(k, "stuck_min_dist_m") == 0) {
            cfg->stuck_min_dist_m = clamp_f((float)atof(v), 5.0f, 30.0f);
        } else if (strcmp(k, "stuck_timeout_ms") == 0) {
            cfg->stuck_timeout_ms = (uint32_t)clamp_i(atoi(v), 2000, 15000);
        } else if (strcmp(k, "tick_ms") == 0) {
            cfg->tick_ms = (uint32_t)clamp_i(atoi(v), 100, 1000);
        }
    }
}

bool guard_config_load_file(GuardConfig *cfg, const char *path)
{
    if (!cfg || !path)
        return false;
    FILE *fp = fopen(path, "rb");
    if (!fp)
        return false;
    char buf[4096];
    size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    buf[n] = '\0';
    guard_config_defaults(cfg);
    guard_config_parse_text(cfg, buf);
    return true;
}

bool guard_config_write_default_file(const char *path)
{
    if (!path)
        return false;
    FILE *fp = fopen(path, "wb");
    if (!fp)
        return false;
    static const char kDefaultText[] =
        "# SmartGuard v1.1 - GTA VI PS5 Bodyguard AI Enhancer\n"
        "# Edits reload automatically every 3 seconds (no restart needed).\n"
        "# In-game toggle: L1 + R1 + D-Pad Down\n"
        "\n"
        "enabled=1\n"
        "\n"
        "# [1] Combat, Cover & Survival Profile (Partner-grade)\n"
        "accuracy=92\n"
        "shoot_rate=110\n"
        "combat_ability=2\n"
        "combat_movement=2\n"
        "combat_range=2\n"
        "perfect_accuracy=0\n"
        "infinite_clips=1\n"
        "low_hp_defensive_pct=40\n"
        "regen_out_of_combat=1\n"
        "\n"
        "# [2] Focus-Fire & Auto-Defend Coordination\n"
        "# assist_on_shoot=1:      guards focus your aimed enemy as soon as you fire\n"
        "# assist_on_aim=1:        guards immediately engage whoever you aim at\n"
        "# defend_player_on_hit=1: guards counter-attack whoever damages you\n"
        "assist_on_shoot=1\n"
        "assist_on_aim=0\n"
        "defend_player_on_hit=1\n"
        "max_combat_leash_m=35\n"
        "\n"
        "# [3] Fast Passenger Boarding, Anti-Drop & Drive-By Weapon\n"
        "veh_warp_dist_m=26\n"
        "veh_warp_speed_mps=8\n"
        "veh_enter_timeout_ms=4500\n"
        "sync_vehicle_exit=1\n"
        "auto_driveby_weapon=1\n"
        "\n"
        "# [4] Flank Formation, Offscreen Catch-Up & Wall-Unstuck\n"
        "group_formation=3\n"
        "formation_spacing_m=2.5\n"
        "offscreen_tp_only=1\n"
        "foot_tp_dist_m=38\n"
        "stuck_min_dist_m=10\n"
        "stuck_timeout_ms=4500\n"
        "tick_ms=200\n";
    size_t want = sizeof(kDefaultText) - 1;
    bool ok = (fwrite(kDefaultText, 1, want, fp) == want);
    fclose(fp);
    return ok;
}

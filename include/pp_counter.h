#pragma once

struct PpSnapshot
{
    bool connected = false;
    int state_number = -1;
    double pp_current = 0.0;
    double pp_fc = 0.0;
    double pp_max_achieved = 0.0;
    double pp_ss = 0.0;
    double pp_99 = 0.0;
    double pp_98 = 0.0;
    double pp_95 = 0.0;
    double accuracy = 100.0;
    double unstable_rate = 0.0;
    double stars = 0.0;
    double bpm = 0.0;
    int combo = 0;
    int max_combo = 0;
    int hit_300 = 0;
    int hit_100 = 0;
    int hit_50 = 0;
    int misses = 0;
    int slider_breaks = 0;
    int time_current_ms = 0;
    int time_mp3_ms = 0;
    char grade[8] = "XH";
    char mods[32] = "";
};

void draw_pp_hud();
void draw_pp_settings_ui();
void get_pp_snapshot_copy(PpSnapshot &out);
void shutdown_pp_counter();

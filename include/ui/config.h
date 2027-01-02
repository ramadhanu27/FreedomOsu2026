#pragma once

#include <windows.h>

#include "imgui.h"
#include "imgui_internal.h"

#ifdef FR_LAZER
#include "lazer/features/difficulty.h"
#else
#include "legacy/features/difficulty.h"
#endif // FR_LAZER

#include "memory.h"
#include "freedom.h"
#include "ui/debug_log.h"

extern int cfg_font_size;
extern int cfg_spins_per_minute;
extern float cfg_spinner_radius;
extern int cfg_spinner_direction;
extern int cfg_spinner_pattern;
extern float cfg_spinner_aspect;
extern float cfg_spinner_imperfection;
extern bool cfg_mod_menu_visible;
extern bool cfg_auto_hide_in_game;
extern float cfg_fraction_modifier;
extern bool cfg_replay_enabled;
extern bool cfg_replay_aim;
extern bool cfg_replay_keys;
extern bool cfg_replay_hardrock;
extern bool cfg_replay_auto_record;
extern bool cfg_replay_record_csv;
extern bool cfg_replay_record_autoplay;
extern float cfg_replay_rec_min_dist_pf;
extern bool cfg_replay_mimic_style;
extern float cfg_replay_mimic_blend;
extern float cfg_replay_time_offset_ms;
extern int cfg_relax_style;
extern bool cfg_relax_lock;
extern float cfg_relax_timing_spread;
extern float cfg_relax_timing_offset;
extern bool cfg_relax_check_pos;
extern bool cfg_relax_alt_streams;
extern bool cfg_relax_human_alt;
extern float cfg_relax_alt_singletap_bias;
extern float cfg_relax_alt_threshold_ms;
extern int cfg_relax_dominant_key;
extern bool cfg_relax_hold_sliders;
extern bool cfg_relax_key_sim_lazer;
extern float cfg_relax_tap_hold_ms;
extern bool cfg_relax_nerve_drift;
extern char cfg_relax_lazer_left[2];
extern char cfg_relax_lazer_right[2];
extern bool cfg_relax_imperfect_enabled;
extern float cfg_relax_chance_100;
extern float cfg_relax_chance_50;
extern float cfg_relax_chance_miss;
extern int cfg_relax_miss_bias;
extern bool cfg_aimbot_lock;
extern bool cfg_aimbot_idle_wander;
extern int cfg_aimbot_idle_style;
extern float cfg_aimbot_idle_rest_bias;
extern float cfg_aimbot_wander_speed;
extern float cfg_aimbot_arc_strength;
extern float cfg_aimbot_random_offset;
extern int cfg_aimbot_device;
extern int cfg_aimbot_pivot_style;
extern int cfg_aimbot_pen_grip;
extern int cfg_aimbot_handedness;
extern float cfg_aimbot_overshoot;
extern bool cfg_jumping_window;
extern bool cfg_score_multiplier_enabled;
extern float cfg_score_multiplier_value;
extern bool cfg_drpc_enabled;
extern bool cfg_flashlight_enabled;
extern bool cfg_timewarp_enabled;
extern double cfg_timewarp_playback_rate;
extern bool cfg_hidden_remover_enabled;
extern bool cfg_show_debug_log;
extern bool cfg_pp_counter_enabled;
extern bool cfg_pp_show_details;
extern float cfg_pp_hud_x;
extern float cfg_pp_hud_y;
extern float cfg_pp_hud_scale;
extern float cfg_pp_hud_opacity;
extern int cfg_pp_hud_theme;
extern bool cfg_pp_show_map_stats;
extern bool cfg_pp_show_acc_ur;
extern bool cfg_pp_show_hits;
extern bool cfg_pp_decimals;
extern bool cfg_pp_only;

extern char cfg_drpc_state[512];
extern char cfg_drpc_large_text[512];
extern char cfg_drpc_small_text[512];
extern wchar_t drpc_state_wchar[512];
extern wchar_t drpc_large_text_wchar[512];
extern wchar_t drpc_small_text_wchar[512];

const char *get_imgui_ini_filename(HMODULE hMod);
void set_imgui_ini_handler();
void draw_help_marker(const char *desc);
void draw_tab_subtitle(const char *desc);
void draw_aimbot_idle_settings_ui();
void draw_aimbot_tablet_settings_ui();
void draw_aimbot_spinner_settings_ui();
void draw_aimbot_natural_preset_button();
void draw_relax_shared_settings_ui(bool is_lazer, char *left_k, char *right_k);
void draw_replay_recorder_shared_ui(bool is_lazer);

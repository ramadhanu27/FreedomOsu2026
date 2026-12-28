#include "ui/config.h"
#include "features/replay_motion.h"
#ifdef FR_LAZER
#include "lazer/features/aimbot.h"
#endif
#include "stb_sprintf.h"

int cfg_font_size = 30;
int cfg_spins_per_minute = 300;
float cfg_spinner_radius = 22.0f;  // 14..65 pf (22 = tight pro pen-tablet spin)
int cfg_spinner_direction = 0;     // 0: CCW (Counter-Clockwise), 1: CW (Clockwise)
int cfg_spinner_pattern = 1;       // 0: Classic Oval, 1: Multi-Axis Sphere (Gambar 6), 2: Orbital Precession
float cfg_spinner_aspect = 0.36f;  // 0.25..0.90 (minor/major ellipse flatness)
float cfg_spinner_imperfection = 65.0f; // 0..100% organic hand messiness
bool cfg_mod_menu_visible = true;
bool cfg_auto_hide_in_game = true;
float cfg_fraction_modifier = .5f;
bool cfg_replay_enabled = false;
bool cfg_replay_aim = true;
bool cfg_replay_keys = true;
bool cfg_replay_hardrock = false;
bool cfg_replay_auto_record = true;
bool cfg_replay_record_csv = true;
bool cfg_replay_record_autoplay = false;
float cfg_replay_rec_min_dist_pf = 0.08f;
bool cfg_replay_mimic_style = false;
float cfg_replay_mimic_blend = 75.0f;
float cfg_replay_time_offset_ms = 0.0f;
int cfg_relax_style = 'a'; // alternate
bool cfg_score_multiplier_enabled = false;
float cfg_score_multiplier_value = 1.f;
bool cfg_drpc_enabled = false;
bool cfg_flashlight_enabled = false;
bool cfg_timewarp_enabled = false;
double cfg_timewarp_playback_rate = 200.0;
bool cfg_jumping_window = false;
bool cfg_relax_lock = false;
float cfg_relax_timing_spread = 24.0f;
float cfg_relax_timing_offset = 0.0f;
bool cfg_relax_check_pos = true;
bool cfg_relax_alt_streams = true;
bool cfg_relax_human_alt = true;
float cfg_relax_alt_singletap_bias = 60.0f;
float cfg_relax_alt_threshold_ms = 175.0f;
int cfg_relax_dominant_key = 0;
bool cfg_relax_hold_sliders = true;
bool cfg_relax_key_sim_lazer = true;
float cfg_relax_tap_hold_ms = 40.0f;
bool cfg_relax_nerve_drift = false;
char cfg_relax_lazer_left[2] = { 'Z', '\0' };
char cfg_relax_lazer_right[2] = { 'X', '\0' };
bool cfg_relax_imperfect_enabled = false;
float cfg_relax_chance_100 = 4.0f;
float cfg_relax_chance_50 = 1.0f;
float cfg_relax_chance_miss = 0.5f;
int cfg_relax_miss_bias = 0; // 0: Natural Mix, 1: Early Tendency, 2: Late Tendency
bool cfg_aimbot_lock = false;
bool cfg_aimbot_idle_wander = true;
int cfg_aimbot_idle_style = 0;
float cfg_aimbot_idle_rest_bias = 35.0f;
float cfg_aimbot_wander_speed = 460.0f;
float cfg_aimbot_arc_strength = 0.08f;
float cfg_aimbot_random_offset = 6.0f;
int cfg_aimbot_device = 0;         // 0: Pen Tablet, 1: Mouse
int cfg_aimbot_pivot_style = 0;    // 0: Wrist Aim, 1: Arm Aim
int cfg_aimbot_pen_grip = 1;       // 0: Drag, 1: Hover
int cfg_aimbot_handedness = 0;     // 0: Right-Handed, 1: Left-Handed
float cfg_aimbot_overshoot = 45.0f; // 0..100% micro-overshoot intensity
bool cfg_hidden_remover_enabled = false;
bool cfg_show_debug_log = false;
bool cfg_pp_counter_enabled = false;
bool cfg_pp_show_details = true;
float cfg_pp_hud_x = -1.0f;
float cfg_pp_hud_y = -1.0f;
float cfg_pp_hud_scale = 1.00f;
float cfg_pp_hud_opacity = 0.90f;
int cfg_pp_hud_theme = 0;
bool cfg_pp_show_map_stats = true;
bool cfg_pp_show_acc_ur = true;
bool cfg_pp_show_hits = true;
bool cfg_pp_decimals = true;
bool cfg_pp_only = false;

char cfg_drpc_state[512] = {0};
char cfg_drpc_large_text[512] = {0};
char cfg_drpc_small_text[512] = {0};
wchar_t drpc_state_wchar[512] = {0};
wchar_t drpc_large_text_wchar[512] = {0};
wchar_t drpc_small_text_wchar[512] = {0};

const char *get_imgui_ini_filename(HMODULE hMod)
{
    static wchar_t module_path[MAX_PATH * 2];
    DWORD module_path_length = GetModuleFileNameW(hMod, module_path, MAX_PATH * 2);
    if (module_path_length == 0)
    {
        // NOTE(Ciremun): config path from freedom_injector
        extern LPVOID g_config_path;
        if (g_config_path == NULL)
            return 0;

        uint8_t test_byte = 0;
        if (!internal_memory_read(g_process, (uintptr_t)g_config_path, &test_byte))
            return 0;

        module_path_length = (DWORD)wcslen((wchar_t *)g_config_path);
        if (module_path_length == 0)
            return 0;

        memcpy(module_path, g_config_path, (module_path_length + 1) * sizeof(wchar_t));
        SecureZeroMemory(g_config_path, (module_path_length + 1) * sizeof(wchar_t));
        VirtualFreeEx(g_process, g_config_path, 0, MEM_RELEASE);
    }

    static char module_path_u8[MAX_PATH * 2];
    int module_path_u8_length = WideCharToMultiByte(CP_UTF8, 0, module_path, module_path_length, module_path_u8, MAX_PATH * 2, 0, 0);
    if (module_path_u8_length == 0)
        return 0;

    module_path_u8[module_path_u8_length] = '\0';

    DWORD backslash_index = module_path_u8_length - 1;
    while (backslash_index)
        if (module_path_u8[--backslash_index] == '\\')
            break;

    memcpy(module_path_u8 + backslash_index + 1, "config.ini", sizeof("config.ini"));
    FR_INFO("config.ini path: %s", module_path_u8);

    return (const char *)&module_path_u8;
}

static void ConfigHandler_ClearAll(ImGuiContext *, ImGuiSettingsHandler *) {}
static void ConfigHandler_ApplyAll(ImGuiContext *, ImGuiSettingsHandler *) {}
static void *ConfigHandler_ReadOpen(ImGuiContext *, ImGuiSettingsHandler *, const char *) { return (void *)1; }

static void ConfigHandler_WriteAll(ImGuiContext *, ImGuiSettingsHandler *handler, ImGuiTextBuffer *buf)
{
    buf->reserve(buf->size() + (1 + 4) * 2);
    buf->appendf("[%s][%s]\n", handler->TypeName, "Settings");
    buf->appendf("ar_lock=%d\n", (int)ar_setting.enabled);
    buf->appendf("ar_value=%.1f\n", ar_setting.value);
    buf->appendf("cs_lock=%d\n", (int)cs_setting.enabled);
    buf->appendf("cs_value=%.1f\n", cs_setting.value);
    buf->appendf("od_lock=%d\n", (int)od_setting.enabled);
    buf->appendf("od_value=%.1f\n", od_setting.value);
    buf->appendf("visible=%d\n", cfg_mod_menu_visible);
    buf->appendf("auto_hide_in_game=%d\n", (int)cfg_auto_hide_in_game);
    buf->appendf("font_size=%d\n", cfg_font_size);
    buf->appendf("relax=%d\n", cfg_relax_lock);
    buf->appendf("relax_style=%c\n", (char)cfg_relax_style);
    buf->appendf("relax_timing_spread=%.1f\n", cfg_relax_timing_spread);
    buf->appendf("relax_timing_offset=%.0f\n", cfg_relax_timing_offset);
    buf->appendf("relax_check_pos=%d\n", (int)cfg_relax_check_pos);
    buf->appendf("relax_alt_streams=%d\n", (int)cfg_relax_alt_streams);
    buf->appendf("relax_human_alt=%d\n", (int)cfg_relax_human_alt);
    buf->appendf("relax_alt_singletap_bias=%.0f\n", cfg_relax_alt_singletap_bias);
    buf->appendf("relax_alt_threshold_ms=%.0f\n", cfg_relax_alt_threshold_ms);
    buf->appendf("relax_dominant_key=%d\n", cfg_relax_dominant_key);
    buf->appendf("relax_hold_sliders=%d\n", (int)cfg_relax_hold_sliders);
    buf->appendf("relax_key_sim_lazer=%d\n", (int)cfg_relax_key_sim_lazer);
    buf->appendf("relax_tap_hold_ms=%.0f\n", cfg_relax_tap_hold_ms);
    buf->appendf("relax_nerve_drift=%d\n", (int)cfg_relax_nerve_drift);
    buf->appendf("relax_lazer_left=%c\n", cfg_relax_lazer_left[0] ? cfg_relax_lazer_left[0] : 'Z');
    buf->appendf("relax_lazer_right=%c\n", cfg_relax_lazer_right[0] ? cfg_relax_lazer_right[0] : 'X');
    buf->appendf("relax_imperfect=%d\n", (int)cfg_relax_imperfect_enabled);
    buf->appendf("relax_chance_100=%.1f\n", cfg_relax_chance_100);
    buf->appendf("relax_chance_50=%.1f\n", cfg_relax_chance_50);
    buf->appendf("relax_chance_miss=%.1f\n", cfg_relax_chance_miss);
    buf->appendf("relax_miss_bias=%d\n", cfg_relax_miss_bias);
    buf->appendf("aimbot=%d\n", cfg_aimbot_lock);
    buf->appendf("aimbot_idle_wander=%d\n", (int)cfg_aimbot_idle_wander);
    buf->appendf("aimbot_idle_style=%d\n", cfg_aimbot_idle_style);
    buf->appendf("aimbot_idle_rest_bias=%.0f\n", cfg_aimbot_idle_rest_bias);
    buf->appendf("aimbot_wander_speed=%.0f\n", cfg_aimbot_wander_speed);
    buf->appendf("aimbot_arc_strength=%.2f\n", cfg_aimbot_arc_strength);
    buf->appendf("aimbot_random_offset=%.1f\n", cfg_aimbot_random_offset);
    buf->appendf("aimbot_device=%d\n", cfg_aimbot_device);
    buf->appendf("aimbot_pivot=%d\n", cfg_aimbot_pivot_style);
    buf->appendf("aimbot_pen_grip=%d\n", cfg_aimbot_pen_grip);
    buf->appendf("aimbot_handedness=%d\n", cfg_aimbot_handedness);
    buf->appendf("aimbot_overshoot=%.0f\n", cfg_aimbot_overshoot);
    buf->appendf("spins_per_minute=%d\n", cfg_spins_per_minute);
    buf->appendf("spinner_radius=%.1f\n", cfg_spinner_radius);
    buf->appendf("spinner_direction=%d\n", cfg_spinner_direction);
    buf->appendf("spinner_pattern=%d\n", cfg_spinner_pattern);
    buf->appendf("spinner_aspect=%.2f\n", cfg_spinner_aspect);
    buf->appendf("spinner_imperfection=%.0f\n", cfg_spinner_imperfection);
    buf->appendf("fraction_modifier=%.2f\n", cfg_fraction_modifier);
    buf->appendf("replay=%d\n", (int)cfg_replay_enabled);
    buf->appendf("replay_aim=%d\n", (int)cfg_replay_aim);
    buf->appendf("replay_keys=%d\n", (int)cfg_replay_keys);
    buf->appendf("replay_hardrock=%d\n", (int)cfg_replay_hardrock);
    buf->appendf("replay_auto_rec=%d\n", (int)cfg_replay_auto_record);
    buf->appendf("replay_rec_csv=%d\n", (int)cfg_replay_record_csv);
    buf->appendf("replay_rec_auto=%d\n", (int)cfg_replay_record_autoplay);
    buf->appendf("replay_min_dist=%.2f\n", cfg_replay_rec_min_dist_pf);
    buf->appendf("replay_mimic=%d\n", (int)cfg_replay_mimic_style);
    buf->appendf("replay_mimic_blend=%.0f\n", cfg_replay_mimic_blend);
    buf->appendf("replay_time_off=%.1f\n", cfg_replay_time_offset_ms);
    buf->appendf("sm_lock=%d\n", (int)cfg_score_multiplier_enabled);
    buf->appendf("sm_value=%.2f\n", cfg_score_multiplier_value);
    buf->appendf("drpc=%d\n", (int)cfg_drpc_enabled);
    buf->appendf("drpc_state=%s\n", cfg_drpc_state);
    buf->appendf("drpc_large=%s\n", cfg_drpc_large_text);
    buf->appendf("drpc_small=%s\n", cfg_drpc_small_text);
    buf->appendf("fl=%d\n", (int)cfg_flashlight_enabled);
    buf->appendf("hd=%d\n", (int)cfg_hidden_remover_enabled);
    buf->appendf("tw_lock=%d\n", (int)cfg_timewarp_enabled);
    buf->appendf("tw_value=%.1lf\n", cfg_timewarp_playback_rate);
    buf->appendf("jump_window=%d\n", (int)cfg_jumping_window);
    buf->appendf("show_debug=%d\n", (int)cfg_show_debug_log);
    buf->appendf("pp_counter=%d\n", (int)cfg_pp_counter_enabled);
    buf->appendf("pp_details=%d\n", (int)cfg_pp_show_details);
    buf->appendf("pp_hud_x=%.1f\n", cfg_pp_hud_x);
    buf->appendf("pp_hud_y=%.1f\n", cfg_pp_hud_y);
    buf->appendf("pp_hud_scale=%.2f\n", cfg_pp_hud_scale);
    buf->appendf("pp_hud_opacity=%.2f\n", cfg_pp_hud_opacity);
    buf->appendf("pp_hud_theme=%d\n", cfg_pp_hud_theme);
    buf->appendf("pp_show_map_stats=%d\n", (int)cfg_pp_show_map_stats);
    buf->appendf("pp_show_acc_ur=%d\n", (int)cfg_pp_show_acc_ur);
    buf->appendf("pp_show_hits=%d\n", (int)cfg_pp_show_hits);
    buf->appendf("pp_decimals=%d\n", (int)cfg_pp_decimals);
    buf->appendf("pp_only=%d\n", (int)cfg_pp_only);
    buf->append("\n");
}

static void ConfigHandler_ReadLine(ImGuiContext *, ImGuiSettingsHandler *, void *, const char *line)
{
    int ar_lock_i, cs_lock_i, od_lock_i, mod_menu_visible_i, auto_hide_in_game_i, font_size_i,
        relax_lock_i, relax_check_pos_i, relax_alt_streams_i, relax_human_alt_i, relax_dominant_key_i,
        relax_hold_sliders_i, relax_key_sim_lazer_i, relax_nerve_drift_i, relax_imperfect_i, relax_miss_bias_i,
        aimbot_lock_i, aimbot_idle_wander_i, aimbot_idle_style_i, aimbot_device_i, aimbot_pivot_style_i, aimbot_pen_grip_i, aimbot_handedness_i, spins_per_minute_i, spinner_direction_i, spinner_pattern_i, drpc_enabled_i,
        hidden_remover_enabled_i, flashlight_enabled_i, timewarp_enabled_i,
        jump_window_i, replay_i, replay_aim_i, replay_keys_i, replay_hr_i,
        replay_auto_rec_i, replay_rec_csv_i, replay_rec_auto_i, replay_mimic_i, score_multiplier_i,
        show_debug_i, pp_counter_i, pp_details_i, pp_hud_theme_i, pp_show_map_stats_i, pp_show_acc_ur_i, pp_show_hits_i, pp_decimals_i, pp_only_i;
    float ar_value_f, cs_value_f, od_value_f, fraction_modifier_f, spinner_radius_f, spinner_aspect_f, spinner_imperfection_f,
          aimbot_idle_rest_bias_f, aimbot_wander_speed_f, aimbot_arc_strength_f, aimbot_random_offset_f, aimbot_overshoot_f, relax_timing_spread_f,
          relax_timing_offset_f, relax_alt_singletap_bias_f, relax_alt_threshold_ms_f, relax_tap_hold_ms_f,
          relax_chance_100_f, relax_chance_50_f, relax_chance_miss_f, score_multiplier_value_f,
          replay_min_dist_f, replay_mimic_blend_f, replay_time_off_f,
          pp_hud_x_f, pp_hud_y_f, pp_hud_scale_f, pp_hud_opacity_f;
    double timewarp_playback_rate_d;
    char relax_style_c, relax_lazer_left_c, relax_lazer_right_c;
    if (sscanf(line, "ar_lock=%d", &ar_lock_i) == 1)                          ar_setting.enabled = ar_lock_i;
    else if (sscanf(line, "ar_value=%f", &ar_value_f) == 1)                   ar_setting.value = ar_value_f;
    else if (sscanf(line, "cs_lock=%d", &cs_lock_i) == 1)                     cs_setting.enabled = cs_lock_i;
    else if (sscanf(line, "cs_value=%f", &cs_value_f) == 1)                   cs_setting.value = cs_value_f;
    else if (sscanf(line, "od_lock=%d", &od_lock_i) == 1)                     od_setting.enabled = od_lock_i;
    else if (sscanf(line, "od_value=%f", &od_value_f) == 1)                   od_setting.value = od_value_f;
    else if (sscanf(line, "visible=%d", &mod_menu_visible_i) == 1)            cfg_mod_menu_visible = mod_menu_visible_i;
    else if (sscanf(line, "auto_hide_in_game=%d", &auto_hide_in_game_i) == 1) cfg_auto_hide_in_game = auto_hide_in_game_i;
    else if (sscanf(line, "font_size=%d", &font_size_i) == 1)                 cfg_font_size = font_size_i;
    else if (sscanf(line, "relax=%d", &relax_lock_i) == 1)                    cfg_relax_lock = relax_lock_i;
    else if (sscanf(line, "relax_style=%c", &relax_style_c) == 1)             cfg_relax_style = (int)relax_style_c;
    else if (sscanf(line, "relax_timing_spread=%f", &relax_timing_spread_f) == 1) cfg_relax_timing_spread = relax_timing_spread_f;
    else if (sscanf(line, "relax_timing_offset=%f", &relax_timing_offset_f) == 1) cfg_relax_timing_offset = ImClamp(relax_timing_offset_f, -20.0f, 20.0f);
    else if (sscanf(line, "relax_check_pos=%d", &relax_check_pos_i) == 1)     cfg_relax_check_pos = relax_check_pos_i;
    else if (sscanf(line, "relax_alt_streams=%d", &relax_alt_streams_i) == 1) cfg_relax_alt_streams = relax_alt_streams_i;
    else if (sscanf(line, "relax_human_alt=%d", &relax_human_alt_i) == 1)     cfg_relax_human_alt = relax_human_alt_i;
    else if (sscanf(line, "relax_alt_singletap_bias=%f", &relax_alt_singletap_bias_f) == 1) cfg_relax_alt_singletap_bias = ImClamp(relax_alt_singletap_bias_f, 0.0f, 100.0f);
    else if (sscanf(line, "relax_alt_threshold_ms=%f", &relax_alt_threshold_ms_f) == 1)     cfg_relax_alt_threshold_ms = ImClamp(relax_alt_threshold_ms_f, 110.0f, 260.0f);
    else if (sscanf(line, "relax_dominant_key=%d", &relax_dominant_key_i) == 1) cfg_relax_dominant_key = ImClamp(relax_dominant_key_i, 0, 1);
    else if (sscanf(line, "relax_hold_sliders=%d", &relax_hold_sliders_i) == 1) cfg_relax_hold_sliders = relax_hold_sliders_i;
    else if (sscanf(line, "relax_key_sim_lazer=%d", &relax_key_sim_lazer_i) == 1) cfg_relax_key_sim_lazer = relax_key_sim_lazer_i;
    else if (sscanf(line, "relax_tap_hold_ms=%f", &relax_tap_hold_ms_f) == 1) cfg_relax_tap_hold_ms = ImClamp(relax_tap_hold_ms_f, 18.0f, 85.0f);
    else if (sscanf(line, "relax_nerve_drift=%d", &relax_nerve_drift_i) == 1) cfg_relax_nerve_drift = relax_nerve_drift_i;
    else if (sscanf(line, "relax_lazer_left=%c", &relax_lazer_left_c) == 1) cfg_relax_lazer_left[0] = (relax_lazer_left_c >= 'A' && relax_lazer_left_c <= 'Z') ? relax_lazer_left_c : 'Z';
    else if (sscanf(line, "relax_lazer_right=%c", &relax_lazer_right_c) == 1) cfg_relax_lazer_right[0] = (relax_lazer_right_c >= 'A' && relax_lazer_right_c <= 'Z') ? relax_lazer_right_c : 'X';
    else if (sscanf(line, "relax_imperfect=%d", &relax_imperfect_i) == 1) cfg_relax_imperfect_enabled = relax_imperfect_i;
    else if (sscanf(line, "relax_chance_100=%f", &relax_chance_100_f) == 1) cfg_relax_chance_100 = ImClamp(relax_chance_100_f, 0.0f, 50.0f);
    else if (sscanf(line, "relax_chance_50=%f", &relax_chance_50_f) == 1) cfg_relax_chance_50 = ImClamp(relax_chance_50_f, 0.0f, 25.0f);
    else if (sscanf(line, "relax_chance_miss=%f", &relax_chance_miss_f) == 1) cfg_relax_chance_miss = ImClamp(relax_chance_miss_f, 0.0f, 20.0f);
    else if (sscanf(line, "relax_miss_bias=%d", &relax_miss_bias_i) == 1) cfg_relax_miss_bias = ImClamp(relax_miss_bias_i, 0, 2);
    else if (sscanf(line, "aimbot=%d", &aimbot_lock_i) == 1)                  cfg_aimbot_lock = aimbot_lock_i;
    else if (sscanf(line, "aimbot_idle_wander=%d", &aimbot_idle_wander_i) == 1) cfg_aimbot_idle_wander = aimbot_idle_wander_i;
    else if (sscanf(line, "aimbot_idle_style=%d", &aimbot_idle_style_i) == 1) cfg_aimbot_idle_style = ImClamp(aimbot_idle_style_i, 0, 3);
    else if (sscanf(line, "aimbot_idle_rest_bias=%f", &aimbot_idle_rest_bias_f) == 1) cfg_aimbot_idle_rest_bias = ImClamp(aimbot_idle_rest_bias_f, 0.0f, 100.0f);
    else if (sscanf(line, "aimbot_wander_speed=%f", &aimbot_wander_speed_f) == 1) cfg_aimbot_wander_speed = aimbot_wander_speed_f;
    else if (sscanf(line, "aimbot_arc_strength=%f", &aimbot_arc_strength_f) == 1) cfg_aimbot_arc_strength = aimbot_arc_strength_f;
    else if (sscanf(line, "aimbot_random_offset=%f", &aimbot_random_offset_f) == 1) cfg_aimbot_random_offset = aimbot_random_offset_f;
    else if (sscanf(line, "aimbot_device=%d", &aimbot_device_i) == 1) cfg_aimbot_device = ImClamp(aimbot_device_i, 0, 1);
    else if (sscanf(line, "aimbot_pivot=%d", &aimbot_pivot_style_i) == 1) cfg_aimbot_pivot_style = ImClamp(aimbot_pivot_style_i, 0, 1);
    else if (sscanf(line, "aimbot_pen_grip=%d", &aimbot_pen_grip_i) == 1) cfg_aimbot_pen_grip = ImClamp(aimbot_pen_grip_i, 0, 1);
    else if (sscanf(line, "aimbot_handedness=%d", &aimbot_handedness_i) == 1) cfg_aimbot_handedness = ImClamp(aimbot_handedness_i, 0, 1);
    else if (sscanf(line, "aimbot_overshoot=%f", &aimbot_overshoot_f) == 1) cfg_aimbot_overshoot = ImClamp(aimbot_overshoot_f, 0.0f, 100.0f);
    else if (sscanf(line, "spins_per_minute=%d", &spins_per_minute_i) == 1)   cfg_spins_per_minute = spins_per_minute_i;
    else if (sscanf(line, "spinner_radius=%f", &spinner_radius_f) == 1)       cfg_spinner_radius = ImClamp(spinner_radius_f, 14.0f, 65.0f);
    else if (sscanf(line, "spinner_direction=%d", &spinner_direction_i) == 1) cfg_spinner_direction = ImClamp(spinner_direction_i, 0, 1);
    else if (sscanf(line, "spinner_pattern=%d", &spinner_pattern_i) == 1)     cfg_spinner_pattern = ImClamp(spinner_pattern_i, 0, 2);
    else if (sscanf(line, "spinner_aspect=%f", &spinner_aspect_f) == 1)       cfg_spinner_aspect = ImClamp(spinner_aspect_f, 0.25f, 0.90f);
    else if (sscanf(line, "spinner_imperfection=%f", &spinner_imperfection_f) == 1) cfg_spinner_imperfection = ImClamp(spinner_imperfection_f, 0.0f, 100.0f);
    else if (sscanf(line, "fraction_modifier=%f", &fraction_modifier_f) == 1) cfg_fraction_modifier = fraction_modifier_f;
    else if (sscanf(line, "replay=%d", &replay_i) == 1)                       cfg_replay_enabled = replay_i;
    else if (sscanf(line, "replay_aim=%d", &replay_aim_i) == 1)               cfg_replay_aim = replay_aim_i;
    else if (sscanf(line, "replay_keys=%d", &replay_keys_i) == 1)             cfg_replay_keys = replay_keys_i;
    else if (sscanf(line, "replay_hardrock=%d", &replay_hr_i) == 1)           cfg_replay_hardrock = replay_hr_i;
    else if (sscanf(line, "replay_auto_rec=%d", &replay_auto_rec_i) == 1)     cfg_replay_auto_record = replay_auto_rec_i;
    else if (sscanf(line, "replay_rec_csv=%d", &replay_rec_csv_i) == 1)       cfg_replay_record_csv = replay_rec_csv_i;
    else if (sscanf(line, "replay_rec_auto=%d", &replay_rec_auto_i) == 1)     cfg_replay_record_autoplay = replay_rec_auto_i;
    else if (sscanf(line, "replay_min_dist=%f", &replay_min_dist_f) == 1)     cfg_replay_rec_min_dist_pf = ImClamp(replay_min_dist_f, 0.01f, 3.00f);
    else if (sscanf(line, "replay_mimic=%d", &replay_mimic_i) == 1)           cfg_replay_mimic_style = replay_mimic_i;
    else if (sscanf(line, "replay_mimic_blend=%f", &replay_mimic_blend_f) == 1) cfg_replay_mimic_blend = ImClamp(replay_mimic_blend_f, 0.0f, 100.0f);
    else if (sscanf(line, "replay_time_off=%f", &replay_time_off_f) == 1)     cfg_replay_time_offset_ms = ImClamp(replay_time_off_f, -150.0f, 150.0f);
    else if (sscanf(line, "sm_lock=%d", &score_multiplier_i) == 1)            cfg_score_multiplier_enabled = score_multiplier_i;
    else if (sscanf(line, "sm_value=%f", &score_multiplier_value_f) == 1)     cfg_score_multiplier_value = score_multiplier_value_f;
    else if (sscanf(line, "drpc=%d", &drpc_enabled_i) == 1)  cfg_drpc_enabled = drpc_enabled_i;
    else if (sscanf(line, "drpc_state=%511[^\n]", cfg_drpc_state) == 1) {}
    else if (sscanf(line, "drpc_large=%511[^\n]", cfg_drpc_large_text) == 1) {}
    else if (sscanf(line, "drpc_small=%511[^\n]", cfg_drpc_small_text) == 1) {}
    else if (sscanf(line, "fl=%d", &flashlight_enabled_i) == 1)               cfg_flashlight_enabled = flashlight_enabled_i;
    else if (sscanf(line, "hd=%d", &hidden_remover_enabled_i) == 1)           cfg_hidden_remover_enabled = hidden_remover_enabled_i;
    else if (sscanf(line, "tw_lock=%d", &timewarp_enabled_i) == 1)            cfg_timewarp_enabled = timewarp_enabled_i;
    else if (sscanf(line, "tw_value=%lf", &timewarp_playback_rate_d) == 1)    cfg_timewarp_playback_rate = timewarp_playback_rate_d;
    else if (sscanf(line, "jump_window=%d", &jump_window_i) == 1)             cfg_jumping_window = jump_window_i;
    else if (sscanf(line, "show_debug=%d", &show_debug_i) == 1)               cfg_show_debug_log = show_debug_i;
    else if (sscanf(line, "pp_counter=%d", &pp_counter_i) == 1)               cfg_pp_counter_enabled = pp_counter_i;
    else if (sscanf(line, "pp_details=%d", &pp_details_i) == 1)               cfg_pp_show_details = pp_details_i;
    else if (sscanf(line, "pp_hud_x=%f", &pp_hud_x_f) == 1)                   cfg_pp_hud_x = pp_hud_x_f;
    else if (sscanf(line, "pp_hud_y=%f", &pp_hud_y_f) == 1)                   cfg_pp_hud_y = pp_hud_y_f;
    else if (sscanf(line, "pp_hud_scale=%f", &pp_hud_scale_f) == 1)           cfg_pp_hud_scale = pp_hud_scale_f;
    else if (sscanf(line, "pp_hud_opacity=%f", &pp_hud_opacity_f) == 1)       cfg_pp_hud_opacity = pp_hud_opacity_f;
    else if (sscanf(line, "pp_hud_theme=%d", &pp_hud_theme_i) == 1)           cfg_pp_hud_theme = pp_hud_theme_i;
    else if (sscanf(line, "pp_show_map_stats=%d", &pp_show_map_stats_i) == 1) cfg_pp_show_map_stats = pp_show_map_stats_i;
    else if (sscanf(line, "pp_show_acc_ur=%d", &pp_show_acc_ur_i) == 1)       cfg_pp_show_acc_ur = pp_show_acc_ur_i;
    else if (sscanf(line, "pp_show_hits=%d", &pp_show_hits_i) == 1)           cfg_pp_show_hits = pp_show_hits_i;
    else if (sscanf(line, "pp_decimals=%d", &pp_decimals_i) == 1)             cfg_pp_decimals = pp_decimals_i;
    else if (sscanf(line, "pp_only=%d", &pp_only_i) == 1)                     cfg_pp_only = pp_only_i;

#if defined(FR_DEBUG) && !defined(FR_LOG_TO_CONSOLE)
    cfg_show_debug_log = true;
#endif // FR_DEBUG
}

void set_imgui_ini_handler()
{
    ImGuiSettingsHandler ini_handler;
    ini_handler.TypeName = "Config";
    ini_handler.TypeHash = ImHashStr("Config");
    ini_handler.ClearAllFn = ConfigHandler_ClearAll;
    ini_handler.ReadOpenFn = ConfigHandler_ReadOpen;
    ini_handler.ReadLineFn = ConfigHandler_ReadLine;
    ini_handler.ApplyAllFn = ConfigHandler_ApplyAll;
    ini_handler.WriteAllFn = ConfigHandler_WriteAll;
    ImGui::AddSettingsHandler(&ini_handler);
}

void draw_help_marker(const char *desc)
{
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(1.00f, 0.58f, 0.78f, 0.88f), "(?)");
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
        ImGui::TextUnformatted(desc);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

void draw_tab_subtitle(const char *desc)
{
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.74f, 0.76f, 0.82f, 0.90f));
    ImGui::TextWrapped("%s", desc);
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(0.0f, 4.0f));
}

static bool idle_slider_float(const char *label, float *v, float v_min, float v_max, const char *format)
{
    ImGui::PushItemWidth(ImGui::GetFontSize() * 13.5f);
    bool value_changed = ImGui::SliderFloat(label, v, v_min, v_max, format);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Ctrl + Klik untuk ketik angka, atau pakai tombol - / +");
    ImGui::PopItemWidth();

    const float step = (v_max - v_min <= 15.0f) ? 0.1f : 1.0f;
    ImGui::PushID(label);
    ImGui::SameLine();
    if (ImGui::Button("-"))
    {
        *v = ImClamp(*v - step, v_min, v_max);
        value_changed = true;
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    }
    ImGui::SameLine();
    if (ImGui::Button("+"))
    {
        *v = ImClamp(*v + step, v_min, v_max);
        value_changed = true;
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    }
    ImGui::PopID();
    return value_changed;
}

void draw_aimbot_idle_settings_ui()
{
    if (ImGui::Checkbox("Idle Wander", &cfg_aimbot_idle_wander))
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    draw_help_marker("Gerakan kursor santai saat intro/break panjang agar kursor tidak diam kaku seperti bot.\nTidak pernah mengintip posisi circle sebelum muncul.");
    if (!cfg_aimbot_idle_wander)
        return;

    ImGui::Dummy(ImVec2(0.0f, 0.5f));
    const char *idle_styles[] = { "Adaptive (Bot Mix)", "Always Move (Roam)", "Chill / Mostly Rest", "Playful (Jumps & Swirls)" };
    ImGui::PushItemWidth(ImGui::GetFontSize() * 13.5f);
    if (ImGui::BeginCombo("Idle Style", idle_styles[ImClamp(cfg_aimbot_idle_style, 0, 3)]))
    {
        for (int i = 0; i < 4; i++)
        {
            const bool is_selected = (cfg_aimbot_idle_style == i);
            if (ImGui::Selectable(idle_styles[i], is_selected))
            {
                cfg_aimbot_idle_style = i;
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            }
            if (is_selected)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    ImGui::PopItemWidth();
    draw_help_marker("Bot variasi gerak kursor saat intro/break/outro:\n- Adaptive (Bot Mix): gabung tur bebas, phantom jumps, swirl, orbit dinamis & istirahat alami (Rekomendasi)\n- Always Move (Roam): terus menjelajah & bergerak tanpa berhenti\n- Chill / Mostly Rest: lebih santai dengan banyak istirahat napas\n- Playful (Jumps & Swirls): aktif melompat & memutar pen secara spontan");

    ImGui::Dummy(ImVec2(0.0f, 0.5f));
    idle_slider_float("##aimbot_wander_speed", &cfg_aimbot_wander_speed, 150.0f, 950.0f, "Wander Speed: %.0f");
    if (ImGui::IsItemDeactivatedAfterEdit())
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    draw_help_marker("Kecepatan gerak kursor saat break/intro (unit/detik).\nRekomendasi natural: 380 - 650.");

    if (cfg_aimbot_idle_style != 1)
    {
        ImGui::Dummy(ImVec2(0.0f, 0.5f));
        idle_slider_float("##aimbot_idle_rest", &cfg_aimbot_idle_rest_bias, 0.0f, 100.0f, "Rest Chance: %.0f%%");
        if (ImGui::IsItemDeactivatedAfterEdit())
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        draw_help_marker("Peluang kursor beristirahat diam sejenak saat break (khusus Adaptive / Tired).\nRekomendasi: 30% - 50%.");
    }
}

void draw_aimbot_tablet_settings_ui()
{
    const char *devices[] = { "Pen Tablet", "Mouse" };
    ImGui::PushItemWidth(ImGui::GetFontSize() * 13.5f);
    if (ImGui::BeginCombo("Input Device", devices[ImClamp(cfg_aimbot_device, 0, 1)]))
    {
        for (int i = 0; i < 2; i++)
        {
            const bool is_selected = (cfg_aimbot_device == i);
            if (ImGui::Selectable(devices[i], is_selected))
            {
                cfg_aimbot_device = i;
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            }
            if (is_selected)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    ImGui::PopItemWidth();
    draw_help_marker("Karakter perangkat input:\n- Pen Tablet: alur mulus, slider flow licin, efek snap-bounce ujung pena, tremor halus.\n- Mouse: gerakan lebih kaku/tersegmentasi, koreksi mikro di akhir jump, serta koreksi angkat mouse (drift reset) saat break.");

    ImGui::Dummy(ImVec2(0.0f, 0.5f));
    const char *pivots[] = { "Wrist Aim (Pergelangan)", "Arm Aim (Lengan)" };
    ImGui::PushItemWidth(ImGui::GetFontSize() * 13.5f);
    if (ImGui::BeginCombo("Aim Pivot", pivots[ImClamp(cfg_aimbot_pivot_style, 0, 1)]))
    {
        for (int i = 0; i < 2; i++)
        {
            const bool is_selected = (cfg_aimbot_pivot_style == i);
            if (ImGui::Selectable(pivots[i], is_selected))
            {
                cfg_aimbot_pivot_style = i;
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            }
            if (is_selected)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    ImGui::PopItemWidth();
    draw_help_marker("Poros sendi tumpuan gerakan:\n- Wrist Aim: bertumpu pada pergelangan, jalur melengkung seperti busur panah.\n- Arm Aim: bertumpu pada lengan bawah, jalur lebih luas dan lebih lurus alami.");

    if (cfg_aimbot_device == 0)
    {
        ImGui::Dummy(ImVec2(0.0f, 0.5f));
        const char *grip_styles[] = { "Drag (Steady)", "Hover (Lively)" };
        ImGui::PushItemWidth(ImGui::GetFontSize() * 13.5f);
        if (ImGui::BeginCombo("Pen Grip", grip_styles[ImClamp(cfg_aimbot_pen_grip, 0, 1)]))
        {
            for (int i = 0; i < 2; i++)
            {
                const bool is_selected = (cfg_aimbot_pen_grip == i);
                if (ImGui::Selectable(grip_styles[i], is_selected))
                {
                    cfg_aimbot_pen_grip = i;
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                }
                if (is_selected)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::PopItemWidth();
        draw_help_marker("Gaya pegang pen tablet:\n- Drag (Steady): ujung pen menempel tablet, berat & stabil, pengereman tajam saat berhenti.\n- Hover (Lively): pen melayang tanpa gesekan, lebih lincah dengan jitter gugup halus saat diam/akhir lagu.");
    }

    ImGui::Dummy(ImVec2(0.0f, 0.5f));
    const char *hands[] = { "Right-Handed", "Left-Handed" };
    ImGui::PushItemWidth(ImGui::GetFontSize() * 13.5f);
    if (ImGui::BeginCombo("Wrist Hand", hands[ImClamp(cfg_aimbot_handedness, 0, 1)]))
    {
        for (int i = 0; i < 2; i++)
        {
            const bool is_selected = (cfg_aimbot_handedness == i);
            if (ImGui::Selectable(hands[i], is_selected))
            {
                cfg_aimbot_handedness = i;
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            }
            if (is_selected)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    ImGui::PopItemWidth();
    draw_help_marker("Tangan dominan untuk poros lengkungan pergelangan/lengan:\n- Right-Handed: poros kanan-bawah\n- Left-Handed: poros kiri-bawah");

    ImGui::Dummy(ImVec2(0.0f, 0.5f));
    idle_slider_float("##aimbot_overshoot", &cfg_aimbot_overshoot, 0.0f, 100.0f, "Overshoot: %.0f%%");
    if (ImGui::IsItemDeactivatedAfterEdit())
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    draw_help_marker("Intensitas bablas (overshoot), pantulan pegas ke target berikutnya, & koreksi mikro saat jump cepat.\nSelalu aman di dalam radius circle. Rekomendasi: 35% - 65%.");
}

void draw_aimbot_spinner_settings_ui()
{
    ImGui::PushItemWidth(ImGui::GetFontSize() * 13.5f);
    ImGui::SliderInt("##spins_per_minute", &cfg_spins_per_minute, 0, 600, "Spins Per Minute: %d");
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Ctrl + Klik untuk ketik angka, atau pakai tombol - / +");
    ImGui::PopItemWidth();
    if (ImGui::IsItemDeactivatedAfterEdit())
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    ImGui::SameLine();
    if (ImGui::Button("-##spm_minus"))
    {
        cfg_spins_per_minute = (cfg_spins_per_minute >= 10) ? (cfg_spins_per_minute - 10) : 0;
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    }
    ImGui::SameLine();
    if (ImGui::Button("+##spm_plus"))
    {
        cfg_spins_per_minute = (cfg_spins_per_minute <= 590) ? (cfg_spins_per_minute + 10) : 600;
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    }
    draw_help_marker("Kecepatan putaran otomatis pada Spinner (RPM).\nSet ke 0 untuk matikan auto-spin. Rekomendasi natural: 250 - 340.");

    if (cfg_spins_per_minute > 0)
    {
        ImGui::Dummy(ImVec2(0.0f, 0.5f));
        idle_slider_float("##spinner_radius", &cfg_spinner_radius, 14.0f, 65.0f, "Spin Radius: %.0f");
        if (ImGui::IsItemDeactivatedAfterEdit())
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        draw_help_marker("Radius putaran spinner (unit playfield):\n- 16 - 26: rapat di dalam ring tengah ala pen tablet pro / mrekk (Rekomendasi)\n- 40 - 60: putaran lebar ala mouse");

        ImGui::Dummy(ImVec2(0.0f, 0.5f));
        const char *spin_dirs[] = { "CCW (Pen Tablet)", "CW (Clockwise)" };
        ImGui::PushItemWidth(ImGui::GetFontSize() * 13.5f);
        if (ImGui::BeginCombo("Spin Direction", spin_dirs[ImClamp(cfg_spinner_direction, 0, 1)]))
        {
            for (int i = 0; i < 2; i++)
            {
                const bool is_selected = (cfg_spinner_direction == i);
                if (ImGui::Selectable(spin_dirs[i], is_selected))
                {
                    cfg_spinner_direction = i;
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                }
                if (is_selected)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::PopItemWidth();
        draw_help_marker("Arah putaran spinner:\n- CCW: berlawanan jarum jam (umum dipakai pro player pen tablet tangan kanan)\n- CW: searah jarum jam");

        ImGui::Dummy(ImVec2(0.0f, 0.5f));
        const char *spin_patterns[] = {
            "Classic Oval (Lama)",
            "Multi-Axis Sphere (Gambar 6)",
            "Orbital Precession (360 Halus)"
        };
        ImGui::PushItemWidth(ImGui::GetFontSize() * 13.5f);
        if (ImGui::BeginCombo("Spin Pattern", spin_patterns[ImClamp(cfg_spinner_pattern, 0, 2)]))
        {
            for (int i = 0; i < 3; i++)
            {
                const bool is_selected = (cfg_spinner_pattern == i);
                if (ImGui::Selectable(spin_patterns[i], is_selected))
                {
                    cfg_spinner_pattern = i;
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                }
                if (is_selected)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::PopItemWidth();
        draw_help_marker("Pola lintasan spinner:\n- Classic Oval: oval pen tablet hampir bulat (lama)\n- Multi-Axis Sphere: bergantian halus melewati 4 bidang elips bola langit (U-S horizontal, Q-E diagonal, KLU-KLS curam, e-d hijau)\n- Orbital Precession: elips miring tipis yang sudutnya terus berputar 360 derajat");

        if (cfg_spinner_pattern != 0)
        {
            ImGui::Dummy(ImVec2(0.0f, 0.5f));
            idle_slider_float("##spinner_aspect", &cfg_spinner_aspect, 0.25f, 0.90f, "Ellipse Aspect: %.2f");
            if (ImGui::IsItemDeactivatedAfterEdit())
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            draw_help_marker("Kelangsingan elips spinner (rasio minor/major):\n- 0.30 - 0.42: elips miring tipis seperti diagram bola langit (Rekomendasi)\n- 0.70 - 0.90: lebih bulat mendekati lingkaran");
        }

        ImGui::Dummy(ImVec2(0.0f, 0.5f));
        idle_slider_float("##spinner_imperfection", &cfg_spinner_imperfection, 0.0f, 100.0f, "Spin Messiness: %.0f%%");
        if (ImGui::IsItemDeactivatedAfterEdit())
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        draw_help_marker("Tingkat ketidakrapian / variasi organik putaran spinner:\n- 0%: rapi geometris\n- 55 - 75%: natural seperti tangan manusia (Rekomendasi)\n- 85 - 100%: sangat longgar & acak tiap putaran");
    }
}

void draw_relax_shared_settings_ui(bool is_lazer, char *left_k, char *right_k)
{
    const bool show_keys = !is_lazer || cfg_relax_key_sim_lazer;
    if (show_keys && left_k && right_k)
    {
        ImGui::Dummy(ImVec2(0.0f, 3.0f));
        ImGui::PushItemWidth(ImGui::CalcTextSize("X").x * 1.85f);
        if (ImGui::InputText("Left Click", left_k, 2, ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_AutoSelectAll) && is_lazer)
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        ImGui::SameLine();
        if (ImGui::InputText("Right Click", right_k, 2, ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_AutoSelectAll) && is_lazer)
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        ImGui::PopItemWidth();
        draw_help_marker("Huruf tombol keyboard K1 (Left Click) dan K2 (Right Click) yang dipakai di pengaturan osu! (mis. Z dan X).");

        ImGui::Dummy(ImVec2(0.0f, 3.0f));
        const char *dominant_items[] = { "Left Click", "Right Click" };
        ImGui::PushItemWidth(ImGui::GetFontSize() * 10.0f);
        if (ImGui::BeginCombo("Dominant Key", dominant_items[ImClamp(cfg_relax_dominant_key, 0, 1)]))
        {
            for (int i = 0; i < 2; i++)
            {
                const bool is_selected = (cfg_relax_dominant_key == i);
                if (ImGui::Selectable(dominant_items[i], is_selected))
                {
                    cfg_relax_dominant_key = i;
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                }
                if (is_selected)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::PopItemWidth();
        draw_help_marker("Jari/tombol utama yang dipakai saat SingleTap, setelah break panjang, atau saat memulai frasa ritme baru.");

        ImGui::Dummy(ImVec2(.0f, 4.f));
        if (ImGui::RadioButton("SingleTap", &cfg_relax_style, 's'))
        {
            FR_INFO("SingleTap Mode");
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        }
        ImGui::SameLine();
        if (ImGui::RadioButton("Alternate", &cfg_relax_style, 'a'))
        {
            FR_INFO("Alternate Mode");
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        }
        draw_help_marker("Gaya klik:\n- SingleTap: dominan 1 jari untuk jump & otomatis alternate di stream.\n- Alternate: bergantian K1/K2 (bisa dicampur SingleTap agar lebih manusiawi).");
    }

    ImGui::Dummy(ImVec2(.0f, 4.f));
    idle_slider_float("##relax_timing_spread", &cfg_relax_timing_spread, 0.0f, 60.0f, "Timing Spread: %.0f ms");
    if (ImGui::IsItemDeactivatedAfterEdit())
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    {
        char spread_tip[220];
        const float half_ms = cfg_relax_timing_spread * 0.5f;
        const int est_ur = (int)((cfg_relax_timing_spread / 4.899f) * 10.0f + 0.5f);
        stbsp_snprintf(spread_tip, sizeof(spread_tip),
            "Variasi acak timing klik: +-%.1f ms (estimasi ~UR %d).\n0 ms = super akurat | 20 - 35 ms = natural manusia.",
            half_ms, est_ur);
        draw_help_marker(spread_tip);
    }

    idle_slider_float("##relax_timing_offset", &cfg_relax_timing_offset, -20.0f, 20.0f, "Timing Offset: %+.0f ms");
    if (cfg_relax_timing_offset > -0.5f && cfg_relax_timing_offset < 0.5f)
        cfg_relax_timing_offset = 0.0f;
    if (ImGui::IsItemDeactivatedAfterEdit())
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    draw_help_marker("Geser pusat timing klik:\n(-) lebih cepat / early | 0 ms = tengah | (+) lebih santai / late.\nGunakan bila Hit Error Bar cenderung terlalu kiri atau kanan.");

    if (show_keys)
    {
        idle_slider_float("##relax_tap_hold", &cfg_relax_tap_hold_ms, 18.0f, 85.0f, "Key Hold: %.0f ms");
        if (ImGui::IsItemDeactivatedAfterEdit())
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        draw_help_marker("Rata-rata durasi tombol ditahan sebelum dilepas (keyup), dengan variasi natural agar pola tap tampak organik.\nOtomatis dipendekkan aman pada stream cepat. Rekomendasi: 35 - 50 ms.");
    }

    if (ImGui::Checkbox("Nerve Timing Drift", &cfg_relax_nerve_drift))
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    draw_help_marker("Sedikit menambah variasi timing spread (+0% hingga +25%) saat bermain lama/akhir lagu seperti faktor gugup tangan manusia.");

    if (!show_keys)
        return;

    const auto draw_alt_threshold_slider = [](const char *id, const char *fmt, const char *desc)
    {
        idle_slider_float(id, &cfg_relax_alt_threshold_ms, 110.0f, 260.0f, fmt);
        if (ImGui::IsItemDeactivatedAfterEdit())
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        char thr_tip[180];
        const int bpm_1_4 = (int)(15000.0f / cfg_relax_alt_threshold_ms + 0.5f);
        const int bpm_1_2 = (int)(30000.0f / cfg_relax_alt_threshold_ms + 0.5f);
        stbsp_snprintf(thr_tip, sizeof(thr_tip), "%s <= %.0f ms\n(~%d BPM 1/4 stream | ~%d BPM 1/2 jump).\nRekomendasi: 165 - 185 ms.",
            desc, cfg_relax_alt_threshold_ms, bpm_1_4, bpm_1_2);
        draw_help_marker(thr_tip);
    };

    ImGui::Dummy(ImVec2(.0f, 4.f));
    if (cfg_relax_style == 'a')
    {
        if (ImGui::Checkbox("Humanize Alternate (Mix SingleTap)", &cfg_relax_human_alt))
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        draw_help_marker("Mencampur klik SingleTap di bagian santai/setelah jeda agar pola Key Overlay tidak bergantian kaku 100%.");

        if (cfg_relax_human_alt)
        {
            idle_slider_float("##relax_alt_mix", &cfg_relax_alt_singletap_bias, 0.0f, 100.0f, "SingleTap Mix: %.0f%%");
            if (ImGui::IsItemDeactivatedAfterEdit())
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            draw_help_marker("Persentase kecenderungan memakai jari dominan di pola santai.\nRekomendasi: 45% - 65%.");

            draw_alt_threshold_slider("##relax_alt_threshold", "Always Alt Under: %.0f ms", "Wajib bergantian jari jika jarak antar-note");
        }
    }
    else
    {
        if (ImGui::Checkbox("Auto-Alt Streams", &cfg_relax_alt_streams))
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        draw_help_marker("Otomatis pindah ke alternate saat bertemu stream/burst cepat agar tidak fingerlock.");

        if (cfg_relax_alt_streams)
            draw_alt_threshold_slider("##relax_stream_gap", "Stream Gap: %.0f ms", "Otomatis alternate saat jarak antar-note");
    }

    ImGui::Dummy(ImVec2(.0f, 6.f));
    if (ImGui::Checkbox("Humanize Accuracy (100 / 50 / Miss)", &cfg_relax_imperfect_enabled))
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    draw_help_marker("Menambahkan peluang alami mendapat skor 100 (Ok), 50 (Meh), dan Miss pada Circle agar akurasi terlihat manusiawi.\nSlider dan Spinner tetap aman dari miss sengaja.");

    if (cfg_relax_imperfect_enabled)
    {
        ImGui::Indent(12.0f);
        idle_slider_float("##relax_chance_100", &cfg_relax_chance_100, 0.0f, 50.0f, "100 (Ok) Chance: %.1f%%");
        if (ImGui::IsItemDeactivatedAfterEdit())
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        draw_help_marker("Persentase peluang Circle diklik sedikit meleset ke jendela skor 100 (berdasarkan OD beatmap).");

        idle_slider_float("##relax_chance_50", &cfg_relax_chance_50, 0.0f, 25.0f, "50 (Meh) Chance: %.1f%%");
        if (ImGui::IsItemDeactivatedAfterEdit())
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        draw_help_marker("Persentase peluang Circle diklik jauh ke jendela skor 50.");

        idle_slider_float("##relax_chance_miss", &cfg_relax_chance_miss, 0.0f, 20.0f, "Miss Chance: %.1f%%");
        if (ImGui::IsItemDeactivatedAfterEdit())
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        draw_help_marker("Persentase peluang melewatkan klik pada Circle sehingga tercatat Miss alami (ada cooldown anti-Notelock di stream).");

        const char *bias_items[] = { "Natural Mix (Early & Late)", "Early Tendency (Kiri Bar)", "Late Tendency (Kanan Bar)" };
        ImGui::SetNextItemWidth(195.0f);
        if (ImGui::BeginCombo("Error Direction", bias_items[ImClamp(cfg_relax_miss_bias, 0, 2)]))
        {
            for (int i = 0; i < 3; ++i)
            {
                const bool is_sel = (cfg_relax_miss_bias == i);
                if (ImGui::Selectable(bias_items[i], is_sel))
                {
                    cfg_relax_miss_bias = i;
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                }
                if (is_sel)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        draw_help_marker("Arah ketukan 100 / 50 pada Hit Error Bar:\n- Natural Mix: campuran alami agak cepat & agak telat.\n- Early: dominan kiri | Late: dominan kanan.");

        float p100 = ImClamp(cfg_relax_chance_100, 0.0f, 50.0f);
        float p50 = ImClamp(cfg_relax_chance_50, 0.0f, 25.0f);
        float pmiss = ImClamp(cfg_relax_chance_miss, 0.0f, 20.0f);
        const float sum_p = p100 + p50 + pmiss;
        if (sum_p > 100.0f)
        {
            const float sc = 100.0f / sum_p;
            p100 *= sc; p50 *= sc; pmiss *= sc;
        }
        const float p300 = ImMax(0.0f, 100.0f - p100 - p50 - pmiss);
        const float est_acc = p300 + (p100 / 3.0f) + (p50 / 6.0f);
        ImGui::TextColored(ImVec4(0.85f, 0.85f, 0.90f, 0.88f), "Est. Acc: ~%.1f%% (300: %.1f%%)", est_acc, p300);
        ImGui::Unindent(12.0f);
    }
}

void draw_replay_recorder_shared_ui(bool is_lazer)
{
    g_replay_motion.init();
    const ReplayMotionStatus st = g_replay_motion.get_status();

    ImGui::TextColored(ImVec4(1.00f, 0.45f, 0.70f, 1.00f), "Replay Motion Recorder");
    if (st.is_recording)
    {
        ImGui::TextColored(ImVec4(0.35f, 0.95f, 0.55f, 1.00f),
                           "Status: MEREKAM REPLAY LIVE (%u sampel gerak | %.1fs)",
                           st.live_frames, st.live_duration_sec);
        ImGui::TextWrapped("Beatmap: %s (+%s) | Kursor: (%.1f, %.1f) @ %.0f pf/s",
                           st.live_beatmap[0] ? st.live_beatmap : "Unknown",
                           st.live_mods[0] ? st.live_mods : "NoMod",
                           st.live_last_pf_x, st.live_last_pf_y, st.live_speed_pf);
    }
    else
    {
        ImGui::TextColored(ImVec4(0.75f, 0.76f, 0.82f, 0.90f),
                           "Status: Standby (tonton replay pemain lain untuk otomatis mencatat gerakan kursor)");
    }

    if (ImGui::Checkbox("Auto-Record Saat Nonton Replay", &cfg_replay_auto_record))
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    draw_help_marker("Otomatis mendeteksi saat kamu menonton replay orang dan mencatat setiap perpindahan kursor ke folder freedom_replays/.");

    if (ImGui::Checkbox("Simpan Juga Salinan CSV", &cfg_replay_record_csv))
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    draw_help_marker("Selain file .frec untuk diputar/dianalisis, juga membuat file .csv (time_ms, pf_x, pf_y, speed, accel) yang bisa dibuka di Excel.");

    if (is_lazer)
    {
        if (ImGui::Checkbox("Rekam Juga Mod Autoplay", &cfg_replay_record_autoplay))
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        draw_help_marker("Secara default hanya merekam saat membuka Replay pemain lain (ReplayPlayer). Centang ini jika ingin merekam gerakan Autoplay mod juga.");
    }

    idle_slider_float("##replay_min_dist", &cfg_replay_rec_min_dist_pf, 0.01f, 2.00f, "Min Gerak Catat: %.2f pf");
    if (ImGui::IsItemDeactivatedAfterEdit())
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    draw_help_marker("Jarak perpindahan minimum (unit playfield 512x384) sebelum sampel dicatat. Nilai kecil (0.05 - 0.15) menangkap micro-shake halus.");

    static char save_msg[280] = {0};
    if (ImGui::Button("Simpan Rekaman Sekarang"))
    {
        char out_name[260] = {0};
        if (g_replay_motion.save_current_or_loaded(cfg_replay_record_csv, out_name, sizeof(out_name)))
            stbsp_snprintf(save_msg, sizeof(save_msg), "Tersimpan: %s", out_name);
        else
            stbsp_snprintf(save_msg, sizeof(save_msg), "Belum ada cukup sampel gerakan (< 4 frame).");
    }
    ImGui::SameLine();
    if (ImGui::Button("Refresh Daftar"))
        g_replay_motion.scan_saved_files();
    if (save_msg[0] != '\0')
        ImGui::TextColored(ImVec4(0.95f, 0.78f, 0.90f, 1.0f), "%s", save_msg);

    ImGui::Dummy(ImVec2(0.0f, 3.0f));
    ImGui::Separator();
    ImGui::TextColored(ImVec4(1.00f, 0.45f, 0.70f, 1.00f), "Arsip Rekaman & Profil Gaya (.frec)");
    ImGui::TextColored(ImVec4(0.70f, 0.72f, 0.78f, 0.85f), "Folder: %s", g_replay_motion.get_storage_dir());

    std::vector<SavedMotionEntry> files = g_replay_motion.get_saved_files_copy();
    static int selected_idx = 0;
    if (selected_idx >= (int)files.size())
        selected_idx = (files.empty() ? 0 : (int)files.size() - 1);

    if (files.empty())
    {
        ImGui::TextDisabled("Belum ada rekaman .frec tersimpan.");
    }
    else
    {
        const SavedMotionEntry &cur_entry = files[selected_idx];
        char combo_preview[280] = {0};
        stbsp_snprintf(combo_preview, sizeof(combo_preview), "%s (%u f | %.0fs)",
                       cur_entry.filename, cur_entry.frame_count, cur_entry.duration_sec);
        ImGui::SetNextItemWidth(265.0f);
        if (ImGui::BeginCombo("##frec_list", combo_preview))
        {
            for (int i = 0; i < (int)files.size(); ++i)
            {
                char item_lbl[300] = {0};
                stbsp_snprintf(item_lbl, sizeof(item_lbl), "%s [%u f | %.0f pf/s]##%d",
                               files[i].filename, files[i].frame_count, files[i].avg_speed_pf, i);
                const bool is_sel = (selected_idx == i);
                if (ImGui::Selectable(item_lbl, is_sel))
                    selected_idx = i;
                if (is_sel)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Muat"))
        {
            if (g_replay_motion.load_file(files[selected_idx].full_path))
                stbsp_snprintf(save_msg, sizeof(save_msg), "Dimuat: %s", files[selected_idx].filename);
        }
        ImGui::SameLine();
        if (ImGui::Button("Hapus"))
        {
            if (g_replay_motion.delete_file(files[selected_idx].full_path))
                stbsp_snprintf(save_msg, sizeof(save_msg), "Dihapus.");
        }
    }

    if (st.has_loaded && st.loaded_profile.valid)
    {
        const MotionProfile &p = st.loaded_profile;
        ImGui::TextWrapped("Aktif: %s (%s | +%s)",
                           st.loaded_filename[0] ? st.loaded_filename : p.beatmap_name,
                           p.source_name[0] ? p.source_name : "Replay",
                           p.mods_name[0] ? p.mods_name : "NoMod");
        ImGui::Text("Sampel: %u | Durasi: %.1fs | Speed Avg/Cruise/Peak: %.0f / %.0f / %.0f pf/s",
                    p.sample_count, p.duration_sec, p.avg_speed_pf, p.cruise_speed_pf, p.peak_speed_pf);
        ImGui::Text("Arc: %.2f | Overshoot Rate: %.0f%% (Mag %.2f) | Shake RMS: %.2f pf",
                    p.avg_arc_ratio, p.overshoot_rate * 100.0f, p.avg_overshoot_ratio, p.micro_shake_rms_pf);
        ImGui::TextColored(ImVec4(0.55f, 0.90f, 1.00f, 1.00f), "Deteksi Gaya: %s (%s)",
                           p.suggested_device == 0 ? "Pen Tablet" : "Mouse",
                           p.suggested_grip == 0 ? "Drag (Stabil)" : "Hover (Getar Halus)");
    }

    ImGui::Dummy(ImVec2(0.0f, 3.0f));
    ImGui::Separator();
    ImGui::TextColored(ImVec4(1.00f, 0.45f, 0.70f, 1.00f), "Gunakan Data Pergerakan Saat Bermain");

    if (ImGui::Checkbox("Tiru Gaya Aimbot (Semua Beatmap)", &cfg_replay_mimic_style))
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    draw_help_marker("Menerapkan karakteristik gerak dari rekaman aktif (arc, overshoot, tempo speed, shake, tablet/mouse) ke Aimbot saat bermain beatmap mana pun.");

    if (cfg_replay_mimic_style)
    {
        ImGui::Indent(12.0f);
        idle_slider_float("##replay_mimic_blend", &cfg_replay_mimic_blend, 0.0f, 100.0f, "Mimic Blend: %.0f%%");
        if (ImGui::IsItemDeactivatedAfterEdit())
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        draw_help_marker("Persentase campuran gaya replay terhadap setelan Aimbot manual (75% - 100% = sangat mirip pemain replay).");
        ImGui::Unindent(12.0f);
    }

    if (is_lazer)
    {
        if (ImGui::Checkbox("Follow Recorded Path (Map Sama)", &cfg_replay_enabled))
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        draw_help_marker("Saat bermain map yang sama, kursor mengikuti jalur rekaman .frec aktif tepat sesuai waktu audio.");

        if (cfg_replay_enabled)
        {
            ImGui::Indent(12.0f);
#ifdef FR_LAZER
            if (!st.has_loaded)
            {
                ImGui::TextColored(ImVec4(1.00f, 0.72f, 0.30f, 1.00f),
                                   "Info: Belum ada .frec dimuat. Klik 'Muat' di atas atau masuk map yang sama (auto-muat).");
            }
            else
            {
                const char *st_lbl = (g_lazer_replay_path_state == 1) ? "Mengikuti Path"
                                   : (g_lazer_replay_path_state == 3) ? "Clock di luar durasi .frec"
                                   : (g_lazer_replay_path_state == 4) ? "Menunggu gameplay / unpause"
                                   : "Siap";
                ImGui::TextColored(ImVec4(0.45f, 0.95f, 0.60f, 1.00f),
                                   "Status Path: %s (Clock: %.0f ms)", st_lbl, g_lazer_clock_time_ms);
            }
#endif
            if (ImGui::Checkbox("Aktifkan Gerakan Kursor##lazer_rp_aim", &cfg_replay_aim))
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            if (ImGui::Checkbox("Hardrock Flip Y##lazer_rp_hr", &cfg_replay_hardrock))
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            idle_slider_float("##replay_time_off", &cfg_replay_time_offset_ms, -150.0f, 150.0f, "Time Offset: %.0f ms");
            if (ImGui::IsItemDeactivatedAfterEdit())
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            ImGui::Unindent(12.0f);
        }
    }
    else
    {
        if (ImGui::Checkbox("Hardrock Flip Y##rec_hr", &cfg_replay_hardrock))
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        draw_help_marker("Balik sumbu vertikal Y jika replay dan gameplay berbeda mod HardRock.");

        idle_slider_float("##replay_time_off_leg", &cfg_replay_time_offset_ms, -150.0f, 150.0f, "Time Offset: %.0f ms");
        if (ImGui::IsItemDeactivatedAfterEdit())
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        draw_help_marker("Geser sinkronisasi waktu pemutaran rekaman .frec (+/- ms).");
    }
}

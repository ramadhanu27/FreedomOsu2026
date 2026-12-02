#include "ui/config.h"

int cfg_font_size = 30;
int cfg_spins_per_minute = 300;
bool cfg_mod_menu_visible = true;
float cfg_fraction_modifier = .5f;
bool cfg_replay_enabled = false;
bool cfg_replay_aim = true;
bool cfg_replay_keys = true;
bool cfg_replay_hardrock = false;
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
bool cfg_relax_check_pos = true;
bool cfg_relax_alt_streams = true;
bool cfg_relax_human_alt = true;
float cfg_relax_alt_singletap_bias = 60.0f;
float cfg_relax_alt_threshold_ms = 175.0f;
int cfg_relax_dominant_key = 0;
bool cfg_aimbot_lock = false;
bool cfg_aimbot_idle_wander = true;
int cfg_aimbot_idle_style = 0;
float cfg_aimbot_idle_rest_bias = 35.0f;
float cfg_aimbot_wander_speed = 460.0f;
float cfg_aimbot_arc_strength = 0.08f;
float cfg_aimbot_random_offset = 6.0f;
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
    buf->appendf("font_size=%d\n", cfg_font_size);
    buf->appendf("relax=%d\n", cfg_relax_lock);
    buf->appendf("relax_style=%c\n", (char)cfg_relax_style);
    buf->appendf("relax_timing_spread=%.1f\n", cfg_relax_timing_spread);
    buf->appendf("relax_check_pos=%d\n", (int)cfg_relax_check_pos);
    buf->appendf("relax_alt_streams=%d\n", (int)cfg_relax_alt_streams);
    buf->appendf("relax_human_alt=%d\n", (int)cfg_relax_human_alt);
    buf->appendf("relax_alt_singletap_bias=%.0f\n", cfg_relax_alt_singletap_bias);
    buf->appendf("relax_alt_threshold_ms=%.0f\n", cfg_relax_alt_threshold_ms);
    buf->appendf("relax_dominant_key=%d\n", cfg_relax_dominant_key);
    buf->appendf("aimbot=%d\n", cfg_aimbot_lock);
    buf->appendf("aimbot_idle_wander=%d\n", (int)cfg_aimbot_idle_wander);
    buf->appendf("aimbot_idle_style=%d\n", cfg_aimbot_idle_style);
    buf->appendf("aimbot_idle_rest_bias=%.0f\n", cfg_aimbot_idle_rest_bias);
    buf->appendf("aimbot_wander_speed=%.0f\n", cfg_aimbot_wander_speed);
    buf->appendf("aimbot_arc_strength=%.2f\n", cfg_aimbot_arc_strength);
    buf->appendf("aimbot_random_offset=%.1f\n", cfg_aimbot_random_offset);
    buf->appendf("spins_per_minute=%d\n", cfg_spins_per_minute);
    buf->appendf("fraction_modifier=%.2f\n", cfg_fraction_modifier);
    buf->appendf("replay=%d\n", (int)cfg_replay_enabled);
    buf->appendf("replay_aim=%d\n", (int)cfg_replay_aim);
    buf->appendf("replay_keys=%d\n", (int)cfg_replay_keys);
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
    buf->append("\n");
}

static void ConfigHandler_ReadLine(ImGuiContext *, ImGuiSettingsHandler *, void *, const char *line)
{
    int ar_lock_i, cs_lock_i, od_lock_i, mod_menu_visible_i, font_size_i,
        relax_lock_i, relax_check_pos_i, relax_alt_streams_i, relax_human_alt_i, relax_dominant_key_i, aimbot_lock_i, aimbot_idle_wander_i, aimbot_idle_style_i, spins_per_minute_i, drpc_enabled_i,
        hidden_remover_enabled_i, flashlight_enabled_i, timewarp_enabled_i,
        jump_window_i, replay_i, replay_aim_i, replay_keys_i, score_multiplier_i,
        show_debug_i, pp_counter_i, pp_details_i, pp_hud_theme_i, pp_show_map_stats_i, pp_show_acc_ur_i, pp_show_hits_i, pp_decimals_i;
    float ar_value_f, cs_value_f, od_value_f, fraction_modifier_f,
          aimbot_idle_rest_bias_f, aimbot_wander_speed_f, aimbot_arc_strength_f, aimbot_random_offset_f, relax_timing_spread_f,
          relax_alt_singletap_bias_f, relax_alt_threshold_ms_f, score_multiplier_value_f,
          pp_hud_x_f, pp_hud_y_f, pp_hud_scale_f, pp_hud_opacity_f;
    double timewarp_playback_rate_d;
    char relax_style_c;
    if (sscanf(line, "ar_lock=%d", &ar_lock_i) == 1)                          ar_setting.enabled = ar_lock_i;
    else if (sscanf(line, "ar_value=%f", &ar_value_f) == 1)                   ar_setting.value = ar_value_f;
    else if (sscanf(line, "cs_lock=%d", &cs_lock_i) == 1)                     cs_setting.enabled = cs_lock_i;
    else if (sscanf(line, "cs_value=%f", &cs_value_f) == 1)                   cs_setting.value = cs_value_f;
    else if (sscanf(line, "od_lock=%d", &od_lock_i) == 1)                     od_setting.enabled = od_lock_i;
    else if (sscanf(line, "od_value=%f", &od_value_f) == 1)                   od_setting.value = od_value_f;
    else if (sscanf(line, "visible=%d", &mod_menu_visible_i) == 1)            cfg_mod_menu_visible = mod_menu_visible_i;
    else if (sscanf(line, "font_size=%d", &font_size_i) == 1)                 cfg_font_size = font_size_i;
    else if (sscanf(line, "relax=%d", &relax_lock_i) == 1)                    cfg_relax_lock = relax_lock_i;
    else if (sscanf(line, "relax_style=%c", &relax_style_c) == 1)             cfg_relax_style = (int)relax_style_c;
    else if (sscanf(line, "relax_timing_spread=%f", &relax_timing_spread_f) == 1) cfg_relax_timing_spread = relax_timing_spread_f;
    else if (sscanf(line, "relax_check_pos=%d", &relax_check_pos_i) == 1)     cfg_relax_check_pos = relax_check_pos_i;
    else if (sscanf(line, "relax_alt_streams=%d", &relax_alt_streams_i) == 1) cfg_relax_alt_streams = relax_alt_streams_i;
    else if (sscanf(line, "relax_human_alt=%d", &relax_human_alt_i) == 1)     cfg_relax_human_alt = relax_human_alt_i;
    else if (sscanf(line, "relax_alt_singletap_bias=%f", &relax_alt_singletap_bias_f) == 1) cfg_relax_alt_singletap_bias = ImClamp(relax_alt_singletap_bias_f, 0.0f, 100.0f);
    else if (sscanf(line, "relax_alt_threshold_ms=%f", &relax_alt_threshold_ms_f) == 1)     cfg_relax_alt_threshold_ms = ImClamp(relax_alt_threshold_ms_f, 110.0f, 260.0f);
    else if (sscanf(line, "relax_dominant_key=%d", &relax_dominant_key_i) == 1) cfg_relax_dominant_key = ImClamp(relax_dominant_key_i, 0, 1);
    else if (sscanf(line, "aimbot=%d", &aimbot_lock_i) == 1)                  cfg_aimbot_lock = aimbot_lock_i;
    else if (sscanf(line, "aimbot_idle_wander=%d", &aimbot_idle_wander_i) == 1) cfg_aimbot_idle_wander = aimbot_idle_wander_i;
    else if (sscanf(line, "aimbot_idle_style=%d", &aimbot_idle_style_i) == 1) cfg_aimbot_idle_style = ImClamp(aimbot_idle_style_i, 0, 2);
    else if (sscanf(line, "aimbot_idle_rest_bias=%f", &aimbot_idle_rest_bias_f) == 1) cfg_aimbot_idle_rest_bias = ImClamp(aimbot_idle_rest_bias_f, 0.0f, 100.0f);
    else if (sscanf(line, "aimbot_wander_speed=%f", &aimbot_wander_speed_f) == 1) cfg_aimbot_wander_speed = aimbot_wander_speed_f;
    else if (sscanf(line, "aimbot_arc_strength=%f", &aimbot_arc_strength_f) == 1) cfg_aimbot_arc_strength = aimbot_arc_strength_f;
    else if (sscanf(line, "aimbot_random_offset=%f", &aimbot_random_offset_f) == 1) cfg_aimbot_random_offset = aimbot_random_offset_f;
    else if (sscanf(line, "spins_per_minute=%d", &spins_per_minute_i) == 1)   cfg_spins_per_minute = spins_per_minute_i;
    else if (sscanf(line, "fraction_modifier=%f", &fraction_modifier_f) == 1) cfg_fraction_modifier = fraction_modifier_f;
    else if (sscanf(line, "replay=%d", &replay_i) == 1)                       cfg_replay_enabled = replay_i;
    else if (sscanf(line, "replay_aim=%d", &replay_aim_i) == 1)               cfg_replay_aim = replay_aim_i;
    else if (sscanf(line, "replay_keys=%d", &replay_keys_i) == 1)             cfg_replay_keys = replay_keys_i;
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

static bool idle_slider_float(const char *label, float *v, float v_min, float v_max, const char *format)
{
    ImGui::PushItemWidth(ImGui::GetFontSize() * 11.5f);
    bool value_changed = ImGui::SliderFloat(label, v, v_min, v_max, format);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Ctrl + Klik untuk ketik angka, atau pakai - / +");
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
    if (!cfg_aimbot_idle_wander)
        return;

    ImGui::Dummy(ImVec2(0.0f, 0.5f));
    const char *idle_styles[] = { "Adaptive (Auto)", "Always Move", "Tired / Rest" };
    ImGui::PushItemWidth(ImGui::GetFontSize() * 11.5f);
    if (ImGui::BeginCombo("Idle Style", idle_styles[ImClamp(cfg_aimbot_idle_style, 0, 2)]))
    {
        for (int i = 0; i < 3; i++)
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
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Adaptive: gabung alur halus, istirahat capek & pre-aim\nAlways Move: terus mengalir tanpa berhenti\nTired / Rest: sering melandai & diam istirahat");

    ImGui::Dummy(ImVec2(0.0f, 0.5f));
    idle_slider_float("##aimbot_wander_speed", &cfg_aimbot_wander_speed, 150.0f, 950.0f, "Wander Speed: %.0f");
    if (ImGui::IsItemDeactivatedAfterEdit())
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);

    if (cfg_aimbot_idle_style != 1)
    {
        ImGui::Dummy(ImVec2(0.0f, 0.5f));
        idle_slider_float("##aimbot_idle_rest", &cfg_aimbot_idle_rest_bias, 0.0f, 100.0f, "Rest Chance: %.0f%%");
        if (ImGui::IsItemDeactivatedAfterEdit())
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    }
}

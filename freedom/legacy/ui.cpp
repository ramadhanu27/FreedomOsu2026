#include "ui/ui.h"
#include "features/replay_motion.h"
#include "pp_counter.h"
#include "legacy/hitobject.h"
#include "legacy/features/account_guard.h"

ImFont *font = 0;
HHOOK oWndProc = 0;
char song_name_u8[256] = "Freedom " FR_VERSION " is Loading!";

extern LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
LRESULT __stdcall WndProc(int code, WPARAM wparam, LPARAM lparam)
{
    if (code < 0)
        return CallNextHookEx(oWndProc, code, wparam, lparam);

    MSG *message = (MSG *)lparam;

    if (wparam == PM_REMOVE)
    {
        if (ImGui_ImplWin32_WndProcHandler(message->hwnd, message->message, message->wParam, message->lParam))
        {
            message->message = WM_NULL;
            return CallNextHookEx(oWndProc, code, wparam, lparam);
        }
    }

    if (message->message == WM_LBUTTONUP && !ImGui::IsAnyItemHovered() && !ImGui::IsAnyItemFocused() && !ImGui::IsAnyItemActive())
    {
        ImGui::GetIO().MouseDrawCursor = false;
        ImGui::ClosePopupsOverWindow(0, false);
    }

    if ((ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow) || ImGui::IsPopupOpen((ImGuiID)0, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
         && ((message->message >= WM_MOUSEFIRST && message->message <= WM_MOUSELAST) || message->message == WM_CHAR))
    {
        message->message = WM_NULL;
        return CallNextHookEx(oWndProc, code, wparam, lparam);
    }

    return CallNextHookEx(oWndProc, code, wparam, lparam);
}

inline void init_imgui_styles()
{
    ImGui::StyleColorsDark();
    ImGuiStyle &style = ImGui::GetStyle();
    style.WindowTitleAlign = ImVec2(0.5f, 0.5f);
    style.WindowPadding = ImVec2(12.f, 10.f);
    style.WindowRounding = 8.f;
    style.ChildRounding = 6.f;
    style.FrameRounding = 5.f;
    style.PopupRounding = 6.f;
    style.TabRounding = 5.f;
    style.ScrollbarRounding = 5.f;
    style.GrabRounding = 4.f;
    style.FramePadding = ImVec2(8.f, 5.f);
    style.WindowBorderSize = 1.f;
    style.FrameBorderSize = 0.f;
    style.PopupBorderSize = 1.f;
    style.ChildBorderSize = 1.f;
    style.GrabMinSize = 14.f;
    style.ScrollbarSize = cfg_font_size * .5f;
    style.ItemSpacing = ImVec2(8.f, 7.f);
    style.ItemInnerSpacing = ImVec2(6.f, 4.f);

    ImVec4 bg_dark       = ImVec4(0.08f, 0.08f, 0.11f, 0.94f);
    ImVec4 bg_child      = ImVec4(0.11f, 0.11f, 0.15f, 0.90f);
    ImVec4 border_col    = ImVec4(0.28f, 0.24f, 0.34f, 0.65f);
    ImVec4 frame_bg      = ImVec4(0.16f, 0.16f, 0.22f, 1.00f);
    ImVec4 frame_hover   = ImVec4(0.22f, 0.21f, 0.29f, 1.00f);
    ImVec4 accent_base   = ImVec4(0.76f, 0.24f, 0.48f, 1.00f);
    ImVec4 accent_hover  = ImVec4(0.95f, 0.36f, 0.62f, 1.00f);
    ImVec4 accent_active = ImVec4(1.00f, 0.45f, 0.70f, 1.00f);

    style.Colors[ImGuiCol_WindowBg] = bg_dark;
    style.Colors[ImGuiCol_ChildBg] = bg_child;
    style.Colors[ImGuiCol_PopupBg] = bg_dark;
    style.Colors[ImGuiCol_Border] = border_col;
    style.Colors[ImGuiCol_TitleBg] = ImVec4(0.10f, 0.10f, 0.14f, 1.00f);
    style.Colors[ImGuiCol_TitleBgActive] = accent_base;
    style.Colors[ImGuiCol_MenuBarBg] = bg_child;
    style.Colors[ImGuiCol_Button] = accent_base;
    style.Colors[ImGuiCol_ButtonHovered] = accent_hover;
    style.Colors[ImGuiCol_ButtonActive] = accent_active;
    style.Colors[ImGuiCol_Header] = ImVec4(0.76f, 0.24f, 0.48f, 0.55f);
    style.Colors[ImGuiCol_HeaderHovered] = accent_hover;
    style.Colors[ImGuiCol_HeaderActive] = accent_active;
    style.Colors[ImGuiCol_FrameBg] = frame_bg;
    style.Colors[ImGuiCol_FrameBgHovered] = frame_hover;
    style.Colors[ImGuiCol_FrameBgActive] = ImVec4(0.28f, 0.25f, 0.36f, 1.00f);
    style.Colors[ImGuiCol_SliderGrab] = accent_base;
    style.Colors[ImGuiCol_SliderGrabActive] = accent_active;
    style.Colors[ImGuiCol_CheckMark] = accent_active;
    style.Colors[ImGuiCol_PlotHistogram] = accent_hover;
    style.Colors[ImGuiCol_ResizeGrip] = accent_base;
    style.Colors[ImGuiCol_ResizeGripHovered] = accent_hover;
    style.Colors[ImGuiCol_ResizeGripActive] = accent_active;
    style.Colors[ImGuiCol_Separator] = border_col;
    style.Colors[ImGuiCol_Tab] = frame_bg;
    style.Colors[ImGuiCol_TabHovered] = accent_hover;
    style.Colors[ImGuiCol_TabSelected] = accent_base;
}

inline void init_imgui_fonts()
{
    ImGuiIO &io = ImGui::GetIO();
    ImFontConfig config;
    config.OversampleH = config.OversampleV = 1;
    config.PixelSnapH = true;
    config.GlyphRanges = io.Fonts->GetGlyphRangesCyrillic();

    for (int size = 40; size >= 18; size -= 2)
    {
        config.SizePixels = (float)size;
        ImFont *f = io.Fonts->AddFontFromMemoryCompressedBase85TTF(victor_mono_font_compressed_data_base85, config.SizePixels, &config);
        if (size == cfg_font_size)
            font = f;
    }
}

void init_ui()
{
    oWndProc = SetWindowsHookExA(WH_GETMESSAGE, &WndProc, GetModuleHandleA(nullptr), GetCurrentThreadId());

#ifdef FR_DEBUG
    IMGUI_CHECKVERSION();
#endif // FR_DEBUG
    ImGuiContext* ctx = ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();

    ctx->SettingsHandlers.clear();

    set_imgui_ini_handler();
    io.IniFilename = get_imgui_ini_filename(g_module);
    if (io.IniFilename == 0)
        FR_ERROR("Couldn't get config path");
    else
        ImGui::LoadIniSettingsFromDisk(io.IniFilename);

    init_imgui_fonts();
    init_imgui_styles();

    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplOpenGL3_Init();
}

void init_ui(IDirect3DDevice9* pDevice)
{
    oWndProc = SetWindowsHookExA(WH_GETMESSAGE, &WndProc, GetModuleHandleA(nullptr), GetCurrentThreadId());

#ifdef FR_DEBUG
    IMGUI_CHECKVERSION();
#endif // FR_DEBUG
    ImGuiContext* ctx = ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();

    ctx->SettingsHandlers.clear();

    set_imgui_ini_handler();
    io.IniFilename = get_imgui_ini_filename(g_module);
    if (io.IniFilename == 0)
        FR_ERROR("Couldn't get config path");
    else
        ImGui::LoadIniSettingsFromDisk(io.IniFilename);

    init_imgui_fonts();
    init_imgui_styles();

    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX9_Init(pDevice);
}

static void colored_if_null(const char *label, uintptr_t ptr, bool draw_label = true)
{
    uintptr_t found = ptr;
    if (!found)
        ImGui::PushStyleColor(ImGuiCol_Text, ITEM_UNAVAILABLE);

    char id_str[64] = {0};
    IM_ASSERT(strlen(label) < IM_ARRAYSIZE(id_str));
    ImFormatString(id_str, IM_ARRAYSIZE(id_str), "##%s", label);

    char ptr_str[32] = {0};
    ImFormatString(ptr_str, IM_ARRAYSIZE(ptr_str), "%08X", ptr);

    if (draw_label)
    {
        ImGui::Text(label);
        ImGui::SameLine(ImGui::GetFontSize() * 8.f);
    }
    ImGui::PushItemWidth(ImGui::GetFontSize() * 4.f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(BLACK_TRANSPARENT));
    ImGui::InputText(id_str, ptr_str, 32, ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_ReadOnly);
    ImGui::PopStyleColor();
    ImGui::PopItemWidth();

    if (!found)
        ImGui::PopStyleColor();
}

static inline bool SliderFloat(const char* label, float* v, float v_min, float v_max, const char* format = "%.3f", ImGuiSliderFlags flags = 0)
{
    ImGui::PushItemWidth(ImGui::GetFontSize() * 13.5f);
    bool value_changed = ImGui::SliderFloat(label, v, v_min, v_max, format, flags);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Ctrl + Klik untuk ketik angka, atau pakai tombol - / +");
    ImGui::PopItemWidth();

    float range = v_max - v_min;
    float step = 0.1f;
    if (range <= 0.5f)       step = 0.01f;
    else if (range <= 6.0f)  step = 0.02f;
    else if (range <= 15.0f) step = 0.1f;
    else                     step = 1.0f;

    ImGui::PushID(label);
    ImGui::SameLine();
    if (ImGui::Button("-"))
    {
        *v -= step;
        if (*v < v_min) *v = v_min;
        value_changed = true;
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    }
    ImGui::SameLine();
    if (ImGui::Button("+"))
    {
        *v += step;
        if (*v > v_max) *v = v_max;
        value_changed = true;
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    }
    ImGui::PopID();

    return value_changed;
}

static void parameter_slider(uintptr_t selected_song_ptr, DifficultySetting *p, const char *help_desc = nullptr)
{
    const char *fmt;
    if (!p->found)
    {
        ImGui::BeginDisabled();
        fmt = p->error;
    }
    else
    {
        fmt = p->fmt;
    }
    if (!p->enabled)
    {
        if (p->found && selected_song_ptr)
        {
            uintptr_t param_ptr = 0;
            if (internal_memory_read(g_process, selected_song_ptr, &param_ptr))
            {
                param_ptr += p->offset;
                internal_memory_read(g_process, param_ptr, &p->value);
            }
        }
        ImGui::PushID(fmt);
        ImGui::BeginDisabled();
        SliderFloat("", &p->value, .0f, 11.0f, fmt);
        ImGui::EndDisabled();
        ImGui::PopID();
    }
    else
    {
        ImGui::PushID(fmt);
        if (SliderFloat("", &p->value, .0f, 11.0f, fmt))
            p->apply_mods();
        ImGui::PopID();
        if (ImGui::IsItemDeactivatedAfterEdit())
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    }
    ImGui::SameLine();
    ImGui::PushID(p->offset);
    if (ImGui::Checkbox("", &p->enabled))
    {
        p->enabled ? p->enable() : p->disable();
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    }
    ImGui::PopID();
    if (!p->found)
        ImGui::EndDisabled();
    if (help_desc)
        draw_help_marker(help_desc);
    ImGui::Dummy(ImVec2(0.0f, 5.0f));
}

void update_ui()
{
    static bool menu_open = false;

    if (!cfg_mod_menu_visible)
        return;

    update_account_guard(ImGui::GetIO().IniFilename);

    if (cfg_auto_hide_in_game && scene_is_game(current_scene_ptr) && is_playing(audio_time_ptr))
    {
        menu_open = false;
        return;
    }

    if (selected_song_ptr)
    {
        uintptr_t song_str_ptr = 0;
        if (internal_memory_read(g_process, selected_song_ptr, &song_str_ptr))
        {
            song_str_ptr += 0x80;
            static uintptr_t prev_song_str_ptr = 0;
            if (song_str_ptr != prev_song_str_ptr)
            {
                uintptr_t song_str = 0;
                if (internal_memory_read(g_process, song_str_ptr, &song_str))
                {
                    song_str += 0x4;
                    uint32_t song_str_length = 0;
                    if (internal_memory_read(g_process, song_str, &song_str_length))
                    {
                        song_str += 0x4;
                        int bytes_written = WideCharToMultiByte(CP_UTF8, 0, (wchar_t *)song_str, song_str_length, song_name_u8, 255, 0, 0);
                        song_name_u8[bytes_written] = '\0';
                    }
                }
                prev_song_str_ptr = song_str_ptr;
            }
        }
    }

    ImGui::PushFont(font);

    ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Once);
    ImGui::Begin("Freedom", 0, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize);

    ImGui::TextColored(ImVec4(1.00f, 0.45f, 0.70f, 1.00f), "FREEDOM");
    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();
    ImGui::Text("%s", song_name_u8);

    if (ImGui::Button(menu_open ? "Tutup Menu" : "Buka Menu"))
        menu_open = !menu_open;
    ImGui::SameLine();
    ImGui::TextDisabled("(F11: Hide)");

    if (cfg_aimbot_lock || cfg_relax_lock || cfg_timewarp_enabled || cfg_replay_enabled || ar_setting.enabled || cs_setting.enabled || od_setting.enabled || cfg_pp_counter_enabled)
    {
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        auto active_badge = [](const char *tag, bool enabled)
        {
            if (!enabled) return;
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(1.00f, 0.45f, 0.70f, 1.00f), "[%s]", tag);
        };
        active_badge("AIM", cfg_aimbot_lock);
        active_badge("RX", cfg_relax_lock);
        active_badge("TW", cfg_timewarp_enabled);
        active_badge("RP", cfg_replay_enabled);
        active_badge("DIFF", ar_setting.enabled || cs_setting.enabled || od_setting.enabled);
        active_badge("PP", cfg_pp_counter_enabled);
    }

    if (account_guard_multi_detected)
    {
        ImGui::SameLine();
        ImGui::TextColored(LOG_ERROR, "[MULTI-ACC!]");
    }

    if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
        menu_open = !menu_open;

    if (memory_scan_progress < .99f)
    {
        static char overlay_buf[32] = {0};
        ImFormatString(overlay_buf, IM_ARRAYSIZE(overlay_buf), "Memory Scan: %.0f%%", memory_scan_progress * 100 + 0.01f);
        ImGui::ProgressBar(memory_scan_progress, ImVec2(ImGui::GetContentRegionAvail().x, .0f), overlay_buf);
    }

    ImVec2 bar_pos = ImGui::GetWindowPos();
    float bar_height = ImGui::GetWindowHeight();
    ImGui::End(); // freedom

    if (menu_open)
    {
        const float fs = ImGui::GetFontSize();
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        const float sidebar_w = fs * 7.2f;
        const float max_content_w = (disp.x > 260.0f) ? (disp.x * 0.88f - sidebar_w - 44.0f) : (fs * 30.0f);
        const float content_w = ImClamp(fs * 30.0f, 340.0f, (max_content_w > 340.0f) ? max_content_w : 340.0f);
        const float max_menu_h = (disp.y > 260.0f) ? (disp.y - bar_pos.y - bar_height - 24.0f) : (fs * 19.5f);
        const float menu_h = ImClamp(fs * 19.5f, 260.0f, (max_menu_h > 260.0f) ? max_menu_h : 260.0f);

        const float total_est_w = sidebar_w + content_w + 32.0f;
        float menu_x = bar_pos.x;
        if (disp.x > 260.0f && menu_x + total_est_w > disp.x - 8.0f)
            menu_x = (disp.x - total_est_w - 8.0f > 8.0f) ? (disp.x - total_est_w - 8.0f) : 8.0f;

        ImGui::SetNextWindowPos(ImVec2(menu_x, bar_pos.y + bar_height + 6.0f), ImGuiCond_Always);
        ImGui::Begin("##freedom_menu", 0, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize);
        static MenuTab selected_tab = MenuTab::Difficulty;

        ImGui::BeginChild("##sidebar", ImVec2(sidebar_w, menu_h), true);

        const auto update_tab = [](const char *tab_name, MenuTab tab_type, bool highlight = false)
        {
            bool is_selected = selected_tab == tab_type;
            if (!is_selected && highlight)
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.00f, 0.45f, 0.70f, 1.00f));
            if (ImGui::Selectable(tab_name, is_selected))
                selected_tab = tab_type;
            if (!is_selected && highlight)
                ImGui::PopStyleColor();
        };

        const auto inactive_tab = [](const char *tab_name)
        {
            ImGui::BeginDisabled();
            ImGui::PushStyleColor(ImGuiCol_Text, LOG_ERROR);
            ImGui::Selectable(tab_name, false);
            ImGui::PopStyleColor();
            ImGui::EndDisabled();
        };

        update_tab("Difficulty", MenuTab::Difficulty, ar_setting.enabled || cs_setting.enabled || od_setting.enabled);

        beatmap_onload_offset ? update_tab("Relax",  MenuTab::Relax, cfg_relax_lock)  : inactive_tab("Relax");
        beatmap_onload_offset ? update_tab("Aimbot", MenuTab::Aimbot, cfg_aimbot_lock) : inactive_tab("Aimbot");
        set_playback_rate_code_start ? update_tab("Timewarp", MenuTab::Timewarp, cfg_timewarp_enabled) : inactive_tab("Timewarp");
        update_tab("Replay", MenuTab::Replay, cfg_replay_enabled || cfg_replay_mimic_style || g_replay_motion.is_recording());

        update_tab("Mods", MenuTab::Mods, cfg_flashlight_enabled || cfg_hidden_remover_enabled || cfg_score_multiplier_enabled);
        update_tab("Misc", MenuTab::Misc, cfg_drpc_enabled || cfg_pp_counter_enabled);
        update_tab("About", MenuTab::About);

        ImGui::Separator();
        if (ImGui::Selectable("Debug", false))
        {
            cfg_show_debug_log = true;
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        }

        ImGui::EndChild(); // sidebar
        ImGui::SameLine();

        ImGui::BeginChild("##tab_content", ImVec2(content_w, menu_h), true);

        const char *tab_titles[] = { "Difficulty", "Relax", "Aimbot", "Timewarp", "Replay", "Mods", "Misc", "About", "Debug" };
        ImGui::TextColored(ImVec4(1.00f, 0.45f, 0.70f, 1.00f), "%s", tab_titles[(int)selected_tab]);
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0.0f, 2.0f));
        if (selected_tab == MenuTab::Difficulty)
        {
            draw_tab_subtitle("Ubah AR, CS, atau OD beatmap secara lokal tanpa mengedit file map. Centang kotak di kanan untuk mengunci nilai.");
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetFontSize() * .25f, ImGui::GetFontSize() * .25f));
            parameter_slider(selected_song_ptr, &ar_setting, "Approach Rate (AR): kecepatan muncul & menyusutnya approach circle.\nMakin besar = makin cepat muncul (mis. 9.0 - 10.0). Otomatis ikut dikompensasi saat DT.");
            parameter_slider(selected_song_ptr, &cs_setting, "Circle Size (CS): ukuran lingkaran beatmap.\nMakin kecil angka = lingkaran makin besar & mudah diklik (mis. CS 3.5 - 4.5).");
            parameter_slider(selected_song_ptr, &od_setting, "Overall Difficulty (OD): ketatnya jendela akurasi 300/100/50.\nMakin kecil angka = lebih mudah dapat 300.");
            ImGui::PopStyleVar();
        }
        if (selected_tab == MenuTab::Relax)
        {
            draw_tab_subtitle("Otomatis menekan tombol klik sesuai ritme beatmap. Arahkan mouse ke (?) di tiap opsi untuk panduan setting.");
            if (ImGui::Checkbox("Enable", &cfg_relax_lock))
            {
                if (!cfg_relax_lock)
                    relax_release_active_key();
                cfg_relax_lock ? enable_notify_hooks() : disable_notify_hooks();
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            }
            draw_help_marker("Aktifkan/matikan fitur auto-tap Relax.");
            ImGui::SameLine();
            if (ImGui::Checkbox("Check Cursor Position", &cfg_relax_check_pos))
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            draw_help_marker("Hanya menekan tombol jika kursor benar-benar berada di dalam lingkaran.\nRekomendasi: AKTIF agar tidak mengetuk angin dan tetap selaras dengan Aimbot.");

            if (ImGui::Checkbox("Auto-Hold Sliders & Spinners", &cfg_relax_hold_sliders))
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            draw_help_marker("Otomatis menahan tombol selama slider & spinner (termasuk pelepasan tail sedikit lebih awal yang natural).\nMatikan jika ingin menahan slider sendiri.");

            draw_relax_shared_settings_ui(false, left_click, right_click);

            ImGui::Dummy(ImVec2(.0f, 4.f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("Last Off: %+d ms | Mode: %s | Key: %c",
                g_legacy_relax_last_offset_ms,
                (cfg_relax_style == 's') ? "SingleTap" : "Alternate",
                g_legacy_relax_last_key ? g_legacy_relax_last_key : 'Z');
            ImGui::PopStyleColor();
        }
        if (selected_tab == MenuTab::Aimbot)
        {
            draw_tab_subtitle("Auto-aim bergaya pen tablet (mengalir halus mengikuti AR & tempo lagu, otomatis snappy di jump cepat).");
            if (ImGui::Checkbox("Enable", &cfg_aimbot_lock))
            {
                cfg_aimbot_lock ? enable_notify_hooks() : disable_notify_hooks();
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            }
            draw_help_marker("Aktifkan/matikan auto-aim kursor. Otomatis nonaktif saat Alt-Tab atau menu F11 terbuka.");
            ImGui::Dummy(ImVec2(0.0f, 4.0f));
            SliderFloat("##fraction_modifier", &cfg_fraction_modifier, .01f, 5.f, "Cursor Delay: %.2f");
            if (ImGui::IsItemDeactivatedAfterEdit())
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            draw_help_marker("Mengatur kehalusan & kecepatan pendekatan kursor ke circle:\n- 0.20 - 0.50: cepat & snappy (flick singkat)\n- 0.80 - 2.00: mengalir halus seimbang\n- 3.00 - 5.00: mengalir sangat halus mengikuti approach circle di map pelan (otomatis tetap cepat di map rapat/DT)");
            ImGui::Dummy(ImVec2(.0f, .5f));
            draw_aimbot_spinner_settings_ui();
            ImGui::Dummy(ImVec2(0.0f, 5.0f));
            draw_aimbot_idle_settings_ui();
            ImGui::Dummy(ImVec2(.0f, .5f));
            SliderFloat("##aimbot_arc", &cfg_aimbot_arc_strength, 0.0f, 0.25f, "Curve Strength: %.2f");
            if (ImGui::IsItemDeactivatedAfterEdit())
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            draw_help_marker("Besar lengkungan alami mengikuti poros pergelangan tangan.\n0.00 = lurus | Rekomendasi pen tablet: 0.08 - 0.16.");
            ImGui::Dummy(ImVec2(.0f, .5f));
            SliderFloat("##aimbot_offset", &cfg_aimbot_random_offset, 0.0f, 25.0f, "Random Offset: %.1f");
            if (ImGui::IsItemDeactivatedAfterEdit())
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            draw_help_marker("Acakan titik mendarat di dalam lingkaran agar tidak selalu mengunci tepat di pixel tengah (otomatis dibatasi aman sesuai CS).\nRekomendasi: 5.0 - 9.0.");
            ImGui::Dummy(ImVec2(0.0f, 5.0f));
            draw_aimbot_tablet_settings_ui();
        }
        if (selected_tab == MenuTab::Timewarp)
        {
            draw_tab_subtitle("Ubah kecepatan pemutaran lagu & gameplay secara bebas (lebih lambat atau lebih cepat).");
            if (ImGui::Checkbox("Enable", &cfg_timewarp_enabled))
            {
                cfg_timewarp_enabled ? enable_timewarp_hooks() : disable_timewarp_hooks();
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            }
            draw_help_marker("Aktifkan pengubah kecepatan gameplay Timewarp.");
            ImGui::Dummy(ImVec2(0.0f, 5.0f));
            static double p_min = 0.1;
            static double p_max = 2.0;
            static double timewarp_playback_rate = cfg_timewarp_playback_rate / 100.0;
            ImGui::PushItemWidth(ImGui::GetFontSize() * 13.5f);
            if (ImGui::SliderScalar("##timewarp_scale", ImGuiDataType_Double, &timewarp_playback_rate, &p_min, &p_max, "Timewarp Scale: %.2lf"))
                cfg_timewarp_playback_rate = timewarp_playback_rate * 100.0;
            ImGui::PopItemWidth();
            if (ImGui::IsItemDeactivatedAfterEdit())
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            ImGui::SameLine();
            if (ImGui::Button("-##tw_minus"))
            {
                timewarp_playback_rate = (timewarp_playback_rate - 0.05 > p_min) ? (timewarp_playback_rate - 0.05) : p_min;
                cfg_timewarp_playback_rate = timewarp_playback_rate * 100.0;
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            }
            ImGui::SameLine();
            if (ImGui::Button("+##tw_plus"))
            {
                timewarp_playback_rate = (timewarp_playback_rate + 0.05 < p_max) ? (timewarp_playback_rate + 0.05) : p_max;
                cfg_timewarp_playback_rate = timewarp_playback_rate * 100.0;
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            }
            draw_help_marker("Skala kecepatan pemutaran:\n- 0.75 = setara HalfTime (lambat)\n- 1.00 = kecepatan normal\n- 1.50 = setara DoubleTime (cepat)");
        }
        if (selected_tab == MenuTab::Replay)
        {
            draw_tab_subtitle("Catat otomatis gerakan kursor replay orang (.frec/.csv), putar ulang, atau tiru gayanya di Aimbot.");
            draw_replay_recorder_shared_ui(false);

            ImGui::Dummy(ImVec2(.0f, 4.f));
            ImGui::Separator();
            ImGui::TextColored(ImVec4(1.00f, 0.45f, 0.70f, 1.00f), "Playback Replay File & In-Game Preview");
            ImGui::TextWrapped("%s", current_replay.song_name_u8);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Beatmap replay in-game yang terpilih");
            ImGui::TextWrapped("%s - %.2f%% - %ux - %s", current_replay.author, current_replay.accuracy, current_replay.combo, current_replay.mods);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Pemain, Akurasi, Combo, dan Mods replay");
            ImGui::Dummy(ImVec2(.0f, 2.f));
            if (ImGui::Checkbox("Enable Replay Playback", &cfg_replay_enabled))
            {
                cfg_replay_enabled ? enable_replay_hooks() : disable_replay_hooks();
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            }
            draw_help_marker("Jika ada file .frec aktif (tanpa membuka Replay Preview), akan memutar jalur .frec tersebut; atau gunakan Replay Preview in-game.");
            if (!cfg_replay_enabled)
                ImGui::BeginDisabled();
            if (ImGui::Checkbox("Replay Aim", &cfg_replay_aim))            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            draw_help_marker("Gerakkan kursor mengikuti rekaman replay.");
            ImGui::SameLine(ImGui::GetFontSize() * 10.f);
            if (ImGui::Checkbox("Replay Keys", &cfg_replay_keys))          ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            draw_help_marker("Tekan tombol klik mengikuti rekaman replay in-game.");
            if (!cfg_replay_enabled)
                ImGui::EndDisabled();
        }
        if (selected_tab == MenuTab::Mods)
        {
            draw_tab_subtitle("Hapus efek visual mod tertentu (FL/HD) atau ubah pengali skor lokal.");
            uintptr_t unmod_flashlight_found = update_flashlight_code_start;
            if (!unmod_flashlight_found)
                ImGui::BeginDisabled();
            if (ImGui::Checkbox("Unmod Flashlight", &cfg_flashlight_enabled))
            {
                cfg_flashlight_enabled ? enable_flashlight_hooks() : disable_flashlight_hooks();
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            }
            draw_help_marker("Menghapus lingkaran gelap saat bermain dengan mod Flashlight (FL).");
            if (!unmod_flashlight_found)
                ImGui::EndDisabled();
            ImGui::Dummy(ImVec2(.0f, 5.f));
            uintptr_t unmod_hidden_found = hom_update_vars_hidden_loc;
            if (!unmod_hidden_found)
                ImGui::BeginDisabled();
            if (ImGui::Checkbox("Unmod Hidden", &cfg_hidden_remover_enabled))
            {
                cfg_hidden_remover_enabled ? enable_hidden_remover_hooks() : disable_hidden_remover_hooks();
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            }
            draw_help_marker("Menampilkan lingkaran tetap terlihat normal meski mod Hidden (HD) aktif.");
            if (!unmod_hidden_found)
                ImGui::EndDisabled();
            ImGui::Dummy(ImVec2(.0f, 5.f));
            uintptr_t score_multiplier_found = score_multiplier_offset;
            if (!score_multiplier_found)
                ImGui::BeginDisabled();
            ImGui::Text("Score Multiplier");
            ImGui::Dummy(ImVec2(.0f, 3.f));
            ImGui::PushID(70);
            if (ImGui::Checkbox("Enable", &cfg_score_multiplier_enabled))
            {
                cfg_score_multiplier_enabled ? enable_score_multiplier_hooks() : disable_score_multiplier_hooks();
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            }
            ImGui::PopID();
            draw_help_marker("Aktifkan pengali skor kustom secara lokal.");
            ImGui::Dummy(ImVec2(.0f, 3.f));
            if (!cfg_score_multiplier_enabled)
                ImGui::BeginDisabled();
            SliderFloat("##score_multiplier", &cfg_score_multiplier_value, .0f, 100.f, "Score Multiplier: %.0f");
            if (ImGui::IsItemDeactivatedAfterEdit())
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            draw_help_marker("Besar pengali skor (Ctrl + Klik untuk ketik angka kustom).");
            if (!cfg_score_multiplier_enabled)
                ImGui::EndDisabled();
            if (!score_multiplier_found)
                ImGui::EndDisabled();
        }
        if (selected_tab == MenuTab::Misc)
        {
            draw_tab_subtitle("Pengaturan tampilan menu, Discord RPC, Live PP Counter (tosu), serta Account Guard.");
            ImGui::Text("Discord RPC Settings");
            ImGui::Dummy(ImVec2(.0f, 3.f));

            if (ImGui::Checkbox("Enable", &cfg_drpc_enabled))
            {
                cfg_drpc_enabled ? enable_drpc_hooks() : disable_drpc_hooks();
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            }
            draw_help_marker("Ubah teks status aktivitas osu! yang tampil di profil Discord Anda.");

            ImGui::Dummy(ImVec2(.0f, 4.f));

            if (!cfg_drpc_enabled)
            {
                ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
                ImGui::PushStyleColor(ImGuiCol_Text, ITEM_DISABLED);
            }
            ImGui::PushItemWidth(ImGui::GetFontSize() * 17.f);
            if (ImGui::InputTextEx("##rpc_state", "State", cfg_drpc_state, 512, ImVec2(0, 0), ImGuiInputTextFlags_None))
            {
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                set_discord_rpc_str(drpc_state_wchar, cfg_drpc_state, &drpc_state_string_ptr, &drpc_state_string_gc_handle);
            }
            draw_help_marker("Teks baris status utama di Discord Rich Presence.");
            if (ImGui::InputTextEx("##rpc_large_text", "Large Text", cfg_drpc_large_text, 512, ImVec2(0, 0), ImGuiInputTextFlags_None))
            {
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                set_discord_rpc_str(drpc_large_text_wchar, cfg_drpc_large_text, &drpc_large_text_string_ptr, &drpc_large_text_string_gc_handle);
            }
            draw_help_marker("Teks tooltip saat ikon besar di Discord diarahkan kursor.");
            if (ImGui::InputTextEx("##rpc_small_text", "Small Text", cfg_drpc_small_text, 512, ImVec2(0, 0), ImGuiInputTextFlags_None))
            {
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                set_discord_rpc_str(drpc_small_text_wchar, cfg_drpc_small_text, &drpc_small_text_string_ptr, &drpc_small_text_string_gc_handle);
            }
            draw_help_marker("Teks tooltip saat ikon kecil di Discord diarahkan kursor.");
            if (!cfg_drpc_enabled)
            {
                ImGui::PopStyleColor();
                ImGui::PopItemFlag();
            }

            ImGui::Dummy(ImVec2(.0f, 8.f));

            static char preview_font_size[16] = {0};
            stbsp_snprintf(preview_font_size, 16, "Font Size: %dpx", (int)ImGui::GetFontSize());
            if (ImGui::BeginCombo("##font_size", preview_font_size, ImGuiComboFlags_HeightLargest))
            {
                const ImGuiIO& io = ImGui::GetIO();
                for (const auto &f : io.Fonts->Fonts)
                {
                    char font_sz[8] = {0};
                    stbsp_snprintf(font_sz, 4, "%d", (int)f->ConfigData->SizePixels);
                    const bool is_selected = f == font;
                    if (ImGui::Selectable(font_sz, is_selected))
                    {
                        font = f;
                        cfg_font_size = (int)f->ConfigData->SizePixels;
                        ImGui::GetStyle().ScrollbarSize = cfg_font_size * .65f;
                        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                    }
                    if (is_selected)
                        ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            ImGui::PopItemWidth();
            draw_help_marker("Ukuran huruf seluruh menu Freedom (16px - 30px). Lebar menu otomatis menyesuaikan layar.");
            if (ImGui::Checkbox("Auto-Hide Menu Saat Main", &cfg_auto_hide_in_game))
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            draw_help_marker("Otomatis menyembunyikan bar & menu Freedom saat mulai bermain lagu (muncul lagi saat Pause / keluar ke Menu).");
            ImGui::Dummy(ImVec2(.0f, 8.f));
            if (ImGui::Button("Rescan Memory"))
            {
                destroy_hooks_except_swap();
                CloseHandle(CreateThread(0, 0, (LPTHREAD_START_ROUTINE)init_hooks, 0, 0 ,0));
            }
            draw_help_marker("Pindai ulang alamat memori osu! jika ada tab/fitur yang berwarna merah (tidak aktif).");
            ImGui::SameLine(.0f, ImGui::GetFontSize());
            if (ImGui::Button("Unload DLL"))
                unload_dll();
            draw_help_marker("Melepas Freedom dari proses osu! dengan aman tanpa menutup game.");

            ImGui::Dummy(ImVec2(.0f, 8.f));
            ImGui::Separator();
            draw_pp_settings_ui();
            ImGui::Dummy(ImVec2(.0f, 8.f));
            ImGui::Separator();
            ImGui::Text("Account Guard (Multi-Account Detector)");
            draw_help_marker("Mendeteksi jika lebih dari 1 username osu! tercatat pada Client ID perangkat yang sama.");
            if (account_guard_multi_detected)
                ImGui::TextColored(LOG_ERROR, "Status: Terdeteksi >1 akun di Client ID ini!");
            else
                ImGui::TextColored(LOG_OK, "Status: Aman (1 akun tercatat)");

            ImGui::TextWrapped("Client ID: %s", osu_client_id[0] ? osu_client_id : "Scanning...");
            ImGui::TextWrapped("Username : %s", osu_username[0] ? osu_username : "Tidak terdeteksi");

            if (account_manual_username[0] == '\0' && osu_username[0] != '\0')
                snprintf(account_manual_username, sizeof(account_manual_username), "%s", osu_username);

            ImGui::PushItemWidth(ImGui::GetFontSize() * 12.f);
            ImGui::InputText("##check_uname", account_manual_username, sizeof(account_manual_username));
            ImGui::PopItemWidth();
            ImGui::SameLine();
            if (ImGui::Button("Cek Bancho"))
                check_bancho_account_status_async(account_manual_username, ImGui::GetIO().IniFilename);
            draw_help_marker("Periksa status publik akun pada server Bancho (Normal / Restricted).");

            ImVec4 status_col = SILVER;
            if (account_bancho_status == BanchoStatus::Normal) status_col = LOG_OK;
            else if (account_bancho_status == BanchoStatus::Restricted) status_col = LOG_ERROR;
            ImGui::PushStyleColor(ImGuiCol_Text, status_col);
            ImGui::TextWrapped("Bancho: %s", account_bancho_status_text);
            ImGui::PopStyleColor();

            ImGui::Text("Public IP: %s", account_public_ip);
            ImGui::SameLine();
            if (ImGui::Button("Refresh IP"))
                check_public_ip_async();
            draw_help_marker("Perbarui tampilan alamat IP publik saat ini.");
            ImGui::TextWrapped("Device   : %s", account_device_info);

            const auto &records = get_account_guard_records();
            if (!records.empty())
            {
                ImGui::Text("Riwayat Akun (%d):", (int)records.size());
                int start_idx = (records.size() > 5) ? (int)records.size() - 5 : 0;
                for (int i = start_idx; i < (int)records.size(); ++i)
                    ImGui::BulletText("%s (%s)", records[i].username.c_str(), records[i].client_id.c_str());
            }
            if (ImGui::Button("Clear History"))
                clear_account_guard_history(ImGui::GetIO().IniFilename);
            draw_help_marker("Hapus daftar riwayat akun yang tersimpan oleh Account Guard.");
            ImGui::Dummy(ImVec2(.0f, 5.f));
        }
        if (selected_tab == MenuTab::About)
        {
            draw_tab_subtitle("Informasi versi dan kredit Freedom.");
            ImGui::Text("Ciremun's Freedom " FR_VERSION);
            ImGui::Dummy(ImVec2(0.0f, 5.0f));
            ImGui::Text("Special Thanks to Maple Syrup");
            ImGui::Text("@mrflashstudio");
        }
        ImGui::EndChild(); // tab_content
        ImGui::End(); // freedom_menu
    }

    ImGui::PopFont();
}

void destroy_ui()
{
    UnhookWindowsHookEx(oWndProc);
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
}

void draw_debug_log()
{
    if (cfg_show_debug_log)
    {
        ImGui::SetNextWindowPos(ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowWidth(), ImGui::GetWindowPos().y), ImGuiCond_Once);
        ImGui::SetNextWindowSize(ImVec2(640.f, 480.f), ImGuiCond_Once);
        ImGui::PushFont(font);
        ImGui::Begin("Debug", &cfg_show_debug_log, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(16.f, ImGui::GetStyle().FramePadding.y));
        if (ImGui::BeginTabBar("##debug_tabs", ImGuiTabBarFlags_NoCloseWithMiddleMouseButton | ImGuiTabBarFlags_FittingPolicyScroll | ImGuiTabBarFlags_NoTabListScrollingButtons))
        {
            if (ImGui::BeginTabItem("Log"))
            {
                ImGui::PopStyleVar(); // FramePadding
                debug_log.draw();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Game"))
            {
                ImGui::PopStyleVar();
                ImGui::BeginChild("##debug_game", ImVec2(.0f, -30.f));
                ImGui::Text("Audio Time: %d", audio_time_ptr ? *(int32_t *)audio_time_ptr : 0);
                const auto scene_ptr_to_str = [](Scene *s){
                    if (!s) return "Unknown";
                    Scene scene = *s;
                    switch (scene)
                    {
                        case Scene::MAIN_MENU: return "Main Menu";
                        case Scene::EDITOR: return "Editor";
                        case Scene::GAME: return "Game";
                        case Scene::EXIT: return "Exit";
                        case Scene::EDITOR_BEATMAP_SELECT: return "Editor Beatmap Select";
                        case Scene::BEATMAP_SELECT: return "Beatmap Select";
                        case Scene::BEATMAP_SELECT_DRAWINGS: return "Beatmap Select Drawings";
                        case Scene::REPLAY_PREVIEW: return "Replay Preview";
                        default:
                            return "Unknown";
                    }
                };
                ImGui::Text("Current Scene: %s", scene_ptr_to_str(current_scene_ptr));
                char selected_mods[64] = "Unknown";
                ImGui::Text("Selected Mods: %s", selected_mods_ptr ? mods_to_string(*selected_mods_ptr, selected_mods) : "Unknown");
                ImGui::Text("Replay Mode: %s", is_replay_mode(osu_manager_ptr) ? "Yes" : "No");
                ImGui::Dummy(ImVec2(.0f, 5.f));
                ImGui::Text("All Methods Found: %s", all_code_starts_found() ? "Yes" : "No");
                ImGui::Text("Prepared Methods: %d", prepared_methods_count);
                ImGui::TextWrapped("Config Path: %s", ImGui::GetIO().IniFilename);
                ImGui::EndChild(); // debug_game
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Scan"))
            {
                ImGui::PopStyleVar();
                ImGui::BeginChild("##debug_scan", ImVec2(.0f, -30.f));
                if (ImGui::CollapsingHeader("Account Info", ImGuiTreeNodeFlags_None))
                {
                    ImGui::Text("Client ID: \n%s", osu_client_id);
                    ImGui::Text("Username: %s", osu_username);
                    ImVec4 dbg_col = SILVER;
                    if (account_bancho_status == BanchoStatus::Normal) dbg_col = LOG_OK;
                    else if (account_bancho_status == BanchoStatus::Restricted) dbg_col = LOG_ERROR;
                    ImGui::TextColored(dbg_col, "Bancho Status: %s", account_bancho_status_text);
                    ImGui::Text("Public IP: %s", account_public_ip);
                    ImGui::Text("Device: %s", account_device_info);
                }
                if (ImGui::CollapsingHeader("Playfield", ImGuiTreeNodeFlags_None))
                {
                    ImGui::Text("Window Size: %f %f", window_size.x, window_size.y);
                    ImGui::Text("Playfield Size: %f %f", playfield_size.x, playfield_size.y);
                    ImGui::Text("Playfield Position: %f %f", playfield_position.x, playfield_position.y);
                }
                if (ImGui::CollapsingHeader("Pointers", ImGuiTreeNodeFlags_None))
                {
                    colored_if_null("Audio Time", audio_time_ptr);
                    colored_if_null("Binding Manager", binding_manager_ptr);
                    colored_if_null("Osu Manager", osu_manager_ptr);
                    colored_if_null("Selected Replay", selected_replay_ptr);
                    colored_if_null("Selected Beatmap", selected_song_ptr);
                    colored_if_null("Selected Mods", (uintptr_t)selected_mods_ptr);
                    // colored_if_null("Update Timing 1", update_timing_ptr_1);
                    // colored_if_null("Update Timing 2", update_timing_ptr_2);
                    // colored_if_null("Update Timing 3", update_timing_ptr_3);
                    // colored_if_null("Update Timing 4", update_timing_ptr_4);
                    colored_if_null("Window Manager", window_manager_ptr);
                    colored_if_null("Dispatch Table ID", dispatch_table_id);
                    ImGui::Text("Dispatch Table ID Found: %s", nt_user_send_input_dispatch_table_id_found ? "Yes" : "No");
                }
                if (ImGui::CollapsingHeader("Methods", ImGuiTreeNodeFlags_None))
                {
                    colored_if_null("Parse Beatmap", parse_beatmap_code_start);
                    colored_if_null("Beatmap Onload", beatmap_onload_code_start);
                    colored_if_null("Current Scene", current_scene_code_start);
                    colored_if_null("Selected Beatmap", selected_song_code_start);
                    colored_if_null("Audio Time", audio_time_code_start);
                    colored_if_null("Osu Manager", osu_manager_code_start);
                    colored_if_null("Binding Manager", binding_manager_code_start);
                    colored_if_null("Selected Replay", selected_replay_code_start);
                    colored_if_null("Osu Client ID", osu_client_id_code_start);
                    colored_if_null("Osu Username", osu_username_code_start);
                    colored_if_null("Window Manager", window_manager_code_start);
                    colored_if_null("Score Multiplier", score_multiplier_code_start);
                    colored_if_null("Discord RPC", drpc_code_start);
                    colored_if_null("Check Flashlight", check_flashlight_code_start);
                    colored_if_null("Update Flashlight", update_flashlight_code_start);
                    colored_if_null("Update Timing", update_timing_code_start);
                    colored_if_null("Set Playback Rate", set_playback_rate_code_start);
                    colored_if_null("Check Timewarp", check_timewarp_code_start);
                    colored_if_null("Selected Mods", selected_mods_code_start);
                    colored_if_null("Update Mods", update_mods_code_start);
                }
                if (ImGui::CollapsingHeader("Offsets", ImGuiTreeNodeFlags_None))
                {
                    colored_if_null("Update Variables", hom_update_vars_hidden_loc);
                    colored_if_null("Beatmap Onload", beatmap_onload_offset);
                    colored_if_null("Current Scene", current_scene_offset);
                    colored_if_null("Selected Replay", selected_replay_offset);
                    colored_if_null("Window Manager", window_manager_offset);
                    colored_if_null("Selected Beatmap", selected_song_offset);
                    colored_if_null("Audio Time", audio_time_offset);
                    colored_if_null("Osu Manager", osu_manager_offset);
                    colored_if_null("Binding Manager", binding_manager_offset);
                    colored_if_null("Client ID", client_id_offset);
                    colored_if_null("Username", username_offset);
                    colored_if_null("Check Timewarp", check_timewarp_offset);
                    colored_if_null("Update Mods", update_mods_offset);
                    colored_if_null("Score Multiplier", score_multiplier_offset);
                    ImGui::Text("AR: %08X %08X %08X", approach_rate_offsets[0], approach_rate_offsets[1], approach_rate_offsets[2]);
                    ImGui::Text("CS: %08X %08X %08X", circle_size_offsets[0], circle_size_offsets[1], circle_size_offsets[2]);
                    ImGui::Text("OD: %08X %08X", overall_difficulty_offsets[0], overall_difficulty_offsets[1]);
                }
                if (ImGui::CollapsingHeader("Hooks", ImGuiTreeNodeFlags_None))
                {
                    const auto hook_info = [](const char *label, BYTE *hook_src, bool hook_enabled){
                        ImGui::Text(label);
                        ImGui::SameLine(.0f, 1.f);
                        ImGui::Text(": ");
                        ImGui::SameLine(ImGui::GetFontSize() * 8.f);
                        if (!hook_enabled)
                            ImGui::PushStyleColor(ImGuiCol_Text, ITEM_UNAVAILABLE);
                        ImGui::Text("%d", hook_enabled);
                        if (!hook_enabled)
                            ImGui::PopStyleColor();
                        ImGui::SameLine(ImGui::GetFontSize() * 9.f);
                        colored_if_null(label, (uintptr_t)hook_src, false);
                    };
                    hook_info("Scene", SceneHook.src, SceneHook.enabled);
                    hook_info("Update Mods", UpdateModsHook.src, UpdateModsHook.enabled);
                    hook_info("Swap Buffers", SwapBuffersHook.src, SwapBuffersHook.enabled);
                    hook_info("Beatmap On Load", BeatmapOnLoadHook.src, BeatmapOnLoadHook.enabled);
                    hook_info("AR 1", ApproachRateHook1.src, ApproachRateHook1.enabled);
                    hook_info("AR 2", ApproachRateHook2.src, ApproachRateHook2.enabled);
                    hook_info("AR 3", ApproachRateHook3.src, ApproachRateHook3.enabled);
                    hook_info("CS 1", CircleSizeHook1.src, CircleSizeHook1.enabled);
                    hook_info("CS 2", CircleSizeHook2.src, CircleSizeHook2.enabled);
                    hook_info("CS 3", CircleSizeHook3.src, CircleSizeHook3.enabled);
                    hook_info("OD 1", OverallDifficultyHook1.src, OverallDifficultyHook1.enabled);
                    hook_info("OD 2", OverallDifficultyHook2.src, OverallDifficultyHook2.enabled);
                    hook_info("Discord RPC", DiscordRichPresenceHook.src, DiscordRichPresenceHook.enabled);
                    hook_info("Hidden", HiddenHook.src, HiddenHook.enabled);
                    hook_info("Selected Replay", SelectedReplayHook.src, SelectedReplayHook.enabled);
                    hook_info("Score Multiplier", ScoreMultiplierHook.src, ScoreMultiplierHook.enabled);
                    hook_info("Set Playback Rate", SetPlaybackRateHook.src, SetPlaybackRateHook.enabled);
                    hook_info("Check Timewarp 1", CheckTimewarpHook1.src, CheckTimewarpHook1.enabled);
                    hook_info("Check Timewarp 2", CheckTimewarpHook2.src, CheckTimewarpHook2.enabled);
                }
                if (ImGui::CollapsingHeader("Hook Jumps", ImGuiTreeNodeFlags_None))
                {
                    colored_if_null("AR", ar_hook_jump_back);
                    colored_if_null("CS", cs_hook_jump_back);
                    colored_if_null("OD", od_hook_jump_back);
                    colored_if_null("Discord RPC", drpc_jump_back);
                    colored_if_null("Beatmap Onload", beatmap_onload_hook_jump_back);
                    colored_if_null("Check Timewarp 1", check_timewarp_hook_1_jump_back);
                    colored_if_null("Check Timewarp 2", check_timewarp_hook_2_jump_back);
                    colored_if_null("Score Multiplier", score_multiplier_hook_jump_back);
                    colored_if_null("Selected Replay", selected_replay_hook_jump_back);
                    colored_if_null("Set Playback Rate", set_playback_rate_jump_back);
                }
                ImGui::EndChild(); // debug_scan
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Beatmap"))
            {
                ImGui::PopStyleVar();
                ImGui::BeginChild("##debug_beatmap", ImVec2(.0f, -30.f));
                ImGui::Text("Current Beatmap");
                ImGui::Text("Hit Objects Count: %zu", current_beatmap.hit_objects.size());
                ImGui::Text("Hit Object Index: %u", current_beatmap.hit_object_idx);
                ImGui::Text("Hit Object Radius: %f", current_beatmap.hit_object_radius);
                ImGui::Text("Scaled Hit Object Radius: %f", current_beatmap.scaled_hit_object_radius);
                ImGui::Text("Ready: %s", current_beatmap.ready ? "Yes" : "No");
                char current_beatmap_mods[64] = "Unknown";
                ImGui::Text("Mods: %s", mods_to_string(current_beatmap.mods, current_beatmap_mods));
                if (current_beatmap.hit_objects.size() > 0)
                {
                    ImGui::Dummy(ImVec2(.0f, 5.f));
                    ImGui::Text("Current Circle:");
                    Circle& c = current_beatmap.current_circle();
                    ImGui::Text("Time: %d %d", c.start_time, c.end_time);
                    ImGui::Text("Clicked: %s", c.clicked ? "Yes" : "No");
                    ImGui::Text("Type: %d", c.type);
                    ImGui::Text("Position: %.2f %.2f", c.position.x, c.position.y);
                }
                ImGui::EndChild(); // debug_beatmap
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        else
            ImGui::PopStyleVar(); // FramePadding
        ImGui::End(); // Debug
        ImGui::PopFont();
        if (!cfg_show_debug_log)
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    }
}

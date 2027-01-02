#include "ui/ui.h"
#include "features/replay_motion.h"
#include "pp_counter.h"
#include "legacy/hitobject.h"
#include "legacy/features/account_guard.h"

ImFont *font = 0;
HHOOK oWndProc = 0;
char song_name_u8[256] = "Freedom " FR_VERSION " is Loading!";
static bool g_legacy_menu_open = false;

static bool legacy_hide_effectively_active()
{
    if (!cfg_mod_menu_visible)
        return true;
    if (cfg_auto_hide_in_game && scene_is_game(current_scene_ptr) && is_playing(audio_time_ptr))
        return true;
    return false;
}

static bool legacy_menu_interactive()
{
    if (!ImGui::GetCurrentContext())
        return false;
    const bool shown = !legacy_hide_effectively_active();
    const bool popup_open = ImGui::IsPopupOpen((ImGuiID)0, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    return (shown && g_legacy_menu_open) || cfg_show_debug_log || popup_open;
}

extern LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
LRESULT __stdcall WndProc(int code, WPARAM wparam, LPARAM lparam)
{
    if (code < 0)
        return CallNextHookEx(oWndProc, code, wparam, lparam);

    MSG *message = (MSG *)lparam;

    // Only mutate/swallow messages when actually dequeued (PM_REMOVE), never on PM_NOREMOVE peeks.
    if (wparam != PM_REMOVE)
        return CallNextHookEx(oWndProc, code, wparam, lparam);

    const UINT msg_id = message->message;
    const WPARAM vk = message->wParam;

    // Always swallow matching KEYUP for any key previously swallowed on KEYDOWN (prevents stuck keys).
    if ((msg_id == WM_KEYUP || msg_id == WM_SYSKEYUP) && vk < 256 && g_swallowed_vk[vk])
    {
        ImGui_ImplWin32_WndProcHandler(message->hwnd, msg_id, vk, message->lParam);
        handle_swallowed_keyup(msg_id, vk);
        message->message = WM_NULL;
        return CallNextHookEx(oWndProc, code, wparam, lparam);
    }

    // Forward F11 to ImGui FIRST so dll_main's ImGui::IsKeyPressed(ImGuiKey_F11) still toggles visibility,
    // then swallow it so osu! does not accidentally toggle fullscreen.
    const bool is_f11 = (vk == VK_F11) &&
                        (msg_id == WM_KEYDOWN || msg_id == WM_SYSKEYDOWN ||
                         msg_id == WM_KEYUP || msg_id == WM_SYSKEYUP);
    if (ImGui_ImplWin32_WndProcHandler(message->hwnd, msg_id, vk, message->lParam) || is_f11)
    {
        if ((msg_id == WM_KEYDOWN || msg_id == WM_SYSKEYDOWN) && vk < 256)
            g_swallowed_vk[vk] = true;
        message->message = WM_NULL;
        return CallNextHookEx(oWndProc, code, wparam, lparam);
    }

    const bool shown = !legacy_hide_effectively_active();
    const bool interactive = legacy_menu_interactive();

    if (shown && msg_id == WM_LBUTTONUP && !ImGui::IsAnyItemHovered() && !ImGui::IsAnyItemFocused() && !ImGui::IsAnyItemActive())
    {
        ImGui::GetIO().MouseDrawCursor = false;
        ImGui::ClosePopupsOverWindow(0, false);
    }

    if (should_swallow_nav_msg(message, interactive))
    {
        if (vk < 256)
            g_swallowed_vk[vk] = true;
        message->message = WM_NULL;
        return CallNextHookEx(oWndProc, code, wparam, lparam);
    }

    const bool mouse_or_char = ((msg_id >= WM_MOUSEFIRST && msg_id <= WM_MOUSELAST) || msg_id == WM_CHAR);
    if (shown && mouse_or_char &&
        (ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow) ||
         ImGui::IsPopupOpen((ImGuiID)0, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) ||
         (msg_id == WM_CHAR && ImGui::GetIO().WantTextInput)))
    {
        message->message = WM_NULL;
        return CallNextHookEx(oWndProc, code, wparam, lparam);
    }

    return CallNextHookEx(oWndProc, code, wparam, lparam);
}

void init_ui()
{
    DWORD thread_id = resolve_hook_thread_id(g_hwnd);
    oWndProc = SetWindowsHookExA(WH_GETMESSAGE, &WndProc, GetModuleHandleA(nullptr), thread_id);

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
    DWORD thread_id = resolve_hook_thread_id(g_hwnd);
    oWndProc = SetWindowsHookExA(WH_GETMESSAGE, &WndProc, GetModuleHandleA(nullptr), thread_id);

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

    char id_str[64] = { 0 };
    ImFormatString(id_str, IM_ARRAYSIZE(id_str), "##%s", label);

    char ptr_str[32] = { 0 };
#if defined(_WIN64)
    ImFormatString(ptr_str, IM_ARRAYSIZE(ptr_str), "%016llX", (unsigned long long)ptr);
#else
    ImFormatString(ptr_str, IM_ARRAYSIZE(ptr_str), "%08X", (unsigned int)ptr);
#endif

    if (draw_label)
    {
        ImGui::TextUnformatted(label);
        ImGui::SameLine(ImGui::GetFontSize() * 8.f);
    }
    ImGui::PushItemWidth(ImGui::GetFontSize() * 4.5f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(BLACK_TRANSPARENT));
    ImGui::InputText(id_str, ptr_str, sizeof(ptr_str), ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_ReadOnly);
    ImGui::PopStyleColor();
    ImGui::PopItemWidth();

    if (!found)
        ImGui::PopStyleColor();
}

static void parameter_slider(uintptr_t selected_song_ptr, DifficultySetting *p, const char *help_desc = nullptr)
{
    const float fs = ImGui::GetFontSize();
    const char *fmt = p->found ? p->fmt : p->error;

    if (!p->found)
        ImGui::BeginDisabled();

    ImGui::PushID(p->offset);
    if (ImGui::Checkbox("", &p->enabled))
    {
        p->enabled ? p->enable() : p->disable();
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    }
    show_item_tooltip("Centang untuk mengunci nilai ini secara lokal.", true);
    ImGui::SameLine(0.0f, 8.0f);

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
        ImGui::BeginDisabled();
        ui_slider_float("##param_val", &p->value, .0f, 11.0f, fmt, 0, get_scaled_item_width(fs * 7.6f));
        ImGui::EndDisabled();
    }
    else
    {
        if (ui_slider_float("##param_val", &p->value, .0f, 11.0f, fmt, 0, get_scaled_item_width(fs * 7.6f)))
            p->apply_mods();
    }
    ImGui::PopID();

    if (!p->found)
        ImGui::EndDisabled();

    if (help_desc)
        draw_help_marker(help_desc);
    ImGui::Dummy(ImVec2(0.0f, 3.0f));
}

void update_ui()
{
    static bool prev_menu_open = false;
    static bool pending_focus_sidebar = false;
    static bool pending_focus_content = false;
    static MenuNavZone nav_zone = MenuNavZone::Sidebar;
    static MenuTab selected_tab = MenuTab::Difficulty;

    if (!cfg_mod_menu_visible)
    {
        if (g_legacy_menu_open || prev_menu_open)
            clear_imgui_nav_focus();
        g_legacy_menu_open = false;
        prev_menu_open = false;
        pending_focus_sidebar = false;
        pending_focus_content = false;
        return;
    }

    update_account_guard(ImGui::GetIO().IniFilename);

    if (cfg_auto_hide_in_game && scene_is_game(current_scene_ptr) && is_playing(audio_time_ptr))
    {
        if (g_legacy_menu_open || prev_menu_open)
            clear_imgui_nav_focus();
        g_legacy_menu_open = false;
        prev_menu_open = false;
        pending_focus_sidebar = false;
        pending_focus_content = false;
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

    if (g_legacy_menu_open && !prev_menu_open)
        pending_focus_sidebar = true;
    prev_menu_open = g_legacy_menu_open;

    ImGui::PushFont(font);
    const float fs = ImGui::GetFontSize();
    const ImVec2 disp = ImGui::GetIO().DisplaySize;

    const bool diff_active = ar_setting.enabled || cs_setting.enabled || od_setting.enabled;
    const bool replay_active = cfg_replay_enabled || cfg_replay_mimic_style || g_replay_motion.is_recording();

    ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Once);
    if (g_legacy_menu_open)
    {
        const float max_w = (disp.x > 260.0f) ? (disp.x - 24.0f) : (fs * 46.0f);
        const float target_w = ImClamp(fs * 48.0f, 520.0f, ImMax(520.0f, max_w));
        ImGui::SetNextWindowSize(ImVec2(target_w, 0.0f), ImGuiCond_Always);
    }

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui_theme::bg_window);
    ImGui::PushStyleColor(ImGuiCol_Border, ui_theme::border_card);
    ImGui::Begin("Freedom", 0, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    if (disp.x > 200.0f && disp.y > 200.0f)
    {
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        float nx = ImClamp(wp.x, 4.0f, ImMax(4.0f, disp.x - ws.x - 4.0f));
        float ny = ImClamp(wp.y, 4.0f, ImMax(4.0f, disp.y - ws.y - 4.0f));
        if (nx != wp.x || ny != wp.y)
            ImGui::SetWindowPos(ImVec2(nx, ny));
    }

    // === Integrated Header Bar ===
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ui_theme::bg_header);
    ImGui::PushStyleColor(ImGuiCol_Border, ui_theme::border_subtle);
    ImGui::BeginChild("##freedom_header", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    {
        ImGui::TextColored(ui_theme::accent_active, "FREEDOM");
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        ImGui::TextColored(ui_theme::text_secondary, "%s", song_name_u8);

        ImGui::Dummy(ImVec2(0.0f, 1.0f));
        if (ImGui::Button(g_legacy_menu_open ? "Tutup Menu" : "Buka Menu"))
        {
            g_legacy_menu_open = !g_legacy_menu_open;
            if (!g_legacy_menu_open)
                clear_imgui_nav_focus();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("(F11: Hide)");

        if (diff_active || cfg_aimbot_lock || cfg_relax_lock || cfg_timewarp_enabled || replay_active || cfg_pp_counter_enabled || account_guard_multi_detected)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("|");
            if (diff_active)                  { ImGui::SameLine(); draw_status_pill("DIFF", true, true); }
            if (cfg_aimbot_lock)              { ImGui::SameLine(); draw_status_pill("AIM", true, beatmap_onload_offset != 0, "AIM:ERR"); }
            if (cfg_relax_lock)               { ImGui::SameLine(); draw_status_pill("RX", true, beatmap_onload_offset != 0, "RX:ERR"); }
            if (cfg_timewarp_enabled)         { ImGui::SameLine(); draw_status_pill("TW", true, set_playback_rate_code_start != 0, "TW:ERR"); }
            if (replay_active)                { ImGui::SameLine(); draw_status_pill("RP", true, true); }
            if (cfg_pp_counter_enabled)       { ImGui::SameLine(); draw_status_pill("PP", true, true); }
            if (account_guard_multi_detected) { ImGui::SameLine(); draw_status_pill("MULTI-ACC!", true, false, "MULTI-ACC!"); }
        }

        if (memory_scan_progress < .99f)
        {
            char overlay_buf[32] = { 0 };
            ImFormatString(overlay_buf, IM_ARRAYSIZE(overlay_buf), "Memory Scan: %.0f%%", memory_scan_progress * 100 + 0.01f);
            ImGui::ProgressBar(memory_scan_progress, ImVec2(ImGui::GetContentRegionAvail().x, 0.0f), overlay_buf);
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor(2);

    if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
    {
        g_legacy_menu_open = !g_legacy_menu_open;
        if (!g_legacy_menu_open)
            clear_imgui_nav_focus();
    }

    if (g_legacy_menu_open)
    {
        const ImVec2 win_pos = ImGui::GetWindowPos();
        const float header_h = ImGui::GetItemRectSize().y;
        const float sidebar_w = ImClamp(fs * 8.2f, 132.0f, 230.0f);
        const float max_menu_h = (disp.y > 260.0f) ? (disp.y - win_pos.y - header_h - fs * 3.8f - 40.0f) : (fs * 20.5f);
        const float menu_h = ImClamp(fs * 21.0f, 280.0f, ImMax(280.0f, max_menu_h));

        ImGui::Dummy(ImVec2(0.0f, 3.0f));

        // === Sidebar ===
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ui_theme::bg_sidebar);
        ImGui::PushStyleColor(ImGuiCol_Border, ui_theme::border_subtle);
        if (pending_focus_sidebar)
        {
            ImGui::SetNextWindowFocus();
            nav_zone = MenuNavZone::Sidebar;
        }
        ImGui::BeginChild("##sidebar", ImVec2(sidebar_w, menu_h), ImGuiChildFlags_Borders);
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows))
            nav_zone = MenuNavZone::Sidebar;

        bool sidebar_item_enter = false;
        const auto update_tab = [&](const char *tab_name, MenuTab tab_type, bool active_dot = false)
        {
            const bool is_selected = (selected_tab == tab_type);
            if (pending_focus_sidebar && is_selected)
                ImGui::SetKeyboardFocusHere();
            bool is_focused = false;
            const bool clicked = draw_sidebar_nav_item(tab_name, is_selected, active_dot, false, nullptr, is_focused);
            if (clicked)
            {
                selected_tab = tab_type;
                pending_focus_content = true;
            }
            else if (is_focused)
            {
                if (!is_selected)
                    selected_tab = tab_type;
                if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, false) ||
                    ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
                    ImGui::IsKeyPressed(ImGuiKey_Space, false))
                {
                    sidebar_item_enter = true;
                }
            }
        };

        const auto inactive_tab = [&](const char *tab_name, const char *reason = "Offset memori belum ditemukan (coba Rescan di Misc).")
        {
            bool dummy_focused = false;
            draw_sidebar_nav_item(tab_name, false, false, true, reason, dummy_focused);
        };

        update_tab("Difficulty", MenuTab::Difficulty, diff_active);
        beatmap_onload_offset ? update_tab("Relax",  MenuTab::Relax,  cfg_relax_lock)  : inactive_tab("Relax");
        beatmap_onload_offset ? update_tab("Aimbot", MenuTab::Aimbot, cfg_aimbot_lock) : inactive_tab("Aimbot");
        set_playback_rate_code_start ? update_tab("Timewarp", MenuTab::Timewarp, cfg_timewarp_enabled) : inactive_tab("Timewarp");
        update_tab("Replay", MenuTab::Replay, replay_active);
        update_tab("Mods",   MenuTab::Mods,   cfg_flashlight_enabled || cfg_hidden_remover_enabled || cfg_score_multiplier_enabled);
        update_tab("Misc",   MenuTab::Misc,   cfg_drpc_enabled || cfg_pp_counter_enabled);
        update_tab("About",  MenuTab::About);

        ImGui::Separator();
        {
            bool dbg_focused = false;
            if (draw_sidebar_nav_item("Debug", cfg_show_debug_log, cfg_show_debug_log, false, nullptr, dbg_focused))
            {
                cfg_show_debug_log = !cfg_show_debug_log;
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            }
        }
        pending_focus_sidebar = false;
        ImGui::EndChild();
        ImGui::PopStyleColor(2);

        if (sidebar_item_enter)
            pending_focus_content = true;

        ImGui::SameLine(0.0f, 8.0f);

        // === Content Area ===
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.086f, 0.090f, 0.122f, 0.94f));
        ImGui::PushStyleColor(ImGuiCol_Border, ui_theme::border_subtle);
        if (pending_focus_content)
        {
            ImGui::SetNextWindowFocus();
            nav_zone = MenuNavZone::Content;
        }
        ImGui::BeginChild("##tab_content", ImVec2(0.0f, menu_h), ImGuiChildFlags_Borders);
        const bool content_focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
        if (content_focused)
            nav_zone = MenuNavZone::Content;

        if (content_focused && !pending_focus_content &&
            ImGui::GetActiveID() == 0 &&
            !ImGui::GetIO().WantTextInput &&
            !ImGui::IsPopupOpen((ImGuiID)0, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) &&
            ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            pending_focus_sidebar = true;
        }
        pending_focus_content = false;

        const float two_col_min = fs * 31.0f;

        if (selected_tab == MenuTab::Difficulty)
        {
            draw_tab_header("Difficulty", "Ubah AR, CS, atau OD beatmap secara lokal tanpa mengedit file map. Centang kotak kiri untuk mengunci.", diff_active ? "LOCKED" : nullptr, diff_active);
            if (begin_section_card("##diff_card_legacy", "Parameter Beatmap"))
            {
                parameter_slider(selected_song_ptr, &ar_setting, "Approach Rate (AR): kecepatan muncul & menyusutnya approach circle.\nMakin besar = makin cepat muncul (mis. 9.0 - 10.0). Otomatis ikut dikompensasi saat DT.");
                parameter_slider(selected_song_ptr, &cs_setting, "Circle Size (CS): ukuran lingkaran beatmap.\nMakin kecil angka = lingkaran makin besar & mudah diklik (mis. CS 3.5 - 4.5).");
                parameter_slider(selected_song_ptr, &od_setting, "Overall Difficulty (OD): ketatnya jendela akurasi 300/100/50.\nMakin kecil angka = lebih mudah dapat 300.");
            }
            end_section_card();
        }
        else if (selected_tab == MenuTab::Relax)
        {
            draw_tab_header("Relax", "Otomatis menekan tombol klik sesuai ritme beatmap.", cfg_relax_lock ? "AKTIF" : "OFF", cfg_relax_lock);

            if (begin_section_card("##rx_leg_main", "Kontrol Utama", cfg_relax_lock ? "ON" : "OFF", cfg_relax_lock))
            {
                if (ImGui::Checkbox("Enable Relax", &cfg_relax_lock))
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

                ImGui::TextColored(ui_theme::text_disabled, "Last Off: %+d ms | Mode: %s | Key: %c",
                    g_legacy_relax_last_offset_ms,
                    (cfg_relax_style == 's') ? "SingleTap" : "Alternate",
                    g_legacy_relax_last_key ? g_legacy_relax_last_key : 'Z');
            }
            end_section_card();

            draw_relax_shared_settings_ui(false, left_click, right_click);
        }
        else if (selected_tab == MenuTab::Aimbot)
        {
            draw_tab_header("Aimbot", "Auto-aim bergaya pen tablet (mengalir halus mengikuti AR & tempo lagu, otomatis snappy di jump cepat).", cfg_aimbot_lock ? "AKTIF" : "OFF", cfg_aimbot_lock);

            int cols1 = 1;
            const bool tbl1 = begin_responsive_grid("##aim_leg_top", two_col_min, cols1);
            if (begin_section_card("##aim_leg_main", "Kontrol Utama & Lintasan", cfg_aimbot_lock ? "ON" : "OFF", cfg_aimbot_lock))
            {
                if (ImGui::Checkbox("Enable Aimbot", &cfg_aimbot_lock))
                {
                    cfg_aimbot_lock ? enable_notify_hooks() : disable_notify_hooks();
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                }
                draw_help_marker("Aktifkan/matikan auto-aim kursor. Otomatis nonaktif saat Alt-Tab atau menu F11 terbuka.");

                ui_slider_float("##fraction_modifier", &cfg_fraction_modifier, .01f, 5.f, "Cursor Delay: %.2f");
                draw_help_marker("Mengatur kehalusan & kecepatan pendekatan kursor ke circle:\n- 0.20 - 0.50: cepat & snappy (flick singkat)\n- 0.80 - 2.00: mengalir halus seimbang\n- 3.00 - 5.00: mengalir sangat halus mengikuti approach circle di map pelan (otomatis tetap cepat di map rapat/DT)");

                ui_slider_float("##aimbot_arc", &cfg_aimbot_arc_strength, 0.0f, 0.25f, "Curve Strength: %.2f");
                draw_help_marker("Besar lengkungan alami mengikuti poros pergelangan tangan.\n0.00 = lurus | Rekomendasi pen tablet: 0.08 - 0.16.");

                ui_slider_float("##aimbot_offset", &cfg_aimbot_random_offset, 0.0f, 25.0f, "Random Offset: %.1f");
                draw_help_marker("Acakan titik mendarat di dalam lingkaran agar tidak selalu mengunci tepat di pixel tengah (otomatis dibatasi aman sesuai CS).\nRekomendasi: 5.0 - 9.0.");

                draw_aimbot_natural_preset_button();
            }
            end_section_card();

            next_responsive_grid_cell(tbl1, 1);

            if (begin_section_card("##aim_leg_device", "Perangkat & Gaya Gerak"))
            {
                draw_aimbot_tablet_settings_ui();
            }
            end_section_card();
            end_responsive_grid(tbl1);

            int cols2 = 1;
            const bool tbl2 = begin_responsive_grid("##aim_leg_bot", two_col_min, cols2);
            if (begin_section_card("##aim_leg_spin", "Spinner", cfg_spins_per_minute > 0 ? "ON" : "OFF", cfg_spins_per_minute > 0))
            {
                draw_aimbot_spinner_settings_ui();
            }
            end_section_card();

            next_responsive_grid_cell(tbl2, 1);

            if (begin_section_card("##aim_leg_idle", "Idle Wander Bot", cfg_aimbot_idle_wander ? "ON" : "OFF", cfg_aimbot_idle_wander))
            {
                draw_aimbot_idle_settings_ui();
            }
            end_section_card();
            end_responsive_grid(tbl2);
        }
        else if (selected_tab == MenuTab::Timewarp)
        {
            draw_tab_header("Timewarp", "Ubah kecepatan pemutaran lagu & gameplay secara bebas (lebih lambat atau lebih cepat).", cfg_timewarp_enabled ? "AKTIF" : "OFF", cfg_timewarp_enabled);
            if (begin_section_card("##tw_card_leg", "Kontrol Kecepatan"))
            {
                if (ImGui::Checkbox("Enable Timewarp", &cfg_timewarp_enabled))
                {
                    cfg_timewarp_enabled ? enable_timewarp_hooks() : disable_timewarp_hooks();
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                }
                draw_help_marker("Aktifkan pengubah kecepatan gameplay Timewarp.");

                double tw_rate = ImClamp(cfg_timewarp_playback_rate / 100.0, 0.1, 2.0);
                if (ui_slider_double("##timewarp_scale", &tw_rate, 0.1, 2.0, "Timewarp Scale: %.2lf", 0.05))
                    cfg_timewarp_playback_rate = tw_rate * 100.0;
                draw_help_marker("Skala kecepatan pemutaran:\n- 0.75 = setara HalfTime (lambat)\n- 1.00 = kecepatan normal\n- 1.50 = setara DoubleTime (cepat)");

                ImGui::Dummy(ImVec2(0.0f, 2.0f));
                ImGui::TextColored(ui_theme::text_secondary, "Preset Cepat:");
                static const double preset_vals[] = { 0.50, 0.75, 1.00, 1.25, 1.50, 2.00 };
                static const char *const preset_lbls[] = { "0.50x", "0.75x", "1.00x", "1.25x", "1.50x", "2.00x" };
                draw_preset_chips_double("tw_leg", &tw_rate, preset_vals, preset_lbls, 6);
            }
            end_section_card();
        }
        else if (selected_tab == MenuTab::Replay)
        {
            draw_tab_header("Replay", "Catat otomatis gerakan kursor replay orang (.frec/.csv), putar ulang, atau tiru gayanya di Aimbot.", replay_active ? "AKTIF" : nullptr, replay_active);
            draw_replay_recorder_shared_ui(false);

            if (begin_section_card("##rp_leg_preview", "Playback Replay File & In-Game Preview", cfg_replay_enabled ? "ON" : "OFF", cfg_replay_enabled))
            {
                ImGui::TextWrapped("%s", current_replay.song_name_u8);
                show_item_tooltip("Beatmap replay in-game yang terpilih");
                ImGui::TextColored(ui_theme::text_secondary, "%s - %.2f%% - %ux - %s", current_replay.author, current_replay.accuracy, current_replay.combo, current_replay.mods);
                show_item_tooltip("Pemain, Akurasi, Combo, dan Mods replay");
                ImGui::Dummy(ImVec2(0.0f, 2.0f));
                if (ImGui::Checkbox("Enable Replay Playback", &cfg_replay_enabled))
                {
                    cfg_replay_enabled ? enable_replay_hooks() : disable_replay_hooks();
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                }
                draw_help_marker("Jika ada file .frec aktif (tanpa membuka Replay Preview), akan memutar jalur .frec tersebut; atau gunakan Replay Preview in-game.");
                if (!cfg_replay_enabled)
                    ImGui::BeginDisabled();
                if (ImGui::Checkbox("Replay Aim", &cfg_replay_aim))
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                draw_help_marker("Gerakkan kursor mengikuti rekaman replay.");
                ImGui::SameLine();
                if (ImGui::Checkbox("Replay Keys", &cfg_replay_keys))
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                draw_help_marker("Tekan tombol klik mengikuti rekaman replay in-game.");
                if (!cfg_replay_enabled)
                    ImGui::EndDisabled();
            }
            end_section_card();
        }
        else if (selected_tab == MenuTab::Mods)
        {
            const bool mods_active = cfg_flashlight_enabled || cfg_hidden_remover_enabled || cfg_score_multiplier_enabled;
            draw_tab_header("Mods", "Hapus efek visual mod tertentu (FL/HD) atau ubah pengali skor lokal.", mods_active ? "AKTIF" : nullptr, mods_active);

            int cols = 1;
            const bool tbl = begin_responsive_grid("##mods_leg_grid", two_col_min, cols);
            if (begin_section_card("##mods_leg_visual", "Visual Remover"))
            {
                const uintptr_t unmod_fl_found = update_flashlight_code_start;
                if (!unmod_fl_found) ImGui::BeginDisabled();
                if (ImGui::Checkbox("Unmod Flashlight", &cfg_flashlight_enabled))
                {
                    cfg_flashlight_enabled ? enable_flashlight_hooks() : disable_flashlight_hooks();
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                }
                draw_help_marker("Menghapus lingkaran gelap saat bermain dengan mod Flashlight (FL).");
                if (!unmod_fl_found) ImGui::EndDisabled();

                const uintptr_t unmod_hd_found = hom_update_vars_hidden_loc;
                if (!unmod_hd_found) ImGui::BeginDisabled();
                if (ImGui::Checkbox("Unmod Hidden", &cfg_hidden_remover_enabled))
                {
                    cfg_hidden_remover_enabled ? enable_hidden_remover_hooks() : disable_hidden_remover_hooks();
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                }
                draw_help_marker("Menampilkan lingkaran tetap terlihat normal meski mod Hidden (HD) aktif.");
                if (!unmod_hd_found) ImGui::EndDisabled();
            }
            end_section_card();

            next_responsive_grid_cell(tbl, 1);

            if (begin_section_card("##mods_leg_score", "Score Multiplier", cfg_score_multiplier_enabled ? "ON" : "OFF", cfg_score_multiplier_enabled))
            {
                const uintptr_t sm_found = score_multiplier_offset;
                if (!sm_found) ImGui::BeginDisabled();
                if (ImGui::Checkbox("Enable##sm_enable", &cfg_score_multiplier_enabled))
                {
                    cfg_score_multiplier_enabled ? enable_score_multiplier_hooks() : disable_score_multiplier_hooks();
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                }
                draw_help_marker("Aktifkan pengali skor kustom secara lokal.");
                if (!cfg_score_multiplier_enabled) ImGui::BeginDisabled();
                ui_slider_float("##score_multiplier", &cfg_score_multiplier_value, .0f, 100.f, "Multiplier: %.0fx");
                draw_help_marker("Besar pengali skor (Ctrl + Klik untuk ketik angka kustom).");
                if (!cfg_score_multiplier_enabled) ImGui::EndDisabled();
                if (!sm_found) ImGui::EndDisabled();
            }
            end_section_card();
            end_responsive_grid(tbl);
        }
        else if (selected_tab == MenuTab::Misc)
        {
            draw_tab_header("Misc", "Pengaturan tampilan menu, Discord RPC, Live PP Counter (tosu), serta Account Guard.");

            int cols1 = 1;
            const bool tbl1 = begin_responsive_grid("##misc_leg_top", two_col_min, cols1);
            if (begin_section_card("##misc_leg_app", "Tampilan & Aplikasi"))
            {
                char preview_font_size[24] = { 0 };
                stbsp_snprintf(preview_font_size, sizeof(preview_font_size), "Font Size: %dpx", (int)ImGui::GetFontSize());
                ImGui::PushItemWidth(get_scaled_item_width(fs * 2.6f));
                if (ImGui::BeginCombo("##font_size", preview_font_size, ImGuiComboFlags_HeightLargest))
                {
                    const ImGuiIO &io = ImGui::GetIO();
                    for (const auto &f : io.Fonts->Fonts)
                    {
                        if (!f || !f->ConfigData)
                            continue;
                        char font_sz[16] = { 0 };
                        stbsp_snprintf(font_sz, sizeof(font_sz), "%d px", (int)f->ConfigData->SizePixels);
                        const bool is_selected = (f == font);
                        if (ImGui::Selectable(font_sz, is_selected))
                        {
                            font = f;
                            cfg_font_size = (int)f->ConfigData->SizePixels;
                            apply_font_size_metrics(cfg_font_size);
                            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                        }
                        if (is_selected)
                            ImGui::SetItemDefaultFocus();
                    }
                    ImGui::EndCombo();
                }
                ImGui::PopItemWidth();
                draw_help_marker("Ukuran huruf seluruh menu Freedom (18px - 40px). Lebar menu otomatis menyesuaikan layar.");

                if (ImGui::Checkbox("Auto-Hide Menu Saat Main", &cfg_auto_hide_in_game))
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                draw_help_marker("Otomatis menyembunyikan bar & menu Freedom saat mulai bermain lagu (muncul lagi saat Pause / keluar ke Menu).");

                ImGui::Dummy(ImVec2(0.0f, 3.0f));
                if (ImGui::Button("Rescan Memory"))
                {
                    destroy_hooks_except_swap();
                    CloseHandle(CreateThread(0, 0, (LPTHREAD_START_ROUTINE)init_hooks, 0, 0, 0));
                }
                draw_help_marker("Pindai ulang alamat memori osu! jika ada tab/fitur yang berwarna merah (tidak aktif).");
                ImGui::SameLine();
                if (ImGui::Button("Unload DLL"))
                    unload_dll();
                draw_help_marker("Melepas Freedom dari proses osu! dengan aman tanpa menutup game.");
            }
            end_section_card();

            next_responsive_grid_cell(tbl1, 1);

            if (begin_section_card("##misc_leg_drpc", "Discord RPC", cfg_drpc_enabled ? "ON" : "OFF", cfg_drpc_enabled))
            {
                if (ImGui::Checkbox("Enable Discord RPC", &cfg_drpc_enabled))
                {
                    cfg_drpc_enabled ? enable_drpc_hooks() : disable_drpc_hooks();
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                }
                draw_help_marker("Ubah teks status aktivitas osu! yang tampil di profil Discord Anda.");

                if (!cfg_drpc_enabled)
                    ImGui::BeginDisabled();
                const float rpc_w = get_scaled_item_width(fs * 2.6f);
                ImGui::PushItemWidth(rpc_w);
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
                ImGui::PopItemWidth();
                if (!cfg_drpc_enabled)
                    ImGui::EndDisabled();
            }
            end_section_card();
            end_responsive_grid(tbl1);

            int cols2 = 1;
            const bool tbl2 = begin_responsive_grid("##misc_leg_bot", two_col_min, cols2);
            if (begin_section_card("##misc_leg_pp", "Live PP Counter (tosu)", cfg_pp_counter_enabled ? "ON" : "OFF", cfg_pp_counter_enabled))
            {
                draw_pp_settings_ui();
            }
            end_section_card();

            next_responsive_grid_cell(tbl2, 1);

            if (begin_section_card("##misc_leg_ag", "Account Guard", account_guard_multi_detected ? "WARN" : "AMAN", !account_guard_multi_detected))
            {
                if (account_guard_multi_detected)
                    ImGui::TextColored(ui_theme::err, "Status: Terdeteksi >1 akun di Client ID ini!");
                else
                    ImGui::TextColored(ui_theme::ok, "Status: Aman (1 akun tercatat)");

                ImGui::TextWrapped("Client ID: %s", osu_client_id[0] ? osu_client_id : "Scanning...");
                ImGui::TextWrapped("Username : %s", osu_username[0] ? osu_username : "Tidak terdeteksi");

                if (account_manual_username[0] == '\0' && osu_username[0] != '\0')
                    snprintf(account_manual_username, sizeof(account_manual_username), "%s", osu_username);

                ImGui::PushItemWidth(get_scaled_item_width(ImGui::CalcTextSize("Cek Bancho").x + fs * 3.8f));
                ImGui::InputText("##check_uname", account_manual_username, sizeof(account_manual_username));
                ImGui::PopItemWidth();
                ImGui::SameLine();
                if (ImGui::Button("Cek Bancho"))
                    check_bancho_account_status_async(account_manual_username, ImGui::GetIO().IniFilename);
                draw_help_marker("Periksa status publik akun pada server Bancho (Normal / Restricted).");

                ImVec4 status_col = ui_theme::text_secondary;
                if (account_bancho_status == BanchoStatus::Normal) status_col = ui_theme::ok;
                else if (account_bancho_status == BanchoStatus::Restricted) status_col = ui_theme::err;
                ImGui::TextColored(status_col, "Bancho: %s", account_bancho_status_text);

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
            }
            end_section_card();
            end_responsive_grid(tbl2);
        }
        else if (selected_tab == MenuTab::About)
        {
            draw_tab_header("About", "Informasi versi dan kredit Freedom.");
            if (begin_section_card("##about_leg", "Freedom Overlay"))
            {
                ImGui::TextColored(ui_theme::accent_active, "Ciremun's Freedom %s (osu!legacy)", FR_VERSION);
                ImGui::Dummy(ImVec2(0.0f, 3.0f));
                ImGui::TextColored(ui_theme::text_secondary, "Special Thanks to Maple Syrup");
                ImGui::TextColored(ui_theme::text_secondary, "@mrflashstudio");
            }
            end_section_card();
        }
        ImGui::EndChild(); // tab_content
        ImGui::PopStyleColor(2);

        ImGui::Dummy(ImVec2(0.0f, 2.0f));
        draw_footer_nav_hints(nav_zone, "F11");
    }

    ImGui::End(); // Freedom
    ImGui::PopStyleColor(2);
    ImGui::PopFont();
}

void destroy_ui()
{
    if (oWndProc)
        UnhookWindowsHookEx(oWndProc);
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
}

void draw_debug_log()
{
    if (!cfg_show_debug_log)
        return;

    ImGui::PushFont(font);
    const float fs = ImGui::GetFontSize();
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    const ImVec2 init_sz(ImClamp(fs * 34.0f, 520.0f, ImMax(520.0f, disp.x * 0.85f)),
                         ImClamp(fs * 24.0f, 380.0f, ImMax(380.0f, disp.y * 0.82f)));

    ImGui::SetNextWindowPos(ImVec2(48.0f, 48.0f), ImGuiCond_Once);
    ImGui::SetNextWindowSize(init_sz, ImGuiCond_Once);
    ImGui::Begin("Debug", &cfg_show_debug_log, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14.f, ImGui::GetStyle().FramePadding.y));
    if (ImGui::BeginTabBar("##debug_tabs", ImGuiTabBarFlags_NoCloseWithMiddleMouseButton | ImGuiTabBarFlags_FittingPolicyScroll | ImGuiTabBarFlags_NoTabListScrollingButtons))
    {
        if (ImGui::BeginTabItem("Log"))
        {
            ImGui::PopStyleVar();
            debug_log.draw();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Game"))
        {
            ImGui::PopStyleVar();
            ImGui::BeginChild("##debug_game", ImVec2(.0f, -12.f));
            ImGui::Text("Audio Time: %d", audio_time_ptr ? *(int32_t *)audio_time_ptr : 0);
            const auto scene_ptr_to_str = [](Scene *s) {
                if (!s) return "Unknown";
                switch (*s)
                {
                    case Scene::MAIN_MENU: return "Main Menu";
                    case Scene::EDITOR: return "Editor";
                    case Scene::GAME: return "Game";
                    case Scene::EXIT: return "Exit";
                    case Scene::EDITOR_BEATMAP_SELECT: return "Editor Beatmap Select";
                    case Scene::BEATMAP_SELECT: return "Beatmap Select";
                    case Scene::BEATMAP_SELECT_DRAWINGS: return "Beatmap Select Drawings";
                    case Scene::REPLAY_PREVIEW: return "Replay Preview";
                    default: return "Unknown";
                }
            };
            ImGui::Text("Current Scene: %s", scene_ptr_to_str(current_scene_ptr));
            char selected_mods[64] = "Unknown";
            ImGui::Text("Selected Mods: %s", selected_mods_ptr ? mods_to_string(*selected_mods_ptr, selected_mods) : "Unknown");
            ImGui::Text("Replay Mode: %s", is_replay_mode(osu_manager_ptr) ? "Yes" : "No");
            ImGui::Dummy(ImVec2(.0f, 5.f));
            ImGui::Text("All Methods Found: %s", all_code_starts_found() ? "Yes" : "No");
            ImGui::Text("Prepared Methods: %d", prepared_methods_count);
            ImGui::TextWrapped("Config Path: %s", ImGui::GetIO().IniFilename ? ImGui::GetIO().IniFilename : "(null)");
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Scan"))
        {
            ImGui::PopStyleVar();
            ImGui::BeginChild("##debug_scan", ImVec2(.0f, -12.f));
            if (ImGui::CollapsingHeader("Account Info", ImGuiTreeNodeFlags_None))
            {
                ImGui::PushID("scan_account");
                ImGui::Text("Client ID: \n%s", osu_client_id);
                ImGui::Text("Username: %s", osu_username);
                ImVec4 dbg_col = ui_theme::text_secondary;
                if (account_bancho_status == BanchoStatus::Normal) dbg_col = ui_theme::ok;
                else if (account_bancho_status == BanchoStatus::Restricted) dbg_col = ui_theme::err;
                ImGui::TextColored(dbg_col, "Bancho Status: %s", account_bancho_status_text);
                ImGui::Text("Public IP: %s", account_public_ip);
                ImGui::Text("Device: %s", account_device_info);
                ImGui::PopID();
            }
            if (ImGui::CollapsingHeader("Playfield", ImGuiTreeNodeFlags_None))
            {
                ImGui::PushID("scan_playfield");
                ImGui::Text("Window Size: %f %f", window_size.x, window_size.y);
                ImGui::Text("Playfield Size: %f %f", playfield_size.x, playfield_size.y);
                ImGui::Text("Playfield Position: %f %f", playfield_position.x, playfield_position.y);
                ImGui::PopID();
            }
            if (ImGui::CollapsingHeader("Pointers", ImGuiTreeNodeFlags_None))
            {
                ImGui::PushID("scan_pointers");
                colored_if_null("Audio Time", audio_time_ptr);
                colored_if_null("Binding Manager", binding_manager_ptr);
                colored_if_null("Osu Manager", osu_manager_ptr);
                colored_if_null("Selected Replay", selected_replay_ptr);
                colored_if_null("Selected Beatmap", selected_song_ptr);
                colored_if_null("Selected Mods", (uintptr_t)selected_mods_ptr);
                colored_if_null("Window Manager", window_manager_ptr);
                colored_if_null("Dispatch Table ID", dispatch_table_id);
                ImGui::Text("Dispatch Table ID Found: %s", nt_user_send_input_dispatch_table_id_found ? "Yes" : "No");
                ImGui::PopID();
            }
            if (ImGui::CollapsingHeader("Methods", ImGuiTreeNodeFlags_None))
            {
                ImGui::PushID("scan_methods");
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
                ImGui::PopID();
            }
            if (ImGui::CollapsingHeader("Offsets", ImGuiTreeNodeFlags_None))
            {
                ImGui::PushID("scan_offsets");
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
                ImGui::PopID();
            }
            if (ImGui::CollapsingHeader("Hooks", ImGuiTreeNodeFlags_None))
            {
                ImGui::PushID("scan_hooks");
                const auto hook_info = [](const char *label, BYTE *hook_src, bool hook_enabled) {
                    ImGui::TextUnformatted(label);
                    ImGui::SameLine(.0f, 1.f);
                    ImGui::TextUnformatted(": ");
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
                ImGui::PopID();
            }
            if (ImGui::CollapsingHeader("Hook Jumps", ImGuiTreeNodeFlags_None))
            {
                ImGui::PushID("scan_hook_jumps");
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
                ImGui::PopID();
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Beatmap"))
        {
            ImGui::PopStyleVar();
            ImGui::BeginChild("##debug_beatmap", ImVec2(.0f, -12.f));
            ImGui::Text("Current Beatmap");
            ImGui::Text("Hit Objects Count: %zu", current_beatmap.hit_objects.size());
            ImGui::Text("Hit Object Index: %u", current_beatmap.hit_object_idx);
            ImGui::Text("Hit Object Radius: %f", current_beatmap.hit_object_radius);
            ImGui::Text("Scaled Hit Object Radius: %f", current_beatmap.scaled_hit_object_radius);
            ImGui::Text("Ready: %s", current_beatmap.ready ? "Yes" : "No");
            char current_beatmap_mods[64] = "Unknown";
            ImGui::Text("Mods: %s", mods_to_string(current_beatmap.mods, current_beatmap_mods));
            if (!current_beatmap.hit_objects.empty())
            {
                ImGui::Dummy(ImVec2(.0f, 5.f));
                ImGui::Text("Current Circle:");
                Circle &c = current_beatmap.current_circle();
                ImGui::Text("Time: %d %d", c.start_time, c.end_time);
                ImGui::Text("Clicked: %s", c.clicked ? "Yes" : "No");
                ImGui::Text("Type: %d", c.type);
                ImGui::Text("Position: %.2f %.2f", c.position.x, c.position.y);
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    else
    {
        ImGui::PopStyleVar();
    }
    ImGui::End();
    ImGui::PopFont();
    if (!cfg_show_debug_log)
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
}

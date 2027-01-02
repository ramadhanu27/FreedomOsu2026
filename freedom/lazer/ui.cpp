#include "ui/ui.h"
#include "features/replay_motion.h"
#include "lazer/features/replay_recorder.h"
#include "pp_counter.h"
#include "lazer/features/timewarp.h"
#include "lazer/features/relax.h"
#include "lazer/features/aimbot.h"

ImFont *font = 0;
HHOOK oWndProc = 0;
char song_name_u8[256] = "Freedom " FR_VERSION;
extern HWND g_hwnd;
static bool g_lazer_gameplay_menu_peek = false;
static bool g_lazer_prev_in_gameplay = false;
static bool g_lazer_menu_open = false;

static bool lazer_hide_effectively_active()
{
    if (!cfg_mod_menu_visible)
        return true;
    if (cfg_auto_hide_in_game && is_lazer_gameplay_active() && !g_lazer_gameplay_menu_peek)
        return true;
    return false;
}

static bool lazer_menu_interactive()
{
    if (!ImGui::GetCurrentContext())
        return false;
    const bool shown = !lazer_hide_effectively_active();
    const bool popup_open = ImGui::IsPopupOpen((ImGuiID)0, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    return (shown && g_lazer_menu_open) || cfg_show_debug_log || popup_open;
}

void process_lazer_menu_visibility()
{
    const bool in_gp = is_lazer_gameplay_active();
    if (in_gp && !g_lazer_prev_in_gameplay)
        g_lazer_gameplay_menu_peek = false;
    g_lazer_prev_in_gameplay = in_gp;

    DWORD fg_pid = 0;
    HWND fg_hwnd = GetForegroundWindow();
    const bool focused = (fg_hwnd != NULL) && (GetWindowThreadProcessId(fg_hwnd, &fg_pid), fg_pid == GetCurrentProcessId());
    const bool f7_down = focused && ((GetAsyncKeyState(VK_F7) & 0x8000) != 0);
    const bool ins_down = focused && ((GetAsyncKeyState(VK_INSERT) & 0x8000) != 0);

    static bool prev_f7_down = false;
    static bool prev_ins_down = false;
    const bool pressed_hotkey = (f7_down && !prev_f7_down) || (ins_down && !prev_ins_down);
    prev_f7_down = f7_down;
    prev_ins_down = ins_down;

    if (pressed_hotkey)
    {
        if (cfg_auto_hide_in_game && in_gp && cfg_mod_menu_visible)
        {
            g_lazer_gameplay_menu_peek = !g_lazer_gameplay_menu_peek;
        }
        else
        {
            cfg_mod_menu_visible = !cfg_mod_menu_visible;
            if (cfg_mod_menu_visible && in_gp)
                g_lazer_gameplay_menu_peek = true;
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        }
    }
}

bool is_lazer_menu_shown()
{
    return !lazer_hide_effectively_active();
}

extern LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
LRESULT CALLBACK WndProc(int code, WPARAM wparam, LPARAM lparam)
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

    const bool is_hide_key = (vk == VK_F7 || vk == VK_INSERT) &&
                             (msg_id == WM_KEYDOWN || msg_id == WM_SYSKEYDOWN ||
                              msg_id == WM_KEYUP || msg_id == WM_SYSKEYUP);
    if (ImGui_ImplWin32_WndProcHandler(message->hwnd, msg_id, vk, message->lParam) || is_hide_key)
    {
        if ((msg_id == WM_KEYDOWN || msg_id == WM_SYSKEYDOWN) && vk < 256)
            g_swallowed_vk[vk] = true;
        message->message = WM_NULL;
        return CallNextHookEx(oWndProc, code, wparam, lparam);
    }

    const bool shown = !lazer_hide_effectively_active();
    const bool interactive = lazer_menu_interactive();

    if (shown && msg_id == WM_LBUTTONUP && !ImGui::IsAnyItemHovered() && !ImGui::IsAnyItemFocused() && !ImGui::IsAnyItemActive())
    {
        ImGuiIO &io = ImGui::GetIO();
        io.MouseDrawCursor = false;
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

void init_ui(ID3D11Device* p_device, ID3D11DeviceContext* p_context)
{
    DWORD thread_id = resolve_hook_thread_id(g_hwnd);
    oWndProc = SetWindowsHookExA(WH_GETMESSAGE, &WndProc, GetModuleHandleA(nullptr), thread_id);
    if (oWndProc == 0)
        FR_ERROR("SetWindowsHookExA failed");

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
    ImGui_ImplDX11_Init(p_device, p_context);
}

void destroy_ui()
{
    if (oWndProc)
        UnhookWindowsHookEx(oWndProc);
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
}

static void SliderDifficultySetting(DifficultySetting *p, const char *help_desc = nullptr)
{
    IM_ASSERT(p != 0);
    const float fs = ImGui::GetFontSize();

    ImGui::PushID(p->label);
    if (ImGui::Checkbox("", &p->enabled))
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    show_item_tooltip("Centang untuk mengunci nilai ini secara lokal.", true);
    ImGui::SameLine(0.0f, 8.0f);

    if (!p->enabled)
    {
        ImGui::BeginDisabled();
        ui_slider_float("##diff_val", &p->value, .0f, 11.0f, p->fmt, 0, get_scaled_item_width(fs * 7.6f));
        ImGui::EndDisabled();
    }
    else
    {
        ui_slider_float("##diff_val", &p->value, .0f, 11.0f, p->fmt, 0, get_scaled_item_width(fs * 7.6f));
    }
    ImGui::PopID();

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

    if (lazer_hide_effectively_active())
    {
        if (g_lazer_menu_open || prev_menu_open)
            clear_imgui_nav_focus();
        g_lazer_menu_open = false;
        prev_menu_open = false;
        pending_focus_sidebar = false;
        pending_focus_content = false;
        return;
    }

    if (g_lazer_menu_open && !prev_menu_open)
        pending_focus_sidebar = true;
    prev_menu_open = g_lazer_menu_open;

    ImGui::PushFont(font);
    const float fs = ImGui::GetFontSize();
    const ImVec2 disp = ImGui::GetIO().DisplaySize;

    const bool diff_active = ar_setting.enabled || cs_setting.enabled || od_setting.enabled || dr_setting.enabled;
    const bool replay_active = cfg_replay_enabled || cfg_replay_mimic_style || g_replay_motion.is_recording();

    ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Once);
    if (g_lazer_menu_open)
    {
        const float max_w = (disp.x > 260.0f) ? (disp.x - 24.0f) : (fs * 46.0f);
        const float target_w = ImClamp(fs * 48.0f, 520.0f, ImMax(520.0f, max_w));
        ImGui::SetNextWindowSize(ImVec2(target_w, 0.0f), ImGuiCond_Always);
    }

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui_theme::bg_window);
    ImGui::PushStyleColor(ImGuiCol_Border, ui_theme::border_card);
    ImGui::Begin("Freedom", 0, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    // Clamp window inside viewport so font-size changes never push it off-screen.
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
        ImGui::TextColored(ui_theme::accent_active, "FREEDOM LAZER");
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        ImGui::TextColored(ui_theme::text_secondary, "%s", song_name_u8);

        ImGui::Dummy(ImVec2(0.0f, 1.0f));
        if (ImGui::Button(g_lazer_menu_open ? "Tutup Menu" : "Buka Menu"))
        {
            g_lazer_menu_open = !g_lazer_menu_open;
            if (!g_lazer_menu_open)
                clear_imgui_nav_focus();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("(F7/Ins: Hide)");

        if (diff_active || cfg_aimbot_lock || cfg_relax_lock || cfg_timewarp_enabled || replay_active || cfg_pp_counter_enabled)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("|");
            if (diff_active)                { ImGui::SameLine(); draw_status_pill("DIFF", true, true); }
            if (cfg_aimbot_lock)            { ImGui::SameLine(); draw_status_pill("AIM", true, aimbot_found, "AIM:ERR"); }
            if (cfg_relax_lock)             { ImGui::SameLine(); draw_status_pill("RX", true, relax_found, "RX:ERR"); }
            if (cfg_timewarp_enabled)       { ImGui::SameLine(); draw_status_pill("TW", true, timewarp_found, "TW:ERR"); }
            if (replay_active)              { ImGui::SameLine(); draw_status_pill("RP", true, true); }
            if (cfg_pp_counter_enabled)     { ImGui::SameLine(); draw_status_pill("PP", true, true); }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor(2);

    if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
    {
        g_lazer_menu_open = !g_lazer_menu_open;
        if (!g_lazer_menu_open)
            clear_imgui_nav_focus();
    }

    if (g_lazer_menu_open)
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

        const auto inactive_tab = [&](const char *tab_name, const char *reason = "Hook gagal dipasang (cek tab Debug -> Log).")
        {
            bool dummy_focused = false;
            draw_sidebar_nav_item(tab_name, false, false, true, reason, dummy_focused);
        };

        update_tab("Difficulty", MenuTab::Difficulty, diff_active);
        relax_found    ? update_tab("Relax",    MenuTab::Relax,    cfg_relax_lock)       : inactive_tab("Relax");
        aimbot_found   ? update_tab("Aimbot",   MenuTab::Aimbot,   cfg_aimbot_lock)      : inactive_tab("Aimbot");
        timewarp_found ? update_tab("Timewarp", MenuTab::Timewarp, cfg_timewarp_enabled) : inactive_tab("Timewarp");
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

        // Pressing Esc when no popup or active widget edit is open returns cleanly to the Sidebar.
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
            draw_tab_header("Difficulty", "Ubah AR, CS, OD, atau HP Drain beatmap secara lokal di osu!lazer. Centang kotak kiri untuk mengunci.", diff_active ? "LOCKED" : nullptr, diff_active);
            if (begin_section_card("##diff_card_lazer", "Parameter Beatmap"))
            {
                SliderDifficultySetting(&ar_setting, "Approach Rate (AR): kecepatan muncul & menyusutnya approach circle.");
                SliderDifficultySetting(&cs_setting, "Circle Size (CS): ukuran lingkaran (angka lebih kecil = lingkaran lebih besar).");
                SliderDifficultySetting(&od_setting, "Overall Difficulty (OD): ketatnya jendela akurasi 300/100/50.");
                SliderDifficultySetting(&dr_setting, "HP Drain (DR): kecepatan berkurangnya bar darah saat bermain.");
            }
            end_section_card();
        }
        else if (selected_tab == MenuTab::Relax)
        {
            draw_tab_header("Relax", "Otomatis mengeksekusi hit sesuai ritme beatmap pada osu!lazer.", cfg_relax_lock ? "AKTIF" : "OFF", cfg_relax_lock);

            if (begin_section_card("##rx_lazer_main", "Kontrol Utama", cfg_relax_lock ? "ON" : "OFF", cfg_relax_lock))
            {
                if (ImGui::Checkbox("Enable Relax", &cfg_relax_lock))
                {
                    if (!cfg_relax_lock)
                        relax_lazer_release_key();
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                }
                draw_help_marker("Aktifkan/matikan fitur auto-hit Relax di osu!lazer.");
                ImGui::SameLine();
                if (ImGui::Checkbox("Check Cursor Position", &cfg_relax_check_pos))
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                draw_help_marker("Hanya mengetuk saat kursor berada di dalam lingkaran.\nMatikan untuk mode pure timing-assist.");

                if (ImGui::Checkbox("Auto-Hold Sliders & Spinners", &cfg_relax_hold_sliders))
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                draw_help_marker("Menahan tracking slider & tombol spinner secara otomatis ketika Relax aktif.");
                ImGui::SameLine();
                if (ImGui::Checkbox("Simulate Key Overlay", &cfg_relax_key_sim_lazer))
                {
                    if (!cfg_relax_key_sim_lazer)
                        relax_lazer_release_key();
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                }
                draw_help_marker("Mengirim ketukan K1/K2 agar Key Overlay osu!lazer ikut menyala natural sesuai pola SingleTap/Alternate.");

                const char disp_k = g_lazer_relax_last_key ? g_lazer_relax_last_key : (cfg_relax_lazer_left[0] ? cfg_relax_lazer_left[0] : 'Z');
                ImGui::TextColored(ui_theme::text_disabled, "Target Off: %+.1f ms | Last Hit: %+.1f ms | Key: %c | Hits: %d",
                    g_lazer_relax_offset_ms, g_lazer_relax_last_hit_toff, disp_k, (int)g_lazer_relax_hit_seq);
            }
            end_section_card();

            draw_relax_shared_settings_ui(true, cfg_relax_lazer_left, cfg_relax_lazer_right);
        }
        else if (selected_tab == MenuTab::Aimbot)
        {
            draw_tab_header("Aimbot", "Auto-aim bergaya pen tablet untuk osu!lazer (halus di map pelan & snappy di jump cepat).", cfg_aimbot_lock ? "AKTIF" : "OFF", cfg_aimbot_lock);

            int cols1 = 1;
            const bool tbl1 = begin_responsive_grid("##aim_grid_top", two_col_min, cols1);
            if (begin_section_card("##aim_card_main", "Kontrol Utama & Lintasan", cfg_aimbot_lock ? "ON" : "OFF", cfg_aimbot_lock))
            {
                if (ImGui::Checkbox("Enable Aimbot", &cfg_aimbot_lock))
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                draw_help_marker("Aktifkan/matikan auto-aim kursor pada osu!lazer.");

                ui_slider_float("##fraction_modifier", &cfg_fraction_modifier, .01f, 5.f, "Cursor Delay: %.2f");
                draw_help_marker("Mengatur kehalusan & kecepatan pendekatan kursor ke circle:\n- 0.20 - 0.50: cepat & snappy\n- 0.80 - 2.00: mengalir halus seimbang\n- 3.00 - 5.00: mengalir sangat halus mengikuti approach circle di map pelan");

                ui_slider_float("##aimbot_arc", &cfg_aimbot_arc_strength, 0.0f, 0.25f, "Curve Strength: %.2f");
                draw_help_marker("Besar lengkungan alami mengikuti poros pergelangan tangan.\nRekomendasi pen tablet: 0.08 - 0.16.");

                ui_slider_float("##aimbot_offset", &cfg_aimbot_random_offset, 0.0f, 25.0f, "Random Offset: %.1f");
                draw_help_marker("Acakan titik mendarat di dalam lingkaran agar tidak selalu tepat di pixel tengah.\nRekomendasi: 5.0 - 9.0.");

                draw_aimbot_natural_preset_button();
            }
            end_section_card();

            next_responsive_grid_cell(tbl1, 1);

            if (begin_section_card("##aim_card_device", "Perangkat & Gaya Gerak"))
            {
                draw_aimbot_tablet_settings_ui();
            }
            end_section_card();
            end_responsive_grid(tbl1);

            int cols2 = 1;
            const bool tbl2 = begin_responsive_grid("##aim_grid_bot", two_col_min, cols2);
            if (begin_section_card("##aim_card_spin", "Spinner", cfg_spins_per_minute > 0 ? "ON" : "OFF", cfg_spins_per_minute > 0))
            {
                draw_aimbot_spinner_settings_ui();
            }
            end_section_card();

            next_responsive_grid_cell(tbl2, 1);

            if (begin_section_card("##aim_card_idle", "Idle Wander Bot", cfg_aimbot_idle_wander ? "ON" : "OFF", cfg_aimbot_idle_wander))
            {
                draw_aimbot_idle_settings_ui();
            }
            end_section_card();
            end_responsive_grid(tbl2);

            if (begin_section_card("##aim_card_tel", "Telemetri Live"))
            {
                ImGui::TextColored(ui_theme::text_disabled, "Target: (%.1f, %.1f) | Tgt: %d | tOff: %.0f ms",
                    g_lazer_debug_tx, g_lazer_debug_ty, g_lazer_debug_count, g_lazer_debug_time_off);
                ImGui::TextColored(ui_theme::text_disabled, "Ovr: %d (%.0f, %.0f) | Mov: %d | Upd: %d | Aply: %d",
                    (int)g_lazer_aim_override, g_lazer_aim_vec2[0], g_lazer_aim_vec2[1],
                    g_lazer_debug_move_count, g_lazer_cursor_update_count, g_lazer_cursor_apply_count);
            }
            end_section_card();
        }
        else if (selected_tab == MenuTab::Timewarp)
        {
            draw_tab_header("Timewarp", "Ubah kecepatan pemutaran gameplay osu!lazer secara dinamis.", cfg_timewarp_enabled ? "AKTIF" : "OFF", cfg_timewarp_enabled);
            if (begin_section_card("##tw_card_lazer", "Kontrol Kecepatan"))
            {
                if (ImGui::Checkbox("Enable Timewarp", &cfg_timewarp_enabled))
                    ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
                draw_help_marker("Aktifkan pengubah kecepatan gameplay Timewarp.");

                double tw_rate = ImClamp(cfg_timewarp_playback_rate / 100.0, 0.1, 2.0);
                if (ui_slider_double("##timewarp_scale", &tw_rate, 0.1, 2.0, "Timewarp Scale: %.2lf", 0.05))
                    cfg_timewarp_playback_rate = tw_rate * 100.0;
                draw_help_marker("Skala kecepatan: < 1.0 lebih lambat, 1.0 normal, > 1.0 lebih cepat.");

                ImGui::Dummy(ImVec2(0.0f, 2.0f));
                ImGui::TextColored(ui_theme::text_secondary, "Preset Cepat:");
                static const double preset_vals[] = { 0.50, 0.75, 1.00, 1.25, 1.50, 2.00 };
                static const char *const preset_lbls[] = { "0.50x", "0.75x", "1.00x", "1.25x", "1.50x", "2.00x" };
                draw_preset_chips_double("tw_lazer", &tw_rate, preset_vals, preset_lbls, 6);
                cfg_timewarp_rate_lazer = tw_rate;
            }
            end_section_card();
        }
        else if (selected_tab == MenuTab::Replay)
        {
            draw_tab_header("Replay", "Deteksi & catat otomatis gerakan kursor replay orang (.frec/.csv), putar ulang di map sama, atau tiru gayanya.", replay_active ? "AKTIF" : nullptr, replay_active);
            draw_replay_recorder_shared_ui(true);
        }
        else if (selected_tab == MenuTab::Mods)
        {
            draw_tab_header("Mods", "Pengaturan mod visual dan skor lokal.");
            if (begin_section_card("##mods_lazer_empty", "Status"))
            {
                ImGui::TextColored(ui_theme::text_secondary, "Opsi Mods (Unmod Flashlight / Hidden / Score Multiplier) saat ini hanya tersedia pada build osu! legacy.");
            }
            end_section_card();
        }
        else if (selected_tab == MenuTab::Misc)
        {
            draw_tab_header("Misc", "Pengaturan ukuran huruf menu, pelepasan DLL, dan Live PP Counter (tosu).");

            int cols = 1;
            const bool tbl = begin_responsive_grid("##misc_lazer_grid", two_col_min, cols);
            if (begin_section_card("##misc_lazer_app", "Tampilan & Aplikasi"))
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
                draw_help_marker("Otomatis menyembunyikan bar & menu Freedom saat mulai bermain lagu (muncul lagi saat Pause / keluar ke Menu).\nGunakan F7 atau Insert untuk hide/show manual tanpa bentrok Fullscreen (F11).");

                ImGui::Dummy(ImVec2(0.0f, 4.0f));
                if (ImGui::Button("Unload DLL"))
                    unload_dll();
                draw_help_marker("Melepas Freedom dari proses osu!lazer dengan aman tanpa menutup game.");
            }
            end_section_card();

            next_responsive_grid_cell(tbl, 1);

            if (begin_section_card("##misc_lazer_pp", "Live PP Counter (tosu)", cfg_pp_counter_enabled ? "ON" : "OFF", cfg_pp_counter_enabled))
            {
                draw_pp_settings_ui();
            }
            end_section_card();
            end_responsive_grid(tbl);
        }
        else if (selected_tab == MenuTab::About)
        {
            draw_tab_header("About", "Informasi versi Freedom untuk osu!lazer.");
            if (begin_section_card("##about_lazer", "Freedom Overlay"))
            {
                ImGui::TextColored(ui_theme::accent_active, "Ciremun's Freedom %s (osu!lazer)", FR_VERSION);
                ImGui::TextColored(ui_theme::text_secondary, "Navigasi keyboard penuh & tata letak kartu modern.");
            }
            end_section_card();
        }
        ImGui::EndChild(); // tab_content
        ImGui::PopStyleColor(2);

        ImGui::Dummy(ImVec2(0.0f, 2.0f));
        draw_footer_nav_hints(nav_zone, "F7/Ins");
    }

    ImGui::End(); // Freedom
    ImGui::PopStyleColor(2);
    ImGui::PopFont();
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
            ImGui::TextWrapped("Config Path: %s", ImGui::GetIO().IniFilename ? ImGui::GetIO().IniFilename : "(null)");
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

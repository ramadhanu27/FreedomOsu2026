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

static bool lazer_hide_effectively_active()
{
    if (!cfg_mod_menu_visible)
        return true;
    if (cfg_auto_hide_in_game && is_lazer_gameplay_active() && !g_lazer_gameplay_menu_peek)
        return true;
    return false;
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

static inline DWORD FindMessageLoopThread(DWORD processID) {
    DWORD threadID = 0;

    HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (hSnapshot == INVALID_HANDLE_VALUE)
        return 0;

    THREADENTRY32 te;
    te.dwSize = sizeof(THREADENTRY32);

    if (Thread32First(hSnapshot, &te)) {
        do {
            if (te.th32OwnerProcessID == processID) {
                if (PostThreadMessage(te.th32ThreadID, WM_NULL, 0, 0)) {
                    threadID = te.th32ThreadID;
                    break;
                }
            }
        } while (Thread32Next(hSnapshot, &te));
    }

    CloseHandle(hSnapshot);
    return threadID;
}

extern LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
LRESULT CALLBACK WndProc(int code, WPARAM wparam, LPARAM lparam)
{
    if (code < 0)
        return CallNextHookEx(oWndProc, code, wparam, lparam);

    MSG *message = (MSG *)lparam;

    if (wparam == PM_REMOVE)
    {
        const bool is_hide_key = (message->wParam == VK_F7 || message->wParam == VK_INSERT) &&
                                 (message->message == WM_KEYDOWN || message->message == WM_SYSKEYDOWN ||
                                  message->message == WM_KEYUP || message->message == WM_SYSKEYUP);
        if (ImGui_ImplWin32_WndProcHandler(message->hwnd, message->message, message->wParam, message->lParam) || is_hide_key)
        {
            message->message = WM_NULL;
            return CallNextHookEx(oWndProc, code, wparam, lparam);
        }
    }

    if (!lazer_hide_effectively_active() && message->message == WM_LBUTTONUP && !ImGui::IsAnyItemHovered() && !ImGui::IsAnyItemFocused() && !ImGui::IsAnyItemActive())
    {
        ImGuiIO &io = ImGui::GetIO();
        io.MouseDrawCursor = false;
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
        ImFont *f = io.Fonts->AddFontFromMemoryCompressedBase85TTF(victor_mono_font_compressed_data_base85, (float)size, &config);
        if (size == cfg_font_size)
            font = f;
    }
    if (!font && io.Fonts->Fonts.Size > 0)
        font = io.Fonts->Fonts.back();
}

void init_ui(ID3D11Device* p_device, ID3D11DeviceContext* p_context)
{
    DWORD thread_id = g_hwnd ? GetWindowThreadProcessId(g_hwnd, nullptr) : 0;
    if (thread_id == 0)
        thread_id = FindMessageLoopThread(GetCurrentProcessId());
    if (thread_id == 0)
        FR_ERROR("FindMessageLoopThread failed");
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
    float step = (range <= 15.0f) ? 0.1f : 1.0f;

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

static void SliderDifficultySetting(DifficultySetting *p, const char *help_desc = nullptr)
{
    IM_ASSERT(p != 0);
    ImGui::PushID(p->fmt);
    if (!p->enabled)
    {
        ImGui::BeginDisabled();
        SliderFloat("", &p->value, .0f, 11.0f, p->fmt);
        ImGui::EndDisabled();
    }
    else
    {
        SliderFloat("", &p->value, .0f, 11.0f, p->fmt);
        if (ImGui::IsItemDeactivatedAfterEdit())
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    }
    ImGui::PopID(); // PushID(p->fmt)
    ImGui::SameLine();
    ImGui::PushID(p->label);
    if (ImGui::Checkbox("", &p->enabled))
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    ImGui::PopID(); // PushID(p->label)
    if (help_desc)
        draw_help_marker(help_desc);
    ImGui::Dummy(ImVec2(0.0f, 5.0f));
}

void update_ui()
{
    static bool menu_open = false;

    if (lazer_hide_effectively_active())
    {
        menu_open = false;
        return;
    }

    ImGui::PushFont(font);

    ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Once);
    ImGui::Begin("Freedom", 0, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize);

    ImGui::TextColored(ImVec4(1.00f, 0.45f, 0.70f, 1.00f), "FREEDOM LAZER");
    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();
    ImGui::Text("%s", song_name_u8);

    if (ImGui::Button(menu_open ? "Tutup Menu" : "Buka Menu"))
        menu_open = !menu_open;
    ImGui::SameLine();
    ImGui::TextDisabled("(F7 / Ins: Hide)");

    if (ar_setting.enabled || cs_setting.enabled || od_setting.enabled || dr_setting.enabled || cfg_timewarp_enabled || cfg_relax_lock || cfg_aimbot_lock || cfg_pp_counter_enabled)
    {
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        if (ar_setting.enabled || cs_setting.enabled || od_setting.enabled || dr_setting.enabled)
        {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(1.00f, 0.45f, 0.70f, 1.00f), "[DIFF]");
        }
        if (cfg_aimbot_lock)
        {
            ImGui::SameLine();
            ImGui::TextColored(aimbot_found ? ImVec4(1.00f, 0.45f, 0.70f, 1.00f) : LOG_ERROR, aimbot_found ? "[AIM]" : "[AIM:ERR]");
        }
        if (cfg_relax_lock)
        {
            ImGui::SameLine();
            ImGui::TextColored(relax_found ? ImVec4(1.00f, 0.45f, 0.70f, 1.00f) : LOG_ERROR, relax_found ? "[RX]" : "[RX:ERR]");
        }
        if (cfg_timewarp_enabled)
        {
            ImGui::SameLine();
            ImGui::TextColored(timewarp_found ? ImVec4(1.00f, 0.45f, 0.70f, 1.00f) : LOG_ERROR, timewarp_found ? "[TW]" : "[TW:ERR]");
        }
        if (cfg_pp_counter_enabled)
        {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(1.00f, 0.45f, 0.70f, 1.00f), "[PP]");
        }
    }

    if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
        menu_open = !menu_open;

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
        ImGui::Begin("##freedom_lazer_menu", 0, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize);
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

        const auto inactive_tab = [](const char *tab_name, const char *reason = "Hook gagal dipasang (cek tab Debug -> Log).")
        {
            ImGui::BeginDisabled();
            ImGui::PushStyleColor(ImGuiCol_Text, LOG_ERROR);
            ImGui::Selectable(tab_name, false);
            ImGui::PopStyleColor();
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", reason);
        };

        bool highlight_difficulty = ar_setting.enabled || cs_setting.enabled || od_setting.enabled || dr_setting.enabled;
        update_tab("Difficulty", MenuTab::Difficulty, highlight_difficulty);

        relax_found ? update_tab("Relax",  MenuTab::Relax, cfg_relax_lock)  : inactive_tab("Relax");
        aimbot_found ? update_tab("Aimbot", MenuTab::Aimbot, cfg_aimbot_lock) : inactive_tab("Aimbot");
        timewarp_found ? update_tab("Timewarp", MenuTab::Timewarp, cfg_timewarp_enabled) : inactive_tab("Timewarp");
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
            draw_tab_subtitle("Ubah AR, CS, OD, atau HP Drain beatmap secara lokal di osu!lazer. Centang kotak di kanan untuk mengunci nilai.");
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetFontSize() * .25f, ImGui::GetFontSize() * .25f));
            SliderDifficultySetting(&ar_setting, "Approach Rate (AR): kecepatan muncul & menyusutnya approach circle.");
            SliderDifficultySetting(&cs_setting, "Circle Size (CS): ukuran lingkaran (angka lebih kecil = lingkaran lebih besar).");
            SliderDifficultySetting(&od_setting, "Overall Difficulty (OD): ketatnya jendela akurasi 300/100/50.");
            SliderDifficultySetting(&dr_setting, "HP Drain (DR): kecepatan berkurangnya bar darah saat bermain.");
            ImGui::PopStyleVar();
        }
        if (selected_tab == MenuTab::Relax)
        {
            draw_tab_subtitle("Otomatis mengeksekusi hit sesuai ritme beatmap pada osu!lazer. Arahkan mouse ke (?) untuk panduan tiap opsi.");
            if (ImGui::Checkbox("Enable", &cfg_relax_lock))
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

            draw_relax_shared_settings_ui(true, cfg_relax_lazer_left, cfg_relax_lazer_right);

            ImGui::Dummy(ImVec2(.0f, 4.f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            const char disp_k = g_lazer_relax_last_key ? g_lazer_relax_last_key : (cfg_relax_lazer_left[0] ? cfg_relax_lazer_left[0] : 'Z');
            ImGui::TextWrapped("Target Off: %+.1f ms | Last Hit: %+.1f ms | Key: %c | Hits: %d",
                g_lazer_relax_offset_ms, g_lazer_relax_last_hit_toff, disp_k, (int)g_lazer_relax_hit_seq);
            ImGui::PopStyleColor();
        }
        if (selected_tab == MenuTab::Aimbot)
        {
            draw_tab_subtitle("Auto-aim bergaya pen tablet untuk osu!lazer (mengalir halus di map pelan & otomatis snappy di jump cepat).");
            if (ImGui::Checkbox("Enable", &cfg_aimbot_lock))
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            draw_help_marker("Aktifkan/matikan auto-aim kursor pada osu!lazer.");
            ImGui::Dummy(ImVec2(0.0f, 5.0f));
            SliderFloat("##fraction_modifier", &cfg_fraction_modifier, .01f, 5.f, "Cursor Delay: %.2f");
            if (ImGui::IsItemDeactivatedAfterEdit())
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            draw_help_marker("Mengatur kehalusan & kecepatan pendekatan kursor ke circle:\n- 0.20 - 0.50: cepat & snappy\n- 0.80 - 2.00: mengalir halus seimbang\n- 3.00 - 5.00: mengalir sangat halus mengikuti approach circle di map pelan");
            ImGui::Dummy(ImVec2(0.0f, 0.5f));
            draw_aimbot_spinner_settings_ui();
            ImGui::Dummy(ImVec2(0.0f, 5.0f));
            draw_aimbot_idle_settings_ui();
            ImGui::Dummy(ImVec2(.0f, .5f));
            SliderFloat("##aimbot_arc", &cfg_aimbot_arc_strength, 0.0f, 0.25f, "Curve Strength: %.2f");
            if (ImGui::IsItemDeactivatedAfterEdit())
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            draw_help_marker("Besar lengkungan alami mengikuti poros pergelangan tangan.\nRekomendasi pen tablet: 0.08 - 0.16.");
            ImGui::Dummy(ImVec2(.0f, .5f));
            SliderFloat("##aimbot_offset", &cfg_aimbot_random_offset, 0.0f, 25.0f, "Random Offset: %.1f");
            if (ImGui::IsItemDeactivatedAfterEdit())
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            draw_help_marker("Acakan titik mendarat di dalam lingkaran agar tidak selalu tepat di pixel tengah.\nRekomendasi: 5.0 - 9.0.");
            ImGui::Dummy(ImVec2(0.0f, 5.0f));
            draw_aimbot_tablet_settings_ui();
            ImGui::Dummy(ImVec2(.0f, 4.f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("Target: (%.1f, %.1f) | Tgt: %d | tOff: %.0fms",
                g_lazer_debug_tx, g_lazer_debug_ty, g_lazer_debug_count, g_lazer_debug_time_off);
            ImGui::TextWrapped("Ovr: %d (%.0f,%.0f) | Mov: %d | Upd: %d | Aply: %d",
                (int)g_lazer_aim_override, g_lazer_aim_vec2[0], g_lazer_aim_vec2[1],
                g_lazer_debug_move_count, g_lazer_cursor_update_count, g_lazer_cursor_apply_count);
            ImGui::PopStyleColor();
        }
        if (selected_tab == MenuTab::Timewarp)
        {
            draw_tab_subtitle("Ubah kecepatan pemutaran gameplay osu!lazer secara dinamis.");
            if (ImGui::Checkbox("Enable", &cfg_timewarp_enabled))
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            draw_help_marker("Aktifkan pengubah kecepatan gameplay Timewarp.");
            ImGui::Dummy(ImVec2(0.0f, 5.0f));
            static double p_min = 0.1;
            static double p_max = 2.0;
            static double timewarp_playback_rate = cfg_timewarp_playback_rate / 100.0;
            cfg_timewarp_rate_lazer = timewarp_playback_rate;
            ImGui::PushItemWidth(ImGui::GetFontSize() * 13.5f);
            if (ImGui::SliderScalar("##timewarp_scale", ImGuiDataType_Double, &timewarp_playback_rate, &p_min, &p_max, "Timewarp Scale: %.2lf"))
            {
                cfg_timewarp_playback_rate = timewarp_playback_rate * 100.0;
                cfg_timewarp_rate_lazer = timewarp_playback_rate;
            }
            ImGui::PopItemWidth();
            if (ImGui::IsItemDeactivatedAfterEdit())
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            ImGui::SameLine();
            if (ImGui::Button("-##tw_minus"))
            {
                timewarp_playback_rate = (timewarp_playback_rate - 0.05 > p_min) ? (timewarp_playback_rate - 0.05) : p_min;
                cfg_timewarp_playback_rate = timewarp_playback_rate * 100.0;
                cfg_timewarp_rate_lazer = timewarp_playback_rate;
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            }
            ImGui::SameLine();
            if (ImGui::Button("+##tw_plus"))
            {
                timewarp_playback_rate = (timewarp_playback_rate + 0.05 < p_max) ? (timewarp_playback_rate + 0.05) : p_max;
                cfg_timewarp_playback_rate = timewarp_playback_rate * 100.0;
                cfg_timewarp_rate_lazer = timewarp_playback_rate;
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            }
            draw_help_marker("Skala kecepatan: < 1.0 lebih lambat, 1.0 normal, > 1.0 lebih cepat.");
        }
        if (selected_tab == MenuTab::Replay)
        {
            draw_tab_subtitle("Deteksi & catat otomatis gerakan kursor replay orang (.frec/.csv), putar ulang di map sama, atau tiru gayanya di Aimbot.");
            draw_replay_recorder_shared_ui(true);
        }
        if (selected_tab == MenuTab::Mods)
        {
            draw_tab_subtitle("Opsi Mods belum tersedia pada build osu!lazer (khusus osu! legacy).");
        }
        if (selected_tab == MenuTab::Misc)
        {
            draw_tab_subtitle("Pengaturan ukuran huruf menu, pelepasan DLL, dan Live PP Counter (tosu).");
            static char preview_font_size[16] = {0};
            stbsp_snprintf(preview_font_size, 16, "Font Size: %dpx", (int)ImGui::GetFontSize());
            ImGui::PushItemWidth(ImGui::GetFontSize() * 16.f);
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
            draw_help_marker("Otomatis menyembunyikan bar & menu Freedom saat mulai bermain lagu (muncul lagi saat Pause / keluar ke Menu).\nGunakan F7 atau Insert untuk hide/show manual tanpa bentrok Fullscreen (F11).");
            ImGui::Dummy(ImVec2(.0f, 10.f));
            if (ImGui::Button("Unload DLL"))
                unload_dll();
            draw_help_marker("Melepas Freedom dari proses osu!lazer dengan aman tanpa menutup game.");
            ImGui::Dummy(ImVec2(.0f, 8.f));
            ImGui::Separator();
            draw_pp_settings_ui();
            ImGui::Dummy(ImVec2(.0f, 5.f));
        }
        if (selected_tab == MenuTab::About)
        {
            draw_tab_subtitle("Informasi versi Freedom untuk osu!lazer.");
            ImGui::Text("Ciremun's Freedom " FR_VERSION);
        }
        ImGui::EndChild(); // tab_content
        ImGui::End(); // freedom_lazer_menu
    }
    ImGui::PopFont();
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
                ImGui::EndTabItem(); // Log
            }
            if (ImGui::BeginTabItem("Game"))
            {
                ImGui::PopStyleVar();
                ImGui::BeginChild("##debug_game", ImVec2(.0f, -30.f));
                ImGui::TextWrapped("Config Path: %s", ImGui::GetIO().IniFilename);
                ImGui::EndChild(); // debug_game
                ImGui::EndTabItem(); // Game
            }
            ImGui::EndTabBar(); // ##debug_tabs
        }
        else
            ImGui::PopStyleVar(); // FramePadding
        ImGui::End(); // Debug
        ImGui::PopFont(); // font
        if (!cfg_show_debug_log)
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    }
}

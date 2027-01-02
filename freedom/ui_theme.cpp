#include "ui/ui_theme.h"
#include "ui/config.h"
#include "ui/font.h"
#include "stb_sprintf.h"

#include <tlhelp32.h>
#include <cmath>
#include <cstring>

extern ImFont *font;

namespace ui_theme
{
    const ImVec4 bg_window       = ImVec4(0.067f, 0.071f, 0.098f, 0.96f);
    const ImVec4 bg_header       = ImVec4(0.090f, 0.094f, 0.129f, 0.98f);
    const ImVec4 bg_sidebar      = ImVec4(0.078f, 0.082f, 0.114f, 0.98f);
    const ImVec4 bg_card         = ImVec4(0.110f, 0.114f, 0.157f, 0.96f);
    const ImVec4 bg_card_header  = ImVec4(0.137f, 0.133f, 0.188f, 0.92f);
    const ImVec4 bg_frame        = ImVec4(0.149f, 0.153f, 0.212f, 1.00f);
    const ImVec4 bg_frame_hover  = ImVec4(0.204f, 0.204f, 0.278f, 1.00f);
    const ImVec4 bg_frame_active = ImVec4(0.263f, 0.239f, 0.341f, 1.00f);
    const ImVec4 border_subtle   = ImVec4(0.235f, 0.227f, 0.314f, 0.62f);
    const ImVec4 border_card     = ImVec4(0.275f, 0.255f, 0.365f, 0.72f);
    const ImVec4 accent          = ImVec4(0.910f, 0.360f, 0.590f, 1.00f);
    const ImVec4 accent_hover    = ImVec4(0.965f, 0.478f, 0.686f, 1.00f);
    const ImVec4 accent_active   = ImVec4(1.000f, 0.580f, 0.761f, 1.00f);
    const ImVec4 accent_soft     = ImVec4(0.910f, 0.360f, 0.590f, 0.22f);
    const ImVec4 accent_nav      = ImVec4(1.000f, 0.520f, 0.725f, 0.95f);
    const ImVec4 text_primary    = ImVec4(0.945f, 0.949f, 0.973f, 1.00f);
    const ImVec4 text_secondary  = ImVec4(0.729f, 0.745f, 0.812f, 1.00f);
    const ImVec4 text_disabled   = ImVec4(0.467f, 0.478f, 0.553f, 1.00f);
    const ImVec4 ok              = ImVec4(0.380f, 0.870f, 0.560f, 1.00f);
    const ImVec4 warn            = ImVec4(0.980f, 0.740f, 0.340f, 1.00f);
    const ImVec4 err             = ImVec4(0.953f, 0.322f, 0.380f, 1.00f);
} // namespace ui_theme

bool g_swallowed_vk[256] = { false };

bool is_nav_vk(WPARAM vk)
{
    switch (vk)
    {
        case VK_UP:
        case VK_DOWN:
        case VK_LEFT:
        case VK_RIGHT:
        case VK_RETURN:
        case VK_SPACE:
        case VK_TAB:
        case VK_ESCAPE:
        case VK_PRIOR:
        case VK_NEXT:
        case VK_HOME:
        case VK_END:
            return true;
        default:
            return false;
    }
}

bool should_swallow_nav_msg(const MSG *msg, bool menu_interactive)
{
    if (!msg || !menu_interactive)
        return false;
    if (msg->wParam >= 256)
        return false;
    const bool is_down = (msg->message == WM_KEYDOWN || msg->message == WM_SYSKEYDOWN);
    if (!is_down)
        return false;

    const ImGuiIO &io = ImGui::GetIO();
    if (io.WantTextInput)
    {
        // Keep Alt+Tab / system shortcuts safe while swallowing typed text & editing keys.
        if (msg->wParam == VK_MENU || msg->wParam == VK_LMENU || msg->wParam == VK_RMENU ||
            msg->wParam == VK_CONTROL || msg->wParam == VK_LCONTROL || msg->wParam == VK_RCONTROL ||
            msg->wParam == VK_SHIFT || msg->wParam == VK_LSHIFT || msg->wParam == VK_RSHIFT)
            return false;
        return true;
    }

    return is_nav_vk(msg->wParam);
}

void handle_swallowed_keyup(UINT msg, WPARAM vk)
{
    if (vk < 256 && (msg == WM_KEYUP || msg == WM_SYSKEYUP))
        g_swallowed_vk[vk] = false;
}

void enable_imgui_keyboard_nav()
{
    ImGuiIO &io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
}

void clear_imgui_nav_focus()
{
    if (!ImGui::GetCurrentContext())
        return;
    ImGui::ClearActiveID();
    ImGui::SetWindowFocus(nullptr);
    ImGuiIO &io = ImGui::GetIO();
    io.MouseDrawCursor = false;
    ImGui::ClosePopupsOverWindow(nullptr, false);
}

void apply_font_size_metrics(int font_size)
{
    ImGuiStyle &style = ImGui::GetStyle();
    const float fs = ImClamp((float)font_size, 18.0f, 40.0f);
    style.ScrollbarSize = ImClamp(fs * 0.52f, 10.0f, 20.0f);
    style.GrabMinSize = ImClamp(fs * 0.55f, 12.0f, 22.0f);
}

DWORD resolve_hook_thread_id(HWND hwnd)
{
    DWORD thread_id = hwnd ? GetWindowThreadProcessId(hwnd, nullptr) : 0;
    if (thread_id != 0)
        return thread_id;

    const DWORD process_id = GetCurrentProcessId();
    HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (hSnapshot != INVALID_HANDLE_VALUE)
    {
        THREADENTRY32 te;
        te.dwSize = sizeof(THREADENTRY32);
        if (Thread32First(hSnapshot, &te))
        {
            do
            {
                if (te.th32OwnerProcessID == process_id)
                {
                    if (PostThreadMessage(te.th32ThreadID, WM_NULL, 0, 0))
                    {
                        thread_id = te.th32ThreadID;
                        break;
                    }
                }
            } while (Thread32Next(hSnapshot, &te));
        }
        CloseHandle(hSnapshot);
    }

    return thread_id ? thread_id : GetCurrentThreadId();
}

void init_imgui_styles()
{
    enable_imgui_keyboard_nav();

    ImGui::StyleColorsDark();
    ImGuiStyle &style = ImGui::GetStyle();
    style.WindowTitleAlign = ImVec2(0.5f, 0.5f);
    style.WindowPadding = ImVec2(12.f, 10.f);
    style.WindowRounding = 10.f;
    style.ChildRounding = 8.f;
    style.FrameRounding = 6.f;
    style.PopupRounding = 8.f;
    style.TabRounding = 6.f;
    style.ScrollbarRounding = 6.f;
    style.GrabRounding = 5.f;
    style.FramePadding = ImVec2(9.f, 5.f);
    style.CellPadding = ImVec2(6.f, 4.f);
    style.WindowBorderSize = 1.f;
    style.FrameBorderSize = 0.f;
    style.PopupBorderSize = 1.f;
    style.ChildBorderSize = 1.f;
    style.TabBorderSize = 0.f;
    style.ItemSpacing = ImVec2(8.f, 7.f);
    style.ItemInnerSpacing = ImVec2(6.f, 4.f);
    style.IndentSpacing = 16.f;
    style.HoverFlagsForTooltipNav = ImGuiHoveredFlags_None;
    apply_font_size_metrics(cfg_font_size);

    ImVec4 *c = style.Colors;
    c[ImGuiCol_Text]                 = ui_theme::text_primary;
    c[ImGuiCol_TextDisabled]         = ui_theme::text_disabled;
    c[ImGuiCol_WindowBg]             = ui_theme::bg_window;
    c[ImGuiCol_ChildBg]              = ui_theme::bg_card;
    c[ImGuiCol_PopupBg]              = ImVec4(0.082f, 0.086f, 0.118f, 0.98f);
    c[ImGuiCol_Border]               = ui_theme::border_card;
    c[ImGuiCol_BorderShadow]         = ImVec4(0.00f, 0.00f, 0.00f, 0.35f);
    c[ImGuiCol_FrameBg]              = ui_theme::bg_frame;
    c[ImGuiCol_FrameBgHovered]       = ui_theme::bg_frame_hover;
    c[ImGuiCol_FrameBgActive]        = ui_theme::bg_frame_active;
    c[ImGuiCol_TitleBg]              = ui_theme::bg_header;
    c[ImGuiCol_TitleBgActive]        = ImVec4(0.45f, 0.17f, 0.30f, 1.00f);
    c[ImGuiCol_TitleBgCollapsed]     = ui_theme::bg_header;
    c[ImGuiCol_MenuBarBg]            = ui_theme::bg_header;
    c[ImGuiCol_ScrollbarBg]          = ImVec4(0.055f, 0.058f, 0.082f, 0.65f);
    c[ImGuiCol_ScrollbarGrab]        = ImVec4(0.320f, 0.290f, 0.400f, 0.85f);
    c[ImGuiCol_ScrollbarGrabHovered] = ui_theme::accent_hover;
    c[ImGuiCol_ScrollbarGrabActive]  = ui_theme::accent_active;
    c[ImGuiCol_CheckMark]            = ui_theme::accent_active;
    c[ImGuiCol_SliderGrab]           = ui_theme::accent;
    c[ImGuiCol_SliderGrabActive]     = ui_theme::accent_active;
    c[ImGuiCol_Button]               = ImVec4(0.200f, 0.184f, 0.265f, 1.00f);
    c[ImGuiCol_ButtonHovered]        = ui_theme::accent_hover;
    c[ImGuiCol_ButtonActive]         = ui_theme::accent_active;
    c[ImGuiCol_Header]               = ui_theme::accent_soft;
    c[ImGuiCol_HeaderHovered]        = ImVec4(0.910f, 0.360f, 0.590f, 0.38f);
    c[ImGuiCol_HeaderActive]         = ImVec4(0.910f, 0.360f, 0.590f, 0.56f);
    c[ImGuiCol_Separator]            = ui_theme::border_subtle;
    c[ImGuiCol_SeparatorHovered]     = ui_theme::accent_hover;
    c[ImGuiCol_SeparatorActive]      = ui_theme::accent_active;
    c[ImGuiCol_ResizeGrip]           = ImVec4(0.910f, 0.360f, 0.590f, 0.40f);
    c[ImGuiCol_ResizeGripHovered]    = ui_theme::accent_hover;
    c[ImGuiCol_ResizeGripActive]     = ui_theme::accent_active;
    c[ImGuiCol_Tab]                  = ui_theme::bg_frame;
    c[ImGuiCol_TabHovered]           = ui_theme::accent_hover;
    c[ImGuiCol_TabSelected]          = ui_theme::accent;
    c[ImGuiCol_TabSelectedOverline]  = ui_theme::accent_active;
    c[ImGuiCol_TabDimmed]            = ImVec4(0.118f, 0.122f, 0.169f, 1.00f);
    c[ImGuiCol_TabDimmedSelected]    = ImVec4(0.450f, 0.190f, 0.320f, 1.00f);
    c[ImGuiCol_TabDimmedSelectedOverline] = ImVec4(0.910f, 0.360f, 0.590f, 0.55f);
    c[ImGuiCol_PlotHistogram]        = ui_theme::accent_hover;
    c[ImGuiCol_PlotHistogramHovered] = ui_theme::accent_active;
    c[ImGuiCol_TableHeaderBg]        = ui_theme::bg_card_header;
    c[ImGuiCol_TableBorderStrong]    = ui_theme::border_card;
    c[ImGuiCol_TableBorderLight]     = ui_theme::border_subtle;
    c[ImGuiCol_TableRowBg]           = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
    c[ImGuiCol_TableRowBgAlt]        = ImVec4(1.00f, 1.00f, 1.00f, 0.025f);
    c[ImGuiCol_TextSelectedBg]       = ImVec4(0.910f, 0.360f, 0.590f, 0.35f);
    c[ImGuiCol_NavHighlight]         = ui_theme::accent_nav;
    c[ImGuiCol_NavWindowingHighlight]= ui_theme::accent_active;
    c[ImGuiCol_NavWindowingDimBg]    = ImVec4(0.04f, 0.04f, 0.06f, 0.55f);
}

void init_imgui_fonts()
{
    ImGuiIO &io = ImGui::GetIO();
    ImFontConfig config;
    config.OversampleH = config.OversampleV = 1;
    config.PixelSnapH = true;
    config.GlyphRanges = io.Fonts->GetGlyphRangesCyrillic();

    font = nullptr;
    float best_diff = 1e9f;
    for (int size = 40; size >= 18; size -= 2)
    {
        config.SizePixels = (float)size;
        ImFont *f = io.Fonts->AddFontFromMemoryCompressedBase85TTF(
            victor_mono_font_compressed_data_base85, (float)size, &config);
        const float diff = std::fabs((float)size - (float)cfg_font_size);
        if (f && diff < best_diff)
        {
            best_diff = diff;
            font = f;
        }
    }

    if (!font && io.Fonts->Fonts.Size > 0)
        font = io.Fonts->Fonts.back();
    if (!font)
        font = io.Fonts->AddFontDefault();
}

float get_scaled_item_width(float button_reserve_px, float max_px)
{
    const float fs = ImGui::GetFontSize();
    const float avail = ImGui::GetContentRegionAvail().x;
    const float reserve = button_reserve_px > 0.0f ? button_reserve_px : (fs * 4.2f);
    float w = avail - reserve;
    if (max_px > 0.0f && w > max_px)
        w = max_px;
    const float min_w = fs * 5.0f;
    if (w < min_w)
        w = (avail > min_w) ? min_w : avail;
    return ImMax(80.0f, w);
}

bool is_item_hovered_or_focused(ImGuiHoveredFlags flags)
{
    return ImGui::IsItemHovered(flags) || ImGui::IsItemFocused();
}

void show_item_tooltip(const char *desc, bool allow_disabled)
{
    if (!desc || !desc[0])
        return;
    const ImGuiHoveredFlags flags = allow_disabled ? ImGuiHoveredFlags_AllowWhenDisabled : ImGuiHoveredFlags_None;
    if (is_item_hovered_or_focused(flags))
    {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
        ImGui::TextUnformatted(desc);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

void draw_status_pill(const char *label, bool active, bool healthy, const char *err_label)
{
    if (!active)
        return;

    const char *text = (!healthy && err_label) ? err_label : label;
    const ImVec4 fg = healthy ? ui_theme::accent_active : ui_theme::err;
    const ImVec4 bg = healthy
        ? ImVec4(ui_theme::accent.x, ui_theme::accent.y, ui_theme::accent.z, 0.18f)
        : ImVec4(ui_theme::err.x, ui_theme::err.y, ui_theme::err.z, 0.22f);
    const ImVec4 brd = healthy
        ? ImVec4(ui_theme::accent.x, ui_theme::accent.y, ui_theme::accent.z, 0.55f)
        : ImVec4(ui_theme::err.x, ui_theme::err.y, ui_theme::err.z, 0.65f);

    const ImVec2 pad(ImGui::GetFontSize() * 0.34f, ImGui::GetFontSize() * 0.10f);
    const ImVec2 tsz = ImGui::CalcTextSize(text);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 sz(tsz.x + pad.x * 2.0f, tsz.y + pad.y * 2.0f);

    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, ImVec2(pos.x + sz.x, pos.y + sz.y), ImGui::ColorConvertFloat4ToU32(bg), sz.y * 0.5f);
    dl->AddRect(pos, ImVec2(pos.x + sz.x, pos.y + sz.y), ImGui::ColorConvertFloat4ToU32(brd), sz.y * 0.5f, 0, 1.0f);
    dl->AddText(ImVec2(pos.x + pad.x, pos.y + pad.y), ImGui::ColorConvertFloat4ToU32(fg), text);
    ImGui::Dummy(sz);
}

void draw_tab_header(const char *title, const char *subtitle, const char *badge, bool badge_active)
{
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float fs = ImGui::GetFontSize();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float bar_w = 3.5f;
    const float bar_h = fs * 1.15f;

    dl->AddRectFilled(
        ImVec2(start.x, start.y + 1.0f),
        ImVec2(start.x + bar_w, start.y + bar_h),
        ImGui::ColorConvertFloat4ToU32(ui_theme::accent),
        2.0f);

    ImGui::SetCursorScreenPos(ImVec2(start.x + bar_w + 8.0f, start.y));
    ImGui::TextColored(ui_theme::accent_active, "%s", title);

    if (badge && badge[0])
    {
        ImGui::SameLine();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 1.0f);
        const ImVec4 fg = badge_active ? ui_theme::ok : ui_theme::text_secondary;
        const ImVec4 bg = badge_active
            ? ImVec4(ui_theme::ok.x, ui_theme::ok.y, ui_theme::ok.z, 0.16f)
            : ImVec4(ui_theme::bg_frame.x, ui_theme::bg_frame.y, ui_theme::bg_frame.z, 0.90f);
        const ImVec2 pad(fs * 0.36f, fs * 0.08f);
        const ImVec2 tsz = ImGui::CalcTextSize(badge);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 sz(tsz.x + pad.x * 2.0f, tsz.y + pad.y * 2.0f);
        dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), ImGui::ColorConvertFloat4ToU32(bg), sz.y * 0.5f);
        dl->AddText(ImVec2(p.x + pad.x, p.y + pad.y), ImGui::ColorConvertFloat4ToU32(fg), badge);
        ImGui::Dummy(sz);
    }

    if (subtitle && subtitle[0])
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ui_theme::text_secondary);
        ImGui::TextWrapped("%s", subtitle);
        ImGui::PopStyleColor();
    }

    ImGui::Dummy(ImVec2(0.0f, 3.0f));
}

bool begin_section_card(const char *id, const char *title, const char *badge, bool badge_active, float height)
{
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ui_theme::bg_card);
    ImGui::PushStyleColor(ImGuiCol_Border, ui_theme::border_card);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));

    ImGuiChildFlags cflags = ImGuiChildFlags_Borders;
    if (height <= 0.0f)
        cflags |= ImGuiChildFlags_AutoResizeY;

    const bool open = ImGui::BeginChild(id, ImVec2(0.0f, height), cflags, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    if (open && title && title[0])
    {
        const float fs = ImGui::GetFontSize();
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float avail_w = ImGui::GetContentRegionAvail().x;
        const float hdr_h = fs * 1.15f;

        dl->AddRectFilled(
            ImVec2(p.x - 4.0f, p.y - 2.0f),
            ImVec2(p.x + avail_w + 4.0f, p.y + hdr_h + 2.0f),
            ImGui::ColorConvertFloat4ToU32(ui_theme::bg_card_header),
            5.0f);
        dl->AddRectFilled(
            ImVec2(p.x - 4.0f, p.y - 2.0f),
            ImVec2(p.x - 1.0f, p.y + hdr_h + 2.0f),
            ImGui::ColorConvertFloat4ToU32(ui_theme::accent),
            2.0f);

        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 4.0f);
        ImGui::TextColored(ui_theme::text_primary, "%s", title);

        if (badge && badge[0])
        {
            const ImVec2 bsz = ImGui::CalcTextSize(badge);
            const float title_end_x = p.x + 4.0f + ImGui::CalcTextSize(title).x;
            const float bx = p.x + avail_w - bsz.x - 6.0f;
            if (bx > title_end_x + 8.0f)
            {
                const ImVec4 col = badge_active ? ui_theme::ok : ui_theme::text_disabled;
                dl->AddText(ImVec2(bx, p.y), ImGui::ColorConvertFloat4ToU32(col), badge);
            }
        }
        ImGui::Dummy(ImVec2(0.0f, 3.0f));
    }
    return open;
}

void end_section_card()
{
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
    ImGui::Dummy(ImVec2(0.0f, 4.0f));
}

bool begin_responsive_grid(const char *id, float min_two_col_w, int &out_cols)
{
    const float avail_w = ImGui::GetContentRegionAvail().x;
    if (avail_w >= min_two_col_w)
    {
        out_cols = 2;
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(5.0f, 2.0f));
        if (ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchSame))
        {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            return true;
        }
        ImGui::PopStyleVar();
    }
    out_cols = 1;
    return false;
}

void next_responsive_grid_cell(bool using_table, int col_idx)
{
    if (using_table)
        ImGui::TableSetColumnIndex(col_idx % 2);
}

void end_responsive_grid(bool using_table)
{
    if (using_table)
    {
        ImGui::EndTable();
        ImGui::PopStyleVar();
    }
}

bool draw_sidebar_nav_item(const char *label, bool selected, bool active_dot, bool disabled, const char *disabled_reason, bool &out_focused)
{
    out_focused = false;
    const float fs = ImGui::GetFontSize();
    const float h = fs * 1.48f;
    const float w = ImGui::GetContentRegionAvail().x;

    ImGui::PushID(label);
    if (disabled)
        ImGui::BeginDisabled();

    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImGuiSelectableFlags sflags = ImGuiSelectableFlags_AllowOverlap;
    const bool clicked = ImGui::Selectable("##nav_btn", selected, sflags, ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    const bool focused = !disabled && ImGui::IsItemFocused();
    out_focused = focused;

    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 p_max(pos.x + w, pos.y + h);

    if (selected)
    {
        dl->AddRectFilled(pos, p_max, ImGui::ColorConvertFloat4ToU32(ui_theme::accent_soft), 6.0f);
        dl->AddRectFilled(
            ImVec2(pos.x + 1.0f, pos.y + 4.0f),
            ImVec2(pos.x + 4.5f, p_max.y - 4.0f),
            ImGui::ColorConvertFloat4ToU32(ui_theme::accent_active),
            2.0f);
    }
    else if (hovered && !disabled)
    {
        dl->AddRectFilled(pos, p_max, ImGui::ColorConvertFloat4ToU32(ImVec4(1.0f, 1.0f, 1.0f, 0.055f)), 6.0f);
    }

    if (focused)
    {
        dl->AddRect(pos, p_max, ImGui::ColorConvertFloat4ToU32(ui_theme::accent_nav), 6.0f, 0, 1.8f);
    }

    const ImVec4 txt_col = disabled
        ? ui_theme::err
        : (selected ? ui_theme::text_primary : (active_dot ? ui_theme::accent_active : ui_theme::text_secondary));
    const ImVec2 tsz = ImGui::CalcTextSize(label);
    dl->PushClipRect(pos, ImVec2(p_max.x - (active_dot || disabled ? fs * 0.8f : 4.0f), p_max.y), true);
    dl->AddText(ImVec2(pos.x + 11.0f, pos.y + (h - tsz.y) * 0.5f), ImGui::ColorConvertFloat4ToU32(txt_col), label);
    dl->PopClipRect();

    if (active_dot || disabled)
    {
        const float dot_r = ImClamp(fs * 0.14f, 3.0f, 5.0f);
        const ImVec2 dot_c(p_max.x - dot_r - 7.0f, pos.y + h * 0.5f);
        const ImVec4 dot_col = disabled ? ui_theme::err : ui_theme::ok;
        dl->AddCircleFilled(dot_c, dot_r, ImGui::ColorConvertFloat4ToU32(dot_col));
    }

    if (disabled)
    {
        ImGui::EndDisabled();
        if (disabled_reason && (hovered || ImGui::IsItemFocused()))
            show_item_tooltip(disabled_reason, true);
    }

    ImGui::PopID();
    return clicked;
}

void draw_footer_nav_hints(MenuNavZone zone, const char *hide_key_label)
{
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float fs = ImGui::GetFontSize();
    const float h = fs * 1.28f;

    dl->AddRectFilled(
        pos, ImVec2(pos.x + w, pos.y + h),
        ImGui::ColorConvertFloat4ToU32(ui_theme::bg_header),
        6.0f);
    dl->AddRect(
        pos, ImVec2(pos.x + w, pos.y + h),
        ImGui::ColorConvertFloat4ToU32(ui_theme::border_subtle),
        6.0f, 0, 1.0f);

    char hint[196] = { 0 };
    if (zone == MenuNavZone::Sidebar)
    {
        stbsp_snprintf(hint, sizeof(hint), "[Sidebar]  Up/Down: Pilih Tab   Right/Enter: Masuk   %s: Sembunyikan",
                       hide_key_label ? hide_key_label : "F11");
    }
    else
    {
        stbsp_snprintf(hint, sizeof(hint), "[Konten]  Panah: Pindah   Enter/Space: Ubah   Left/Right: Slider   Esc: Sidebar");
    }

    const ImVec2 tsz = ImGui::CalcTextSize(hint);
    const float text_x = pos.x + 10.0f;
    const float text_y = pos.y + (h - tsz.y) * 0.5f;
    dl->PushClipRect(pos, ImVec2(pos.x + w - 6.0f, pos.y + h), true);
    dl->AddText(ImVec2(text_x, text_y), ImGui::ColorConvertFloat4ToU32(ui_theme::text_secondary), hint);
    dl->PopClipRect();

    ImGui::Dummy(ImVec2(w, h));
}

bool ui_slider_float(const char *label, float *v, float v_min, float v_max, const char *format, ImGuiSliderFlags flags, float width, bool auto_save_on_deactivate)
{
    const float fs = ImGui::GetFontSize();
    const float btn_reserve = fs * 7.2f;
    const float slider_w = (width > 0.0f) ? width : get_scaled_item_width(btn_reserve);

    ImGui::PushItemWidth(slider_w);
    bool value_changed = ImGui::SliderFloat(label, v, v_min, v_max, format, flags);
    if (auto_save_on_deactivate && ImGui::IsItemDeactivatedAfterEdit())
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    show_item_tooltip("Enter/Space lalu Left/Right ubah nilai | Ctrl+Klik ketik angka | tombol -/+", false);
    ImGui::PopItemWidth();

    const float range = v_max - v_min;
    float step = 0.1f;
    if (range <= 0.5f)       step = 0.01f;
    else if (range <= 6.0f)  step = 0.02f;
    else if (range <= 15.0f) step = 0.1f;
    else                     step = 1.0f;

    ImGui::PushID(label);
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::Button("-"))
    {
        *v = ImClamp(*v - step, v_min, v_max);
        value_changed = true;
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    }
    ImGui::SameLine(0.0f, 3.0f);
    if (ImGui::Button("+"))
    {
        *v = ImClamp(*v + step, v_min, v_max);
        value_changed = true;
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    }
    ImGui::PopID();

    return value_changed;
}

bool ui_slider_int(const char *label, int *v, int v_min, int v_max, const char *format, int step, float width, bool auto_save_on_deactivate)
{
    const float fs = ImGui::GetFontSize();
    const float btn_reserve = fs * 7.2f;
    const float slider_w = (width > 0.0f) ? width : get_scaled_item_width(btn_reserve);

    ImGui::PushItemWidth(slider_w);
    bool value_changed = ImGui::SliderInt(label, v, v_min, v_max, format);
    if (auto_save_on_deactivate && ImGui::IsItemDeactivatedAfterEdit())
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    show_item_tooltip("Enter/Space lalu Left/Right ubah nilai | Ctrl+Klik ketik angka | tombol -/+", false);
    ImGui::PopItemWidth();

    ImGui::PushID(label);
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::Button("-"))
    {
        *v = ImClamp(*v - step, v_min, v_max);
        value_changed = true;
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    }
    ImGui::SameLine(0.0f, 3.0f);
    if (ImGui::Button("+"))
    {
        *v = ImClamp(*v + step, v_min, v_max);
        value_changed = true;
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    }
    ImGui::PopID();

    return value_changed;
}

bool ui_slider_double(const char *label, double *v, double v_min, double v_max, const char *format, double step, float width, bool auto_save_on_deactivate)
{
    const float fs = ImGui::GetFontSize();
    const float btn_reserve = fs * 7.2f;
    const float slider_w = (width > 0.0f) ? width : get_scaled_item_width(btn_reserve);

    ImGui::PushItemWidth(slider_w);
    bool value_changed = ImGui::SliderScalar(label, ImGuiDataType_Double, v, &v_min, &v_max, format);
    if (auto_save_on_deactivate && ImGui::IsItemDeactivatedAfterEdit())
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    show_item_tooltip("Enter/Space lalu Left/Right ubah nilai | Ctrl+Klik ketik angka | tombol -/+", false);
    ImGui::PopItemWidth();

    ImGui::PushID(label);
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::Button("-"))
    {
        *v = (*v - step > v_min) ? (*v - step) : v_min;
        value_changed = true;
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    }
    ImGui::SameLine(0.0f, 3.0f);
    if (ImGui::Button("+"))
    {
        *v = (*v + step < v_max) ? (*v + step) : v_max;
        value_changed = true;
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    }
    ImGui::PopID();

    return value_changed;
}

void draw_preset_chips_double(const char *id_prefix, double *target_val, const double *values, const char *const *labels, int count, double tol)
{
    if (!target_val || !values || !labels || count <= 0)
        return;

    ImGui::PushID(id_prefix);
    const float fs = ImGui::GetFontSize();
    float row_w = ImGui::GetContentRegionAvail().x;
    float used_w = 0.0f;

    for (int i = 0; i < count; ++i)
    {
        const bool active = std::fabs(*target_val - values[i]) <= tol;
        const float chip_w = ImGui::CalcTextSize(labels[i]).x + fs * 0.9f;
        if (i > 0 && used_w + chip_w + 6.0f <= row_w)
        {
            ImGui::SameLine(0.0f, 6.0f);
            used_w += chip_w + 6.0f;
        }
        else
        {
            used_w = chip_w;
        }

        if (active)
            ImGui::PushStyleColor(ImGuiCol_Button, ui_theme::accent);
        if (ImGui::Button(labels[i], ImVec2(chip_w, 0.0f)))
        {
            *target_val = values[i];
            cfg_timewarp_playback_rate = values[i] * 100.0;
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        }
        if (active)
            ImGui::PopStyleColor();
    }
    ImGui::PopID();
}

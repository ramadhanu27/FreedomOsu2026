#pragma once

#include <windows.h>

#include "imgui.h"
#include "imgui_internal.h"

namespace ui_theme
{
    // Refined Dark Charcoal + Sakura Pink palette
    extern const ImVec4 bg_window;
    extern const ImVec4 bg_header;
    extern const ImVec4 bg_sidebar;
    extern const ImVec4 bg_card;
    extern const ImVec4 bg_card_header;
    extern const ImVec4 bg_frame;
    extern const ImVec4 bg_frame_hover;
    extern const ImVec4 bg_frame_active;
    extern const ImVec4 border_subtle;
    extern const ImVec4 border_card;
    extern const ImVec4 accent;
    extern const ImVec4 accent_hover;
    extern const ImVec4 accent_active;
    extern const ImVec4 accent_soft;
    extern const ImVec4 accent_nav;
    extern const ImVec4 text_primary;
    extern const ImVec4 text_secondary;
    extern const ImVec4 text_disabled;
    extern const ImVec4 ok;
    extern const ImVec4 warn;
    extern const ImVec4 err;
} // namespace ui_theme

enum class MenuNavZone
{
    Sidebar = 0,
    Content = 1
};

// Shared keyboard-swallow tracker so matching WM_KEYUP/WM_SYSKEYUP are swallowed
// even if the menu hides mid-press (prevents stuck keys in osu!).
extern bool g_swallowed_vk[256];

bool is_nav_vk(WPARAM vk);
bool should_swallow_nav_msg(const MSG *msg, bool menu_interactive);
void handle_swallowed_keyup(UINT msg, WPARAM vk);
void enable_imgui_keyboard_nav();
void clear_imgui_nav_focus();
void apply_font_size_metrics(int font_size);
DWORD resolve_hook_thread_id(HWND hwnd);

// Layout & Widget helpers
float get_scaled_item_width(float button_reserve_px = 0.0f, float max_px = 0.0f);
bool is_item_hovered_or_focused(ImGuiHoveredFlags flags = ImGuiHoveredFlags_AllowWhenDisabled);
void show_item_tooltip(const char *desc, bool allow_disabled = true);

void draw_status_pill(const char *label, bool active, bool healthy = true, const char *err_label = nullptr);
void draw_tab_header(const char *title, const char *subtitle, const char *badge = nullptr, bool badge_active = false);
bool begin_section_card(const char *id, const char *title, const char *badge = nullptr, bool badge_active = false, float height = 0.0f);
void end_section_card();

bool begin_responsive_grid(const char *id, float min_two_col_w, int &out_cols);
void next_responsive_grid_cell(bool using_table, int col_idx);
void end_responsive_grid(bool using_table);

bool draw_sidebar_nav_item(const char *label, bool selected, bool active_dot, bool disabled, const char *disabled_reason, bool &out_focused);
void draw_footer_nav_hints(MenuNavZone zone, const char *hide_key_label);

// Slider helpers that check IsItemDeactivatedAfterEdit() IMMEDIATELY after the slider
// (never after the '-' / '+' buttons) and show keyboard-accessible tooltips.
bool ui_slider_float(const char *label, float *v, float v_min, float v_max, const char *format = "%.3f", ImGuiSliderFlags flags = 0, float width = 0.0f, bool auto_save_on_deactivate = true);
bool ui_slider_int(const char *label, int *v, int v_min, int v_max, const char *format = "%d", int step = 10, float width = 0.0f, bool auto_save_on_deactivate = true);
bool ui_slider_double(const char *label, double *v, double v_min, double v_max, const char *format = "%.2lf", double step = 0.05, float width = 0.0f, bool auto_save_on_deactivate = true);

void draw_preset_chips_double(const char *id_prefix, double *target_val, const double *values, const char *const *labels, int count, double tol = 0.005);

// Shared ImGui style/font init (implemented in freedom/ui_theme.cpp)
void init_imgui_styles();
void init_imgui_fonts();

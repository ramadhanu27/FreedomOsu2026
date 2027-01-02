#include "lazer/features/relax.h"
#include "lazer/features/aimbot.h"
#include "lazer/sharp.h"
#include "memory.h"
#include "ui/debug_log.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#define INT32_BYTEA(i) \
    (uint8_t)(((uint32_t)(i) & 0x000000FFu)), \
    (uint8_t)(((uint32_t)(i) & 0x0000FF00u) >> 8), \
    (uint8_t)(((uint32_t)(i) & 0x00FF0000u) >> 16), \
    (uint8_t)(((uint32_t)(i) & 0xFF000000u) >> 24)

#define INT64_BYTEA(i) \
    (uint8_t)(((i) & 0x00000000000000FFULL)), \
    (uint8_t)(((i) & 0x000000000000FF00ULL) >> 8), \
    (uint8_t)(((i) & 0x0000000000FF0000ULL) >> 16), \
    (uint8_t)(((i) & 0x00000000FF000000ULL) >> 24), \
    (uint8_t)(((i) & 0x000000FF00000000ULL) >> 32), \
    (uint8_t)(((i) & 0x0000FF0000000000ULL) >> 40), \
    (uint8_t)(((i) & 0x00FF000000000000ULL) >> 48), \
    (uint8_t)(((i) & 0xFF00000000000000ULL) >> 56)

bool relax_found = false;
volatile int32_t g_lazer_relax_hit_seq = 0;
double g_lazer_relax_last_hit_toff = 0.0;
bool g_lazer_relax_hold_active = true;
bool g_lazer_relax_slider_or_spinner = false;
char g_lazer_relax_last_key = 0;

static uint32_t lazer_relax_rng = 0x517CC1B7u;
static inline float lazer_relax_rand()
{
    uint32_t x = lazer_relax_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    lazer_relax_rng = x;
    return (float)(x & 0x00FFFFFFu) / (float)0x01000000u;
}

static void send_lazer_key(char vk_char, DWORD flags)
{
    if (!vk_char)
        return;
    INPUT inp = {};
    inp.type = INPUT_KEYBOARD;
    inp.ki.wVk = (WORD)(unsigned char)vk_char;
    inp.ki.wScan = (WORD)MapVirtualKeyA((UINT)(unsigned char)vk_char, MAPVK_VK_TO_VSC);
    inp.ki.dwFlags = flags;
    SendInput(1, &inp, sizeof(INPUT));
}

static void get_lazer_key_pair(char &dom_key, char &alt_key)
{
    const char k1 = (cfg_relax_lazer_left[0] >= 'A' && cfg_relax_lazer_left[0] <= 'Z') ? cfg_relax_lazer_left[0] : 'Z';
    const char k2 = (cfg_relax_lazer_right[0] >= 'A' && cfg_relax_lazer_right[0] <= 'Z') ? cfg_relax_lazer_right[0] : 'X';
    if (cfg_relax_dominant_key == 1)
    {
        dom_key = k2;
        alt_key = k1;
    }
    else
    {
        dom_key = k1;
        alt_key = k2;
    }
}

static char lazer_active_key = 0;
static double lazer_keydown_time = -1.0;
static double lazer_keyup_delay_s = 0.04;
static double lazer_last_hit_time = -100.0;
static int lazer_singletap_run = 0;
static int lazer_alt_run = 0;
static char lazer_last_chosen_key = 0;

void relax_lazer_release_key()
{
    if (lazer_active_key)
    {
        send_lazer_key(lazer_active_key, KEYEVENTF_KEYUP);
        lazer_active_key = 0;
    }
}

static char choose_lazer_relax_key(double gap_ms)
{
    char dom_key = 0, alt_key = 0;
    get_lazer_key_pair(dom_key, alt_key);
    const char other_key = (lazer_last_chosen_key == dom_key) ? alt_key : dom_key;
    const bool long_break = (gap_ms > 550.0);
    const bool is_fast_stream = (gap_ms <= (double)ImClamp(cfg_relax_alt_threshold_ms, 110.0f, 260.0f));
    const bool hard_alt_floor = (gap_ms <= 135.0);

    if (cfg_relax_style == 's')
    {
        if (hard_alt_floor || (cfg_relax_alt_streams && is_fast_stream))
        {
            if (long_break || !lazer_last_chosen_key)
                return dom_key;
            return other_key;
        }
        return dom_key;
    }

    if (hard_alt_floor || (cfg_relax_human_alt && is_fast_stream))
    {
        lazer_singletap_run = 0;
        if (long_break || !lazer_last_chosen_key)
            return dom_key;
        return other_key;
    }

    if (cfg_relax_human_alt && cfg_relax_alt_singletap_bias > 1.0f)
    {
        if (long_break || !lazer_last_chosen_key)
        {
            lazer_alt_run = 0;
            lazer_singletap_run = 0;
            return dom_key;
        }
        if (lazer_singletap_run > 0)
        {
            lazer_singletap_run--;
            return lazer_last_chosen_key;
        }
        if (lazer_alt_run > 0)
        {
            lazer_alt_run--;
            return other_key;
        }
        const float bias = ImClamp(cfg_relax_alt_singletap_bias / 100.0f, 0.0f, 1.0f);
        if (lazer_relax_rand() < bias)
        {
            lazer_singletap_run = 1 + (int)(lazer_relax_rand() * 2.5f);
            return dom_key;
        }
        lazer_alt_run = 2 + (int)(lazer_relax_rand() * 4.0f);
        return other_key;
    }

    if (long_break || !lazer_last_chosen_key)
        return dom_key;
    return other_key;
}

void update_relax_lazer()
{
    g_lazer_relax_hold_active = (cfg_relax_lock && cfg_relax_hold_sliders);

    static int32_t prev_hit_seq = 0;
    const int32_t cur_seq = g_lazer_relax_hit_seq;

    DWORD fg_pid = 0;
    HWND fg_hwnd = GetForegroundWindow();
    const bool osu_focused = (fg_hwnd != NULL) && (GetWindowThreadProcessId(fg_hwnd, &fg_pid), fg_pid == GetCurrentProcessId());
    if (!cfg_relax_lock || !cfg_relax_key_sim_lazer || !osu_focused || ImGui::GetIO().WantCaptureMouse || ImGui::GetIO().WantCaptureKeyboard)
    {
        relax_lazer_release_key();
        prev_hit_seq = cur_seq;
        return;
    }

    const double now = ImGui::GetTime();
    char released_this_frame = 0;
    if (lazer_active_key && !g_lazer_relax_slider_or_spinner && lazer_keydown_time > 0.0 && (now - lazer_keydown_time) >= lazer_keyup_delay_s)
    {
        released_this_frame = lazer_active_key;
        relax_lazer_release_key();
    }

    if (cur_seq != prev_hit_seq)
    {
        prev_hit_seq = cur_seq;
        const double gap_ms = (lazer_last_hit_time > 0.0) ? ((now - lazer_last_hit_time) * 1000.0) : 1000.0;
        lazer_last_hit_time = now;

        char key_to_press = choose_lazer_relax_key(gap_ms);
        const char blocked = lazer_active_key ? lazer_active_key : released_this_frame;
        if (blocked && blocked == key_to_press)
        {
            char dom_k = 0, alt_k = 0;
            get_lazer_key_pair(dom_k, alt_k);
            key_to_press = (blocked == dom_k) ? alt_k : dom_k;
        }
        if (lazer_active_key)
            relax_lazer_release_key();

        send_lazer_key(key_to_press, 0);
        lazer_active_key = key_to_press;
        lazer_last_chosen_key = key_to_press;
        g_lazer_relax_last_key = key_to_press;
        lazer_keydown_time = now;

        double hold_ms = (double)ImClamp(cfg_relax_tap_hold_ms, 18.0f, 85.0f) * (0.78 + 0.44 * lazer_relax_rand());
        if (gap_ms > 10.0 && gap_ms < 250.0 && hold_ms > gap_ms * 0.65)
            hold_ms = gap_ms * 0.65;
        if (hold_ms < 14.0)
            hold_ms = 14.0;
        lazer_keyup_delay_s = hold_ms / 1000.0;
    }
}

static inline void append_fat_hdr(std::vector<uint8_t> &out, uint16_t flags, uint16_t max_stack,
                                  uint32_t code_size, uint32_t local_sig)
{
    uint16_t hdr_flags = (uint16_t)((flags & 0x0FFFu) | (3u << 12));
    uint8_t hdr[12] = {
        (uint8_t)(hdr_flags & 0xFFu), (uint8_t)((hdr_flags >> 8) & 0xFFu),
        (uint8_t)(max_stack & 0xFFu), (uint8_t)((max_stack >> 8) & 0xFFu),
        INT32_BYTEA(code_size),
        INT32_BYTEA(local_sig)
    };
    out.insert(out.end(), hdr, hdr + 12);
}

static inline void patch_rel8(std::vector<uint8_t> &buf, size_t op_off, size_t target_off)
{
    int rel = (int)target_off - (int)(op_off + 2);
    buf[op_off + 1] = (uint8_t)(int8_t)rel;
}

static bool get_eh_max_end(const uint8_t *eh_data, size_t eh_size, uint32_t *out_max_end)
{
    if (!eh_data || eh_size < 4 || !out_max_end)
        return false;
    bool fat_eh = (eh_data[0] & 0x40u) != 0;
    size_t clause_sz = fat_eh ? 24u : 12u;
    size_t clause_cnt = (eh_size - 4u) / clause_sz;
    uint32_t max_end = 0;
    for (size_t c = 0; c < clause_cnt; ++c)
    {
        const uint8_t *cl = eh_data + 4u + c * clause_sz;
        uint32_t end = 0;
        if (fat_eh)
        {
            uint32_t h_off = *(const uint32_t *)(cl + 12);
            uint32_t h_len = *(const uint32_t *)(cl + 16);
            end = h_off + h_len;
        }
        else
        {
            uint16_t h_off = *(const uint16_t *)(cl + 5);
            uint8_t h_len = cl[7];
            end = (uint32_t)h_off + (uint32_t)h_len;
        }
        if (end > max_end)
            max_end = end;
    }
    *out_max_end = max_end;
    return true;
}

static void shift_eh_clauses(std::vector<uint8_t> &eh_copy, uint32_t delta)
{
    if (eh_copy.size() < 4)
        return;
    bool fat_eh = (eh_copy[0] & 0x40u) != 0;
    size_t clause_sz = fat_eh ? 24u : 12u;
    size_t clause_cnt = (eh_copy.size() - 4u) / clause_sz;
    for (size_t c = 0; c < clause_cnt; ++c)
    {
        uint8_t *cl = eh_copy.data() + 4u + c * clause_sz;
        if (fat_eh)
        {
            *(uint32_t *)(cl + 4) += delta;
            *(uint32_t *)(cl + 12) += delta;
        }
        else
        {
            *(uint16_t *)(cl + 2) = (uint16_t)(*(uint16_t *)(cl + 2) + delta);
            *(uint16_t *)(cl + 5) = (uint16_t)(*(uint16_t *)(cl + 5) + delta);
        }
    }
}

bool init_relax(uintptr_t ruleset_base)
{
    if (!ruleset_base)
    {
        FR_ERROR("relax: osu.Game.Rulesets.Osu.dll not loaded");
        return false;
    }

    // 1. DrawableHitCircle.CheckForResult(bool userTriggered, double timeOffset)
    uint32_t tok_check = find_method_token(ruleset_base, "osu.Game.Rulesets.Osu.Objects.Drawables", "DrawableHitCircle", "CheckForResult", 2);
    uint32_t tok_get_hitarea = find_method_token(ruleset_base, "osu.Game.Rulesets.Osu.Objects.Drawables", "DrawableHitCircle", "get_HitArea", 0);
    uint32_t tok_get_quad = find_memberref_token(ruleset_base, "osu.Framework.Graphics", "Drawable", "get_ScreenSpaceDrawQuad");
    uint32_t tok_quad_type = find_type_token(ruleset_base, "osu.Framework.Graphics.Primitives", "Quad");
    uint32_t tok_vec2_type = find_type_token(ruleset_base, "osuTK", "Vector2");
    uint32_t tok_quad_centre = find_memberref_token(ruleset_base, "osu.Framework.Graphics.Primitives", "Quad", "get_Centre");
    uint32_t tok_get_hovered = find_memberref_token(ruleset_base, "osu.Framework.Graphics", "Drawable", "get_IsHovered");

    ManagedMethodInfo check_mi;
    if (!tok_check || !tok_get_hitarea || !tok_get_quad || !tok_quad_type || !tok_vec2_type || !tok_quad_centre || !tok_get_hovered ||
        !read_managed_method(ruleset_base, tok_check, &check_mi) || check_mi.has_eh || !check_mi.code || check_mi.code_size == 0)
    {
        FR_ERROR("relax: failed to resolve CheckForResult metadata");
        return false;
    }

    {
        std::vector<uint8_t> il;
        il.reserve(256 + check_mi.code_size);

        // Aimbot target capture prefix
        uint8_t aim_s1[] = { 0x21, INT64_BYTEA((uintptr_t)&cfg_aimbot_lock), 0xE0, 0x47 };
        il.insert(il.end(), aim_s1, aim_s1 + sizeof(aim_s1));
        size_t br_aim1 = il.size(); il.push_back(0x2C); il.push_back(0x00);

        il.push_back(0x03);
        size_t br_aim2 = il.size(); il.push_back(0x2D); il.push_back(0x00);

        uint8_t aim_s3[] = { 0x04, 0x23, 0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x95, 0xC0 }; // -1350.0
        il.insert(il.end(), aim_s3, aim_s3 + sizeof(aim_s3));
        size_t br_aim3 = il.size(); il.push_back(0x32); il.push_back(0x00);

        uint8_t aim_s4[] = { 0x04, 0x21, INT64_BYTEA((uintptr_t)&g_lazer_best_time_offset), 0xE0, 0x4F };
        il.insert(il.end(), aim_s4, aim_s4 + sizeof(aim_s4));
        size_t br_aim4 = il.size(); il.push_back(0x31); il.push_back(0x00);

        uint8_t aim_cap[] = {
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_best_time_offset), 0xE0, 0x04, 0x57,
            0x21, INT64_BYTEA((uintptr_t)g_lazer_quad_buf), 0xE0,
            0x02, 0x6F, INT32_BYTEA(tok_get_hitarea), 0x6F, INT32_BYTEA(tok_get_quad), 0x81, INT32_BYTEA(tok_quad_type),
            0x21, INT64_BYTEA((uintptr_t)g_lazer_vec2_buf), 0xE0,
            0x21, INT64_BYTEA((uintptr_t)g_lazer_quad_buf), 0xE0,
            0x28, INT32_BYTEA(tok_quad_centre), 0x81, INT32_BYTEA(tok_vec2_type),
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_has_target), 0xE0, 0x17, 0x52
        };
        il.insert(il.end(), aim_cap, aim_cap + sizeof(aim_cap));

        size_t relax_start = il.size();
        patch_rel8(il, br_aim1, relax_start);
        patch_rel8(il, br_aim2, relax_start);
        patch_rel8(il, br_aim3, relax_start);
        patch_rel8(il, br_aim4, relax_start);

        // Relax prefix
        uint8_t rx_s1[] = { 0x21, INT64_BYTEA((uintptr_t)&cfg_relax_lock), 0xE0, 0x47 };
        il.insert(il.end(), rx_s1, rx_s1 + sizeof(rx_s1));
        size_t br_rx_skip1 = il.size(); il.push_back(0x2C); il.push_back(0x00);

        uint8_t rx_s2[] = { 0x04, 0x21, INT64_BYTEA((uintptr_t)&g_lazer_relax_offset_ms), 0xE0, 0x4F };
        il.insert(il.end(), rx_s2, rx_s2 + sizeof(rx_s2));
        size_t br_rx_lt = il.size(); il.push_back(0x32); il.push_back(0x00);

        il.push_back(0x03);
        size_t br_rx_skip2 = il.size(); il.push_back(0x2D); il.push_back(0x00);

        uint8_t rx_s3[] = { 0x21, INT64_BYTEA((uintptr_t)&cfg_relax_check_pos), 0xE0, 0x47 };
        il.insert(il.end(), rx_s3, rx_s3 + sizeof(rx_s3));
        size_t br_rx_trig = il.size(); il.push_back(0x2C); il.push_back(0x00);

        uint8_t rx_hov[] = { 0x02, 0x6F, INT32_BYTEA(tok_get_hitarea), 0x6F, INT32_BYTEA(tok_get_hovered) };
        il.insert(il.end(), rx_hov, rx_hov + sizeof(rx_hov));
        size_t br_rx_skip3 = il.size(); il.push_back(0x2C); il.push_back(0x00);

        size_t trig_off = il.size();
        uint8_t rx_trig[] = {
            0x17, 0x10, 0x01, // userTriggered = true
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_relax_last_hit_toff), 0xE0, 0x04, 0x57,
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_relax_hit_seq), 0xE0, 0x25, 0x4A, 0x17, 0x58, 0x54
        };
        il.insert(il.end(), rx_trig, rx_trig + sizeof(rx_trig));
        size_t br_rx_done = il.size(); il.push_back(0x2B); il.push_back(0x00);

        size_t lt_off = il.size();
        il.push_back(0x03);
        size_t br_rx_skip4 = il.size(); il.push_back(0x2C); il.push_back(0x00);
        il.push_back(0x2A); // ret

        size_t orig_off = il.size();
        patch_rel8(il, br_rx_skip1, orig_off);
        patch_rel8(il, br_rx_lt, lt_off);
        patch_rel8(il, br_rx_skip2, orig_off);
        patch_rel8(il, br_rx_trig, trig_off);
        patch_rel8(il, br_rx_skip3, orig_off);
        patch_rel8(il, br_rx_done, orig_off);
        patch_rel8(il, br_rx_skip4, orig_off);

        il.insert(il.end(), check_mi.code, check_mi.code + check_mi.code_size);

        std::vector<uint8_t> body;
        body.reserve(12 + il.size());
        append_fat_hdr(body, 0x3013, (std::max)(check_mi.max_stack, (uint16_t)6), (uint32_t)il.size(), check_mi.local_sig);
        body.insert(body.end(), il.begin(), il.end());

        if (!patch_managed_method(ruleset_base, tok_check, body.data(), body.size(), "relax"))
            return false;
    }

    // 2. SliderInputManager.updateTracking(bool)
    // Native Relax slider hold: keeps slider Tracking = true when g_lazer_relax_hold_active && this.slider.HeadCircle.Judged
    uint32_t tok_upd_track = find_method_token(ruleset_base, "osu.Game.Rulesets.Osu.Objects.Drawables", "SliderInputManager", "updateTracking", 1);
    uint32_t fld_slider = find_field_token(ruleset_base, "osu.Game.Rulesets.Osu.Objects.Drawables", "SliderInputManager", "slider");
    uint32_t tok_head_circle = find_method_token(ruleset_base, "osu.Game.Rulesets.Osu.Objects.Drawables", "DrawableSlider", "get_HeadCircle", 0);
    uint32_t tok_judged = find_memberref_token(ruleset_base, "osu.Game.Rulesets.Objects.Drawables", "DrawableHitObject", "get_Judged");

    ManagedMethodInfo sl_mi;
    uint32_t sl_eh_end = 0;
    if (tok_upd_track && fld_slider && tok_head_circle && tok_judged &&
        read_managed_method(ruleset_base, tok_upd_track, &sl_mi) &&
        sl_mi.has_eh && sl_mi.eh_data && sl_mi.eh_size >= 16 &&
        get_eh_max_end(sl_mi.eh_data, sl_mi.eh_size, &sl_eh_end) &&
        sl_mi.code && sl_mi.code_size > sl_eh_end + 8)
    {
        const uint8_t needle[5] = { 0x03, 0x5F, 0x08, 0x5F, 0x28 };
        uint32_t replace_off = 0;
        for (uint32_t i = sl_eh_end; i + sizeof(needle) <= sl_mi.code_size; ++i)
        {
            if (memcmp(sl_mi.code + i, needle, sizeof(needle)) == 0)
            {
                replace_off = i + 2;
                break;
            }
        }
        if (replace_off > 0)
        {
            uint8_t inject[] = {
                0x08,
                0x21, INT64_BYTEA((uintptr_t)&g_lazer_relax_hold_active), 0xE0, 0x47,
                0x02, 0x7B, INT32_BYTEA(fld_slider),
                0x6F, INT32_BYTEA(tok_head_circle),
                0x6F, INT32_BYTEA(tok_judged),
                0x5F, // and
                0x60  // or
            };
            uint32_t new_code_size = sl_mi.code_size - 1u + (uint32_t)sizeof(inject);
            std::vector<uint8_t> body;
            body.reserve(12 + new_code_size + 4 + sl_mi.eh_size);
            append_fat_hdr(body, 0x301B, (std::max)(sl_mi.max_stack, (uint16_t)6), new_code_size, sl_mi.local_sig);
            body.insert(body.end(), sl_mi.code, sl_mi.code + replace_off);
            body.insert(body.end(), inject, inject + sizeof(inject));
            body.insert(body.end(), sl_mi.code + replace_off + 1, sl_mi.code + sl_mi.code_size);
            uint32_t pad = (4u - (new_code_size & 3u)) & 3u;
            for (uint32_t p = 0; p < pad; ++p) body.push_back(0x00);
            body.insert(body.end(), sl_mi.eh_data, sl_mi.eh_data + sl_mi.eh_size);
            if (!patch_managed_method(ruleset_base, tok_upd_track, body.data(), body.size(), "relax_slider_track"))
                FR_ERROR("relax: SliderInputManager.updateTracking patch failed (non-fatal)");
        }
        else
        {
            FR_ERROR("relax: SliderInputManager.updateTracking anchor not found (non-fatal)");
        }
    }
    else
    {
        FR_ERROR("relax: SliderInputManager.updateTracking metadata invalid (non-fatal)");
    }

    // 3. DrawableSpinner.correctButtonPressed()
    // Native Relax spinner button hold regardless of user keybinds
    uint32_t tok_spin_btn = find_method_token(ruleset_base, "osu.Game.Rulesets.Osu.Objects.Drawables", "DrawableSpinner", "correctButtonPressed", 0);
    ManagedMethodInfo sp_mi;
    if (tok_spin_btn && read_managed_method(ruleset_base, tok_spin_btn, &sp_mi) &&
        sp_mi.has_eh && sp_mi.eh_data && sp_mi.eh_size >= 16 && sp_mi.code && sp_mi.code_size > 0)
    {
        uint8_t prefix[] = {
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_relax_hold_active), 0xE0, 0x47,
            0x2C, 0x02,
            0x17, 0x2A
        };
        uint32_t prefix_len = (uint32_t)sizeof(prefix);
        uint32_t new_code_size = prefix_len + sp_mi.code_size;
        std::vector<uint8_t> eh_copy(sp_mi.eh_data, sp_mi.eh_data + sp_mi.eh_size);
        shift_eh_clauses(eh_copy, prefix_len);

        std::vector<uint8_t> body;
        body.reserve(12 + new_code_size + 4 + eh_copy.size());
        append_fat_hdr(body, 0x301B, (std::max)(sp_mi.max_stack, (uint16_t)2), new_code_size, sp_mi.local_sig);
        body.insert(body.end(), prefix, prefix + prefix_len);
        body.insert(body.end(), sp_mi.code, sp_mi.code + sp_mi.code_size);
        uint32_t pad = (4u - (new_code_size & 3u)) & 3u;
        for (uint32_t p = 0; p < pad; ++p) body.push_back(0x00);
        body.insert(body.end(), eh_copy.begin(), eh_copy.end());

        if (!patch_managed_method(ruleset_base, tok_spin_btn, body.data(), body.size(), "relax_spinner_btn"))
            FR_ERROR("relax: DrawableSpinner.correctButtonPressed patch failed (non-fatal)");
    }
    else
    {
        FR_ERROR("relax: DrawableSpinner.correctButtonPressed metadata invalid (non-fatal)");
    }

    relax_found = true;
    return true;
}

#include "lazer/features/aimbot.h"
#include "lazer/features/relax.h"
#include "lazer/features/timewarp.h"
#include "features/relax_imperfect.h"
#include "memory.h"
#include "ui/debug_log.h"
#include "imgui.h"

#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstdint>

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

extern HWND g_hwnd;

bool aimbot_found = false;
alignas(16) uint8_t g_lazer_quad_buf[64] = {0};
alignas(16) uint8_t g_lazer_vec2_buf[16] = {0};
volatile double g_lazer_best_time_offset = -1e9;
volatile bool g_lazer_has_target = false;
alignas(16) uint8_t g_lazer_slider_quad_buf[64] = {0};
alignas(16) uint8_t g_lazer_slider_vec2_buf[16] = {0};
volatile bool g_lazer_has_slider = false;
alignas(16) uint8_t g_lazer_spinner_quad_buf[64] = {0};
alignas(16) uint8_t g_lazer_spinner_vec2_buf[16] = {0};
volatile double g_lazer_spinner_time_off = -1e9;
volatile bool g_lazer_has_spinner = false;

// Update-thread committed frame snapshot (seqlock protected against halfway-frame races)
static volatile int g_lazer_snap_seq = 0;
static volatile bool g_lazer_snap_has_target = false;
static volatile double g_lazer_snap_time_off = -1e9;
alignas(16) static float g_lazer_snap_vec2[2] = { 0.0f, 0.0f };
alignas(16) static float g_lazer_snap_quad_buf[16] = { 0.0f };
static volatile bool g_lazer_snap_has_slider = false;
alignas(16) static float g_lazer_snap_slider_vec2[2] = { 0.0f, 0.0f };
static volatile bool g_lazer_snap_has_spinner = false;
static volatile double g_lazer_snap_spinner_time_off = -1e9;
alignas(16) static float g_lazer_snap_spinner_vec2[2] = { 0.0f, 0.0f };
alignas(16) float g_lazer_aim_vec2[2] = { 0.0f, 0.0f };
volatile bool g_lazer_aim_override = false;
volatile bool g_lazer_clock_running = true;
volatile bool g_lazer_resume_overlay_active = false;
double g_lazer_relax_offset_ms = 0.0;
float g_lazer_debug_tx = 0.0f;
float g_lazer_debug_ty = 0.0f;
int g_lazer_debug_count = 0;
double g_lazer_debug_time_off = 0.0;
int g_lazer_debug_move_count = 0;
volatile int g_lazer_cursor_update_count = 0;
volatile int g_lazer_cursor_apply_count = 0;

static uint32_t lazer_rng_state = 0x9E3779B9u;
static float cur_x = 0.0f;
static float cur_y = 0.0f;
static bool cur_init = false;
static float start_x = 0.0f;
static float start_y = 0.0f;
static float target_x = 0.0f;
static float target_y = 0.0f;
static float off_x = 0.0f;
static float off_y = 0.0f;
static float ctrl_x = 0.0f;
static float ctrl_y = 0.0f;
static float ov_x = 0.0f;
static float ov_y = 0.0f;
static float bn_x = 0.0f;
static float bn_y = 0.0f;
static float entry_tx = 0.0f;
static float entry_ty = 0.0f;
static bool lazer_stream_active = false;
static float st_m0x = 0.0f;
static float st_m0y = 0.0f;
static float st_m1x = 0.0f;
static float st_m1y = 0.0f;
static float cur_vx = 0.0f;
static float cur_vy = 0.0f;
static bool has_cur_vel = false;
static float prev_chord_x = 0.0f;
static float prev_chord_y = 0.0f;
static bool has_prev_chord = false;
static double last_tgt_change_time = -100.0;
static double prev_target_time_off = 1e9;
static float lazer_settled_sec = 0.0f;
static float lazer_stream_drift_phase = 0.0f;
static float cur_radius_px = 48.0f;
static float active_play_sec = 0.0f;
static float lazer_slider_wobble = 0.0f;
static float mouse_drift_x = 0.0f;
static float mouse_drift_y = 0.0f;
static float move_elapsed = 0.0f;
static float move_duration = 0.15f;
static float prev_tx = -1e9f;
static float prev_ty = -1e9f;
static bool lazer_in_motion = false;
static bool slider_active_prev = false;
static float slider_vel_x = 0.0f;
static float slider_vel_y = 0.0f;
static float slider_ball_vx = 0.0f;
static float slider_ball_vy = 0.0f;
static float prev_sl_tx = 0.0f;
static float prev_sl_ty = 0.0f;

static float path_curve_skew = 0.0f;
static float path_m0x = 0.0f;
static float path_m0y = 0.0f;
static float path_m1x = 0.0f;
static float path_m1y = 0.0f;
static bool prev_was_spinner_approach = false;
static bool prev_was_slider_or_spinner = false;
static bool prev_was_spinner_active = false;
static bool prev_snap_alive = false;

static bool lazer_spin_init = false;
static bool lazer_spin_approach_ready = false;
static float lazer_spin_approach_x = 0.0f;
static float lazer_spin_approach_y = 0.0f;
static float lazer_spin_elapsed = 0.0f;
static float lazer_spin_angle = 0.0f;
static float lazer_spin_aspect_base = 0.82f;
static float lazer_spin_tilt_base = -0.45f;
static float lazer_spin_fast_axis = -0.45f;
static float lazer_spin_ramp_dur = 0.30f;
static float lazer_spin_rad_drift_px = 0.0f;
static float lazer_spin_rpm_drift = 0.0f;
static float lazer_spin_tilt_drift = 0.0f;
static float lazer_spin_shape_p1_px = 0.0f;
static float lazer_spin_shape_p2_px = 0.0f;
static float lazer_spin_bias_x = 0.0f;
static float lazer_spin_bias_y = 0.0f;
static float lazer_spin_drift_x = 0.0f;
static float lazer_spin_drift_y = 0.0f;
static float lazer_spin_entry_x = 0.0f;
static float lazer_spin_entry_y = 0.0f;
static float lazer_spin_entry_dur = 0.24f;
static float lazer_spin_entry_r_px = 0.0f;
static float lazer_spin_cur_r_px = 0.0f;
static float lazer_spin_entry_omega = 0.0f;
static float lazer_spin_cur_x = 0.0f;
static float lazer_spin_cur_y = 0.0f;
static float lazer_spin_vx = 0.0f;
static float lazer_spin_vy = 0.0f;

static float trem_slow_x = 0.0f;
static float trem_slow_y = 0.0f;
static float trem_drv_x = 0.0f;
static float trem_drv_y = 0.0f;
static float trem_fast_x = 0.0f;
static float trem_fast_y = 0.0f;

static int wander_mode = 0; // 0: Flow, 1: Rest, 2: Drift, 3: Fidget
static bool was_in_lazer_break = false;
static double last_committed_obj_time = -100.0;
static float wander_vx = 0.0f;
static float wander_vy = 0.0f;
static float wander_ax = 0.0f;
static float wander_ay = 0.0f;
static float wander_sx = 0.0f;
static float wander_sy = 0.0f;
static float wander_cx = 0.0f;
static float wander_cy = 0.0f;
static float wander_phase = 0.0f;
static float wander_sub = 0.0f;
static float wander_dir = 1.0f;
static float wander_ratio = 1.0f;
static float wander_ratio_tgt = 1.0f;
static float wander_elapsed = 0.0f;
static float wander_duration = 1.2f;
static bool wander_init = false;

static inline float next_rand()
{
    uint32_t x = lazer_rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    lazer_rng_state = x;
    return (float)(x & 0x00FFFFFFu) / (float)0x01000000u;
}

static inline float next_rand_normal()
{
    return (next_rand() + next_rand() + next_rand() - 1.5f) * 2.0f;
}

static inline float smoothstep_unit(float t)
{
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

static inline float smootherstep_unit(float t)
{
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

static inline float tablet_flick_ease(float t, bool keep_motion)
{
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    const bool is_mouse = (cfg_aimbot_device != 0);
    const bool is_hover = (!is_mouse && cfg_aimbot_pen_grip != 0);
    const float p = is_mouse ? 1.22f : (is_hover ? 1.34f : 1.26f);
    const float u = 1.0f - powf(1.0f - t, p);
    float s = smoothstep_unit(u);
    if (!is_mouse && !is_hover && u > 0.55f)
    {
        const float b = (u - 0.55f) / 0.45f;
        s = ImClamp(s + (1.0f - s) * 0.11f * b * (1.0f - b), 0.0f, 1.0f);
    }
    else if (is_mouse && !keep_motion && t > 0.58f && t < 0.96f)
    {
        const float m = (t - 0.58f) / 0.38f;
        s = ImClamp(s - 0.025f * sinf(m * 6.2831853f), 0.0f, 1.0f);
    }
    if (keep_motion)
        return (is_mouse ? 0.80f : 0.72f) * s + (is_mouse ? 0.20f : 0.28f) * u;
    return s;
}

static inline float tablet_adaptive_ease(float raw_t, bool keep_motion, float move_dur_s)
{
    const float fast_e = tablet_flick_ease(raw_t, keep_motion);
    const float glide_blend = ImClamp((move_dur_s - 0.09f) / 0.16f, 0.0f, 1.0f);
    if (glide_blend <= 0.001f)
        return fast_e;
    const float sm = smootherstep_unit(raw_t);
    const float smooth_e = keep_motion ? (0.14f * raw_t + 0.86f * sm) : sm;
    return fast_e + (smooth_e - fast_e) * glide_blend;
}

static inline float eval_human_time_curve(float raw_t, bool keep_motion, float move_dur_s, float skew)
{
    const float base_t = tablet_adaptive_ease(raw_t, keep_motion, move_dur_s);
    const float asym = base_t * (1.0f - base_t) * (1.0f - 2.0f * base_t) * 1.15f;
    return ImClamp(base_t + skew * asym, 0.0f, 1.0f);
}

static inline float overshoot_lobe(float raw_t)
{
    if (raw_t <= 0.40f || raw_t >= 1.0f)
        return 0.0f;
    const float u = (raw_t - 0.40f) / 0.60f;
    const float om = 1.0f - u;
    return 28.935185f * u * u * u * om * om;
}

static inline float bounce_next_lobe(float raw_t)
{
    if (raw_t <= 0.64f || raw_t >= 1.0f)
        return 0.0f;
    const float u = (raw_t - 0.64f) / 0.36f;
    return sinf(u * 3.14159265f) * (1.0f - 0.35f * u);
}

static inline float get_lazer_nerve_scale()
{
    if (cfg_aimbot_device != 0 || cfg_aimbot_pen_grip == 0 || active_play_sec <= 40.0f)
        return 1.0f;
    return 1.0f + ImClamp((active_play_sec - 40.0f) / 45.0f, 0.0f, 1.0f) * 0.38f;
}

static inline float get_lazer_pace_scale()
{
    const float d = ImClamp(cfg_fraction_modifier, 0.01f, 5.0f);
    if (d <= 0.50f)
        return 0.56f + 0.44f * (d / 0.50f);
    return 1.0f + 0.35f * (1.0f - expf(-(d - 0.50f) * 0.65f));
}

static inline float get_lazer_approach_lead_sec()
{
    const float d = ImClamp(cfg_fraction_modifier, 0.01f, 5.0f);
    return 0.62f + 0.66f * (1.0f - expf(-d * 0.65f));
}

static inline float get_lazer_glide_fill_ratio()
{
    const float d = ImClamp(cfg_fraction_modifier, 0.01f, 5.0f);
    return 0.68f + 0.26f * (1.0f - expf(-d * 0.72f));
}

static void step_lazer_tremor(float dt, float scale, float amp_scale, float &out_x, float &out_y)
{
    const bool is_mouse = (cfg_aimbot_device != 0);
    const bool is_hover = (!is_mouse && cfg_aimbot_pen_grip != 0);
    const float nerve = get_lazer_nerve_scale();
    const float slow_theta = is_mouse ? 6.0f : (is_hover ? 3.2f : 4.8f);
    const float slow_sigma = is_mouse ? 0.22f : (is_hover ? (1.05f * nerve) : 0.32f);
    const float drv_theta = is_mouse ? 24.0f : (is_hover ? 26.0f : 32.0f);
    const float fast_theta = is_mouse ? 16.0f : (is_hover ? 18.0f : 22.0f);
    const float fast_sigma = is_mouse ? 0.24f : (is_hover ? (1.55f * nerve) : 0.36f);

    const float e_slow = expf(-slow_theta * dt);
    const float s_slow = slow_sigma * sqrtf(ImMax(0.0f, 1.0f - e_slow * e_slow));
    trem_slow_x = trem_slow_x * e_slow + next_rand_normal() * s_slow;
    trem_slow_y = trem_slow_y * e_slow + next_rand_normal() * s_slow;

    const float e_drv = expf(-drv_theta * dt);
    const float s_drv = fast_sigma * sqrtf(ImMax(0.0f, 1.0f - e_drv * e_drv));
    trem_drv_x = trem_drv_x * e_drv + next_rand_normal() * s_drv;
    trem_drv_y = trem_drv_y * e_drv + next_rand_normal() * s_drv;

    const float e_fast = expf(-fast_theta * dt);
    trem_fast_x = trem_fast_x * e_fast + trem_drv_x * (1.0f - e_fast);
    trem_fast_y = trem_fast_y * e_fast + trem_drv_y * (1.0f - e_fast);

    float tx = (trem_slow_x + trem_fast_x) * amp_scale;
    float ty = (trem_slow_y + trem_fast_y) * amp_scale;
    const float max_pf = (is_mouse ? 0.65f : (is_hover ? (2.6f * nerve) : 0.90f)) * ImMax(amp_scale, 0.05f);
    const float len_sq = tx * tx + ty * ty;
    if (len_sq > max_pf * max_pf && len_sq > 1.0e-6f)
    {
        const float sc = max_pf / sqrtf(len_sq);
        tx *= sc;
        ty *= sc;
    }
    out_x = tx * scale;
    out_y = ty * scale;
}

static void move_client_mouse(float cx, float cy)
{
    cur_x = cx;
    cur_y = cy;
    cur_init = true;

    g_lazer_aim_vec2[0] = cx;
    g_lazer_aim_vec2[1] = cy;
    g_lazer_aim_override = true;
    g_lazer_debug_move_count++;
}

void init_aimbot_lazer(uintptr_t ruleset_base)
{
    if (!ruleset_base)
    {
        FR_ERROR("aimbot: osu.Game.Rulesets.Osu.dll not loaded");
        aimbot_found = false;
        return;
    }

    // OsuCursorContainer.Update()
    // Token 0x06000171 in osu.Game.Rulesets.Osu.dll (2026.1117.0-lazer)
    // Prefix (99 bytes) + Update-thread commit latch (316 bytes) + Original IL (61 bytes) = 476 bytes (0x01DC)
    uint8_t methodBody[] = {
        // Fat header: Flags=0x3013, MaxStack=4, CodeSize=476 (0x01DC), LocalSig=0x11000038
        0x13, 0x30, 0x04, 0x00, 0xDC, 0x01, 0x00, 0x00, 0x38, 0x00, 0x00, 0x11,

        // Telemetry: g_lazer_cursor_update_count++ (15 bytes)
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_cursor_update_count),
        0xE0, 0x25, 0x4A, 0x17, 0x58, 0x54,

        // Aimbot cursor override prefix (84 bytes)
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_aim_override),
        0xE0,
        0x47,
        0x2C, 0x47,
        0x02,
        0x28, 0x66, 0x04, 0x00, 0x0A,
        0x2C, 0x3F,
        0x73, 0x8E, 0x01, 0x00, 0x0A,
        0x25,
        0x21, INT64_BYTEA((uintptr_t)g_lazer_aim_vec2),
        0xE0,
        0x71, 0x2C, 0x00, 0x00, 0x01,
        0x7D, 0x91, 0x01, 0x00, 0x0A,
        0x02,
        0x28, 0x66, 0x04, 0x00, 0x0A,
        0x7B, 0x92, 0x01, 0x00, 0x0A,
        0x02,
        0x28, 0x66, 0x04, 0x00, 0x0A,
        0x6F, 0x93, 0x01, 0x00, 0x0A,

        // Telemetry: g_lazer_cursor_apply_count++ (15 bytes)
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_cursor_apply_count),
        0xE0, 0x25, 0x4A, 0x17, 0x58, 0x54,

        // Update-thread seqlock commit latch (286 bytes): runs after all HitObjects updated for this frame
        // g_lazer_snap_seq++ (odd = writing)
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_snap_seq),
        0xE0, 0x25, 0x4A, 0x17, 0x58, 0x54,
        // g_lazer_snap_has_target = g_lazer_has_target
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_snap_has_target), 0xE0,
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_has_target), 0xE0, 0x47, 0x52,
        // g_lazer_snap_time_off = g_lazer_best_time_offset
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_snap_time_off), 0xE0,
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_best_time_offset), 0xE0, 0x4F, 0x57,
        // g_lazer_snap_vec2 = *(Vector2*)g_lazer_vec2_buf
        0x21, INT64_BYTEA((uintptr_t)g_lazer_snap_vec2), 0xE0,
        0x21, INT64_BYTEA((uintptr_t)g_lazer_vec2_buf), 0xE0,
        0x71, 0x2C, 0x00, 0x00, 0x01, 0x81, 0x2C, 0x00, 0x00, 0x01,
        // g_lazer_snap_quad_buf = *(Quad*)g_lazer_quad_buf (30 bytes)
        0x21, INT64_BYTEA((uintptr_t)g_lazer_snap_quad_buf), 0xE0,
        0x21, INT64_BYTEA((uintptr_t)g_lazer_quad_buf), 0xE0,
        0x71, 0x86, 0x00, 0x00, 0x01, 0x81, 0x86, 0x00, 0x00, 0x01,
        // g_lazer_snap_has_slider = g_lazer_has_slider
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_snap_has_slider), 0xE0,
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_has_slider), 0xE0, 0x47, 0x52,
        // g_lazer_snap_slider_vec2 = *(Vector2*)g_lazer_slider_vec2_buf
        0x21, INT64_BYTEA((uintptr_t)g_lazer_snap_slider_vec2), 0xE0,
        0x21, INT64_BYTEA((uintptr_t)g_lazer_slider_vec2_buf), 0xE0,
        0x71, 0x2C, 0x00, 0x00, 0x01, 0x81, 0x2C, 0x00, 0x00, 0x01,
        // g_lazer_snap_has_spinner = g_lazer_has_spinner
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_snap_has_spinner), 0xE0,
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_has_spinner), 0xE0, 0x47, 0x52,
        // g_lazer_snap_spinner_time_off = g_lazer_spinner_time_off
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_snap_spinner_time_off), 0xE0,
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_spinner_time_off), 0xE0, 0x4F, 0x57,
        // g_lazer_snap_spinner_vec2 = *(Vector2*)g_lazer_spinner_vec2_buf
        0x21, INT64_BYTEA((uintptr_t)g_lazer_snap_spinner_vec2), 0xE0,
        0x21, INT64_BYTEA((uintptr_t)g_lazer_spinner_vec2_buf), 0xE0,
        0x71, 0x2C, 0x00, 0x00, 0x01, 0x81, 0x2C, 0x00, 0x00, 0x01,
        // g_lazer_snap_seq++ (even = committed)
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_snap_seq),
        0xE0, 0x25, 0x4A, 0x17, 0x58, 0x54,
        // Clear staging buffers for next Update frame
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_has_target), 0xE0, 0x16, 0x52,
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_has_slider), 0xE0, 0x16, 0x52,
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_has_spinner), 0xE0, 0x16, 0x52,
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_best_time_offset), 0xE0,
        0x23, 0x00, 0x00, 0x00, 0x00, 0x65, 0xCD, 0xCD, 0xC1, 0x57, // -1e9

        // Original OsuCursorContainer.Update IL (61 bytes)
        0x02, 0x28, 0x33, 0x02, 0x00, 0x0A, 0x02, 0x7B, 0x82, 0x00, 0x00, 0x04, 0x6F, 0xBF, 0x01, 0x00,
        0x0A, 0x75, 0x20, 0x00, 0x00, 0x02, 0x0A, 0x06, 0x2C, 0x22, 0x06, 0x02, 0x28, 0x69, 0x01, 0x00,
        0x06, 0x6F, 0x52, 0x01, 0x00, 0x06, 0x6F, 0x33, 0x01, 0x00, 0x06, 0x06, 0x02, 0x28, 0x69, 0x01,
        0x00, 0x06, 0x6F, 0x53, 0x01, 0x00, 0x06, 0x6F, 0x35, 0x01, 0x00, 0x06, 0x2A
    };

    if (!patch_managed_method(ruleset_base, 0x06000171, methodBody, sizeof(methodBody), "aimbot"))
    {
        aimbot_found = false;
        return;
    }

    // OsuInputManager.get_AllowUserCursorMovement() -> Token 0x06000024 in osu.Game.Rulesets.Osu.dll
    // Blocks OS physical mouse movement from fighting aimbot while g_lazer_aim_override is active
    uint8_t allowCursorBody[] = {
        0x5A,                                                       // Tiny header: CodeSize = 22
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_aim_override),        // ldc.i8 &g_lazer_aim_override
        0xE0,                                                       // conv.u
        0x47,                                                       // ldind.u1
        0x2C, 0x02,                                                 // brfalse.s +2
        0x16,                                                       // ldc.i4.0
        0x2A,                                                       // ret
        // Original AllowUserCursorMovement IL (7 bytes)
        0x02, 0x7B, 0x02, 0x00, 0x00, 0x04, 0x2A
    };
    if (!patch_managed_method(ruleset_base, 0x06000024, allowCursorBody, sizeof(allowCursorBody), "aimbot_allow_cursor"))
        FR_ERROR("aimbot: AllowUserCursorMovement patch failed (non-fatal)");

    // PassThroughInputManager.syncMousePosition() -> Token 0x06000C88 in osu.Framework.dll
    // Prevents parent UserInputManager from snapping CurrentState.Mouse.Position back to OS mouse every frame
    uintptr_t framework_base = GetModuleBaseAddress(L"osu.Framework.dll");
    if (framework_base)
    {
        uint8_t syncMouseBody[] = {
            // Fat header: Flags=0x3013, MaxStack=3, CodeSize=94 (0x5E), LocalSig=0x1100016A
            0x13, 0x30, 0x03, 0x00, 0x5E, 0x00, 0x00, 0x00, 0x6A, 0x01, 0x00, 0x11,
            // Prefix (14 bytes)
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_aim_override),
            0xE0,
            0x47,
            0x2C, 0x01,                                             // brfalse.s +1
            0x2A,                                                   // ret
            // Original syncMousePosition IL (80 bytes)
            0x02, 0x7B, 0x07, 0x07, 0x00, 0x04, 0x2D, 0x01, 0x2A, 0x02, 0x7B, 0x07, 0x07, 0x00, 0x04, 0x7B,
            0x3E, 0x05, 0x00, 0x04, 0x7B, 0x6F, 0x07, 0x00, 0x04, 0x6F, 0x05, 0x0D, 0x00, 0x06, 0x0A, 0x06,
            0x02, 0x7B, 0x3E, 0x05, 0x00, 0x04, 0x7B, 0x6F, 0x07, 0x00, 0x04, 0x6F, 0x05, 0x0D, 0x00, 0x06,
            0x28, 0xDD, 0x09, 0x00, 0x0A, 0x2C, 0x18, 0x73, 0x45, 0x0D, 0x00, 0x06, 0x25, 0x06, 0x7D, 0x94,
            0x07, 0x00, 0x04, 0x02, 0x7B, 0x3E, 0x05, 0x00, 0x04, 0x02, 0x6F, 0x44, 0x0D, 0x00, 0x06, 0x2A
        };
        if (!patch_managed_method(framework_base, 0x06000C88, syncMouseBody, sizeof(syncMouseBody), "aimbot_sync_mouse"))
            FR_ERROR("aimbot: syncMousePosition patch failed (non-fatal)");
    }
    else
    {
        FR_ERROR("aimbot: osu.Framework.dll not loaded");
    }

    // DrawableSlider.Update() -> Token 0x06000528 in osu.Game.Rulesets.Osu.dll
    // Tracks active Slider Ball screen position while sliding (StartTime <= Current <= EndTime && !Judged)
    uint8_t sliderUpdateBody[] = {
        // Fat header: Flags=0x3013, MaxStack=4, CodeSize=325 (0x145), LocalSig=0x00000000
        0x13, 0x30, 0x04, 0x00, 0x45, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        // Prefix (151 bytes)
        0x21, INT64_BYTEA((uintptr_t)&cfg_aimbot_lock),
        0xE0, 0x47,
        0x39, INT32_BYTEA(135),                                     // brfalse skip_prefix
        0x02, 0x6F, 0xC3, 0x01, 0x00, 0x0A,                         // this.get_Judged()
        0x3A, INT32_BYTEA(124),                                     // brtrue skip_prefix
        0x02, 0x28, 0x50, 0x01, 0x00, 0x0A, 0x7B, 0x51, 0x01, 0x00, 0x0A, // Time.Current
        0x02, 0x28, 0x0E, 0x05, 0x00, 0x06, 0x6F, 0xC6, 0x00, 0x00, 0x0A, // HitObject.get_StartTime()
        0x32, 100,                                                  // blt.s skip_prefix
        0x02, 0x28, 0x50, 0x01, 0x00, 0x0A, 0x7B, 0x51, 0x01, 0x00, 0x0A, // Time.Current
        0x02, 0x28, 0x0E, 0x05, 0x00, 0x06, 0x6F, 0x63, 0x04, 0x00, 0x06, // HitObject.get_EndTime()
        0x30, 76,                                                   // bgt.s skip_prefix
        0x02, 0x28, 0x12, 0x05, 0x00, 0x06,                         // this.get_Ball()
        0x2C, 68,                                                   // brfalse.s skip_prefix
        0x21, INT64_BYTEA((uintptr_t)g_lazer_slider_quad_buf),
        0xE0,
        0x02, 0x28, 0x12, 0x05, 0x00, 0x06,                         // this.get_Ball()
        0x6F, 0x1A, 0x01, 0x00, 0x0A,                               // get_ScreenSpaceDrawQuad()
        0x81, 0x86, 0x00, 0x00, 0x01,                               // stobj Quad
        0x21, INT64_BYTEA((uintptr_t)g_lazer_slider_vec2_buf),
        0xE0,
        0x21, INT64_BYTEA((uintptr_t)g_lazer_slider_quad_buf),
        0xE0,
        0x28, 0x5A, 0x01, 0x00, 0x0A,                               // Quad.get_Centre()
        0x81, 0x2C, 0x00, 0x00, 0x01,                               // stobj Vector2
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_has_slider),
        0xE0, 0x17, 0x52,                                           // g_lazer_has_slider = 1
        // Original DrawableSlider.Update IL (174 bytes)
        0x02, 0x28, 0x9C, 0x04, 0x00, 0x0A, 0x02, 0x7B, 0xFC, 0x01, 0x00, 0x04, 0x02, 0x7B, 0xF5, 0x01,
        0x00, 0x04, 0x6F, 0xC9, 0x05, 0x00, 0x06, 0x6F, 0xA4, 0x02, 0x00, 0x0A, 0x02, 0x7B, 0xFA, 0x01,
        0x00, 0x04, 0x39, 0x86, 0x00, 0x00, 0x00, 0x02, 0x7B, 0xFC, 0x01, 0x00, 0x04, 0x6F, 0x40, 0x01,
        0x00, 0x0A, 0x2C, 0x54, 0x02, 0x28, 0x50, 0x01, 0x00, 0x0A, 0x7B, 0x51, 0x01, 0x00, 0x0A, 0x02,
        0x28, 0x0E, 0x05, 0x00, 0x06, 0x6F, 0xC6, 0x00, 0x00, 0x0A, 0x37, 0x3C, 0x02, 0x7B, 0xFA, 0x01,
        0x00, 0x04, 0x6F, 0x9D, 0x04, 0x00, 0x0A, 0x2D, 0x0B, 0x02, 0x7B, 0xFA, 0x01, 0x00, 0x04, 0x6F,
        0x9E, 0x04, 0x00, 0x0A, 0x02, 0x7B, 0xFA, 0x01, 0x00, 0x04, 0x6F, 0x9F, 0x04, 0x00, 0x0A, 0x02,
        0x02, 0x02, 0x28, 0x12, 0x05, 0x00, 0x06, 0x28, 0xF8, 0x04, 0x00, 0x06, 0x6C, 0x28, 0xA0, 0x04,
        0x00, 0x0A, 0x6F, 0x4B, 0x03, 0x00, 0x0A, 0x2A, 0x02, 0x7B, 0xFA, 0x01, 0x00, 0x04, 0x6F, 0xA1,
        0x04, 0x00, 0x0A, 0x2D, 0x0D, 0x02, 0x7B, 0xFA, 0x01, 0x00, 0x04, 0x6F, 0x9D, 0x04, 0x00, 0x0A,
        0x2C, 0x0B, 0x02, 0x7B, 0xFA, 0x01, 0x00, 0x04, 0x6F, 0x8F, 0x04, 0x00, 0x0A, 0x2A
    };
    if (!patch_managed_method(ruleset_base, 0x06000528, sliderUpdateBody, sizeof(sliderUpdateBody), "aimbot_slider"))
        FR_ERROR("aimbot: DrawableSlider.Update patch failed (non-fatal)");

    // DrawableSpinner.UpdateAfterChildren() -> Token 0x060005AA in osu.Game.Rulesets.Osu.dll
    // Captures active or approaching Spinner center & time offset (StartTime - 1200ms .. EndTime, !Result.HasResult)
    uint8_t spinnerUpdateBody[] = {
        // Fat header: Flags=0x3013, MaxStack=4, CodeSize=320 (0x140), LocalSig=0x00000000
        0x13, 0x30, 0x04, 0x00, 0x40, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        // Prefix (203 bytes)
        0x21, INT64_BYTEA((uintptr_t)&cfg_aimbot_lock),
        0xE0, 0x47,
        0x39, INT32_BYTEA(187),                                     // brfalse skip_prefix
        0x21, INT64_BYTEA((uintptr_t)&cfg_spins_per_minute),
        0xE0, 0x4A,
        0x39, INT32_BYTEA(171),                                     // brfalse skip_prefix
        0x02, 0x28, 0x8F, 0x05, 0x00, 0x06, 0x6F, 0xCD, 0x04, 0x00, 0x0A, // this.get_Result().get_HasResult()
        0x3A, INT32_BYTEA(155),                                     // brtrue skip_prefix
        0x02, 0x28, 0x50, 0x01, 0x00, 0x0A, 0x7B, 0x51, 0x01, 0x00, 0x0A, // Time.Current
        0x02, 0x28, 0x8E, 0x05, 0x00, 0x06, 0x6F, 0xC6, 0x00, 0x00, 0x0A, // HitObject.get_StartTime()
        0x23, 0x00, 0x00, 0x00, 0x00, 0x00, 0xC0, 0x92, 0x40,       // 1200.0
        0x59,                                                       // StartTime - 1200.0
        0x32, 121,                                                  // blt.s skip_prefix
        0x02, 0x28, 0x50, 0x01, 0x00, 0x0A, 0x7B, 0x51, 0x01, 0x00, 0x0A, // Time.Current
        0x02, 0x28, 0x8E, 0x05, 0x00, 0x06, 0x6F, 0xA7, 0x04, 0x00, 0x06, // HitObject.get_EndTime()
        0x30, 97,                                                   // bgt.s skip_prefix
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_spinner_time_off),
        0xE0,
        0x02, 0x28, 0x50, 0x01, 0x00, 0x0A, 0x7B, 0x51, 0x01, 0x00, 0x0A, // Time.Current
        0x02, 0x28, 0x8E, 0x05, 0x00, 0x06, 0x6F, 0xC6, 0x00, 0x00, 0x0A, // HitObject.get_StartTime()
        0x59, 0x57,                                                 // g_lazer_spinner_time_off = Current - StartTime
        0x21, INT64_BYTEA((uintptr_t)g_lazer_spinner_quad_buf),
        0xE0,
        0x02, 0x6F, 0x1A, 0x01, 0x00, 0x0A,                         // this.get_ScreenSpaceDrawQuad()
        0x81, 0x86, 0x00, 0x00, 0x01,                               // stobj Quad
        0x21, INT64_BYTEA((uintptr_t)g_lazer_spinner_vec2_buf),
        0xE0,
        0x21, INT64_BYTEA((uintptr_t)g_lazer_spinner_quad_buf),
        0xE0,
        0x28, 0x5A, 0x01, 0x00, 0x0A,                               // Quad.get_Centre()
        0x81, 0x2C, 0x00, 0x00, 0x01,                               // stobj Vector2
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_has_spinner),
        0xE0, 0x17, 0x52,                                           // g_lazer_has_spinner = 1
        // Original DrawableSpinner.UpdateAfterChildren IL (117 bytes)
        0x02, 0x28, 0xA2, 0x04, 0x00, 0x0A, 0x02, 0x28, 0x8F, 0x05, 0x00, 0x06, 0x7C, 0x8F, 0x02, 0x00,
        0x04, 0x28, 0x8E, 0x02, 0x00, 0x0A, 0x2D, 0x28, 0x02, 0x28, 0x92, 0x05, 0x00, 0x06, 0x6F, 0x45,
        0x03, 0x00, 0x06, 0x2C, 0x1B, 0x02, 0x28, 0x8F, 0x05, 0x00, 0x06, 0x02, 0x28, 0x50, 0x01, 0x00,
        0x0A, 0x7B, 0x51, 0x01, 0x00, 0x0A, 0x73, 0x8F, 0x02, 0x00, 0x0A, 0x7D, 0x8F, 0x02, 0x00, 0x04,
        0x02, 0x28, 0x50, 0x01, 0x00, 0x0A, 0x7B, 0x51, 0x01, 0x00, 0x0A, 0x02, 0x28, 0x8E, 0x05, 0x00,
        0x06, 0x6F, 0xA7, 0x04, 0x00, 0x06, 0x35, 0x16, 0x02, 0x7B, 0x0E, 0x02, 0x00, 0x04, 0x02, 0x28,
        0x8F, 0x05, 0x00, 0x06, 0x6F, 0x89, 0x07, 0x00, 0x06, 0x6F, 0x55, 0x03, 0x00, 0x06, 0x02, 0x28,
        0xAB, 0x05, 0x00, 0x06, 0x2A
    };
    if (!patch_managed_method(ruleset_base, 0x060005AA, spinnerUpdateBody, sizeof(spinnerUpdateBody), "aimbot_spinner"))
        FR_ERROR("aimbot: DrawableSpinner.UpdateAfterChildren patch failed (non-fatal)");

    // OsuResumeOverlay.PopIn() -> Token 0x060000B5 in osu.Game.Rulesets.Osu.dll
    // Sets g_lazer_resume_overlay_active = 1 while "Click the orange cursor to resume" is shown
    uint8_t resumePopInBody[] = {
        // Fat header: Flags=0x3013, MaxStack=4, CodeSize=182 (0xB6), LocalSig=0x11000020
        0x13, 0x30, 0x04, 0x00, 0xB6, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x11,
        // Prefix (12 bytes): g_lazer_resume_overlay_active = 1
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_resume_overlay_active),
        0xE0, 0x17, 0x52,
        // Original OsuResumeOverlay.PopIn IL (170 bytes)
        0x02, 0x28, 0x57, 0x01, 0x00, 0x0A, 0x7B, 0x58, 0x01, 0x00, 0x0A, 0x2C, 0x2F, 0x02, 0x28, 0xB2,
        0x00, 0x00, 0x06, 0x25, 0x2D, 0x04, 0x26, 0x16, 0x2B, 0x20, 0x02, 0x28, 0x57, 0x01, 0x00, 0x0A,
        0x6F, 0x59, 0x01, 0x00, 0x0A, 0x6F, 0x1A, 0x01, 0x00, 0x0A, 0x0A, 0x12, 0x00, 0x28, 0x5A, 0x01,
        0x00, 0x0A, 0x6F, 0x5B, 0x01, 0x00, 0x0A, 0x16, 0xFE, 0x01, 0x2C, 0x07, 0x02, 0x28, 0x5C, 0x01,
        0x00, 0x0A, 0x2A, 0x02, 0x28, 0x5D, 0x01, 0x00, 0x0A, 0x02, 0x28, 0x57, 0x01, 0x00, 0x0A, 0x6F,
        0x59, 0x01, 0x00, 0x0A, 0x6F, 0x5E, 0x01, 0x00, 0x0A, 0x02, 0x7B, 0x3C, 0x00, 0x00, 0x04, 0x02,
        0x02, 0x28, 0x57, 0x01, 0x00, 0x0A, 0x6F, 0x59, 0x01, 0x00, 0x0A, 0x6F, 0x1A, 0x01, 0x00, 0x0A,
        0x0A, 0x12, 0x00, 0x28, 0x5A, 0x01, 0x00, 0x0A, 0x28, 0x5F, 0x01, 0x00, 0x0A, 0x6F, 0x60, 0x01,
        0x00, 0x0A, 0x02, 0x7B, 0x3D, 0x00, 0x00, 0x04, 0x6F, 0xEE, 0x0B, 0x00, 0x06, 0x02, 0x7B, 0x3E,
        0x00, 0x00, 0x04, 0x2D, 0x14, 0x02, 0x02, 0x73, 0x6C, 0x01, 0x00, 0x06, 0x25, 0x0B, 0x7D, 0x3E,
        0x00, 0x00, 0x04, 0x07, 0x6F, 0x7C, 0x00, 0x00, 0x0A, 0x2A
    };
    if (!patch_managed_method(ruleset_base, 0x060000B5, resumePopInBody, sizeof(resumePopInBody), "aimbot_resume_popin"))
        FR_ERROR("aimbot: OsuResumeOverlay.PopIn patch failed (non-fatal)");

    // OsuResumeOverlay.PopOut() -> Token 0x060000B6 in osu.Game.Rulesets.Osu.dll
    // Clears g_lazer_resume_overlay_active = 0 when gameplay resumes
    uint8_t resumePopOutBody[] = {
        // Fat header: Flags=0x3013, MaxStack=4, CodeSize=65 (0x41), LocalSig=0x00000000
        0x13, 0x30, 0x04, 0x00, 0x41, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        // Prefix (12 bytes): g_lazer_resume_overlay_active = 0
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_resume_overlay_active),
        0xE0, 0x16, 0x52,
        // Original OsuResumeOverlay.PopOut IL (53 bytes)
        0x02, 0x28, 0x61, 0x01, 0x00, 0x0A, 0x02, 0x7B, 0x3E, 0x00, 0x00, 0x04, 0x25, 0x2D, 0x03, 0x26,
        0x2B, 0x06, 0x16, 0x28, 0x62, 0x01, 0x00, 0x0A, 0x02, 0x14, 0x7D, 0x3E, 0x00, 0x00, 0x04, 0x02,
        0x28, 0x57, 0x01, 0x00, 0x0A, 0x25, 0x2D, 0x02, 0x26, 0x2A, 0x28, 0x59, 0x01, 0x00, 0x0A, 0x6F,
        0x63, 0x01, 0x00, 0x0A, 0x2A
    };
    if (!patch_managed_method(ruleset_base, 0x060000B6, resumePopOutBody, sizeof(resumePopOutBody), "aimbot_resume_popout"))
        FR_ERROR("aimbot: OsuResumeOverlay.PopOut patch failed (non-fatal)");

    // FramedBeatmapClock.Update() -> Token 0x0600C46C in osu.Game.dll
    // Tracks real-time gameplay clock running state so Aimbot immediately yields mouse when paused (including breaks/intros)
    uintptr_t game_base = GetModuleBaseAddress(L"osu.Game.dll");
    if (game_base)
    {
        uint8_t clockUpdateBody[] = {
            // Fat header: Flags=0x3013, MaxStack=3, CodeSize=90 (0x5A), LocalSig=0x00000000
            0x13, 0x30, 0x03, 0x00, 0x5A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            // Prefix (22 bytes): g_lazer_clock_running = this.finalClockSource.get_IsRunning()
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_clock_running),
            0xE0,
            0x02,
            0x7B, 0x42, 0x5E, 0x00, 0x04,                           // ldfld finalClockSource
            0x6F, 0x2D, 0x10, 0x00, 0x0A,                           // callvirt IClock.get_IsRunning
            0x52,                                                   // stind.i1
            // Original FramedBeatmapClock.Update IL (68 bytes)
            0x02, 0x28, 0xE4, 0x04, 0x00, 0x0A, 0x02, 0x7B, 0x42, 0x5E, 0x00, 0x04, 0x6F, 0xCF, 0x41, 0x00,
            0x0A, 0x02, 0x6F, 0x45, 0x02, 0x00, 0x0A, 0x6F, 0x22, 0x09, 0x00, 0x0A, 0x23, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x2E, 0x1C, 0x02, 0x02, 0x6F, 0x45, 0x02, 0x00, 0x0A, 0x6F, 0x22,
            0x09, 0x00, 0x0A, 0x23, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFE, 0x04, 0x28, 0x68,
            0xC4, 0x00, 0x06, 0x2A
        };
        if (!patch_managed_method(game_base, 0x0600C46C, clockUpdateBody, sizeof(clockUpdateBody), "aimbot_clock_running"))
            FR_ERROR("aimbot: FramedBeatmapClock.Update patch failed (non-fatal)");
    }

    aimbot_found = relax_found;
}

// Spring-damped continuous steering in screen space so break states transition without dead stops
static void steer_lazer_idle(float des_x, float des_y, float des_vx, float des_vy,
                             float pos_gain, float vel_gain, float max_accel, float max_speed, float dt)
{
    const float tvx = des_vx + (des_x - cur_x) * pos_gain;
    const float tvy = des_vy + (des_y - cur_y) * pos_gain;
    float ax = (tvx - wander_vx) * vel_gain;
    float ay = (tvy - wander_vy) * vel_gain;
    const float alen = sqrtf(ax * ax + ay * ay);
    if (alen > max_accel && alen > 1.0e-5f)
    {
        ax *= max_accel / alen;
        ay *= max_accel / alen;
    }
    wander_vx += ax * dt;
    wander_vy += ay * dt;
    const float vlen = sqrtf(wander_vx * wander_vx + wander_vy * wander_vy);
    if (vlen > max_speed && vlen > 1.0e-5f)
    {
        wander_vx *= max_speed / vlen;
        wander_vy *= max_speed / vlen;
    }
    cur_x += wander_vx * dt;
    cur_y += wander_vy * dt;
}

static void pick_lazer_idle_mode(float w, float h, bool is_entry)
{
    const int style = ImClamp(cfg_aimbot_idle_style, 0, 2);
    const float rest_ratio = ImClamp(cfg_aimbot_idle_rest_bias / 100.0f, 0.0f, 1.0f);
    float eff_rest = 0.0f;
    if (style == 0) eff_rest = ImClamp(rest_ratio * 0.90f, 0.0f, 0.85f);
    else if (style == 2) eff_rest = ImClamp(0.45f + 0.48f * rest_ratio, 0.0f, 0.92f);

    wander_elapsed = 0.0f;
    const float r = next_rand();
    int next_mode = 0;
    if (style == 1)
        next_mode = (r < 0.72f) ? 0 : ((r < 0.92f) ? 2 : 3);
    else if (is_entry)
    {
        if (style == 2 && r < eff_rest)
            next_mode = 1;
        else if (has_cur_vel && (wander_vx * wander_vx + wander_vy * wander_vy) > 900.0f)
            next_mode = (next_rand() < 0.72f) ? 0 : 2;
        else
            next_mode = (next_rand() < 0.56f) ? 2 : 0;
    }
    else if (wander_mode == 1)
        next_mode = (r < 0.64f) ? 2 : ((r < 0.76f) ? 3 : 0);
    else if (r < eff_rest)
        next_mode = 1;
    else if (r < eff_rest + 0.10f)
        next_mode = 3;
    else
        next_mode = (next_rand() < 0.56f) ? 0 : 2;

    wander_mode = next_mode;
    if (wander_mode == 0)
    {
        if (is_entry)
        {
            const float dx = cur_x - w * 0.5f;
            const float dy = cur_y - h * 0.5f;
            wander_phase = (dx * dx + dy * dy > 100.0f) ? atan2f(dy, dx) : (next_rand() * 6.2831853f);
            wander_sub = next_rand() * 6.2831853f;
            const float v_sq = wander_vx * wander_vx + wander_vy * wander_vy;
            if (v_sq > 400.0f)
            {
                const float swirl = wander_vx * (-sinf(wander_phase)) + wander_vy * cosf(wander_phase);
                wander_dir = (swirl >= 0.0f) ? 1.0f : -1.0f;
            }
            else
            {
                wander_dir = (next_rand() >= 0.5f) ? 1.0f : -1.0f;
            }
            wander_ratio = (next_rand() < 0.45f) ? 2.0f : 1.0f;
            wander_ratio_tgt = wander_ratio;
        }
        else
        {
            wander_ratio_tgt = (next_rand() < 0.55f) ? 2.0f : 1.0f;
            if (next_rand() < 0.25f) wander_dir = -wander_dir;
        }
        wander_duration = 1.8f + next_rand() * 1.8f;
    }
    else if (wander_mode == 1)
    {
        // Coast gently to rest near current area instead of sprinting mid-screen to stop
        const float coast_x = cur_x + wander_vx * 0.24f;
        const float coast_y = cur_y + wander_vy * 0.24f;
        wander_ax = ImClamp(0.88f * coast_x + 0.12f * w * (0.43f + next_rand() * 0.14f), w * 0.14f, w * 0.86f);
        wander_ay = ImClamp(0.88f * coast_y + 0.12f * h * (0.47f + next_rand() * 0.14f), h * 0.14f, h * 0.86f);
        wander_duration = 1.05f + next_rand() * (1.0f + eff_rest);
    }
    else if (wander_mode == 2)
    {
        wander_sx = cur_x;
        wander_sy = cur_y;
        wander_ax = w * (0.24f + next_rand() * 0.52f);
        wander_ay = h * (0.24f + next_rand() * 0.54f);
        const float mx = (wander_sx + wander_ax) * 0.5f;
        const float my = (wander_sy + wander_ay) * 0.5f;
        const float dx = wander_ax - wander_sx;
        const float dy = wander_ay - wander_sy;
        const float d = sqrtf(dx * dx + dy * dy);
        if (d > 10.0f)
        {
            const float bow = d * (0.14f + 0.16f * next_rand()) * ((next_rand() >= 0.5f) ? 1.0f : -1.0f);
            wander_cx = ImClamp(mx + (-dy / d) * bow, w * 0.14f, w * 0.86f);
            wander_cy = ImClamp(my + (dx / d) * bow, h * 0.14f, h * 0.86f);
        }
        else
        {
            wander_cx = mx;
            wander_cy = my;
        }
        wander_duration = 0.95f + next_rand() * 0.95f;
    }
    else
    {
        wander_ax = ImClamp(cur_x + wander_vx * 0.08f, w * 0.18f, w * 0.82f);
        wander_ay = ImClamp(cur_y + wander_vy * 0.08f, h * 0.20f, h * 0.80f);
        wander_phase = next_rand() * 6.2831853f;
        wander_duration = 0.45f + next_rand() * 0.38f;
    }
}

static void update_lazer_idle_wander(float w, float h, float dt)
{
    const float scale = h / 480.0f;
    const float speed_px = ImClamp(cfg_aimbot_wander_speed, 120.0f, 1200.0f) * scale;

    if (!wander_init)
    {
        if (has_cur_vel)
        {
            wander_vx = cur_vx * 0.72f;
            wander_vy = cur_vy * 0.72f;
            const float vlen = sqrtf(wander_vx * wander_vx + wander_vy * wander_vy);
            const float max_seed = speed_px * 1.10f;
            if (vlen > max_seed && vlen > 1.0e-5f)
            {
                wander_vx *= max_seed / vlen;
                wander_vy *= max_seed / vlen;
            }
        }
        else
        {
            wander_vx = 0.0f;
            wander_vy = 0.0f;
        }
        pick_lazer_idle_mode(w, h, true);
        wander_init = true;
    }

    wander_elapsed += dt;
    if (wander_elapsed >= wander_duration)
        pick_lazer_idle_mode(w, h, false);

    if (wander_mode == 0)
    {
        const float base_spd = ImClamp(cfg_aimbot_wander_speed, 120.0f, 1200.0f);
        const float omega = (base_spd / 135.0f) * (0.76f + 0.24f * sinf(wander_sub));
        wander_phase += wander_dir * omega * dt;
        wander_sub += dt * 0.65f;
        wander_ratio += (wander_ratio_tgt - wander_ratio) * (1.0f - expf(-1.5f * dt));

        const float cx = w * 0.50f + (w * 0.05f) * sinf(wander_sub * 0.43f);
        const float cy = h * 0.50f + (h * 0.045f) * cosf(wander_sub * 0.37f);
        const float rx = w * 0.20f + (w * 0.04f) * sinf(wander_sub * 0.29f + 0.7f);
        const float ry = h * 0.18f + (h * 0.04f) * cosf(wander_sub * 0.31f + 1.2f);
        const float th = wander_phase;
        const float th_y = th * wander_ratio + 0.4f * sinf(wander_sub * 0.5f);
        const float tilt = 0.28f * sinf(wander_sub * 0.23f);
        const float ct = cosf(tilt), st = sinf(tilt);
        const float lx = rx * cosf(th);
        const float ly = ry * sinf(th_y);
        const float des_x = cx + lx * ct - ly * st;
        const float des_y = cy + lx * st + ly * ct;

        const float dth = wander_dir * omega;
        const float dlx = -rx * sinf(th) * dth;
        const float dly = ry * cosf(th_y) * dth * wander_ratio;
        const float dvx = dlx * ct - dly * st;
        const float dvy = dlx * st + dly * ct;
        steer_lazer_idle(des_x, des_y, dvx, dvy, 3.6f, 8.2f, speed_px * 4.2f, speed_px * 1.10f, dt);
    }
    else if (wander_mode == 1)
    {
        const float bx = (1.1f * sinf(wander_elapsed * 1.7f) + 0.4f * cosf(wander_elapsed * 3.1f)) * scale;
        const float by = (1.3f * cosf(wander_elapsed * 1.3f) + 0.4f * sinf(wander_elapsed * 2.7f)) * scale;
        steer_lazer_idle(wander_ax + bx + mouse_drift_x * 0.25f, wander_ay + by + mouse_drift_y * 0.25f,
                         0.0f, 0.0f, 3.6f, 6.2f, speed_px * 1.8f, speed_px * 0.45f, dt);
        const float drift_decay = expf(-2.8f * dt);
        mouse_drift_x *= drift_decay;
        mouse_drift_y *= drift_decay;
    }
    else if (wander_mode == 2)
    {
        const float T = (wander_duration > 0.2f) ? wander_duration : 1.0f;
        const float u = ImClamp(wander_elapsed / T, 0.0f, 1.0f);
        const float u2 = u * u, u3 = u2 * u;
        const float s = u3 * (u * (u * 6.0f - 15.0f) + 10.0f);
        const float a = 1.0f - s;
        const float des_x = a * a * wander_sx + 2.0f * a * s * wander_cx + s * s * wander_ax;
        const float des_y = a * a * wander_sy + 2.0f * a * s * wander_cy + s * s * wander_ay;
        const float ds_dt = (30.0f * u2 * (1.0f - u) * (1.0f - u)) / T;
        const float dvx = (2.0f * a * (wander_cx - wander_sx) + 2.0f * s * (wander_ax - wander_cx)) * ds_dt;
        const float dvy = (2.0f * a * (wander_cy - wander_sy) + 2.0f * s * (wander_ay - wander_cy)) * ds_dt;
        steer_lazer_idle(des_x, des_y, dvx, dvy, 5.5f, 8.5f, speed_px * 3.2f, speed_px * 0.60f, dt);
    }
    else
    {
        const float T = (wander_duration > 0.2f) ? wander_duration : 0.6f;
        const float u = ImClamp(wander_elapsed / T, 0.0f, 1.0f);
        const float env = sinf(u * 3.14159265f);
        const float amp = 11.0f * scale * env;
        const float ph = wander_elapsed * 10.5f;
        const float ca = cosf(wander_phase), sa = sinf(wander_phase);
        const float wx = amp * sinf(ph);
        const float wy = amp * 0.45f * sinf(ph * 2.0f + 0.6f);
        const float dwx = amp * 10.5f * cosf(ph);
        const float dwy = amp * 0.90f * 10.5f * cosf(ph * 2.0f + 0.6f);
        steer_lazer_idle(wander_ax + wx * ca - wy * sa, wander_ay + wx * sa + wy * ca,
                         dwx * ca - dwy * sa, dwx * sa + dwy * ca, 8.5f, 12.0f, speed_px * 3.8f, speed_px * 0.72f, dt);
    }

    const float prev_bx = ImClamp(cur_x, w * 0.08f, w * 0.92f);
    const float prev_by = ImClamp(cur_y, h * 0.08f, h * 0.92f);
    cur_vx = wander_vx;
    cur_vy = wander_vy;
    has_cur_vel = true;
    float rtx = 0.0f, rty = 0.0f;
    const float idle_trem_amp = (wander_mode == 1) ? ((cfg_aimbot_device == 0 && cfg_aimbot_pen_grip != 0) ? 0.75f : 0.40f) : 0.28f;
    step_lazer_tremor(dt, scale, idle_trem_amp, rtx, rty);
    move_client_mouse(prev_bx + rtx, prev_by + rty);
    cur_x = prev_bx;
    cur_y = prev_by;
}

static void hold_lazer_tremor(float dt, float scale, float trem_amp)
{
    const float bx = cur_x, by = cur_y;
    float hx = 0.0f, hy = 0.0f;
    step_lazer_tremor(dt, scale, trem_amp, hx, hy);
    move_client_mouse(bx + hx, by + hy);
    cur_x = bx;
    cur_y = by;
}

static void coast_lazer_idle_tremor(float w, float h, float dt, float scale)
{
    if (has_cur_vel)
    {
        cur_x = ImClamp(cur_x + cur_vx * dt, w * 0.06f, w * 0.94f);
        cur_y = ImClamp(cur_y + cur_vy * dt, h * 0.06f, h * 0.94f);
        const float decay = expf(-9.0f * dt);
        cur_vx *= decay;
        cur_vy *= decay;
        if (cur_vx * cur_vx + cur_vy * cur_vy < 16.0f)
            has_cur_vel = false;
    }
    hold_lazer_tremor(dt, scale, 0.70f);
}

static void clamp_lazer_total_offset_px(float ox, float oy, float &tx, float &ty)
{
    const float max_total_px = cur_radius_px * 0.84f;
    const float tot_x = ox + tx;
    const float tot_y = oy + ty;
    const float tot_sq = tot_x * tot_x + tot_y * tot_y;
    if (tot_sq > max_total_px * max_total_px && tot_sq > 1.0e-5f)
    {
        const float sc = max_total_px / sqrtf(tot_sq);
        tx = tot_x * sc - ox;
        ty = tot_y * sc - oy;
    }
}

static void step_lazer_motion(float dt, float scale)
{
    const float prev_px = cur_x;
    const float prev_py = cur_y;
    move_elapsed += dt;
    const float raw_t = ImClamp(move_elapsed / move_duration, 0.0f, 1.0f);

    float nx_pos = 0.0f, ny_pos = 0.0f;
    float tx = 0.0f, ty = 0.0f;
    if (lazer_stream_active)
    {
        const float t = raw_t;
        const float t2 = t * t;
        const float t3 = t2 * t;
        const float h00 = 2.0f * t3 - 3.0f * t2 + 1.0f;
        const float h10 = t3 - 2.0f * t2 + t;
        const float h01 = -2.0f * t3 + 3.0f * t2;
        const float h11 = t3 - t2;

        step_lazer_tremor(dt, scale, 0.20f, tx, ty);
        clamp_lazer_total_offset_px(off_x, off_y, tx, ty);
        nx_pos = h00 * start_x + h10 * st_m0x + h01 * target_x + h11 * st_m1x + tx;
        ny_pos = h00 * start_y + h10 * st_m0y + h01 * target_y + h11 * st_m1y + ty;
    }
    else
    {
        const float t = eval_human_time_curve(raw_t, lazer_in_motion || (move_duration < 0.12f), move_duration, path_curve_skew);
        const float t2 = t * t;
        const float t3 = t2 * t;
        const float h00 = 2.0f * t3 - 3.0f * t2 + 1.0f;
        const float h10 = t3 - 2.0f * t2 + t;
        const float h01 = -2.0f * t3 + 3.0f * t2;
        const float h11 = t3 - t2;
        const float ov = overshoot_lobe(raw_t);
        const float bn = bounce_next_lobe(raw_t);
        step_lazer_tremor(dt, scale, 0.15f + 0.85f * smoothstep_unit(raw_t * raw_t), tx, ty);
        if (raw_t > 0.75f)
            clamp_lazer_total_offset_px(off_x, off_y, tx, ty);
        nx_pos = h00 * start_x + h10 * path_m0x + h01 * target_x + h11 * path_m1x + ov_x * ov + bn_x * bn + tx;
        ny_pos = h00 * start_y + h10 * path_m0y + h01 * target_y + h11 * path_m1y + ov_y * ov + bn_y * bn + ty;
    }

    if (dt > 0.0005f)
    {
        cur_vx = (nx_pos - prev_px) / dt;
        cur_vy = (ny_pos - prev_py) / dt;
        has_cur_vel = true;
    }
    move_client_mouse(nx_pos, ny_pos);
}

void update_aimbot_lazer()
{
    double now = ImGui::GetTime();

    static int prev_snap_seq = 0;
    static double last_snap_change_time = -100.0;
    bool has_slider = false, has_spinner = false, has_tgt = false;
    float sl_tx = 0.0f, sl_ty = 0.0f;
    float sp_cx = 0.0f, sp_cy = 0.0f;
    float raw_tx = 0.0f, raw_ty = 0.0f;
    float q0 = 0.0f, q1 = 0.0f, q6 = 0.0f, q7 = 0.0f;
    double sp_time_off = -1e9, time_off = -1e9;
    int snap_seq = 0;
    bool snap_valid = false;
    for (int attempt = 0; attempt < 4; ++attempt)
    {
        int s1 = g_lazer_snap_seq;
        std::atomic_signal_fence(std::memory_order_acquire);
        if (s1 & 1)
            continue;
        has_slider = g_lazer_snap_has_slider;
        sl_tx = g_lazer_snap_slider_vec2[0];
        sl_ty = g_lazer_snap_slider_vec2[1];
        has_spinner = g_lazer_snap_has_spinner;
        sp_cx = g_lazer_snap_spinner_vec2[0];
        sp_cy = g_lazer_snap_spinner_vec2[1];
        sp_time_off = g_lazer_snap_spinner_time_off;
        has_tgt = g_lazer_snap_has_target;
        raw_tx = g_lazer_snap_vec2[0];
        raw_ty = g_lazer_snap_vec2[1];
        q0 = g_lazer_snap_quad_buf[0];
        q1 = g_lazer_snap_quad_buf[1];
        q6 = g_lazer_snap_quad_buf[6];
        q7 = g_lazer_snap_quad_buf[7];
        time_off = g_lazer_snap_time_off;
        std::atomic_signal_fence(std::memory_order_acquire);
        int s2 = g_lazer_snap_seq;
        if (s1 == s2)
        {
            snap_seq = s2;
            snap_valid = true;
            break;
        }
    }
    if (!snap_valid)
        return;

    if (snap_seq != prev_snap_seq)
    {
        prev_snap_seq = snap_seq;
        last_snap_change_time = now;
    }
    else if ((now - last_snap_change_time) > 0.25)
    {
        has_slider = false;
        has_spinner = false;
        has_tgt = false;
    }

    const bool snap_alive_now = (now - last_snap_change_time) <= 0.25;
    if (snap_alive_now && !prev_snap_alive)
    {
        // Fresh gameplay session entered (or unpaused/restarted): reset stale timers so intro idle starts immediately
        last_committed_obj_time = -100.0;
        wander_init = false;
        was_in_lazer_break = false;
        prev_was_spinner_active = false;
        prev_was_spinner_approach = false;
        prev_was_slider_or_spinner = false;
        has_cur_vel = false;
        lazer_spin_init = false;
        lazer_spin_approach_ready = false;
        active_play_sec = 0.0f;
    }
    if (!snap_alive_now)
        g_lazer_resume_overlay_active = false;
    prev_snap_alive = snap_alive_now;

    if (has_slider && (!std::isfinite(sl_tx) || !std::isfinite(sl_ty) ||
                       sl_tx < -8192.0f || sl_tx > 16384.0f || sl_ty < -8192.0f || sl_ty > 16384.0f))
    {
        has_slider = false;
    }
    if (has_spinner && (!std::isfinite(sp_cx) || !std::isfinite(sp_cy) || !std::isfinite(sp_time_off) ||
                        sp_cx < -8192.0f || sp_cx > 16384.0f || sp_cy < -8192.0f || sp_cy > 16384.0f))
    {
        has_spinner = false;
    }
    if (has_tgt && (!std::isfinite(raw_tx) || !std::isfinite(raw_ty) || !std::isfinite(time_off) ||
                    raw_tx < -8192.0f || raw_tx > 16384.0f || raw_ty < -8192.0f || raw_ty > 16384.0f))
    {
        has_tgt = false;
    }

    if (has_tgt)
    {
        g_lazer_debug_tx = raw_tx;
        g_lazer_debug_ty = raw_ty;
        g_lazer_debug_count++;
        g_lazer_debug_time_off = time_off;
    }
    else if (has_slider)
    {
        g_lazer_debug_tx = sl_tx;
        g_lazer_debug_ty = sl_ty;
    }
    else if (has_spinner)
    {
        g_lazer_debug_tx = sp_cx;
        g_lazer_debug_ty = sp_cy;
        g_lazer_debug_time_off = sp_time_off;
    }

    static double prev_clock_toff = -1e9;
    static double clock_stall_since = 0.0;
    bool clock_paused = false;
    const double active_clk = has_tgt ? time_off : (has_spinner ? sp_time_off : -1e9);
    if (has_tgt || has_spinner)
    {
        if (fabs(active_clk - prev_clock_toff) < 1.0e-4)
        {
            if (clock_stall_since > 0.0 && (now - clock_stall_since) > 0.18)
                clock_paused = true;
        }
        else
        {
            prev_clock_toff = active_clk;
            clock_stall_since = now;
        }
    }
    else if (!has_slider)
    {
        clock_stall_since = now;
    }

    g_lazer_relax_slider_or_spinner = (has_slider || (has_spinner && sp_time_off >= 0.0));

    static double prev_relax_step_time = -1.0;
    static float relax_play_sec = 0.0f;
    if (prev_relax_step_time > 0.0 && (has_tgt || has_slider || has_spinner))
        relax_play_sec += ImClamp((float)(now - prev_relax_step_time), 0.0f, 0.05f);
    else if (!has_tgt && !has_slider && !has_spinner && prev_relax_step_time > 0.0 && (now - prev_relax_step_time) > 3.5)
        relax_play_sec = 0.0f;
    if (has_tgt || has_slider || has_spinner)
        prev_relax_step_time = now;

    // Roll Relax timing offset once per new hit object (uses Timing Offset, stream momentum, & Nerve Drift)
    static double last_offset_roll = 0.0;
    static float prev_roll_tx = -1e9f;
    static float prev_roll_ty = -1e9f;
    static double prev_roll_time_off = 1e9;
    static double prev_relax_off_ms = 0.0;
    static int lazer_miss_cooldown = 0;
    bool should_roll = false;
    bool is_stream_cadence = false;
    if (has_tgt && !has_slider && !has_spinner)
    {
        const float rdx = raw_tx - prev_roll_tx;
        const float rdy = raw_ty - prev_roll_ty;
        if ((rdx * rdx + rdy * rdy) > 144.0f || time_off < prev_roll_time_off - 15.0)
        {
            should_roll = true;
            prev_roll_tx = raw_tx;
            prev_roll_ty = raw_ty;
            is_stream_cadence = (lazer_stream_active || (last_offset_roll > 0.0 && (now - last_offset_roll) <= 0.165));
        }
        prev_roll_time_off = time_off;
    }
    else if (has_slider || has_spinner || (now - last_offset_roll > 0.14))
    {
        should_roll = true;
    }

    if (should_roll)
    {
        last_offset_roll = now;
        const double r_rate = (cfg_timewarp_enabled && cfg_timewarp_rate_lazer > 0.05) ? cfg_timewarp_rate_lazer : 1.0;
        const float center_off = (float)(cfg_relax_timing_offset * r_rate);

        RelaxJudgementRoll jroll = RelaxJudgementRoll::Hit300;
        if (has_tgt && !has_slider && !has_spinner && cfg_relax_lock && cfg_relax_imperfect_enabled)
        {
            jroll = roll_imperfect_judgement(
                next_rand(), true,
                cfg_relax_chance_100, cfg_relax_chance_50, cfg_relax_chance_miss,
                true, is_stream_cadence, lazer_miss_cooldown);
        }

        if (jroll == RelaxJudgementRoll::Miss)
        {
            // Push hit threshold far past miss window so CheckForResult skips clicking and judges Miss naturally
            prev_relax_off_ms = 5000.0;
            g_lazer_relax_offset_ms = 5000.0;
        }
        else if (jroll == RelaxJudgementRoll::Hit100 || jroll == RelaxJudgementRoll::Hit50)
        {
            const float eff_od = ImClamp(od_setting.value, 0.0f, 11.0f);
            const float gap_hint = is_stream_cadence ? 120.0f : -1.0f;
            const double imp_off = (double)sample_imperfect_offset_ms(
                jroll, eff_od, cfg_relax_miss_bias, next_rand(), next_rand(), gap_hint);
            prev_relax_off_ms = imp_off;
            g_lazer_relax_offset_ms = imp_off;
        }
        else if (cfg_relax_timing_spread > 0.01f)
        {
            const float sym = next_rand() - next_rand(); // Triangular [-1, 1]
            const float stream_scale = is_stream_cadence ? 0.72f : 1.0f;
            const float nerve_scale = (cfg_relax_nerve_drift && relax_play_sec > 40.0f)
                ? (1.0f + ImClamp((relax_play_sec - 40.0f) / 45.0f, 0.0f, 1.0f) * 0.25f)
                : 1.0f;
            const float half_ms = (cfg_relax_timing_spread * 0.5f) * stream_scale * nerve_scale * (float)r_rate;
            double raw_off = (double)(center_off + sym * half_ms);
            if (is_stream_cadence)
                raw_off = prev_relax_off_ms * 0.30 + raw_off * 0.70;
            prev_relax_off_ms = raw_off;
            g_lazer_relax_offset_ms = raw_off;
        }
        else
        {
            prev_relax_off_ms = (double)center_off;
            g_lazer_relax_offset_ms = (double)center_off;
        }
    }

    static double last_hitobject_seen_time = -100.0;
    if (has_tgt || has_slider || has_spinner)
        last_hitobject_seen_time = now;

    if (!g_lazer_clock_running || g_lazer_resume_overlay_active || clock_paused || !aimbot_found || !cfg_aimbot_lock || !g_hwnd || ImGui::GetIO().WantCaptureMouse)
    {
        g_lazer_aim_override = false;
        wander_init = false;
        was_in_lazer_break = false;
        slider_active_prev = false;
        lazer_spin_init = false;
        lazer_spin_approach_ready = false;
        lazer_stream_active = false;
        has_cur_vel = false;
        has_prev_chord = false;
        prev_was_spinner_approach = false;
        prev_was_slider_or_spinner = false;
        prev_was_spinner_active = false;
        active_play_sec = 0.0f;
        return;
    }

    ImVec2 disp = ImGui::GetIO().DisplaySize;
    const float w = (disp.x > 100.0f) ? disp.x : 1280.0f;
    const float h = (disp.y > 100.0f) ? disp.y : 720.0f;
    const float scale = h / 480.0f;

    if (has_tgt && std::isfinite(q0) && std::isfinite(q1) && std::isfinite(q6) && std::isfinite(q7))
    {
        const float qw = fabsf(q6 - q0);
        const float qh = fabsf(q7 - q1);
        const float hr = 0.5f * ImMax(qw, qh);
        if (hr >= 12.0f * scale && hr <= 180.0f * scale)
            cur_radius_px = hr;
        else
            cur_radius_px = ImClamp(cur_radius_px, 12.0f * scale, 180.0f * scale);
    }
    else
    {
        cur_radius_px = ImClamp(cur_radius_px, 12.0f * scale, 180.0f * scale);
    }

    if (!cur_init || !g_lazer_aim_override)
    {
        POINT pt = {};
        if (GetCursorPos(&pt) && ScreenToClient(g_hwnd, &pt) &&
            pt.x >= 0 && pt.x <= (LONG)w && pt.y >= 0 && pt.y <= (LONG)h)
        {
            cur_x = (float)pt.x;
            cur_y = (float)pt.y;
        }
        else if (!cur_init)
        {
            cur_x = w * 0.5f;
            cur_y = h * 0.5f;
        }
        cur_init = true;
    }

    float dt = ImGui::GetIO().DeltaTime;
    if (dt <= 0.0f) dt = 0.016f;
    if (dt > 0.04f) dt = 0.04f;

    if (has_tgt || has_slider || has_spinner)
        active_play_sec += dt;
    else if ((now - last_hitobject_seen_time) >= 3.5)
        active_play_sec = 0.0f;

    if (has_slider)
    {
        was_in_lazer_break = false;
        prev_was_spinner_approach = false;
        prev_was_slider_or_spinner = true;
        last_committed_obj_time = now;
        wander_init = false;
        lazer_in_motion = false;
        lazer_stream_active = false;
        lazer_settled_sec = 0.0f;
        has_prev_chord = false;
        move_duration = 0.0f;
        move_elapsed = 0.0f;

        if (!slider_active_prev)
        {
            slider_active_prev = true;
            slider_ball_vx = 0.0f;
            slider_ball_vy = 0.0f;
            // Inherit live cursor momentum into the slider spring so entry has zero pause/snap
            if (has_cur_vel)
            {
                const float carry_s = 0.65f;
                slider_vel_x = cur_vx * carry_s;
                slider_vel_y = cur_vy * carry_s;
            }
            else
            {
                slider_vel_x = 0.0f;
                slider_vel_y = 0.0f;
            }
            prev_sl_tx = sl_tx;
            prev_sl_ty = sl_ty;
        }
        else if (dt > 0.0005f)
        {
            const float inst_vx = (sl_tx - prev_sl_tx) / dt;
            const float inst_vy = (sl_ty - prev_sl_ty) / dt;
            const float v_alpha = 1.0f - expf(-55.0f * dt);
            slider_ball_vx += (inst_vx - slider_ball_vx) * v_alpha;
            slider_ball_vy += (inst_vy - slider_ball_vy) * v_alpha;
            const float max_bv = 1800.0f * scale;
            const float bspd = sqrtf(slider_ball_vx * slider_ball_vx + slider_ball_vy * slider_ball_vy);
            if (bspd > max_bv && bspd > 1.0e-5f)
            {
                slider_ball_vx *= max_bv / bspd;
                slider_ball_vy *= max_bv / bspd;
            }
            prev_sl_tx = sl_tx;
            prev_sl_ty = sl_ty;
        }

        const bool is_mouse_sl = (cfg_aimbot_device != 0);
        const bool is_hover_sl = (!is_mouse_sl && cfg_aimbot_pen_grip != 0);
        lazer_slider_wobble += dt * (is_mouse_sl ? 7.2f : 5.6f);
        if (lazer_slider_wobble >= 6.2831853f)
            lazer_slider_wobble -= 6.2831853f;
        const float sway_amp = (is_mouse_sl ? 1.4f : (is_hover_sl ? 2.6f : 1.9f)) * scale;
        float goal_off_x = off_x * 0.55f + sinf(lazer_slider_wobble) * sway_amp;
        float goal_off_y = off_y * 0.55f + cosf(lazer_slider_wobble * 0.77f + 0.8f) * sway_amp;
        const float max_sl_off = ImMax(4.0f * scale, cur_radius_px * 0.52f);
        const float sl_off_sq = goal_off_x * goal_off_x + goal_off_y * goal_off_y;
        if (sl_off_sq > max_sl_off * max_sl_off && sl_off_sq > 1.0e-5f)
        {
            const float sc = max_sl_off / sqrtf(sl_off_sq);
            goal_off_x *= sc;
            goal_off_y *= sc;
        }
        const float goal_x = sl_tx + goal_off_x;
        const float goal_y = sl_ty + goal_off_y;
        const float ff = is_mouse_sl ? 0.84f : (is_hover_sl ? 0.92f : 0.88f);
        const float omega_base = is_mouse_sl ? 30.0f : (is_hover_sl ? 36.0f : 33.0f);
        const float zeta_s = is_mouse_sl ? 1.06f : (is_hover_sl ? 0.94f : 1.02f);
        const float soft_leash_r = ImMax(cur_radius_px * 0.68f, 16.0f * scale);
        const float max_catchup_spd = 3600.0f * scale;
        const float sub_dt = dt * 0.25f;
        for (int s = 0; s < 4; ++s)
        {
            const float dx = goal_x - cur_x;
            const float dy = goal_y - cur_y;
            const float d_err = sqrtf(dx * dx + dy * dy);
            // Soft progressive restoring force instead of hard position-clamp teleport
            const float excess = (d_err > soft_leash_r) ? ImClamp((d_err - soft_leash_r) / soft_leash_r, 0.0f, 3.0f) : 0.0f;
            const float omega_s = omega_base * (1.0f + excess * 0.85f);
            const float rvx = slider_vel_x - slider_ball_vx * ff;
            const float rvy = slider_vel_y - slider_ball_vy * ff;
            const float ax = omega_s * omega_s * dx - 2.0f * zeta_s * omega_s * rvx;
            const float ay = omega_s * omega_s * dy - 2.0f * zeta_s * omega_s * rvy;
            slider_vel_x += ax * sub_dt;
            slider_vel_y += ay * sub_dt;
            const float v_mag = sqrtf(slider_vel_x * slider_vel_x + slider_vel_y * slider_vel_y);
            if (v_mag > max_catchup_spd && v_mag > 1.0e-5f)
            {
                const float v_sc = max_catchup_spd / v_mag;
                slider_vel_x *= v_sc;
                slider_vel_y *= v_sc;
            }
            cur_x += slider_vel_x * sub_dt;
            cur_y += slider_vel_y * sub_dt;
        }
        float tx = 0.0f, ty = 0.0f;
        step_lazer_tremor(dt, scale, is_hover_sl ? 0.62f : 0.42f, tx, ty);
        prev_tx = sl_tx;
        prev_ty = sl_ty;
        cur_vx = slider_vel_x;
        cur_vy = slider_vel_y;
        has_cur_vel = true;
        move_client_mouse(cur_x + tx, cur_y + ty);
        return;
    }

    slider_active_prev = false;
    slider_vel_x = 0.0f;
    slider_vel_y = 0.0f;
    slider_ball_vx = 0.0f;
    slider_ball_vy = 0.0f;

    bool is_spinner_approach = false;
    if (has_spinner && cfg_spins_per_minute > 0)
    {
        last_committed_obj_time = now;
        was_in_lazer_break = false;
        constexpr float TWO_PI = 6.2831853f;
        const float base_r_pf = ImClamp(cfg_spinner_radius, 14.0f, 65.0f);
        const float base_r_px = base_r_pf * scale;
        const float spin_dir = (cfg_spinner_direction == 0) ? -1.0f : 1.0f; // -1 = CCW, +1 = CW (screen Y-down)
        const double rate = (cfg_timewarp_enabled && cfg_timewarp_rate_lazer > 0.05) ? cfg_timewarp_rate_lazer : 1.0;

        if (sp_time_off < 0.0)
        {
            lazer_spin_init = false;
            if (!lazer_spin_approach_ready)
            {
                const float adx = cur_x - sp_cx;
                const float ady = cur_y - sp_cy;
                const float alen = sqrtf(adx * adx + ady * ady);
                float entry_ang = (alen > 6.0f * scale) ? atan2f(ady, adx) : (next_rand() * TWO_PI);
                // Aim smoothly slightly behind orbit tangent so spiral-in transitions naturally into spin direction
                entry_ang -= spin_dir * 0.34f;
                lazer_spin_approach_x = sp_cx + base_r_px * cosf(entry_ang);
                lazer_spin_approach_y = sp_cy + base_r_px * sinf(entry_ang);
                lazer_spin_approach_ready = true;
            }
            // Do not overwrite an earlier active circle right before the spinner
            if (!has_tgt || sp_time_off >= time_off)
            {
                has_tgt = true;
                is_spinner_approach = true;
                raw_tx = lazer_spin_approach_x;
                raw_ty = lazer_spin_approach_y;
                time_off = sp_time_off;
            }
        }
        else if (!(has_tgt && time_off > sp_time_off))
        {
            wander_init = false;
            lazer_in_motion = false;
            prev_was_spinner_approach = false;
            prev_was_slider_or_spinner = true;
            prev_was_spinner_active = true;
            lazer_settled_sec = 0.0f;
            move_duration = 0.0f;
            move_elapsed = 0.0f;

            float omega_target = (float)cfg_spins_per_minute * (TWO_PI / 60.0f);
            if (rate > 1.0)
                omega_target *= (1.0f + ((float)rate - 1.0f) * 0.22f);

            if (!lazer_spin_init)
            {
                const float hand_x = (cfg_aimbot_handedness == 0) ? 1.0f : -1.0f;
                lazer_spin_aspect_base = 0.75f + next_rand() * 0.14f;
                lazer_spin_tilt_base = (cfg_aimbot_handedness == 0)
                    ? (-0.70f + next_rand() * 0.42f)
                    : (0.28f + next_rand() * 0.42f);
                lazer_spin_fast_axis = lazer_spin_tilt_base + (next_rand() - 0.5f) * 0.60f;
                lazer_spin_ramp_dur = 0.28f + next_rand() * 0.12f;

                lazer_spin_bias_x = hand_x * (0.18f + 0.16f * next_rand()) * base_r_px;
                lazer_spin_bias_y = (next_rand() - 0.55f) * 0.28f * base_r_px;
                lazer_spin_drift_x = lazer_spin_bias_x;
                lazer_spin_drift_y = lazer_spin_bias_y;
                lazer_spin_rad_drift_px = (next_rand() - 0.5f) * base_r_px * 0.14f;
                lazer_spin_rpm_drift = 0.0f;
                lazer_spin_tilt_drift = 0.0f;
                lazer_spin_shape_p1_px = (next_rand() - 0.5f) * base_r_px * 0.08f;
                lazer_spin_shape_p2_px = (next_rand() - 0.5f) * base_r_px * 0.08f;

                const float rdx = cur_x - (sp_cx + lazer_spin_drift_x);
                const float rdy = cur_y - (sp_cy + lazer_spin_drift_y);
                const float ct0 = cosf(lazer_spin_tilt_base);
                const float st0 = sinf(lazer_spin_tilt_base);
                const float loc_x = rdx * ct0 + rdy * st0;
                const float loc_y = (-rdx * st0 + rdy * ct0) / lazer_spin_aspect_base;
                lazer_spin_angle = (loc_x * loc_x + loc_y * loc_y > 9.0f * scale * scale) ? atan2f(loc_y, loc_x) : (next_rand() * TWO_PI);

                // Smoothly capture current radial distance & incoming tangential speed into Spin Radius orbit (zero teleport/snap)
                const float actual_r_px = sqrtf(rdx * rdx + rdy * rdy);
                lazer_spin_entry_r_px = ImClamp(actual_r_px, 4.0f * scale, ImMax(base_r_px * 3.8f, 320.0f * scale));
                lazer_spin_cur_r_px = lazer_spin_entry_r_px;

                if (has_cur_vel && actual_r_px > 6.0f * scale)
                {
                    const float world_ang = atan2f(rdy, rdx);
                    const float tx_u = -sinf(world_ang);
                    const float ty_u = cosf(world_ang);
                    const float tan_v = cur_vx * tx_u + cur_vy * ty_u;
                    lazer_spin_entry_omega = ImClamp(tan_v / actual_r_px, -omega_target * 0.65f, omega_target * 0.90f);
                }
                else
                {
                    lazer_spin_entry_omega = spin_dir * omega_target * 0.12f;
                }

                const float entry_dist_pf = fabsf(actual_r_px - base_r_px) / ImMax(scale, 0.2f);
                lazer_spin_entry_dur = ImClamp(0.20f + entry_dist_pf / 520.0f, 0.20f, 0.48f);

                lazer_spin_elapsed = 0.0f;
                lazer_spin_entry_x = cur_x;
                lazer_spin_entry_y = cur_y;
                lazer_spin_cur_x = cur_x;
                lazer_spin_cur_y = cur_y;
                if (has_cur_vel)
                {
                    const float max_entry_v = 1400.0f * ImMax(scale, 0.2f);
                    const float ev_len = sqrtf(cur_vx * cur_vx + cur_vy * cur_vy);
                    const float ev_sc = (ev_len > max_entry_v && ev_len > 1.0e-4f) ? (max_entry_v / ev_len) : 1.0f;
                    lazer_spin_vx = cur_vx * ev_sc;
                    lazer_spin_vy = cur_vy * ev_sc;
                }
                else
                {
                    lazer_spin_vx = 0.0f;
                    lazer_spin_vy = 0.0f;
                }
                lazer_spin_init = true;
            }

            lazer_spin_elapsed += dt;

            auto step_ou = [dt](float &val, float mean, float theta, float sigma)
            {
                const float e = expf(-theta * dt);
                const float s = sigma * sqrtf(ImMax(0.0f, 1.0f - e * e));
                val = mean + (val - mean) * e + next_rand_normal() * s;
            };
            step_ou(lazer_spin_drift_x, lazer_spin_bias_x, 1.6f, base_r_px * 0.16f);
            step_ou(lazer_spin_drift_y, lazer_spin_bias_y, 1.6f, base_r_px * 0.16f);
            step_ou(lazer_spin_rad_drift_px, 0.0f, 2.4f, base_r_px * 0.13f);
            step_ou(lazer_spin_tilt_drift, 0.0f, 1.5f, 0.15f);
            step_ou(lazer_spin_rpm_drift, 0.0f, 2.0f, 0.065f);
            step_ou(lazer_spin_shape_p1_px, 0.0f, 3.2f, base_r_px * 0.07f);
            step_ou(lazer_spin_shape_p2_px, 0.0f, 3.2f, base_r_px * 0.07f);

            // Gradually converge effective radius from entry radial distance toward Spin Radius (and track live slider changes smoothly)
            if (lazer_spin_elapsed < lazer_spin_entry_dur)
            {
                const float r_blend = smootherstep_unit(lazer_spin_elapsed / lazer_spin_entry_dur);
                lazer_spin_cur_r_px = lazer_spin_entry_r_px + (base_r_px - lazer_spin_entry_r_px) * r_blend;
            }
            else
            {
                lazer_spin_cur_r_px += (base_r_px - lazer_spin_cur_r_px) * (1.0f - expf(-9.5f * dt));
            }

            const float rx = ImMax(12.5f * scale, lazer_spin_cur_r_px + lazer_spin_rad_drift_px);
            const float ry = ImClamp(rx * lazer_spin_aspect_base, 12.0f * scale, rx * 0.96f);

            const float max_center_off = 0.46f * ImMin(rx, ry);
            const float c_len = sqrtf(lazer_spin_drift_x * lazer_spin_drift_x + lazer_spin_drift_y * lazer_spin_drift_y);
            if (c_len > max_center_off && c_len > 1.0e-4f)
            {
                const float sc = max_center_off / c_len;
                lazer_spin_drift_x *= sc;
                lazer_spin_drift_y *= sc;
            }

            const float drift_scale_r = ImMax(lazer_spin_cur_r_px, 14.0f * scale);
            float local_r_mod = 1.0f + (lazer_spin_shape_p1_px * cosf(2.0f * lazer_spin_angle + 0.5f) +
                                        lazer_spin_shape_p2_px * sinf(3.0f * lazer_spin_angle - 0.8f)) / drift_scale_r;
            local_r_mod = ImClamp(local_r_mod, 0.86f, 1.14f);

            const float tilt = lazer_spin_tilt_base + lazer_spin_tilt_drift;
            const float ct = cosf(tilt);
            const float st = sinf(tilt);
            const float lx = rx * local_r_mod * cosf(lazer_spin_angle);
            const float ly = ry * local_r_mod * sinf(lazer_spin_angle);

            const float spin_ramp_total = ImMax(lazer_spin_ramp_dur, lazer_spin_entry_dur * 0.85f);
            const float ramp_frac = smootherstep_unit(lazer_spin_elapsed / spin_ramp_total);
            const float peak_settle = (lazer_spin_elapsed > spin_ramp_total)
                ? (1.0f - 0.06f * smoothstep_unit((lazer_spin_elapsed - spin_ramp_total) / 0.65f))
                : 1.0f;
            const float fatigue = (lazer_spin_elapsed > 2.2f)
                ? (1.0f - ImClamp((lazer_spin_elapsed - 2.2f) * 0.025f, 0.0f, 0.08f))
                : 1.0f;
            const float wrist_rhythm = 1.0f + 0.13f * cosf(lazer_spin_angle - lazer_spin_fast_axis);
            const float full_omega = spin_dir * omega_target * peak_settle * fatigue * wrist_rhythm * ImClamp(1.0f + lazer_spin_rpm_drift, 0.86f, 1.14f);
            const float omega_cur = lazer_spin_entry_omega + (full_omega - lazer_spin_entry_omega) * ramp_frac;

            const float dlx = -rx * sinf(lazer_spin_angle);
            const float dly = ry * cosf(lazer_spin_angle);
            const float orbit_vx = (dlx * ct - dly * st) * omega_cur;
            const float orbit_vy = (dlx * st + dly * ct) * omega_cur;

            const float orbit_x = sp_cx + lazer_spin_drift_x + (lx * ct - ly * st);
            const float orbit_y = sp_cy + lazer_spin_drift_y + (lx * st + ly * ct);

            // Smooth damped capture onto the spiraling oval so radius/angle entry never teleports or pulls straight
            const float cap_omega = 22.0f;
            const float cap_zeta = 0.96f;
            const float cap_sub_dt = dt * 0.5f;
            for (int s = 0; s < 2; ++s)
            {
                const float ax = cap_omega * cap_omega * (orbit_x - lazer_spin_cur_x) - 2.0f * cap_zeta * cap_omega * (lazer_spin_vx - orbit_vx);
                const float ay = cap_omega * cap_omega * (orbit_y - lazer_spin_cur_y) - 2.0f * cap_zeta * cap_omega * (lazer_spin_vy - orbit_vy);
                lazer_spin_vx += ax * cap_sub_dt;
                lazer_spin_vy += ay * cap_sub_dt;
                lazer_spin_cur_x += lazer_spin_vx * cap_sub_dt;
                lazer_spin_cur_y += lazer_spin_vy * cap_sub_dt;
            }

            float tx = 0.0f, ty = 0.0f;
            step_lazer_tremor(dt, scale, 0.42f, tx, ty);
            const float out_x = lazer_spin_cur_x + tx;
            const float out_y = lazer_spin_cur_y + ty;
            prev_tx = out_x;
            prev_ty = out_y;
            cur_vx = lazer_spin_vx;
            cur_vy = lazer_spin_vy;
            has_cur_vel = true;
            move_client_mouse(out_x, out_y);

            lazer_spin_angle += omega_cur * dt;
            if (lazer_spin_angle >= TWO_PI)
                lazer_spin_angle -= TWO_PI;
            else if (lazer_spin_angle < 0.0f)
                lazer_spin_angle += TWO_PI;
            return;
        }
        else
        {
            lazer_spin_init = false;
        }
    }
    else
    {
        lazer_spin_init = false;
        lazer_spin_approach_ready = false;
    }

    if (!has_tgt)
    {
        // Finish in-flight flick cleanly across brief update-thread frame gaps before considering idle wander
        if (move_duration > 0.0f && move_elapsed < move_duration && (now - last_committed_obj_time) <= 0.28)
        {
            step_lazer_motion(dt, scale);
            return;
        }
        const bool exited_spinner = prev_was_spinner_active;
        prev_was_spinner_active = false;
        lazer_stream_active = false;
        has_prev_chord = false;
        prev_was_slider_or_spinner = false;
        if (exited_spinner)
            last_committed_obj_time = -100.0;

        // Run idle wander smoothly during map intro (before circle #1), breaks, and immediately after spinner finishes
        const bool snap_alive = (now - last_snap_change_time) <= 0.25;
        const bool break_ready = (last_committed_obj_time < 0.0) || ((now - last_committed_obj_time) > 0.35);
        if (cfg_aimbot_idle_wander && snap_alive && (break_ready || exited_spinner))
        {
            was_in_lazer_break = true;
            if (disp.x > 100.0f && disp.y > 100.0f)
                update_lazer_idle_wander(disp.x, disp.y, dt);
        }
        else if (cfg_aimbot_idle_wander && snap_alive && !break_ready)
        {
            coast_lazer_idle_tremor(disp.x, disp.y, dt, scale);
        }
        else
        {
            has_cur_vel = false;
            wander_init = false;
            was_in_lazer_break = false;
            if (!snap_alive)
                g_lazer_aim_override = false;
            else if (!cfg_aimbot_idle_wander && (last_committed_obj_time < 0.0 || (now - last_committed_obj_time) >= 0.35))
                g_lazer_aim_override = false;
        }
        return;
    }

    const bool is_mouse = (cfg_aimbot_device != 0);
    const bool is_hover = (!is_mouse && cfg_aimbot_pen_grip != 0);
    const bool is_arm = (cfg_aimbot_pivot_style != 0);
    const double rate = (cfg_timewarp_enabled && cfg_timewarp_rate_lazer > 0.05) ? cfg_timewarp_rate_lazer : 1.0;

    if (prev_was_slider_or_spinner)
    {
        prev_target_time_off = 1e9;
        prev_was_slider_or_spinner = false;
    }
    float d_prev = std::sqrt((raw_tx - prev_tx) * (raw_tx - prev_tx) + (raw_ty - prev_ty) * (raw_ty - prev_ty));
    const bool target_reset_time = (time_off < prev_target_time_off - 12.0);
    const bool spinner_approach_started = (is_spinner_approach && !prev_was_spinner_approach);
    prev_was_spinner_approach = is_spinner_approach;
    bool target_changed = spinner_approach_started || (d_prev > 12.0f) || (d_prev > 3.5f && target_reset_time);
    // Catch subtle non-settled displacement shifts (e.g., spinner approach adjustment or small jump) cleanly without snap
    if (!target_changed && (move_duration <= 0.0f || move_elapsed >= move_duration))
    {
        const float err_cur = std::sqrt((raw_tx + off_x - cur_x) * (raw_tx + off_x - cur_x) + (raw_ty + off_y - cur_y) * (raw_ty + off_y - cur_y));
        if (err_cur > 4.2f * scale)
            target_changed = true;
    }
    prev_target_time_off = time_off;
    if (target_changed)
    {
        // Keep break wander / natural hand tremor flowing cleanly until circle enters approach window
        const double lead_ms = (double)ImClamp(get_lazer_approach_lead_sec() * 1000.0f * (float)rate, 580.0f, 1300.0f);
        if (!is_spinner_approach && time_off < -lead_ms)
        {
            if (prev_was_spinner_active)
            {
                prev_was_spinner_active = false;
                last_committed_obj_time = -100.0;
                was_in_lazer_break = true;
            }
            const bool can_wander_now = was_in_lazer_break || (last_committed_obj_time < 0.0) || ((now - last_committed_obj_time) > 0.35);
            if (cfg_aimbot_idle_wander && can_wander_now && disp.x > 100.0f && disp.y > 100.0f)
            {
                was_in_lazer_break = true;
                update_lazer_idle_wander(disp.x, disp.y, dt);
            }
            else if (cfg_aimbot_idle_wander)
            {
                coast_lazer_idle_tremor(disp.x, disp.y, dt, scale);
            }
            return;
        }
    }

    prev_was_spinner_active = false;
    last_committed_obj_time = now;
    const bool entered_from_break = was_in_lazer_break;
    was_in_lazer_break = false;
    if (has_tgt)
    {
        wander_init = false;
    }

    if (target_changed)
    {
        const float tgt_dt = (last_tgt_change_time > 0.0) ? (float)(now - last_tgt_change_time) : 1.0f;
        last_tgt_change_time = now;

        prev_tx = raw_tx;
        prev_ty = raw_ty;
        lazer_in_motion = (move_elapsed < move_duration * 0.98f) || (lazer_settled_sec < 0.055f);
        start_x = cur_x;
        start_y = cur_y;

        const float safe_off_px = cur_radius_px * 0.70f;
        const float dx0 = raw_tx - start_x;
        const float dy0 = raw_ty - start_y;
        const float d0 = std::sqrt(dx0 * dx0 + dy0 * dy0);

        const float max_stream_chord = ImMax(cur_radius_px * 4.5f, 135.0f * scale);
        const bool fast_cadence = (tgt_dt > 0.010f && tgt_dt <= 0.175f);
        const bool tight_time = (-time_off <= 190.0 * rate);
        lazer_stream_active = !is_spinner_approach && (fast_cadence || (has_prev_chord && tight_time)) && (d0 <= max_stream_chord) && (d_prev <= max_stream_chord);

        if (is_spinner_approach)
        {
            off_x = 0.0f;
            off_y = 0.0f;
        }
        else if (cfg_aimbot_random_offset > 0.0f)
        {
            if (lazer_stream_active)
            {
                const float st_dt = ImClamp(tgt_dt, 0.03f, 0.20f);
                lazer_stream_drift_phase += st_dt * 3.8f;
                const float max_off = ImMin(cfg_aimbot_random_offset * scale * 0.45f, cur_radius_px * 0.45f);
                const float drift_x = max_off * 0.55f * (0.65f * sinf(lazer_stream_drift_phase) + 0.35f * cosf(lazer_stream_drift_phase * 1.63f));
                const float drift_y = max_off * 0.55f * (0.65f * cosf(lazer_stream_drift_phase * 0.87f + 0.9f) + 0.35f * sinf(lazer_stream_drift_phase * 1.41f));
                const float blend = 1.0f - expf(-6.0f * st_dt);
                off_x += (drift_x - off_x) * blend;
                off_y += (drift_y - off_y) * blend;
            }
            else
            {
                constexpr float TWO_PI = 6.2831853f;
                const float max_off = ImMin(cfg_aimbot_random_offset * scale, safe_off_px);
                float a = next_rand() * TWO_PI;
                float r = (0.25f + 0.75f * std::sqrt(next_rand())) * max_off;
                off_x = 0.35f * off_x + 0.65f * (r * cosf(a));
                off_y = 0.35f * off_y + 0.65f * (r * sinf(a));
            }
        }
        else
        {
            off_x = 0.0f;
            off_y = 0.0f;
        }

        // Directional Edge Hits on jumps only (keep stream ribbon & spinner approach centered and smooth)
        if (!lazer_stream_active && !is_spinner_approach && d0 > 45.0f * scale)
        {
            const float in_ux = dx0 / d0;
            const float in_uy = dy0 / d0;
            const float jump_w = ImClamp((d0 - 45.0f * scale) / (180.0f * scale), 0.0f, 1.0f);
            const float edge_px = cur_radius_px * (0.14f + 0.28f * jump_w) * (0.75f + 0.40f * next_rand());
            off_x -= in_ux * edge_px;
            off_y -= in_uy * edge_px;
        }

        if (is_mouse && d0 > 20.0f * scale)
        {
            mouse_drift_x = ImClamp(mouse_drift_x + (dx0 / d0) * 0.45f * scale, -7.5f * scale, 7.5f * scale);
            mouse_drift_y = ImClamp(mouse_drift_y + (dy0 / d0) * 0.45f * scale, -7.5f * scale, 7.5f * scale);
            off_x += mouse_drift_x * (lazer_stream_active ? 0.15f : 0.35f);
            off_y += mouse_drift_y * (lazer_stream_active ? 0.15f : 0.35f);
        }
        else if (!is_mouse)
        {
            mouse_drift_x = 0.0f;
            mouse_drift_y = 0.0f;
        }

        const float off_sq = off_x * off_x + off_y * off_y;
        if (off_sq > safe_off_px * safe_off_px && off_sq > 1.0e-5f)
        {
            const float sc = safe_off_px / sqrtf(off_sq);
            off_x *= sc;
            off_y *= sc;
        }

        target_x = raw_tx + off_x;
        target_y = raw_ty + off_y;

        float dx = target_x - start_x;
        float dy = target_y - start_y;
        float dist = std::sqrt(dx * dx + dy * dy);
        ctrl_x = 0.0f;
        ctrl_y = 0.0f;
        ov_x = 0.0f;
        ov_y = 0.0f;
        bn_x = 0.0f;
        bn_y = 0.0f;
        entry_tx = 0.0f;
        entry_ty = 0.0f;
        st_m0x = dx;
        st_m0y = dy;
        st_m1x = dx;
        st_m1y = dy;
        path_m0x = dx;
        path_m0y = dy;
        path_m1x = dx;
        path_m1y = dy;
        path_curve_skew = (next_rand() - 0.5f) * 0.20f;
        const float dist_pf = dist / ImMax(scale, 0.2f);

        const double early_imperfect_ms = (cfg_relax_lock && g_lazer_relax_offset_ms < -15.0 && g_lazer_relax_offset_ms > -350.0)
            ? (-g_lazer_relax_offset_ms / ImMax(rate, 0.4))
            : 0.0;

        if (lazer_stream_active)
        {
            float stream_left = (float)((-time_off - (3.0 + early_imperfect_ms * 0.85)) / (1000.0 * rate));
            const float min_stream_dur = (dist_pf > 30.0f) ? ImClamp(dist_pf / 2800.0f, 0.032f, 0.10f) : 0.028f;
            move_duration = ImClamp(stream_left, min_stream_dur, 0.18f);
            move_elapsed = 0.0f;

            const float tension = is_mouse ? 0.82f : (is_hover ? 1.02f : 0.90f);
            const float max_tan = ImMax(dist, 16.0f * scale) * 1.25f;

            if (has_cur_vel)
            {
                const float vx_tan = cur_vx * move_duration;
                const float vy_tan = cur_vy * move_duration;
                st_m0x = 0.72f * vx_tan + 0.28f * dx;
                st_m0y = 0.72f * vy_tan + 0.28f * dy;
            }
            const float m0_len = sqrtf(st_m0x * st_m0x + st_m0y * st_m0y);
            if (m0_len > max_tan && m0_len > 1.0e-4f)
            {
                st_m0x *= max_tan / m0_len;
                st_m0y *= max_tan / m0_len;
            }

            if (has_prev_chord && dist > 6.0f)
            {
                const float prev_a = atan2f(prev_chord_y, prev_chord_x);
                const float cur_a = atan2f(dy, dx);
                float turn = cur_a - prev_a;
                while (turn > 3.14159265f) turn -= 6.2831853f;
                while (turn < -3.14159265f) turn += 6.2831853f;
                const float pred_turn = ImClamp(turn * 0.42f, -0.65f, 0.65f);
                const float ct = cosf(pred_turn);
                const float st = sinf(pred_turn);
                st_m1x = (dx * ct - dy * st) * tension;
                st_m1y = (dx * st + dy * ct) * tension;
            }
            else
            {
                st_m1x = dx * tension;
                st_m1y = dy * tension;
            }
        }
        else
        {
            const float fitts_id = log2f(1.0f + dist_pf / 32.0f);
            const float base_fitts = is_mouse ? (0.048f + 0.035f * fitts_id) : (is_hover ? (0.044f + 0.032f * fitts_id) : (0.050f + 0.036f * fitts_id));
            const float dt_adapt = 1.0f + ((float)rate - 1.0f) * 0.65f;
            const float ballistic = ImClamp((base_fitts * get_lazer_pace_scale() * (0.93f + 0.14f * next_rand())) / ImMax(dt_adapt, 0.4f), 0.045f, 0.26f);
            const double slow_blend = ImClamp((-time_off - 120.0) / 140.0, 0.0, 1.0);
            double margin_ms = 22.0 - 14.0 * slow_blend;
            if (early_imperfect_ms > 0.0 && margin_ms < early_imperfect_ms + 10.0)
                margin_ms = early_imperfect_ms + 10.0;
            const float min_human_dur = (dist_pf > 24.0f) ? ImClamp(dist_pf / 2450.0f, 0.048f, 0.24f) : 0.032f;
            float time_left = (float)((-time_off - margin_ms) / (1000.0 * rate));
            if (time_left < min_human_dur) time_left = min_human_dur;

            const float fill_ratio = get_lazer_glide_fill_ratio();
            const float dist_glide_scale = ImClamp(0.82f + dist_pf / 480.0f, 0.82f, 1.0f);
            float smooth_glide = (time_left > 0.07f) ? ((time_left - 0.040f) * fill_ratio * dist_glide_scale) : 0.0f;
            if (smooth_glide > 1.15f) smooth_glide = 1.15f;
            const float desired = is_spinner_approach
                ? ImClamp(time_left * 0.90f, 0.14f, 1.05f)
                : ((smooth_glide > ballistic) ? smooth_glide : ballistic);
            move_duration = (desired < time_left) ? desired : time_left;
            if (move_duration < min_human_dur)
                move_duration = min_human_dur;
            if (is_spinner_approach && move_duration < 0.08f && dist > 16.0f * scale)
                move_duration = ImClamp(dist / (900.0f * scale), 0.06f, 0.16f);
            move_elapsed = 0.0f;

            // Project incoming velocity onto chord & lateral axes so sharp turns do not fling cursor sideways
            if (has_cur_vel && (lazer_in_motion || entered_from_break) && move_duration > 0.03f && dist > 6.0f)
            {
                const float ux = dx / dist;
                const float uy = dy / dist;
                const float nx = -uy;
                const float ny = ux;
                float ex = cur_vx * move_duration * 0.60f;
                float ey = cur_vy * move_duration * 0.60f;
                const float par = ImClamp(ex * ux + ey * uy, -dist * 0.25f, dist * 0.72f);
                const float lat_c = ImClamp(ex * nx + ey * ny, -dist * 0.24f, dist * 0.24f);
                ex = ux * par + nx * lat_c;
                ey = uy * par + ny * lat_c;
                path_m0x = 0.58f * dx + 0.42f * ex;
                path_m0y = 0.58f * dy + 0.42f * ey;
            }
            else
            {
                path_m0x = dx;
                path_m0y = dy;
            }
            path_m1x = dx * (lazer_in_motion ? 0.84f : 0.72f);
            path_m1y = dy * (lazer_in_motion ? 0.84f : 0.72f);

            if (dist > 4.0f)
            {
                const float ux = dx / dist;
                const float uy = dy / dist;
                const float nx = -uy;
                const float ny = ux;

                if (cfg_aimbot_arc_strength > 0.001f)
                {
                    const float pivot_x = is_arm
                        ? ((cfg_aimbot_handedness == 0) ? (w * 0.68f) : (w * 0.32f))
                        : ((cfg_aimbot_handedness == 0) ? (w * 0.96f) : (w * 0.04f));
                    const float pivot_y = is_arm ? (h * 1.95f) : (h * 1.18f);
                    const float mx = (start_x + target_x) * 0.5f;
                    const float my = (start_y + target_y) * 0.5f;
                    const float rx = mx - pivot_x;
                    const float ry = my - pivot_y;
                    const float r_len = sqrtf(rx * rx + ry * ry);
                    if (r_len > 20.0f)
                    {
                        const float radial_align = (rx / r_len) * nx + (ry / r_len) * ny;
                        const float pivot_div = is_arm ? (13.0f * ImMax(r_len, 420.0f * scale)) : (7.2f * ImMax(r_len, 240.0f * scale));
                        const float geom_bow = (dist / pivot_div) * radial_align;
                        const float organic_var = (next_rand() - 0.5f) * (is_arm ? 0.022f : 0.036f);
                        const float pivot_mul = (is_arm ? 0.72f : 1.18f) * (is_mouse ? 0.72f : 1.0f);
                        const float max_bow = is_arm ? 0.060f : 0.105f;
                        const float bow_ratio = ImClamp((geom_bow * pivot_mul + organic_var) * (cfg_aimbot_arc_strength / 0.12f), -max_bow, max_bow);
                        ctrl_x = nx * (dist * bow_ratio);
                        ctrl_y = ny * (dist * bow_ratio);
                    }
                }
                else
                {
                    const float micro_bow = (next_rand() - 0.5f) * 0.018f * dist;
                    ctrl_x = nx * micro_bow;
                    ctrl_y = ny * micro_bow;
                }

                // Convert anatomical sagitta cleanly into Hermite endpoint deltas without crescent-moon hooks
                path_m0x += ctrl_x * 2.6f;
                path_m0y += ctrl_y * 2.6f;
                path_m1x -= ctrl_x * 2.6f;
                path_m1y -= ctrl_y * 2.6f;

                if (is_spinner_approach && has_spinner)
                {
                    const float spin_dir_a = (cfg_spinner_direction == 0) ? -1.0f : 1.0f;
                    const float odx = target_x - sp_cx;
                    const float ody = target_y - sp_cy;
                    const float olen = sqrtf(odx * odx + ody * ody);
                    if (olen > 4.0f * scale)
                    {
                        const float tux = (-ody / olen) * spin_dir_a;
                        const float tuy = (odx / olen) * spin_dir_a;
                        const float tan_len = ImClamp(dist * 0.55f, 18.0f * scale, 110.0f * scale);
                        path_m1x = path_m1x * 0.35f + tux * tan_len * 0.65f;
                        path_m1y = path_m1y * 0.35f + tuy * tan_len * 0.65f;
                    }
                }

                auto clamp_vec_len = [](float &vx, float &vy, float max_l)
                {
                    const float l = sqrtf(vx * vx + vy * vy);
                    if (l > max_l && l > 1.0e-4f)
                    {
                        vx *= max_l / l;
                        vy *= max_l / l;
                    }
                };
                const float max_tan_len = dist * 0.92f;
                clamp_vec_len(path_m0x, path_m0y, max_tan_len);
                clamp_vec_len(path_m1x, path_m1y, max_tan_len);

                const float ov_cfg = ImClamp(cfg_aimbot_overshoot / 100.0f, 0.0f, 1.0f);
                const float fast_flick_scale = 1.0f - ImClamp((move_duration - 0.17f) / 0.10f, 0.0f, 1.0f);
                if (!is_spinner_approach && ov_cfg > 0.01f && fast_flick_scale > 0.05f && dist_pf > 82.0f)
                {
                    const float dist_w = ImClamp((dist_pf - 82.0f) / 210.0f, 0.0f, 1.0f);
                    const float grip_b = is_mouse ? 0.74f : (is_hover ? 1.16f : 0.84f);
                    const float ov_mag = ImMin(dist * (0.022f + 0.042f * ov_cfg) * dist_w * grip_b * fast_flick_scale * (0.75f + 0.50f * next_rand()), 14.0f * scale);
                    const float lat_err = (next_rand() - 0.5f) * 0.28f;
                    ov_x = (ux + nx * lat_err) * ov_mag;
                    ov_y = (uy + ny * lat_err) * ov_mag;

                    const float arc_dot = ctrl_x * nx + ctrl_y * ny;
                    const float lat_sign = (fabsf(arc_dot) > 1.0f)
                        ? ((arc_dot > 0.0f) ? -1.0f : 1.0f)
                        : ((cfg_aimbot_handedness == 0) ? -1.0f : 1.0f);
                    const float bounce_amp = ov_mag * (is_hover ? 0.55f : (is_mouse ? 0.32f : 0.40f)) * (0.65f + 0.55f * next_rand());
                    bn_x = (nx * lat_sign - ux * 0.22f) * bounce_amp;
                    bn_y = (ny * lat_sign - uy * 0.22f) * bounce_amp;
                }
            }
        }

        prev_chord_x = dx;
        prev_chord_y = dy;
        has_prev_chord = (dist > 6.0f);
    }
    else
    {
        target_x = raw_tx + off_x;
        target_y = raw_ty + off_y;
    }

    if (move_duration > 0.0f && move_elapsed < move_duration)
    {
        lazer_settled_sec = 0.0f;
        step_lazer_motion(dt, scale);
    }
    else
    {
        lazer_settled_sec += dt;
        if (lazer_settled_sec > 0.095f)
        {
            lazer_stream_active = false;
            cur_vx = 0.0f;
            cur_vy = 0.0f;
            has_cur_vel = false;
        }
        float hx = 0.0f, hy = 0.0f;
        step_lazer_tremor(dt, scale, 1.0f, hx, hy);
        clamp_lazer_total_offset_px(off_x, off_y, hx, hy);
        // Blend settled offset gently with per-frame speed ceiling instead of snapping
        const float goal_sx = target_x + hx;
        const float goal_sy = target_y + hy;
        const float smooth_a = 1.0f - expf(-30.0f * dt);
        float sdx = (goal_sx - cur_x) * smooth_a;
        float sdy = (goal_sy - cur_y) * smooth_a;
        const float max_step = 480.0f * ImMax(scale, 0.2f) * dt;
        const float step_len = sqrtf(sdx * sdx + sdy * sdy);
        if (step_len > max_step && step_len > 1.0e-4f)
        {
            sdx *= max_step / step_len;
            sdy *= max_step / step_len;
        }
        move_client_mouse(cur_x + sdx, cur_y + sdy);
    }
}

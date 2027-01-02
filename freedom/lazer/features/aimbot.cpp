#include "lazer/features/aimbot.h"
#include "lazer/features/relax.h"
#include "lazer/features/timewarp.h"
#include "features/relax_imperfect.h"
#include "features/idle_bot.h"
#include "features/replay_motion.h"
#include "features/spinner_orbit.h"
#include "features/cursor_motion.h"
#include "lazer/features/replay_recorder.h"
#include "memory.h"
#include "ui/debug_log.h"
#include "imgui.h"

#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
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
volatile double g_lazer_clock_time_ms = 0.0;
volatile double g_lazer_clock_rate = 1.0;
volatile bool g_lazer_resume_overlay_active = false;
volatile int g_lazer_replay_path_state = 0;
static volatile uint32_t g_lazer_gameplay_hb = 0;
static bool g_lazer_gameplay_active_flag = false;

static inline double get_lazer_effective_rate()
{
    const double clk_r = g_lazer_clock_rate;
    if (std::isfinite(clk_r) && clk_r >= 0.25 && clk_r <= 4.0)
        return clk_r;
    if (cfg_timewarp_enabled && cfg_timewarp_rate_lazer > 0.05)
        return cfg_timewarp_rate_lazer;
    return 1.0;
}

struct LazerMimicStyle
{
    float arc_strength = 0.25f;
    float overshoot_pct = 60.0f;
    float pace_mul = 1.0f;
    float tremor_mul = 1.0f;
    bool is_mouse = false;
    bool is_hover = false;
};

static inline LazerMimicStyle get_lazer_effective_style()
{
    LazerMimicStyle st;
    st.arc_strength = cfg_aimbot_arc_strength;
    st.overshoot_pct = cfg_aimbot_overshoot;
    st.is_mouse = (cfg_aimbot_device != 0);
    st.is_hover = (!st.is_mouse && cfg_aimbot_pen_grip != 0);

    if (!cfg_replay_mimic_style)
        return st;

    const MotionProfile prof = g_replay_motion.get_active_profile();
    if (!prof.valid)
        return st;

    const float b = ImClamp(cfg_replay_mimic_blend / 100.0f, 0.0f, 1.0f);
    st.arc_strength = st.arc_strength * (1.0f - b) + ImClamp(prof.avg_arc_ratio * 0.45f, 0.04f, 0.28f) * b;
    st.overshoot_pct = st.overshoot_pct * (1.0f - b) + ImClamp(prof.avg_overshoot_ratio * 100.0f, 0.0f, 100.0f) * b;
    const float target_pace = ImClamp(520.0f / ImMax(prof.cruise_speed_pf, 180.0f), 0.78f, 1.35f);
    st.pace_mul = 1.0f * (1.0f - b) + target_pace * b;
    const float target_trem = ImClamp(prof.micro_shake_rms_pf / 0.35f, 0.55f, 1.40f);
    st.tremor_mul = 1.0f * (1.0f - b) + target_trem * b;
    if (b >= 0.50f)
    {
        st.is_mouse = (prof.suggested_device != 0);
        st.is_hover = (!st.is_mouse && prof.suggested_grip != 0);
    }
    return st;
}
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
static float lazer_spin_err_x = 0.0f;
static float lazer_spin_err_y = 0.0f;
static float lazer_spin_verr_x = 0.0f;
static float lazer_spin_verr_y = 0.0f;
static bool lazer_spin_err_init = false;
static SpinnerOrbitState lazer_spin_orbit;

static float trem_slow_x = 0.0f;
static float trem_slow_y = 0.0f;
static float trem_drv_x = 0.0f;
static float trem_drv_y = 0.0f;
static float trem_fast_x = 0.0f;
static float trem_fast_y = 0.0f;

static IdleBotEngine lazer_idle_bot;
static CursorMotionEngine lazer_motion;
static CursorPhase lazer_phase = CursorPhase::Intro;
static bool was_in_lazer_break = false;
static double last_committed_obj_time = -100.0;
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

static inline float wrap_2pi(float a)
{
    constexpr float TWO_PI = 6.28318530f;
    a = fmodf(a, TWO_PI);
    if (a < 0.0f) a += TWO_PI;
    return a;
}

static inline float tablet_flick_ease(float t, bool keep_motion, float move_dur_s = 0.15f)
{
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    const bool is_mouse = (cfg_aimbot_device != 0);
    const bool is_hover = (!is_mouse && cfg_aimbot_pen_grip != 0);
    // Softer exponent on ultra-short DT jumps (<= 0.11s) prevents 40%+ frame-1 front-loading at 60 FPS
    const float base_p = is_mouse ? 1.22f : (is_hover ? 1.34f : 1.26f);
    const float dt_soft = ImClamp((0.12f - move_dur_s) / 0.07f, 0.0f, 1.0f);
    const float p = base_p + (1.08f - base_p) * dt_soft;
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
    // Keep the same continuous, velocity-flowing DT feel when already in motion (DT, NoMod, HT),
    // while easing smoothly out of rest when starting from idle/pause on slow/medium maps.
    if (!keep_motion && move_dur_s > 0.16f)
    {
        const float start_blend = ImClamp((move_dur_s - 0.16f) / 0.28f, 0.0f, 1.0f);
        const float s0 = smootherstep_unit(raw_t);
        const float fast_e = tablet_flick_ease(raw_t, false, move_dur_s);
        return fast_e + (s0 - fast_e) * start_blend;
    }
    const float fast_e = tablet_flick_ease(raw_t, true, move_dur_s);
    const float glide_blend = ImClamp((move_dur_s - 0.14f) / 0.30f, 0.0f, 1.0f);
    if (glide_blend <= 0.001f)
        return fast_e;
    const float flow_e = 0.44f * raw_t + 0.56f * smoothstep_unit(raw_t);
    const float target_e = keep_motion ? flow_e : (0.34f * raw_t + 0.66f * smoothstep_unit(raw_t));
    return fast_e + (target_e - fast_e) * glide_blend;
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
    const LazerMimicStyle eff = get_lazer_effective_style();
    const bool is_mouse = eff.is_mouse;
    const bool is_hover = eff.is_hover;
    const float eff_amp = amp_scale * eff.tremor_mul;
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

    float tx = (trem_slow_x + trem_fast_x) * eff_amp;
    float ty = (trem_slow_y + trem_fast_y) * eff_amp;
    const float max_pf = (is_mouse ? 0.65f : (is_hover ? (2.6f * nerve) : 0.90f)) * ImMax(eff_amp, 0.05f);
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

static inline void append_fat_hdr(std::vector<uint8_t> &out, uint16_t max_stack, uint32_t code_size, uint32_t local_sig)
{
    uint8_t hdr[12] = {
        0x13, 0x30,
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

static inline void patch_rel32(std::vector<uint8_t> &buf, size_t op_off, size_t target_off)
{
    int32_t rel = (int32_t)target_off - (int32_t)(op_off + 5);
    memcpy(&buf[op_off + 1], &rel, sizeof(rel));
}

void init_aimbot_lazer(uintptr_t ruleset_base)
{
    if (!ruleset_base)
    {
        FR_ERROR("aimbot: osu.Game.Rulesets.Osu.dll not loaded");
        aimbot_found = false;
        return;
    }

    // Shared Rulesets.Osu metadata tokens (resolved dynamically so osu!lazer updates don't break IL)
    uint32_t tok_vec2 = find_type_token(ruleset_base, "osuTK", "Vector2");
    uint32_t tok_quad = find_type_token(ruleset_base, "osu.Framework.Graphics.Primitives", "Quad");
    uint32_t tok_get_quad = find_memberref_token(ruleset_base, "osu.Framework.Graphics", "Drawable", "get_ScreenSpaceDrawQuad");
    uint32_t tok_quad_centre = find_memberref_token(ruleset_base, "osu.Framework.Graphics.Primitives", "Quad", "get_Centre");
    uint32_t tok_get_input_mgr = find_memberref_token(ruleset_base, "osu.Framework.Graphics", "Drawable", "GetContainingInputManager");
    uint32_t tok_mpai_ctor = find_memberref_token(ruleset_base, "osu.Framework.Input.StateChanges", "MousePositionAbsoluteInput", ".ctor");
    uint32_t tok_mpai_pos = find_memberref_token(ruleset_base, "osu.Framework.Input.StateChanges", "MousePositionAbsoluteInput", "Position");
    uint32_t tok_im_cur_state = find_memberref_token(ruleset_base, "osu.Framework.Input", "InputManager", "CurrentState");
    uint32_t tok_mpai_apply = find_memberref_token(ruleset_base, "osu.Framework.Input.StateChanges", "MousePositionAbsoluteInput", "Apply");
    uint32_t tok_get_time = find_memberref_token(ruleset_base, "osu.Framework.Graphics.Transforms", "Transformable", "get_Time");
    uint32_t fld_cur_time = find_memberref_token(ruleset_base, "osu.Framework.Timing", "FrameTimeInfo", "Current");
    uint32_t tok_start_time = find_memberref_token(ruleset_base, "osu.Game.Rulesets.Objects", "HitObject", "get_StartTime");
    uint32_t tok_ihas_end_time = find_memberref_token(ruleset_base, "osu.Game.Rulesets.Objects.Types", "IHasDuration", "get_EndTime");
    uint32_t tok_judged = find_memberref_token(ruleset_base, "osu.Game.Rulesets.Objects.Drawables", "DrawableHitObject", "get_Judged");
    uint32_t tok_has_result = find_memberref_token(ruleset_base, "osu.Game.Rulesets.Judgements", "JudgementResult", "get_HasResult");

    // 1. OsuCursorContainer.Update()
    uint32_t tok_cursor_upd = find_method_token(ruleset_base, "osu.Game.Rulesets.Osu.UI.Cursor", "OsuCursorContainer", "Update", 0);
    ManagedMethodInfo cursor_mi;
    if (!tok_cursor_upd || !tok_vec2 || !tok_quad || !tok_get_input_mgr || !tok_mpai_ctor || !tok_mpai_pos || !tok_im_cur_state || !tok_mpai_apply ||
        !read_managed_method(ruleset_base, tok_cursor_upd, &cursor_mi) || cursor_mi.has_eh || !cursor_mi.code || cursor_mi.code_size == 0)
    {
        FR_ERROR("aimbot: failed to resolve OsuCursorContainer.Update metadata");
        aimbot_found = false;
        return;
    }

    {
        std::vector<uint8_t> il;
        il.reserve(460 + cursor_mi.code_size);

        // Telemetry: g_lazer_cursor_update_count++
        uint8_t hb_upd[] = { 0x21, INT64_BYTEA((uintptr_t)&g_lazer_cursor_update_count), 0xE0, 0x25, 0x4A, 0x17, 0x58, 0x54 };
        il.insert(il.end(), hb_upd, hb_upd + sizeof(hb_upd));

        // Aimbot cursor override prefix
        uint8_t ov_chk[] = { 0x21, INT64_BYTEA((uintptr_t)&g_lazer_aim_override), 0xE0, 0x47 };
        il.insert(il.end(), ov_chk, ov_chk + sizeof(ov_chk));
        size_t br_ov1 = il.size(); il.push_back(0x2C); il.push_back(0x00);

        uint8_t ov_im[] = { 0x02, 0x28, INT32_BYTEA(tok_get_input_mgr) };
        il.insert(il.end(), ov_im, ov_im + sizeof(ov_im));
        size_t br_ov2 = il.size(); il.push_back(0x2C); il.push_back(0x00);

        uint8_t ov_apply[] = {
            0x73, INT32_BYTEA(tok_mpai_ctor), 0x25,
            0x21, INT64_BYTEA((uintptr_t)g_lazer_aim_vec2), 0xE0,
            0x71, INT32_BYTEA(tok_vec2),
            0x7D, INT32_BYTEA(tok_mpai_pos),
            0x02, 0x28, INT32_BYTEA(tok_get_input_mgr), 0x7B, INT32_BYTEA(tok_im_cur_state),
            0x02, 0x28, INT32_BYTEA(tok_get_input_mgr), 0x6F, INT32_BYTEA(tok_mpai_apply),
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_cursor_apply_count), 0xE0, 0x25, 0x4A, 0x17, 0x58, 0x54
        };
        il.insert(il.end(), ov_apply, ov_apply + sizeof(ov_apply));

        size_t commit_off = il.size();
        patch_rel8(il, br_ov1, commit_off);
        patch_rel8(il, br_ov2, commit_off);

        // Update-thread seqlock commit latch
        uint8_t commit[] = {
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_snap_seq), 0xE0, 0x25, 0x4A, 0x17, 0x58, 0x54,
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_snap_has_target), 0xE0, 0x21, INT64_BYTEA((uintptr_t)&g_lazer_has_target), 0xE0, 0x47, 0x52,
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_snap_time_off), 0xE0, 0x21, INT64_BYTEA((uintptr_t)&g_lazer_best_time_offset), 0xE0, 0x4F, 0x57,
            0x21, INT64_BYTEA((uintptr_t)g_lazer_snap_vec2), 0xE0, 0x21, INT64_BYTEA((uintptr_t)g_lazer_vec2_buf), 0xE0,
            0x71, INT32_BYTEA(tok_vec2), 0x81, INT32_BYTEA(tok_vec2),
            0x21, INT64_BYTEA((uintptr_t)g_lazer_snap_quad_buf), 0xE0, 0x21, INT64_BYTEA((uintptr_t)g_lazer_quad_buf), 0xE0,
            0x71, INT32_BYTEA(tok_quad), 0x81, INT32_BYTEA(tok_quad),
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_snap_has_slider), 0xE0, 0x21, INT64_BYTEA((uintptr_t)&g_lazer_has_slider), 0xE0, 0x47, 0x52,
            0x21, INT64_BYTEA((uintptr_t)g_lazer_snap_slider_vec2), 0xE0, 0x21, INT64_BYTEA((uintptr_t)g_lazer_slider_vec2_buf), 0xE0,
            0x71, INT32_BYTEA(tok_vec2), 0x81, INT32_BYTEA(tok_vec2),
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_snap_has_spinner), 0xE0, 0x21, INT64_BYTEA((uintptr_t)&g_lazer_has_spinner), 0xE0, 0x47, 0x52,
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_snap_spinner_time_off), 0xE0, 0x21, INT64_BYTEA((uintptr_t)&g_lazer_spinner_time_off), 0xE0, 0x4F, 0x57,
            0x21, INT64_BYTEA((uintptr_t)g_lazer_snap_spinner_vec2), 0xE0, 0x21, INT64_BYTEA((uintptr_t)g_lazer_spinner_vec2_buf), 0xE0,
            0x71, INT32_BYTEA(tok_vec2), 0x81, INT32_BYTEA(tok_vec2),
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_snap_seq), 0xE0, 0x25, 0x4A, 0x17, 0x58, 0x54,
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_has_target), 0xE0, 0x16, 0x52,
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_has_slider), 0xE0, 0x16, 0x52,
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_has_spinner), 0xE0, 0x16, 0x52,
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_best_time_offset), 0xE0,
            0x23, 0x00, 0x00, 0x00, 0x00, 0x65, 0xCD, 0xCD, 0xC1, 0x57 // -1e9
        };
        il.insert(il.end(), commit, commit + sizeof(commit));
        il.insert(il.end(), cursor_mi.code, cursor_mi.code + cursor_mi.code_size);

        std::vector<uint8_t> body;
        body.reserve(12 + il.size());
        append_fat_hdr(body, (std::max)(cursor_mi.max_stack, (uint16_t)4), (uint32_t)il.size(), cursor_mi.local_sig);
        body.insert(body.end(), il.begin(), il.end());

        if (!patch_managed_method(ruleset_base, tok_cursor_upd, body.data(), body.size(), "aimbot"))
        {
            aimbot_found = false;
            return;
        }
    }

    // 2. OsuInputManager.get_AllowUserCursorMovement() -> osu.Game.Rulesets.Osu.dll
    uint32_t tok_allow = find_method_token(ruleset_base, "osu.Game.Rulesets.Osu", "OsuInputManager", "get_AllowUserCursorMovement", 0);
    ManagedMethodInfo allow_mi;
    if (tok_allow && read_managed_method(ruleset_base, tok_allow, &allow_mi) && !allow_mi.has_eh && allow_mi.code && allow_mi.code_size > 0)
    {
        uint8_t prefix[] = {
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_aim_override), 0xE0, 0x47,
            0x2C, 0x02,
            0x16, 0x2A
        };
        uint32_t code_sz = (uint32_t)sizeof(prefix) + allow_mi.code_size;
        std::vector<uint8_t> body;
        if (code_sz < 64)
        {
            body.push_back((uint8_t)((code_sz << 2) | 0x02u));
        }
        else
        {
            append_fat_hdr(body, (std::max)(allow_mi.max_stack, (uint16_t)2), code_sz, allow_mi.local_sig);
        }
        body.insert(body.end(), prefix, prefix + sizeof(prefix));
        body.insert(body.end(), allow_mi.code, allow_mi.code + allow_mi.code_size);
        if (!patch_managed_method(ruleset_base, tok_allow, body.data(), body.size(), "aimbot_allow_cursor"))
            FR_ERROR("aimbot: AllowUserCursorMovement patch failed (non-fatal)");
    }
    else
    {
        FR_ERROR("aimbot: AllowUserCursorMovement metadata invalid (non-fatal)");
    }

    // 3. PassThroughInputManager.syncMousePosition() -> osu.Framework.dll
    uintptr_t framework_base = GetModuleBaseAddress(L"osu.Framework.dll");
    if (framework_base)
    {
        uint32_t tok_sync = find_method_token(framework_base, "osu.Framework.Input", "PassThroughInputManager", "syncMousePosition", 0);
        ManagedMethodInfo sync_mi;
        if (tok_sync && read_managed_method(framework_base, tok_sync, &sync_mi) && !sync_mi.has_eh && sync_mi.code && sync_mi.code_size > 0)
        {
            uint8_t prefix[] = {
                0x21, INT64_BYTEA((uintptr_t)&g_lazer_aim_override), 0xE0, 0x47,
                0x2C, 0x01,
                0x2A
            };
            uint32_t code_sz = (uint32_t)sizeof(prefix) + sync_mi.code_size;
            std::vector<uint8_t> body;
            body.reserve(12 + code_sz);
            append_fat_hdr(body, (std::max)(sync_mi.max_stack, (uint16_t)3), code_sz, sync_mi.local_sig);
            body.insert(body.end(), prefix, prefix + sizeof(prefix));
            body.insert(body.end(), sync_mi.code, sync_mi.code + sync_mi.code_size);
            if (!patch_managed_method(framework_base, tok_sync, body.data(), body.size(), "aimbot_sync_mouse"))
                FR_ERROR("aimbot: syncMousePosition patch failed (non-fatal)");
        }
        else
        {
            FR_ERROR("aimbot: syncMousePosition metadata invalid (non-fatal)");
        }
    }
    else
    {
        FR_ERROR("aimbot: osu.Framework.dll not loaded");
    }

    // 4. DrawableSlider.Update() -> osu.Game.Rulesets.Osu.dll
    uint32_t tok_sl_upd = find_method_token(ruleset_base, "osu.Game.Rulesets.Osu.Objects.Drawables", "DrawableSlider", "Update", 0);
    uint32_t tok_sl_hitobj = find_method_token(ruleset_base, "osu.Game.Rulesets.Osu.Objects.Drawables", "DrawableSlider", "get_HitObject", 0);
    uint32_t tok_sl_ball = find_method_token(ruleset_base, "osu.Game.Rulesets.Osu.Objects.Drawables", "DrawableSlider", "get_Ball", 0);
    uint32_t tok_sl_end = find_method_token(ruleset_base, "osu.Game.Rulesets.Osu.Objects", "Slider", "get_EndTime", 0);
    if (!tok_sl_end) tok_sl_end = tok_ihas_end_time;
    ManagedMethodInfo sl_mi;
    if (tok_sl_upd && tok_judged && tok_get_time && fld_cur_time && tok_sl_hitobj && tok_start_time && tok_sl_end && tok_sl_ball && tok_get_quad && tok_quad && tok_quad_centre && tok_vec2 &&
        read_managed_method(ruleset_base, tok_sl_upd, &sl_mi) && !sl_mi.has_eh && sl_mi.code && sl_mi.code_size > 0)
    {
        std::vector<uint8_t> il;
        il.reserve(200 + sl_mi.code_size);

        uint8_t s1[] = { 0x21, INT64_BYTEA((uintptr_t)&cfg_aimbot_lock), 0xE0, 0x47 };
        il.insert(il.end(), s1, s1 + sizeof(s1));
        size_t br1 = il.size(); il.push_back(0x39); il.insert(il.end(), 4, 0x00);

        uint8_t s2[] = { 0x02, 0x6F, INT32_BYTEA(tok_judged) };
        il.insert(il.end(), s2, s2 + sizeof(s2));
        size_t br2 = il.size(); il.push_back(0x3A); il.insert(il.end(), 4, 0x00);

        uint8_t s3[] = {
            0x02, 0x28, INT32_BYTEA(tok_get_time), 0x7B, INT32_BYTEA(fld_cur_time),
            0x02, 0x28, INT32_BYTEA(tok_sl_hitobj), 0x6F, INT32_BYTEA(tok_start_time)
        };
        il.insert(il.end(), s3, s3 + sizeof(s3));
        size_t br3 = il.size(); il.push_back(0x32); il.push_back(0x00); // blt.s

        uint8_t s4[] = {
            0x02, 0x28, INT32_BYTEA(tok_get_time), 0x7B, INT32_BYTEA(fld_cur_time),
            0x02, 0x28, INT32_BYTEA(tok_sl_hitobj), 0x6F, INT32_BYTEA(tok_sl_end)
        };
        il.insert(il.end(), s4, s4 + sizeof(s4));
        size_t br4 = il.size(); il.push_back(0x30); il.push_back(0x00); // bgt.s

        uint8_t s5[] = { 0x02, 0x28, INT32_BYTEA(tok_sl_ball) };
        il.insert(il.end(), s5, s5 + sizeof(s5));
        size_t br5 = il.size(); il.push_back(0x2C); il.push_back(0x00); // brfalse.s

        uint8_t cap[] = {
            0x21, INT64_BYTEA((uintptr_t)g_lazer_slider_quad_buf), 0xE0,
            0x02, 0x28, INT32_BYTEA(tok_sl_ball),
            0x6F, INT32_BYTEA(tok_get_quad), 0x81, INT32_BYTEA(tok_quad),
            0x21, INT64_BYTEA((uintptr_t)g_lazer_slider_vec2_buf), 0xE0,
            0x21, INT64_BYTEA((uintptr_t)g_lazer_slider_quad_buf), 0xE0,
            0x28, INT32_BYTEA(tok_quad_centre), 0x81, INT32_BYTEA(tok_vec2),
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_has_slider), 0xE0, 0x17, 0x52
        };
        il.insert(il.end(), cap, cap + sizeof(cap));

        size_t orig_off = il.size();
        patch_rel32(il, br1, orig_off);
        patch_rel32(il, br2, orig_off);
        patch_rel8(il, br3, orig_off);
        patch_rel8(il, br4, orig_off);
        patch_rel8(il, br5, orig_off);

        il.insert(il.end(), sl_mi.code, sl_mi.code + sl_mi.code_size);

        std::vector<uint8_t> body;
        body.reserve(12 + il.size());
        append_fat_hdr(body, (std::max)(sl_mi.max_stack, (uint16_t)4), (uint32_t)il.size(), sl_mi.local_sig);
        body.insert(body.end(), il.begin(), il.end());

        if (!patch_managed_method(ruleset_base, tok_sl_upd, body.data(), body.size(), "aimbot_slider"))
            FR_ERROR("aimbot: DrawableSlider.Update patch failed (non-fatal)");
    }
    else
    {
        FR_ERROR("aimbot: DrawableSlider.Update metadata invalid (non-fatal)");
    }

    // 5. DrawableSpinner.UpdateAfterChildren() -> osu.Game.Rulesets.Osu.dll
    uint32_t tok_sp_upd = find_method_token(ruleset_base, "osu.Game.Rulesets.Osu.Objects.Drawables", "DrawableSpinner", "UpdateAfterChildren", 0);
    uint32_t tok_sp_res = find_method_token(ruleset_base, "osu.Game.Rulesets.Osu.Objects.Drawables", "DrawableSpinner", "get_Result", 0);
    uint32_t tok_sp_hitobj = find_method_token(ruleset_base, "osu.Game.Rulesets.Osu.Objects.Drawables", "DrawableSpinner", "get_HitObject", 0);
    uint32_t tok_sp_end = find_method_token(ruleset_base, "osu.Game.Rulesets.Osu.Objects", "Spinner", "get_EndTime", 0);
    if (!tok_sp_end) tok_sp_end = tok_ihas_end_time;
    ManagedMethodInfo sp_mi;
    if (tok_sp_upd && tok_sp_res && tok_has_result && tok_get_time && fld_cur_time && tok_sp_hitobj && tok_start_time && tok_sp_end && tok_get_quad && tok_quad && tok_quad_centre && tok_vec2 &&
        read_managed_method(ruleset_base, tok_sp_upd, &sp_mi) && !sp_mi.has_eh && sp_mi.code && sp_mi.code_size > 0)
    {
        std::vector<uint8_t> il;
        il.reserve(240 + sp_mi.code_size);

        uint8_t s1[] = { 0x21, INT64_BYTEA((uintptr_t)&cfg_aimbot_lock), 0xE0, 0x47 };
        il.insert(il.end(), s1, s1 + sizeof(s1));
        size_t br1 = il.size(); il.push_back(0x39); il.insert(il.end(), 4, 0x00);

        uint8_t s2[] = { 0x21, INT64_BYTEA((uintptr_t)&cfg_spins_per_minute), 0xE0, 0x4A };
        il.insert(il.end(), s2, s2 + sizeof(s2));
        size_t br2 = il.size(); il.push_back(0x39); il.insert(il.end(), 4, 0x00);

        uint8_t s3[] = { 0x02, 0x28, INT32_BYTEA(tok_sp_res), 0x6F, INT32_BYTEA(tok_has_result) };
        il.insert(il.end(), s3, s3 + sizeof(s3));
        size_t br3 = il.size(); il.push_back(0x3A); il.insert(il.end(), 4, 0x00);

        uint8_t s4[] = {
            0x02, 0x28, INT32_BYTEA(tok_get_time), 0x7B, INT32_BYTEA(fld_cur_time),
            0x02, 0x28, INT32_BYTEA(tok_sp_hitobj), 0x6F, INT32_BYTEA(tok_start_time),
            0x23, 0x00, 0x00, 0x00, 0x00, 0x00, 0xC0, 0x92, 0x40, // 1200.0
            0x59
        };
        il.insert(il.end(), s4, s4 + sizeof(s4));
        size_t br4 = il.size(); il.push_back(0x32); il.push_back(0x00); // blt.s

        uint8_t s5[] = {
            0x02, 0x28, INT32_BYTEA(tok_get_time), 0x7B, INT32_BYTEA(fld_cur_time),
            0x02, 0x28, INT32_BYTEA(tok_sp_hitobj), 0x6F, INT32_BYTEA(tok_sp_end)
        };
        il.insert(il.end(), s5, s5 + sizeof(s5));
        size_t br5 = il.size(); il.push_back(0x30); il.push_back(0x00); // bgt.s

        uint8_t cap[] = {
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_spinner_time_off), 0xE0,
            0x02, 0x28, INT32_BYTEA(tok_get_time), 0x7B, INT32_BYTEA(fld_cur_time),
            0x02, 0x28, INT32_BYTEA(tok_sp_hitobj), 0x6F, INT32_BYTEA(tok_start_time),
            0x59, 0x57,
            0x21, INT64_BYTEA((uintptr_t)g_lazer_spinner_quad_buf), 0xE0,
            0x02, 0x6F, INT32_BYTEA(tok_get_quad), 0x81, INT32_BYTEA(tok_quad),
            0x21, INT64_BYTEA((uintptr_t)g_lazer_spinner_vec2_buf), 0xE0,
            0x21, INT64_BYTEA((uintptr_t)g_lazer_spinner_quad_buf), 0xE0,
            0x28, INT32_BYTEA(tok_quad_centre), 0x81, INT32_BYTEA(tok_vec2),
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_has_spinner), 0xE0, 0x17, 0x52
        };
        il.insert(il.end(), cap, cap + sizeof(cap));

        size_t orig_off = il.size();
        patch_rel32(il, br1, orig_off);
        patch_rel32(il, br2, orig_off);
        patch_rel32(il, br3, orig_off);
        patch_rel8(il, br4, orig_off);
        patch_rel8(il, br5, orig_off);

        il.insert(il.end(), sp_mi.code, sp_mi.code + sp_mi.code_size);

        std::vector<uint8_t> body;
        body.reserve(12 + il.size());
        append_fat_hdr(body, (std::max)(sp_mi.max_stack, (uint16_t)4), (uint32_t)il.size(), sp_mi.local_sig);
        body.insert(body.end(), il.begin(), il.end());

        if (!patch_managed_method(ruleset_base, tok_sp_upd, body.data(), body.size(), "aimbot_spinner"))
            FR_ERROR("aimbot: DrawableSpinner.UpdateAfterChildren patch failed (non-fatal)");
    }
    else
    {
        FR_ERROR("aimbot: DrawableSpinner.UpdateAfterChildren metadata invalid (non-fatal)");
    }

    // 6. OsuResumeOverlay.PopIn() -> osu.Game.Rulesets.Osu.dll
    uint32_t tok_popin = find_method_token(ruleset_base, "osu.Game.Rulesets.Osu.UI", "OsuResumeOverlay", "PopIn", 0);
    ManagedMethodInfo pi_mi;
    if (tok_popin && read_managed_method(ruleset_base, tok_popin, &pi_mi) && !pi_mi.has_eh && pi_mi.code && pi_mi.code_size > 0)
    {
        uint8_t prefix[] = { 0x21, INT64_BYTEA((uintptr_t)&g_lazer_resume_overlay_active), 0xE0, 0x17, 0x52 };
        uint32_t code_sz = (uint32_t)sizeof(prefix) + pi_mi.code_size;
        std::vector<uint8_t> body;
        body.reserve(12 + code_sz);
        append_fat_hdr(body, (std::max)(pi_mi.max_stack, (uint16_t)4), code_sz, pi_mi.local_sig);
        body.insert(body.end(), prefix, prefix + sizeof(prefix));
        body.insert(body.end(), pi_mi.code, pi_mi.code + pi_mi.code_size);
        if (!patch_managed_method(ruleset_base, tok_popin, body.data(), body.size(), "aimbot_resume_popin"))
            FR_ERROR("aimbot: OsuResumeOverlay.PopIn patch failed (non-fatal)");
    }
    else
    {
        FR_ERROR("aimbot: OsuResumeOverlay.PopIn metadata invalid (non-fatal)");
    }

    // 7. OsuResumeOverlay.PopOut() -> osu.Game.Rulesets.Osu.dll
    uint32_t tok_popout = find_method_token(ruleset_base, "osu.Game.Rulesets.Osu.UI", "OsuResumeOverlay", "PopOut", 0);
    ManagedMethodInfo po_mi;
    if (tok_popout && read_managed_method(ruleset_base, tok_popout, &po_mi) && !po_mi.has_eh && po_mi.code && po_mi.code_size > 0)
    {
        uint8_t prefix[] = { 0x21, INT64_BYTEA((uintptr_t)&g_lazer_resume_overlay_active), 0xE0, 0x16, 0x52 };
        uint32_t code_sz = (uint32_t)sizeof(prefix) + po_mi.code_size;
        std::vector<uint8_t> body;
        body.reserve(12 + code_sz);
        append_fat_hdr(body, (std::max)(po_mi.max_stack, (uint16_t)4), code_sz, po_mi.local_sig);
        body.insert(body.end(), prefix, prefix + sizeof(prefix));
        body.insert(body.end(), po_mi.code, po_mi.code + po_mi.code_size);
        if (!patch_managed_method(ruleset_base, tok_popout, body.data(), body.size(), "aimbot_resume_popout"))
            FR_ERROR("aimbot: OsuResumeOverlay.PopOut patch failed (non-fatal)");
    }
    else
    {
        FR_ERROR("aimbot: OsuResumeOverlay.PopOut metadata invalid (non-fatal)");
    }

    // MasterGameplayClockContainer.Update() -> osu.Game.dll
    // Captures gameplay-only g_lazer_clock_running & g_lazer_clock_time_ms without OsuGameBase menu clock interference
    uintptr_t game_base = GetModuleBaseAddress(L"osu.Game.dll");
    if (game_base)
    {
        bool patched_master_clk = false;
        uint32_t mgcc_upd_tok = find_method_token(game_base, "osu.Game.Screens.Play", "MasterGameplayClockContainer", "Update", 0);
        uint32_t gcc_time_tok = find_method_token(game_base, "osu.Game.Screens.Play", "GameplayClockContainer", "get_CurrentTime", 0);
        uint32_t gcc_run_tok  = find_method_token(game_base, "osu.Game.Screens.Play", "GameplayClockContainer", "get_IsRunning", 0);
        uint32_t gcc_rate_tok = find_method_token(game_base, "osu.Game.Screens.Play", "GameplayClockContainer", "get_Rate", 0);
        ManagedMethodInfo mgcc_mi;
        if (mgcc_upd_tok && gcc_time_tok && gcc_run_tok &&
            read_managed_method(game_base, mgcc_upd_tok, &mgcc_mi) &&
            !mgcc_mi.has_eh && mgcc_mi.code && mgcc_mi.code_size == 13 && mgcc_mi.code[mgcc_mi.code_size - 1] == 0x2A)
        {
            const uint32_t orig_body_len = mgcc_mi.code_size - 1;
            const uint32_t suffix_len = gcc_rate_tok ? 67u : 50u;
            const uint32_t new_code_size = orig_body_len + suffix_len;
            const uint16_t new_max_stack = (std::max)(mgcc_mi.max_stack, (uint16_t)4);
            std::vector<uint8_t> masterClkBody;
            masterClkBody.reserve(12 + new_code_size);
            uint8_t hdr[12] = {
                0x13, 0x30,
                (uint8_t)(new_max_stack & 0xFFu), (uint8_t)((new_max_stack >> 8) & 0xFFu),
                INT32_BYTEA(new_code_size),
                INT32_BYTEA(mgcc_mi.local_sig)
            };
            masterClkBody.insert(masterClkBody.end(), hdr, hdr + 12);
            masterClkBody.insert(masterClkBody.end(), mgcc_mi.code, mgcc_mi.code + orig_body_len);
            uint8_t suffix_core[49] = {
                // g_lazer_gameplay_hb++ [15 bytes]
                0x21, INT64_BYTEA((uintptr_t)&g_lazer_gameplay_hb),
                0xE0, 0x25, 0x4A, 0x17, 0x58, 0x54,
                // g_lazer_clock_running = this.get_IsRunning() [17 bytes]
                0x21, INT64_BYTEA((uintptr_t)&g_lazer_clock_running),
                0xE0,
                0x02,
                0x6F, INT32_BYTEA(gcc_run_tok),
                0x52,
                // g_lazer_clock_time_ms = this.get_CurrentTime() [17 bytes]
                0x21, INT64_BYTEA((uintptr_t)&g_lazer_clock_time_ms),
                0xE0,
                0x02,
                0x6F, INT32_BYTEA(gcc_time_tok),
                0x57
            };
            masterClkBody.insert(masterClkBody.end(), suffix_core, suffix_core + sizeof(suffix_core));
            if (gcc_rate_tok)
            {
                uint8_t suffix_rate[17] = {
                    // g_lazer_clock_rate = this.get_Rate() [17 bytes]
                    0x21, INT64_BYTEA((uintptr_t)&g_lazer_clock_rate),
                    0xE0,
                    0x02,
                    0x6F, INT32_BYTEA(gcc_rate_tok),
                    0x57
                };
                masterClkBody.insert(masterClkBody.end(), suffix_rate, suffix_rate + sizeof(suffix_rate));
            }
            masterClkBody.push_back(0x2A);
            patched_master_clk = patch_managed_method(game_base, mgcc_upd_tok, masterClkBody.data(), masterClkBody.size(), "aimbot_master_clock");
        }

        if (!patched_master_clk)
        {
            uint32_t clock_upd_tok = find_method_token(game_base, "osu.Game.Beatmaps", "FramedBeatmapClock", "Update", 0);
            uint32_t clock_time_tok = find_method_token(game_base, "osu.Game.Beatmaps", "FramedBeatmapClock", "get_CurrentTime", 0);
            uint32_t final_clk_fld = find_field_token(game_base, "osu.Game.Beatmaps", "FramedBeatmapClock", "finalClockSource");
            uint32_t get_is_running = find_memberref_token(game_base, "osu.Framework.Timing", "IClock", "get_IsRunning");
            ManagedMethodInfo clock_mi;
            if (clock_upd_tok && clock_time_tok && final_clk_fld && get_is_running &&
                read_managed_method(game_base, clock_upd_tok, &clock_mi) &&
                !clock_mi.has_eh && clock_mi.code && clock_mi.code_size > 0 && clock_mi.code_size <= 512)
            {
                const uint32_t prefix_len = 39u;
                const uint32_t new_code_size = prefix_len + clock_mi.code_size;
                const uint16_t new_max_stack = (std::max)(clock_mi.max_stack, (uint16_t)3);
                std::vector<uint8_t> clockUpdateBody;
                clockUpdateBody.reserve(12 + new_code_size);
                uint8_t hdr[12] = {
                    0x13, 0x30,
                    (uint8_t)(new_max_stack & 0xFFu), (uint8_t)((new_max_stack >> 8) & 0xFFu),
                    INT32_BYTEA(new_code_size),
                    INT32_BYTEA(clock_mi.local_sig)
                };
                clockUpdateBody.insert(clockUpdateBody.end(), hdr, hdr + 12);
                uint8_t prefix[39] = {
                    0x21, INT64_BYTEA((uintptr_t)&g_lazer_clock_running),
                    0xE0,
                    0x02,
                    0x7B, INT32_BYTEA(final_clk_fld),
                    0x6F, INT32_BYTEA(get_is_running),
                    0x52,
                    0x21, INT64_BYTEA((uintptr_t)&g_lazer_clock_time_ms),
                    0xE0,
                    0x02,
                    0x28, INT32_BYTEA(clock_time_tok),
                    0x57
                };
                clockUpdateBody.insert(clockUpdateBody.end(), prefix, prefix + prefix_len);
                clockUpdateBody.insert(clockUpdateBody.end(), clock_mi.code, clock_mi.code + clock_mi.code_size);

                if (!patch_managed_method(game_base, clock_upd_tok, clockUpdateBody.data(), clockUpdateBody.size(), "aimbot_clock_running"))
                    FR_ERROR("aimbot: FramedBeatmapClock.Update patch failed (non-fatal)");
            }
            else
            {
                FR_ERROR("aimbot: clock metadata/IL resolve failed (non-fatal)");
            }
        }
    }

    aimbot_found = relax_found;
}

static void update_lazer_idle_wander(float w, float h, float dt)
{
    const float scale = h / 480.0f;
    if (scale <= 1.0e-5f)
        return;

    const float pf_origin_x = (w - 512.0f * scale) * 0.5f;
    const float pf_origin_y = (h - 384.0f * scale) * 0.5f + 8.0f * scale;
    const float speed_pf = ImClamp(cfg_aimbot_wander_speed, 120.0f, 1200.0f);
    const float rest_ratio = ImClamp(cfg_aimbot_idle_rest_bias / 100.0f, 0.0f, 1.0f);
    const int style = ImClamp(cfg_aimbot_idle_style, 0, 3);
    const bool is_mouse = (cfg_aimbot_device != 0);

    if (!wander_init)
    {
        const float pf_x = ImClamp((cur_x - pf_origin_x) / scale, 24.0f, 488.0f);
        const float pf_y = ImClamp((cur_y - pf_origin_y) / scale, 20.0f, 364.0f);
        float vx_pf = 0.0f;
        float vy_pf = 0.0f;
        if (has_cur_vel)
        {
            vx_pf = (cur_vx / scale) * 0.72f;
            vy_pf = (cur_vy / scale) * 0.72f;
        }
        const float fatigue_in = ImClamp(active_play_sec / 65.0f, 0.0f, 1.0f);
        const uint32_t entropy = (uint32_t)(ImGui::GetTime() * 1000.0) ^ (uint32_t)GetTickCount();
        lazer_idle_bot.reset();
        lazer_idle_bot.seed_entry(pf_x, pf_y, vx_pf, vy_pf, style, speed_pf, rest_ratio, fatigue_in, entropy);
        wander_init = true;
    }

    float md_pf_x = mouse_drift_x / scale;
    float md_pf_y = mouse_drift_y / scale;
    lazer_idle_bot.step(dt, style, speed_pf, rest_ratio, is_mouse, md_pf_x, md_pf_y, 10000.0f);
    mouse_drift_x = md_pf_x * scale;
    mouse_drift_y = md_pf_y * scale;

    const float raw_x = pf_origin_x + lazer_idle_bot.pos_x * scale;
    const float raw_y = pf_origin_y + lazer_idle_bot.pos_y * scale;
    const float prev_bx = ImClamp(raw_x, w * 0.06f, w * 0.94f);
    const float prev_by = ImClamp(raw_y, h * 0.06f, h * 0.94f);
    cur_vx = lazer_idle_bot.vel_x * scale;
    cur_vy = lazer_idle_bot.vel_y * scale;
    has_cur_vel = true;
    lazer_motion.sync_with_vel(prev_bx, prev_by, cur_vx, cur_vy);
    lazer_motion.phase = lazer_phase;

    float rtx = 0.0f, rty = 0.0f;
    const float idle_trem_amp = (lazer_idle_bot.mode == IdleBotMode::OrganicRest)
        ? ((cfg_aimbot_device == 0 && cfg_aimbot_pen_grip != 0) ? 0.75f : 0.40f)
        : 0.28f;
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
    const float step_dt = (move_duration > 0.0f && move_duration < 0.14f) ? ImMin(dt, 0.028f) : dt;
    move_elapsed += step_dt;
    const float raw_t = ImClamp(move_elapsed / ImMax(move_duration, 0.008f), 0.0f, 1.0f);
    const LazerMimicStyle eff = get_lazer_effective_style();
    const bool is_mouse = eff.is_mouse;
    const bool is_hover = eff.is_hover;
    const bool is_arm = (cfg_aimbot_pivot_style != 0);
    const CursorMotionParams safe_p = sanitize_cursor_params(
        eff.arc_strength, eff.overshoot_pct, cfg_aimbot_random_offset * scale,
        cur_radius_px, is_arm, is_mouse, is_hover, scale);

    float ref_x = target_x, ref_y = target_y;
    float ref_vx = 0.0f, ref_vy = 0.0f;
    float tx = 0.0f, ty = 0.0f;
    if (lazer_stream_active)
    {
        // Keep C1 stream ribbon continuity while tracking smoothly through CursorMotionEngine
        eval_hermite_stroke(
            start_x, start_y, st_m0x, st_m0y,
            target_x, target_y, st_m1x, st_m1y,
            raw_t, 1.0f, move_duration,
            ref_x, ref_y, ref_vx, ref_vy);
        lazer_motion.step_track_reference(ref_x, ref_y, ref_vx, ref_vy, 38.0f, dt, safe_p.max_speed);
        step_lazer_tremor(dt, scale, 0.20f, tx, ty);
        clamp_lazer_total_offset_px(off_x, off_y, tx, ty);
    }
    else
    {
        const bool keep_m = lazer_in_motion || (move_duration < 0.12f);
        float s = 0.0f, ds_dt = 0.0f;
        eval_human_quintic(raw_t, path_curve_skew, keep_m, s, ds_dt);
        eval_hermite_stroke(
            start_x, start_y, path_m0x, path_m0y,
            target_x, target_y, path_m1x, path_m1y,
            s, ds_dt, move_duration,
            ref_x, ref_y, ref_vx, ref_vy);

        const float ov = overshoot_lobe(raw_t);
        const float bn = bounce_next_lobe(raw_t);
        ref_x += ov_x * ov + bn_x * bn;
        ref_y += ov_y * ov + bn_y * bn;

        const float track_omega = (move_duration < 0.14f) ? 32.0f : (keep_m ? 25.0f : 22.0f);
        lazer_motion.step_track_reference(ref_x, ref_y, ref_vx, ref_vy, track_omega, dt, safe_p.max_speed);

        step_lazer_tremor(dt, scale, 0.15f + 0.85f * smoothstep_unit(raw_t * raw_t), tx, ty);
        if (raw_t > 0.75f)
            clamp_lazer_total_offset_px(off_x, off_y, tx, ty);
    }

    cur_vx = lazer_motion.vel_x;
    cur_vy = lazer_motion.vel_y;
    has_cur_vel = true;
    const float out_x = lazer_motion.pos_x + tx;
    const float out_y = lazer_motion.pos_y + ty;
    move_client_mouse(out_x, out_y);
    cur_x = lazer_motion.pos_x;
    cur_y = lazer_motion.pos_y;
}

bool is_lazer_gameplay_active()
{
    return g_lazer_gameplay_active_flag;
}

void update_aimbot_lazer()
{
    double now = ImGui::GetTime();

    static uint32_t prev_gp_hb = 0;
    static double last_gp_hb_time = -100.0;
    const uint32_t cur_gp_hb = g_lazer_gameplay_hb;
    if (cur_gp_hb != prev_gp_hb)
    {
        prev_gp_hb = cur_gp_hb;
        last_gp_hb_time = now;
    }
    const bool gp_screen_alive = (last_gp_hb_time >= 0.0) && ((now - last_gp_hb_time) <= 0.35);
    g_lazer_gameplay_active_flag = gp_screen_alive && g_lazer_clock_running && !g_lazer_resume_overlay_active;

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
        lazer_motion.reset(CursorPhase::Intro);
        lazer_phase = CursorPhase::Intro;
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
                        (fabsf(sp_cx) < 4.0f && fabsf(sp_cy) < 4.0f) ||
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
        const double r_rate = get_lazer_effective_rate();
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
                jroll, eff_od, cfg_relax_miss_bias, next_rand(), next_rand(), gap_hint, cfg_relax_timing_offset);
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
            const RelaxOdWindows safe_win = compute_osu_od_windows(od_setting.enabled ? od_setting.value : 8.5f);
            const double max_50_safe = (double)(ImMax(safe_win.hit100_ms, safe_win.hit50_ms - 8.0f) * (float)r_rate);
            raw_off = ImClamp(raw_off, -max_50_safe, max_50_safe);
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

    const bool replay_path_wanted = (cfg_replay_enabled && cfg_replay_aim && !g_lazer_in_replay_player);
    const bool want_cursor_control = (!g_lazer_in_replay_player && (cfg_aimbot_lock || replay_path_wanted));

    static double last_auto_load_check = -10.0;
    if (replay_path_wanted && g_hwnd && ((now - last_auto_load_check) >= 1.0 || (snap_alive_now && !prev_snap_alive)))
    {
        last_auto_load_check = now;
        wchar_t wtitle[256] = {0};
        int wlen = GetWindowTextW(g_hwnd, wtitle, 255);
        if (wlen > 0)
        {
            char win_u8[256] = {0};
            WideCharToMultiByte(CP_UTF8, 0, wtitle, wlen, win_u8, sizeof(win_u8) - 1, 0, 0);
            g_replay_motion.auto_load_for_beatmap(win_u8);
        }
    }

    if (!g_lazer_clock_running || g_lazer_resume_overlay_active || clock_paused || !aimbot_found || !want_cursor_control || !g_hwnd || ImGui::GetIO().WantCaptureMouse || ImGui::GetIO().WantCaptureKeyboard)
    {
        g_lazer_replay_path_state = replay_path_wanted ? 4 : 0;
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
        lazer_motion.reset(CursorPhase::Intro);
        lazer_phase = CursorPhase::Intro;
        return;
    }

    ImVec2 disp = ImGui::GetIO().DisplaySize;
    const float w = (disp.x > 100.0f) ? disp.x : 1280.0f;
    const float h = (disp.y > 100.0f) ? disp.y : 720.0f;
    const float scale = h / 480.0f;

    if (has_spinner && (sp_cx < 4.0f || sp_cx > w - 4.0f || sp_cy < 4.0f || sp_cy > h - 4.0f))
        has_spinner = false;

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
        lazer_motion.sync(cur_x, cur_y);
    }
    else if (!lazer_motion.initialized)
    {
        lazer_motion.sync(cur_x, cur_y);
    }

    float dt = ImGui::GetIO().DeltaTime;
    if (dt <= 0.0f) dt = 0.016f;
    if (dt > 0.04f) dt = 0.04f;

    if (replay_path_wanted)
    {
        float rp_pf_x = 256.0f, rp_pf_y = 192.0f;
        if (g_replay_motion.sample_path_at(g_lazer_clock_time_ms + (double)cfg_replay_time_offset_ms, rp_pf_x, rp_pf_y))
        {
            if (cfg_replay_hardrock)
                rp_pf_y = 384.0f - rp_pf_y;
            const float pf_origin_x = (w - 512.0f * scale) * 0.5f;
            const float pf_origin_y = (h - 384.0f * scale) * 0.5f + 8.0f * scale;
            const float tx = ImClamp(pf_origin_x + rp_pf_x * scale, 2.0f, w - 2.0f);
            const float ty = ImClamp(pf_origin_y + rp_pf_y * scale, 2.0f, h - 2.0f);
            cur_vx = (dt > 1e-4f) ? ((tx - cur_x) / dt) : 0.0f;
            cur_vy = (dt > 1e-4f) ? ((ty - cur_y) / dt) : 0.0f;
            cur_x = tx;
            cur_y = ty;
            has_cur_vel = true;
            g_lazer_replay_path_state = 1;
            move_client_mouse(tx, ty);
            return;
        }
        g_lazer_replay_path_state = g_replay_motion.get_status().has_loaded ? 3 : 2;
        if (!cfg_aimbot_lock)
        {
            g_lazer_aim_override = false;
            return;
        }
    }
    else
    {
        g_lazer_replay_path_state = 0;
    }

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
        lazer_motion.sync_with_vel(cur_x, cur_y, slider_vel_x, slider_vel_y);
        lazer_phase = CursorPhase::Active;
        move_client_mouse(cur_x + tx, cur_y + ty);
        cur_x = lazer_motion.pos_x;
        cur_y = lazer_motion.pos_y;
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
        const double rate = get_lazer_effective_rate();

        if (sp_time_off < 0.0)
        {
            lazer_spin_init = false;
            // Do not overwrite an earlier active circle right before the spinner, and only
            // compute the approach entry point when spinner approach actually begins (never stale)
            if (!has_tgt || sp_time_off >= time_off)
            {
                if (!lazer_spin_approach_ready || !prev_was_spinner_approach)
                {
                    const float adx = cur_x - sp_cx;
                    const float ady = cur_y - sp_cy;
                    const float alen = sqrtf(adx * adx + ady * ady);
                    float entry_ang = (alen > 6.0f * scale) ? atan2f(ady, adx) : (next_rand() * TWO_PI);
                    // Aim ahead in the spin direction (+spin_dir) so CCW approach curves CCW into orbit (never CW first)
                    entry_ang += spin_dir * ((alen < base_r_px * 0.85f) ? 0.25f : 0.34f);
                    lazer_spin_approach_x = sp_cx + base_r_px * cosf(entry_ang);
                    lazer_spin_approach_y = sp_cy + base_r_px * sinf(entry_ang);
                    lazer_spin_approach_ready = true;
                }
                has_tgt = true;
                is_spinner_approach = true;
                raw_tx = lazer_spin_approach_x;
                raw_ty = lazer_spin_approach_y;
                time_off = sp_time_off;
            }
            else
            {
                lazer_spin_approach_ready = false;
            }
        }
        else if (!(has_tgt && time_off < 0.0))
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

            const float asp_cfg = ImClamp(cfg_spinner_aspect, 0.25f, 1.00f);
            const float circle_stab = 1.0f - 0.65f * ImClamp((asp_cfg - 0.78f) / 0.22f, 0.0f, 1.0f);

            if (!lazer_spin_init)
            {
                const float hand_x = (cfg_aimbot_handedness == 0) ? 1.0f : -1.0f;
                lazer_spin_aspect_base = asp_cfg;
                lazer_spin_tilt_base = (cfg_aimbot_handedness == 0)
                    ? (-0.70f + next_rand() * 0.42f)
                    : (0.28f + next_rand() * 0.42f);
                lazer_spin_fast_axis = lazer_spin_tilt_base + (next_rand() - 0.5f) * 0.60f;
                lazer_spin_ramp_dur = 0.28f + next_rand() * 0.12f;

                // Roll bias targets but start all drifts at 0 so frame 0 aligns exactly to live cursor
                lazer_spin_bias_x = hand_x * (0.14f + 0.14f * next_rand()) * base_r_px * circle_stab;
                lazer_spin_bias_y = (next_rand() - 0.55f) * 0.24f * base_r_px * circle_stab;
                lazer_spin_drift_x = 0.0f;
                lazer_spin_drift_y = 0.0f;
                lazer_spin_rad_drift_px = 0.0f;
                lazer_spin_rpm_drift = 0.0f;
                lazer_spin_tilt_drift = 0.0f;
                lazer_spin_shape_p1_px = 0.0f;
                lazer_spin_shape_p2_px = 0.0f;

                float rdx = cur_x - sp_cx;
                float rdy = cur_y - sp_cy;
                if (cfg_spinner_pattern != 0)
                {
                    const float hand_sign = (cfg_aimbot_handedness == 0) ? 1.0f : -1.0f;
                    lazer_spin_orbit.reset_matching_cursor(
                        cfg_spinner_pattern, rdx, rdy, base_r_px, asp_cfg,
                        scale, hand_sign, next_rand(), next_rand(),
                        lazer_spin_angle, lazer_spin_entry_r_px);
                    lazer_spin_cur_r_px = lazer_spin_entry_r_px;
                }
                else
                {
                    lazer_spin_orbit.reset(lazer_spin_tilt_base, asp_cfg, next_rand(), next_rand());
                    const float ct0 = cosf(lazer_spin_tilt_base);
                    const float st0 = sinf(lazer_spin_tilt_base);
                    const float loc_x = rdx * ct0 + rdy * st0;
                    const float loc_y = (-rdx * st0 + rdy * ct0) / ImMax(lazer_spin_aspect_base, 0.25f);
                    const float ellip_r = sqrtf(loc_x * loc_x + loc_y * loc_y);
                    lazer_spin_angle = (ellip_r > 1.5f * scale) ? wrap_2pi(atan2f(loc_y, loc_x)) : (next_rand() * TWO_PI);

                    lazer_spin_entry_r_px = ImClamp(ellip_r, 4.0f * scale, ImMax(base_r_px * 3.8f, 320.0f * scale));
                    lazer_spin_cur_r_px = lazer_spin_entry_r_px;
                }

                // Strictly align initial angular velocity to spin_dir (never spin CW first then flip CCW)
                const float actual_r_px = sqrtf(rdx * rdx + rdy * rdy);
                if (has_cur_vel && actual_r_px > 6.0f * scale)
                {
                    const float r_inv = 1.0f / actual_r_px;
                    const float tx_u = -rdy * r_inv; // +angle (CW) tangent in screen Y-down
                    const float ty_u = rdx * r_inv;
                    const float tan_v = cur_vx * tx_u + cur_vy * ty_u;
                    const float signed_omega = (tan_v / ImMax(actual_r_px, 12.0f * scale)) * spin_dir;
                    lazer_spin_entry_omega = spin_dir * ImClamp(signed_omega, 0.12f * omega_target, 0.90f * omega_target);
                }
                else
                {
                    lazer_spin_entry_omega = spin_dir * omega_target * 0.12f;
                }

                const float entry_dist_pf = fabsf(actual_r_px - base_r_px) / ImMax(scale, 0.2f);
                lazer_spin_entry_dur = ImClamp(0.22f + entry_dist_pf / 500.0f, 0.22f, 0.50f);

                lazer_spin_elapsed = 0.0f;
                lazer_spin_entry_x = cur_x;
                lazer_spin_entry_y = cur_y;
                lazer_spin_cur_x = cur_x;
                lazer_spin_cur_y = cur_y;
                lazer_spin_err_x = 0.0f;
                lazer_spin_err_y = 0.0f;
                lazer_spin_verr_x = 0.0f;
                lazer_spin_verr_y = 0.0f;
                lazer_spin_err_init = false;
                if (has_cur_vel)
                {
                    const float max_entry_v = 1400.0f * ImMax(scale, 0.2f);
                    const float ev_len = sqrtf(cur_vx * cur_vx + cur_vy * cur_vy);
                    const float ev_sc = (ev_len > max_entry_v && ev_len > 1.0e-4f) ? (max_entry_v / ev_len) : 1.0f;
                    lazer_spin_vx = cur_vx * ev_sc;
                    lazer_spin_vy = cur_vy * ev_sc;
                    // Strip opposite-direction tangential inertia so frame 0 never sweeps CW before turning CCW
                    if (actual_r_px > 6.0f * scale)
                    {
                        const float r_inv = 1.0f / actual_r_px;
                        const float rx_u = rdx * r_inv;
                        const float ry_u = rdy * r_inv;
                        const float tx_u = -ry_u;
                        const float ty_u = rx_u;
                        const float vr = lazer_spin_vx * rx_u + lazer_spin_vy * ry_u;
                        float vt = lazer_spin_vx * tx_u + lazer_spin_vy * ty_u;
                        if (vt * spin_dir < 0.0f)
                            vt = 0.0f;
                        lazer_spin_vx = rx_u * vr + tx_u * vt;
                        lazer_spin_vy = ry_u * vr + ty_u * vt;
                    }
                }
                else
                {
                    lazer_spin_vx = 0.0f;
                    lazer_spin_vy = 0.0f;
                }
                lazer_spin_init = true;
            }

            lazer_spin_elapsed += dt;
            const float spin_env = smootherstep_unit(lazer_spin_elapsed / 0.30f);

            auto step_ou = [dt](float &val, float mean, float theta, float sigma)
            {
                const float e = expf(-theta * dt);
                const float s = sigma * sqrtf(ImMax(0.0f, 1.0f - e * e));
                val = mean + (val - mean) * e + next_rand_normal() * s;
            };
            step_ou(lazer_spin_drift_x, lazer_spin_bias_x, 1.6f, base_r_px * 0.16f * circle_stab);
            step_ou(lazer_spin_drift_y, lazer_spin_bias_y, 1.6f, base_r_px * 0.16f * circle_stab);
            step_ou(lazer_spin_rad_drift_px, 0.0f, 2.4f, base_r_px * 0.13f * circle_stab);
            step_ou(lazer_spin_tilt_drift, 0.0f, 1.5f, 0.15f * circle_stab);
            step_ou(lazer_spin_rpm_drift, 0.0f, 2.0f, 0.065f);
            step_ou(lazer_spin_shape_p1_px, 0.0f, 3.2f, base_r_px * 0.07f * circle_stab);
            step_ou(lazer_spin_shape_p2_px, 0.0f, 3.2f, base_r_px * 0.07f * circle_stab);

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

            const float sp_mess = ImClamp(cfg_spinner_imperfection / 100.0f, 0.0f, 1.0f);
            const float r_floor = (lazer_spin_elapsed < 0.28f) ? (4.0f * scale) : (12.5f * scale);
            const float min_ry = (lazer_spin_elapsed < 0.28f) ? (3.0f * scale) : (6.0f * scale);
            const float eff_rad_drift = lazer_spin_rad_drift_px * spin_env * sp_mess;
            const float rx = ImMax(r_floor, lazer_spin_cur_r_px + eff_rad_drift);
            const float ry = ImClamp(rx * asp_cfg, min_ry, rx);

            float eff_dx = lazer_spin_drift_x * spin_env * sp_mess;
            float eff_dy = lazer_spin_drift_y * spin_env * sp_mess;
            const float max_center_off = 0.46f * ImMin(rx, ry) * circle_stab;
            const float c_len = sqrtf(eff_dx * eff_dx + eff_dy * eff_dy);
            if (c_len > max_center_off && c_len > 1.0e-4f)
            {
                const float sc = max_center_off / c_len;
                eff_dx *= sc;
                eff_dy *= sc;
            }

            const float drift_scale_r = ImMax(lazer_spin_cur_r_px, 14.0f * scale);
            float local_r_mod = 1.0f + (lazer_spin_shape_p1_px * cosf(2.0f * lazer_spin_angle + 0.5f) +
                                        lazer_spin_shape_p2_px * sinf(3.0f * lazer_spin_angle - 0.8f)) / drift_scale_r;
            local_r_mod = ImClamp(local_r_mod, 0.86f, 1.14f);
            const float eff_r_mod = 1.0f + (local_r_mod - 1.0f) * spin_env * sp_mess;

            const float spin_ramp_total = ImMax(lazer_spin_ramp_dur, lazer_spin_entry_dur * 0.85f);
            const float ramp_frac = smootherstep_unit(lazer_spin_elapsed / spin_ramp_total);
            const float peak_settle = (lazer_spin_elapsed > spin_ramp_total)
                ? (1.0f - 0.06f * smoothstep_unit((lazer_spin_elapsed - spin_ramp_total) / 0.65f))
                : 1.0f;
            const float fatigue = (lazer_spin_elapsed > 2.2f)
                ? (1.0f - ImClamp((lazer_spin_elapsed - 2.2f) * 0.025f, 0.0f, 0.08f))
                : 1.0f;
            const float wrist_rhythm = 1.0f + (0.06f + 0.12f * sp_mess * circle_stab) * cosf(lazer_spin_angle - lazer_spin_fast_axis);
            // Scale angular speed while spiraling in from far away so linear speed stays natural & never lags across center
            const float r_speed_scale = ImClamp(base_r_px / ImMax(lazer_spin_cur_r_px, base_r_px), 0.30f, 1.0f);
            const float full_omega = spin_dir * omega_target * r_speed_scale * peak_settle * fatigue * wrist_rhythm * ImClamp(1.0f + lazer_spin_rpm_drift * sp_mess, 0.86f, 1.14f);
            const float omega_cur = lazer_spin_entry_omega + (full_omega - lazer_spin_entry_omega) * ramp_frac;

            float orbit_x = sp_cx;
            float orbit_y = sp_cy;
            float orbit_vx = 0.0f;
            float orbit_vy = 0.0f;
            if (cfg_spinner_pattern != 0)
            {
                const float hand_sign = (cfg_aimbot_handedness == 0) ? 1.0f : -1.0f;
                const SpinnerOrbitEval ev = lazer_spin_orbit.step_and_eval(
                    cfg_spinner_pattern,
                    dt,
                    sp_cx,
                    sp_cy,
                    lazer_spin_cur_r_px + eff_rad_drift * (0.25f + 0.75f * sp_mess),
                    asp_cfg,
                    lazer_spin_angle,
                    omega_cur,
                    spin_dir,
                    eff_r_mod,
                    scale,
                    hand_sign,
                    next_rand(),
                    cfg_spinner_imperfection);
                orbit_x = ev.x;
                orbit_y = ev.y;
                orbit_vx = ev.vx;
                orbit_vy = ev.vy;
            }
            else
            {
                const float tilt = lazer_spin_tilt_base + lazer_spin_tilt_drift * spin_env * sp_mess;
                const float ct = cosf(tilt);
                const float st = sinf(tilt);
                const float ca = cosf(lazer_spin_angle);
                const float sa = sinf(lazer_spin_angle);
                const float lx = rx * eff_r_mod * ca;
                const float ly = ry * eff_r_mod * sa;

                const float dlx = -rx * eff_r_mod * sa;
                const float dly = ry * eff_r_mod * ca;
                orbit_vx = (dlx * ct - dly * st) * omega_cur;
                orbit_vy = (dlx * st + dly * ct) * omega_cur;

                orbit_x = sp_cx + eff_dx + (lx * ct - ly * st);
                orbit_y = sp_cy + eff_dy + (lx * st + ly * ct);
            }

            // Exact analytical critically damped residual spring: zero steady-state lag, exact radius, immune to dt spikes
            if (!lazer_spin_err_init)
            {
                lazer_spin_err_x = lazer_spin_cur_x - orbit_x;
                lazer_spin_err_y = lazer_spin_cur_y - orbit_y;
                // Keep initial velocity strictly aligned with orbit on frame 0 if residual would push backward
                lazer_spin_verr_x = lazer_spin_vx - orbit_vx;
                lazer_spin_verr_y = lazer_spin_vy - orbit_vy;
                lazer_spin_err_init = true;
            }
            const float cap_omega = (lazer_spin_elapsed < 0.30f) ? 14.0f : 18.0f;
            const float e_dt = expf(-cap_omega * dt);
            const float c1x = lazer_spin_verr_x + cap_omega * lazer_spin_err_x;
            const float c1y = lazer_spin_verr_y + cap_omega * lazer_spin_err_y;
            lazer_spin_err_x = (lazer_spin_err_x + c1x * dt) * e_dt;
            lazer_spin_err_y = (lazer_spin_err_y + c1y * dt) * e_dt;
            lazer_spin_verr_x = (lazer_spin_verr_x - cap_omega * c1x * dt) * e_dt;
            lazer_spin_verr_y = (lazer_spin_verr_y - cap_omega * c1y * dt) * e_dt;
            lazer_spin_cur_x = orbit_x + lazer_spin_err_x;
            lazer_spin_cur_y = orbit_y + lazer_spin_err_y;
            lazer_spin_vx = orbit_vx + lazer_spin_verr_x;
            lazer_spin_vy = orbit_vy + lazer_spin_verr_y;

            float tx = 0.0f, ty = 0.0f;
            step_lazer_tremor(dt, scale, (0.38f + 0.55f * sp_mess) * circle_stab, tx, ty);
            const float out_x = lazer_spin_cur_x + tx;
            const float out_y = lazer_spin_cur_y + ty;
            prev_tx = out_x;
            prev_ty = out_y;
            cur_vx = lazer_spin_vx;
            cur_vy = lazer_spin_vy;
            has_cur_vel = true;
            lazer_motion.sync_with_vel(lazer_spin_cur_x, lazer_spin_cur_y, lazer_spin_vx, lazer_spin_vy);
            lazer_phase = CursorPhase::Active;
            move_client_mouse(out_x, out_y);

            lazer_spin_angle = wrap_2pi(lazer_spin_angle + omega_cur * dt);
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

    const double rate = get_lazer_effective_rate();
    if (!has_tgt)
    {
        // Finish in-flight flick cleanly across brief update-thread frame gaps before classifying pause/break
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
        if (exited_spinner && cfg_aimbot_idle_wander)
            last_committed_obj_time = -100.0;
        else if (exited_spinner)
            last_committed_obj_time = now;

        const bool snap_alive = (now - last_snap_change_time) <= 0.25;
        const bool is_intro = (last_committed_obj_time < 0.0);
        const double gap_ms = is_intro ? 1e9 : ((now - last_committed_obj_time) * 1000.0);
        const CursorPhase p = classify_cursor_phase(is_intro, gap_ms, rate);
        lazer_phase = p;

        if (cfg_aimbot_idle_wander && snap_alive && (p == CursorPhase::Intro || p == CursorPhase::Break || exited_spinner))
        {
            was_in_lazer_break = true;
            if (disp.x > 100.0f && disp.y > 100.0f)
                update_lazer_idle_wander(disp.x, disp.y, dt);
        }
        else if (snap_alive && p == CursorPhase::ShortPause)
        {
            lazer_motion.step_short_pause(dt, disp.x * 0.06f, disp.x * 0.94f, disp.y * 0.06f, disp.y * 0.94f);
            cur_vx = lazer_motion.vel_x;
            cur_vy = lazer_motion.vel_y;
            has_cur_vel = (cur_vx * cur_vx + cur_vy * cur_vy) > 4.0f;
            if (has_cur_vel || cfg_aimbot_idle_wander)
            {
                if (cfg_aimbot_idle_wander)
                    coast_lazer_idle_tremor(disp.x, disp.y, dt, scale);
                else
                {
                    move_client_mouse(lazer_motion.pos_x, lazer_motion.pos_y);
                    cur_x = lazer_motion.pos_x;
                    cur_y = lazer_motion.pos_y;
                }
            }
            else
            {
                lazer_motion.step_hold_stable(cur_x, cur_y, CursorPhase::ShortPause);
                wander_init = false;
                was_in_lazer_break = false;
                g_lazer_aim_override = false;
            }
        }
        else
        {
            lazer_motion.step_hold_stable(cur_x, cur_y, p);
            has_cur_vel = false;
            wander_init = false;
            was_in_lazer_break = false;
            g_lazer_aim_override = false;
        }
        return;
    }

    const bool is_mouse = (cfg_aimbot_device != 0);
    const bool is_hover = (!is_mouse && cfg_aimbot_pen_grip != 0);
    const bool is_arm = (cfg_aimbot_pivot_style != 0);

    if (prev_was_slider_or_spinner)
    {
        prev_target_time_off = 1e9;
        prev_was_slider_or_spinner = false;
    }
    float d_prev = std::sqrt((raw_tx - prev_tx) * (raw_tx - prev_tx) + (raw_ty - prev_ty) * (raw_ty - prev_ty));
    const bool target_reset_time = (time_off < prev_target_time_off - 12.0);
    const bool spinner_approach_started = (is_spinner_approach && !prev_was_spinner_approach);
    prev_was_spinner_approach = is_spinner_approach;
    const bool is_new_circle = spinner_approach_started || (d_prev > 12.0f) || (d_prev > 3.5f && target_reset_time);
    bool target_changed = is_new_circle;
    prev_target_time_off = time_off;
    if (target_changed && !is_spinner_approach && time_off < -1340.0 * rate)
    {
        if (prev_was_spinner_active)
        {
            prev_was_spinner_active = false;
            if (cfg_aimbot_idle_wander)
                last_committed_obj_time = -100.0;
            else
                last_committed_obj_time = now;
        }
        const bool is_intro = (last_committed_obj_time < 0.0);
        const double gap_ms = is_intro ? 1e9 : ((now - last_committed_obj_time) * 1000.0);
        const CursorPhase p = classify_cursor_phase(is_intro, gap_ms, rate);
        lazer_phase = p;

        if (cfg_aimbot_idle_wander && (was_in_lazer_break || p == CursorPhase::Intro || p == CursorPhase::Break) && disp.x > 100.0f && disp.y > 100.0f)
        {
            was_in_lazer_break = true;
            update_lazer_idle_wander(disp.x, disp.y, dt);
        }
        else if (p == CursorPhase::ShortPause)
        {
            lazer_motion.step_short_pause(dt, disp.x * 0.06f, disp.x * 0.94f, disp.y * 0.06f, disp.y * 0.94f);
            cur_vx = lazer_motion.vel_x;
            cur_vy = lazer_motion.vel_y;
            has_cur_vel = (cur_vx * cur_vx + cur_vy * cur_vy) > 4.0f;
            if (cfg_aimbot_idle_wander)
                coast_lazer_idle_tremor(disp.x, disp.y, dt, scale);
            else if (has_cur_vel)
            {
                move_client_mouse(lazer_motion.pos_x, lazer_motion.pos_y);
                cur_x = lazer_motion.pos_x;
                cur_y = lazer_motion.pos_y;
            }
            else
            {
                lazer_motion.step_hold_stable(cur_x, cur_y, CursorPhase::ShortPause);
                g_lazer_aim_override = false;
            }
        }
        else
        {
            lazer_motion.step_hold_stable(cur_x, cur_y, p);
            has_cur_vel = false;
            g_lazer_aim_override = false;
        }
        return;
    }

    const bool entered_from_spinner = prev_was_spinner_active;
    prev_was_spinner_active = false;
    last_committed_obj_time = now;
    const bool entered_from_break = was_in_lazer_break;
    was_in_lazer_break = false;
    lazer_phase = CursorPhase::Active;
    if (entered_from_spinner)
    {
        // Strip opposing rotational velocity so post-spinner jumps never whip backwards
        lazer_motion.damp_velocity_toward(raw_tx - cur_x, raw_ty - cur_y, 0.35f, 0.18f, 650.0f * scale);
        cur_vx = lazer_motion.vel_x;
        cur_vy = lazer_motion.vel_y;
        has_cur_vel = (cur_vx * cur_vx + cur_vy * cur_vy) > 16.0f;
    }
    else if (entered_from_break)
    {
        // Neutralize arbitrary Idle Wander swirl/jump velocity opposing the first circle
        lazer_motion.damp_velocity_toward(raw_tx - cur_x, raw_ty - cur_y, 0.22f, 0.14f, 450.0f * scale);
        cur_vx = lazer_motion.vel_x;
        cur_vy = lazer_motion.vel_y;
        has_cur_vel = (cur_vx * cur_vx + cur_vy * cur_vy) > 16.0f;
    }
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
        lazer_in_motion = (move_elapsed < move_duration * 0.98f) || (lazer_settled_sec < 0.20f) || has_cur_vel;
        start_x = cur_x;
        start_y = cur_y;

        const LazerMimicStyle eff_init = get_lazer_effective_style();
        const CursorMotionParams safe_init = sanitize_cursor_params(
            eff_init.arc_strength, eff_init.overshoot_pct, cfg_aimbot_random_offset * scale,
            cur_radius_px, is_arm, eff_init.is_mouse, eff_init.is_hover, scale);
        const float safe_off_px = safe_init.safe_offset_max;
        const float dx0 = raw_tx - start_x;
        const float dy0 = raw_ty - start_y;
        const float d0 = std::sqrt(dx0 * dx0 + dy0 * dy0);

        // Keep stream mode strictly for genuine streams so 1/2-beat DT jumps don't flip tangent laws
        const float max_stream_chord = ImMax(cur_radius_px * 3.1f, 105.0f * scale);
        const bool fast_cadence = (tgt_dt > 0.010f && tgt_dt <= 0.145f);
        const bool tight_time = (-time_off <= 145.0 * rate);
        lazer_stream_active = !is_spinner_approach && is_new_circle && (fast_cadence || (has_prev_chord && tight_time)) && (d0 <= max_stream_chord) && (d_prev <= max_stream_chord);

        if (is_spinner_approach)
        {
            off_x = 0.0f;
            off_y = 0.0f;
        }
        else if (!is_new_circle)
        {
            // Keep existing landing offset on the same circle so cursor never hops inside it
        }
        else if (cfg_aimbot_random_offset > 0.0f)
        {
            if (lazer_stream_active)
            {
                const float st_dt = ImClamp(tgt_dt, 0.03f, 0.20f);
                lazer_stream_drift_phase += st_dt * 3.8f;
                const float max_off = ImMin(safe_off_px * 0.65f, cur_radius_px * 0.42f);
                const float drift_x = max_off * 0.55f * (0.65f * sinf(lazer_stream_drift_phase) + 0.35f * cosf(lazer_stream_drift_phase * 1.63f));
                const float drift_y = max_off * 0.55f * (0.65f * cosf(lazer_stream_drift_phase * 0.87f + 0.9f) + 0.35f * sinf(lazer_stream_drift_phase * 1.41f));
                const float blend = 1.0f - expf(-6.0f * st_dt);
                off_x += (drift_x - off_x) * blend;
                off_y += (drift_y - off_y) * blend;
            }
            else
            {
                constexpr float TWO_PI = 6.2831853f;
                const float max_off = safe_off_px;
                float a = next_rand() * TWO_PI;
                float r = (0.25f + 0.75f * std::sqrt(next_rand())) * max_off;
                off_x = 0.45f * off_x + 0.55f * (r * cosf(a));
                off_y = 0.45f * off_y + 0.55f * (r * sinf(a));
            }
        }
        else
        {
            off_x = 0.0f;
            off_y = 0.0f;
        }

        // Directional Edge Hits on jumps only (keep stream ribbon, same-circle retarget & spinner approach centered and smooth)
        if (is_new_circle && !lazer_stream_active && !is_spinner_approach && d0 > 45.0f * scale)
        {
            const float in_ux = dx0 / d0;
            const float in_uy = dy0 / d0;
            const float jump_w = ImClamp((d0 - 45.0f * scale) / (180.0f * scale), 0.0f, 1.0f);
            const float edge_px = cur_radius_px * (0.14f + 0.28f * jump_w) * (0.75f + 0.40f * next_rand());
            off_x -= in_ux * edge_px;
            off_y -= in_uy * edge_px;
        }

        if (is_mouse && is_new_circle && d0 > 20.0f * scale)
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

        if (lazer_stream_active)
        {
            // Keep aimbot stream timing completely decoupled from Relax Humanize Accuracy
            float stream_left = (float)((-time_off - 3.0 * rate) / (1000.0 * rate));
            const float min_stream_dur = (dist_pf > 30.0f) ? ImClamp(dist_pf / 2800.0f, 0.028f, 0.10f) : 0.028f;
            const float eff_stream_min = (stream_left >= 0.028f) ? ImMin(min_stream_dur, stream_left) : 0.028f;
            move_duration = ImClamp(stream_left, eff_stream_min, 0.18f);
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
            const LazerMimicStyle eff = get_lazer_effective_style();
            const float fitts_id = log2f(1.0f + dist_pf / 32.0f);
            const float base_fitts = eff.is_mouse ? (0.048f + 0.035f * fitts_id) : (eff.is_hover ? (0.044f + 0.032f * fitts_id) : (0.050f + 0.036f * fitts_id));
            // Keep real-time movement law identical across DT (1.5x), NoMod (1.0x), and HT (0.75x)
            const float ballistic = ImClamp(base_fitts * get_lazer_pace_scale() * eff.pace_mul * (0.93f + 0.14f * next_rand()), 0.045f, 0.26f);
            const double margin_ms = 8.0 * rate;
            const float min_human_dur = (dist_pf > 24.0f) ? ImClamp(dist_pf / 2450.0f, 0.048f, 0.24f) : 0.032f;
            float time_left = (float)((-time_off - margin_ms) / (1000.0 * rate));
            if (time_left < 0.028f) time_left = 0.028f;
            // On tight DT jumps, allow move_duration to finish on time instead of forcing min_human_dur > time_left
            const float eff_min_dur = ImMin(min_human_dur, time_left);

            // Minimum-jerk continuous fill (~94% of real remaining time) keeps smooth non-stopping flow at every tempo
            const float continuous_dur = (time_left > 0.03f) ? (time_left * 0.94f) : time_left;
            const float desired = is_spinner_approach
                ? ImClamp(time_left * 0.92f, 0.14f, 1.05f)
                : ImMax(continuous_dur, ballistic);
            move_duration = (desired < time_left) ? desired : time_left;
            move_duration = ImClamp(move_duration, eff_min_dur, 1.35f);
            if (is_spinner_approach && move_duration < 0.08f && dist > 16.0f * scale)
                move_duration = ImClamp(dist / (900.0f * scale), 0.06f, 0.16f);
            move_elapsed = 0.0f;

            // Preserve incoming velocity momentum smoothly across all tempos (C1 continuity like DT)
            if (has_cur_vel && move_duration > 0.03f && dist > 6.0f)
            {
                const float ux = dx / dist;
                const float uy = dy / dist;
                const float nx = -uy;
                const float ny = ux;
                float ex = cur_vx * move_duration * 0.60f;
                float ey = cur_vy * move_duration * 0.60f;
                // Cap incoming velocity handle so long slow/medium moves after spinner/slider never whip
                const float max_ex = ImMin(dist * 0.45f, 160.0f * ImMax(scale, 0.2f));
                const float ex_len = sqrtf(ex * ex + ey * ey);
                if (ex_len > max_ex && ex_len > 1.0e-4f)
                {
                    ex *= max_ex / ex_len;
                    ey *= max_ex / ex_len;
                }
                const float par = ImClamp(ex * ux + ey * uy, -dist * 0.25f, dist * 0.72f);
                const float lat_c = ImClamp(ex * nx + ey * ny, -dist * 0.24f, dist * 0.24f);
                ex = ux * par + nx * lat_c;
                ey = uy * par + ny * lat_c;
                path_m0x = 0.56f * dx + 0.44f * ex;
                path_m0y = 0.56f * dy + 0.44f * ey;
            }
            else
            {
                path_m0x = dx;
                path_m0y = dy;
            }
            path_m1x = dx * (lazer_in_motion ? 0.86f : 0.78f);
            path_m1y = dy * (lazer_in_motion ? 0.86f : 0.78f);

            if (dist > 4.0f)
            {
                const float ux = dx / dist;
                const float uy = dy / dist;
                const float nx = -uy;
                const float ny = ux;

                if (eff.arc_strength > 0.001f)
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
                        const float organic_var = (next_rand() - 0.5f) * (is_arm ? 0.018f : 0.028f);
                        const float pivot_mul = (is_arm ? 0.72f : 1.08f) * (eff.is_mouse ? 0.72f : 1.0f);
                        const float max_bow = safe_init.safe_bow_ratio;
                        const float bow_ratio = ImClamp((geom_bow * pivot_mul + organic_var) * (max_bow / 0.082f), -max_bow, max_bow);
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

                const float ov_cfg = safe_init.safe_overshoot_gain;
                // Scale overshoot by actual real cursor speed (pf/s) so DT and NoMod behave identically at the same speed
                const float cur_spd_pf = (move_duration > 0.02f) ? (dist_pf / move_duration) : 0.0f;
                const float fast_flick_scale = ImClamp((cur_spd_pf - 700.0f) / 720.0f, 0.0f, 1.0f);
                if (!is_spinner_approach && ov_cfg > 0.01f && fast_flick_scale > 0.05f && dist_pf > 88.0f)
                {
                    const float dist_w = ImClamp((dist_pf - 88.0f) / 210.0f, 0.0f, 1.0f);
                    const float ov_mag = ImMin(dist * (0.018f + 0.036f * ov_cfg) * dist_w * fast_flick_scale * (0.75f + 0.50f * next_rand()), safe_init.safe_overshoot_max);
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
        if (lazer_settled_sec > 0.26f)
            lazer_stream_active = false;
        const float safe_max_spd = 3600.0f * ImMax(scale, 0.2f);
        lazer_motion.step_settle(target_x, target_y, 20.0f, dt, safe_max_spd);
        cur_vx = lazer_motion.vel_x;
        cur_vy = lazer_motion.vel_y;
        has_cur_vel = (cur_vx * cur_vx + cur_vy * cur_vy) > 4.0f;

        float hx = 0.0f, hy = 0.0f;
        step_lazer_tremor(dt, scale, 0.85f, hx, hy);
        clamp_lazer_total_offset_px(off_x, off_y, hx, hy);
        move_client_mouse(lazer_motion.pos_x + hx, lazer_motion.pos_y + hy);
        cur_x = lazer_motion.pos_x;
        cur_y = lazer_motion.pos_y;
    }
}

#include "legacy/features/aimbot.h"
#include "legacy/hitobject.h"
#include "features/idle_bot.h"
#include "features/replay_motion.h"
#include "features/spinner_orbit.h"
#include "features/cursor_motion.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

float elapsed_lerp = 0;
static Vector2<float> start_pos(.0f, .0f);
static Vector2<float> tangent_m0(.0f, .0f);
static Vector2<float> tangent_m1(.0f, .0f);
static Vector2<float> prev_exit_tangent(.0f, .0f);
static bool has_prev_tangent = false;
static bool path_started_in_motion = false;
static bool cur_close_flow = false;
static bool cur_stream_sync = false;
static bool prev_stream_active = false;
static bool stream_ribbon_active = false;
static Vector2<float> stream_entry_err_screen(.0f, .0f);
static double last_ribbon_frame_time = -1.0;
static int32_t stream_t0_ms = 0;
static int32_t stream_t1_ms = 0;
static bool has_stream_knot_pos = false;
static Vector2<float> prev_stream_knot_screen(.0f, .0f);
static Vector2<float> prev_exit_vel_screen(.0f, .0f);
static float settled_wait_time = 0.0f;
static Vector2<float> target_offset(.0f, .0f);
static double last_lerp_frame_time = -1.0;
static Vector2<float> prev_base_target(-1e6f, -1e6f);
static float active_move_duration = 0.15f;
static bool path_initialized = false;
static bool was_idling = false;
static CursorMotionEngine legacy_motion;
static CursorPhase legacy_phase = CursorPhase::Intro;

static Vector2<float> last_aim_screen_pos(.0f, .0f);

struct LegacyMimicStyle
{
    float arc_strength = 0.25f;
    float overshoot_pct = 60.0f;
    float pace_mul = 1.0f;
    float tremor_mul = 1.0f;
    bool is_mouse = false;
    bool is_hover = false;
};

static inline LegacyMimicStyle get_legacy_effective_style()
{
    LegacyMimicStyle st;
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
    st.arc_strength = st.arc_strength * (1.0f - b) + ImClamp(prof.avg_arc_ratio, 0.03f, 0.60f) * b;
    st.overshoot_pct = st.overshoot_pct * (1.0f - b) + ImClamp(prof.avg_overshoot_ratio * 100.0f, 0.0f, 100.0f) * b;
    const float target_pace = ImClamp(520.0f / (prof.cruise_speed_pf > 180.0f ? prof.cruise_speed_pf : 180.0f), 0.72f, 1.38f);
    st.pace_mul = 1.0f * (1.0f - b) + target_pace * b;
    const float target_trem = ImClamp(prof.micro_shake_rms_pf / 0.30f, 0.50f, 1.90f);
    st.tremor_mul = 1.0f * (1.0f - b) + target_trem * b;
    if (b >= 0.50f)
    {
        st.is_mouse = (prof.suggested_device != 0);
        st.is_hover = (!st.is_mouse && prof.suggested_grip != 0);
    }
    return st;
}
static bool has_last_aim_pos = false;
static double last_aim_update_time = -1.0;

static bool slider_initialized = false;
static Vector2<float> slider_prev_screen(.0f, .0f);
static Vector2<float> slider_cur_pf(.0f, .0f);
static Vector2<float> slider_vel_pf(.0f, .0f);
static Vector2<float> slider_prev_ball_pf(.0f, .0f);
static Vector2<float> slider_ball_vel_pf(.0f, .0f);

static Vector2<float> cur_overshoot_screen(.0f, .0f);
static Vector2<float> cur_bounce_next_screen(.0f, .0f);
static float cur_note_lead_jitter_s = 0.0f;
static float slider_wobble_phase = 0.0f;
static Vector2<float> mouse_drift_pf(.0f, .0f);
static Vector2<float> tremor_slow_pf(.0f, .0f);
static Vector2<float> tremor_drive_pf(.0f, .0f);
static Vector2<float> tremor_fast_pf(.0f, .0f);

static bool spinner_initialized = false;
static bool spinner_approach_ready = false;
static Vector2<float> spinner_approach_pf(256.0f, 192.0f);
static float spinner_elapsed = 0.0f;
static float spinner_angle = 0.0f;
static float spinner_aspect_base = 0.82f;
static float spinner_tilt_base = -0.45f;
static float spinner_fast_axis = -0.45f;
static float spinner_ramp_dur = 0.30f;
static float spinner_rad_drift = 0.0f;
static float spinner_rpm_drift = 0.0f;
static float spinner_tilt_drift = 0.0f;
static float spinner_shape_p1 = 0.0f;
static float spinner_shape_p2 = 0.0f;
static Vector2<float> spinner_center_bias_pf(.0f, .0f);
static Vector2<float> spinner_center_drift_pf(.0f, .0f);
static Vector2<float> spinner_entry_screen(.0f, .0f);
static float spinner_entry_dur = 0.24f;
static float spinner_entry_r_pf = 0.0f;
static float spinner_cur_r_pf = 0.0f;
static float spinner_entry_omega = 0.0f;
static Vector2<float> spinner_cur_pf(.0f, .0f);
static Vector2<float> spinner_vel_pf(.0f, .0f);
static Vector2<float> spinner_err_pf(.0f, .0f);
static Vector2<float> spinner_verr_pf(.0f, .0f);
static bool spinner_err_init = false;
static SpinnerOrbitState spinner_orbit;
static float cur_path_skew = 0.0f;

static inline float get_wander_speed()
{
    float s = cfg_aimbot_wander_speed;
    if (s < 120.0f) s = 120.0f;
    if (s > 1200.0f) s = 1200.0f;
    return s;
}

static IdleBotEngine legacy_idle_bot;
static Vector2<float> idle_pos_pf(256.0f, 192.0f);
static Vector2<float> idle_vel_pf(.0f, .0f);
static double last_idle_step_time = -1.0;
static bool wander_initialized = false;

static int32_t last_aim_audio_time = INT32_MIN;
static bool has_idle_anchor = false;
static Vector2<float> idle_anchor_pos(.0f, .0f);
static Vector2<float> short_pause_vel(.0f, .0f);
static float idle_anchor_elapsed = 0.0f;
static uint32_t aim_rng_state = 0x9E3779B9u;

static inline float next_rand_unit()
{
    uint32_t x = aim_rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    aim_rng_state = x;
    return (float)(x & 0x00FFFFFFu) / (float)0x01000000u;
}

static inline float next_rand_normal()
{
    // Unit-variance bell-shaped sample in [-3, 3] via 3-uniform sum
    return (next_rand_unit() + next_rand_unit() + next_rand_unit() - 1.5f) * 2.0f;
}

static inline float get_safe_hit_radius_pf()
{
    return (current_beatmap.hit_object_radius > 5.0f) ? current_beatmap.hit_object_radius : 32.0f;
}

static void reset_pen_tremor()
{
    tremor_slow_pf = Vector2<float>(.0f, .0f);
    tremor_drive_pf = Vector2<float>(.0f, .0f);
    tremor_fast_pf = Vector2<float>(.0f, .0f);
}

// Nerve micro-shake scale when Hovering near the end of a beatmap (>= 72% progress)
static inline float get_legacy_nerve_scale()
{
    if (cfg_aimbot_device != 0 || cfg_aimbot_pen_grip == 0 || !current_beatmap.ready || current_beatmap.hit_objects.size() < 10)
        return 1.0f;
    const float prog = (float)current_beatmap.hit_object_idx / (float)current_beatmap.hit_objects.size();
    if (prog <= 0.72f)
        return 1.0f;
    return 1.0f + ImClamp((prog - 0.72f) / 0.28f, 0.0f, 1.0f) * 0.42f;
}

// 2-layer Ornstein-Uhlenbeck filtered hand tremor (unconditionally stable, Tablet Hover/Drag vs Mouse tuned)
static Vector2<float> step_pen_tremor_pf(float dt, float amp_scale)
{
    if (dt <= 0.0f)
        dt = 0.016f;
    if (dt > 0.05f)
        dt = 0.05f;

    const LegacyMimicStyle eff_tr = get_legacy_effective_style();
    const bool is_mouse = eff_tr.is_mouse;
    const bool is_hover = eff_tr.is_hover;
    const float eff_amp = amp_scale * eff_tr.tremor_mul;
    const float nerve = get_legacy_nerve_scale();
    const float slow_theta = is_mouse ? 6.0f : (is_hover ? 3.2f : 4.8f);
    const float slow_sigma = is_mouse ? 0.22f : (is_hover ? (1.05f * nerve) : 0.32f);
    const float drive_theta = is_mouse ? 24.0f : (is_hover ? 26.0f : 32.0f);
    const float fast_theta = is_mouse ? 16.0f : (is_hover ? 18.0f : 22.0f);
    const float fast_sigma = is_mouse ? 0.24f : (is_hover ? (1.55f * nerve) : 0.36f);

    const float e_slow = std::exp(-slow_theta * dt);
    const float s_slow = slow_sigma * std::sqrt((std::max)(0.0f, 1.0f - e_slow * e_slow));
    tremor_slow_pf.x = tremor_slow_pf.x * e_slow + next_rand_normal() * s_slow;
    tremor_slow_pf.y = tremor_slow_pf.y * e_slow + next_rand_normal() * s_slow;

    const float e_drive = std::exp(-drive_theta * dt);
    const float s_drive = fast_sigma * std::sqrt((std::max)(0.0f, 1.0f - e_drive * e_drive));
    tremor_drive_pf.x = tremor_drive_pf.x * e_drive + next_rand_normal() * s_drive;
    tremor_drive_pf.y = tremor_drive_pf.y * e_drive + next_rand_normal() * s_drive;

    const float e_fast = std::exp(-fast_theta * dt);
    tremor_fast_pf.x = tremor_fast_pf.x * e_fast + tremor_drive_pf.x * (1.0f - e_fast);
    tremor_fast_pf.y = tremor_fast_pf.y * e_fast + tremor_drive_pf.y * (1.0f - e_fast);

    Vector2<float> out((tremor_slow_pf.x + tremor_fast_pf.x) * eff_amp,
                       (tremor_slow_pf.y + tremor_fast_pf.y) * eff_amp);
    const float max_pf = (is_mouse ? 0.65f : (is_hover ? (2.6f * nerve) : 0.90f)) * ((eff_amp > 0.05f) ? eff_amp : 0.05f);
    const float len_sq = out.x * out.x + out.y * out.y;
    if (len_sq > max_pf * max_pf && len_sq > 1.0e-6f)
    {
        const float sc = max_pf / std::sqrt(len_sq);
        out.x *= sc;
        out.y *= sc;
    }
    return out;
}

static inline Vector2<float> pf_delta_to_screen(const Vector2<float> &delta_pf)
{
    const float r = (playfield_ratio > 0.1f) ? playfield_ratio : 1.0f;
    return Vector2<float>(delta_pf.x * r, delta_pf.y * r);
}

static inline void move_aim_cursor(float x, float y)
{
    last_aim_screen_pos.x = x;
    last_aim_screen_pos.y = y;
    has_last_aim_pos = true;
    move_mouse_to(x, y);
}

bool aimbot_get_last_screen_pos(Vector2<float> &out_pos)
{
    if (!has_last_aim_pos)
        return false;
    out_pos = last_aim_screen_pos;
    return true;
}

static inline float get_playback_rate()
{
    return get_beatmap_playback_rate();
}

static inline float smoothstep_unit(float t)
{
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

static inline float smootherstep(float t)
{
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

static inline float wrap_2pi(float a)
{
    constexpr float TWO_PI = 6.28318530f;
    a = std::fmod(a, TWO_PI);
    if (a < 0.0f) a += TWO_PI;
    return a;
}

// Asymmetric Fitts's-Law ballistic flick tuned for Pen Tablet (Hover/Drag) vs Mouse
static inline float tablet_flick_ease(float t, bool keep_motion, float move_dur_s = 0.15f)
{
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    const LegacyMimicStyle eff_tr = get_legacy_effective_style();
    const bool is_mouse = eff_tr.is_mouse;
    const bool is_hover = eff_tr.is_hover;
    // Softer exponent on ultra-short DT jumps (<= 0.11s) prevents 40%+ frame-1 front-loading at 60 FPS
    const float base_p = is_mouse ? 1.22f : (is_hover ? 1.34f : 1.26f);
    const float dt_soft = ImClamp((0.12f - move_dur_s) / 0.07f, 0.0f, 1.0f);
    const float p = base_p + (1.08f - base_p) * dt_soft;
    const float u = 1.0f - std::pow(1.0f - t, p);
    float s = smoothstep_unit(u);
    if (!is_mouse && !is_hover && u > 0.55f)
    {
        // Surface friction gives Drag sharper braking before stopping
        const float b = (u - 0.55f) / 0.45f;
        s = ImClamp(s + (1.0f - s) * 0.11f * b * (1.0f - b), 0.0f, 1.0f);
    }
    else if (is_mouse && !keep_motion && t > 0.58f && t < 0.96f)
    {
        // Subtle late deceleration + micro-correction plateau typical of mouse aiming
        const float m = (t - 0.58f) / 0.38f;
        s = ImClamp(s - 0.025f * sinf(m * 6.2831853f), 0.0f, 1.0f);
    }
    if (keep_motion)
        return (is_mouse ? 0.80f : 0.72f) * s + (is_mouse ? 0.20f : 0.28f) * u;
    return s;
}

// Snap & Bounce overshoot envelope peaking around raw_t = 0.74 and settling cleanly to 0 at raw_t = 1.0
static inline float overshoot_lobe(float raw_t)
{
    if (raw_t <= 0.40f || raw_t >= 1.0f)
        return 0.0f;
    const float u = (raw_t - 0.40f) / 0.60f;
    const float om = 1.0f - u;
    return 28.935185f * u * u * u * om * om;
}

// Secondary bounce deflection skewed toward the next object on the recovery tail (sharpens bounce corner)
static inline float bounce_next_lobe(float raw_t)
{
    if (raw_t <= 0.64f || raw_t >= 1.0f)
        return 0.0f;
    const float u = (raw_t - 0.64f) / 0.36f;
    return sinf(u * 3.14159265f) * (1.0f - 0.35f * u);
}

// Unified continuous-flow easing: keeps DT's smooth velocity-carrying feel when in motion,
// while easing smoothly out of rest on slow/medium starts from idle/pause.
static inline float tablet_adaptive_ease(float raw_t, bool keep_motion, float move_dur_s)
{
    if (!keep_motion && move_dur_s > 0.16f)
    {
        const float start_blend = ImClamp((move_dur_s - 0.16f) / 0.28f, 0.0f, 1.0f);
        const float s0 = smootherstep(raw_t);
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

// Map Cursor Delay slider (0.01..5.0) to a tablet pacing multiplier
static inline float get_tablet_pace_scale()
{
    const float d = ImClamp(cfg_fraction_modifier, 0.01f, 5.0f);
    if (d <= 0.50f)
        return 0.56f + 0.44f * (d / 0.50f);
    return 1.0f + 0.35f * (1.0f - std::exp(-(d - 0.50f) * 0.65f));
}

// Desired smooth approach lead window (in real seconds) controlled by Cursor Delay (always clamped to AR visibility)
static inline float get_desired_approach_lead_sec()
{
    const float d = ImClamp(cfg_fraction_modifier, 0.01f, 5.0f);
    return 0.28f + 0.58f * (1.0f - std::exp(-d * 0.58f));
}

// How much of the available approach time to fill with a continuous smooth glide on relaxed/slow maps
static inline float get_smooth_glide_fill_ratio()
{
    const float d = ImClamp(cfg_fraction_modifier, 0.01f, 5.0f);
    if (d <= 0.35f)
        return 0.0f;
    return 0.88f * (1.0f - std::exp(-(d - 0.35f) * 0.72f));
}

// Official osu! beatmap preempt duration (in beatmap audio ms) for the active Approach Rate
static inline float get_effective_preempt_ms()
{
    const float eff_ar = ImClamp(
        (ar_setting.enabled && ar_setting.found) ? ar_setting.calculated_value : current_beatmap.approach_rate,
        0.0f, 11.0f);
    return (eff_ar <= 5.0f)
        ? (1200.0f + 600.0f * (5.0f - eff_ar) / 5.0f)
        : (1200.0f - 750.0f * (eff_ar - 5.0f) / 5.0f);
}

// Maximum audio-ms before start_time when a human player can visibly see & react to the hitobject
static inline float get_visible_lead_ms(float rate)
{
    const float preempt_ms = get_effective_preempt_ms();
    // Circle is at 0% opacity at preempt_ms; wait for fade-in legibility + human visual reaction (~155 ms real)
    const float reaction_audio_ms = ImClamp(155.0f * rate, 95.0f, preempt_ms * 0.36f);
    float visible_ms = preempt_ms - reaction_audio_ms;
    // Guarantee enough room to finish a crisp flick on extreme AR (e.g. AR 10.5-11) while still strictly < preempt_ms
    const float min_safe_visible_ms = (std::min)(preempt_ms * 0.84f, 175.0f * rate);
    if (visible_ms < min_safe_visible_ms)
        visible_ms = min_safe_visible_ms;
    return visible_ms;
}

static inline float estimate_ballistic_duration_sec(float travel_pf_dist, float radius_pf, float rate)
{
    const bool is_hover = (cfg_aimbot_pen_grip != 0);
    const float fitts_id = std::log2(1.0f + travel_pf_dist / radius_pf);
    const float pace_scale = get_tablet_pace_scale();
    const float dt_adapt = 1.0f + (rate - 1.0f) * 0.65f;
    const float base_fitts = is_hover ? (0.044f + 0.032f * fitts_id) : (0.050f + 0.036f * fitts_id);
    return ImClamp((base_fitts * pace_scale) / ((dt_adapt > 0.4f) ? dt_adapt : 0.4f), 0.045f, 0.245f);
}

static inline void clamp_tangent_length(Vector2<float> &tangent, float max_length)
{
    const float length_sq = tangent.x * tangent.x + tangent.y * tangent.y;
    if (length_sq <= max_length * max_length || length_sq <= 1.0e-6f)
        return;

    const float scale = max_length / std::sqrt(length_sq);
    tangent.x *= scale;
    tangent.y *= scale;
}

static inline bool is_stream_pair(const Circle &a, const Circle &b, float rate)
{
    if (b.type == HitObjectType::Spinner)
        return false;
    const int32_t gap_ms = b.start_time - a.end_time;
    if (gap_ms < 0 || gap_ms > (int32_t)(185.0f * rate))
        return false;
    const float dx = b.position.x - a.position.x;
    const float dy = b.position.y - a.position.y;
    const float dist_pf = std::sqrt(dx * dx + dy * dy);
    return (dist_pf < 135.0f || gap_ms <= (int32_t)(145.0f * rate));
}

static Vector2<float> compute_stream_tangent_vel(const Vector2<float> &p_prev, int32_t dt_prev_ms,
                                                 const Vector2<float> &p_cur, int32_t dt_next_ms,
                                                 const Vector2<float> &p_next, float tension_scale)
{
    const float dt0 = (float)((dt_prev_ms > 16) ? dt_prev_ms : 16);
    const float dt1 = (float)((dt_next_ms > 16) ? dt_next_ms : 16);
    const Vector2<float> v_in = (p_cur - p_prev) / dt0;
    const Vector2<float> v_out = (p_next - p_cur) / dt1;

    float corner_atten = 1.0f;
    const float lin = std::sqrt(v_in.x * v_in.x + v_in.y * v_in.y);
    const float lout = std::sqrt(v_out.x * v_out.x + v_out.y * v_out.y);
    if (lin > 1.0e-4f && lout > 1.0e-4f)
    {
        const float dot = (v_in.x * v_out.x + v_in.y * v_out.y) / (lin * lout);
        if (dot < -0.25f)
            corner_atten = 0.62f + 0.38f * ImClamp((dot + 1.0f) / 0.75f, 0.0f, 1.0f);
    }

    Vector2<float> v = ((v_in * dt1 + v_out * dt0) / (dt0 + dt1)) * (tension_scale * corner_atten);
    const float chord_ref = (std::max)(lin, lout) * 1.18f;
    clamp_tangent_length(v, (chord_ref > 0.05f) ? chord_ref : 0.05f);
    return v;
}

static Vector2<float> eval_stream_offset_pf(int32_t start_time_ms, float radius_pf)
{
    const float max_off = (std::min)(cfg_aimbot_random_offset * 0.45f, radius_pf * 0.45f);
    if (max_off <= 0.05f)
        return Vector2<float>(.0f, .0f);
    const float ts = (float)start_time_ms * 0.001f;
    return Vector2<float>(
        max_off * 0.55f * (0.65f * sinf(ts * 2.6f) + 0.35f * cosf(ts * 4.2f + 0.7f)),
        max_off * 0.55f * (0.65f * cosf(ts * 2.2f + 0.9f) + 0.35f * sinf(ts * 3.7f)));
}

static Vector2<float> eval_stream_knot_screen(const Circle &c, float radius_pf)
{
    const Vector2<float> off = eval_stream_offset_pf(c.start_time, radius_pf);
    return playfield_to_screen(Vector2<float>(c.position.x + off.x, c.position.y + off.y));
}

// Continuous audio-time C1 Catmull-Rom stream ribbon: avoids 1-frame pauses/catch-up jumps across stream circles
static bool try_update_stream_ribbon(const Vector2<float> &cursor_pos, int32_t audio_time, float rate)
{
    const size_t idx = current_beatmap.hit_object_idx;
    const size_t total = current_beatmap.hit_objects.size();
    if (!current_beatmap.ready || idx >= total || current_beatmap.hit_objects[idx].type != HitObjectType::Circle)
        return false;

    const float phase_ms = (cfg_relax_lock ? ImClamp(cfg_relax_timing_offset * 0.60f, -14.0f, 14.0f) : 0.0f) * rate;
    const float eff_t = (float)audio_time - phase_ms;

    size_t k = total;
    if (eff_t >= (float)current_beatmap.hit_objects[idx].start_time &&
        (idx + 1) < total &&
        current_beatmap.hit_objects[idx + 1].type == HitObjectType::Circle &&
        is_stream_pair(current_beatmap.hit_objects[idx], current_beatmap.hit_objects[idx + 1], rate))
    {
        k = idx;
    }
    else if (idx > 0 &&
             current_beatmap.hit_objects[idx - 1].type == HitObjectType::Circle &&
             is_stream_pair(current_beatmap.hit_objects[idx - 1], current_beatmap.hit_objects[idx], rate) &&
             eff_t >= (float)current_beatmap.hit_objects[idx - 1].end_time)
    {
        k = idx - 1;
    }

    if (k >= total || (k + 1) >= total)
        return false;

    const Circle &p0 = current_beatmap.hit_objects[k];
    const Circle &p1 = current_beatmap.hit_objects[k + 1];
    const float t0 = (float)p0.end_time;
    const float t1 = (float)p1.start_time;
    const float span_ms = t1 - t0;
    if (span_ms < 14.0f * rate)
        return false;

    const float radius_pf = get_safe_hit_radius_pf();
    const LegacyMimicStyle eff_tr = get_legacy_effective_style();
    const bool is_mouse = eff_tr.is_mouse;
    const bool is_hover = eff_tr.is_hover;
    const float tension = is_mouse ? 0.82f : (is_hover ? 1.04f : 0.90f);

    const Vector2<float> s0 = eval_stream_knot_screen(p0, radius_pf);
    const Vector2<float> s1 = eval_stream_knot_screen(p1, radius_pf);

    Vector2<float> m0 = (s1 - s0) * tension;
    if (k > 0 && current_beatmap.hit_objects[k - 1].type == HitObjectType::Circle &&
        is_stream_pair(current_beatmap.hit_objects[k - 1], p0, rate))
    {
        const Circle &pm1 = current_beatmap.hit_objects[k - 1];
        const Vector2<float> sm1 = eval_stream_knot_screen(pm1, radius_pf);
        const Vector2<float> v0 = compute_stream_tangent_vel(sm1, p0.start_time - pm1.end_time, s0, (int32_t)span_ms, s1, tension);
        m0 = v0 * span_ms;
    }
    else if (has_prev_tangent)
    {
        const float seg_sec = (span_ms / 1000.0f) / rate;
        Vector2<float> carry = prev_exit_vel_screen * seg_sec;
        const float chord_len = std::sqrt((s1.x - s0.x) * (s1.x - s0.x) + (s1.y - s0.y) * (s1.y - s0.y));
        clamp_tangent_length(carry, (std::max)(chord_len * 1.15f, 12.0f));
        m0 = carry * 0.55f + (s1 - s0) * (0.45f * tension);
    }

    Vector2<float> m1 = (s1 - s0) * (is_mouse ? 0.72f : 0.80f);
    if ((k + 2) < total && current_beatmap.hit_objects[k + 2].type == HitObjectType::Circle &&
        is_stream_pair(p1, current_beatmap.hit_objects[k + 2], rate))
    {
        const Circle &p2 = current_beatmap.hit_objects[k + 2];
        const Vector2<float> s2 = eval_stream_knot_screen(p2, radius_pf);
        const Vector2<float> v1 = compute_stream_tangent_vel(s0, (int32_t)span_ms, s1, p2.start_time - p1.end_time, s2, tension);
        m1 = v1 * span_ms;
    }

    const float u = ImClamp((eff_t - t0) / span_ms, 0.0f, 1.0f);
    const float u2 = u * u;
    const float u3 = u2 * u;
    const float h00 = 2.0f * u3 - 3.0f * u2 + 1.0f;
    const float h10 = u3 - 2.0f * u2 + u;
    const float h01 = -2.0f * u3 + 3.0f * u2;
    const float h11 = u3 - u2;
    const Vector2<float> pos = s0 * h00 + m0 * h10 + s1 * h01 + m1 * h11;

    float dt = ImGui::GetIO().DeltaTime;
    if (dt < 0.0f || dt > 0.1f) dt = 0.016f;
    const double frame_now = ImGui::GetTime();
    const float frame_dt = (last_ribbon_frame_time != frame_now) ? dt : 0.0f;
    last_ribbon_frame_time = frame_now;

    if (!stream_ribbon_active)
    {
        stream_entry_err_screen = cursor_pos - pos;
        stream_ribbon_active = true;
    }
    else if (frame_dt > 0.0f)
    {
        stream_entry_err_screen = stream_entry_err_screen * std::exp(-22.0f * frame_dt);
    }

    Vector2<float> trem_pf = step_pen_tremor_pf(frame_dt, 0.22f);
    const Vector2<float> cur_off = eval_stream_offset_pf(p1.start_time, radius_pf);
    const float max_total_pf = radius_pf * 0.84f;
    const float tot_x = cur_off.x + trem_pf.x;
    const float tot_y = cur_off.y + trem_pf.y;
    const float tot_len = std::sqrt(tot_x * tot_x + tot_y * tot_y);
    if (tot_len > max_total_pf && tot_len > 1e-4f)
    {
        const float sc = max_total_pf / tot_len;
        trem_pf.x = tot_x * sc - cur_off.x;
        trem_pf.y = tot_y * sc - cur_off.y;
    }
    const Vector2<float> trem_scr = pf_delta_to_screen(trem_pf);

    const float dh00 = 6.0f * u2 - 6.0f * u;
    const float dh10 = 3.0f * u2 - 4.0f * u + 1.0f;
    const float dh01 = -6.0f * u2 + 6.0f * u;
    const float dh11 = 3.0f * u2 - 2.0f * u;
    const Vector2<float> vel_u = s0 * dh00 + m0 * dh10 + s1 * dh01 + m1 * dh11;
    const float seg_dur_sec = (std::max)((span_ms / 1000.0f) / rate, 0.016f);

    prev_exit_vel_screen = vel_u / seg_dur_sec;
    prev_exit_tangent = vel_u;
    has_prev_tangent = true;
    prev_stream_active = true;
    has_stream_knot_pos = true;
    prev_stream_knot_screen = s1;
    target_offset = cur_off;
    prev_base_target = p1.position;
    settled_wait_time = 0.0f;
    legacy_motion.sync_with_vel(pos.x + stream_entry_err_screen.x, pos.y + stream_entry_err_screen.y,
                                prev_exit_vel_screen.x, prev_exit_vel_screen.y);
    legacy_motion.phase = CursorPhase::Active;

    move_aim_cursor(pos.x + stream_entry_err_screen.x + trem_scr.x,
                    pos.y + stream_entry_err_screen.y + trem_scr.y);
    return true;
}

static void init_path(const Vector2<float> &cursor_pos, const Vector2<float> &base_target_playfield, int32_t time_left_ms, bool use_arc, int32_t audio_time, bool is_spinner_target = false)
{
    start_pos = cursor_pos;
    tangent_m0 = Vector2<float>(.0f, .0f);
    tangent_m1 = Vector2<float>(.0f, .0f);
    cur_overshoot_screen = Vector2<float>(.0f, .0f);
    cur_bounce_next_screen = Vector2<float>(.0f, .0f);
    cur_stream_sync = false;
    settled_wait_time = 0.0f;
    cur_path_skew = (next_rand_unit() - 0.5f) * 0.20f;

    const float rate = get_playback_rate();
    const LegacyMimicStyle eff_tr = get_legacy_effective_style();
    const bool is_mouse = eff_tr.is_mouse;
    const bool is_hover = eff_tr.is_hover;
    const float radius_pf = get_safe_hit_radius_pf();
    const float ratio_pf = (playfield_ratio > 0.1f) ? playfield_ratio : 1.0f;
    const CursorMotionParams safe_p = sanitize_cursor_params(
        eff_tr.arc_strength, eff_tr.overshoot_pct, cfg_aimbot_random_offset,
        radius_pf, (cfg_aimbot_pivot_style != 0), is_mouse, is_hover, 1.0f);
    const float safe_offset_pf = safe_p.safe_offset_max;
    const size_t idx = current_beatmap.hit_object_idx;
    const bool has_cur = current_beatmap.ready && idx < current_beatmap.hit_objects.size();

    float pf_dx = base_target_playfield.x - prev_base_target.x;
    float pf_dy = base_target_playfield.y - prev_base_target.y;
    float pf_dist = std::sqrt(pf_dx * pf_dx + pf_dy * pf_dy);
    bool is_stack = (prev_base_target.x > -1e5f) && (pf_dist < 12.0f);
    prev_base_target = base_target_playfield;

    bool prev_tight = false;
    bool next_tight = false;
    int32_t next_gap_ms = 10000;
    if (use_arc && !is_spinner_target && has_cur)
    {
        const Circle &cur_c = current_beatmap.hit_objects[idx];
        if (idx > 0)
            prev_tight = is_stream_pair(current_beatmap.hit_objects[idx - 1], cur_c, rate);
        if (idx + 1 < current_beatmap.hit_objects.size())
        {
            const Circle &next_c = current_beatmap.hit_objects[idx + 1];
            next_gap_ms = next_c.start_time - cur_c.end_time;
            next_tight = is_stream_pair(cur_c, next_c, rate);
        }
    }
    cur_close_flow = (prev_tight || next_tight);

    Vector2<float> start_pf_raw = screen_to_playfield(start_pos);
    const float in_dx_pf = base_target_playfield.x - start_pf_raw.x;
    const float in_dy_pf = base_target_playfield.y - start_pf_raw.y;
    const float in_dist_pf = std::sqrt(in_dx_pf * in_dx_pf + in_dy_pf * in_dy_pf);

    const float clamped_cfg_offset = (cfg_aimbot_random_offset < safe_offset_pf) ? cfg_aimbot_random_offset : safe_offset_pf;
    if (clamped_cfg_offset > 0.0f)
    {
        if (is_stack)
        {
            float max_off = clamped_cfg_offset;
            float len = std::sqrt(target_offset.x * target_offset.x + target_offset.y * target_offset.y);
            if (len > max_off && len > 1e-4f)
            {
                target_offset.x *= (max_off / len);
                target_offset.y *= (max_off / len);
            }
        }
        else if (cur_close_flow)
        {
            // Match continuous stream ribbon offset so stream entry merges seamlessly with zero snap
            target_offset = has_cur ? eval_stream_offset_pf(current_beatmap.hit_objects[idx].start_time, radius_pf) : Vector2<float>(.0f, .0f);
        }
        else
        {
            constexpr float TWO_PI = 6.2831853f;
            float max_off = use_arc ? clamped_cfg_offset : (clamped_cfg_offset * 0.5f);
            float rx = 0.0f, ry = 0.0f;
            if (use_arc && in_dist_pf > 45.0f)
            {
                // Directional Edge Hits: tap closer to the near incoming rim (and biased slightly toward next note) to save distance & time
                const float in_ux = in_dx_pf / in_dist_pf;
                const float in_uy = in_dy_pf / in_dist_pf;
                const float jump_w = ImClamp((in_dist_pf - 45.0f) / 140.0f, 0.0f, 1.0f);
                const float edge_bias = (0.48f + 0.34f * next_rand_unit()) * jump_w;
                float bx = -in_ux * edge_bias * max_off;
                float by = -in_uy * edge_bias * max_off;
                if (has_cur && (idx + 1) < current_beatmap.hit_objects.size())
                {
                    const Circle &next_c = current_beatmap.hit_objects[idx + 1];
                    const float ndx = next_c.position.x - base_target_playfield.x;
                    const float ndy = next_c.position.y - base_target_playfield.y;
                    const float ndist = std::sqrt(ndx * ndx + ndy * ndy);
                    if (ndist > 12.0f)
                    {
                        bx += (ndx / ndist) * (0.24f * max_off * jump_w);
                        by += (ndy / ndist) * (0.24f * max_off * jump_w);
                    }
                }
                const float jitter_a = next_rand_unit() * TWO_PI;
                const float jitter_r = (0.15f + 0.45f * next_rand_unit()) * max_off;
                rx = bx + jitter_r * cosf(jitter_a);
                ry = by + jitter_r * sinf(jitter_a);
            }
            else
            {
                float angle = next_rand_unit() * TWO_PI;
                float radius = (0.25f + 0.75f * std::sqrt(next_rand_unit())) * max_off;
                rx = radius * cosf(angle);
                ry = radius * sinf(angle);
            }
            target_offset.x = 0.45f * target_offset.x + 0.55f * rx;
            target_offset.y = 0.45f * target_offset.y + 0.55f * ry;
        }

        // Guarantee landing offset stays strictly inside the current CS radius
        float final_len = std::sqrt(target_offset.x * target_offset.x + target_offset.y * target_offset.y);
        if (final_len > safe_offset_pf && final_len > 1e-4f)
        {
            target_offset.x *= (safe_offset_pf / final_len);
            target_offset.y *= (safe_offset_pf / final_len);
        }
    }
    else
    {
        target_offset = Vector2<float>(.0f, .0f);
    }

    if (is_mouse && in_dist_pf > 10.0f)
    {
        mouse_drift_pf.x = ImClamp(mouse_drift_pf.x + in_dx_pf * 0.010f, -16.0f, 16.0f);
        mouse_drift_pf.y = ImClamp(mouse_drift_pf.y + in_dy_pf * 0.010f, -16.0f, 16.0f);
    }

    if (is_spinner_target || (!use_arc && has_cur && current_beatmap.hit_objects[idx].type == HitObjectType::Spinner))
    {
        target_offset = Vector2<float>(.0f, .0f);
    }

    Vector2<float> adjusted_playfield(base_target_playfield.x + target_offset.x, base_target_playfield.y + target_offset.y);
    Vector2<float> target_on_screen = playfield_to_screen(adjusted_playfield);

    // Anchor audio-synchronized C1 stream knot seamlessly to the previous knot when already gliding continuously
    if (prev_tight && !is_stack && has_cur && idx > 0)
    {
        const Circle &prev_c = current_beatmap.hit_objects[idx - 1];
        const Circle &cur_c = current_beatmap.hit_objects[idx];
        const int32_t span_ms = cur_c.start_time - prev_c.end_time;
        if (prev_c.type == HitObjectType::Circle && span_ms >= (int32_t)(20.0f * rate))
        {
            const float phase_ms = (cfg_relax_lock ? ImClamp(cfg_relax_timing_offset * 0.60f, -14.0f, 14.0f) : 0.0f) * rate;
            const int32_t t0 = prev_c.end_time + (int32_t)std::lround(phase_ms);
            const int32_t t1 = cur_c.start_time + (int32_t)std::lround(phase_ms);
            Vector2<float> anchor_screen = playfield_to_screen(prev_c.position + target_offset * 0.90f);
            if (has_stream_knot_pos)
            {
                const float kd_sq = (prev_stream_knot_screen.x - cursor_pos.x) * (prev_stream_knot_screen.x - cursor_pos.x) +
                                    (prev_stream_knot_screen.y - cursor_pos.y) * (prev_stream_knot_screen.y - cursor_pos.y);
                const float dt_tol = (rate > 1.1f) ? 1.20f : 1.0f;
                const float max_anchor_err = (std::min)(radius_pf * playfield_ratio * 1.80f, (std::max)(38.0f, radius_pf * playfield_ratio * 1.25f) * dt_tol);
                if (kd_sq <= max_anchor_err * max_anchor_err)
                    anchor_screen = prev_stream_knot_screen;
            }

            const float cur_err_sq = (anchor_screen.x - cursor_pos.x) * (anchor_screen.x - cursor_pos.x) +
                                     (anchor_screen.y - cursor_pos.y) * (anchor_screen.y - cursor_pos.y);
            const float dt_tol = (rate > 1.1f) ? 1.20f : 1.0f;
            const float max_err = (std::min)(radius_pf * playfield_ratio * 1.80f, (std::max)(44.0f, radius_pf * playfield_ratio * 1.45f) * dt_tol);
            if (audio_time >= t0 - (int32_t)(25.0f * rate) && audio_time < t1 && cur_err_sq <= max_err * max_err)
            {
                start_pos = anchor_screen;
                stream_t0_ms = t0;
                stream_t1_ms = t1;
                cur_stream_sync = true;
            }
        }
    }

    Vector2<float> start_pf = screen_to_playfield(start_pos);
    float dx = target_on_screen.x - start_pos.x;
    float dy = target_on_screen.y - start_pos.y;
    float dist = std::sqrt(dx * dx + dy * dy);
    float travel_pf_dx = adjusted_playfield.x - start_pf.x;
    float travel_pf_dy = adjusted_playfield.y - start_pf.y;
    float travel_pf_dist = std::sqrt(travel_pf_dx * travel_pf_dx + travel_pf_dy * travel_pf_dy);
    path_started_in_motion = has_prev_tangent;

    const LegacyMimicStyle eff_style = get_legacy_effective_style();
    // Fitts's-Law fast baseline + tempo-adaptive smooth glide on slow/relaxed maps controlled by Cursor Delay
    const float variance = 0.93f + 0.14f * next_rand_unit();
    const float ballistic_duration = ImClamp(estimate_ballistic_duration_sec(travel_pf_dist, radius_pf, rate) * eff_style.pace_mul * variance, 0.045f, 0.26f);

    // Keep aimbot timing completely decoupled from Relax Humanize Accuracy (no whipping/freezing on early rolls)
    const float early_bias_ms = (cfg_relax_lock && cfg_relax_timing_offset < 0.0f)
        ? ImClamp(-cfg_relax_timing_offset, 0.0f, 14.0f)
        : 0.0f;
    if (cur_stream_sync)
    {
        active_move_duration = ((float)(stream_t1_ms - stream_t0_ms) / 1000.0f) / rate;
        if (active_move_duration < 0.025f)
            active_move_duration = 0.025f;
    }
    else if (cur_close_flow)
    {
        // Entering stream or transitioning from gap: reach entry note cleanly at start_time with zero pause if next note is stream
        float margin_ms = next_tight ? 0.0f : (cfg_relax_lock && cfg_relax_timing_spread > 0.0f
            ? ImClamp(cfg_relax_timing_spread * 0.40f + early_bias_ms, 8.0f, 26.0f)
            : ImClamp(8.0f + early_bias_ms, 8.0f, 20.0f));
        float max_safe_duration = ((float)(time_left_ms - (int32_t)(margin_ms * rate)) / 1000.0f) / rate;
        if (max_safe_duration < 0.025f)
            max_safe_duration = 0.025f;
        active_move_duration = (next_tight || ballistic_duration >= max_safe_duration)
            ? max_safe_duration
            : (ballistic_duration * 0.35f + max_safe_duration * 0.65f);
    }
    else if (is_spinner_target || (!use_arc && has_cur && current_beatmap.hit_objects[idx].type == HitObjectType::Spinner))
    {
        // Gentle full-window curved glide into spinner orbit (never fast flick or abrupt stop)
        float max_safe_duration = ((float)(time_left_ms - (int32_t)(10.0f * rate)) / 1000.0f) / rate;
        if (max_safe_duration < 0.04f)
            max_safe_duration = 0.04f;
        float spin_glide = ImClamp(max_safe_duration * 0.90f, 0.14f, 1.05f);
        active_move_duration = (spin_glide < max_safe_duration) ? spin_glide : max_safe_duration;
    }
    else
    {
        float margin_ms = (cfg_relax_lock && cfg_relax_timing_spread > 0.0f)
            ? ImClamp(cfg_relax_timing_spread * 0.25f + 6.0f + early_bias_ms, 8.0f, 22.0f)
            : ImClamp(8.0f + early_bias_ms, 8.0f, 18.0f);
        const float min_human_dur = (travel_pf_dist > 24.0f) ? ImClamp(travel_pf_dist / 2450.0f, 0.048f, 0.24f) : 0.032f;
        float max_safe_duration = ((float)(time_left_ms - (int32_t)(margin_ms * rate)) / 1000.0f) / rate;
        if (max_safe_duration < 0.028f)
            max_safe_duration = 0.028f;
        // On tight DT jumps, allow finishing on time instead of forcing min_human_dur > max_safe_duration
        const float eff_min_dur = (min_human_dur < max_safe_duration) ? min_human_dur : max_safe_duration;

        // Minimum-jerk continuous glide (~94% of real remaining time) matches DT's non-stopping flow across NoMod, DT, and HT
        const float continuous_dur = (max_safe_duration > 0.03f) ? (max_safe_duration * 0.94f) : max_safe_duration;
        const float desired_duration = (continuous_dur > ballistic_duration) ? continuous_dur : ballistic_duration;
        active_move_duration = (desired_duration < max_safe_duration) ? desired_duration : max_safe_duration;
        active_move_duration = ImClamp(active_move_duration, eff_min_dur, 1.35f);
    }

    const float T = (active_move_duration > 1.0e-4f) ? active_move_duration : 1.0e-4f;

    if (cur_close_flow)
    {
        const float tension = is_mouse ? 0.82f : (is_hover ? 1.04f : 0.90f);
        const float T_ms = T * 1000.0f * rate;

        if (prev_stream_active && prev_tight)
        {
            tangent_m0 = prev_exit_vel_screen * T;
        }
        else if (cur_stream_sync && has_cur && idx >= 2 && is_stream_pair(current_beatmap.hit_objects[idx - 2], current_beatmap.hit_objects[idx - 1], rate))
        {
            const Circle &p_m2 = current_beatmap.hit_objects[idx - 2];
            const Circle &p_m1 = current_beatmap.hit_objects[idx - 1];
            const Vector2<float> p2_scr = playfield_to_screen(p_m2.position + target_offset * 0.85f);
            const Vector2<float> v0_ms = compute_stream_tangent_vel(p2_scr, p_m1.start_time - p_m2.end_time, start_pos, (int32_t)T_ms, target_on_screen, tension);
            tangent_m0 = v0_ms * (T * 1000.0f * rate);
        }
        else if (has_prev_tangent && dist > 6.0f)
        {
            const float p_len = std::sqrt(prev_exit_tangent.x * prev_exit_tangent.x + prev_exit_tangent.y * prev_exit_tangent.y);
            if (p_len > 1.0f)
            {
                const float ux = dx / dist;
                const float uy = dy / dist;
                const float pux = prev_exit_tangent.x / p_len;
                const float puy = prev_exit_tangent.y / p_len;
                const float carry = next_tight ? 0.45f : 0.38f;
                tangent_m0.x = ((1.0f - carry) * ux + carry * pux) * dist;
                tangent_m0.y = ((1.0f - carry) * uy + carry * puy) * dist;
            }
            else
            {
                tangent_m0 = Vector2<float>(dx, dy);
                path_started_in_motion = false;
            }
        }
        else
        {
            tangent_m0 = Vector2<float>(dx, dy);
            path_started_in_motion = false;
        }

        if (next_tight && has_cur && (idx + 1) < current_beatmap.hit_objects.size())
        {
            const Circle &next_c = current_beatmap.hit_objects[idx + 1];
            const int32_t dt_next_ms = (next_gap_ms > 16) ? next_gap_ms : 16;
            const Vector2<float> next_pf(next_c.position.x + target_offset.x * 0.90f, next_c.position.y + target_offset.y * 0.90f);
            const Vector2<float> next_screen = playfield_to_screen(next_pf);
            const Vector2<float> v1_ms = compute_stream_tangent_vel(start_pos, (int32_t)T_ms, target_on_screen, dt_next_ms, next_screen, tension);
            tangent_m1 = v1_ms * (T * 1000.0f * rate);
            if (!prev_tight)
                clamp_tangent_length(tangent_m0, dist * 1.15f);
        }
        else
        {
            tangent_m1 = Vector2<float>(dx, dy) * (is_mouse ? 0.72f : 0.80f);
        }

        prev_exit_vel_screen = tangent_m1 / T;
        prev_exit_tangent = tangent_m1;
        has_prev_tangent = true;
        prev_stream_active = next_tight;
        prev_stream_knot_screen = target_on_screen;
        has_stream_knot_pos = next_tight;
    }
    else if (use_arc && dist > 4.0f)
    {
        float ux = dx / dist;
        float uy = dy / dist;
        float px = -uy;
        float py = ux;

        float arc_factor = (eff_style.arc_strength > 0.0f) ? eff_style.arc_strength : 0.04f;
        float dir_dot = 1.0f;

        if (has_prev_tangent)
        {
            float p_len = std::sqrt(prev_exit_tangent.x * prev_exit_tangent.x + prev_exit_tangent.y * prev_exit_tangent.y);
            if (p_len > 1.0f)
            {
                float pux = prev_exit_tangent.x / p_len;
                float puy = prev_exit_tangent.y / p_len;
                dir_dot = pux * ux + puy * uy;
                // Preserve crisp pen entry momentum while clamping lateral component on sharp reversals
                const float carry = (dir_dot > 0.0f) ? (0.34f + 0.14f * dir_dot) : 0.18f;
                float lat_comp = (pux * px + puy * py) * carry;
                lat_comp = ImClamp(lat_comp, -0.24f, 0.24f);
                const float par_comp = (1.0f - carry) + (pux * ux + puy * uy) * carry;
                tangent_m0.x = (ux * par_comp + px * lat_comp) * dist;
                tangent_m0.y = (uy * par_comp + py * lat_comp) * dist;
            }
            else
            {
                tangent_m0.x = dx;
                tangent_m0.y = dy;
                path_started_in_motion = false;
            }
        }
        else
        {
            tangent_m0.x = dx;
            tangent_m0.y = dy;
        }

        bool used_lookahead = false;
        if (is_spinner_target && has_cur)
        {
            // Bend approach arrival gently into the spinner's rotation direction
            const float spin_dir_a = (cfg_spinner_direction == 0) ? -1.0f : 1.0f;
            const Vector2<float> center_screen = playfield_to_screen(current_beatmap.hit_objects[idx].position);
            const float odx = target_on_screen.x - center_screen.x;
            const float ody = target_on_screen.y - center_screen.y;
            const float olen = std::sqrt(odx * odx + ody * ody);
            if (olen > 6.0f)
            {
                const float tux = (-ody / olen) * spin_dir_a;
                const float tuy = (odx / olen) * spin_dir_a;
                tangent_m1.x = (0.42f * ux + 0.58f * tux) * dist * 0.78f;
                tangent_m1.y = (0.42f * uy + 0.58f * tuy) * dist * 0.78f;
                used_lookahead = true;
            }
        }
        else if (has_cur && (idx + 1) < current_beatmap.hit_objects.size())
        {
            const Circle &cur_c = current_beatmap.hit_objects[idx];
            const Circle &next_c = current_beatmap.hit_objects[idx + 1];
            const float gap_ms = (float)(next_c.start_time - cur_c.start_time) / rate;
            if (gap_ms <= 550.0f)
            {
                Vector2<float> next_screen = playfield_to_screen(next_c.position);
                float ndx = next_screen.x - target_on_screen.x;
                float ndy = next_screen.y - target_on_screen.y;
                float ndist = std::sqrt(ndx * ndx + ndy * ndy);
                if (ndist > 10.0f)
                {
                    float nux = ndx / ndist;
                    float nuy = ndy / ndist;
                    const float blend_w = ImClamp(0.36f * (1.0f - (gap_ms - 180.0f) / 370.0f), 0.12f, 0.36f);
                    tangent_m1.x = ((1.0f - blend_w) * ux + blend_w * nux) * dist * 0.88f;
                    tangent_m1.y = ((1.0f - blend_w) * uy + blend_w * nuy) * dist * 0.88f;
                    used_lookahead = true;
                }
            }
        }
        if (!used_lookahead)
        {
            tangent_m1.x = dx * 0.82f;
            tangent_m1.y = dy * 0.82f;
        }

        // Anatomical joint-pivot arc: Wrist Aim (tighter bow) vs Arm Aim (wider, straighter elbow sweep)
        if (travel_pf_dist > 6.0f && eff_style.arc_strength > 0.001f)
        {
            const bool is_arm = (cfg_aimbot_pivot_style != 0);
            const Vector2<float> wrist_pivot_pf = is_arm
                ? ((cfg_aimbot_handedness == 0) ? Vector2<float>(700.0f, 960.0f) : Vector2<float>(-188.0f, 960.0f))
                : ((cfg_aimbot_handedness == 0) ? Vector2<float>(560.0f, 510.0f) : Vector2<float>(-48.0f, 510.0f));
            const Vector2<float> mid_pf((start_pf.x + adjusted_playfield.x) * 0.5f,
                                        (start_pf.y + adjusted_playfield.y) * 0.5f);
            const float rx = mid_pf.x - wrist_pivot_pf.x;
            const float ry = mid_pf.y - wrist_pivot_pf.y;
            const float r_len = std::sqrt(rx * rx + ry * ry);
            if (r_len > 20.0f)
            {
                const float rux = rx / r_len;
                const float ruy = ry / r_len;
                const float pf_ux = travel_pf_dx / travel_pf_dist;
                const float pf_uy = travel_pf_dy / travel_pf_dist;
                const float pf_nx = -pf_uy;
                const float pf_ny = pf_ux;
                const float radial_align = rux * pf_nx + ruy * pf_ny;
                const float geom_sagitta_ratio = (travel_pf_dist / (7.5f * (std::max)(r_len, 240.0f))) * radial_align;
                const float organic_var = (next_rand_unit() - 0.5f) * (is_arm ? 0.018f : 0.028f);
                const float pivot_bow_scale = is_arm ? 0.58f : (is_mouse ? 0.72f : 0.92f);
                const float max_bow = safe_p.safe_bow_ratio;
                const float bow_ratio = ImClamp((geom_sagitta_ratio * 1.15f * pivot_bow_scale + organic_var) * (max_bow / 0.082f), -max_bow, max_bow);
                const float lat = dist * bow_ratio * 2.6f;
                tangent_m0.x += px * lat;
                tangent_m0.y += py * lat;
                tangent_m1.x -= px * lat;
                tangent_m1.y -= py * lat;
            }
        }
        else if (travel_pf_dist > 6.0f)
        {
            const float micro_lat = (next_rand_unit() - 0.5f) * 0.045f * dist;
            tangent_m0.x += px * micro_lat;
            tangent_m0.y += py * micro_lat;
            tangent_m1.x -= px * micro_lat;
            tangent_m1.y -= py * micro_lat;
        }

        const float max_tangent = dist * 0.92f;
        clamp_tangent_length(tangent_m0, max_tangent);
        clamp_tangent_length(tangent_m1, max_tangent);

        // Snap & Bounce micro-overshoot scaled by actual cursor speed (pf/s) for DT / NoMod parity
        const float overshoot_cfg = safe_p.safe_overshoot_gain;
        const float cur_spd_pf = (active_move_duration > 0.02f) ? (travel_pf_dist / active_move_duration) : 0.0f;
        const float fast_flick_scale = ImClamp((cur_spd_pf - 700.0f) / 720.0f, 0.0f, 1.0f);
        if (!is_spinner_target && overshoot_cfg > 0.01f && fast_flick_scale > 0.05f && travel_pf_dist > 88.0f)
        {
            const float dist_weight = ImClamp((travel_pf_dist - 88.0f) / 210.0f, 0.0f, 1.0f);
            const float turn_boost = (dir_dot < 0.2f) ? (1.0f + (0.2f - dir_dot) * 0.30f) : 1.0f;
            const float raw_ov_pf = travel_pf_dist * (0.018f + 0.036f * overshoot_cfg) * dist_weight * turn_boost * fast_flick_scale * (0.75f + 0.50f * next_rand_unit());
            const float max_ov_pf = safe_p.safe_overshoot_max;
            const float ov_pf = (raw_ov_pf < max_ov_pf) ? raw_ov_pf : max_ov_pf;
            const float lateral_err = (next_rand_unit() - 0.5f) * 0.28f;
            const float ov_screen = ov_pf * ((playfield_ratio > 0.1f) ? playfield_ratio : 1.0f);
            cur_overshoot_screen.x = (ux + px * lateral_err) * ov_screen;
            cur_overshoot_screen.y = (uy + py * lateral_err) * ov_screen;

            if (has_cur && (idx + 1) < current_beatmap.hit_objects.size())
            {
                const Circle &next_c = current_beatmap.hit_objects[idx + 1];
                if (next_c.start_time - current_beatmap.hit_objects[idx].end_time <= (int32_t)(550.0f * rate))
                {
                    Vector2<float> next_s = playfield_to_screen(next_c.position);
                    const float ndx = next_s.x - target_on_screen.x;
                    const float ndy = next_s.y - target_on_screen.y;
                    const float ndist = std::sqrt(ndx * ndx + ndy * ndy);
                    if (ndist > 12.0f)
                    {
                        cur_bounce_next_screen.x = (ndx / ndist) * (ov_screen * 0.36f);
                        cur_bounce_next_screen.y = (ndy / ndist) * (ov_screen * 0.36f);
                    }
                }
            }
        }

        prev_exit_vel_screen = tangent_m1 / T;
        prev_exit_tangent = tangent_m1;
        has_prev_tangent = true;
        prev_stream_active = false;
        has_stream_knot_pos = false;
    }
    else
    {
        tangent_m0 = Vector2<float>(dx, dy);
        tangent_m1 = Vector2<float>(dx, dy);
        has_prev_tangent = false;
        path_started_in_motion = false;
        prev_stream_active = false;
        has_stream_knot_pos = false;
    }

    (void)ratio_pf;
    if (!legacy_motion.initialized)
        legacy_motion.sync(start_pos.x, start_pos.y);
    path_initialized = true;
}

static inline void move_mouse_to_target(const Vector2<float> &target, const Vector2<float> &cursor_pos, int32_t time_left_ms, int32_t audio_time, bool use_arc = true, bool is_spinner_target = false)
{
    if (!path_initialized)
        init_path(cursor_pos, target, time_left_ms, use_arc, audio_time, is_spinner_target);

    Vector2<float> adjusted_target(target.x + target_offset.x, target.y + target_offset.y);
    Vector2<float> target_on_screen = playfield_to_screen(adjusted_target);

    float dt = ImGui::GetIO().DeltaTime;
    if (dt < 0.0f || dt > 0.1f)
        dt = 0.016f;
    const double frame_now = ImGui::GetTime();
    const float frame_dt = (last_lerp_frame_time != frame_now) ? dt : 0.0f;
    last_lerp_frame_time = frame_now;

    const float radius_pf = get_safe_hit_radius_pf();
    const float max_total_pf = radius_pf * 0.84f;
    const float ratio = (playfield_ratio > 0.1f) ? playfield_ratio : 1.0f;
    const float safe_max_spd = 3600.0f * ratio;

    const bool sync_active = cur_stream_sync && (stream_t1_ms > stream_t0_ms) && (audio_time < stream_t1_ms);
    if (sync_active || (active_move_duration > 0.0f && elapsed_lerp < active_move_duration))
    {
        settled_wait_time = 0.0f;
        const float step_dt = (active_move_duration > 0.0f && active_move_duration < 0.14f) ? ImMin(frame_dt, 0.028f) : frame_dt;
        elapsed_lerp += step_dt;
        float raw_t = cur_stream_sync
            ? ImClamp((float)(audio_time - stream_t0_ms) / (float)((stream_t1_ms > stream_t0_ms) ? (stream_t1_ms - stream_t0_ms) : 1), 0.0f, 1.0f)
            : ImClamp(elapsed_lerp / ImMax(active_move_duration, 0.008f), 0.0f, 1.0f);

        float ref_x = target_on_screen.x, ref_y = target_on_screen.y;
        float ref_vx = 0.0f, ref_vy = 0.0f;
        float track_omega = 24.0f;

        if (cur_stream_sync)
        {
            eval_hermite_stroke(
                start_pos.x, start_pos.y, tangent_m0.x, tangent_m0.y,
                target_on_screen.x, target_on_screen.y, tangent_m1.x, tangent_m1.y,
                raw_t, 1.0f, active_move_duration,
                ref_x, ref_y, ref_vx, ref_vy);
            track_omega = 38.0f;
        }
        else if (cur_close_flow)
        {
            float s = 0.0f, ds_dt = 0.0f;
            eval_human_quintic(raw_t, cur_path_skew, true, s, ds_dt);
            eval_hermite_stroke(
                start_pos.x, start_pos.y, tangent_m0.x, tangent_m0.y,
                target_on_screen.x, target_on_screen.y, tangent_m1.x, tangent_m1.y,
                s, ds_dt, active_move_duration,
                ref_x, ref_y, ref_vx, ref_vy);
            track_omega = 32.0f;
        }
        else
        {
            const bool keep_m = path_started_in_motion || (active_move_duration < 0.12f);
            float s = 0.0f, ds_dt = 0.0f;
            eval_human_quintic(raw_t, cur_path_skew, keep_m, s, ds_dt);
            eval_hermite_stroke(
                start_pos.x, start_pos.y, tangent_m0.x, tangent_m0.y,
                target_on_screen.x, target_on_screen.y, tangent_m1.x, tangent_m1.y,
                s, ds_dt, active_move_duration,
                ref_x, ref_y, ref_vx, ref_vy);
            const float ov = overshoot_lobe(raw_t);
            const float bn = bounce_next_lobe(raw_t);
            ref_x += cur_overshoot_screen.x * ov + cur_bounce_next_screen.x * bn;
            ref_y += cur_overshoot_screen.y * ov + cur_bounce_next_screen.y * bn;
            track_omega = (active_move_duration < 0.14f) ? 32.0f : (keep_m ? 25.0f : 22.0f);
        }

        legacy_motion.step_track_reference(ref_x, ref_y, ref_vx, ref_vy, track_omega, frame_dt, safe_max_spd);
        legacy_phase = CursorPhase::Active;
        prev_exit_vel_screen = Vector2<float>(legacy_motion.vel_x, legacy_motion.vel_y);
        prev_exit_tangent = prev_exit_vel_screen * ImClamp(active_move_duration, 0.04f, 0.25f);
        has_prev_tangent = (prev_exit_vel_screen.x * prev_exit_vel_screen.x + prev_exit_vel_screen.y * prev_exit_vel_screen.y) > 16.0f;

        const float tremor_scale = cur_close_flow ? 0.20f : (0.15f + 0.85f * smoothstep_unit(raw_t * raw_t));
        Vector2<float> trem_pf = step_pen_tremor_pf(frame_dt, tremor_scale);
        if (raw_t > 0.75f || cur_stream_sync)
        {
            const float tot_x = target_offset.x + trem_pf.x;
            const float tot_y = target_offset.y + trem_pf.y;
            const float tot_len = std::sqrt(tot_x * tot_x + tot_y * tot_y);
            if (tot_len > max_total_pf && tot_len > 1e-4f)
            {
                const float sc = max_total_pf / tot_len;
                trem_pf.x = tot_x * sc - target_offset.x;
                trem_pf.y = tot_y * sc - target_offset.y;
            }
        }
        const Vector2<float> trem_screen = pf_delta_to_screen(trem_pf);
        move_aim_cursor(legacy_motion.pos_x + trem_screen.x, legacy_motion.pos_y + trem_screen.y);
    }
    else
    {
        settled_wait_time += frame_dt;
        if (settled_wait_time > 0.06f)
        {
            prev_stream_active = false;
            has_stream_knot_pos = false;
        }
        // Smooth critically-damped settle (never hard-snap to target on landing)
        legacy_motion.step_settle(target_on_screen.x, target_on_screen.y, 20.0f, frame_dt, safe_max_spd);
        legacy_phase = CursorPhase::Active;
        prev_exit_vel_screen = Vector2<float>(legacy_motion.vel_x, legacy_motion.vel_y);
        prev_exit_tangent = prev_exit_vel_screen * 0.14f;
        has_prev_tangent = (prev_exit_vel_screen.x * prev_exit_vel_screen.x + prev_exit_vel_screen.y * prev_exit_vel_screen.y) > 4.0f;

        Vector2<float> trem_pf = step_pen_tremor_pf(frame_dt, cur_close_flow ? 0.25f : 0.85f);
        const float tot_x = target_offset.x + trem_pf.x;
        const float tot_y = target_offset.y + trem_pf.y;
        const float tot_len = std::sqrt(tot_x * tot_x + tot_y * tot_y);
        if (tot_len > max_total_pf && tot_len > 1e-4f)
        {
            const float sc = max_total_pf / tot_len;
            trem_pf.x = tot_x * sc - target_offset.x;
            trem_pf.y = tot_y * sc - target_offset.y;
        }
        const Vector2<float> trem_screen = pf_delta_to_screen(trem_pf);
        move_aim_cursor(legacy_motion.pos_x + trem_screen.x, legacy_motion.pos_y + trem_screen.y);
    }
}

static void reset_idle_state()
{
    was_idling = false;
    wander_initialized = false;
    legacy_idle_bot.reset();
    if (has_idle_anchor)
    {
        const float sp_len = std::sqrt(short_pause_vel.x * short_pause_vel.x + short_pause_vel.y * short_pause_vel.y);
        if (sp_len > 8.0f)
        {
            prev_exit_vel_screen = short_pause_vel;
            prev_exit_tangent = short_pause_vel * 0.22f;
            has_prev_tangent = true;
        }
    }
    has_idle_anchor = false;
    last_idle_step_time = -1.0;
    idle_vel_pf = Vector2<float>(.0f, .0f);
    short_pause_vel = Vector2<float>(.0f, .0f);
}

// Estimate physical fatigue [0..1] from density and jump speed of up to 14 recent hit objects
static float estimate_recent_fatigue(float rate)
{
    if (!current_beatmap.ready || current_beatmap.hit_object_idx == 0)
        return 0.0f;

    const size_t end_idx = (std::min)(current_beatmap.hit_object_idx, current_beatmap.hit_objects.size());
    const size_t start_idx = (end_idx > 14) ? (end_idx - 14) : 0;
    if (end_idx <= start_idx + 1)
        return 0.0f;

    float total_dist = 0.0f;
    for (size_t i = start_idx + 1; i < end_idx; i++)
    {
        const Vector2<float> &a = current_beatmap.hit_objects[i - 1].position;
        const Vector2<float> &b = current_beatmap.hit_objects[i].position;
        const float dx = b.x - a.x;
        const float dy = b.y - a.y;
        total_dist += std::sqrt(dx * dx + dy * dy);
    }

    const int32_t span_ms = current_beatmap.hit_objects[end_idx - 1].end_time - current_beatmap.hit_objects[start_idx].start_time;
    const float span_sec = (span_ms > 100) ? ((float)span_ms / (1000.0f * rate)) : 0.5f;
    const float nps = (float)(end_idx - start_idx) / span_sec;
    const float pf_speed = total_dist / span_sec;

    const float nps_factor = ImClamp((nps - 2.2f) / 4.5f, 0.0f, 1.0f);
    const float spd_factor = ImClamp((pf_speed - 240.0f) / 650.0f, 0.0f, 1.0f);
    return ImClamp(0.55f * nps_factor + 0.45f * spd_factor, 0.0f, 1.0f);
}

static void update_idle_wander(const Vector2<float> &cursor_pos, const Circle &next_circle, int32_t audio_time,
                               int32_t gap_from_prev_ms, int32_t idle_exit_lead_ms, float rate, double now)
{
    (void)gap_from_prev_ms;
    float dt = (last_idle_step_time > 0.0) ? (float)(now - last_idle_step_time) : ImGui::GetIO().DeltaTime;
    last_idle_step_time = now;
    if (dt <= 0.0f) dt = 0.016f;
    if (dt > 0.04f) dt = 0.04f;

    const float speed = get_wander_speed();
    const float rest_ratio = ImClamp(cfg_aimbot_idle_rest_bias / 100.0f, 0.0f, 1.0f);
    const int style = ImClamp(cfg_aimbot_idle_style, 0, 3);
    const bool is_mouse = (cfg_aimbot_device != 0);

    if (!wander_initialized)
    {
        idle_pos_pf = screen_to_playfield(cursor_pos);
        idle_vel_pf = Vector2<float>(.0f, .0f);
        if (has_prev_tangent && playfield_ratio > 1.0e-4f)
        {
            const float ev_sq = prev_exit_vel_screen.x * prev_exit_vel_screen.x + prev_exit_vel_screen.y * prev_exit_vel_screen.y;
            if (ev_sq > 100.0f)
            {
                idle_vel_pf = prev_exit_vel_screen * (1.0f / playfield_ratio);
            }
            else
            {
                const float div = (active_move_duration > 0.05f ? active_move_duration : 0.15f) * playfield_ratio;
                idle_vel_pf = prev_exit_tangent / div;
            }
            clamp_tangent_length(idle_vel_pf, speed * 0.95f);
        }

        const float fatigue_in = estimate_recent_fatigue(rate);
        const uint32_t entropy = (uint32_t)(now * 1000.0) ^ (uint32_t)(audio_time >= 0 ? audio_time : -audio_time);
        legacy_idle_bot.reset();
        legacy_idle_bot.seed_entry(idle_pos_pf.x, idle_pos_pf.y, idle_vel_pf.x, idle_vel_pf.y,
                                   style, speed, rest_ratio, fatigue_in, entropy);
        wander_initialized = true;
    }

    const float time_to_exit_ms = (float)((next_circle.start_time - idle_exit_lead_ms) - audio_time) / rate;
    legacy_idle_bot.step(dt, style, speed, rest_ratio, is_mouse, mouse_drift_pf.x, mouse_drift_pf.y, time_to_exit_ms);
    idle_pos_pf.x = legacy_idle_bot.pos_x;
    idle_pos_pf.y = legacy_idle_bot.pos_y;
    idle_vel_pf.x = legacy_idle_bot.vel_x;
    idle_vel_pf.y = legacy_idle_bot.vel_y;

    const float idle_trem_amp = (legacy_idle_bot.mode == IdleBotMode::OrganicRest)
        ? ((cfg_aimbot_device == 0 && cfg_aimbot_pen_grip != 0) ? 0.75f : 0.40f)
        : 0.28f;
    const Vector2<float> idle_trem = step_pen_tremor_pf(dt, idle_trem_amp);
    Vector2<float> screen_pos = playfield_to_screen(idle_pos_pf + idle_trem);
    const float r = (playfield_ratio > 0.1f) ? playfield_ratio : 1.0f;
    Vector2<float> pure_scr = playfield_to_screen(idle_pos_pf);
    legacy_motion.sync_with_vel(pure_scr.x, pure_scr.y, idle_vel_pf.x * r, idle_vel_pf.y * r);
    legacy_motion.phase = legacy_phase;
    move_aim_cursor(screen_pos.x, screen_pos.y);
}

void update_aimbot(Circle &circle, const int32_t audio_time)
{
    if (!cfg_aimbot_lock)
    {
        has_last_aim_pos = false;
        last_aim_update_time = -1.0;
        last_aim_audio_time = INT32_MIN;
        reset_idle_state();
        return;
    }

    DWORD fg_pid = 0;
    HWND fg_hwnd = GetForegroundWindow();
    bool osu_focused = (fg_hwnd != NULL) && (GetWindowThreadProcessId(fg_hwnd, &fg_pid), fg_pid == GetCurrentProcessId());
    if (ImGui::GetIO().WantCaptureMouse || ImGui::GetIO().WantCaptureKeyboard || !osu_focused)
    {
        has_last_aim_pos = false;
        path_initialized = false;
        slider_initialized = false;
        spinner_initialized = false;
        spinner_approach_ready = false;
        reset_idle_state();
        has_prev_tangent = false;
        cur_close_flow = false;
        cur_stream_sync = false;
        prev_stream_active = false;
        stream_ribbon_active = false;
        has_stream_knot_pos = false;
        last_aim_update_time = -1.0;
        last_aim_audio_time = INT32_MIN;
        legacy_motion.reset(CursorPhase::Intro);
        legacy_phase = CursorPhase::Intro;
        return;
    }

    const float rate = get_playback_rate();
    double now = ImGui::GetTime();
    bool time_gap = (last_aim_update_time > 0.0 && (now - last_aim_update_time) > 0.15);
    bool audio_seek = (last_aim_audio_time != INT32_MIN) && (std::abs(audio_time - last_aim_audio_time) > (int32_t)(450.0f * rate));
    if (time_gap || audio_seek)
    {
        has_last_aim_pos = false;
        path_initialized = false;
        slider_initialized = false;
        spinner_initialized = false;
        spinner_approach_ready = false;
        reset_idle_state();
        has_prev_tangent = false;
        cur_close_flow = false;
        cur_stream_sync = false;
        prev_stream_active = false;
        stream_ribbon_active = false;
        has_stream_knot_pos = false;
        legacy_motion.reset(CursorPhase::Intro);
        legacy_phase = CursorPhase::Intro;
    }
    last_aim_update_time = now;
    last_aim_audio_time = audio_time;

    Vector2<float> cursor_pos = has_last_aim_pos ? last_aim_screen_pos : mouse_position();

    // Start moving smoothly as soon as circle is visibly readable (within Cursor Delay window, never before AR preempt!)
    const float visible_lead_ms = get_visible_lead_ms(rate);
    const float early_bias_s = (cfg_relax_lock && cfg_relax_timing_offset < 0.0f)
        ? ImClamp(-cfg_relax_timing_offset / 1000.0f, 0.0f, 0.014f)
        : 0.0f;
    const float desired_lead_s = ImClamp(get_desired_approach_lead_sec() + early_bias_s + cur_note_lead_jitter_s, 0.24f, 0.90f);
    const float desired_lead_ms = desired_lead_s * 1000.0f * rate;
    int32_t idle_exit_lead_ms = (int32_t)((desired_lead_ms < visible_lead_ms) ? desired_lead_ms : visible_lead_ms);

    int32_t gap_from_prev_ms = 100000;
    if (current_beatmap.ready && current_beatmap.hit_object_idx > 0 && current_beatmap.hit_object_idx < current_beatmap.hit_objects.size())
    {
        const Circle &prev_c = current_beatmap.hit_objects[current_beatmap.hit_object_idx - 1];
        gap_from_prev_ms = circle.start_time - prev_c.end_time;
    }
    const CursorPhase gap_phase = classify_cursor_phase(
        current_beatmap.hit_object_idx == 0,
        (double)gap_from_prev_ms,
        (double)rate);
    const bool is_real_break = (gap_phase == CursorPhase::Intro || gap_phase == CursorPhase::Break);

    if (!path_initialized && audio_time < circle.start_time - idle_exit_lead_ms)
    {
        stream_ribbon_active = false;
        legacy_phase = gap_phase;
        if (cfg_aimbot_idle_wander && is_real_break)
        {
            if (has_idle_anchor)
            {
                const float sp_len = std::sqrt(short_pause_vel.x * short_pause_vel.x + short_pause_vel.y * short_pause_vel.y);
                if (sp_len > 8.0f)
                {
                    prev_exit_vel_screen = short_pause_vel;
                    prev_exit_tangent = short_pause_vel * 0.22f;
                    has_prev_tangent = true;
                }
            }
            has_idle_anchor = false;
            was_idling = true;
            update_idle_wander(cursor_pos, circle, audio_time, gap_from_prev_ms, idle_exit_lead_ms, rate, now);
            return;
        }

        if (is_real_break)
        {
            reset_idle_state();
            legacy_motion.step_hold_stable(cursor_pos.x, cursor_pos.y, gap_phase);
            has_prev_tangent = false;
            prev_exit_vel_screen = Vector2<float>(.0f, .0f);
            return;
        }

        // Short pause (< 1500 ms * rate): smooth inertia deceleration without abrupt stop or uncommanded wander
        float dt = ImGui::GetIO().DeltaTime;
        if (dt <= 0.0f || dt > 0.05f) dt = 0.016f;
        if (!has_idle_anchor)
        {
            idle_anchor_pos = cursor_pos;
            short_pause_vel = has_prev_tangent ? (prev_exit_vel_screen * 0.42f) : Vector2<float>(.0f, .0f);
            legacy_motion.sync_with_vel(cursor_pos.x, cursor_pos.y, short_pause_vel.x, short_pause_vel.y);
            has_idle_anchor = true;
            idle_anchor_elapsed = 0.0f;
        }
        idle_anchor_elapsed += dt;
        legacy_motion.step_short_pause(dt, 0.0f, 0.0f, 0.0f, 0.0f);
        idle_anchor_pos.x = legacy_motion.pos_x;
        idle_anchor_pos.y = legacy_motion.pos_y;
        short_pause_vel.x = legacy_motion.vel_x;
        short_pause_vel.y = legacy_motion.vel_y;
        prev_exit_vel_screen = short_pause_vel;
        has_prev_tangent = (short_pause_vel.x * short_pause_vel.x + short_pause_vel.y * short_pause_vel.y) > 4.0f;
        if (cfg_aimbot_idle_wander)
        {
            float blend = smootherstep(idle_anchor_elapsed / 0.12f);
            Vector2<float> trem_screen = pf_delta_to_screen(step_pen_tremor_pf(dt, 0.55f));
            move_aim_cursor(idle_anchor_pos.x + trem_screen.x * blend, idle_anchor_pos.y + trem_screen.y * blend);
        }
        else if (has_prev_tangent)
        {
            move_aim_cursor(idle_anchor_pos.x, idle_anchor_pos.y);
        }
        return;
    }
    if (has_idle_anchor)
    {
        const float sp_len = std::sqrt(short_pause_vel.x * short_pause_vel.x + short_pause_vel.y * short_pause_vel.y);
        if (sp_len > 8.0f)
        {
            prev_exit_vel_screen = short_pause_vel;
            prev_exit_tangent = short_pause_vel * 0.22f;
            has_prev_tangent = true;
        }
    }
    has_idle_anchor = false;
    legacy_phase = CursorPhase::Active;

    if (was_idling)
    {
        // Neutralize arbitrary Idle Wander swirl/jump velocity opposing the first circle
        const Vector2<float> goal_scr = playfield_to_screen(circle.position);
        const float r = (playfield_ratio > 0.1f) ? playfield_ratio : 1.0f;
        legacy_motion.damp_velocity_toward(goal_scr.x - cursor_pos.x, goal_scr.y - cursor_pos.y, 0.22f, 0.14f, 450.0f * r);
        prev_exit_vel_screen = Vector2<float>(legacy_motion.vel_x, legacy_motion.vel_y);
        prev_exit_tangent = prev_exit_vel_screen * 0.20f;
        float p_len = std::sqrt(prev_exit_tangent.x * prev_exit_tangent.x + prev_exit_tangent.y * prev_exit_tangent.y);
        has_prev_tangent = (p_len > 1.0f);
        reset_idle_state();
        elapsed_lerp = 0.0f;
        path_initialized = false;
    }

    int32_t time_left_ms = circle.start_time - audio_time;

    if (circle.type == HitObjectType::Circle)
    {
        if (!try_update_stream_ribbon(cursor_pos, audio_time, rate))
        {
            stream_ribbon_active = false;
            move_mouse_to_target(circle.position, cursor_pos, time_left_ms, audio_time);
        }
    }
    else if (circle.type == HitObjectType::Slider)
    {
        stream_ribbon_active = false;
        if (audio_time < circle.start_time)
        {
            slider_initialized = false;
            move_mouse_to_target(circle.position, cursor_pos, time_left_ms, audio_time, true);
        }
        else
        {
            uintptr_t osu_manager = *(uintptr_t *)(osu_manager_ptr);
            if (!osu_manager) { FR_ERROR("Aimbot: osu_manager"); return; }
            uintptr_t hit_manager_ptr = *(uintptr_t *)(osu_manager + OSU_MANAGER_HIT_MANAGER_OFFSET);
            if (!hit_manager_ptr) { FR_ERROR("Aimbot: hit_manager_ptr"); return; }
            uintptr_t hit_objects_list_ptr = *(uintptr_t *)(hit_manager_ptr + OSU_HIT_MANAGER_HIT_OBJECTS_LIST_OFFSET);
            if (!hit_objects_list_ptr) { FR_ERROR("Aimbot: hit_objects_list_ptr"); return; }
            uintptr_t hit_objects_list_items_ptr = *(uintptr_t *)(hit_objects_list_ptr + 0x4);
            if (!hit_objects_list_items_ptr) { FR_ERROR("Aimbot: hit_objects_list_items_ptr"); return; }
            uintptr_t hit_object_ptr = *(uintptr_t *)(hit_objects_list_items_ptr + 0x8 + 0x4 * current_beatmap.hit_object_idx);
            if (!hit_object_ptr) { FR_ERROR("Aimbot: hit_object_ptr"); return; }
            uintptr_t animation_ptr = *(uintptr_t *)(hit_object_ptr + OSU_HIT_OBJECT_ANIMATION_OFFSET);
            if (!animation_ptr) { FR_ERROR("Aimbot: animation_ptr"); return; }
            float slider_ball_x = *(float *)(animation_ptr + OSU_ANIMATION_SLIDER_BALL_X_OFFSET);
            float slider_ball_y = *(float *)(animation_ptr + OSU_ANIMATION_SLIDER_BALL_Y_OFFSET);

            float dt = ImGui::GetIO().DeltaTime;
            if (dt <= 0.0f || dt > 0.05f) dt = 0.016f;

            const float radius_pf = get_safe_hit_radius_pf();
            const bool is_mouse = (cfg_aimbot_device != 0);
            const bool is_hover = (!is_mouse && cfg_aimbot_pen_grip != 0);
            const float ratio = (playfield_ratio > 0.1f) ? playfield_ratio : 1.0f;

            if (!slider_initialized)
            {
                slider_prev_screen = cursor_pos;
                slider_cur_pf = screen_to_playfield(cursor_pos);
                slider_prev_ball_pf = Vector2<float>(slider_ball_x, slider_ball_y);
                slider_ball_vel_pf = Vector2<float>(.0f, .0f);
                slider_vel_pf = has_prev_tangent ? (prev_exit_vel_screen * (0.45f / ratio)) : Vector2<float>(.0f, .0f);
                clamp_tangent_length(slider_vel_pf, 550.0f);
                slider_wobble_phase = 0.0f;
                slider_initialized = true;
            }
            else
            {
                Vector2<float> raw_ball_vel((slider_ball_x - slider_prev_ball_pf.x) / dt,
                                            (slider_ball_y - slider_prev_ball_pf.y) / dt);
                clamp_tangent_length(raw_ball_vel, 1500.0f);
                const float vel_alpha = 1.0f - std::exp(-55.0f * dt);
                slider_ball_vel_pf.x += (raw_ball_vel.x - slider_ball_vel_pf.x) * vel_alpha;
                slider_ball_vel_pf.y += (raw_ball_vel.y - slider_ball_vel_pf.y) * vel_alpha;
                slider_prev_ball_pf = Vector2<float>(slider_ball_x, slider_ball_y);
            }

            slider_wobble_phase += dt;
            const float wobble_amp = (is_mouse ? 0.85f : (is_hover ? 2.0f : 1.35f)) * ImClamp(radius_pf / 32.0f, 0.55f, 1.25f);
            Vector2<float> desired_pf(
                slider_ball_x + target_offset.x * 0.35f + wobble_amp * (0.65f * sinf(slider_wobble_phase * 19.5f) + 0.35f * cosf(slider_wobble_phase * 29.0f)),
                slider_ball_y + target_offset.y * 0.35f + wobble_amp * (0.65f * cosf(slider_wobble_phase * 17.0f + 0.8f) + 0.35f * sinf(slider_wobble_phase * 26.5f)));

            // Early tail anticipation: during the last ~80 ms of a slider, lean subtly toward the next object
            if (current_beatmap.ready && (current_beatmap.hit_object_idx + 1) < current_beatmap.hit_objects.size())
            {
                const float slider_dur_ms = (float)(circle.end_time - circle.start_time) / rate;
                const float rem_ms = (float)(circle.end_time - audio_time) / rate;
                if (slider_dur_ms >= 90.0f && rem_ms > 0.0f && rem_ms < 80.0f)
                {
                    const Circle &next_c = current_beatmap.hit_objects[current_beatmap.hit_object_idx + 1];
                    const float ndx = next_c.position.x - slider_ball_x;
                    const float ndy = next_c.position.y - slider_ball_y;
                    const float ndist = std::sqrt(ndx * ndx + ndy * ndy);
                    if (ndist > 16.0f)
                    {
                        const float lean = smootherstep((80.0f - rem_ms) / 80.0f);
                        const float shift = radius_pf * 0.44f * lean;
                        desired_pf.x += (ndx / ndist) * shift;
                        desired_pf.y += (ndy / ndist) * shift;
                    }
                }
            }

            // Velocity feed-forward PD spring follower with soft progressive catch-up (never teleports via hard leash)
            const float omega_base = is_mouse ? 30.0f : (is_hover ? 36.0f : 32.0f);
            const float zeta_s = is_mouse ? 0.96f : (is_hover ? 0.88f : 0.94f);
            const Vector2<float> ff_vel(slider_ball_vel_pf.x * 0.92f, slider_ball_vel_pf.y * 0.92f);
            const float soft_leash_pf = radius_pf * 0.56f;
            const int substeps = (dt > 0.010f) ? 4 : 2;
            const float sdt = dt / (float)substeps;
            for (int s = 0; s < substeps; ++s)
            {
                const float err_x = slider_cur_pf.x - slider_ball_x;
                const float err_y = slider_cur_pf.y - slider_ball_y;
                const float err_len = std::sqrt(err_x * err_x + err_y * err_y);
                const float excess = (err_len > soft_leash_pf) ? ImClamp((err_len - soft_leash_pf) / (std::max)(soft_leash_pf, 6.0f), 0.0f, 3.0f) : 0.0f;
                const float omega_s = omega_base * (1.0f + excess * 0.85f);
                const float ax = (desired_pf.x - slider_cur_pf.x) * (omega_s * omega_s)
                               - 2.0f * zeta_s * omega_s * (slider_vel_pf.x - ff_vel.x);
                const float ay = (desired_pf.y - slider_cur_pf.y) * (omega_s * omega_s)
                               - 2.0f * zeta_s * omega_s * (slider_vel_pf.y - ff_vel.y);
                slider_vel_pf.x += ax * sdt;
                slider_vel_pf.y += ay * sdt;
                clamp_tangent_length(slider_vel_pf, 1850.0f);
                slider_cur_pf.x += slider_vel_pf.x * sdt;
                slider_cur_pf.y += slider_vel_pf.y * sdt;
            }

            Vector2<float> trem_pf = step_pen_tremor_pf(dt, 0.55f);
            Vector2<float> out_screen = playfield_to_screen(Vector2<float>(slider_cur_pf.x + trem_pf.x, slider_cur_pf.y + trem_pf.y));

            Vector2<float> vel_screen(out_screen.x - slider_prev_screen.x, out_screen.y - slider_prev_screen.y);
            float v_len = std::sqrt(vel_screen.x * vel_screen.x + vel_screen.y * vel_screen.y);
            if (v_len > dt * 35.0f)
            {
                prev_exit_vel_screen = vel_screen * (1.0f / dt);
                prev_exit_tangent = vel_screen * (1.0f / v_len) * 80.0f;
                has_prev_tangent = true;
            }
            else
            {
                has_prev_tangent = false;
            }
            slider_prev_screen = out_screen;
            const Vector2<float> pure_sl_scr = playfield_to_screen(slider_cur_pf);
            legacy_motion.sync_with_vel(pure_sl_scr.x, pure_sl_scr.y, prev_exit_vel_screen.x, prev_exit_vel_screen.y);
            legacy_phase = CursorPhase::Active;
            move_aim_cursor(out_screen.x, out_screen.y);
        }
    }
    else if (circle.type == HitObjectType::Spinner && cfg_spins_per_minute)
    {
        stream_ribbon_active = false;
        auto &center = circle.position;
        constexpr float TWO_PI = 6.2831853f;
        const float base_r = ImClamp(cfg_spinner_radius, 14.0f, 65.0f);
        const float spin_dir = (cfg_spinner_direction == 0) ? -1.0f : 1.0f; // -1 = CCW, +1 = CW (screen Y-down)

        if (audio_time < circle.start_time)
        {
            spinner_initialized = false;
            if (!spinner_approach_ready)
            {
                // Approach ahead in the spin direction (+spin_dir) so CCW approach curves CCW into orbit (never CW first)
                Vector2<float> cur_pf = screen_to_playfield(cursor_pos);
                const float adx = cur_pf.x - center.x;
                const float ady = cur_pf.y - center.y;
                const float alen = std::sqrt(adx * adx + ady * ady);
                float entry_ang = (alen > 6.0f) ? atan2f(ady, adx) : (next_rand_unit() * TWO_PI);
                entry_ang += spin_dir * ((alen < base_r * 0.85f) ? 0.25f : 0.34f);
                spinner_approach_pf = Vector2<float>(center.x + base_r * cosf(entry_ang),
                                                     center.y + base_r * sinf(entry_ang));
                spinner_approach_ready = true;
            }
            move_mouse_to_target(spinner_approach_pf, cursor_pos, time_left_ms, audio_time, true, true);
        }
        else
        {
            float dt = ImGui::GetIO().DeltaTime;
            if (dt <= 0.0f || dt > 0.05f) dt = 0.016f;

            float omega_target = (float)cfg_spins_per_minute * (TWO_PI / 60.0f);
            if (rate > 1.0f)
                omega_target *= (1.0f + (rate - 1.0f) * 0.22f); // Gentle physical adrenaline on DT (~1.11x), not 1.5x drill

            const float asp_cfg = ImClamp(cfg_spinner_aspect, 0.25f, 1.00f);
            const float circle_stab = 1.0f - 0.65f * ImClamp((asp_cfg - 0.78f) / 0.22f, 0.0f, 1.0f);

            if (!spinner_initialized)
            {
                const float hand_x = (cfg_aimbot_handedness == 0) ? 1.0f : -1.0f;
                spinner_aspect_base = asp_cfg;
                spinner_tilt_base = (cfg_aimbot_handedness == 0)
                    ? (-0.70f + next_rand_unit() * 0.42f)  // Right-handed: -40 to -16 deg
                    : (0.28f + next_rand_unit() * 0.42f);  // Left-handed : +16 to +40 deg
                spinner_fast_axis = spinner_tilt_base + (next_rand_unit() - 0.5f) * 0.60f;
                spinner_ramp_dur = 0.28f + next_rand_unit() * 0.12f;

                // Roll bias targets but start all drifts at 0 so frame 0 aligns exactly to live cursor
                spinner_center_bias_pf = Vector2<float>(
                    hand_x * (0.14f + 0.14f * next_rand_unit()) * base_r * circle_stab,
                    (next_rand_unit() - 0.55f) * 0.24f * base_r * circle_stab);
                spinner_center_drift_pf = Vector2<float>(.0f, .0f);
                spinner_rad_drift = 0.0f;
                spinner_rpm_drift = 0.0f;
                spinner_tilt_drift = 0.0f;
                spinner_shape_p1 = 0.0f;
                spinner_shape_p2 = 0.0f;

                // Match initial angle & radial distance in the active orbit frame so frame 0 has ~0 px jump
                Vector2<float> cur_pf = screen_to_playfield(cursor_pos);
                float rdx = cur_pf.x - center.x;
                float rdy = cur_pf.y - center.y;
                if (cfg_spinner_pattern != 0)
                {
                    const float hand_sign = (cfg_aimbot_handedness == 0) ? 1.0f : -1.0f;
                    spinner_orbit.reset_matching_cursor(
                        cfg_spinner_pattern, rdx, rdy, base_r, asp_cfg,
                        1.0f, hand_sign, next_rand_unit(), next_rand_unit(),
                        spinner_angle, spinner_entry_r_pf);
                    spinner_cur_r_pf = spinner_entry_r_pf;
                }
                else
                {
                    spinner_orbit.reset(spinner_tilt_base, asp_cfg, next_rand_unit(), next_rand_unit());
                    const float ct0 = cosf(spinner_tilt_base);
                    const float st0 = sinf(spinner_tilt_base);
                    const float loc_x = rdx * ct0 + rdy * st0;
                    const float loc_y = (-rdx * st0 + rdy * ct0) / (std::max)(spinner_aspect_base, 0.25f);
                    const float ellip_r = std::sqrt(loc_x * loc_x + loc_y * loc_y);
                    spinner_angle = (ellip_r > 1.5f) ? wrap_2pi(atan2f(loc_y, loc_x)) : (next_rand_unit() * TWO_PI);

                    spinner_entry_r_pf = ImClamp(ellip_r, 4.0f, (std::max)(base_r * 3.8f, 240.0f));
                    spinner_cur_r_pf = spinner_entry_r_pf;
                }

                // Strictly align initial angular velocity to spin_dir (never spin CW first then flip CCW)
                const float actual_r_pf = std::sqrt(rdx * rdx + rdy * rdy);
                const float ratio = (playfield_ratio > 0.1f) ? playfield_ratio : 1.0f;
                spinner_vel_pf = has_prev_tangent ? (prev_exit_vel_screen * (1.0f / ratio)) : Vector2<float>(.0f, .0f);
                clamp_tangent_length(spinner_vel_pf, 1400.0f);
                if (has_prev_tangent && actual_r_pf > 6.0f)
                {
                    const float r_inv = 1.0f / actual_r_pf;
                    const float rx_u = rdx * r_inv;
                    const float ry_u = rdy * r_inv;
                    const float tx_u = -ry_u; // +angle (CW) tangent in screen Y-down
                    const float ty_u = rx_u;
                    const float vr = spinner_vel_pf.x * rx_u + spinner_vel_pf.y * ry_u;
                    float vt = spinner_vel_pf.x * tx_u + spinner_vel_pf.y * ty_u;
                    const float signed_omega = (vt / (std::max)(actual_r_pf, 12.0f)) * spin_dir;
                    spinner_entry_omega = spin_dir * ImClamp(signed_omega, 0.12f * omega_target, 0.90f * omega_target);
                    // Strip opposite-direction tangential inertia so frame 0 never sweeps CW before turning CCW
                    if (vt * spin_dir < 0.0f)
                        vt = 0.0f;
                    spinner_vel_pf.x = rx_u * vr + tx_u * vt;
                    spinner_vel_pf.y = ry_u * vr + ty_u * vt;
                }
                else
                {
                    spinner_entry_omega = spin_dir * omega_target * 0.12f;
                }

                const float entry_dist_pf = std::fabs(actual_r_pf - base_r);
                spinner_entry_dur = ImClamp(0.22f + entry_dist_pf / 500.0f, 0.22f, 0.50f);

                spinner_elapsed = 0.0f;
                spinner_entry_screen = cursor_pos;
                spinner_cur_pf = cur_pf;
                spinner_err_pf = Vector2<float>(.0f, .0f);
                spinner_verr_pf = Vector2<float>(.0f, .0f);
                spinner_err_init = false;
                spinner_initialized = true;
            }

            spinner_elapsed += dt;
            const float spin_env = smootherstep(spinner_elapsed / 0.30f);

            // Unconditionally stable Ornstein-Uhlenbeck drift on radius, tilt, center, local shape & RPM
            auto step_ou = [dt](float &val, float mean, float theta, float sigma)
            {
                const float e = std::exp(-theta * dt);
                const float s = sigma * std::sqrt((std::max)(0.0f, 1.0f - e * e));
                val = mean + (val - mean) * e + next_rand_normal() * s;
            };
            step_ou(spinner_center_drift_pf.x, spinner_center_bias_pf.x, 1.6f, base_r * 0.16f * circle_stab);
            step_ou(spinner_center_drift_pf.y, spinner_center_bias_pf.y, 1.6f, base_r * 0.16f * circle_stab);
            step_ou(spinner_rad_drift, 0.0f, 2.4f, base_r * 0.13f * circle_stab);
            step_ou(spinner_tilt_drift, 0.0f, 1.5f, 0.15f * circle_stab);
            step_ou(spinner_rpm_drift, 0.0f, 2.0f, 0.065f);
            step_ou(spinner_shape_p1, 0.0f, 3.2f, base_r * 0.07f * circle_stab);
            step_ou(spinner_shape_p2, 0.0f, 3.2f, base_r * 0.07f * circle_stab);

            // Smoothly transition radial distance from entry position to target Spin Radius (and follow slider updates cleanly)
            if (spinner_elapsed < spinner_entry_dur)
            {
                const float r_blend = smootherstep(spinner_elapsed / spinner_entry_dur);
                spinner_cur_r_pf = spinner_entry_r_pf + (base_r - spinner_entry_r_pf) * r_blend;
            }
            else
            {
                spinner_cur_r_pf += (base_r - spinner_cur_r_pf) * (1.0f - std::exp(-9.5f * dt));
            }

            const float sp_mess = ImClamp(cfg_spinner_imperfection / 100.0f, 0.0f, 1.0f);
            const float r_floor = (spinner_elapsed < 0.28f) ? 4.0f : 12.5f;
            const float min_ry = (spinner_elapsed < 0.28f) ? 3.0f : 6.0f;
            const float eff_rad_drift = spinner_rad_drift * spin_env * sp_mess;
            const float rx = (std::max)(r_floor, spinner_cur_r_pf + eff_rad_drift);
            const float ry = ImClamp(rx * asp_cfg, min_ry, rx);

            // Hard invariant: keep true spinner center (256, 192) strictly inside the orbit => 100% full revolution count
            float eff_dx = spinner_center_drift_pf.x * spin_env * sp_mess;
            float eff_dy = spinner_center_drift_pf.y * spin_env * sp_mess;
            const float max_center_off = 0.46f * (std::min)(rx, ry) * circle_stab;
            const float c_len = std::sqrt(eff_dx * eff_dx + eff_dy * eff_dy);
            if (c_len > max_center_off && c_len > 1e-4f)
            {
                const float sc = max_center_off / c_len;
                eff_dx *= sc;
                eff_dy *= sc;
            }

            float local_r_mod = 1.0f + (spinner_shape_p1 * cosf(2.0f * spinner_angle + 0.5f) +
                                        spinner_shape_p2 * sinf(3.0f * spinner_angle - 0.8f)) / (std::max)(spinner_cur_r_pf, 14.0f);
            local_r_mod = ImClamp(local_r_mod, 0.86f, 1.14f);
            const float eff_r_mod = 1.0f + (local_r_mod - 1.0f) * spin_env * sp_mess;

            // Ramp angular velocity smoothly from incoming tangential speed to full RPM
            const float spin_ramp_total = (std::max)(spinner_ramp_dur, spinner_entry_dur * 0.85f);
            const float ramp_frac = smootherstep(spinner_elapsed / spin_ramp_total);
            const float peak_settle = (spinner_elapsed > spin_ramp_total)
                ? (1.0f - 0.06f * smoothstep_unit((spinner_elapsed - spin_ramp_total) / 0.65f))
                : 1.0f;
            const float fatigue = (spinner_elapsed > 2.2f)
                ? (1.0f - ImClamp((spinner_elapsed - 2.2f) * 0.025f, 0.0f, 0.08f))
                : 1.0f;
            const float wrist_rhythm = 1.0f + (0.06f + 0.12f * sp_mess * circle_stab) * cosf(spinner_angle - spinner_fast_axis);
            // Scale angular speed while spiraling in from far away so linear speed stays natural & never lags across center
            const float r_speed_scale = ImClamp(base_r / (std::max)(spinner_cur_r_pf, base_r), 0.30f, 1.0f);
            const float full_omega = spin_dir * omega_target * r_speed_scale * peak_settle * fatigue * wrist_rhythm * ImClamp(1.0f + spinner_rpm_drift * sp_mess, 0.86f, 1.14f);
            const float omega_cur = spinner_entry_omega + (full_omega - spinner_entry_omega) * ramp_frac;

            float tvx = 0.0f;
            float tvy = 0.0f;
            Vector2<float> orbit_pf = center;
            if (cfg_spinner_pattern != 0)
            {
                const float hand_sign = (cfg_aimbot_handedness == 0) ? 1.0f : -1.0f;
                const SpinnerOrbitEval ev = spinner_orbit.step_and_eval(
                    cfg_spinner_pattern,
                    dt,
                    center.x,
                    center.y,
                    spinner_cur_r_pf + eff_rad_drift * (0.25f + 0.75f * sp_mess),
                    asp_cfg,
                    spinner_angle,
                    omega_cur,
                    spin_dir,
                    eff_r_mod,
                    1.0f,
                    hand_sign,
                    next_rand_unit(),
                    cfg_spinner_imperfection);
                orbit_pf = Vector2<float>(ev.x, ev.y);
                tvx = ev.vx;
                tvy = ev.vy;
            }
            else
            {
                const float tilt = spinner_tilt_base + spinner_tilt_drift * spin_env * sp_mess;
                const float ct = cosf(tilt);
                const float st = sinf(tilt);
                const float ca = cosf(spinner_angle);
                const float sa = sinf(spinner_angle);
                const float lx = rx * eff_r_mod * ca;
                const float ly = ry * eff_r_mod * sa;

                const float dlx = -rx * eff_r_mod * sa;
                const float dly = ry * eff_r_mod * ca;
                tvx = (dlx * ct - dly * st) * omega_cur;
                tvy = (dlx * st + dly * ct) * omega_cur;

                orbit_pf = Vector2<float>(
                    center.x + eff_dx + (lx * ct - ly * st),
                    center.y + eff_dy + (lx * st + ly * ct));
            }

            // Exact analytical critically damped residual spring: zero steady-state lag, exact radius, immune to dt spikes
            if (!spinner_err_init)
            {
                spinner_err_pf.x = spinner_cur_pf.x - orbit_pf.x;
                spinner_err_pf.y = spinner_cur_pf.y - orbit_pf.y;
                spinner_verr_pf.x = spinner_vel_pf.x - tvx;
                spinner_verr_pf.y = spinner_vel_pf.y - tvy;
                spinner_err_init = true;
            }
            const float cap_omega = (spinner_elapsed < 0.30f) ? 14.0f : 18.0f;
            const float e_dt = std::exp(-cap_omega * dt);
            const float c1x = spinner_verr_pf.x + cap_omega * spinner_err_pf.x;
            const float c1y = spinner_verr_pf.y + cap_omega * spinner_err_pf.y;
            spinner_err_pf.x = (spinner_err_pf.x + c1x * dt) * e_dt;
            spinner_err_pf.y = (spinner_err_pf.y + c1y * dt) * e_dt;
            spinner_verr_pf.x = (spinner_verr_pf.x - cap_omega * c1x * dt) * e_dt;
            spinner_verr_pf.y = (spinner_verr_pf.y - cap_omega * c1y * dt) * e_dt;
            spinner_cur_pf.x = orbit_pf.x + spinner_err_pf.x;
            spinner_cur_pf.y = orbit_pf.y + spinner_err_pf.y;
            spinner_vel_pf.x = tvx + spinner_verr_pf.x;
            spinner_vel_pf.y = tvy + spinner_verr_pf.y;

            Vector2<float> trem_pf = step_pen_tremor_pf(dt, (0.38f + 0.55f * sp_mess) * circle_stab);
            Vector2<float> out_screen = playfield_to_screen(Vector2<float>(spinner_cur_pf.x + trem_pf.x, spinner_cur_pf.y + trem_pf.y));
            move_aim_cursor(out_screen.x, out_screen.y);

            spinner_angle = wrap_2pi(spinner_angle + omega_cur * dt);

            const float ratio = (playfield_ratio > 0.1f) ? playfield_ratio : 1.0f;
            prev_exit_vel_screen = Vector2<float>(spinner_vel_pf.x * ratio, spinner_vel_pf.y * ratio);
            const Vector2<float> pure_sp_scr = playfield_to_screen(spinner_cur_pf);
            legacy_motion.sync_with_vel(pure_sp_scr.x, pure_sp_scr.y, prev_exit_vel_screen.x, prev_exit_vel_screen.y);
            legacy_phase = CursorPhase::Active;
            const float tlen = std::sqrt(spinner_vel_pf.x * spinner_vel_pf.x + spinner_vel_pf.y * spinner_vel_pf.y);
            if (tlen > 1.0f)
            {
                prev_exit_tangent = Vector2<float>((spinner_vel_pf.x / tlen) * 80.0f, (spinner_vel_pf.y / tlen) * 80.0f);
                has_prev_tangent = true;
            }
        }
    }
}

void aimbot_on_beatmap_load()
{
    if (cfg_aimbot_lock)
    {
        elapsed_lerp = 0;
        path_initialized = false;
        has_prev_tangent = false;
        path_started_in_motion = false;
        cur_close_flow = false;
        cur_stream_sync = false;
        prev_stream_active = false;
        stream_ribbon_active = false;
        has_stream_knot_pos = false;
        prev_exit_vel_screen = Vector2<float>(.0f, .0f);
        settled_wait_time = 0.0f;
        reset_idle_state();
        reset_pen_tremor();
        cur_overshoot_screen = Vector2<float>(.0f, .0f);
        cur_note_lead_jitter_s = (next_rand_unit() - 0.5f) * 0.036f;
        slider_initialized = false;
        spinner_initialized = false;
        spinner_approach_ready = false;
        has_last_aim_pos = false;
        last_aim_update_time = -1.0;
        last_aim_audio_time = INT32_MIN;
        prev_base_target = Vector2<float>(-1e6f, -1e6f);
        legacy_motion.reset(CursorPhase::Intro);
        legacy_phase = CursorPhase::Intro;
    }
}

void aimbot_on_advance_hit_object()
{
    elapsed_lerp = 0;
    path_initialized = false;
    slider_initialized = false;
    spinner_initialized = false;
    spinner_approach_ready = false;
    if (has_idle_anchor)
    {
        const float sp_len = std::sqrt(short_pause_vel.x * short_pause_vel.x + short_pause_vel.y * short_pause_vel.y);
        if (sp_len > 8.0f)
        {
            prev_exit_vel_screen = short_pause_vel;
            prev_exit_tangent = short_pause_vel * 0.22f;
            has_prev_tangent = true;
        }
    }
    has_idle_anchor = false;
    cur_note_lead_jitter_s = (next_rand_unit() - 0.5f) * 0.036f;
}

void update_aimbot_outro_idle(const int32_t audio_time)
{
    if (!cfg_aimbot_lock || !cfg_aimbot_idle_wander)
        return;

    DWORD fg_pid = 0;
    HWND fg_hwnd = GetForegroundWindow();
    bool osu_focused = (fg_hwnd != NULL) && (GetWindowThreadProcessId(fg_hwnd, &fg_pid), fg_pid == GetCurrentProcessId());
    if (ImGui::GetIO().WantCaptureMouse || ImGui::GetIO().WantCaptureKeyboard || !osu_focused)
    {
        has_last_aim_pos = false;
        reset_idle_state();
        last_aim_update_time = -1.0;
        last_aim_audio_time = INT32_MIN;
        return;
    }

    const float rate = get_playback_rate();
    double now = ImGui::GetTime();
    last_aim_update_time = now;
    last_aim_audio_time = audio_time;

    Vector2<float> cursor_pos = has_last_aim_pos ? last_aim_screen_pos : mouse_position();
    Circle dummy_next = {};
    dummy_next.position = Vector2<float>(256.0f, 192.0f);
    dummy_next.start_time = audio_time + 100000;
    dummy_next.end_time = audio_time + 100000;
    was_idling = true;
    update_idle_wander(cursor_pos, dummy_next, audio_time, 100000, 500, rate, now);
}

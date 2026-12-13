#include "legacy/features/aimbot.h"
#include "legacy/hitobject.h"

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

static Vector2<float> last_aim_screen_pos(.0f, .0f);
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
static float cur_path_skew = 0.0f;

static inline float get_wander_speed()
{
    float s = cfg_aimbot_wander_speed;
    if (s < 120.0f) s = 120.0f;
    if (s > 1200.0f) s = 1200.0f;
    return s;
}

enum class IdleBehaviorState
{
    SmoothFlow = 0,
    RestPause,
    GentleDrift,
    WristFidget,
    PreAimApproach
};

static IdleBehaviorState idle_state = IdleBehaviorState::SmoothFlow;
static Vector2<float> idle_pos_pf(256.0f, 192.0f);
static Vector2<float> idle_vel_pf(.0f, .0f);
static Vector2<float> idle_anchor_pf(256.0f, 192.0f);
static Vector2<float> idle_drift_start_pf(256.0f, 192.0f);
static Vector2<float> idle_drift_ctrl_pf(256.0f, 192.0f);
static float idle_state_elapsed = 0.0f;
static float idle_state_duration = 2.0f;
static float idle_flow_phase = 0.0f;
static float idle_flow_subphase = 0.0f;
static float idle_flow_dir = 1.0f;
static float idle_flow_ratio = 1.0f;
static float idle_flow_ratio_target = 1.0f;
static float idle_fatigue_score = 0.0f;
static float idle_fidget_freq = 16.0f;
static float idle_fidget_angle = 0.0f;
static bool idle_preaim_active = false;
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

    const bool is_mouse = (cfg_aimbot_device != 0);
    const bool is_hover = (!is_mouse && cfg_aimbot_pen_grip != 0);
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

    Vector2<float> out((tremor_slow_pf.x + tremor_fast_pf.x) * amp_scale,
                       (tremor_slow_pf.y + tremor_fast_pf.y) * amp_scale);
    const float max_pf = (is_mouse ? 0.65f : (is_hover ? (2.6f * nerve) : 0.90f)) * ((amp_scale > 0.05f) ? amp_scale : 0.05f);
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

// Asymmetric Fitts's-Law ballistic flick tuned for Pen Tablet (Hover/Drag) vs Mouse
static inline float tablet_flick_ease(float t, bool keep_motion)
{
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    const bool is_mouse = (cfg_aimbot_device != 0);
    const bool is_hover = (!is_mouse && cfg_aimbot_pen_grip != 0);
    const float p = is_mouse ? 1.22f : (is_hover ? 1.34f : 1.26f);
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

// Adaptive easing: snappy ballistic pen flick on fast jumps, silky gentle glide on slow approaches
static inline float tablet_adaptive_ease(float raw_t, bool keep_motion, float move_dur_s)
{
    const float fast_e = tablet_flick_ease(raw_t, keep_motion);
    const float glide_blend = ImClamp((move_dur_s - 0.09f) / 0.16f, 0.0f, 1.0f);
    if (glide_blend <= 0.001f)
        return fast_e;
    const float sm = smootherstep(raw_t);
    const float smooth_e = keep_motion ? (0.20f * raw_t + 0.80f * sm) : sm;
    return fast_e + (smooth_e - fast_e) * glide_blend;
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
    const bool is_mouse = (cfg_aimbot_device != 0);
    const bool is_hover = (!is_mouse && cfg_aimbot_pen_grip != 0);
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
    const bool is_mouse = (cfg_aimbot_device != 0);
    const bool is_hover = (!is_mouse && cfg_aimbot_pen_grip != 0);
    const float radius_pf = get_safe_hit_radius_pf();
    const float safe_offset_pf = radius_pf * 0.70f;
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
            target_offset.x = 0.35f * target_offset.x + 0.65f * rx;
            target_offset.y = 0.35f * target_offset.y + 0.65f * ry;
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
                const float max_anchor_err = (std::max)(38.0f, radius_pf * playfield_ratio * 1.25f);
                if (kd_sq <= max_anchor_err * max_anchor_err)
                    anchor_screen = prev_stream_knot_screen;
            }

            const float cur_err_sq = (anchor_screen.x - cursor_pos.x) * (anchor_screen.x - cursor_pos.x) +
                                     (anchor_screen.y - cursor_pos.y) * (anchor_screen.y - cursor_pos.y);
            const float max_err = (std::max)(44.0f, radius_pf * playfield_ratio * 1.45f);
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

    // Fitts's-Law fast baseline + tempo-adaptive smooth glide on slow/relaxed maps controlled by Cursor Delay
    const float variance = 0.93f + 0.14f * next_rand_unit();
    const float ballistic_duration = ImClamp(estimate_ballistic_duration_sec(travel_pf_dist, radius_pf, rate) * variance, 0.045f, 0.26f);

    const float planned_early_ms = (cfg_relax_lock && has_cur && current_beatmap.hit_objects[idx].planned_hit_off_ms < 0)
        ? (-(float)current_beatmap.hit_objects[idx].planned_hit_off_ms / (std::max)(rate, 0.4f))
        : 0.0f;
    const float early_bias_ms = (cfg_relax_lock && cfg_relax_timing_offset < 0.0f) ? (-cfg_relax_timing_offset) : 0.0f;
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
        if (planned_early_ms > 12.0f && margin_ms < planned_early_ms + 8.0f)
            margin_ms = planned_early_ms + 8.0f;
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
            ? ImClamp(cfg_relax_timing_spread * 0.50f + 12.0f + early_bias_ms, 22.0f, 48.0f)
            : ImClamp(26.0f + early_bias_ms, 26.0f, 44.0f);
        if (planned_early_ms > 12.0f && margin_ms < planned_early_ms + 10.0f)
            margin_ms = planned_early_ms + 10.0f;
        const float min_human_dur = (travel_pf_dist > 24.0f) ? ImClamp(travel_pf_dist / 2450.0f, 0.048f, 0.24f) : 0.032f;
        float max_safe_duration = ((float)(time_left_ms - (int32_t)(margin_ms * rate)) / 1000.0f) / rate;
        if (max_safe_duration < min_human_dur)
            max_safe_duration = min_human_dur;

        // On slow/relaxed gaps, let cursor glide continuously toward the circle instead of waiting frozen then jumping
        const float fill_ratio = get_smooth_glide_fill_ratio();
        const float dist_glide_scale = ImClamp(0.45f + travel_pf_dist / 260.0f, 0.45f, 1.0f);
        float smooth_glide_dur = (max_safe_duration > 0.07f) ? ((max_safe_duration - 0.048f) * fill_ratio * dist_glide_scale) : 0.0f;
        if (smooth_glide_dur > 0.76f)
            smooth_glide_dur = 0.76f;
        const float desired_duration = (smooth_glide_dur > ballistic_duration) ? smooth_glide_dur : ballistic_duration;
        active_move_duration = (desired_duration < max_safe_duration) ? desired_duration : max_safe_duration;
        if (active_move_duration < min_human_dur)
            active_move_duration = min_human_dur;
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

        float arc_factor = (cfg_aimbot_arc_strength > 0.0f) ? cfg_aimbot_arc_strength : 0.04f;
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
        if (travel_pf_dist > 6.0f && cfg_aimbot_arc_strength > 0.001f)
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
                const float organic_var = (next_rand_unit() - 0.5f) * (is_arm ? 0.022f : 0.036f);
                const float pivot_bow_scale = is_arm ? 0.58f : (is_mouse ? 0.72f : 0.92f);
                const float max_bow = is_arm ? 0.060f : 0.105f;
                const float bow_ratio = ImClamp((geom_sagitta_ratio * 1.25f * pivot_bow_scale + organic_var) * (arc_factor / 0.12f), -max_bow, max_bow);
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

        // Snap & Bounce micro-overshoot on fast wide flicks (rebounds smoothly toward next circle angle)
        const float overshoot_cfg = ImClamp(cfg_aimbot_overshoot / 100.0f, 0.0f, 1.0f);
        const float fast_flick_scale = 1.0f - ImClamp((active_move_duration - 0.22f) / 0.14f, 0.0f, 1.0f);
        if (!is_spinner_target && overshoot_cfg > 0.01f && fast_flick_scale > 0.05f && travel_pf_dist > 82.0f)
        {
            const float dist_weight = ImClamp((travel_pf_dist - 82.0f) / 210.0f, 0.0f, 1.0f);
            const float turn_boost = (dir_dot < 0.2f) ? (1.0f + (0.2f - dir_dot) * 0.35f) : 1.0f;
            const float style_boost = is_mouse ? 0.65f : (is_hover ? 1.18f : 0.78f);
            const float raw_ov_pf = travel_pf_dist * (0.022f + 0.045f * overshoot_cfg) * dist_weight * turn_boost * style_boost * fast_flick_scale * (0.75f + 0.50f * next_rand_unit());
            const float max_ov_pf = radius_pf * 0.44f;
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

    const bool sync_active = cur_stream_sync && (stream_t1_ms > stream_t0_ms) && (audio_time < stream_t1_ms);
    if (sync_active || (active_move_duration > 0.0f && elapsed_lerp < active_move_duration))
    {
        settled_wait_time = 0.0f;
        elapsed_lerp += frame_dt;
        float raw_t = cur_stream_sync
            ? ImClamp((float)(audio_time - stream_t0_ms) / (float)((stream_t1_ms > stream_t0_ms) ? (stream_t1_ms - stream_t0_ms) : 1), 0.0f, 1.0f)
            : ImClamp(elapsed_lerp / active_move_duration, 0.0f, 1.0f);

        float t;
        if (cur_stream_sync)
            t = raw_t;
        else if (cur_close_flow)
            t = 0.70f * raw_t + 0.30f * tablet_flick_ease(raw_t, true);
        else
            t = eval_human_time_curve(raw_t, path_started_in_motion || (active_move_duration < 0.12f), active_move_duration, cur_path_skew);

        const float t2 = t * t;
        const float t3 = t2 * t;
        const float h00 = 2.0f * t3 - 3.0f * t2 + 1.0f;
        const float h10 = t3 - 2.0f * t2 + t;
        const float h01 = -2.0f * t3 + 3.0f * t2;
        const float h11 = t3 - t2;

        const float tremor_scale = cur_close_flow ? 0.20f : (0.15f + 0.85f * smoothstep_unit(raw_t * raw_t));
        Vector2<float> trem_pf = step_pen_tremor_pf(frame_dt, tremor_scale);
        // Near landing, clamp offset+tremor safely inside current CS radius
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
        const float ov = overshoot_lobe(raw_t);
        const float bn = bounce_next_lobe(raw_t);

        float x = h00 * start_pos.x + h10 * tangent_m0.x + h01 * target_on_screen.x + h11 * tangent_m1.x + cur_overshoot_screen.x * ov + cur_bounce_next_screen.x * bn + trem_screen.x;
        float y = h00 * start_pos.y + h10 * tangent_m0.y + h01 * target_on_screen.y + h11 * tangent_m1.y + cur_overshoot_screen.y * ov + cur_bounce_next_screen.y * bn + trem_screen.y;

        move_aim_cursor(x, y);
    }
    else
    {
        settled_wait_time += frame_dt;
        if (settled_wait_time > 0.04f)
        {
            prev_stream_active = false;
            has_stream_knot_pos = false;
        }
        if (settled_wait_time > 0.08f)
            has_prev_tangent = false;

        Vector2<float> trem_pf = step_pen_tremor_pf(frame_dt, cur_close_flow ? 0.25f : 1.0f);
        float tot_x = target_offset.x + trem_pf.x;
        float tot_y = target_offset.y + trem_pf.y;
        const float tot_len = std::sqrt(tot_x * tot_x + tot_y * tot_y);
        if (tot_len > max_total_pf && tot_len > 1e-4f)
        {
            const float sc = max_total_pf / tot_len;
            tot_x *= sc;
            tot_y *= sc;
        }
        Vector2<float> settled_screen = playfield_to_screen(Vector2<float>(target.x + tot_x, target.y + tot_y));
        move_aim_cursor(settled_screen.x, settled_screen.y);
    }
}

static void reset_idle_state()
{
    was_idling = false;
    wander_initialized = false;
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
    idle_preaim_active = false;
    last_idle_step_time = -1.0;
    idle_vel_pf = Vector2<float>(.0f, .0f);
    short_pause_vel = Vector2<float>(.0f, .0f);
}

// Critically-damped velocity steering in playfield space so state switches never stutter or snap
static inline void steer_idle_to(const Vector2<float> &desired_pos_pf, const Vector2<float> &desired_vel_pf,
                                 float pos_gain, float vel_gain, float max_accel, float max_speed, float dt)
{
    const Vector2<float> pos_err = desired_pos_pf - idle_pos_pf;
    const Vector2<float> target_vel = desired_vel_pf + pos_err * pos_gain;
    Vector2<float> accel = (target_vel - idle_vel_pf) * vel_gain;
    clamp_tangent_length(accel, max_accel);
    idle_vel_pf += accel * dt;
    clamp_tangent_length(idle_vel_pf, max_speed);
    idle_pos_pf += idle_vel_pf * dt;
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

static void setup_idle_state(IdleBehaviorState next_state, float rest_ratio, bool is_entry = false)
{
    idle_state = next_state;
    idle_state_elapsed = 0.0f;

    if (next_state == IdleBehaviorState::SmoothFlow)
    {
        if (is_entry)
        {
            const float dx_c = idle_pos_pf.x - 256.0f;
            const float dy_c = idle_pos_pf.y - 192.0f;
            idle_flow_phase = (dx_c * dx_c + dy_c * dy_c > 16.0f) ? atan2f(dy_c, dx_c) : (next_rand_unit() * 6.2831853f);
            idle_flow_subphase = next_rand_unit() * 6.2831853f;
            const float vel_sq = idle_vel_pf.x * idle_vel_pf.x + idle_vel_pf.y * idle_vel_pf.y;
            if (vel_sq > 100.0f)
            {
                const float swirl = idle_vel_pf.x * (-sinf(idle_flow_phase)) + idle_vel_pf.y * cosf(idle_flow_phase);
                idle_flow_dir = (swirl >= 0.0f) ? 1.0f : -1.0f;
            }
            else
            {
                idle_flow_dir = (next_rand_unit() >= 0.5f) ? 1.0f : -1.0f;
            }
            idle_flow_ratio = (next_rand_unit() < 0.45f) ? 2.0f : 1.0f;
            idle_flow_ratio_target = idle_flow_ratio;
        }
        else
        {
            // Morph gently between wide oval (1:1) and figure-8 (1:2) without breaking flow
            idle_flow_ratio_target = (next_rand_unit() < 0.55f) ? 2.0f : 1.0f;
            if (next_rand_unit() < 0.25f)
                idle_flow_dir = -idle_flow_dir;
        }
        idle_state_duration = 2.0f + next_rand_unit() * 2.2f;
    }
    else if (next_state == IdleBehaviorState::RestPause)
    {
        // Coast forward gently near current location rather than sprinting across the screen to stop
        const Vector2<float> coast = idle_pos_pf + idle_vel_pf * 0.24f;
        idle_anchor_pf.x = ImClamp(0.88f * coast.x + 0.12f * (256.0f + (next_rand_unit() - 0.5f) * 90.0f), 74.0f, 438.0f);
        idle_anchor_pf.y = ImClamp(0.88f * coast.y + 0.12f * (210.0f + (next_rand_unit() - 0.5f) * 80.0f), 70.0f, 326.0f);
        idle_state_duration = 1.10f + next_rand_unit() * (1.00f + 1.15f * rest_ratio);
    }
    else if (next_state == IdleBehaviorState::GentleDrift)
    {
        idle_drift_start_pf = idle_pos_pf;
        const float ang = next_rand_unit() * 6.2831853f;
        const float dist = 95.0f + next_rand_unit() * 125.0f;
        idle_anchor_pf.x = ImClamp(256.0f + (idle_pos_pf.x - 256.0f) * 0.35f + cosf(ang) * dist, 74.0f, 438.0f);
        idle_anchor_pf.y = ImClamp(192.0f + (idle_pos_pf.y - 192.0f) * 0.35f + sinf(ang) * dist * 0.78f, 68.0f, 324.0f);

        const Vector2<float> mid = (idle_drift_start_pf + idle_anchor_pf) * 0.5f;
        const Vector2<float> d = idle_anchor_pf - idle_drift_start_pf;
        const float len = std::sqrt(d.x * d.x + d.y * d.y);
        if (len > 10.0f)
        {
            const float sign = (next_rand_unit() >= 0.5f) ? 1.0f : -1.0f;
            const float bow = len * (0.14f + 0.16f * next_rand_unit()) * sign;
            idle_drift_ctrl_pf.x = ImClamp(mid.x + (-d.y / len) * bow, 56.0f, 456.0f);
            idle_drift_ctrl_pf.y = ImClamp(mid.y + (d.x / len) * bow, 48.0f, 344.0f);
        }
        else
        {
            idle_drift_ctrl_pf = mid;
        }
        idle_state_duration = 1.15f + next_rand_unit() * 1.10f;
    }
    else if (next_state == IdleBehaviorState::WristFidget)
    {
        idle_anchor_pf.x = ImClamp(idle_pos_pf.x + idle_vel_pf.x * 0.08f, 74.0f, 438.0f);
        idle_anchor_pf.y = ImClamp(idle_pos_pf.y + idle_vel_pf.y * 0.08f, 68.0f, 326.0f);
        idle_fidget_freq = 9.5f + next_rand_unit() * 4.0f;
        idle_fidget_angle = next_rand_unit() * 6.2831853f;
        idle_state_duration = 0.55f + next_rand_unit() * 0.45f;
    }
}

static void select_next_idle_state(float rest_ratio, bool is_entry, int32_t total_break_ms)
{
    const int style = ImClamp(cfg_aimbot_idle_style, 0, 2);
    if (style == 1) // Always Move (no rest pauses)
    {
        if (is_entry)
        {
            setup_idle_state(IdleBehaviorState::SmoothFlow, 0.0f, true);
            return;
        }
        const float r = next_rand_unit();
        if (r < 0.65f)
            setup_idle_state(IdleBehaviorState::SmoothFlow, 0.0f);
        else if (r < 0.90f)
            setup_idle_state(IdleBehaviorState::GentleDrift, 0.0f);
        else
            setup_idle_state(IdleBehaviorState::WristFidget, 0.0f);
        return;
    }

    const float effective_rest = (style == 2)
        ? ImClamp(0.45f + 0.50f * rest_ratio + 0.15f * idle_fatigue_score, 0.0f, 0.92f)
        : ImClamp(rest_ratio * (0.55f + 0.85f * idle_fatigue_score), 0.0f, 0.90f);

    if (is_entry)
    {
        // High strain or Mostly Rest style eases smoothly into rest; intro/post-spinner starts moving naturally first
        if (style == 2 && (total_break_ms >= 2200 || idle_fatigue_score > 0.55f) && next_rand_unit() < effective_rest * 0.70f)
            setup_idle_state(IdleBehaviorState::RestPause, effective_rest, true);
        else if ((idle_vel_pf.x * idle_vel_pf.x + idle_vel_pf.y * idle_vel_pf.y) > 400.0f)
            setup_idle_state((next_rand_unit() < 0.72f) ? IdleBehaviorState::SmoothFlow : IdleBehaviorState::GentleDrift, effective_rest, true);
        else if (next_rand_unit() < (0.48f + 0.20f * effective_rest))
            setup_idle_state(IdleBehaviorState::GentleDrift, effective_rest, true);
        else
            setup_idle_state(IdleBehaviorState::SmoothFlow, effective_rest, true);
        return;
    }

    const float r = next_rand_unit();
    if (idle_state == IdleBehaviorState::RestPause)
    {
        // After resting, wake up cleanly into drift, light fidget, or flow (never double-rest back-to-back)
        if (r < 0.62f)
            setup_idle_state(IdleBehaviorState::GentleDrift, effective_rest);
        else if (r < 0.74f)
            setup_idle_state(IdleBehaviorState::WristFidget, effective_rest);
        else
            setup_idle_state(IdleBehaviorState::SmoothFlow, effective_rest);
    }
    else if (idle_state == IdleBehaviorState::WristFidget)
    {
        setup_idle_state((r < effective_rest) ? IdleBehaviorState::RestPause : IdleBehaviorState::GentleDrift, effective_rest);
    }
    else
    {
        if (r < effective_rest)
            setup_idle_state(IdleBehaviorState::RestPause, effective_rest);
        else if (r < effective_rest + 0.10f)
            setup_idle_state(IdleBehaviorState::WristFidget, effective_rest);
        else if (idle_state == IdleBehaviorState::SmoothFlow && next_rand_unit() < 0.40f)
            setup_idle_state(IdleBehaviorState::GentleDrift, effective_rest);
        else
            setup_idle_state(IdleBehaviorState::SmoothFlow, effective_rest);
    }
}

static void update_idle_wander(const Vector2<float> &cursor_pos, const Circle &next_circle, int32_t audio_time,
                               int32_t gap_from_prev_ms, int32_t idle_exit_lead_ms, float rate, double now)
{
    float dt = (last_idle_step_time > 0.0) ? (float)(now - last_idle_step_time) : ImGui::GetIO().DeltaTime;
    last_idle_step_time = now;
    if (dt <= 0.0f) dt = 0.016f;
    if (dt > 0.04f) dt = 0.04f;

    const float speed = get_wander_speed();
    const float rest_ratio = ImClamp(cfg_aimbot_idle_rest_bias / 100.0f, 0.0f, 1.0f);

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

        idle_fatigue_score = estimate_recent_fatigue(rate);
        idle_preaim_active = false;
        select_next_idle_state(rest_ratio, true, gap_from_prev_ms);
        wander_initialized = true;
    }

    // Gently ease flow toward center in the final ~500 ms without hard-freezing at a static anchor
    const float time_to_exit_ms = (float)((next_circle.start_time - idle_exit_lead_ms) - audio_time) / rate;

    idle_state_elapsed += dt;
    if (idle_state_elapsed >= idle_state_duration)
        select_next_idle_state(rest_ratio, false, gap_from_prev_ms);

    if (idle_state == IdleBehaviorState::SmoothFlow)
    {
        const float omega = (speed / 135.0f) * (0.76f + 0.24f * sinf(idle_flow_subphase));
        idle_flow_phase += idle_flow_dir * omega * dt;
        idle_flow_subphase += dt * 0.65f;
        idle_flow_ratio += (idle_flow_ratio_target - idle_flow_ratio) * (1.0f - std::exp(-1.5f * dt));

        float cx = 256.0f + 36.0f * sinf(idle_flow_subphase * 0.43f);
        float cy = 192.0f + 24.0f * cosf(idle_flow_subphase * 0.37f);
        // Always Move style gently centers orbit near break end without knowing hidden note coordinates
        if (time_to_exit_ms > 0.0f && time_to_exit_ms < 550.0f)
        {
            const float center_pull = (1.0f - time_to_exit_ms / 550.0f) * 0.45f;
            cx += (256.0f - cx) * center_pull;
            cy += (192.0f - cy) * center_pull;
        }

        const float rx = 128.0f + 26.0f * sinf(idle_flow_subphase * 0.29f + 0.7f);
        const float ry = 88.0f + 20.0f * cosf(idle_flow_subphase * 0.31f + 1.2f);
        const float th = idle_flow_phase;
        const float th_y = th * idle_flow_ratio + 0.4f * sinf(idle_flow_subphase * 0.5f);

        const float tilt = 0.28f * sinf(idle_flow_subphase * 0.23f);
        const float lx = rx * cosf(th);
        const float ly = ry * sinf(th_y);
        const float ct = cosf(tilt), st = sinf(tilt);
        const Vector2<float> target_pf(cx + lx * ct - ly * st, cy + lx * st + ly * ct);

        const float dth = idle_flow_dir * omega;
        const float dth_y = dth * idle_flow_ratio;
        const float dlx = -rx * sinf(th) * dth;
        const float dly = ry * cosf(th_y) * dth_y;
        const Vector2<float> desired_vel(dlx * ct - dly * st, dlx * st + dly * ct);

        const float blend = smootherstep(idle_state_elapsed / 0.45f);
        steer_idle_to(target_pf, desired_vel, 1.8f + 2.4f * blend, 6.5f + 2.5f * blend, speed * 4.2f, speed * 1.10f, dt);
    }
    else if (idle_state == IdleBehaviorState::RestPause)
    {
        const float breath_x = 1.1f * sinf(idle_state_elapsed * 1.7f + 0.4f) + 0.4f * cosf(idle_state_elapsed * 3.1f) + mouse_drift_pf.x * 0.25f;
        const float breath_y = 1.3f * cosf(idle_state_elapsed * 1.3f + 0.9f) + 0.4f * sinf(idle_state_elapsed * 2.7f) + mouse_drift_pf.y * 0.25f;
        mouse_drift_pf = mouse_drift_pf * std::exp(-2.8f * dt);
        const Vector2<float> rest_target(idle_anchor_pf.x + breath_x, idle_anchor_pf.y + breath_y);
        steer_idle_to(rest_target, Vector2<float>(.0f, .0f), 3.6f, 6.2f, speed * 1.8f, speed * 0.45f, dt);
    }
    else if (idle_state == IdleBehaviorState::GentleDrift)
    {
        const float T = (idle_state_duration > 0.2f) ? idle_state_duration : 1.0f;
        const float u = ImClamp(idle_state_elapsed / T, 0.0f, 1.0f);
        const float s = smootherstep(u);
        const float a = 1.0f - s;
        const Vector2<float> target_pf(
            a * a * idle_drift_start_pf.x + 2.0f * a * s * idle_drift_ctrl_pf.x + s * s * idle_anchor_pf.x,
            a * a * idle_drift_start_pf.y + 2.0f * a * s * idle_drift_ctrl_pf.y + s * s * idle_anchor_pf.y);
        const float ds_dt = (30.0f * u * u * (1.0f - u) * (1.0f - u)) / T;
        const Vector2<float> desired_vel(
            (2.0f * a * (idle_drift_ctrl_pf.x - idle_drift_start_pf.x) + 2.0f * s * (idle_anchor_pf.x - idle_drift_ctrl_pf.x)) * ds_dt,
            (2.0f * a * (idle_drift_ctrl_pf.y - idle_drift_start_pf.y) + 2.0f * s * (idle_anchor_pf.y - idle_drift_ctrl_pf.y)) * ds_dt);
        steer_idle_to(target_pf, desired_vel, 5.5f, 8.5f, speed * 3.2f, speed * 0.60f, dt);
    }
    else if (idle_state == IdleBehaviorState::WristFidget)
    {
        const float T = (idle_state_duration > 0.2f) ? idle_state_duration : 0.6f;
        const float u = ImClamp(idle_state_elapsed / T, 0.0f, 1.0f);
        const float env = sinf(u * 3.14159265f);
        const float amp = 11.0f * env;
        const float ca = cosf(idle_fidget_angle), sa = sinf(idle_fidget_angle);
        const float ph = idle_state_elapsed * idle_fidget_freq;
        const float wx = amp * sinf(ph);
        const float wy = amp * 0.45f * sinf(ph * 2.0f + 0.6f);
        const Vector2<float> target_pf(idle_anchor_pf.x + wx * ca - wy * sa, idle_anchor_pf.y + wx * sa + wy * ca);

        const float dwx = amp * idle_fidget_freq * cosf(ph);
        const float dwy = amp * 0.90f * idle_fidget_freq * cosf(ph * 2.0f + 0.6f);
        const Vector2<float> desired_vel(dwx * ca - dwy * sa, dwx * sa + dwy * ca);
        steer_idle_to(target_pf, desired_vel, 8.5f, 12.0f, speed * 3.8f, speed * 0.72f, dt);
    }
    else // PreAimApproach fallback
    {
        const float hx = 1.4f * sinf(idle_state_elapsed * 2.8f);
        const float hy = 1.4f * cosf(idle_state_elapsed * 2.3f);
        const Vector2<float> target_pf(idle_anchor_pf.x + hx, idle_anchor_pf.y + hy);
        steer_idle_to(target_pf, Vector2<float>(.0f, .0f), 3.4f, 6.2f, speed * 2.8f, speed * 0.58f, dt);
    }

    const float idle_trem_amp = (idle_state == IdleBehaviorState::RestPause)
        ? ((cfg_aimbot_device == 0 && cfg_aimbot_pen_grip != 0) ? 0.75f : 0.40f)
        : 0.28f;
    const Vector2<float> idle_trem = step_pen_tremor_pf(dt, idle_trem_amp);
    idle_pos_pf.x = ImClamp(idle_pos_pf.x, 36.0f, 476.0f);
    idle_pos_pf.y = ImClamp(idle_pos_pf.y, 28.0f, 356.0f);
    Vector2<float> screen_pos = playfield_to_screen(idle_pos_pf + idle_trem);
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
    if (ImGui::GetIO().WantCaptureMouse || !osu_focused)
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
    }
    last_aim_update_time = now;
    last_aim_audio_time = audio_time;

    Vector2<float> cursor_pos = has_last_aim_pos ? last_aim_screen_pos : mouse_position();

    // Start moving smoothly as soon as circle is visibly readable (within Cursor Delay window, never before AR preempt!)
    const float visible_lead_ms = get_visible_lead_ms(rate);
    const float planned_early_s = (cfg_relax_lock && circle.planned_hit_off_ms < 0)
        ? (-(float)circle.planned_hit_off_ms / (1000.0f * (std::max)(rate, 0.4f)))
        : 0.0f;
    const float early_bias_s = (std::max)(
        (cfg_relax_lock && cfg_relax_timing_offset < 0.0f) ? (-cfg_relax_timing_offset / 1000.0f) : 0.0f,
        planned_early_s);
    const float desired_lead_s = ImClamp(get_desired_approach_lead_sec() + early_bias_s + cur_note_lead_jitter_s, 0.24f, 0.90f);
    const float desired_lead_ms = desired_lead_s * 1000.0f * rate;
    int32_t idle_exit_lead_ms = (int32_t)((desired_lead_ms < visible_lead_ms) ? desired_lead_ms : visible_lead_ms);

    int32_t gap_from_prev_ms = 100000;
    bool prev_was_spinner = false;
    if (current_beatmap.ready && current_beatmap.hit_object_idx > 0 && current_beatmap.hit_object_idx < current_beatmap.hit_objects.size())
    {
        const Circle &prev_c = current_beatmap.hit_objects[current_beatmap.hit_object_idx - 1];
        gap_from_prev_ms = circle.start_time - prev_c.end_time;
        prev_was_spinner = (prev_c.type == HitObjectType::Spinner);
    }
    bool is_real_break = (current_beatmap.hit_object_idx == 0) ||
                         (gap_from_prev_ms >= (int32_t)(1200.0f * rate)) ||
                         (prev_was_spinner && gap_from_prev_ms >= (int32_t)(600.0f * rate));

    if (!path_initialized && audio_time < circle.start_time - idle_exit_lead_ms)
    {
        stream_ribbon_active = false;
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
        if (!cfg_aimbot_idle_wander)
        {
            reset_idle_state();
            return;
        }

        // Short rhythm gap (< 1000 ms) between notes: coast smoothly with inertia into organic pen tremor
        if (!has_idle_anchor)
        {
            idle_anchor_pos = cursor_pos;
            short_pause_vel = has_prev_tangent ? (prev_exit_vel_screen * 0.42f) : Vector2<float>(.0f, .0f);
            has_idle_anchor = true;
            idle_anchor_elapsed = 0.0f;
        }
        float dt = ImGui::GetIO().DeltaTime;
        if (dt <= 0.0f || dt > 0.05f) dt = 0.016f;
        idle_anchor_elapsed += dt;
        idle_anchor_pos += short_pause_vel * dt;
        short_pause_vel = short_pause_vel * std::exp(-12.5f * dt);
        float blend = smootherstep(idle_anchor_elapsed / 0.12f);
        Vector2<float> trem_screen = pf_delta_to_screen(step_pen_tremor_pf(dt, 0.95f));
        move_aim_cursor(idle_anchor_pos.x + trem_screen.x * blend, idle_anchor_pos.y + trem_screen.y * blend);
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

    if (was_idling)
    {
        prev_exit_vel_screen = idle_vel_pf * playfield_ratio;
        prev_exit_tangent = prev_exit_vel_screen * 0.25f;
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
                // Approach tangentially onto Spin Radius orbit from current cursor direction
                Vector2<float> cur_pf = screen_to_playfield(cursor_pos);
                const float adx = cur_pf.x - center.x;
                const float ady = cur_pf.y - center.y;
                const float alen = std::sqrt(adx * adx + ady * ady);
                float entry_ang = (alen > 6.0f) ? atan2f(ady, adx) : (next_rand_unit() * TWO_PI);
                entry_ang -= spin_dir * 0.34f;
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

            if (!spinner_initialized)
            {
                // Roll organic pro pen-tablet spin characteristics once per spinner (tilted oval + slight off-center bias)
                const float hand_x = (cfg_aimbot_handedness == 0) ? 1.0f : -1.0f;
                spinner_aspect_base = 0.75f + next_rand_unit() * 0.14f;
                spinner_tilt_base = (cfg_aimbot_handedness == 0)
                    ? (-0.70f + next_rand_unit() * 0.42f)  // Right-handed: -40 to -16 deg
                    : (0.28f + next_rand_unit() * 0.42f);  // Left-handed : +16 to +40 deg
                spinner_fast_axis = spinner_tilt_base + (next_rand_unit() - 0.5f) * 0.60f;
                spinner_ramp_dur = 0.28f + next_rand_unit() * 0.12f;

                spinner_center_bias_pf = Vector2<float>(
                    hand_x * (0.18f + 0.16f * next_rand_unit()) * base_r,
                    (next_rand_unit() - 0.55f) * 0.28f * base_r);
                spinner_center_drift_pf = spinner_center_bias_pf;
                spinner_rad_drift = (next_rand_unit() - 0.5f) * base_r * 0.14f;
                spinner_rpm_drift = 0.0f;
                spinner_tilt_drift = 0.0f;
                spinner_shape_p1 = (next_rand_unit() - 0.5f) * base_r * 0.08f;
                spinner_shape_p2 = (next_rand_unit() - 0.5f) * base_r * 0.08f;

                // Match initial angle & radial distance in the tilted oval frame so Spin Radius expands/contracts spirally with zero snap
                Vector2<float> cur_pf = screen_to_playfield(cursor_pos);
                const float rdx = cur_pf.x - (center.x + spinner_center_drift_pf.x);
                const float rdy = cur_pf.y - (center.y + spinner_center_drift_pf.y);
                const float ct0 = cosf(spinner_tilt_base);
                const float st0 = sinf(spinner_tilt_base);
                const float loc_x = rdx * ct0 + rdy * st0;
                const float loc_y = (-rdx * st0 + rdy * ct0) / spinner_aspect_base;
                spinner_angle = (loc_x * loc_x + loc_y * loc_y > 9.0f) ? atan2f(loc_y, loc_x) : (next_rand_unit() * TWO_PI);

                const float actual_r_pf = std::sqrt(rdx * rdx + rdy * rdy);
                spinner_entry_r_pf = ImClamp(actual_r_pf, 4.0f, (std::max)(base_r * 3.8f, 240.0f));
                spinner_cur_r_pf = spinner_entry_r_pf;

                const float ratio = (playfield_ratio > 0.1f) ? playfield_ratio : 1.0f;
                spinner_vel_pf = has_prev_tangent ? (prev_exit_vel_screen * (1.0f / ratio)) : Vector2<float>(.0f, .0f);
                clamp_tangent_length(spinner_vel_pf, 1400.0f);
                if (has_prev_tangent && actual_r_pf > 6.0f)
                {
                    const float world_ang = atan2f(rdy, rdx);
                    const float tan_v = spinner_vel_pf.x * (-sinf(world_ang)) + spinner_vel_pf.y * cosf(world_ang);
                    spinner_entry_omega = ImClamp(tan_v / actual_r_pf, -omega_target * 0.65f, omega_target * 0.90f);
                }
                else
                {
                    spinner_entry_omega = spin_dir * omega_target * 0.12f;
                }

                const float entry_dist_pf = std::fabs(actual_r_pf - base_r);
                spinner_entry_dur = ImClamp(0.20f + entry_dist_pf / 520.0f, 0.20f, 0.48f);

                spinner_elapsed = 0.0f;
                spinner_entry_screen = cursor_pos;
                spinner_cur_pf = cur_pf;
                spinner_initialized = true;
            }

            spinner_elapsed += dt;

            // Unconditionally stable Ornstein-Uhlenbeck drift on radius, tilt, center, local shape & RPM
            auto step_ou = [dt](float &val, float mean, float theta, float sigma)
            {
                const float e = std::exp(-theta * dt);
                const float s = sigma * std::sqrt((std::max)(0.0f, 1.0f - e * e));
                val = mean + (val - mean) * e + next_rand_normal() * s;
            };
            step_ou(spinner_center_drift_pf.x, spinner_center_bias_pf.x, 1.6f, base_r * 0.16f);
            step_ou(spinner_center_drift_pf.y, spinner_center_bias_pf.y, 1.6f, base_r * 0.16f);
            step_ou(spinner_rad_drift, 0.0f, 2.4f, base_r * 0.13f);
            step_ou(spinner_tilt_drift, 0.0f, 1.5f, 0.15f);
            step_ou(spinner_rpm_drift, 0.0f, 2.0f, 0.065f);
            step_ou(spinner_shape_p1, 0.0f, 3.2f, base_r * 0.07f);
            step_ou(spinner_shape_p2, 0.0f, 3.2f, base_r * 0.07f);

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

            const float rx = (std::max)(12.5f, spinner_cur_r_pf + spinner_rad_drift);
            const float ry = ImClamp(rx * spinner_aspect_base, 12.0f, rx * 0.96f);

            // Hard invariant: keep true spinner center (256, 192) strictly inside the oval => 100% full revolution count
            const float max_center_off = 0.46f * (std::min)(rx, ry);
            const float c_len = std::sqrt(spinner_center_drift_pf.x * spinner_center_drift_pf.x +
                                          spinner_center_drift_pf.y * spinner_center_drift_pf.y);
            if (c_len > max_center_off && c_len > 1e-4f)
            {
                const float sc = max_center_off / c_len;
                spinner_center_drift_pf.x *= sc;
                spinner_center_drift_pf.y *= sc;
            }

            float local_r_mod = 1.0f + (spinner_shape_p1 * cosf(2.0f * spinner_angle + 0.5f) +
                                        spinner_shape_p2 * sinf(3.0f * spinner_angle - 0.8f)) / (std::max)(spinner_cur_r_pf, 14.0f);
            local_r_mod = ImClamp(local_r_mod, 0.86f, 1.14f);

            const float tilt = spinner_tilt_base + spinner_tilt_drift;
            const float ct = cosf(tilt);
            const float st = sinf(tilt);
            const float lx = rx * local_r_mod * cosf(spinner_angle);
            const float ly = ry * local_r_mod * sinf(spinner_angle);

            // Ramp angular velocity smoothly from incoming tangential speed to full RPM
            const float spin_ramp_total = (std::max)(spinner_ramp_dur, spinner_entry_dur * 0.85f);
            const float ramp_frac = smootherstep(spinner_elapsed / spin_ramp_total);
            const float peak_settle = (spinner_elapsed > spin_ramp_total)
                ? (1.0f - 0.06f * smoothstep_unit((spinner_elapsed - spin_ramp_total) / 0.65f))
                : 1.0f;
            const float fatigue = (spinner_elapsed > 2.2f)
                ? (1.0f - ImClamp((spinner_elapsed - 2.2f) * 0.025f, 0.0f, 0.08f))
                : 1.0f;
            const float wrist_rhythm = 1.0f + 0.13f * cosf(spinner_angle - spinner_fast_axis);
            const float full_omega = spin_dir * omega_target * peak_settle * fatigue * wrist_rhythm * ImClamp(1.0f + spinner_rpm_drift, 0.86f, 1.14f);
            const float omega_cur = spinner_entry_omega + (full_omega - spinner_entry_omega) * ramp_frac;

            const float dlx = -rx * sinf(spinner_angle);
            const float dly = ry * cosf(spinner_angle);
            const float tvx = (dlx * ct - dly * st) * omega_cur;
            const float tvy = (dlx * st + dly * ct) * omega_cur;

            const Vector2<float> orbit_pf(
                center.x + spinner_center_drift_pf.x + (lx * ct - ly * st),
                center.y + spinner_center_drift_pf.y + (lx * st + ly * ct));

            // Critically damped orbital spring capture guarantees zero straight-line yank or snap on spinner entry
            const float cap_omega = 22.0f;
            const float cap_zeta = 0.96f;
            const float cap_sdt = dt * 0.5f;
            for (int s = 0; s < 2; ++s)
            {
                const float ax = cap_omega * cap_omega * (orbit_pf.x - spinner_cur_pf.x) - 2.0f * cap_zeta * cap_omega * (spinner_vel_pf.x - tvx);
                const float ay = cap_omega * cap_omega * (orbit_pf.y - spinner_cur_pf.y) - 2.0f * cap_zeta * cap_omega * (spinner_vel_pf.y - tvy);
                spinner_vel_pf.x += ax * cap_sdt;
                spinner_vel_pf.y += ay * cap_sdt;
                spinner_cur_pf.x += spinner_vel_pf.x * cap_sdt;
                spinner_cur_pf.y += spinner_vel_pf.y * cap_sdt;
            }

            Vector2<float> trem_pf = step_pen_tremor_pf(dt, 0.42f);
            Vector2<float> out_screen = playfield_to_screen(Vector2<float>(spinner_cur_pf.x + trem_pf.x, spinner_cur_pf.y + trem_pf.y));
            move_aim_cursor(out_screen.x, out_screen.y);

            spinner_angle += omega_cur * dt;
            if (spinner_angle >= TWO_PI)
                spinner_angle -= TWO_PI;
            else if (spinner_angle < 0.0f)
                spinner_angle += TWO_PI;

            const float ratio = (playfield_ratio > 0.1f) ? playfield_ratio : 1.0f;
            prev_exit_vel_screen = Vector2<float>(spinner_vel_pf.x * ratio, spinner_vel_pf.y * ratio);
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
    if (ImGui::GetIO().WantCaptureMouse || !osu_focused)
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

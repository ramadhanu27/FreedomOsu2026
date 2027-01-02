#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

enum class CursorPhase : int
{
    Intro = 0,      // Before first hit object enters readable approach window
    Break = 1,      // Gap >= 1500 ms (scaled by playback rate)
    ShortPause = 2, // Gap < 1500 ms between active objects
    Active = 3      // Approaching/tracking Circle, Stream, Slider, or Spinner
};

constexpr double CURSOR_BREAK_THRESHOLD_MS = 1500.0;

inline CursorPhase classify_cursor_phase(bool is_first_object, double gap_ms, double rate)
{
    if (is_first_object)
        return CursorPhase::Intro;
    const double eff_rate = (rate >= 0.25 && rate <= 4.0) ? rate : 1.0;
    if (gap_ms >= CURSOR_BREAK_THRESHOLD_MS * eff_rate)
        return CursorPhase::Break;
    return CursorPhase::ShortPause;
}

struct CursorMotionParams
{
    float safe_bow_ratio = 0.0f;      // Bounded curvature sagitta ratio
    float safe_offset_max = 0.0f;     // Safe max offset (same units as radius)
    float safe_overshoot_max = 0.0f;  // Safe max overshoot magnitude (same units as radius)
    float safe_overshoot_gain = 0.0f; // Soft-compressed overshoot gain [0..1]
    float max_speed = 0.0f;           // Safety speed ceiling (units/sec)
};

// Soft-compress extreme slider values so maxed configs stay smooth and human-like
// without modifying the user's config.ini file.
inline CursorMotionParams sanitize_cursor_params(
    float raw_arc_strength,
    float raw_overshoot_pct,
    float raw_offset_units,
    float radius_units,
    bool is_arm,
    bool is_mouse,
    bool is_hover,
    float scale)
{
    CursorMotionParams p;
    const float sc = (scale > 0.2f) ? scale : 1.0f;
    const float rad = (radius_units > 6.0f * sc) ? radius_units : (6.0f * sc);

    // Soft-compress arc strength (tanh roll-off so 0.25 feels smooth instead of a crescent hook)
    const float arc_in = (raw_arc_strength > 0.0f) ? (raw_arc_strength < 0.5f ? raw_arc_strength : 0.5f) : 0.0f;
    const float arc_norm = std::tanh(arc_in / 0.14f);
    const float max_bow = is_arm ? 0.048f : (is_mouse ? 0.062f : 0.082f);
    p.safe_bow_ratio = arc_norm * max_bow;

    // Keep random landing offset comfortably inside the CS radius
    const float safe_rad_cap = rad * 0.58f;
    const float off_in = (raw_offset_units > 0.0f) ? raw_offset_units : 0.0f;
    p.safe_offset_max = (off_in < safe_rad_cap) ? off_in : safe_rad_cap;

    // Soft-compress overshoot so 100% never whips abruptly at the circle edge
    const float ov_in = (raw_overshoot_pct > 0.0f) ? (raw_overshoot_pct < 100.0f ? raw_overshoot_pct * 0.01f : 1.0f) : 0.0f;
    const float grip_mul = is_mouse ? 0.65f : (is_hover ? 0.92f : 0.76f);
    p.safe_overshoot_gain = std::tanh(ov_in * 1.15f) * 0.86f * grip_mul;
    p.safe_overshoot_max = rad * 0.32f;

    p.max_speed = 3600.0f * sc;
    return p;
}

// Minimum-jerk quintic progress s(t) with smooth asymmetric velocity skew (faster launch, gentler tail).
// Strictly monotonic with s(0)=0, s(1)=1, and natural bell-shaped velocity (never flat linear).
inline void eval_human_quintic(float raw_t, float skew, bool keep_motion, float &out_s, float &out_ds_dt)
{
    if (raw_t <= 0.0f)
    {
        out_s = 0.0f;
        out_ds_dt = keep_motion ? 0.35f : 0.0f;
        return;
    }
    if (raw_t >= 1.0f)
    {
        out_s = 1.0f;
        out_ds_dt = keep_motion ? 0.35f : 0.0f;
        return;
    }

    // Mild monotonic time warp: p < 1 shifts velocity peak slightly earlier (~40-46% of stroke)
    const float p = (std::max)(0.76f, (std::min)(1.06f, (keep_motion ? 0.92f : 0.86f) - skew * 0.28f));
    const float u = std::pow(raw_t, p);
    const float du = p * std::pow(raw_t, p - 1.0f);

    const float u2 = u * u;
    const float u3 = u2 * u;
    const float q = u3 * (10.0f + u * (-15.0f + 6.0f * u));
    const float dq_du = 30.0f * u2 * (1.0f - u) * (1.0f - u);

    if (keep_motion)
    {
        // Gentle non-zero velocity floor at endpoints when chaining circles closely (still strongly bell-shaped)
        const float blend_lin = 0.16f;
        out_s = (1.0f - blend_lin) * q + blend_lin * raw_t;
        out_ds_dt = (1.0f - blend_lin) * (dq_du * du) + blend_lin;
    }
    else
    {
        out_s = q;
        out_ds_dt = dq_du * du;
    }
}

// Compute smooth minimum-jerk reference position and velocity along a curved stroke from
// (x0, y0) with start tangent (m0x, m0y) to (x1, y1) with end tangent (m1x, m1y).
inline void eval_hermite_stroke(
    float start_x, float start_y,
    float m0x, float m0y,
    float target_x, float target_y,
    float m1x, float m1y,
    float s, float ds_dt,
    float duration_s,
    float &out_x, float &out_y,
    float &out_vx, float &out_vy)
{
    const float s2 = s * s;
    const float s3 = s2 * s;
    const float h00 = 2.0f * s3 - 3.0f * s2 + 1.0f;
    const float h10 = s3 - 2.0f * s2 + s;
    const float h01 = -2.0f * s3 + 3.0f * s2;
    const float h11 = s3 - s2;

    out_x = h00 * start_x + h10 * m0x + h01 * target_x + h11 * m1x;
    out_y = h00 * start_y + h10 * m0y + h01 * target_y + h11 * m1y;

    const float inv_dur = (duration_s > 0.008f) ? (1.0f / duration_s) : (1.0f / 0.008f);
    const float dh00 = 6.0f * s2 - 6.0f * s;
    const float dh10 = 3.0f * s2 - 4.0f * s + 1.0f;
    const float dh01 = -6.0f * s2 + 6.0f * s;
    const float dh11 = 3.0f * s2 - 2.0f * s;

    out_vx = (dh00 * start_x + dh10 * m0x + dh01 * target_x + dh11 * m1x) * ds_dt * inv_dur;
    out_vy = (dh00 * start_y + dh10 * m0y + dh01 * target_y + dh11 * m1y) * ds_dt * inv_dur;
}

// Persistent velocity-continuous tracker shared by osu!lazer and osu!legacy.
// Uses an exact analytical critically-damped residual spring so position and velocity remain
// C1-continuous across circle spawns, arrivals, short pauses, and frame-rate spikes.
struct CursorMotionEngine
{
    float pos_x = 0.0f;
    float pos_y = 0.0f;
    float vel_x = 0.0f;
    float vel_y = 0.0f;
    CursorPhase phase = CursorPhase::Intro;
    bool initialized = false;

    inline void sync(float x, float y)
    {
        pos_x = x;
        pos_y = y;
        vel_x = 0.0f;
        vel_y = 0.0f;
        initialized = true;
    }

    inline void sync_with_vel(float x, float y, float vx, float vy)
    {
        pos_x = x;
        pos_y = y;
        vel_x = vx;
        vel_y = vy;
        initialized = true;
    }

    inline void reset(CursorPhase initial_phase = CursorPhase::Intro)
    {
        vel_x = 0.0f;
        vel_y = 0.0f;
        phase = initial_phase;
        initialized = false;
    }

    // Hold completely stationary (Intro / Break when Idle Wander is OFF)
    inline void step_hold_stable(float x, float y, CursorPhase hold_phase)
    {
        pos_x = x;
        pos_y = y;
        vel_x = 0.0f;
        vel_y = 0.0f;
        phase = hold_phase;
        initialized = true;
    }

    // Gentle inertia deceleration during ShortPause (< 1500 ms) — no abrupt stop, no random drift
    inline void step_short_pause(float dt, float min_x, float max_x, float min_y, float max_y)
    {
        phase = CursorPhase::ShortPause;
        if (!initialized)
            return;
        const float safe_dt = (dt > 0.0f) ? ((dt < 0.05f) ? dt : 0.05f) : 0.0f;
        if (safe_dt <= 0.0f)
            return;

        const float drag = 5.5f;
        const float e = std::exp(-drag * safe_dt);
        // Integrate exact exponential velocity decay so step distance is framerate-independent
        const float step_scale = (1.0f - e) / drag;
        pos_x += vel_x * step_scale;
        pos_y += vel_y * step_scale;
        vel_x *= e;
        vel_y *= e;

        if (max_x > min_x)
        {
            if (pos_x < min_x) { pos_x = min_x; vel_x = 0.0f; }
            else if (pos_x > max_x) { pos_x = max_x; vel_x = 0.0f; }
        }
        if (max_y > min_y)
        {
            if (pos_y < min_y) { pos_y = min_y; vel_y = 0.0f; }
            else if (pos_y > max_y) { pos_y = max_y; vel_y = 0.0f; }
        }

        if (vel_x * vel_x + vel_y * vel_y < 4.0f)
        {
            vel_x = 0.0f;
            vel_y = 0.0f;
        }
    }

    // Strip backward velocity opposing the new circle direction (e.g. exiting Idle Wander or Spinner)
    // and retain only a smooth aligned fraction so the cursor never whips backwards.
    inline void damp_velocity_toward(float dir_x, float dir_y, float retain_forward, float retain_lateral, float max_speed)
    {
        const float d_len = std::sqrt(dir_x * dir_x + dir_y * dir_y);
        if (d_len <= 1.0e-4f)
        {
            vel_x *= retain_lateral;
            vel_y *= retain_lateral;
            return;
        }
        const float ux = dir_x / d_len;
        const float uy = dir_y / d_len;
        const float nx = -uy;
        const float ny = ux;

        float v_par = vel_x * ux + vel_y * uy;
        float v_lat = vel_x * nx + vel_y * ny;
        // Never carry opposing momentum backwards into the new target
        v_par = (v_par > 0.0f) ? (v_par * retain_forward) : 0.0f;
        v_lat *= retain_lateral;

        vel_x = ux * v_par + nx * v_lat;
        vel_y = uy * v_par + ny * v_lat;

        const float spd_sq = vel_x * vel_x + vel_y * vel_y;
        if (max_speed > 0.0f && spd_sq > max_speed * max_speed)
        {
            const float sc = max_speed / std::sqrt(spd_sq);
            vel_x *= sc;
            vel_y *= sc;
        }
    }

    // Track a smooth reference (pos, vel) with substepped critically-damped PD dynamics.
    // Feedforward ref_vel gives zero steady-state lag while strictly preventing the backward
    // start-of-stroke twitch caused by sudden reference acceleration in homogeneous residual form.
    inline void step_track_reference(
        float ref_x, float ref_y,
        float ref_vx, float ref_vy,
        float omega, float dt,
        float max_speed = 0.0f)
    {
        phase = CursorPhase::Active;
        if (!initialized)
        {
            sync_with_vel(ref_x, ref_y, ref_vx, ref_vy);
            return;
        }
        const float safe_dt = (dt > 0.0f) ? ((dt < 0.05f) ? dt : 0.05f) : 0.0f;
        if (safe_dt <= 0.0f)
            return;

        const float w = (omega > 4.0f) ? omega : 4.0f;
        const float w2 = w * w;
        const float damp = 2.0f * w;

        // Guarantee w * sdt <= 0.25 for rock-solid critical damping at any framerate or dt spike
        const int substeps = (std::max)(1, (std::min)(16, (int)std::ceil((w * safe_dt) / 0.25f)));
        const float sdt = safe_dt / (float)substeps;
        const float start_x = pos_x;
        const float start_y = pos_y;

        float x = pos_x;
        float y = pos_y;
        float vx = vel_x;
        float vy = vel_y;

        for (int i = 0; i < substeps; ++i)
        {
            const float ax = w2 * (ref_x - x) + damp * (ref_vx - vx);
            const float ay = w2 * (ref_y - y) + damp * (ref_vy - vy);
            vx += ax * sdt;
            vy += ay * sdt;
            if (max_speed > 0.0f)
            {
                const float spd_sq = vx * vx + vy * vy;
                if (spd_sq > max_speed * max_speed)
                {
                    const float sc = max_speed / std::sqrt(spd_sq);
                    vx *= sc;
                    vy *= sc;
                }
            }
            x += vx * sdt;
            y += vy * sdt;
        }

        if (max_speed > 0.0f)
        {
            const float dx = x - start_x;
            const float dy = y - start_y;
            const float max_step = max_speed * safe_dt;
            const float step_sq = dx * dx + dy * dy;
            if (step_sq > max_step * max_step && step_sq > 1.0e-6f)
            {
                const float sc = max_step / std::sqrt(step_sq);
                x = start_x + dx * sc;
                y = start_y + dy * sc;
                vx = (x - start_x) / safe_dt;
                vy = (y - start_y) / safe_dt;
            }
        }

        pos_x = x;
        pos_y = y;
        vel_x = vx;
        vel_y = vy;
    }

    // Smoothly settle onto a resting target offset (replaces hard snap-to-target settled branches)
    inline void step_settle(float goal_x, float goal_y, float omega, float dt, float max_speed = 0.0f)
    {
        step_track_reference(goal_x, goal_y, 0.0f, 0.0f, omega, dt, max_speed);
    }
};

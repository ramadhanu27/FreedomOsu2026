#pragma once

#include "imgui.h"
#include "imgui_internal.h"

#include <cmath>
#include <cstdint>

enum class IdleBotMode : int
{
    RoamingOrbit = 0,
    FreehandTour = 1,
    AirJumps = 2,
    QuickSpinSwirl = 3,
    HesitationCurve = 4,
    MicroWiggle = 5,
    OrganicRest = 6
};

struct IdleBotEngine
{
    static constexpr float PF_W = 512.0f;
    static constexpr float PF_H = 384.0f;
    static constexpr float TWO_PI = 6.28318530718f;

    uint32_t rng = 0xA341316Cu;
    bool initialized = false;

    IdleBotMode mode = IdleBotMode::FreehandTour;
    int prev_mode = -1;
    int prev2_mode = -1;
    int last_quadrant = -1;

    float pos_x = 256.0f;
    float pos_y = 192.0f;
    float vel_x = 0.0f;
    float vel_y = 0.0f;

    float elapsed = 0.0f;
    float duration = 1.6f;
    float session_sec = 0.0f;
    float fatigue = 0.0f;

    // Shared / RoamingOrbit / QuickSpinSwirl state
    float anchor_x = 256.0f;
    float anchor_y = 192.0f;
    float drift_goal_x = 256.0f;
    float drift_goal_y = 192.0f;
    float phase = 0.0f;
    float subphase = 0.0f;
    float dir = 1.0f;
    float orbit_rx = 90.0f;
    float orbit_ry = 70.0f;
    float orbit_ratio = 1.0f;
    float orbit_ratio_tgt = 1.0f;
    float orbit_tilt = 0.0f;
    float spin_omega = 10.0f;

    // Multi-waypoint Catmull-Rom & AirJumps state (max 6 points)
    static constexpr int MAX_WAYPOINTS = 6;
    float wp_x[MAX_WAYPOINTS] = {};
    float wp_y[MAX_WAYPOINTS] = {};
    float wp_bow[MAX_WAYPOINTS] = {};
    float wp_leg_dur[MAX_WAYPOINTS] = {};
    float wp_hold_dur[MAX_WAYPOINTS] = {};
    int wp_count = 0;

    // Hesitation S-turn control points
    float hes_p0x = 0.0f, hes_p0y = 0.0f;
    float hes_p1x = 0.0f, hes_p1y = 0.0f;
    float hes_p2x = 0.0f, hes_p2y = 0.0f;
    float hes_p3x = 0.0f, hes_p3y = 0.0f;

    // MicroWiggle
    float wig_freq = 10.0f;
    float wig_amp = 10.0f;

    inline float rand01()
    {
        uint32_t x = rng;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        rng = x ? x : 0x9E3779B9u;
        return (float)(rng & 0x00FFFFFFu) / (float)0x01000000u;
    }

    inline float rand_range(float lo, float hi)
    {
        return lo + (hi - lo) * rand01();
    }

    void reset()
    {
        initialized = false;
        prev_mode = -1;
        prev2_mode = -1;
        last_quadrant = -1;
        vel_x = 0.0f;
        vel_y = 0.0f;
        elapsed = 0.0f;
        session_sec = 0.0f;
    }

    void pick_zone_point(float &ox, float &oy, bool avoid_last_quad, float margin_x = 68.0f, float margin_y = 54.0f)
    {
        int q = (int)(rand01() * 4.0f) & 3;
        if (avoid_last_quad && q == last_quadrant)
            q = (q + 1 + (int)(rand01() * 3.0f)) & 3;
        last_quadrant = q;

        const float min_x = margin_x;
        const float max_x = PF_W - margin_x;
        const float min_y = margin_y;
        const float max_y = PF_H - margin_y;
        const float mid_x = 256.0f + rand_range(-24.0f, 24.0f);
        const float mid_y = 192.0f + rand_range(-20.0f, 20.0f);

        const float lx = (q & 1) ? rand_range(mid_x + 12.0f, max_x) : rand_range(min_x, mid_x - 12.0f);
        const float ly = (q & 2) ? rand_range(mid_y + 10.0f, max_y) : rand_range(min_y, mid_y - 10.0f);
        ox = ImClamp(lx, min_x, max_x);
        oy = ImClamp(ly, min_y, max_y);
    }

    void seed_entry(float px, float py, float vx, float vy, int style, float speed_pf, float rest_ratio, float fatigue_in, uint32_t entropy = 0u)
    {
        if (entropy != 0u)
            rng ^= entropy;
        if (rng == 0u)
            rng = 0xA341316Cu;

        pos_x = ImClamp(px, 40.0f, PF_W - 40.0f);
        pos_y = ImClamp(py, 32.0f, PF_H - 32.0f);
        vel_x = vx;
        vel_y = vy;
        const float vlen = sqrtf(vel_x * vel_x + vel_y * vel_y);
        const float max_v = ImMax(speed_pf * 1.15f, 180.0f);
        if (vlen > max_v && vlen > 1.0e-4f)
        {
            vel_x *= max_v / vlen;
            vel_y *= max_v / vlen;
        }
        fatigue = ImClamp(fatigue_in, 0.0f, 1.0f);
        session_sec = 0.0f;
        prev_mode = -1;
        prev2_mode = -1;
        select_next_mode(style, speed_pf, rest_ratio, true);
        initialized = true;
    }

    void select_next_mode(int style, float speed_pf, float rest_ratio, bool is_entry)
    {
        const float clamped_spd = ImClamp(speed_pf, 120.0f, 1200.0f);
        const float spd_norm = ImClamp(clamped_spd / 460.0f, 0.45f, 2.1f);
        const bool has_swirl_vel = (vel_x * vel_x + vel_y * vel_y) > 400.0f;

        float eff_rest = 0.0f;
        if (style == 0) eff_rest = ImClamp(rest_ratio * (0.45f + 0.55f * fatigue), 0.0f, 0.78f);
        else if (style == 2) eff_rest = ImClamp(0.42f + 0.48f * rest_ratio, 0.0f, 0.88f);
        else if (style == 3) eff_rest = ImClamp(rest_ratio * 0.22f, 0.0f, 0.28f);

        // Weighted procedural selection across 7 behaviors (Markov anti-repetition)
        float w[7] = { 1.0f, 1.4f, 1.1f, 0.85f, 1.05f, 0.55f, 0.0f };
        if (style == 1) // Always Move
        {
            w[0] = 1.15f; w[1] = 1.55f; w[2] = 1.20f; w[3] = 0.95f; w[4] = 1.10f; w[5] = 0.50f; w[6] = 0.0f;
        }
        else if (style == 2) // Chill / Mostly Rest
        {
            w[0] = 0.75f; w[1] = 1.05f; w[2] = 0.35f; w[3] = 0.30f; w[4] = 0.80f; w[5] = 0.45f; w[6] = eff_rest * 4.2f;
        }
        else if (style == 3) // Playful (Jumps & Swirls)
        {
            w[0] = 0.80f; w[1] = 1.35f; w[2] = 2.10f; w[3] = 1.55f; w[4] = 1.25f; w[5] = 0.65f; w[6] = eff_rest * 1.1f;
        }
        else // 0: Adaptive (Bot Mix)
        {
            w[6] = eff_rest * 2.8f;
        }

        if (is_entry)
        {
            if (style != 2)
                w[6] = 0.0f; // Never freeze dead immediately upon entering intro/break
            if (has_swirl_vel)
            {
                w[0] *= 1.45f;
                w[3] *= 1.50f;
                w[1] *= 1.30f;
            }
        }

        // Prevent immediate repeats and penalize 2-step repeats
        if (prev_mode >= 0 && prev_mode < 7)
            w[prev_mode] = 0.0f;
        if (prev2_mode >= 0 && prev2_mode < 7)
            w[prev2_mode] *= 0.25f;

        float total_w = 0.0f;
        for (int i = 0; i < 7; ++i)
            total_w += w[i];

        int chosen = 1;
        if (total_w > 1.0e-4f)
        {
            float pick = rand01() * total_w;
            float acc = 0.0f;
            for (int i = 0; i < 7; ++i)
            {
                acc += w[i];
                if (pick <= acc)
                {
                    chosen = i;
                    break;
                }
            }
        }

        prev2_mode = prev_mode;
        prev_mode = (int)mode;
        mode = (IdleBotMode)chosen;
        elapsed = 0.0f;

        if (mode == IdleBotMode::RoamingOrbit)
        {
            pick_zone_point(anchor_x, anchor_y, false, 115.0f, 92.0f);
            pick_zone_point(drift_goal_x, drift_goal_y, true, 120.0f, 96.0f);
            orbit_rx = rand_range(46.0f, 142.0f);
            orbit_ry = rand_range(38.0f, 112.0f);
            orbit_tilt = rand_range(-0.9f, 0.9f);
            orbit_ratio = (rand01() < 0.45f) ? rand_range(1.65f, 2.20f) : rand_range(0.78f, 1.22f);
            orbit_ratio_tgt = (rand01() < 0.45f) ? rand_range(1.75f, 2.15f) : rand_range(0.82f, 1.18f);
            subphase = rand_range(0.0f, TWO_PI);

            const float dx = pos_x - anchor_x;
            const float dy = pos_y - anchor_y;
            phase = (dx * dx + dy * dy > 25.0f) ? atan2f(dy, dx) : rand_range(0.0f, TWO_PI);
            if (has_swirl_vel)
            {
                const float swirl = vel_x * (-sinf(phase)) + vel_y * cosf(phase);
                dir = (swirl >= 0.0f) ? 1.0f : -1.0f;
            }
            else
            {
                dir = (rand01() >= 0.5f) ? 1.0f : -1.0f;
            }
            duration = rand_range(1.7f, 3.3f);
        }
        else if (mode == IdleBotMode::FreehandTour)
        {
            const int n_pts = 3 + (int)(rand01() * 2.99f); // 3..5 legs (4..6 control points)
            wp_count = n_pts + 1;
            wp_x[0] = pos_x;
            wp_y[0] = pos_y;
            float total_len = 0.0f;
            for (int i = 1; i < wp_count; ++i)
            {
                pick_zone_point(wp_x[i], wp_y[i], true, 64.0f, 52.0f);
                const float dx = wp_x[i] - wp_x[i - 1];
                const float dy = wp_y[i] - wp_y[i - 1];
                total_len += sqrtf(dx * dx + dy * dy);
            }
            const float avg_spd = clamped_spd * rand_range(0.58f, 0.92f);
            duration = ImClamp(total_len / ImMax(avg_spd, 120.0f), 1.35f, 3.60f);
            subphase = rand_range(0.0f, TWO_PI);
        }
        else if (mode == IdleBotMode::AirJumps)
        {
            const int n_jumps = 2 + (int)(rand01() * 3.5f); // 2..5 phantom jumps
            wp_count = n_jumps + 1;
            wp_x[0] = pos_x;
            wp_y[0] = pos_y;
            float sum_t = 0.0f;
            for (int i = 1; i < wp_count; ++i)
            {
                // Pick playful jump distance (70..230 pf) inside safe playfield
                float tx = 256.0f, ty = 192.0f;
                for (int tries = 0; tries < 4; ++tries)
                {
                    pick_zone_point(tx, ty, true, 62.0f, 50.0f);
                    const float dx = tx - wp_x[i - 1];
                    const float dy = ty - wp_y[i - 1];
                    const float d = sqrtf(dx * dx + dy * dy);
                    if (d >= 70.0f && d <= 265.0f)
                        break;
                }
                wp_x[i] = tx;
                wp_y[i] = ty;
                const float dx = tx - wp_x[i - 1];
                const float dy = ty - wp_y[i - 1];
                const float d = sqrtf(dx * dx + dy * dy);
                wp_bow[i] = rand_range(-0.13f, 0.13f);
                const float flick_t = ImClamp((0.14f + d / (1050.0f * spd_norm)) * rand_range(0.85f, 1.22f), 0.14f, 0.36f);
                const float tap_pause = rand_range(0.05f, 0.22f);
                wp_leg_dur[i] = flick_t;
                wp_hold_dur[i] = tap_pause;
                sum_t += flick_t + tap_pause;
            }
            duration = ImClamp(sum_t, 0.55f, 2.80f);
        }
        else if (mode == IdleBotMode::QuickSpinSwirl)
        {
            orbit_rx = rand_range(20.0f, 52.0f);
            orbit_ry = orbit_rx * rand_range(0.74f, 0.94f);
            orbit_tilt = rand_range(-0.85f, 0.85f);
            const float ang_off = rand_range(0.0f, TWO_PI);
            anchor_x = ImClamp(pos_x + cosf(ang_off) * orbit_rx * 0.7f, 88.0f, PF_W - 88.0f);
            anchor_y = ImClamp(pos_y + sinf(ang_off) * orbit_ry * 0.7f, 72.0f, PF_H - 72.0f);
            phase = atan2f(pos_y - anchor_y, pos_x - anchor_x);
            dir = (rand01() >= 0.5f) ? 1.0f : -1.0f;
            spin_omega = rand_range(9.0f, 17.5f) * ImClamp(0.65f + 0.35f * spd_norm, 0.65f, 1.35f);
            const float revs = rand_range(1.3f, 2.8f);
            duration = ImClamp((revs * TWO_PI) / spin_omega, 0.65f, 1.75f);
            subphase = rand_range(0.0f, TWO_PI);
        }
        else if (mode == IdleBotMode::HesitationCurve)
        {
            hes_p0x = pos_x;
            hes_p0y = pos_y;
            float mid_x = 256.0f, mid_y = 192.0f;
            pick_zone_point(mid_x, mid_y, false, 78.0f, 64.0f);
            pick_zone_point(hes_p3x, hes_p3y, true, 66.0f, 54.0f);
            // Pull first control point toward one quadrant and second toward a different turn
            hes_p1x = ImClamp(pos_x + (mid_x - pos_x) * rand_range(0.75f, 1.15f), 52.0f, PF_W - 52.0f);
            hes_p1y = ImClamp(pos_y + (mid_y - pos_y) * rand_range(0.75f, 1.15f), 44.0f, PF_H - 44.0f);
            hes_p2x = ImClamp(hes_p3x + (mid_x - hes_p3x) * rand_range(0.45f, 0.90f), 52.0f, PF_W - 52.0f);
            hes_p2y = ImClamp(hes_p3y + (mid_y - hes_p3y) * rand_range(0.45f, 0.90f), 44.0f, PF_H - 44.0f);
            duration = rand_range(1.15f, 2.15f) / ImClamp(0.72f + 0.28f * spd_norm, 0.70f, 1.35f);
        }
        else if (mode == IdleBotMode::MicroWiggle)
        {
            anchor_x = ImClamp(pos_x + vel_x * 0.06f, 68.0f, PF_W - 68.0f);
            anchor_y = ImClamp(pos_y + vel_y * 0.06f, 54.0f, PF_H - 54.0f);
            phase = rand_range(0.0f, TWO_PI);
            wig_freq = rand_range(7.5f, 14.5f);
            wig_amp = rand_range(6.5f, 16.0f);
            duration = rand_range(0.48f, 0.95f);
        }
        else // OrganicRest
        {
            const float coast_x = pos_x + vel_x * 0.22f;
            const float coast_y = pos_y + vel_y * 0.22f;
            anchor_x = ImClamp(coast_x + rand_range(-10.0f, 10.0f), 64.0f, PF_W - 64.0f);
            anchor_y = ImClamp(coast_y + rand_range(-10.0f, 10.0f), 50.0f, PF_H - 50.0f);
            duration = rand_range(0.85f, 1.75f + eff_rest * 1.10f);
            subphase = rand_range(0.0f, TWO_PI);
        }
    }

    inline void steer_to(float des_x, float des_y, float des_vx, float des_vy,
                         float pos_gain, float vel_gain, float max_accel, float max_speed, float dt)
    {
        const float tvx = des_vx + (des_x - pos_x) * pos_gain;
        const float tvy = des_vy + (des_y - pos_y) * pos_gain;
        float ax = (tvx - vel_x) * vel_gain;
        float ay = (tvy - vel_y) * vel_gain;
        const float alen = sqrtf(ax * ax + ay * ay);
        if (alen > max_accel && alen > 1.0e-5f)
        {
            ax *= max_accel / alen;
            ay *= max_accel / alen;
        }
        vel_x += ax * dt;
        vel_y += ay * dt;
        const float vlen = sqrtf(vel_x * vel_x + vel_y * vel_y);
        if (vlen > max_speed && vlen > 1.0e-5f)
        {
            vel_x *= max_speed / vlen;
            vel_y *= max_speed / vlen;
        }
        pos_x = ImClamp(pos_x + vel_x * dt, 38.0f, PF_W - 38.0f);
        pos_y = ImClamp(pos_y + vel_y * dt, 30.0f, PF_H - 30.0f);
    }

    static inline void eval_catmull_rom(
        float p0x, float p0y, float p1x, float p1y, float p2x, float p2y, float p3x, float p3y,
        float u, float seg_dur, float &ox, float &oy, float &ovx, float &ovy)
    {
        const float u2 = u * u;
        const float u3 = u2 * u;
        ox = 0.5f * ((2.0f * p1x) + (-p0x + p2x) * u + (2.0f * p0x - 5.0f * p1x + 4.0f * p2x - p3x) * u2 + (-p0x + 3.0f * p1x - 3.0f * p2x + p3x) * u3);
        oy = 0.5f * ((2.0f * p1y) + (-p0y + p2y) * u + (2.0f * p0y - 5.0f * p1y + 4.0f * p2y - p3y) * u2 + (-p0y + 3.0f * p1y - 3.0f * p2y + p3y) * u3);
        const float du_dt = (seg_dur > 0.05f) ? (1.0f / seg_dur) : 1.0f;
        ovx = 0.5f * ((-p0x + p2x) + 2.0f * (2.0f * p0x - 5.0f * p1x + 4.0f * p2x - p3x) * u + 3.0f * (-p0x + 3.0f * p1x - 3.0f * p2x + p3x) * u2) * du_dt;
        ovy = 0.5f * ((-p0y + p2y) + 2.0f * (2.0f * p0y - 5.0f * p1y + 4.0f * p2y - p3y) * u + 3.0f * (-p0y + 3.0f * p1y - 3.0f * p2y + p3y) * u2) * du_dt;
    }

    void step(float dt, int style, float speed_pf, float rest_ratio, bool is_mouse,
              float &mouse_drift_x, float &mouse_drift_y, float time_to_exit_ms = 10000.0f)
    {
        const float clamped_spd = ImClamp(speed_pf, 120.0f, 1200.0f);
        session_sec += dt;
        elapsed += dt;
        if (elapsed >= duration)
            select_next_mode(style, clamped_spd, rest_ratio, false);

        // Organic dual-frequency turbulence so no movement ever looks strictly algebraic
        const float turb_x = 3.2f * sinf(session_sec * 2.13f + 0.7f) + 1.4f * cosf(session_sec * 4.37f);
        const float turb_y = 2.8f * cosf(session_sec * 1.87f + 1.4f) + 1.3f * sinf(session_sec * 3.91f);

        if (mode == IdleBotMode::RoamingOrbit)
        {
            // Slowly migrate orbit anchor toward drift_goal across screen
            const float mig = 1.0f - expf(-0.55f * dt);
            anchor_x += (drift_goal_x - anchor_x) * mig;
            anchor_y += (drift_goal_y - anchor_y) * mig;
            if (time_to_exit_ms > 0.0f && time_to_exit_ms < 550.0f)
            {
                const float pull = (1.0f - time_to_exit_ms / 550.0f) * 0.40f;
                anchor_x += (256.0f - anchor_x) * pull * dt * 3.0f;
                anchor_y += (192.0f - anchor_y) * pull * dt * 3.0f;
            }

            const float spd_mod = 0.72f + 0.28f * sinf(subphase * 1.1f) + 0.10f * cosf(subphase * 2.3f);
            const float omega = (clamped_spd / 138.0f) * spd_mod;
            phase += dir * omega * dt;
            subphase += dt * 0.78f;
            orbit_ratio += (orbit_ratio_tgt - orbit_ratio) * (1.0f - expf(-1.2f * dt));

            const float rx = orbit_rx * (0.86f + 0.14f * sinf(subphase * 0.61f));
            const float ry = orbit_ry * (0.86f + 0.14f * cosf(subphase * 0.53f));
            const float tilt = orbit_tilt + 0.25f * sinf(subphase * 0.35f);
            const float ct = cosf(tilt), st = sinf(tilt);
            const float th_y = phase * orbit_ratio + 0.35f * sinf(subphase * 0.7f);
            const float lx = rx * cosf(phase);
            const float ly = ry * sinf(th_y);
            const float des_x = ImClamp(anchor_x + (lx * ct - ly * st) + turb_x, 42.0f, PF_W - 42.0f);
            const float des_y = ImClamp(anchor_y + (lx * st + ly * ct) + turb_y, 34.0f, PF_H - 34.0f);

            const float dth = dir * omega;
            const float dlx = -rx * sinf(phase) * dth;
            const float dly = ry * cosf(th_y) * dth * orbit_ratio;
            steer_to(des_x, des_y, dlx * ct - dly * st, dlx * st + dly * ct,
                     3.8f, 8.2f, clamped_spd * 4.2f, clamped_spd * 1.12f, dt);
        }
        else if (mode == IdleBotMode::FreehandTour)
        {
            const int n_segs = (wp_count >= 2) ? (wp_count - 1) : 1;
            const float T = (duration > 0.2f) ? duration : 1.5f;
            const float global_u = ImClamp(elapsed / T, 0.0f, 0.9999f);
            // Smooth tempo variation across the tour
            const float warped = ImClamp(global_u + 0.06f * sinf(global_u * TWO_PI + subphase), 0.0f, 0.9999f);
            const float fseg = warped * (float)n_segs;
            int seg = (int)fseg;
            if (seg >= n_segs) seg = n_segs - 1;
            const float local_u = fseg - (float)seg;
            const float seg_dur = T / (float)n_segs;

            const int i0 = (seg > 0) ? (seg - 1) : 0;
            const int i1 = seg;
            const int i2 = seg + 1;
            const int i3 = (seg + 2 < wp_count) ? (seg + 2) : (wp_count - 1);

            float dx = 0.0f, dy = 0.0f, dvx = 0.0f, dvy = 0.0f;
            eval_catmull_rom(wp_x[i0], wp_y[i0], wp_x[i1], wp_y[i1], wp_x[i2], wp_y[i2], wp_x[i3], wp_y[i3],
                             local_u, seg_dur, dx, dy, dvx, dvy);
            steer_to(ImClamp(dx + turb_x * 1.3f, 42.0f, PF_W - 42.0f),
                     ImClamp(dy + turb_y * 1.3f, 34.0f, PF_H - 34.0f),
                     dvx, dvy, 5.2f, 8.8f, clamped_spd * 4.5f, clamped_spd * 1.05f, dt);
        }
        else if (mode == IdleBotMode::AirJumps)
        {
            float t_acc = 0.0f;
            int leg = 1;
            float u = 1.0f;
            float leg_t = 0.2f;
            bool in_hold = false;
            for (int i = 1; i < wp_count; ++i)
            {
                const float total_leg = wp_leg_dur[i] + wp_hold_dur[i];
                if (elapsed <= t_acc + total_leg || i == wp_count - 1)
                {
                    leg = i;
                    const float local = ImMax(0.0f, elapsed - t_acc);
                    if (local <= wp_leg_dur[i])
                    {
                        leg_t = ImMax(wp_leg_dur[i], 0.08f);
                        u = ImClamp(local / leg_t, 0.0f, 1.0f);
                        in_hold = false;
                    }
                    else
                    {
                        u = 1.0f;
                        in_hold = true;
                    }
                    break;
                }
                t_acc += total_leg;
            }

            const float sx = wp_x[leg - 1], sy = wp_y[leg - 1];
            const float ex = wp_x[leg], ey = wp_y[leg];
            if (in_hold)
            {
                steer_to(ex + turb_x * 0.45f, ey + turb_y * 0.45f, 0.0f, 0.0f,
                         7.5f, 11.0f, clamped_spd * 5.2f, clamped_spd * 0.85f, dt);
            }
            else
            {
                // Fitts-like asymmetric flick along bowed quadratic arc
                const float s = u * u * (3.0f - 2.0f * u);
                const float ds_dt = (6.0f * u * (1.0f - u)) / leg_t;
                const float chord_x = ex - sx, chord_y = ey - sy;
                const float c_len = sqrtf(chord_x * chord_x + chord_y * chord_y);
                const float nx = (c_len > 1.0f) ? (-chord_y / c_len) : 0.0f;
                const float ny = (c_len > 1.0f) ? (chord_x / c_len) : 0.0f;
                const float bow = wp_bow[leg] * c_len;
                const float mx = (sx + ex) * 0.5f + nx * bow;
                const float my = (sy + ey) * 0.5f + ny * bow;
                const float a = 1.0f - s;
                const float des_x = a * a * sx + 2.0f * a * s * mx + s * s * ex;
                const float des_y = a * a * sy + 2.0f * a * s * my + s * s * ey;
                const float dvx = (2.0f * a * (mx - sx) + 2.0f * s * (ex - mx)) * ds_dt;
                const float dvy = (2.0f * a * (my - sy) + 2.0f * s * (ey - my)) * ds_dt;
                steer_to(des_x, des_y, dvx, dvy, 11.0f, 14.0f, clamped_spd * 7.5f, clamped_spd * 1.85f, dt);
            }
        }
        else if (mode == IdleBotMode::QuickSpinSwirl)
        {
            const float env = 0.65f + 0.45f * sinf(ImClamp(elapsed / ImMax(duration, 0.2f), 0.0f, 1.0f) * 3.14159265f);
            phase += dir * spin_omega * env * dt;
            const float drift_r = 1.0f + 0.14f * sinf(elapsed * 4.2f + subphase);
            const float rx = orbit_rx * drift_r;
            const float ry = orbit_ry * drift_r;
            const float ct = cosf(orbit_tilt), st = sinf(orbit_tilt);
            const float lx = rx * cosf(phase);
            const float ly = ry * sinf(phase);
            const float des_x = ImClamp(anchor_x + (lx * ct - ly * st), 42.0f, PF_W - 42.0f);
            const float des_y = ImClamp(anchor_y + (lx * st + ly * ct), 34.0f, PF_H - 34.0f);
            const float dth = dir * spin_omega * env;
            const float dlx = -rx * sinf(phase) * dth;
            const float dly = ry * cosf(phase) * dth;
            steer_to(des_x, des_y, dlx * ct - dly * st, dlx * st + dly * ct,
                     9.0f, 12.5f, clamped_spd * 6.5f, clamped_spd * 1.60f, dt);
        }
        else if (mode == IdleBotMode::HesitationCurve)
        {
            const float T = (duration > 0.2f) ? duration : 1.4f;
            const float u = ImClamp(elapsed / T, 0.0f, 1.0f);
            // Smooth S-curve with gentle mid-path slowdown ("mind change")
            const float u2 = u * u, u3 = u2 * u;
            const float base_s = u3 * (u * (u * 6.0f - 15.0f) + 10.0f);
            const float s = ImClamp(base_s - 0.08f * sinf(u * TWO_PI), 0.0f, 1.0f);
            const float ds_dt = ((30.0f * u2 * (1.0f - u) * (1.0f - u)) - 0.08f * TWO_PI * cosf(u * TWO_PI)) / T;
            const float a = 1.0f - s;
            const float des_x = a * a * a * hes_p0x + 3.0f * a * a * s * hes_p1x + 3.0f * a * s * s * hes_p2x + s * s * s * hes_p3x;
            const float des_y = a * a * a * hes_p0y + 3.0f * a * a * s * hes_p1y + 3.0f * a * s * s * hes_p2y + s * s * s * hes_p3y;
            const float dvx = (3.0f * a * a * (hes_p1x - hes_p0x) + 6.0f * a * s * (hes_p2x - hes_p1x) + 3.0f * s * s * (hes_p3x - hes_p2x)) * ds_dt;
            const float dvy = (3.0f * a * a * (hes_p1y - hes_p0y) + 6.0f * a * s * (hes_p2y - hes_p1y) + 3.0f * s * s * (hes_p3y - hes_p2y)) * ds_dt;
            steer_to(des_x + turb_x, des_y + turb_y, dvx, dvy, 5.2f, 8.6f, clamped_spd * 3.8f, clamped_spd * 0.90f, dt);
        }
        else if (mode == IdleBotMode::MicroWiggle)
        {
            const float T = (duration > 0.2f) ? duration : 0.6f;
            const float u = ImClamp(elapsed / T, 0.0f, 1.0f);
            const float env = sinf(u * 3.14159265f);
            const float amp = wig_amp * env;
            const float ph = elapsed * wig_freq;
            const float ca = cosf(phase), sa = sinf(phase);
            const float wx = amp * sinf(ph);
            const float wy = amp * 0.48f * sinf(ph * 1.75f + 0.6f);
            const float dwx = amp * wig_freq * cosf(ph);
            const float dwy = amp * 0.84f * wig_freq * cosf(ph * 1.75f + 0.6f);
            steer_to(anchor_x + wx * ca - wy * sa, anchor_y + wx * sa + wy * ca,
                     dwx * ca - dwy * sa, dwx * sa + dwy * ca, 8.5f, 12.0f, clamped_spd * 3.8f, clamped_spd * 0.78f, dt);
        }
        else // OrganicRest
        {
            const float bx = 1.2f * sinf(elapsed * 1.6f + subphase) + 0.45f * cosf(elapsed * 2.9f) + (is_mouse ? mouse_drift_x * 0.25f : 0.0f);
            const float by = 1.3f * cosf(elapsed * 1.3f + subphase * 0.7f) + 0.45f * sinf(elapsed * 2.5f) + (is_mouse ? mouse_drift_y * 0.25f : 0.0f);
            const float dec = expf(-2.8f * dt);
            mouse_drift_x *= dec;
            mouse_drift_y *= dec;
            steer_to(anchor_x + bx, anchor_y + by, 0.0f, 0.0f, 3.6f, 6.2f, clamped_spd * 1.8f, clamped_spd * 0.45f, dt);
        }
    }
};

#pragma once

#include <cmath>
#include <cstdint>
#include <algorithm>

struct SpinnerOrbitPlane
{
    float tilt_rad;
    float aspect_mul;
    float off_lx_n; // Normalized local-X offset (fraction of rx)
    float off_ly_n; // Normalized local-Y offset (fraction of ry)
};

struct SpinnerOrbitEval
{
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float rx = 22.0f;
    float ry = 8.0f;
    float tilt = 0.0f;
    float off_wx = 0.0f;
    float off_wy = 0.0f;
    int plane_idx = 0;
};

struct SpinnerOrbitState
{
    int plane_from = 0;
    int plane_to = 1;
    float plane_timer = 0.0f;
    float hold_dur = 0.20f;
    float hold_rev_target = 0.95f;
    float morph_dur = 0.30f;
    float rev_accum = 0.0f;

    // Per-visit jittered plane parameters (breaks sterile repeated axes)
    float from_tilt_j = 0.0f;
    float to_tilt_j = 0.0f;
    float from_asp_j = 1.0f;
    float to_asp_j = 1.0f;
    float from_rad_j = 1.0f;
    float to_rad_j = 1.0f;
    float from_ox_j = 0.0f;
    float to_ox_j = 0.0f;
    float from_oy_j = 0.0f;
    float to_oy_j = 0.0f;

    // Precession state
    float prec_tilt = -0.7330f;
    float prec_tilt_accum = 0.0f;
    float prec_phase = 0.0f;
    float orbit_elapsed = 0.0f;

    // Continuous OU organic wobble & asymmetric harmonic shape distortion
    uint32_t rng = 0xA341316Cu;
    float ou_cx = 0.0f;
    float ou_cy = 0.0f;
    float ou_rad = 0.0f;
    float ou_asp = 0.0f;
    float ou_prec = 0.0f;
    float h1 = 0.0f; // Egg / one-sided bulge
    float h2 = 0.0f; // Squash / stretch
    float h3 = 0.0f; // Rounded-triangle wobble
    float h4 = 0.0f; // Subtle flat edge / corner kink
    float ph1 = 0.0f;
    float ph2 = 0.0f;
    float ph3 = 0.0f;
    float ph4 = 0.0f;

    // Cached current state
    float cur_tilt = 0.0f;
    float cur_aspect = 0.36f;
    float cur_off_lx_n = 0.0f;
    float cur_off_ly_n = 0.0f;
    bool initialized = false;

    inline float next_u()
    {
        uint32_t x = rng;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        rng = x ? x : 0x9E3779B9u;
        return (float)(rng & 0x00FFFFFFu) / (float)0x01000000u;
    }

    inline float next_n()
    {
        return (next_u() + next_u() + next_u() - 1.5f) * 2.0f;
    }

    inline void step_ou(float &val, float theta, float sigma, float dt)
    {
        const float e = std::exp(-theta * dt);
        const float s = sigma * std::sqrt((std::max)(0.0f, 1.0f - e * e));
        val = val * e + next_n() * s;
    }

    static inline float wrap_pi(float a)
    {
        constexpr float PI = 3.14159265f;
        constexpr float TWO_PI = 6.28318530f;
        a = std::fmod(a, TWO_PI);
        if (a > PI) a -= TWO_PI;
        if (a < -PI) a += TWO_PI;
        return a;
    }

    static inline float wrap_2pi(float a)
    {
        constexpr float TWO_PI = 6.28318530f;
        a = std::fmod(a, TWO_PI);
        if (a < 0.0f) a += TWO_PI;
        return a;
    }

    static inline float smootherstep01(float t)
    {
        if (t <= 0.0f) return 0.0f;
        if (t >= 1.0f) return 1.0f;
        return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
    }

    static inline float dsmootherstep01(float t)
    {
        if (t <= 0.0f || t >= 1.0f) return 0.0f;
        const float om = 1.0f - t;
        return 30.0f * t * t * om * om;
    }

    static inline const SpinnerOrbitPlane &get_plane(int idx)
    {
        // Gambar 6 celestial sphere planes in screen Y-down coordinates:
        //   0: U-S     (dark navy horizontal equator, 0 deg)
        //   1: Q-E     (red diagonal ecliptic, -42 deg)
        //   2: KLU-KLS (cyan steep meridian, +66 deg)
        //   3: e-d     (green shifted parallel, -34 deg)
        static const SpinnerOrbitPlane planes[4] = {
            {  0.0000f, 0.82f,  0.00f,  0.00f },
            { -0.7330f, 1.00f,  0.00f,  0.00f },
            {  1.1519f, 1.00f,  0.00f,  0.00f },
            { -0.5934f, 0.86f, -0.18f, -0.34f },
        };
        return planes[((idx % 4) + 4) % 4];
    }

    void roll_target_jitter(float &tilt_j, float &asp_j, float &rad_j, float &ox_j, float &oy_j, float mess)
    {
        // Signed jitter per visit so successive loops never trace identical CAD ellipses
        tilt_j = (next_u() - 0.5f) * 0.56f * mess;         // +/- 16 deg
        asp_j  = 1.0f + (next_u() - 0.5f) * 0.56f * mess;  // +/- 28%
        rad_j  = 1.0f + (next_u() - 0.5f) * 0.40f * mess;  // +/- 20%
        ox_j   = (next_u() - 0.5f) * 0.48f * mess;         // +/- 0.24 rx
        oy_j   = (next_u() - 0.5f) * 0.48f * mess;         // +/- 0.24 ry
    }

    int pick_next_plane(int cur_plane, float mess)
    {
        if (mess < 0.08f)
            return (cur_plane + 1) % 4;
        // Random plane other than current so order feels organic (still covers all 4)
        int step = 1 + (int)(next_u() * 3.0f);
        if (step > 3) step = 3;
        return (cur_plane + step) % 4;
    }

    void reset(float initial_tilt, float base_aspect, float rand01_a, float rand01_b)
    {
        rng = 0xA341316Cu ^ (uint32_t)(rand01_a * 16777215.0f) ^ ((uint32_t)(rand01_b * 16777215.0f) << 7);
        if (!rng) rng = 0x9E3779B9u;

        plane_from = 0;
        plane_to = 1;
        plane_timer = 0.0f;
        hold_dur = 0.14f + rand01_a * 0.16f;
        hold_rev_target = 0.65f + rand01_b * 0.60f;
        morph_dur = 0.22f + rand01_b * 0.18f;
        rev_accum = 0.0f;

        from_tilt_j = 0.0f; to_tilt_j = 0.0f;
        from_asp_j = 1.0f;  to_asp_j = 1.0f;
        from_rad_j = 1.0f;  to_rad_j = 1.0f;
        from_ox_j = 0.0f;   to_ox_j = 0.0f;
        from_oy_j = 0.0f;   to_oy_j = 0.0f;

        prec_tilt = initial_tilt;
        prec_tilt_accum = 0.0f;
        prec_phase = rand01_a * 6.28318530f;
        orbit_elapsed = 0.0f;

        ou_cx = 0.0f; ou_cy = 0.0f;
        ou_rad = 0.0f; ou_asp = 0.0f; ou_prec = 0.0f;
        h1 = 0.0f; h2 = 0.0f; h3 = 0.0f; h4 = 0.0f;
        ph1 = next_u() * 6.28318530f;
        ph2 = next_u() * 6.28318530f;
        ph3 = next_u() * 6.28318530f;
        ph4 = next_u() * 6.28318530f;

        cur_tilt = get_plane(0).tilt_rad;
        cur_aspect = base_aspect * get_plane(0).aspect_mul;
        cur_off_lx_n = 0.0f;
        cur_off_ly_n = 0.0f;
        initialized = true;
    }

    // Aligns initial plane angle and elliptical entry radius directly to the live cursor offset
    // (rel_x, rel_y) from the true spinner center so frame 0 of spinning has ~0 px jump.
    void reset_matching_cursor(
        int pattern,
        float rel_x,
        float rel_y,
        float base_r,
        float base_aspect,
        float scale,
        float hand_sign,
        float rand01_a,
        float rand01_b,
        float &out_angle,
        float &out_entry_r)
    {
        // Pick initial plane whose tilt aligns best with incoming cursor direction (minimizes eccentricity stretch)
        const float cursor_ang = std::atan2(rel_y, rel_x);
        const float min_scale = (std::max)(scale, 0.01f);
        const float r_len = std::sqrt(rel_x * rel_x + rel_y * rel_y);

        float init_tilt = -0.7330f * hand_sign;
        int best_plane = 0;
        if (pattern == 1)
        {
            float best_score = 1e9f;
            for (int i = 0; i < 3; ++i) // Use centered planes 0..2 for cleanest zero-offset entry
            {
                const float pt = get_plane(i).tilt_rad * hand_sign;
                float d = std::fabs(wrap_pi(cursor_ang - pt));
                if (d > 1.5707963f) d = 3.14159265f - d;
                if (d < best_score)
                {
                    best_score = d;
                    best_plane = i;
                }
            }
            init_tilt = get_plane(best_plane).tilt_rad * hand_sign;
        }
        else if (pattern == 2 && r_len > 6.0f * min_scale)
        {
            init_tilt = cursor_ang;
        }

        reset(init_tilt, base_aspect, rand01_a, rand01_b);
        plane_from = best_plane;
        plane_to = (best_plane + 1) % 4;
        // For precession, start at phase 0 so osc_mul = 0.92 exactly matches evaluation
        if (pattern == 2)
            prec_phase = 0.0f;

        const float asp_clamped = std::clamp(base_aspect, 0.25f, 1.00f);
        const float init_osc = (asp_clamped >= 0.98f) ? 1.0f : 0.92f;
        const float init_plane_mul = (asp_clamped >= 0.98f) ? 1.0f : get_plane(best_plane).aspect_mul;
        const float init_asp = (pattern == 2)
            ? std::clamp(asp_clamped * init_osc, 0.24f, 1.00f)
            : std::clamp(asp_clamped * init_plane_mul, 0.24f, 1.00f);

        const float ct = std::cos(init_tilt);
        const float st = std::sin(init_tilt);
        const float loc_x = rel_x * ct + rel_y * st;
        const float loc_y = (-rel_x * st + rel_y * ct) / init_asp;
        const float ellip_r = std::sqrt(loc_x * loc_x + loc_y * loc_y);

        cur_tilt = init_tilt;
        cur_aspect = init_asp;
        out_angle = (ellip_r > 1.5f * min_scale) ? std::atan2(loc_y, loc_x) : (rand01_a * 6.28318530f);
        out_entry_r = std::clamp(ellip_r, 4.0f * min_scale, (std::max)(base_r * 3.8f, 320.0f * min_scale));
    }

    // Evaluates position + exact analytical tangent velocity for Multi-Axis Sphere (pattern=1)
    // or Orbital Precession (pattern=2) with natural human imperfection while strictly keeping
    // the true spinner center (cx, cy) enclosed inside the loop.
    SpinnerOrbitEval step_and_eval(
        int pattern,
        float dt,
        float cx,
        float cy,
        float rx_in,
        float base_aspect,
        float angle,
        float omega,
        float spin_dir,
        float local_r_mod_in,
        float scale,
        float hand_sign,
        float rand01_next,
        float imperfection_pct = 65.0f)
    {
        SpinnerOrbitEval out;
        if (!initialized)
            reset(-0.7330f * hand_sign, base_aspect, rand01_next, 0.5f);

        orbit_elapsed += dt;
        const float mess_raw = std::clamp(imperfection_pct / 100.0f, 0.0f, 1.0f);
        // Fade imperfection smoothly in from 0 over first 0.28s so frame 0 matches cursor cleanly
        const float env_in = smootherstep01(orbit_elapsed / 0.28f);
        const float aspect_clamped = std::clamp(base_aspect, 0.25f, 1.00f);
        // Keep high-aspect circular orbits genuinely stable without erratic center/radius wobble
        const float circle_stab = 1.0f - 0.65f * std::clamp((aspect_clamped - 0.78f) / 0.22f, 0.0f, 1.0f);
        const float mess = mess_raw * env_in * circle_stab;
        const float min_scale = (std::max)(scale, 0.01f);
        const float r_floor = (orbit_elapsed < 0.28f) ? (4.0f * min_scale) : (12.5f * min_scale);
        const float min_ry = (orbit_elapsed < 0.28f) ? (3.0f * min_scale) : (6.0f * min_scale);
        const float base_rx = (std::max)(r_floor, rx_in);

        // Step organic OU wobble & per-loop asymmetric harmonic distortion
        step_ou(ou_cx,   1.8f, 0.14f * mess, dt);
        step_ou(ou_cy,   1.8f, 0.14f * mess, dt);
        step_ou(ou_rad,  2.2f, 0.13f * mess, dt);
        step_ou(ou_asp,  1.9f, 0.14f * mess, dt);
        step_ou(ou_prec, 2.1f, 0.45f * mess, dt);
        step_ou(h1, 2.1f, 0.095f * mess, dt); // Egg / one-sided bulge
        step_ou(h2, 2.5f, 0.075f * mess, dt); // Squash / stretch
        step_ou(h3, 3.0f, 0.060f * mess, dt); // Triangular / rounded corner
        step_ou(h4, 3.5f, 0.042f * mess, dt); // Subtle flat edge / kink
        ph1 += (0.55f + 0.35f * mess) * dt;
        ph2 -= (0.72f + 0.40f * mess) * dt;
        ph3 += (0.95f + 0.45f * mess) * dt;
        ph4 -= (1.15f + 0.50f * mess) * dt;

        float tilt = 0.0f;
        float d_tilt = 0.0f;
        float aspect = aspect_clamped;
        float d_aspect = 0.0f;
        float rad_mul = 1.0f;
        float off_lx_n = 0.0f;
        float off_ly_n = 0.0f;
        float d_off_lx_n = 0.0f;
        float d_off_ly_n = 0.0f;

        float use_angle = angle;
        float use_omega = omega;
        const float omega_mag = std::fabs(omega);
        const float max_tilt_rate = (std::max)(0.25f, omega_mag * 0.35f);
        if (pattern == 2)
        {
            // Orbital Precession strictly locked to spin_dir so rotation never reverses at startup or low RPM
            prec_phase += dt;
            const float raw_prec = 1.36f * (0.88f + 0.22f * std::sin(prec_phase * 1.15f)) + ou_prec;
            const float prec_mag = std::clamp(raw_prec, 0.0f, max_tilt_rate);
            const float prec_rate = spin_dir * prec_mag;
            prec_tilt_accum = wrap_2pi(prec_tilt_accum + prec_rate * dt);
            prec_tilt = wrap_pi(prec_tilt + prec_rate * dt);
            tilt = prec_tilt;
            d_tilt = prec_rate;
            use_angle = wrap_pi(angle - prec_tilt_accum);
            const float raw_use_omega = omega - prec_rate;
            const float min_use_omega = omega_mag * 0.45f;
            use_omega = (raw_use_omega * spin_dir < min_use_omega) ? (spin_dir * min_use_omega) : raw_use_omega;

            const bool is_round = (aspect_clamped >= 0.98f);
            const float osc_amp = is_round ? 0.0f : (0.14f * circle_stab);
            const float osc_mul = is_round ? 1.0f : (0.92f + osc_amp * std::sin(prec_phase * 1.75f) + ou_asp);
            const float d_osc_mul = is_round ? 0.0f : (osc_amp * 1.75f * std::cos(prec_phase * 1.75f));
            aspect = std::clamp(aspect_clamped * osc_mul, 0.24f, 1.00f);
            d_aspect = (aspect > 0.24f && aspect < 1.00f) ? (aspect_clamped * d_osc_mul) : 0.0f;

            rad_mul = std::clamp(1.0f + ou_rad, 0.80f, 1.22f);
            off_lx_n = 0.08f * hand_sign * std::sin(prec_phase * 0.95f) * env_in * circle_stab + ou_cx;
            off_ly_n = 0.12f * std::cos(prec_phase * 0.72f) * env_in * circle_stab + ou_cy;
            d_off_lx_n = 0.08f * hand_sign * 0.95f * std::cos(prec_phase * 0.95f) * env_in * circle_stab;
            d_off_ly_n = -0.12f * 0.72f * std::sin(prec_phase * 0.72f) * env_in * circle_stab;
            out.plane_idx = 0;
        }
        else
        {
            // Multi-Axis Sphere (Gambar 6): randomized plane order & per-visit jittered axes
            plane_timer += dt;
            rev_accum += omega_mag * dt / 6.28318530f;

            const SpinnerOrbitPlane &p0 = get_plane(plane_from);
            const SpinnerOrbitPlane &p1 = get_plane(plane_to);

            const float t0 = p0.tilt_rad * hand_sign + from_tilt_j;
            const float t1 = p1.tilt_rad * hand_sign + to_tilt_j;
            const float d_t = wrap_pi(t1 - t0);

            const float pm0 = (aspect_clamped >= 0.98f) ? 1.0f : p0.aspect_mul;
            const float pm1 = (aspect_clamped >= 0.98f) ? 1.0f : p1.aspect_mul;
            const float a0 = std::clamp(aspect_clamped * pm0 * from_asp_j, 0.24f, 1.00f);
            const float a1 = std::clamp(aspect_clamped * pm1 * to_asp_j, 0.24f, 1.00f);
            const float r0 = std::clamp(from_rad_j, 0.78f, 1.24f);
            const float r1 = std::clamp(to_rad_j, 0.78f, 1.24f);
            const float ox0 = (p0.off_lx_n * hand_sign + from_ox_j) * circle_stab;
            const float ox1 = (p1.off_lx_n * hand_sign + to_ox_j) * circle_stab;
            const float oy0 = (p0.off_ly_n + from_oy_j) * circle_stab;
            const float oy1 = (p1.off_ly_n + to_oy_j) * circle_stab;

            if (plane_timer < hold_dur && rev_accum < hold_rev_target)
            {
                tilt = t0;
                d_tilt = 0.0f;
                aspect = std::clamp(a0 + aspect_clamped * ou_asp * 0.65f, 0.24f, 1.00f);
                rad_mul = std::clamp(r0 + ou_rad, 0.78f, 1.24f);
                off_lx_n = ox0 + ou_cx;
                off_ly_n = oy0 + ou_cy;
                out.plane_idx = plane_from;
            }
            else
            {
                if (plane_timer < hold_dur)
                    plane_timer = hold_dur;

                // Ensure plane morph speed never exceeds safe fraction of spin speed (prevents reversal)
                const float eff_morph_dur = (std::max)((std::max)(morph_dur, 0.08f), std::fabs(d_t) * 1.875f / max_tilt_rate);
                const float u = (plane_timer - hold_dur) / eff_morph_dur;
                if (u >= 1.0f)
                {
                    plane_from = plane_to;
                    from_tilt_j = to_tilt_j;
                    from_asp_j = to_asp_j;
                    from_rad_j = to_rad_j;
                    from_ox_j = to_ox_j;
                    from_oy_j = to_oy_j;

                    plane_to = pick_next_plane(plane_from, mess);
                    roll_target_jitter(to_tilt_j, to_asp_j, to_rad_j, to_ox_j, to_oy_j, mess);

                    plane_timer = 0.0f;
                    rev_accum = 0.0f;
                    hold_dur = (0.08f + next_u() * 0.24f) * (1.0f - 0.25f * mess) + 0.04f;
                    hold_rev_target = 0.45f + next_u() * 0.90f;
                    morph_dur = 0.18f + next_u() * 0.26f;

                    const SpinnerOrbitPlane &pn = get_plane(plane_from);
                    const float pmn = (aspect_clamped >= 0.98f) ? 1.0f : pn.aspect_mul;
                    tilt = pn.tilt_rad * hand_sign + from_tilt_j;
                    aspect = std::clamp(aspect_clamped * pmn * from_asp_j + aspect_clamped * ou_asp * 0.65f, 0.24f, 1.00f);
                    rad_mul = std::clamp(from_rad_j + ou_rad, 0.78f, 1.24f);
                    off_lx_n = (pn.off_lx_n * hand_sign + from_ox_j) * circle_stab + ou_cx;
                    off_ly_n = (pn.off_ly_n + from_oy_j) * circle_stab + ou_cy;
                    out.plane_idx = plane_from;
                }
                else
                {
                    const float s = smootherstep01(u);
                    const float ds_dt = dsmootherstep01(u) / eff_morph_dur;
                    tilt = wrap_pi(t0 + d_t * s);
                    d_tilt = d_t * ds_dt;

                    aspect = std::clamp(a0 + (a1 - a0) * s + aspect_clamped * ou_asp * 0.65f, 0.24f, 1.00f);
                    d_aspect = (aspect > 0.24f && aspect < 1.00f) ? ((a1 - a0) * ds_dt) : 0.0f;
                    rad_mul = std::clamp(r0 + (r1 - r0) * s + ou_rad, 0.78f, 1.24f);

                    off_lx_n = ox0 + (ox1 - ox0) * s + ou_cx;
                    d_off_lx_n = (ox1 - ox0) * ds_dt;
                    off_ly_n = oy0 + (oy1 - oy0) * s + ou_cy;
                    d_off_ly_n = (oy1 - oy0) * ds_dt;
                    out.plane_idx = plane_to;
                }
            }
        }

        // Strict center containment invariant: 0.56 < min_r_mod (0.72), so true spinner center
        // (cx, cy) ALWAYS stays inside even on the most distorted/shifted organic loop.
        const float max_off_norm = 0.56f * circle_stab;
        const float off_norm = std::sqrt(off_lx_n * off_lx_n + off_ly_n * off_ly_n);
        if (off_norm > max_off_norm && off_norm > 1.0e-5f)
        {
            const float sc = max_off_norm / off_norm;
            off_lx_n *= sc;
            off_ly_n *= sc;
            d_off_lx_n *= sc;
            d_off_ly_n *= sc;
        }

        const float rx = (std::max)(r_floor, base_rx * rad_mul);
        const float ry = std::clamp(rx * aspect, min_ry, rx);
        const float d_ry = (rx * aspect > min_ry && rx * aspect < rx) ? (rx * d_aspect) : 0.0f;

        // Asymmetric multi-harmonic contour distortion (egg, squash, rounded-triangle, subtle kink)
        const float t1 = use_angle + ph1;
        const float t2 = 2.0f * use_angle + ph2;
        const float t3 = 3.0f * use_angle + ph3;
        const float t4 = 4.0f * use_angle + ph4;
        const float harm = h1 * std::cos(t1) + h2 * std::cos(t2) + h3 * std::sin(t3) + h4 * std::sin(t4);
        const float d_harm_da = -h1 * std::sin(t1) - 2.0f * h2 * std::sin(t2) + 3.0f * h3 * std::cos(t3) + 4.0f * h4 * std::cos(t4);

        const float raw_r_mod = 1.0f + (local_r_mod_in - 1.0f) * env_in * circle_stab + harm;
        const float r_mod = std::clamp(raw_r_mod, 0.72f, 1.28f);
        const float dr_mod_dt = (raw_r_mod > 0.72f && raw_r_mod < 1.28f) ? (d_harm_da * use_omega) : 0.0f;

        // Keep velocity strictly synchronized with actual stepping omega (no spring mismatch)
        const float vel_omega = use_omega;

        const float off_lx = off_lx_n * rx;
        const float off_ly = off_ly_n * ry;
        const float d_off_lx = d_off_lx_n * rx;
        const float d_off_ly = d_off_ly_n * ry + off_ly_n * d_ry;

        const float ca = std::cos(use_angle);
        const float sa = std::sin(use_angle);
        const float ct = std::cos(tilt);
        const float st = std::sin(tilt);

        const float lx = rx * r_mod * ca + off_lx;
        const float ly = ry * r_mod * sa + off_ly;
        const float dlx = rx * (dr_mod_dt * ca - r_mod * vel_omega * sa) + d_off_lx;
        const float dly = ry * (dr_mod_dt * sa + r_mod * vel_omega * ca) + d_ry * r_mod * sa + d_off_ly;

        const float wx = lx * ct - ly * st;
        const float wy = lx * st + ly * ct;

        float vx = (dlx * ct - dly * st) - d_tilt * wy;
        float vy = (dlx * st + dly * ct) + d_tilt * wx;

        // Final monotonic direction invariant: cross(r, v) around true center (cx, cy) must follow spin_dir
        const float r_sq = wx * wx + wy * wy;
        if (r_sq > 1.0e-4f)
        {
            const float cross_rv = wx * vy - wy * vx;
            const float min_cross = r_sq * omega_mag * 0.20f;
            if (cross_rv * spin_dir < min_cross)
            {
                const float r_inv = 1.0f / std::sqrt(r_sq);
                const float rx_u = wx * r_inv;
                const float ry_u = wy * r_inv;
                const float tx_u = -ry_u;
                const float ty_u = rx_u;
                const float vr = vx * rx_u + vy * ry_u;
                const float vt = spin_dir * (std::max)(std::sqrt(r_sq) * omega_mag * 0.25f, std::fabs(vx * tx_u + vy * ty_u));
                vx = rx_u * vr + tx_u * vt;
                vy = ry_u * vr + ty_u * vt;
            }
        }

        out.off_wx = off_lx * ct - off_ly * st;
        out.off_wy = off_lx * st + off_ly * ct;
        out.x = cx + wx;
        out.y = cy + wy;
        out.vx = vx;
        out.vy = vy;
        out.rx = rx;
        out.ry = ry;
        out.tilt = tilt;

        cur_tilt = tilt;
        cur_aspect = aspect;
        cur_off_lx_n = off_lx_n;
        cur_off_ly_n = off_ly_n;
        return out;
    }
};

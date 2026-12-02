#include "legacy/features/aimbot.h"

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
static bool cur_stream_linear = false;
static bool prev_stream_active = false;
static Vector2<float> prev_exit_vel_screen(.0f, .0f);
static float settled_wait_time = 0.0f;
static Vector2<float> target_offset(.0f, .0f);
static Vector2<float> prev_base_target(-1e6f, -1e6f);
static float active_move_duration = 0.15f;
static float wrist_sign = 1.0f;
static bool path_initialized = false;
static bool was_idling = false;

static Vector2<float> last_aim_screen_pos(.0f, .0f);
static bool has_last_aim_pos = false;
static double last_aim_update_time = -1.0;

static bool slider_initialized = false;
static float slider_track_elapsed = 0.0f;
static Vector2<float> slider_entry_pos(.0f, .0f);
static Vector2<float> slider_prev_screen(.0f, .0f);

static bool spinner_initialized = false;
static float spinner_elapsed = 0.0f;
static float spinner_angle = 0.0f;
static float spinner_phase = 0.0f;
static Vector2<float> spinner_entry_screen(.0f, .0f);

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

static inline void move_aim_cursor(float x, float y)
{
    last_aim_screen_pos.x = x;
    last_aim_screen_pos.y = y;
    has_last_aim_pos = true;
    move_mouse_to(x, y);
}

static inline float get_playback_rate()
{
    if (cfg_timewarp_enabled && cfg_timewarp_playback_rate > 5.0)
        return (float)(cfg_timewarp_playback_rate / 100.0);
    if (current_beatmap.mods & Mods::DoubleTime)
        return 1.5f;
    if (current_beatmap.mods & Mods::HalfTime)
        return 0.75f;
    return 1.0f;
}

static inline float smootherstep(float t)
{
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

static inline float pen_ease(float t, bool keep_motion)
{
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    float s = smootherstep(t);
    if (keep_motion)
        return 0.35f * t + 0.65f * s;
    return s;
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

static void init_path(const Vector2<float> &cursor_pos, const Vector2<float> &base_target_playfield, int32_t time_left_ms, bool use_arc)
{
    start_pos = cursor_pos;
    tangent_m0 = Vector2<float>(.0f, .0f);
    tangent_m1 = Vector2<float>(.0f, .0f);
    settled_wait_time = 0.0f;

    const float rate = get_playback_rate();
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
    if (use_arc && has_cur)
    {
        const Circle &cur_c = current_beatmap.hit_objects[idx];
        if (idx > 0)
        {
            const Circle &prev_c = current_beatmap.hit_objects[idx - 1];
            int32_t prev_gap_ms = cur_c.start_time - prev_c.end_time;
            if (prev_gap_ms <= (int32_t)(185.0f * rate) && (pf_dist < 95.0f || prev_gap_ms <= (int32_t)(140.0f * rate)))
                prev_tight = true;
        }
        if (idx + 1 < current_beatmap.hit_objects.size())
        {
            const Circle &next_c = current_beatmap.hit_objects[idx + 1];
            next_gap_ms = next_c.start_time - cur_c.end_time;
            float ndx_pf = next_c.position.x - cur_c.position.x;
            float ndy_pf = next_c.position.y - cur_c.position.y;
            float next_pf_dist = std::sqrt(ndx_pf * ndx_pf + ndy_pf * ndy_pf);
            if (next_gap_ms <= (int32_t)(185.0f * rate) && (next_pf_dist < 95.0f || next_gap_ms <= (int32_t)(140.0f * rate)))
                next_tight = true;
        }
    }
    cur_close_flow = (prev_tight || next_tight);
    cur_stream_linear = (cur_close_flow && prev_tight);

    if (cfg_aimbot_random_offset > 0.0f)
    {
        if (is_stack)
        {
            float max_off = cfg_aimbot_random_offset;
            float len = std::sqrt(target_offset.x * target_offset.x + target_offset.y * target_offset.y);
            if (len > max_off && len > 1e-4f)
            {
                target_offset.x *= (max_off / len);
                target_offset.y *= (max_off / len);
            }
        }
        else if (cur_close_flow)
        {
            constexpr float TWO_PI = 6.2831853f;
            float angle = next_rand_unit() * TWO_PI;
            float max_off = cfg_aimbot_random_offset * 0.55f;
            float radius = (0.20f + 0.80f * std::sqrt(next_rand_unit())) * max_off;
            float rx = radius * cosf(angle);
            float ry = radius * sinf(angle);
            target_offset.x = 0.85f * target_offset.x + 0.15f * rx;
            target_offset.y = 0.85f * target_offset.y + 0.15f * ry;
        }
        else
        {
            constexpr float TWO_PI = 6.2831853f;
            float angle = next_rand_unit() * TWO_PI;
            float max_off = use_arc ? cfg_aimbot_random_offset : (cfg_aimbot_random_offset * 0.5f);
            float radius = (0.25f + 0.75f * std::sqrt(next_rand_unit())) * max_off;
            float rx = radius * cosf(angle);
            float ry = radius * sinf(angle);
            target_offset.x = 0.40f * target_offset.x + 0.60f * rx;
            target_offset.y = 0.40f * target_offset.y + 0.60f * ry;
        }
    }
    else
    {
        target_offset = Vector2<float>(.0f, .0f);
    }

    Vector2<float> adjusted_playfield(base_target_playfield.x + target_offset.x, base_target_playfield.y + target_offset.y);
    Vector2<float> target_on_screen = playfield_to_screen(adjusted_playfield);

    float dx = target_on_screen.x - start_pos.x;
    float dy = target_on_screen.y - start_pos.y;
    float dist = std::sqrt(dx * dx + dy * dy);
    path_started_in_motion = has_prev_tangent;

    if (cur_close_flow && prev_tight)
    {
        float max_stream_dur = ((float)(time_left_ms - 3) / 1000.0f) / rate;
        if (max_stream_dur < 0.025f)
            max_stream_dur = 0.025f;
        active_move_duration = max_stream_dur;
    }
    else if (cur_close_flow)
    {
        float dist_duration = (0.085f + (dist / 1150.0f)) / rate;
        float base_duration = cfg_fraction_modifier / rate;
        float desired_duration = (dist_duration > base_duration) ? dist_duration : base_duration;
        float max_safe_duration = ((float)(time_left_ms - 5) / 1000.0f) / rate;
        if (max_safe_duration < 0.025f)
            max_safe_duration = 0.025f;
        active_move_duration = (desired_duration < max_safe_duration) ? desired_duration : max_safe_duration;
    }
    else
    {
        float dist_duration = (0.085f + (dist / 1150.0f)) / rate;
        float base_duration = cfg_fraction_modifier / rate;
        float desired_duration = (dist_duration > base_duration) ? dist_duration : base_duration;
        float max_safe_duration = ((float)(time_left_ms - 25) / 1000.0f) / rate;
        if (max_safe_duration < 0.025f)
            max_safe_duration = 0.025f;
        active_move_duration = (desired_duration < max_safe_duration) ? desired_duration : max_safe_duration;
    }

    const float T = (active_move_duration > 1.0e-4f) ? active_move_duration : 1.0e-4f;

    if (cur_close_flow)
    {
        if (prev_stream_active && prev_tight)
        {
            tangent_m0 = prev_exit_vel_screen * T;
        }
        else if (has_prev_tangent && dist > 6.0f)
        {
            float p_len = std::sqrt(prev_exit_tangent.x * prev_exit_tangent.x + prev_exit_tangent.y * prev_exit_tangent.y);
            if (p_len > 1.0f)
            {
                float ux = dx / dist;
                float uy = dy / dist;
                float pux = prev_exit_tangent.x / p_len;
                float puy = prev_exit_tangent.y / p_len;
                tangent_m0.x = (0.60f * ux + 0.40f * pux) * dist;
                tangent_m0.y = (0.60f * uy + 0.40f * puy) * dist;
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
            float T_next = (next_gap_ms > 20 ? (float)next_gap_ms / 1000.0f : 0.025f) / rate;
            Vector2<float> next_pf(next_c.position.x + target_offset.x * 0.85f, next_c.position.y + target_offset.y * 0.85f);
            Vector2<float> next_screen = playfield_to_screen(next_pf);
            Vector2<float> before = Vector2<float>(dx, dy) / T;
            Vector2<float> after = (next_screen - target_on_screen) / T_next;
            Vector2<float> v1 = (before * T_next + after * T) / (T + T_next);
            tangent_m1 = v1 * T;
        }
        else
        {
            tangent_m1 = Vector2<float>(dx, dy);
        }

        const float max_stream_tangent = (dist > 6.0f) ? (dist * 1.05f) : 6.0f;
        clamp_tangent_length(tangent_m0, max_stream_tangent);
        clamp_tangent_length(tangent_m1, max_stream_tangent);

        prev_exit_vel_screen = tangent_m1 / T;
        prev_exit_tangent = tangent_m1;
        has_prev_tangent = true;
        prev_stream_active = next_tight;
    }
    else if (use_arc && dist > 10.0f)
    {
        float ux = dx / dist;
        float uy = dy / dist;
        float px = -uy;
        float py = ux;

        float arc_factor = (cfg_aimbot_arc_strength > 0.0f) ? cfg_aimbot_arc_strength : 0.06f;

        if (has_prev_tangent)
        {
            float p_len = std::sqrt(prev_exit_tangent.x * prev_exit_tangent.x + prev_exit_tangent.y * prev_exit_tangent.y);
            if (p_len > 1.0f)
            {
                float pux = prev_exit_tangent.x / p_len;
                float puy = prev_exit_tangent.y / p_len;
                tangent_m0.x = (0.55f * ux + 0.45f * pux) * dist;
                tangent_m0.y = (0.55f * uy + 0.45f * puy) * dist;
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
        if (has_cur && (idx + 1) < current_beatmap.hit_objects.size())
        {
            const Circle &cur_c = current_beatmap.hit_objects[idx];
            const Circle &next_c = current_beatmap.hit_objects[idx + 1];
            if (next_c.start_time - cur_c.start_time <= 900)
            {
                Vector2<float> next_screen = playfield_to_screen(next_c.position);
                float ndx = next_screen.x - target_on_screen.x;
                float ndy = next_screen.y - target_on_screen.y;
                float ndist = std::sqrt(ndx * ndx + ndy * ndy);
                if (ndist > 10.0f)
                {
                    float nux = ndx / ndist;
                    float nuy = ndy / ndist;
                    tangent_m1.x = (0.55f * ux + 0.45f * nux) * dist;
                    tangent_m1.y = (0.55f * uy + 0.45f * nuy) * dist;
                    used_lookahead = true;
                }
            }
        }
        if (!used_lookahead)
        {
            tangent_m1.x = dx;
            tangent_m1.y = dy;
        }

        float perp_m0 = tangent_m0.x * px + tangent_m0.y * py;
        float perp_m1 = tangent_m1.x * px + tangent_m1.y * py;
        float min_perp = dist * arc_factor * 1.8f;
        if (std::fabs(perp_m0) + std::fabs(perp_m1) < min_perp)
        {
            if (next_rand_unit() < 0.7f)
                wrist_sign = -wrist_sign;
            float lat = dist * arc_factor * (2.0f + next_rand_unit() * 1.5f) * wrist_sign;
            tangent_m0.x += px * lat;
            tangent_m0.y += py * lat;
            tangent_m1.x -= px * lat;
            tangent_m1.y -= py * lat;
        }

        const float max_tangent = dist * 0.85f;
        clamp_tangent_length(tangent_m0, max_tangent);
        clamp_tangent_length(tangent_m1, max_tangent);

        prev_exit_vel_screen = tangent_m1 / T;
        prev_exit_tangent = tangent_m1;
        has_prev_tangent = true;
        prev_stream_active = false;
    }
    else
    {
        tangent_m0 = Vector2<float>(dx, dy);
        tangent_m1 = Vector2<float>(dx, dy);
        has_prev_tangent = false;
        path_started_in_motion = false;
        prev_stream_active = false;
    }

    path_initialized = true;
}

static inline void move_mouse_to_target(const Vector2<float> &target, const Vector2<float> &cursor_pos, int32_t time_left_ms, bool use_arc = true)
{
    if (!path_initialized)
        init_path(cursor_pos, target, time_left_ms, use_arc);

    Vector2<float> adjusted_target(target.x + target_offset.x, target.y + target_offset.y);
    Vector2 target_on_screen = playfield_to_screen(adjusted_target);

    float dt = ImGui::GetIO().DeltaTime;
    if (dt < 0.0f || dt > 0.1f)
        dt = 0.016f;

    float time_now = (float)ImGui::GetTime();
    float hover_x = cur_close_flow ? 0.0f : (2.2f * sinf(time_now * 5.8f) + 0.9f * cosf(time_now * 9.7f));
    float hover_y = cur_close_flow ? 0.0f : (2.2f * cosf(time_now * 4.9f) + 0.9f * sinf(time_now * 8.6f));

    if (active_move_duration > 0.0f && elapsed_lerp < active_move_duration)
    {
        settled_wait_time = 0.0f;
        elapsed_lerp += dt;
        float raw_t = elapsed_lerp / active_move_duration;
        if (raw_t < 0.0f) raw_t = 0.0f;
        if (raw_t > 1.0f) raw_t = 1.0f;

        float t;
        if (cur_stream_linear)
            t = raw_t;
        else if (cur_close_flow)
            t = 0.50f * raw_t + 0.50f * smootherstep(raw_t);
        else
            t = pen_ease(raw_t, path_started_in_motion || (active_move_duration < 0.14f));

        const float t2 = t * t;
        const float t3 = t2 * t;
        const float h00 = 2.0f * t3 - 3.0f * t2 + 1.0f;
        const float h10 = t3 - 2.0f * t2 + t;
        const float h01 = -2.0f * t3 + 3.0f * t2;
        const float h11 = t3 - t2;

        float hover_blend = cur_close_flow ? 0.0f : smootherstep(raw_t);
        float x = h00 * start_pos.x + h10 * tangent_m0.x + h01 * target_on_screen.x + h11 * tangent_m1.x + hover_x * hover_blend;
        float y = h00 * start_pos.y + h10 * tangent_m0.y + h01 * target_on_screen.y + h11 * tangent_m1.y + hover_y * hover_blend;

        move_aim_cursor(x, y);
    }
    else
    {
        settled_wait_time += dt;
        if (settled_wait_time > 0.04f)
            prev_stream_active = false;
        if (settled_wait_time > 0.08f)
            has_prev_tangent = false;
        move_aim_cursor(target_on_screen.x + hover_x, target_on_screen.y + hover_y);
    }
}

static void reset_idle_state()
{
    was_idling = false;
    wander_initialized = false;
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
        // Coast forward gently into a comfortable lower-center resting zone
        const Vector2<float> coast = idle_pos_pf + idle_vel_pf * 0.22f;
        idle_anchor_pf.x = ImClamp(0.65f * coast.x + 0.35f * (256.0f + (next_rand_unit() - 0.5f) * 140.0f), 78.0f, 434.0f);
        idle_anchor_pf.y = ImClamp(0.65f * coast.y + 0.35f * (228.0f + (next_rand_unit() - 0.5f) * 110.0f), 76.0f, 326.0f);
        idle_state_duration = 1.15f + next_rand_unit() * (1.15f + 1.25f * rest_ratio);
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
        idle_fidget_freq = 13.5f + next_rand_unit() * 6.5f;
        idle_fidget_angle = next_rand_unit() * 6.2831853f;
        idle_state_duration = 0.48f + next_rand_unit() * 0.44f;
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
        // High strain right before a long break encourages brief fidget or immediate rest
        if (total_break_ms >= 2000 && (idle_fatigue_score > 0.45f || style == 2) && next_rand_unit() < effective_rest)
        {
            if (idle_fatigue_score > 0.65f && next_rand_unit() < 0.30f)
                setup_idle_state(IdleBehaviorState::WristFidget, effective_rest, true);
            else
                setup_idle_state(IdleBehaviorState::RestPause, effective_rest, true);
        }
        else if (next_rand_unit() < (0.25f + 0.35f * effective_rest))
        {
            setup_idle_state(IdleBehaviorState::GentleDrift, effective_rest, true);
        }
        else
        {
            setup_idle_state(IdleBehaviorState::SmoothFlow, effective_rest, true);
        }
        return;
    }

    const float r = next_rand_unit();
    if (idle_state == IdleBehaviorState::RestPause)
    {
        // After resting, wake up cleanly into drift, light fidget, or flow (never double-rest back-to-back)
        if (r < 0.55f)
            setup_idle_state(IdleBehaviorState::GentleDrift, effective_rest);
        else if (r < 0.72f)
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
        else if (r < effective_rest + 0.14f)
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
            const float div = (active_move_duration > 0.05f ? active_move_duration : 0.15f) * playfield_ratio;
            idle_vel_pf = prev_exit_tangent / div;
            clamp_tangent_length(idle_vel_pf, speed * 0.95f);
        }

        idle_fatigue_score = estimate_recent_fatigue(rate);
        idle_preaim_active = false;
        select_next_idle_state(rest_ratio, true, gap_from_prev_ms);
        wander_initialized = true;
    }

    // Approach circle calmly before active aim starts so exit never snaps from opposite side of screen
    const float time_to_exit_ms = (float)((next_circle.start_time - idle_exit_lead_ms) - audio_time) / rate;
    if (!idle_preaim_active && cfg_aimbot_idle_style != 1 && time_to_exit_ms > 0.0f && time_to_exit_ms <= 950.0f)
    {
        idle_preaim_active = true;
        idle_state = IdleBehaviorState::PreAimApproach;
        idle_state_elapsed = 0.0f;
        idle_state_duration = 1.5f;
        idle_anchor_pf.x = ImClamp(idle_pos_pf.x + (next_circle.position.x - idle_pos_pf.x) * 0.44f, 56.0f, 456.0f);
        idle_anchor_pf.y = ImClamp(idle_pos_pf.y + (next_circle.position.y - idle_pos_pf.y) * 0.44f, 48.0f, 344.0f);
    }

    idle_state_elapsed += dt;
    if (idle_state != IdleBehaviorState::PreAimApproach && idle_state_elapsed >= idle_state_duration)
        select_next_idle_state(rest_ratio, false, gap_from_prev_ms);

    if (idle_state == IdleBehaviorState::SmoothFlow)
    {
        const float omega = (speed / 135.0f) * (0.76f + 0.24f * sinf(idle_flow_subphase));
        idle_flow_phase += idle_flow_dir * omega * dt;
        idle_flow_subphase += dt * 0.65f;
        idle_flow_ratio += (idle_flow_ratio_target - idle_flow_ratio) * (1.0f - std::exp(-1.5f * dt));

        float cx = 256.0f + 36.0f * sinf(idle_flow_subphase * 0.43f);
        float cy = 192.0f + 24.0f * cosf(idle_flow_subphase * 0.37f);
        // Always Move style still gently leans center slightly toward upcoming note right before break ends
        if (time_to_exit_ms > 0.0f && time_to_exit_ms < 600.0f)
        {
            const float bias = (1.0f - time_to_exit_ms / 600.0f) * 0.28f;
            cx += (next_circle.position.x - cx) * bias;
            cy += (next_circle.position.y - cy) * bias;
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
        const float breath_x = 1.1f * sinf(idle_state_elapsed * 1.7f + 0.4f) + 0.4f * cosf(idle_state_elapsed * 3.1f);
        const float breath_y = 1.3f * cosf(idle_state_elapsed * 1.3f + 0.9f) + 0.4f * sinf(idle_state_elapsed * 2.7f);
        const Vector2<float> rest_target(idle_anchor_pf.x + breath_x, idle_anchor_pf.y + breath_y);
        steer_idle_to(rest_target, Vector2<float>(.0f, .0f), 4.5f, 7.5f, speed * 3.2f, speed * 0.75f, dt);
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
        steer_idle_to(target_pf, desired_vel, 5.5f, 8.5f, speed * 3.5f, speed * 0.65f, dt);
    }
    else if (idle_state == IdleBehaviorState::WristFidget)
    {
        const float T = (idle_state_duration > 0.2f) ? idle_state_duration : 0.6f;
        const float u = ImClamp(idle_state_elapsed / T, 0.0f, 1.0f);
        const float env = sinf(u * 3.14159265f);
        const float amp = 22.0f * env;
        const float ca = cosf(idle_fidget_angle), sa = sinf(idle_fidget_angle);
        const float ph = idle_state_elapsed * idle_fidget_freq;
        const float wx = amp * sinf(ph);
        const float wy = amp * 0.45f * sinf(ph * 2.0f + 0.6f);
        const Vector2<float> target_pf(idle_anchor_pf.x + wx * ca - wy * sa, idle_anchor_pf.y + wx * sa + wy * ca);

        const float dwx = amp * idle_fidget_freq * cosf(ph);
        const float dwy = amp * 0.90f * idle_fidget_freq * cosf(ph * 2.0f + 0.6f);
        const Vector2<float> desired_vel(dwx * ca - dwy * sa, dwx * sa + dwy * ca);
        steer_idle_to(target_pf, desired_vel, 12.0f, 16.0f, speed * 5.5f, speed * 1.15f, dt);
    }
    else // PreAimApproach
    {
        const float hx = 1.4f * sinf(idle_state_elapsed * 2.8f);
        const float hy = 1.4f * cosf(idle_state_elapsed * 2.3f);
        const Vector2<float> target_pf(idle_anchor_pf.x + hx, idle_anchor_pf.y + hy);
        steer_idle_to(target_pf, Vector2<float>(.0f, .0f), 3.4f, 6.2f, speed * 2.8f, speed * 0.58f, dt);
    }

    idle_pos_pf.x = ImClamp(idle_pos_pf.x, 36.0f, 476.0f);
    idle_pos_pf.y = ImClamp(idle_pos_pf.y, 28.0f, 356.0f);
    Vector2<float> screen_pos = playfield_to_screen(idle_pos_pf);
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
        reset_idle_state();
        has_prev_tangent = false;
        cur_close_flow = false;
        cur_stream_linear = false;
        prev_stream_active = false;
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
        reset_idle_state();
        has_prev_tangent = false;
        cur_close_flow = false;
        cur_stream_linear = false;
        prev_stream_active = false;
    }
    last_aim_update_time = now;
    last_aim_audio_time = audio_time;

    Vector2<float> cursor_pos = has_last_aim_pos ? last_aim_screen_pos : mouse_position();

    int32_t lead_time_ms = (int32_t)((cfg_fraction_modifier * 1000.0f + 150.0f) * rate);
    int32_t min_lead = (int32_t)(350.0f * rate);
    int32_t max_lead = (int32_t)(900.0f * rate);
    if (lead_time_ms < min_lead) lead_time_ms = min_lead;
    if (lead_time_ms > max_lead) lead_time_ms = max_lead;

    int32_t gap_from_prev_ms = 100000;
    if (current_beatmap.ready && current_beatmap.hit_object_idx > 0 && current_beatmap.hit_object_idx < current_beatmap.hit_objects.size())
    {
        const Circle &prev_c = current_beatmap.hit_objects[current_beatmap.hit_object_idx - 1];
        gap_from_prev_ms = circle.start_time - prev_c.end_time;
    }
    bool is_real_break = (current_beatmap.hit_object_idx == 0) || (gap_from_prev_ms >= (int32_t)(1000.0f * rate));

    int32_t idle_exit_lead_ms = lead_time_ms;
    if (was_idling)
    {
        Vector2<float> cur_pf = screen_to_playfield(cursor_pos);
        float d_pf = std::sqrt((circle.position.x - cur_pf.x) * (circle.position.x - cur_pf.x) +
                               (circle.position.y - cur_pf.y) * (circle.position.y - cur_pf.y));
        float adaptive_ms = (d_pf / 1.15f + 160.0f) * rate;
        if (adaptive_ms < 360.0f * rate) adaptive_ms = 360.0f * rate;
        if (adaptive_ms > 650.0f * rate) adaptive_ms = 650.0f * rate;
        if ((int32_t)adaptive_ms > idle_exit_lead_ms)
            idle_exit_lead_ms = (int32_t)adaptive_ms;
    }

    if (audio_time < circle.start_time - idle_exit_lead_ms)
    {
        if (cfg_aimbot_idle_wander && is_real_break)
        {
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

        // Short rhythm gap (< 1000 ms) between notes: coast smoothly with inertia into gentle hover
        float t_now = (float)now;
        float hx = 2.0f * sinf(t_now * 4.5f) + 0.8f * cosf(t_now * 8.1f);
        float hy = 2.0f * cosf(t_now * 4.1f) + 0.8f * sinf(t_now * 7.3f);
        if (!has_idle_anchor)
        {
            idle_anchor_pos = cursor_pos;
            short_pause_vel = has_prev_tangent ? (prev_exit_vel_screen * 0.45f) : Vector2<float>(.0f, .0f);
            has_idle_anchor = true;
            idle_anchor_elapsed = 0.0f;
        }
        float dt = ImGui::GetIO().DeltaTime;
        if (dt <= 0.0f || dt > 0.05f) dt = 0.016f;
        idle_anchor_elapsed += dt;
        idle_anchor_pos += short_pause_vel * dt;
        short_pause_vel = short_pause_vel * std::exp(-11.0f * dt);
        float blend = smootherstep(idle_anchor_elapsed / 0.12f);
        move_aim_cursor(idle_anchor_pos.x + hx * blend, idle_anchor_pos.y + hy * blend);
        return;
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
        move_mouse_to_target(circle.position, cursor_pos, time_left_ms);
    }
    else if (circle.type == HitObjectType::Slider)
    {
        if (audio_time < circle.start_time)
        {
            slider_initialized = false;
            move_mouse_to_target(circle.position, cursor_pos, time_left_ms, true);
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

            float t_slider = (float)now;
            float drift_x = 2.6f * sinf(t_slider * 5.2f);
            float drift_y = 2.6f * cosf(t_slider * 4.4f);
            Vector2<float> target_pf(slider_ball_x + target_offset.x * 0.5f + drift_x,
                                     slider_ball_y + target_offset.y * 0.5f + drift_y);
            Vector2<float> target_screen = playfield_to_screen(target_pf);

            float dt = ImGui::GetIO().DeltaTime;
            if (dt <= 0.0f || dt > 0.1f) dt = 0.016f;

            if (!slider_initialized)
            {
                slider_entry_pos = cursor_pos;
                slider_prev_screen = cursor_pos;
                slider_track_elapsed = 0.0f;
                slider_initialized = true;
            }

            slider_track_elapsed += dt;
            float blend = smootherstep(slider_track_elapsed / 0.06f);
            float x = slider_entry_pos.x + (target_screen.x - slider_entry_pos.x) * blend;
            float y = slider_entry_pos.y + (target_screen.y - slider_entry_pos.y) * blend;

            Vector2<float> vel_screen(x - slider_prev_screen.x, y - slider_prev_screen.y);
            float v_len = std::sqrt(vel_screen.x * vel_screen.x + vel_screen.y * vel_screen.y);
            if (v_len > dt * 35.0f)
            {
                prev_exit_tangent = vel_screen * (1.0f / v_len) * 80.0f;
                has_prev_tangent = true;
            }
            else
            {
                has_prev_tangent = false;
            }
            slider_prev_screen = Vector2<float>(x, y);
            move_aim_cursor(x, y);
        }
    }
    else if (circle.type == HitObjectType::Spinner && cfg_spins_per_minute)
    {
        auto &center = circle.position;
        constexpr float PI = 3.14159265f;
        constexpr float kBaseSpinRadius = 54.0f;

        if (audio_time < circle.start_time)
        {
            spinner_initialized = false;
            Vector2<float> approach_pt(center.x + kBaseSpinRadius, center.y);
            move_mouse_to_target(approach_pt, cursor_pos, time_left_ms, true);
        }
        else
        {
            float dt = ImGui::GetIO().DeltaTime;
            if (dt <= 0.0f || dt > 0.1f) dt = 0.016f;

            if (!spinner_initialized)
            {
                Vector2<float> screen_center = playfield_to_screen(center);
                float dx = cursor_pos.x - screen_center.x;
                float dy = cursor_pos.y - screen_center.y;
                spinner_angle = (dx * dx + dy * dy > 4.0f) ? atan2f(dy, dx) : 0.0f;
                spinner_elapsed = 0.0f;
                spinner_entry_screen = cursor_pos;
                spinner_initialized = true;
            }

            spinner_elapsed += dt;
            spinner_phase += dt * 2.6f;

            float wobble_radius = kBaseSpinRadius + 9.0f * sinf(spinner_angle * 1.25f + spinner_phase) + 4.0f * cosf(spinner_phase * 1.9f);
            float center_off_x = 5.5f * cosf(spinner_phase * 0.75f);
            float center_off_y = 5.5f * sinf(spinner_phase * 1.05f);

            Vector2<float> next_point_on_circle(
                center.x + center_off_x + wobble_radius * cosf(spinner_angle),
                center.y + center_off_y + wobble_radius * sinf(spinner_angle));
            Vector2<float> target_screen = playfield_to_screen(next_point_on_circle);

            // Smoothly blend from entry cursor position into the spin orbit (~120 ms)
            float entry_blend = smootherstep(spinner_elapsed / 0.12f);
            float x = spinner_entry_screen.x + (target_screen.x - spinner_entry_screen.x) * entry_blend;
            float y = spinner_entry_screen.y + (target_screen.y - spinner_entry_screen.y) * entry_blend;
            move_aim_cursor(x, y);

            float three_pi = 3.0f * PI;
            if (rate > 1.0f)
                three_pi /= rate;
            float speed_mod = 1.0f + 0.08f * sinf(spinner_phase * 1.7f);
            spinner_angle += (cfg_spins_per_minute / three_pi) * dt * speed_mod;
            if (spinner_angle > 2.0f * PI)
                spinner_angle -= 2.0f * PI;

            prev_exit_tangent = Vector2<float>(-sinf(spinner_angle) * 80.0f, cosf(spinner_angle) * 80.0f);
            has_prev_tangent = true;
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
        cur_stream_linear = false;
        prev_stream_active = false;
        prev_exit_vel_screen = Vector2<float>(.0f, .0f);
        settled_wait_time = 0.0f;
        reset_idle_state();
        slider_initialized = false;
        spinner_initialized = false;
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
    has_idle_anchor = false;
}

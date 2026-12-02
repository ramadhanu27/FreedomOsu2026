#include "legacy/features/relax.h"
#include "legacy/window.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

static char current_click = 'Z';
static char active_key = 0;
static double keydown_time = 0.0;
static double keyup_delay = 0.0;
static bool active_hold_by_audio = false;
static int32_t hold_until_audio_time = 0;

static uint32_t relax_rng_state = 0x517CC1B7u;
static size_t relax_idx = 0;
static size_t last_hit_idx = (size_t)-1;
static int32_t human_timing_offset_ms = 0;
static int32_t last_press_audio_time = INT32_MIN;
static int32_t last_relax_audio_time = INT32_MIN;
static int32_t last_pressed_start_time = INT32_MIN;
static int32_t last_pressed_end_time = INT32_MIN;
static HitObjectType last_pressed_type = HitObjectType::Circle;
static int singletap_run_left = 0;
static int alt_run_left = 0;

static inline float relax_rand_unit()
{
    uint32_t x = relax_rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    relax_rng_state = x;
    return (float)(x & 0x00FFFFFFu) / (float)0x01000000u;
}

static inline float get_relax_playback_rate()
{
    if (cfg_timewarp_enabled && cfg_timewarp_playback_rate > 5.0)
        return (float)(cfg_timewarp_playback_rate / 100.0);
    if (current_beatmap.mods & Mods::DoubleTime)
        return 1.5f;
    if (current_beatmap.mods & Mods::HalfTime)
        return 0.75f;
    return 1.0f;
}

void relax_release_active_key()
{
    if (active_key)
    {
        send_keyboard_input(active_key, KEYEVENTF_KEYUP);
        active_key = 0;
    }
    keydown_time = 0.0;
    keyup_delay = 0.0;
    active_hold_by_audio = false;
    hold_until_audio_time = 0;
}

// Resolve dominant and secondary keys from user bindings (guards against single-key or identical binds)
static void get_relax_key_pair(char &dom_key, char &alt_key)
{
    const char left = left_click[0];
    const char right = right_click[0];
    if (cfg_relax_dominant_key == 1)
    {
        dom_key = right ? right : left;
        alt_key = (left && left != dom_key) ? left : 0;
    }
    else
    {
        dom_key = left ? left : right;
        alt_key = (right && right != dom_key) ? right : 0;
    }
}

static void reset_relax_pattern_state()
{
    last_hit_idx = (size_t)-1;
    human_timing_offset_ms = 0;
    last_press_audio_time = INT32_MIN;
    last_pressed_start_time = INT32_MIN;
    last_pressed_end_time = INT32_MIN;
    last_pressed_type = HitObjectType::Circle;
    singletap_run_left = 0;
    alt_run_left = 0;
}

// Pick the next click key using beatmap object timing (immune to RNG hit offset jitter)
static char choose_relax_key(const Circle &circle, const float rate)
{
    char dom_key = 0;
    char alt_key = 0;
    get_relax_key_pair(dom_key, alt_key);
    if (!dom_key)
        return 0;
    if (!alt_key)
        return dom_key;

    const char other_key = (current_click == dom_key) ? alt_key : dom_key;
    const bool has_prev = (last_pressed_start_time != INT32_MIN && circle.start_time >= last_pressed_start_time);
    const float real_gap_ms = has_prev ? (float)(circle.start_time - last_pressed_start_time) / rate : 10000.0f;
    const float rest_gap_ms = (has_prev && last_pressed_end_time != INT32_MIN && circle.start_time >= last_pressed_end_time)
        ? (float)(circle.start_time - last_pressed_end_time) / rate
        : real_gap_ms;

    if (cfg_relax_style != 'a')
    {
        singletap_run_left = 0;
        alt_run_left = 0;
        if (cfg_relax_alt_streams && has_prev && real_gap_ms <= cfg_relax_alt_threshold_ms)
            return other_key;
        return dom_key;
    }

    if (!cfg_relax_human_alt)
    {
        singletap_run_left = 0;
        alt_run_left = 0;
        return has_prev ? other_key : dom_key;
    }

    if (!has_prev)
    {
        singletap_run_left = 0;
        alt_run_left = 0;
        return dom_key;
    }

    // Fast streams/bursts and sub-135ms safety floor always alternate to prevent fingerlock
    if (real_gap_ms < 135.0f || real_gap_ms <= cfg_relax_alt_threshold_ms)
    {
        singletap_run_left = 0;
        alt_run_left = 0;
        return other_key;
    }

    // Tight circle follow-up right after releasing a slider should alternate cleanly
    if (last_pressed_type == HitObjectType::Slider && rest_gap_ms <= cfg_relax_alt_threshold_ms * 0.55f)
    {
        singletap_run_left = 0;
        return other_key;
    }

    const float bias_ratio = ImClamp(cfg_relax_alt_singletap_bias / 100.0f, 0.0f, 1.0f);
    if (bias_ratio <= 0.005f)
    {
        singletap_run_left = 0;
        alt_run_left = 0;
        return other_key;
    }

    float next_gap_ms = 10000.0f;
    if (relax_idx + 1 < current_beatmap.hit_objects.size())
        next_gap_ms = (float)(current_beatmap.hit_objects[relax_idx + 1].start_time - circle.start_time) / rate;
    const bool incoming_fast_next = (circle.type == HitObjectType::Circle && next_gap_ms <= cfg_relax_alt_threshold_ms);

    if (rest_gap_ms >= 420.0f || last_pressed_type == HitObjectType::Spinner)
    {
        singletap_run_left = 0;
        alt_run_left = 0;
        const float reset_prob = ImClamp(0.95f * (1.0f - std::pow(1.0f - bias_ratio, 2.2f)), 0.0f, 0.95f);
        if (relax_rand_unit() < reset_prob)
        {
            if (!incoming_fast_next)
                singletap_run_left = 1 + (int)(relax_rand_unit() * (1.0f + 2.0f * bias_ratio));
            return dom_key;
        }
        return other_key;
    }

    if (incoming_fast_next)
    {
        singletap_run_left = 0;
        alt_run_left = 0;
        if (real_gap_ms <= cfg_relax_alt_threshold_ms * 1.15f)
            return other_key;
        return (relax_rand_unit() < (0.45f + 0.45f * bias_ratio)) ? dom_key : other_key;
    }

    if (singletap_run_left > 0)
    {
        singletap_run_left--;
        return dom_key;
    }

    if (alt_run_left > 0)
    {
        const bool boundary = (last_pressed_type == HitObjectType::Slider || circle.new_combo);
        if (!boundary || relax_rand_unit() >= (0.35f + 0.45f * bias_ratio))
        {
            alt_run_left--;
            return other_key;
        }
        alt_run_left = 0;
    }

    const float effective_gap = (last_pressed_type == HitObjectType::Slider) ? (rest_gap_ms + 40.0f) : real_gap_ms;
    const float slow_factor = ImClamp((effective_gap - cfg_relax_alt_threshold_ms) / 140.0f, 0.20f, 1.0f);

    float p_singletap = bias_ratio * (0.35f + 0.65f * slow_factor);
    if (last_pressed_type == HitObjectType::Slider)
        p_singletap += 0.18f * bias_ratio;
    if (circle.new_combo)
        p_singletap += 0.15f * bias_ratio;
    p_singletap = ImClamp(p_singletap, 0.0f, 0.95f);

    if (relax_rand_unit() < p_singletap)
    {
        // Sustain 2..5 dominant taps in a row so transitions feel deliberate rather than random
        singletap_run_left = 1 + (int)(relax_rand_unit() * (1.0f + 3.0f * bias_ratio * slow_factor));
        return dom_key;
    }

    alt_run_left = 1 + (int)(relax_rand_unit() * (4.0f - 2.0f * bias_ratio * slow_factor));
    return other_key;
}

void update_relax_beatmap(const int32_t audio_time)
{
    if (!cfg_relax_lock)
    {
        relax_release_active_key();
        last_relax_audio_time = INT32_MIN;
        reset_relax_pattern_state();
        return;
    }

    const float rate = get_relax_playback_rate();

    // Detect seek / Skip Intro so held keys release and relax_idx resyncs cleanly
    if (last_relax_audio_time != INT32_MIN && std::abs(audio_time - last_relax_audio_time) > (int32_t)(450.0f * rate))
    {
        relax_release_active_key();
        relax_idx = 0;
        while (relax_idx < current_beatmap.hit_objects.size())
        {
            const Circle &c = current_beatmap.hit_objects[relax_idx];
            if (!c.clicked && c.end_time >= audio_time - (int32_t)(75.0f * rate))
                break;
            relax_idx++;
        }
        reset_relax_pattern_state();
    }
    last_relax_audio_time = audio_time;

    // Handle active key release (audio_time for Sliders/Spinners, wall-clock for Circles)
    if (active_key)
    {
        if (active_hold_by_audio)
        {
            if (audio_time >= hold_until_audio_time)
                relax_release_active_key();
        }
        else if (keydown_time > 0.0 && ((ImGui::GetTime() - keydown_time) * 1000.0 >= keyup_delay))
        {
            relax_release_active_key();
        }
    }

    if (current_beatmap.hit_objects.empty())
        return;

    // Advance relax_idx past clicked notes or expired grace windows
    while (relax_idx < current_beatmap.hit_objects.size())
    {
        const Circle &c = current_beatmap.hit_objects[relax_idx];
        if (c.clicked)
        {
            relax_idx++;
            continue;
        }

        int32_t post_grace_ms = cfg_aimbot_lock ? (int32_t)(25.0f * rate) : (int32_t)(75.0f * rate);
        if (relax_idx + 1 < current_beatmap.hit_objects.size())
        {
            int32_t next_start = current_beatmap.hit_objects[relax_idx + 1].start_time;
            int32_t gap = next_start - c.end_time;
            int32_t max_safe = (int32_t)(gap * 0.65f);
            if (max_safe < (int32_t)(8.0f * rate))
                max_safe = (int32_t)(8.0f * rate);
            if (post_grace_ms > max_safe)
                post_grace_ms = max_safe;
        }
        if (c.type != HitObjectType::Circle)
            post_grace_ms = (std::min)(post_grace_ms, (int32_t)(20.0f * rate));

        if (audio_time > c.end_time + post_grace_ms)
        {
            relax_idx++;
            continue;
        }
        break;
    }

    if (relax_idx >= current_beatmap.hit_objects.size())
        return;

    Circle &circle = current_beatmap.hit_objects[relax_idx];

    if (last_hit_idx != relax_idx)
    {
        last_hit_idx = relax_idx;
        // Centered triangular distribution for natural early/late Unstable Rate
        float sym = relax_rand_unit() - relax_rand_unit(); // [-1, 1]
        int32_t off = (int32_t)std::lround(sym * (cfg_relax_timing_spread * 0.5f) * rate);

        if (circle.type == HitObjectType::Slider && off > (int32_t)(10.0f * rate))
            off = (int32_t)(10.0f * rate);

        if (relax_idx + 1 < current_beatmap.hit_objects.size())
        {
            int32_t next_start = current_beatmap.hit_objects[relax_idx + 1].start_time;
            int32_t latest_safe = (next_start - circle.start_time) - (int32_t)(14.0f * rate);
            if (off > latest_safe)
                off = latest_safe;
        }
        human_timing_offset_ms = off;
    }

    const bool valid_timing = audio_time >= (circle.start_time + human_timing_offset_ms);
    if (!valid_timing || circle.clicked)
        return;

    bool valid_position = true;
    if (cfg_relax_check_pos && circle.type != HitObjectType::Spinner && current_beatmap.scaled_hit_object_radius > 1.0f)
    {
        Vector2<float> mouse_pos = mouse_position();
        Vector2<float> screen_pos = playfield_to_screen(circle.position);
        float dx = mouse_pos.x - screen_pos.x;
        float dy = mouse_pos.y - screen_pos.y;
        float dist_sq = dx * dx + dy * dy;
        float r = current_beatmap.scaled_hit_object_radius;
        if (cfg_aimbot_lock)
            r *= 1.08f;
        valid_position = (dist_sq <= r * r);
    }

    if (!valid_position)
        return;

    const char key_to_press = choose_relax_key(circle, rate);
    if (!key_to_press)
        return;

    if (active_key)
        relax_release_active_key();

    current_click = key_to_press;
    send_keyboard_input(current_click, 0);
    active_key = current_click;
    last_press_audio_time = audio_time;
    last_pressed_start_time = circle.start_time;
    last_pressed_end_time = circle.end_time;
    last_pressed_type = circle.type;

    FR_INFO("Relax hit %zu!, %d %d (off=%d)", relax_idx, circle.start_time, circle.end_time, human_timing_offset_ms);

    if (circle.end_time > circle.start_time)
    {
        active_hold_by_audio = true;
        hold_until_audio_time = circle.end_time;
        if (relax_idx + 1 < current_beatmap.hit_objects.size())
        {
            int32_t next_start = current_beatmap.hit_objects[relax_idx + 1].start_time;
            int32_t limit = next_start - (int32_t)(6.0f * rate);
            if (limit > circle.start_time && hold_until_audio_time > limit)
                hold_until_audio_time = limit;
        }
    }
    else
    {
        active_hold_by_audio = false;
        double base_hold = 34.0 + relax_rand_unit() * 24.0;
        if (relax_idx + 1 < current_beatmap.hit_objects.size())
        {
            double real_gap_ms = (double)(current_beatmap.hit_objects[relax_idx + 1].start_time - circle.start_time) / (double)rate;
            if (real_gap_ms > 10.0 && base_hold > real_gap_ms * 0.65)
                base_hold = real_gap_ms * 0.65;
            if (base_hold < 14.0)
                base_hold = 14.0;
        }
        keyup_delay = base_hold;
        keydown_time = ImGui::GetTime();
    }

    circle.clicked = true;
    relax_idx++;
}

void update_relax(Circle &, const int32_t audio_time)
{
    update_relax_beatmap(audio_time);
}

void relax_on_beatmap_load()
{
    relax_release_active_key();
    relax_idx = 0;
    last_relax_audio_time = INT32_MIN;
    reset_relax_pattern_state();

    char dom_key = 0;
    char alt_key = 0;
    get_relax_key_pair(dom_key, alt_key);
    current_click = dom_key ? dom_key : (alt_key ? alt_key : 'Z');
}

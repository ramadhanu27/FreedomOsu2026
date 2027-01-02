#include "legacy/features/relax.h"
#include "legacy/features/aimbot.h"
#include "legacy/hitobject.h"
#include "legacy/window.h"
#include "features/relax_imperfect.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

static char current_click = 'Z';
int32_t g_legacy_relax_last_offset_ms = 0;
char g_legacy_relax_last_key = 'Z';
static char active_key = 0;
static double keydown_time = 0.0;
static double keyup_delay = 0.0;
static bool active_hold_by_audio = false;
static int32_t hold_until_audio_time = 0;

static uint32_t relax_rng_state = 0x517CC1B7u;
static size_t relax_idx = 0;
static size_t last_hit_idx = (size_t)-1;
static int32_t human_timing_offset_ms = 0;
static float prev_human_offset_ms = 0.0f;
static float smoothed_frame_audio_ms = 0.0f;
static int32_t last_press_audio_time = INT32_MIN;
static int32_t last_relax_audio_time = INT32_MIN;
static int32_t last_pressed_start_time = INT32_MIN;
static int32_t last_pressed_end_time = INT32_MIN;
static HitObjectType last_pressed_type = HitObjectType::Circle;
static int singletap_run_left = 0;
static int alt_run_left = 0;
static int legacy_miss_cooldown = 0;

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
    return get_beatmap_playback_rate();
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
    prev_human_offset_ms = 0.0f;
    last_press_audio_time = INT32_MIN;
    last_pressed_start_time = INT32_MIN;
    last_pressed_end_time = INT32_MIN;
    last_pressed_type = HitObjectType::Circle;
    singletap_run_left = 0;
    alt_run_left = 0;
    legacy_miss_cooldown = 0;
}

static inline float get_effective_legacy_od()
{
    if (od_setting.enabled)
        return ImClamp(od_setting.calculated_value, 0.0f, 11.0f);
    float od = current_beatmap.overall_difficulty;
    if (current_beatmap.mods & Mods::HardRock)
        od = (std::min)(10.0f, od * 1.4f);
    else if (current_beatmap.mods & Mods::Easy)
        od *= 0.5f;
    return ImClamp(od, 0.0f, 11.0f);
}

// Compute symmetric human hit offset with stream momentum, smooth slider scaling, and safe overlap clamps
static int32_t compute_human_timing_offset(const Circle &circle, const size_t idx, const float rate)
{
    if (cfg_relax_timing_spread <= 0.01f)
    {
        prev_human_offset_ms = 0.0f;
        return 0;
    }

    float prev_gap_ms = 1000.0f;
    if (last_pressed_start_time != INT32_MIN && circle.start_time > last_pressed_start_time)
        prev_gap_ms = (float)(circle.start_time - last_pressed_start_time) / rate;
    else if (idx > 0)
        prev_gap_ms = (float)(circle.start_time - current_beatmap.hit_objects[idx - 1].start_time) / rate;

    float next_gap_ms = 1000.0f;
    if (idx + 1 < current_beatmap.hit_objects.size())
        next_gap_ms = (float)(current_beatmap.hit_objects[idx + 1].start_time - circle.start_time) / rate;

    const float effective_od = get_effective_legacy_od();
    const RelaxOdWindows win = compute_osu_od_windows(effective_od);
    float half_spread_ms = (cfg_relax_timing_spread * 0.5f) * rate;
    if (cfg_relax_nerve_drift && current_beatmap.hit_objects.size() >= 10)
    {
        const float progress = (float)idx / (float)current_beatmap.hit_objects.size();
        if (progress > 0.68f)
            half_spread_ms *= (1.0f + ImClamp((progress - 0.68f) / 0.32f, 0.0f, 1.0f) * 0.25f);
    }
    if (circle.type == HitObjectType::Slider)
    {
        const float safe_od_half = win.hit300_ms * 0.85f * rate;
        if (half_spread_ms > safe_od_half)
            half_spread_ms = safe_od_half;
    }

    const float sym = relax_rand_unit() - relax_rand_unit(); // Triangular [-1, 1]
    float target_off = sym * half_spread_ms;

    const float min_gap = (std::min)(prev_gap_ms, next_gap_ms);
    if (min_gap <= 145.0f)
    {
        // Streams naturally have tighter variance and slight timing momentum across consecutive taps
        const float stream_scale = ImClamp(0.62f + ((min_gap - 90.0f) / 55.0f) * 0.30f, 0.62f, 0.92f);
        target_off = target_off * stream_scale;
        target_off = prev_human_offset_ms * 0.32f + target_off * 0.68f;
    }

    if (circle.type == HitObjectType::Slider)
    {
        // Scale symmetrically so Slider hits never skew toward the early side
        target_off *= 0.72f;
        if (target_off > 0.0f)
        {
            const int32_t slider_dur = circle.end_time - circle.start_time;
            if (slider_dur > 0)
            {
                const float max_slider_late = (std::max)(4.0f * rate, (float)slider_dur * 0.45f);
                if (target_off > max_slider_late)
                    target_off = max_slider_late;
            }
        }
    }
    else
    {
        // Allow wide Timing Spread / positive Timing Offset to reach 100 and 50 naturally
        // while keeping total offset safely inside the outer 50 window (avoid unintended Misses)
        const float center_bias_f = cfg_relax_timing_offset * rate;
        const float max_50_safe = (std::max)(win.hit100_ms, win.hit50_ms - 8.0f) * rate;
        const float clamped_total = ImClamp(center_bias_f + target_off, -max_50_safe, max_50_safe);
        target_off = clamped_total - center_bias_f;
    }

    prev_human_offset_ms = target_off;

    int32_t off = (int32_t)std::lround(target_off);
    if (last_pressed_start_time != INT32_MIN && circle.start_time > last_pressed_start_time)
    {
        const int32_t earliest_safe = (last_pressed_start_time - circle.start_time) + (int32_t)(10.0f * rate);
        if (off < earliest_safe)
            off = earliest_safe;
    }
    if (idx + 1 < current_beatmap.hit_objects.size())
    {
        const int32_t next_start = current_beatmap.hit_objects[idx + 1].start_time;
        int32_t latest_safe = (next_start - circle.start_time) - (int32_t)(14.0f * rate);
        if (latest_safe < 0)
            latest_safe = 0;
        if (off > latest_safe)
            off = latest_safe;
    }
    return off;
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
        smoothed_frame_audio_ms = 0.0f;
        reset_relax_pattern_state();
        return;
    }

    const float rate = get_relax_playback_rate();
    const int32_t frame_delta = (last_relax_audio_time != INT32_MIN) ? (audio_time - last_relax_audio_time) : 0;

    // Detect seek / Skip Intro so held keys release and relax_idx resyncs cleanly
    if (last_relax_audio_time != INT32_MIN && std::abs(frame_delta) > (int32_t)(450.0f * rate))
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
        smoothed_frame_audio_ms = 0.0f;
        reset_relax_pattern_state();
    }
    else if (frame_delta > 0 && frame_delta <= (int32_t)(45.0f * rate))
    {
        const float sample = (float)frame_delta;
        smoothed_frame_audio_ms = (smoothed_frame_audio_ms <= 0.1f)
            ? sample
            : (smoothed_frame_audio_ms * 0.85f + sample * 0.15f);
    }
    last_relax_audio_time = audio_time;

    char released_key_this_frame = 0;
    // Handle active key release (audio_time for Sliders/Spinners, wall-clock for Circles)
    if (active_key)
    {
        if (active_hold_by_audio)
        {
            if (audio_time >= hold_until_audio_time)
            {
                released_key_this_frame = active_key;
                relax_release_active_key();
            }
        }
        else if (keydown_time > 0.0 && ((ImGui::GetTime() - keydown_time) * 1000.0 >= keyup_delay))
        {
            released_key_this_frame = active_key;
            relax_release_active_key();
        }
    }

    if (current_beatmap.hit_objects.empty())
        return;

    // Advance relax_idx past clicked notes or expired grace windows
    while (relax_idx < current_beatmap.hit_objects.size())
    {
        const Circle &c = current_beatmap.hit_objects[relax_idx];
        if (c.clicked || c.skip_miss)
        {
            relax_idx++;
            continue;
        }

        const float late_offset_ms = (std::max)(0.0f, cfg_relax_timing_offset);
        const float aim_grace_ms = (std::max)(32.0f, late_offset_ms + cfg_relax_timing_spread * 0.60f + 24.0f);
        int32_t post_grace_ms = cfg_aimbot_lock ? (int32_t)(aim_grace_ms * rate) : (int32_t)((75.0f + late_offset_ms) * rate);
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
        circle.skip_miss = false;
        circle.planned_hit_off_ms = 0;

        float prev_gap_real_ms = 1000.0f;
        if (last_pressed_start_time != INT32_MIN && circle.start_time > last_pressed_start_time)
            prev_gap_real_ms = (float)(circle.start_time - last_pressed_start_time) / rate;
        else if (relax_idx > 0)
            prev_gap_real_ms = (float)(circle.start_time - current_beatmap.hit_objects[relax_idx - 1].start_time) / rate;

        float next_gap_bm_ms = -1.0f;
        float next_gap_real_ms = 1000.0f;
        if (relax_idx + 1 < current_beatmap.hit_objects.size())
        {
            next_gap_bm_ms = (float)(current_beatmap.hit_objects[relax_idx + 1].start_time - circle.start_time);
            next_gap_real_ms = next_gap_bm_ms / rate;
        }
        const bool is_tight_stream = (prev_gap_real_ms <= 165.0f || next_gap_real_ms <= 165.0f);

        const RelaxJudgementRoll jroll = roll_imperfect_judgement(
            relax_rand_unit(), cfg_relax_imperfect_enabled,
            cfg_relax_chance_100, cfg_relax_chance_50, cfg_relax_chance_miss,
            circle.type == HitObjectType::Circle, is_tight_stream, legacy_miss_cooldown);

        if (jroll == RelaxJudgementRoll::Miss)
        {
            circle.skip_miss = true;
            circle.planned_hit_off_ms = 0;
            human_timing_offset_ms = 0;
            prev_human_offset_ms = 0.0f;
            relax_idx++;
            return;
        }
        else if (jroll == RelaxJudgementRoll::Hit100 || jroll == RelaxJudgementRoll::Hit50)
        {
            const float raw_imp = sample_imperfect_offset_ms(
                jroll, get_effective_legacy_od(), cfg_relax_miss_bias,
                relax_rand_unit(), relax_rand_unit(), next_gap_bm_ms, cfg_relax_timing_offset);
            int32_t target_from_start = (int32_t)std::lround(raw_imp);
            if (last_pressed_start_time != INT32_MIN && circle.start_time > last_pressed_start_time)
            {
                const int32_t earliest_safe = (last_pressed_start_time - circle.start_time) + (int32_t)(12.0f * rate);
                if (target_from_start < earliest_safe)
                    target_from_start = earliest_safe;
            }
            if (relax_idx + 1 < current_beatmap.hit_objects.size())
            {
                const int32_t next_start = current_beatmap.hit_objects[relax_idx + 1].start_time;
                int32_t latest_safe = (next_start - circle.start_time) - (int32_t)(16.0f * rate);
                if (latest_safe < 0) latest_safe = 0;
                if (target_from_start > latest_safe)
                    target_from_start = latest_safe;
            }
            const int32_t center_bias_ms_r = (int32_t)std::lround(cfg_relax_timing_offset * rate);
            human_timing_offset_ms = target_from_start - center_bias_ms_r;
            prev_human_offset_ms = (float)human_timing_offset_ms;
            circle.planned_hit_off_ms = target_from_start;
        }
        else
        {
            human_timing_offset_ms = compute_human_timing_offset(circle, relax_idx, rate);
            const int32_t center_bias_ms_r = (int32_t)std::lround(cfg_relax_timing_offset * rate);
            circle.planned_hit_off_ms = center_bias_ms_r + human_timing_offset_ms;
        }
    }

    const int32_t center_bias_ms = (int32_t)std::lround(cfg_relax_timing_offset * rate);
    const bool valid_timing = audio_time >= (circle.start_time + center_bias_ms + human_timing_offset_ms);
    if (!valid_timing || circle.clicked)
        return;

    bool valid_position = true;
    if (cfg_relax_check_pos && circle.type != HitObjectType::Spinner && current_beatmap.scaled_hit_object_radius > 1.0f)
    {
        Vector2<float> screen_pos = playfield_to_screen(circle.position);
        float r = current_beatmap.scaled_hit_object_radius;
        if (cfg_aimbot_lock)
            r *= 0.96f; // Wait until Aimbot is genuinely inside the true hitobject circle
        const float r_sq = r * r;

        auto within_radius = [&](const Vector2<float> &p) -> bool
        {
            const float dx = p.x - screen_pos.x;
            const float dy = p.y - screen_pos.y;
            return (dx * dx + dy * dy) <= r_sq;
        };

        valid_position = within_radius(mouse_position());
        // Aimbot's MOUSEEVENTF_MOVE from this frame precedes our KEYDOWN in Windows FIFO input order
        if (!valid_position && cfg_aimbot_lock)
        {
            Vector2<float> aim_pos;
            if (aimbot_get_last_screen_pos(aim_pos))
                valid_position = within_radius(aim_pos);
        }
    }

    if (!valid_position)
        return;

    char key_to_press = choose_relax_key(circle, rate);
    if (!key_to_press)
        return;

    // Avoid same-frame KEYUP+KEYDOWN on the identical key (catches keys released at top of this frame too)
    const char blocked_key = active_key ? active_key : released_key_this_frame;
    if (blocked_key && blocked_key == key_to_press)
    {
        char dom_key = 0;
        char alt_key = 0;
        get_relax_key_pair(dom_key, alt_key);
        if (alt_key)
            key_to_press = (blocked_key == dom_key) ? alt_key : dom_key;
    }

    if (active_key)
        relax_release_active_key();

    current_click = key_to_press;
    send_keyboard_input(current_click, 0);
    active_key = current_click;
    g_legacy_relax_last_offset_ms = human_timing_offset_ms;
    g_legacy_relax_last_key = current_click;
    last_press_audio_time = audio_time;
    last_pressed_start_time = circle.start_time;
    last_pressed_end_time = circle.end_time;
    last_pressed_type = circle.type;

    FR_INFO("Relax hit %zu!, %d %d (off=%d)", relax_idx, circle.start_time, circle.end_time, human_timing_offset_ms);

    if (cfg_relax_hold_sliders && circle.end_time > circle.start_time)
    {
        active_hold_by_audio = true;
        const int32_t dur_ms = circle.end_time - circle.start_time;
        const int32_t early_tail = (circle.type == HitObjectType::Slider && dur_ms > (int32_t)(140.0f * rate))
            ? (int32_t)((2.0f + relax_rand_unit() * 12.0f) * rate)
            : 0;
        const int32_t safe_tail_floor = (std::max)(circle.start_time, circle.end_time - (int32_t)(18.0f * rate));
        hold_until_audio_time = (std::max)(safe_tail_floor, circle.end_time - early_tail);
        if (relax_idx + 1 < current_beatmap.hit_objects.size())
        {
            const int32_t next_start = current_beatmap.hit_objects[relax_idx + 1].start_time;
            const int32_t release_margin = (int32_t)(std::max)(8.0f * rate, smoothed_frame_audio_ms * 0.40f);
            const int32_t limit = next_start - release_margin;
            if (limit > circle.start_time && hold_until_audio_time > limit)
                hold_until_audio_time = (limit > safe_tail_floor) ? limit : safe_tail_floor;
        }
    }
    else
    {
        active_hold_by_audio = false;
        double base_hold = (double)ImClamp(cfg_relax_tap_hold_ms, 18.0f, 85.0f) * (0.78 + 0.44 * relax_rand_unit());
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
    smoothed_frame_audio_ms = 0.0f;
    reset_relax_pattern_state();

    char dom_key = 0;
    char alt_key = 0;
    get_relax_key_pair(dom_key, alt_key);
    current_click = dom_key ? dom_key : (alt_key ? alt_key : 'Z');
}

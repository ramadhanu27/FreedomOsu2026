#pragma once

#include "imgui.h"
#include "imgui_internal.h"

enum class RelaxJudgementRoll : int
{
    Hit300 = 0,
    Hit100 = 1,
    Hit50 = 2,
    Miss = 3
};

struct RelaxOdWindows
{
    float hit300_ms;
    float hit100_ms;
    float hit50_ms;
};

// Standard osu! hit windows in beatmap-clock milliseconds (independent of playback rate)
inline RelaxOdWindows compute_osu_od_windows(float od)
{
    const float clamped = ImClamp(od, 0.0f, 11.0f);
    RelaxOdWindows w;
    w.hit300_ms = ImMax(14.0f, 79.5f - 6.0f * clamped);
    w.hit100_ms = ImMax(w.hit300_ms + 18.0f, 139.5f - 8.0f * clamped);
    w.hit50_ms = ImMax(w.hit100_ms + 22.0f, 199.5f - 10.0f * clamped);
    return w;
}

inline RelaxJudgementRoll roll_imperfect_judgement(
    float u_roll,
    bool enabled,
    float chance_100,
    float chance_50,
    float chance_miss,
    bool is_circle,
    bool is_tight_stream,
    int &miss_cooldown)
{
    if (miss_cooldown > 0)
        miss_cooldown--;

    if (!enabled || !is_circle)
        return RelaxJudgementRoll::Hit300;

    float p100 = ImClamp(chance_100, 0.0f, 50.0f);
    float p50 = ImClamp(chance_50, 0.0f, 25.0f);
    float pmiss = ImClamp(chance_miss, 0.0f, 20.0f);
    const float total = pmiss + p50 + p100;
    if (total <= 0.01f)
        return RelaxJudgementRoll::Hit300;
    if (total > 100.0f)
    {
        const float sc = 100.0f / total;
        pmiss *= sc;
        p50 *= sc;
        p100 *= sc;
    }

    const float u = ImClamp(u_roll, 0.0f, 0.999999f) * 100.0f;
    if (u < pmiss)
    {
        // Guard against consecutive forced misses or mid-stream Notelock chains
        if (!is_tight_stream && miss_cooldown == 0)
        {
            miss_cooldown = 3;
            return RelaxJudgementRoll::Miss;
        }
        return (p100 > 0.5f) ? RelaxJudgementRoll::Hit100 : RelaxJudgementRoll::Hit300;
    }
    if (u < pmiss + p50)
        return RelaxJudgementRoll::Hit50;
    if (u < pmiss + p50 + p100)
        return RelaxJudgementRoll::Hit100;
    return RelaxJudgementRoll::Hit300;
}

inline float sample_imperfect_offset_ms(
    RelaxJudgementRoll roll,
    float od,
    int err_bias_mode,
    float u_mag,
    float u_dir,
    float next_gap_beatmap_ms,
    float timing_offset_bias_ms = 0.0f)
{
    if (roll != RelaxJudgementRoll::Hit100 && roll != RelaxJudgementRoll::Hit50)
        return 0.0f;

    const RelaxOdWindows win = compute_osu_od_windows(od);
    float min_mag = 0.0f;
    float max_mag = 0.0f;
    float skewed = u_mag;

    if (roll == RelaxJudgementRoll::Hit100)
    {
        min_mag = win.hit300_ms + 7.5f;
        max_mag = win.hit100_ms - 8.0f;
        skewed = u_mag * u_mag; // Clustered organically near the 300/100 boundary
    }
    else
    {
        min_mag = win.hit100_ms + 8.0f;
        max_mag = win.hit50_ms - 10.0f;
        skewed = 0.15f + 0.70f * u_mag; // Spread cleanly inside the 50 window (avoid clumping near 100 edge)
    }
    if (max_mag < min_mag + 2.0f)
        max_mag = min_mag + 2.0f;

    const float mag = min_mag + (max_mag - min_mag) * ImClamp(skewed, 0.0f, 1.0f);

    float early_prob = ImClamp(0.60f - timing_offset_bias_ms * 0.02f, 0.14f, 0.86f);
    if (err_bias_mode == 1) early_prob = 0.86f;
    else if (err_bias_mode == 2) early_prob = 0.14f;

    float sign = (u_dir < early_prob) ? -1.0f : 1.0f;
    if (sign > 0.0f && next_gap_beatmap_ms > 0.0f && next_gap_beatmap_ms < mag + 24.0f)
        sign = -1.0f;

    return sign * mag;
}

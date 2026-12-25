#include "legacy/hitobject.h"
#include "features/replay_motion.h"

BeatmapData current_beatmap;
ReplayData current_replay;

bool beatmap_loaded = false;
bool mods_updated = false;
bool start_parse_replay = false;

bool scene_is_game(Scene *current_scene_ptr)
{
    if (current_scene_ptr == 0) return false;
    return *current_scene_ptr == Scene::GAME;
}

bool is_playing(uintptr_t audio_time_ptr)
{
    if (audio_time_ptr == 0) return false;
    return *(bool *)(audio_time_ptr + OSU_AUDIO_TIME_IS_PLAYING_OFFSET);
}

bool is_replay_mode(uintptr_t osu_manager_ptr)
{
    if (osu_manager_ptr == 0) return false;
    uintptr_t osu_manager = *(uintptr_t *)(osu_manager_ptr);
    if (osu_manager == 0) return false;
    return *(uint8_t *)(osu_manager + OSU_MANAGER_IS_REPLAY_MODE_OFFSET) == (uint8_t)1;
}

float get_beatmap_playback_rate()
{
    if (cfg_timewarp_enabled && cfg_timewarp_playback_rate > 5.0)
        return (float)(cfg_timewarp_playback_rate / 100.0);
    if (current_beatmap.mods & (Mods::DoubleTime | Mods::Nightcore))
        return 1.5f;
    if (current_beatmap.mods & Mods::HalfTime)
        return 0.75f;
    return 1.0f;
}

void process_hitobject()
{
    if (beatmap_loaded)
    {
        if (parse_beatmap(osu_manager_ptr, current_beatmap))
        {
            relax_on_beatmap_load();
            aimbot_on_beatmap_load();
        }
        replay_on_beatmap_load();
        unmod_flashlight_on_beatmap_load();
        unmod_hidden_on_beatmap_load();
        beatmap_loaded = false;
    }

    if (mods_updated)
    {
        char selected_mods[64] = "Unknown";
        FR_INFO("mods updated: %s", selected_mods_ptr ? mods_to_string(*selected_mods_ptr, selected_mods) : "Unknown");
        ar_setting.apply_mods();
        mods_updated = false;
    }

    if (start_parse_replay)
    {
        std::thread(parse_replay, selected_replay_ptr, std::ref(current_replay)).detach();
        start_parse_replay = false;
    }

    update_replay_recorder_legacy();

    if ((cfg_relax_lock || cfg_aimbot_lock || cfg_replay_enabled) && scene_is_game(current_scene_ptr) && is_playing(audio_time_ptr) && !is_replay_mode(osu_manager_ptr))
    {
        if (cfg_replay_enabled && (current_replay.ready || g_replay_motion.get_status().has_loaded))
            update_replay();

        if ((cfg_relax_lock || cfg_aimbot_lock) && !current_beatmap.hit_objects.empty())
        {
            int32_t audio_time = *(int32_t *)audio_time_ptr;

            DWORD fg_pid = 0;
            HWND fg_hwnd = GetForegroundWindow();
            bool osu_focused = (fg_hwnd != NULL) && (GetWindowThreadProcessId(fg_hwnd, &fg_pid), fg_pid == GetCurrentProcessId());
            const bool active_focus = !ImGui::GetIO().WantCaptureMouse && osu_focused;

            // 1. Update Aimbot first so Relax sees current-frame FIFO cursor coordinates
            bool was_clicked_before = false;
            if (current_beatmap.ready)
            {
                was_clicked_before = current_beatmap.current_circle().clicked;
                update_aimbot(current_beatmap.current_circle(), audio_time);
            }
            else if (cfg_aimbot_lock && cfg_aimbot_idle_wander && active_focus)
            {
                update_aimbot_outro_idle(audio_time);
            }

            // 2. Run Relax after Aimbot positions the cursor for this frame
            if (active_focus)
                update_relax_beatmap(audio_time);
            else
                relax_release_active_key();

            // 3. Advance Aimbot's target index once done (holding briefly if Relax hasn't clicked yet)
            if (current_beatmap.ready)
            {
                Circle& circle = current_beatmap.current_circle();
                const bool just_clicked_now = (!was_clicked_before && circle.clicked);
                const float rate = get_beatmap_playback_rate();

                int32_t advance_time = circle.end_time;
                if (cfg_relax_lock && cfg_aimbot_lock && circle.type == HitObjectType::Circle && !circle.clicked && !circle.skip_miss)
                {
                    bool next_is_stream = false;
                    bool next_is_wide = false;
                    if (current_beatmap.hit_object_idx + 1 < current_beatmap.hit_objects.size())
                    {
                        const Circle &next_c = current_beatmap.hit_objects[current_beatmap.hit_object_idx + 1];
                        const int32_t gap_ms = next_c.start_time - circle.end_time;
                        const float dx_pf = next_c.position.x - circle.position.x;
                        const float dy_pf = next_c.position.y - circle.position.y;
                        const float dist_pf = std::sqrt(dx_pf * dx_pf + dy_pf * dy_pf);
                        const float radius_pf = (current_beatmap.hit_object_radius > 5.0f) ? current_beatmap.hit_object_radius : 32.0f;
                        if (gap_ms <= (int32_t)(185.0f * rate) && (dist_pf < 135.0f || gap_ms <= (int32_t)(145.0f * rate)))
                        {
                            next_is_stream = true;
                            next_is_wide = (dist_pf > radius_pf * 1.35f);
                        }
                    }

                    if (next_is_stream)
                    {
                        // Keep stream flow continuous; only hold briefly on wide spaced streams (>1.35x CS radius)
                        if (next_is_wide && current_beatmap.hit_object_idx + 1 < current_beatmap.hit_objects.size())
                        {
                            const int32_t gap_ms = current_beatmap.hit_objects[current_beatmap.hit_object_idx + 1].start_time - circle.end_time;
                            const int32_t max_stream_hold = (std::min)((int32_t)(10.0f * rate), (int32_t)(gap_ms * 0.14f));
                            advance_time += (std::max)((int32_t)0, max_stream_hold);
                        }
                    }
                    else
                    {
                        const float late_bias = (cfg_relax_timing_offset > 0.0f) ? cfg_relax_timing_offset : 0.0f;
                        int32_t relax_hold_ms = (int32_t)(ImClamp(late_bias + cfg_relax_timing_spread * 0.55f + 24.0f, 20.0f, 70.0f) * rate);
                        if (circle.planned_hit_off_ms > 0)
                        {
                            const int32_t planned_hold = circle.planned_hit_off_ms + (int32_t)(14.0f * rate);
                            if (planned_hold > relax_hold_ms)
                                relax_hold_ms = planned_hold;
                        }
                        if (current_beatmap.hit_object_idx + 1 < current_beatmap.hit_objects.size())
                        {
                            const int32_t gap_ms = current_beatmap.hit_objects[current_beatmap.hit_object_idx + 1].start_time - circle.end_time;
                            const int32_t max_gap_hold = (gap_ms > (int32_t)(28.0f * rate)) ? (gap_ms - (int32_t)(14.0f * rate)) : 0;
                            const int32_t normal_cap = (gap_ms > (int32_t)(28.0f * rate)) ? (int32_t)(gap_ms * 0.35f) : 0;
                            const int32_t effective_cap = (circle.planned_hit_off_ms > 0) ? max_gap_hold : normal_cap;
                            if (relax_hold_ms > effective_cap)
                                relax_hold_ms = effective_cap;
                        }
                        advance_time += relax_hold_ms;
                    }
                }

                if (audio_time >= advance_time)
                {
                    current_beatmap.hit_object_idx++;
                    aimbot_on_advance_hit_object();
                    if (current_beatmap.hit_object_idx >= current_beatmap.hit_objects.size())
                        current_beatmap.ready = false;
                    else if (!just_clicked_now)
                        update_aimbot(current_beatmap.current_circle(), audio_time);
                }
            }
        }
    }
    else
    {
        relax_release_active_key();
    }
}

#include "legacy/hitobject.h"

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

    if ((cfg_relax_lock || cfg_aimbot_lock || cfg_replay_enabled) && scene_is_game(current_scene_ptr) && is_playing(audio_time_ptr) && !is_replay_mode(osu_manager_ptr))
    {
        if (cfg_replay_enabled && current_replay.ready)
            update_replay();

        if ((cfg_relax_lock || cfg_aimbot_lock) && !current_beatmap.hit_objects.empty())
        {
            int32_t audio_time = *(int32_t *)audio_time_ptr;

            DWORD fg_pid = 0;
            HWND fg_hwnd = GetForegroundWindow();
            bool osu_focused = (fg_hwnd != NULL) && (GetWindowThreadProcessId(fg_hwnd, &fg_pid), fg_pid == GetCurrentProcessId());
            if (!ImGui::GetIO().WantCaptureMouse && osu_focused)
                update_relax_beatmap(audio_time);
            else
                relax_release_active_key();

            if (current_beatmap.ready)
            {
                Circle& circle = current_beatmap.current_circle();

                // NOTE(Ciremun): Advance HitObject Index before updating aimbot so close stream notes don't lose a frame
                if (audio_time >= circle.end_time)
                {
                    current_beatmap.hit_object_idx++;
                    aimbot_on_advance_hit_object();
                    if (current_beatmap.hit_object_idx >= current_beatmap.hit_objects.size())
                        current_beatmap.ready = false;
                }

                if (current_beatmap.ready)
                    update_aimbot(current_beatmap.current_circle(), audio_time);
            }
        }
    }
    else
    {
        relax_release_active_key();
    }
}

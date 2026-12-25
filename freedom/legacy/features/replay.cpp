#include "legacy/features/replay.h"
#include "features/replay_motion.h"
#include "legacy/window.h"
#include "ui/ui.h"

uintptr_t selected_replay_code_start = 0;
uintptr_t selected_replay_offset = 0;
uintptr_t selected_replay_hook_jump_back = 0;
uintptr_t selected_replay_ptr = 0;

Hook<Detour32> SelectedReplayHook;

void init_replay()
{
    if (selected_replay_offset)
    {
        SelectedReplayHook = Hook<Detour32>(selected_replay_offset, (BYTE *)notify_on_select_replay, 7);
        if (cfg_replay_enabled)
            SelectedReplayHook.Enable();
    }
}

void update_replay()
{
    if (cfg_replay_enabled && (cfg_replay_aim || cfg_replay_keys))
    {
        int32_t audio_time = *(int32_t *)audio_time_ptr;

        if (cfg_replay_aim && (!current_replay.ready || !cfg_replay_keys))
        {
            float rp_pf_x = 0.0f, rp_pf_y = 0.0f;
            if (g_replay_motion.sample_path_at((double)audio_time + (double)cfg_replay_time_offset_ms, rp_pf_x, rp_pf_y))
            {
                if (cfg_replay_hardrock)
                    rp_pf_y = 384.0f - rp_pf_y;
                Vector2<float> scr = playfield_to_screen(Vector2<float>(rp_pf_x, rp_pf_y));
                move_mouse_to(scr.x, scr.y);
                return;
            }
        }

        ReplayEntryData &entry = current_replay.current_entry();
        if (audio_time >= (current_replay.replay_ms + entry.ms_since_last_frame))
        {
            static bool left = false;
            static bool right = false;
            if (current_replay.entries_idx < current_replay.entries.size())
            {
                if (cfg_replay_aim && entry.position.x >= 0 && entry.position.y >= 0)
                    move_mouse_to(entry.position.x, entry.position.y);
                if (cfg_replay_keys)
                {
                    if ((entry.keypresses & M1_KEY) || (entry.keypresses & K1_KEY))
                    {
                        if (!left)
                        {
                            send_keyboard_input(left_click[0], 0);
                            left = true;
                        }
                    }
                    else if (left)
                    {
                        send_keyboard_input(left_click[0], KEYEVENTF_KEYUP);
                        left = false;
                    }
                    if ((entry.keypresses & M2_KEY) || (entry.keypresses & K2_KEY))
                    {
                        if (!right)
                        {
                            send_keyboard_input(right_click[0], 0);
                            right = true;
                        }
                    }
                    else if (right)
                    {
                        send_keyboard_input(right_click[0], KEYEVENTF_KEYUP);
                        right = false;
                    }
                }
                current_replay.replay_ms += entry.ms_since_last_frame;
                current_replay.entries_idx++;
            }
            else
            {
                if (cfg_replay_keys)
                {
                    if (left)  { send_keyboard_input(left_click[0], KEYEVENTF_KEYUP); left = false; }
                    if (right) { send_keyboard_input(right_click[0], KEYEVENTF_KEYUP); right = false; }
                }
            }
        }
    }
}

void replay_on_beatmap_load()
{
    if (current_replay.ready)
    {
        current_replay.replay_ms = 0;
        current_replay.entries_idx = 0;
    }
}

void enable_replay_hooks()
{
    enable_notify_hooks();
    SelectedReplayHook.Enable();
}

void disable_replay_hooks()
{
    disable_notify_hooks();
    SelectedReplayHook.Disable();
}

void update_replay_recorder_legacy()
{
    static bool was_in_replay = false;
    if (!cfg_replay_auto_record)
    {
        if (g_replay_motion.is_recording())
            g_replay_motion.end_session(false, false);
        was_in_replay = false;
        return;
    }

    const bool in_replay_now = scene_is_game(current_scene_ptr) && is_replay_mode(osu_manager_ptr);
    if (in_replay_now && !was_in_replay)
    {
        const char *map_name = current_replay.song_name_u8[0] ? current_replay.song_name_u8 : song_name_u8;
        const char *author = current_replay.author[0] ? current_replay.author : "osu!legacy Replay";
        const char *mods_str = (current_replay.ready && current_replay.mods[0]) ? current_replay.mods : nullptr;
        g_replay_motion.begin_session(map_name, author, mods_str);
        was_in_replay = true;
    }
    else if (in_replay_now && current_replay.ready)
    {
        g_replay_motion.update_session_metadata(current_replay.song_name_u8, current_replay.author, current_replay.mods);
    }
    else if (!in_replay_now && was_in_replay)
    {
        g_replay_motion.end_session(true, cfg_replay_record_csv);
        was_in_replay = false;
    }

    if (in_replay_now && is_playing(audio_time_ptr))
    {
        const int32_t audio_time = *(int32_t *)audio_time_ptr;
        const Vector2<float> cur_pf = screen_to_playfield(mouse_position());
        g_replay_motion.on_sample((double)audio_time, cur_pf.x, cur_pf.y, 0, cfg_replay_rec_min_dist_pf);
    }
}

void shutdown_replay_recorder_legacy()
{
    if (g_replay_motion.is_recording())
        g_replay_motion.end_session(true, cfg_replay_record_csv);
    g_replay_motion.shutdown();
}

__declspec(naked) void notify_on_select_replay()
{
    __asm {
        mov eax, [esi+0x38]
        mov selected_replay_ptr, eax
        mov start_parse_replay, 1
        cmp dword ptr [eax+30], 0x00
        jmp [selected_replay_hook_jump_back]
    }
}

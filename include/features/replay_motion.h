#pragma once

#include <stdint.h>
#include <stddef.h>
#include <vector>

struct MotionFrame
{
    double time_ms = 0.0;
    float pf_x = 256.0f;
    float pf_y = 192.0f;
    float speed_pf = 0.0f;
    float accel_pf = 0.0f;
    uint8_t keys = 0;
};

struct MotionProfile
{
    bool valid = false;
    uint32_t sample_count = 0;
    float duration_sec = 0.0f;
    float total_distance_pf = 0.0f;
    float avg_speed_pf = 0.0f;
    float cruise_speed_pf = 0.0f;
    float peak_speed_pf = 0.0f;
    float avg_arc_ratio = 0.20f;
    float overshoot_rate = 0.0f;
    float avg_overshoot_ratio = 0.35f;
    float micro_shake_rms_pf = 0.25f;
    int suggested_device = 0; // 0 = Pen Tablet, 1 = Mouse
    int suggested_grip = 0;   // 0 = Drag, 1 = Hover
    char beatmap_name[192] = {};
    char source_name[64] = {};
    char mods_name[48] = {};
};

struct SavedMotionEntry
{
    char filename[260] = {};
    char full_path[520] = {};
    char beatmap_name[192] = {};
    char source_name[64] = {};
    char mods_name[48] = {};
    uint32_t frame_count = 0;
    float duration_sec = 0.0f;
    float avg_speed_pf = 0.0f;
    uint32_t write_time_lo = 0;
    uint32_t write_time_hi = 0;
};

struct ReplayMotionStatus
{
    bool is_recording = false;
    bool has_loaded = false;
    uint32_t live_frames = 0;
    float live_duration_sec = 0.0f;
    float live_last_pf_x = 256.0f;
    float live_last_pf_y = 192.0f;
    float live_speed_pf = 0.0f;
    char live_beatmap[192] = {};
    char live_mods[48] = {};
    char loaded_filename[260] = {};
    MotionProfile loaded_profile = {};
};

class ReplayMotionManager
{
public:
    void init();
    void shutdown();

    void begin_session(const char *beatmap_name, const char *source_name, const char *mods_name = nullptr);
    void update_session_metadata(const char *beatmap_name, const char *source_name, const char *mods_name = nullptr);
    void on_sample(double time_ms, float pf_x, float pf_y, uint8_t keys, float min_dist_pf = 0.08f);
    void end_session(bool auto_save, bool write_csv_sidecar);
    bool save_current_or_loaded(bool write_csv_sidecar, char *out_filename = nullptr, size_t out_sz = 0);

    void scan_saved_files();
    bool load_file(const char *full_path);
    bool auto_load_for_beatmap(const char *beatmap_title);
    bool delete_file(const char *full_path);
    std::vector<SavedMotionEntry> get_saved_files_copy();

    bool is_recording() const;
    ReplayMotionStatus get_status();
    MotionProfile get_active_profile();
    bool sample_path_at(double time_ms, float &out_pf_x, float &out_pf_y, uint8_t *out_keys = nullptr);

    const char *get_storage_dir() const { return storage_dir_; }

private:
    char storage_dir_[520] = {};
};

extern ReplayMotionManager g_replay_motion;

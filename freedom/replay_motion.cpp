#include "features/replay_motion.h"
#include "freedom.h"
#include "ui/debug_log.h"
#include "imgui.h"
#include "imgui_internal.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>

ReplayMotionManager g_replay_motion;

namespace
{
    std::mutex g_rm_mutex;
    bool g_rm_init = false;
    char g_storage_dir[520] = {0};

    bool g_recording = false;
    double g_rec_first_time_ms = 0.0;
    double g_rec_last_speed_pf = 0.0;
    char g_rec_beatmap[192] = {0};
    char g_rec_source[64] = {0};
    char g_rec_mods[48] = {0};
    std::vector<MotionFrame> g_rec_frames;

    bool g_has_loaded = false;
    char g_loaded_filename[260] = {0};
    MotionProfile g_loaded_profile = {};
    std::vector<MotionFrame> g_loaded_frames;

    std::vector<SavedMotionEntry> g_saved_entries;

    inline float clampf_rm(float v, float lo, float hi)
    {
        return (v < lo) ? lo : ((v > hi) ? hi : v);
    }

    void ensure_storage_dir()
    {
        static bool used_ini_dir = false;
        const char *ini_fn = ImGui::GetCurrentContext() ? ImGui::GetIO().IniFilename : nullptr;
        if (g_storage_dir[0] != '\0' && (used_ini_dir || !ini_fn || !ini_fn[0]))
            return;

        char base_u8[520] = {0};
        if (ini_fn && ini_fn[0])
        {
            snprintf(base_u8, sizeof(base_u8), "%s", ini_fn);
            used_ini_dir = true;
        }
        else
        {
            wchar_t mod_w[MAX_PATH] = {0};
            DWORD n = g_module ? GetModuleFileNameW(g_module, mod_w, MAX_PATH) : 0;
            if (n == 0)
                n = GetModuleFileNameW(NULL, mod_w, MAX_PATH);
            if (n > 0)
            {
                int u8_len = WideCharToMultiByte(CP_UTF8, 0, mod_w, (int)n, base_u8, sizeof(base_u8) - 1, 0, 0);
                if (u8_len > 0)
                    base_u8[u8_len] = '\0';
            }
        }

        if (base_u8[0] != '\0')
        {
            char *sep = strrchr(base_u8, '\\');
            if (!sep) sep = strrchr(base_u8, '/');
            if (sep) *(sep + 1) = '\0';
            else base_u8[0] = '\0';
        }
        snprintf(g_storage_dir, sizeof(g_storage_dir), "%sfreedom_replays", base_u8);

        wchar_t dir_w[520] = {0};
        if (MultiByteToWideChar(CP_UTF8, 0, g_storage_dir, -1, dir_w, (int)(sizeof(dir_w) / sizeof(dir_w[0]))) > 0)
            CreateDirectoryW(dir_w, NULL);
    }

    void sanitize_filename_part(const char *src, char *dst, size_t dst_sz, size_t max_chars, const char *fallback)
    {
        if (!dst || dst_sz == 0)
            return;
        if (!src || !src[0])
        {
            snprintf(dst, dst_sz, "%s", fallback ? fallback : "Unknown");
            return;
        }
        size_t o = 0;
        bool last_space = true;
        for (size_t i = 0; src[i] != '\0' && o + 1 < dst_sz && o < max_chars; ++i)
        {
            unsigned char c = (unsigned char)src[i];
            if (c < 0x20 || c == '\\' || c == '/' || c == ':' || c == '*' ||
                c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
            {
                if (!last_space && o + 1 < dst_sz && o < max_chars)
                {
                    dst[o++] = ' ';
                    last_space = true;
                }
            }
            else if (c == ' ')
            {
                if (!last_space)
                {
                    dst[o++] = ' ';
                    last_space = true;
                }
            }
            else
            {
                dst[o++] = (char)c;
                last_space = false;
            }
        }
        while (o > 0 && (dst[o - 1] == ' ' || dst[o - 1] == '.'))
            --o;
        if (o == 0)
            snprintf(dst, dst_sz, "%s", fallback ? fallback : "Unknown");
        else
            dst[o] = '\0';
    }

    FILE *open_u8_file(const char *full_path_u8, const wchar_t *mode)
    {
        if (!full_path_u8 || !full_path_u8[0])
            return nullptr;
        wchar_t path_w[600] = {0};
        if (MultiByteToWideChar(CP_UTF8, 0, full_path_u8, -1, path_w, (int)(sizeof(path_w) / sizeof(path_w[0]))) <= 0)
            return nullptr;
        FILE *fp = nullptr;
        if (_wfopen_s(&fp, path_w, mode) != 0)
            return nullptr;
        return fp;
    }

    void sanitize_field_str(const char *src, char *dst, size_t dst_sz)
    {
        if (!dst || dst_sz == 0)
            return;
        if (!src)
        {
            dst[0] = '\0';
            return;
        }
        size_t o = 0;
        for (size_t i = 0; src[i] != '\0' && o + 1 < dst_sz; ++i)
        {
            char c = src[i];
            if (c == '\r' || c == '\n')
                c = ' ';
            dst[o++] = c;
        }
        dst[o] = '\0';
    }

    void sanitize_mods_str(const char *src, char *dst, size_t dst_sz)
    {
        if (!dst || dst_sz == 0)
            return;
        size_t o = 0;
        if (src)
        {
            for (size_t i = 0; src[i] != '\0' && o + 1 < dst_sz && o < 24; ++i)
            {
                unsigned char c = (unsigned char)src[i];
                if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
                    dst[o++] = (char)c;
            }
        }
        dst[o] = '\0';
        if (o == 0 || _stricmp(dst, "NoMod") == 0 || _stricmp(dst, "Mods") == 0)
            snprintf(dst, dst_sz, "NoMod");
    }

    MotionProfile compute_motion_profile(const std::vector<MotionFrame> &frames, const char *beatmap, const char *source, const char *mods)
    {
        MotionProfile prof = {};
        sanitize_field_str(beatmap, prof.beatmap_name, sizeof(prof.beatmap_name));
        sanitize_field_str(source, prof.source_name, sizeof(prof.source_name));
        sanitize_mods_str(mods, prof.mods_name, sizeof(prof.mods_name));

        if (frames.size() < 4)
            return prof;

        prof.valid = true;
        prof.sample_count = (uint32_t)frames.size();
        const double span_ms = frames.back().time_ms - frames.front().time_ms;
        prof.duration_sec = (span_ms > 1.0) ? (float)(span_ms / 1000.0) : 0.0f;

        double total_dist = 0.0;
        double active_time_sec = 0.0;
        double speed_sum = 0.0;
        uint32_t speed_cnt = 0;
        float peak_spd = 0.0f;
        std::vector<float> moving_speeds;
        moving_speeds.reserve(frames.size());

        // Track high-speed jump strokes to measure arc ratio and overshoot
        bool in_stroke = false;
        size_t stroke_start_idx = 0;
        double overshoot_events = 0.0;
        double total_jumps = 0.0;
        double overshoot_ratio_sum = 0.0;
        std::vector<float> arc_ratios;

        double shake_sq_sum = 0.0;
        uint32_t shake_cnt = 0;

        for (size_t i = 1; i < frames.size(); ++i)
        {
            const MotionFrame &a = frames[i - 1];
            const MotionFrame &b = frames[i];
            const double dt_ms = b.time_ms - a.time_ms;
            if (dt_ms <= 0.5 || dt_ms > 120.0)
            {
                in_stroke = false;
                continue;
            }
            const float dx = b.pf_x - a.pf_x;
            const float dy = b.pf_y - a.pf_y;
            const float dist = sqrtf(dx * dx + dy * dy);
            const float dt_sec = (float)(dt_ms / 1000.0);
            const float spd = clampf_rm(dist / dt_sec, 0.0f, 6000.0f);

            total_dist += dist;
            active_time_sec += dt_sec;
            speed_sum += spd;
            ++speed_cnt;
            if (spd > peak_spd)
                peak_spd = spd;
            if (spd >= 45.0f)
                moving_speeds.push_back(spd);

            // Micro-shake RMS measured from 3-point collinearity residual while resting/slow
            if (i >= 2 && spd < 70.0f && (a.time_ms - frames[i - 2].time_ms) <= 60.0)
            {
                const MotionFrame &p0 = frames[i - 2];
                const float mx = 0.5f * (p0.pf_x + b.pf_x);
                const float my = 0.5f * (p0.pf_y + b.pf_y);
                const float ex = a.pf_x - mx;
                const float ey = a.pf_y - my;
                shake_sq_sum += (double)(ex * ex + ey * ey);
                ++shake_cnt;
            }

            // Stroke & arc/overshoot segmentation
            if (!in_stroke && spd >= 160.0f)
            {
                in_stroke = true;
                stroke_start_idx = i - 1;
            }
            else if (in_stroke && (spd < 95.0f || i + 1 == frames.size()))
            {
                const MotionFrame &s0 = frames[stroke_start_idx];
                const MotionFrame &s1 = a;
                const float cdx = s1.pf_x - s0.pf_x;
                const float cdy = s1.pf_y - s0.pf_y;
                const float chord = sqrtf(cdx * cdx + cdy * cdy);
                if (chord >= 38.0f && i - stroke_start_idx >= 3)
                {
                    total_jumps += 1.0;
                    float max_perp = 0.0f;
                    const float ux = cdx / chord;
                    const float uy = cdy / chord;
                    for (size_t k = stroke_start_idx + 1; k < i - 1; ++k)
                    {
                        const float rx = frames[k].pf_x - s0.pf_x;
                        const float ry = frames[k].pf_y - s0.pf_y;
                        const float perp = fabsf(rx * (-uy) + ry * ux);
                        if (perp > max_perp)
                            max_perp = perp;
                    }
                    arc_ratios.push_back(clampf_rm(max_perp / chord, 0.02f, 0.55f));

                    // Look ahead up to 55ms for rebound vector opposite to main stroke
                    float max_rebound = 0.0f;
                    for (size_t k = i; k < frames.size() && (frames[k].time_ms - s1.time_ms) <= 55.0; ++k)
                    {
                        const float rdx = frames[k].pf_x - s1.pf_x;
                        const float rdy = frames[k].pf_y - s1.pf_y;
                        const float back = -(rdx * ux + rdy * uy);
                        if (back > max_rebound)
                            max_rebound = back;
                    }
                    if (max_rebound > 3.5f && max_rebound < chord * 0.45f)
                    {
                        overshoot_events += 1.0;
                        overshoot_ratio_sum += clampf_rm(max_rebound / (chord * 0.08f), 0.10f, 1.0f);
                    }
                }
                in_stroke = false;
            }
        }

        prof.total_distance_pf = (float)total_dist;
        prof.avg_speed_pf = (speed_cnt > 0) ? (float)(speed_sum / speed_cnt) : ((active_time_sec > 0.05) ? (float)(total_dist / active_time_sec) : 0.0f);
        prof.peak_speed_pf = peak_spd;

        if (!moving_speeds.empty())
        {
            std::sort(moving_speeds.begin(), moving_speeds.end());
            prof.cruise_speed_pf = moving_speeds[(moving_speeds.size() * 62) / 100];
        }
        else
        {
            prof.cruise_speed_pf = prof.avg_speed_pf;
        }

        if (!arc_ratios.empty())
        {
            double arc_sum = 0.0;
            for (float a : arc_ratios) arc_sum += a;
            prof.avg_arc_ratio = clampf_rm((float)(arc_sum / arc_ratios.size()) * 2.1f, 0.05f, 0.65f);
        }
        else
        {
            prof.avg_arc_ratio = 0.22f;
        }

        if (total_jumps >= 1.0)
        {
            prof.overshoot_rate = clampf_rm((float)(overshoot_events / total_jumps), 0.0f, 1.0f);
            prof.avg_overshoot_ratio = (overshoot_events > 0.0)
                ? clampf_rm((float)(overshoot_ratio_sum / overshoot_events) * 0.75f, 0.10f, 1.0f)
                : clampf_rm(prof.overshoot_rate * 0.60f, 0.0f, 1.0f);
        }

        if (shake_cnt >= 5)
            prof.micro_shake_rms_pf = clampf_rm((float)sqrt(shake_sq_sum / shake_cnt), 0.08f, 1.50f);
        else
            prof.micro_shake_rms_pf = 0.28f;

        // Heuristic classification: crisp straight low-arc with frequent micro-corrections -> Mouse; smooth curvy -> Tablet
        prof.suggested_device = (prof.avg_arc_ratio < 0.14f && prof.overshoot_rate < 0.16f) ? 1 : 0;
        prof.suggested_grip = (prof.micro_shake_rms_pf >= 0.42f) ? 1 : 0;
        return prof;
    }

    bool write_frec_file(const char *full_path, const MotionProfile &prof, const std::vector<MotionFrame> &frames)
    {
        FILE *fp = open_u8_file(full_path, L"wb");
        if (!fp)
            return false;

        fprintf(fp, "FREC 1\n");
        fprintf(fp, "beatmap=%s\n", prof.beatmap_name);
        fprintf(fp, "source=%s\n", prof.source_name);
        fprintf(fp, "mods=%s\n", prof.mods_name);
        fprintf(fp, "frames=%zu\n", frames.size());
        fprintf(fp, "duration_sec=%.3f\n", prof.duration_sec);
        fprintf(fp, "total_distance_pf=%.2f\n", prof.total_distance_pf);
        fprintf(fp, "avg_speed=%.2f\n", prof.avg_speed_pf);
        fprintf(fp, "cruise_speed=%.2f\n", prof.cruise_speed_pf);
        fprintf(fp, "peak_speed=%.2f\n", prof.peak_speed_pf);
        fprintf(fp, "arc_ratio=%.4f\n", prof.avg_arc_ratio);
        fprintf(fp, "overshoot_rate=%.4f\n", prof.overshoot_rate);
        fprintf(fp, "overshoot_ratio=%.4f\n", prof.avg_overshoot_ratio);
        fprintf(fp, "shake_rms=%.4f\n", prof.micro_shake_rms_pf);
        fprintf(fp, "device=%d\n", prof.suggested_device);
        fprintf(fp, "grip=%d\n", prof.suggested_grip);
        fprintf(fp, "DATA\n");
        fprintf(fp, "time_ms,pf_x,pf_y,speed_pf,accel_pf,keys\n");
        for (const auto &f : frames)
        {
            fprintf(fp, "%.3f,%.3f,%.3f,%.2f,%.2f,%u\n",
                    f.time_ms, f.pf_x, f.pf_y, f.speed_pf, f.accel_pf, (unsigned int)f.keys);
        }
        fclose(fp);
        return true;
    }

    bool write_csv_file(const char *full_path, const MotionProfile &prof, const std::vector<MotionFrame> &frames)
    {
        FILE *fp = open_u8_file(full_path, L"wb");
        if (!fp)
            return false;
        fprintf(fp, "time_ms,pf_x,pf_y,speed_pf,accel_pf,keys,beatmap,source,mods\n");
        for (const auto &f : frames)
        {
            fprintf(fp, "%.3f,%.3f,%.3f,%.2f,%.2f,%u,\"%s\",\"%s\",\"%s\"\n",
                    f.time_ms, f.pf_x, f.pf_y, f.speed_pf, f.accel_pf, (unsigned int)f.keys,
                    prof.beatmap_name, prof.source_name, prof.mods_name);
        }
        fclose(fp);
        return true;
    }

    bool parse_frec_file(const char *full_path, MotionProfile &out_prof, std::vector<MotionFrame> *out_frames)
    {
        FILE *fp = open_u8_file(full_path, L"rb");
        if (!fp)
            return false;

        out_prof = {};
        if (out_frames)
            out_frames->clear();

        char line[512];
        bool in_data = false;
        bool skip_csv_hdr = false;
        uint32_t hdr_frames = 0;

        while (fgets(line, sizeof(line), fp))
        {
            size_t len = strlen(line);
            while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
                line[--len] = '\0';
            if (len == 0)
                continue;

            if (!in_data)
            {
                if (strcmp(line, "DATA") == 0)
                {
                    in_data = true;
                    skip_csv_hdr = true;
                    if (!out_frames)
                        break;
                    if (hdr_frames > 0 && hdr_frames < 500000)
                        out_frames->reserve(hdr_frames);
                    continue;
                }
                if (strncmp(line, "beatmap=", 8) == 0) sanitize_field_str(line + 8, out_prof.beatmap_name, sizeof(out_prof.beatmap_name));
                else if (strncmp(line, "source=", 7) == 0) sanitize_field_str(line + 7, out_prof.source_name, sizeof(out_prof.source_name));
                else if (strncmp(line, "mods=", 5) == 0) sanitize_mods_str(line + 5, out_prof.mods_name, sizeof(out_prof.mods_name));
                else if (strncmp(line, "frames=", 7) == 0) hdr_frames = (uint32_t)strtoul(line + 7, nullptr, 10);
                else if (strncmp(line, "duration_sec=", 13) == 0) out_prof.duration_sec = (float)atof(line + 13);
                else if (strncmp(line, "total_distance_pf=", 18) == 0) out_prof.total_distance_pf = (float)atof(line + 18);
                else if (strncmp(line, "avg_speed=", 10) == 0) out_prof.avg_speed_pf = (float)atof(line + 10);
                else if (strncmp(line, "cruise_speed=", 13) == 0) out_prof.cruise_speed_pf = (float)atof(line + 13);
                else if (strncmp(line, "peak_speed=", 11) == 0) out_prof.peak_speed_pf = (float)atof(line + 11);
                else if (strncmp(line, "arc_ratio=", 10) == 0) out_prof.avg_arc_ratio = (float)atof(line + 10);
                else if (strncmp(line, "overshoot_rate=", 15) == 0) out_prof.overshoot_rate = (float)atof(line + 15);
                else if (strncmp(line, "overshoot_ratio=", 16) == 0) out_prof.avg_overshoot_ratio = (float)atof(line + 16);
                else if (strncmp(line, "shake_rms=", 10) == 0) out_prof.micro_shake_rms_pf = (float)atof(line + 10);
                else if (strncmp(line, "device=", 7) == 0) out_prof.suggested_device = atoi(line + 7);
                else if (strncmp(line, "grip=", 5) == 0) out_prof.suggested_grip = atoi(line + 5);
            }
            else if (out_frames)
            {
                if (skip_csv_hdr && strncmp(line, "time_ms,", 8) == 0)
                {
                    skip_csv_hdr = false;
                    continue;
                }
                skip_csv_hdr = false;
                MotionFrame mf;
                unsigned int keys_u = 0;
                if (sscanf(line, "%lf,%f,%f,%f,%f,%u", &mf.time_ms, &mf.pf_x, &mf.pf_y, &mf.speed_pf, &mf.accel_pf, &keys_u) >= 3)
                {
                    mf.keys = (uint8_t)keys_u;
                    out_frames->push_back(mf);
                }
            }
        }
        fclose(fp);

        out_prof.sample_count = out_frames ? (uint32_t)out_frames->size() : hdr_frames;
        out_prof.valid = (out_prof.sample_count >= 4);
        return out_prof.valid;
    }

    void scan_saved_files_locked()
    {
        ensure_storage_dir();
        g_saved_entries.clear();

        char pattern[540] = {0};
        snprintf(pattern, sizeof(pattern), "%s\\*.frec", g_storage_dir);
        wchar_t pat_w[540] = {0};
        if (MultiByteToWideChar(CP_UTF8, 0, pattern, -1, pat_w, (int)(sizeof(pat_w) / sizeof(pat_w[0]))) <= 0)
            return;

        WIN32_FIND_DATAW fd;
        HANDLE hFind = FindFirstFileW(pat_w, &fd);
        if (hFind == INVALID_HANDLE_VALUE)
            return;

        do
        {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;
            char fname[260] = {0};
            if (WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, fname, sizeof(fname), 0, 0) <= 0)
                continue;
            SavedMotionEntry entry;
            snprintf(entry.filename, sizeof(entry.filename), "%s", fname);
            snprintf(entry.full_path, sizeof(entry.full_path), "%s\\%s", g_storage_dir, fname);
            entry.write_time_lo = fd.ftLastWriteTime.dwLowDateTime;
            entry.write_time_hi = fd.ftLastWriteTime.dwHighDateTime;

            MotionProfile meta = {};
            if (parse_frec_file(entry.full_path, meta, nullptr))
            {
                snprintf(entry.beatmap_name, sizeof(entry.beatmap_name), "%s", meta.beatmap_name);
                snprintf(entry.source_name, sizeof(entry.source_name), "%s", meta.source_name);
                snprintf(entry.mods_name, sizeof(entry.mods_name), "%s", meta.mods_name[0] ? meta.mods_name : "NoMod");
                entry.frame_count = meta.sample_count;
                entry.duration_sec = meta.duration_sec;
                entry.avg_speed_pf = meta.avg_speed_pf;
                g_saved_entries.push_back(entry);
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);

        // Sort newest modified file first
        std::sort(g_saved_entries.begin(), g_saved_entries.end(), [](const SavedMotionEntry &a, const SavedMotionEntry &b) {
            if (a.write_time_hi != b.write_time_hi)
                return a.write_time_hi > b.write_time_hi;
            if (a.write_time_lo != b.write_time_lo)
                return a.write_time_lo > b.write_time_lo;
            return strcmp(a.filename, b.filename) > 0;
        });
    }

    bool save_buffer_locked(const MotionProfile &prof, const std::vector<MotionFrame> &frames, bool write_csv, char *out_filename, size_t out_sz)
    {
        if (frames.size() < 4)
            return false;

        ensure_storage_dir();
        std::time_t t = std::time(nullptr);
        std::tm tm_now = {};
        localtime_s(&tm_now, &t);

        char clean_map[100] = {0};
        sanitize_filename_part(prof.beatmap_name, clean_map, sizeof(clean_map), 88, "Unknown Beatmap");

        char clean_mods[32] = {0};
        sanitize_mods_str(prof.mods_name, clean_mods, sizeof(clean_mods));

        char clean_player[40] = {0};
        sanitize_filename_part(prof.source_name, clean_player, sizeof(clean_player), 30, "Player");

        char base_name[240] = {0};
        snprintf(base_name, sizeof(base_name), "%s +%s - %s (%04d%02d%02d_%02d%02d%02d)",
                 clean_map, clean_mods, clean_player,
                 tm_now.tm_year + 1900, tm_now.tm_mon + 1, tm_now.tm_mday,
                 tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec);

        char frec_path[540] = {0};
        snprintf(frec_path, sizeof(frec_path), "%s\\%s.frec", g_storage_dir, base_name);
        if (!write_frec_file(frec_path, prof, frames))
            return false;

        if (write_csv)
        {
            char csv_path[540] = {0};
            snprintf(csv_path, sizeof(csv_path), "%s\\%s.csv", g_storage_dir, base_name);
            write_csv_file(csv_path, prof, frames);
        }

        if (out_filename && out_sz > 0)
            snprintf(out_filename, out_sz, "%s.frec", base_name);

        FR_INFO("ReplayMotion: saved %zu frames -> %s.frec", frames.size(), base_name);
        return true;
    }
}

void ReplayMotionManager::init()
{
    std::lock_guard<std::mutex> lock(g_rm_mutex);
    if (g_rm_init)
        return;
    ensure_storage_dir();
    snprintf(storage_dir_, sizeof(storage_dir_), "%s", g_storage_dir);
    scan_saved_files_locked();
    g_rm_init = true;
}

void ReplayMotionManager::shutdown()
{
    std::lock_guard<std::mutex> lock(g_rm_mutex);
    g_rec_frames.clear();
    g_loaded_frames.clear();
    g_saved_entries.clear();
    g_recording = false;
    g_has_loaded = false;
    g_rm_init = false;
}

void ReplayMotionManager::begin_session(const char *beatmap_name, const char *source_name, const char *mods_name)
{
    std::lock_guard<std::mutex> lock(g_rm_mutex);
    ensure_storage_dir();
    snprintf(storage_dir_, sizeof(storage_dir_), "%s", g_storage_dir);
    g_recording = true;
    g_rec_first_time_ms = 0.0;
    g_rec_last_speed_pf = 0.0;
    g_rec_frames.clear();
    g_rec_frames.reserve(4096);
    sanitize_field_str(beatmap_name, g_rec_beatmap, sizeof(g_rec_beatmap));
    sanitize_field_str(source_name, g_rec_source, sizeof(g_rec_source));
    sanitize_mods_str(mods_name, g_rec_mods, sizeof(g_rec_mods));
    FR_INFO("ReplayMotion: session started (%s | +%s | %s)", g_rec_source, g_rec_mods, g_rec_beatmap);
}

void ReplayMotionManager::update_session_metadata(const char *beatmap_name, const char *source_name, const char *mods_name)
{
    std::lock_guard<std::mutex> lock(g_rm_mutex);
    if (!g_recording)
        return;
    if (beatmap_name && beatmap_name[0])
        sanitize_field_str(beatmap_name, g_rec_beatmap, sizeof(g_rec_beatmap));
    if (source_name && source_name[0])
        sanitize_field_str(source_name, g_rec_source, sizeof(g_rec_source));
    if (mods_name && mods_name[0])
        sanitize_mods_str(mods_name, g_rec_mods, sizeof(g_rec_mods));
}

void ReplayMotionManager::on_sample(double time_ms, float pf_x, float pf_y, uint8_t keys, float min_dist_pf)
{
    if (!std::isfinite(time_ms) || !std::isfinite(pf_x) || !std::isfinite(pf_y))
        return;

    std::lock_guard<std::mutex> lock(g_rm_mutex);
    if (!g_recording)
        return;

    // Clamp to sane playfield margin while allowing slight outside sweeps
    const float cx = clampf_rm(pf_x, -64.0f, 576.0f);
    const float cy = clampf_rm(pf_y, -64.0f, 448.0f);

    // Handle seek-back / rewind cleanly
    if (!g_rec_frames.empty() && time_ms < g_rec_frames.back().time_ms - 60.0)
    {
        while (!g_rec_frames.empty() && g_rec_frames.back().time_ms > time_ms)
            g_rec_frames.pop_back();
    }

    if (g_rec_frames.empty())
    {
        g_rec_first_time_ms = time_ms;
        g_rec_last_speed_pf = 0.0;
        g_rec_frames.push_back({ time_ms, cx, cy, 0.0f, 0.0f, keys });
        return;
    }

    const MotionFrame &prev = g_rec_frames.back();
    const double dt_ms = time_ms - prev.time_ms;
    if (dt_ms < 1.5)
        return;

    const float dx = cx - prev.pf_x;
    const float dy = cy - prev.pf_y;
    const float dist = sqrtf(dx * dx + dy * dy);
    const float thr = (min_dist_pf >= 0.01f) ? min_dist_pf : 0.01f;

    if (dist < thr && keys == prev.keys && !(dist >= 0.01f && dt_ms >= 35.0))
        return;

    const float dt_sec = (float)(dt_ms / 1000.0);
    const float spd = clampf_rm(dist / dt_sec, 0.0f, 12000.0f);
    const float acc = clampf_rm(fabsf(spd - prev.speed_pf) / dt_sec, 0.0f, 250000.0f);

    if (g_rec_frames.size() < 250000)
        g_rec_frames.push_back({ time_ms, cx, cy, spd, acc, keys });
    g_rec_last_speed_pf = spd;
}

void ReplayMotionManager::end_session(bool auto_save, bool write_csv_sidecar)
{
    std::lock_guard<std::mutex> lock(g_rm_mutex);
    if (!g_recording)
        return;
    g_recording = false;

    if (g_rec_frames.size() >= 12)
    {
        MotionProfile prof = compute_motion_profile(g_rec_frames, g_rec_beatmap, g_rec_source, g_rec_mods);
        g_loaded_frames = g_rec_frames;
        g_loaded_profile = prof;
        g_has_loaded = true;
        g_loaded_filename[0] = '\0';

        if (auto_save)
        {
            char saved_name[260] = {0};
            if (save_buffer_locked(prof, g_rec_frames, write_csv_sidecar, saved_name, sizeof(saved_name)))
            {
                snprintf(g_loaded_filename, sizeof(g_loaded_filename), "%s", saved_name);
                scan_saved_files_locked();
            }
        }
    }
    else
    {
        FR_INFO("ReplayMotion: discarded short session (%zu samples)", g_rec_frames.size());
    }
}

bool ReplayMotionManager::save_current_or_loaded(bool write_csv_sidecar, char *out_filename, size_t out_sz)
{
    std::lock_guard<std::mutex> lock(g_rm_mutex);
    const std::vector<MotionFrame> *src = (!g_rec_frames.empty() && g_rec_frames.size() >= 4)
        ? &g_rec_frames
        : (g_has_loaded ? &g_loaded_frames : nullptr);
    if (!src || src->size() < 4)
        return false;

    MotionProfile prof = (src == &g_rec_frames)
        ? compute_motion_profile(g_rec_frames, g_rec_beatmap, g_rec_source, g_rec_mods)
        : g_loaded_profile;

    char saved_name[260] = {0};
    if (!save_buffer_locked(prof, *src, write_csv_sidecar, saved_name, sizeof(saved_name)))
        return false;

    g_loaded_frames = *src;
    g_loaded_profile = prof;
    g_has_loaded = true;
    snprintf(g_loaded_filename, sizeof(g_loaded_filename), "%s", saved_name);
    scan_saved_files_locked();
    if (out_filename && out_sz > 0)
        snprintf(out_filename, out_sz, "%s", saved_name);
    return true;
}

void ReplayMotionManager::scan_saved_files()
{
    std::lock_guard<std::mutex> lock(g_rm_mutex);
    scan_saved_files_locked();
}

bool ReplayMotionManager::load_file(const char *full_path)
{
    if (!full_path || !full_path[0])
        return false;

    MotionProfile prof = {};
    std::vector<MotionFrame> frames;
    if (!parse_frec_file(full_path, prof, &frames) || frames.size() < 4)
        return false;

    // Recompute live profile if older header lacked fields
    if (prof.cruise_speed_pf <= 0.1f)
        prof = compute_motion_profile(frames, prof.beatmap_name, prof.source_name, prof.mods_name);

    std::lock_guard<std::mutex> lock(g_rm_mutex);
    g_loaded_frames = std::move(frames);
    g_loaded_profile = prof;
    g_has_loaded = true;
    const char *slash = strrchr(full_path, '\\');
    if (!slash) slash = strrchr(full_path, '/');
    snprintf(g_loaded_filename, sizeof(g_loaded_filename), "%s", slash ? (slash + 1) : full_path);
    FR_INFO("ReplayMotion: loaded %u frames from %s", g_loaded_profile.sample_count, g_loaded_filename);
    return true;
}

static bool str_eq_ci(const char *a, const char *b)
{
    return a && b && (_stricmp(a, b) == 0);
}

static const char *str_str_ci(const char *haystack, const char *needle)
{
    if (!haystack || !needle || !needle[0])
        return nullptr;
    const size_t nlen = strlen(needle);
    for (const char *p = haystack; *p; ++p)
    {
        if (_strnicmp(p, needle, nlen) == 0)
            return p;
    }
    return nullptr;
}

static bool beatmap_matches_title(const char *entry_beatmap, const char *query_title)
{
    if (!entry_beatmap || !entry_beatmap[0] || !query_title || !query_title[0])
        return false;
    if (str_eq_ci(entry_beatmap, query_title))
        return true;
    if (strlen(entry_beatmap) >= 6 && str_str_ci(query_title, entry_beatmap) != nullptr)
        return true;
    if (strlen(query_title) >= 6 && str_str_ci(entry_beatmap, query_title) != nullptr)
        return true;
    return false;
}

bool ReplayMotionManager::auto_load_for_beatmap(const char *beatmap_title)
{
    if (!beatmap_title || !beatmap_title[0])
        return false;

    const char *q = beatmap_title;
    if (_strnicmp(q, "osu!lazer - ", 12) == 0) q += 12;
    else if (_strnicmp(q, "osu! - ", 7) == 0) q += 7;
    if (!q[0] || _stricmp(q, "osu!") == 0 || _stricmp(q, "osu!lazer") == 0 || _strnicmp(q, "Freedom ", 8) == 0)
        return false;

    char matched_path[520] = {0};
    {
        std::lock_guard<std::mutex> lock(g_rm_mutex);
        if (g_has_loaded && beatmap_matches_title(g_loaded_profile.beatmap_name, q))
            return true;

        if (g_saved_entries.empty())
            scan_saved_files_locked();

        for (const auto &e : g_saved_entries)
        {
            if (str_eq_ci(e.beatmap_name, q))
            {
                snprintf(matched_path, sizeof(matched_path), "%s", e.full_path);
                break;
            }
        }
        if (!matched_path[0])
        {
            for (const auto &e : g_saved_entries)
            {
                if (beatmap_matches_title(e.beatmap_name, q))
                {
                    snprintf(matched_path, sizeof(matched_path), "%s", e.full_path);
                    break;
                }
            }
        }
    }

    if (matched_path[0])
        return load_file(matched_path);
    return false;
}

bool ReplayMotionManager::delete_file(const char *full_path)
{
    if (!full_path || !full_path[0])
        return false;
    wchar_t path_w[540] = {0};
    if (MultiByteToWideChar(CP_UTF8, 0, full_path, -1, path_w, (int)(sizeof(path_w) / sizeof(path_w[0]))) <= 0)
        return false;
    bool ok = (DeleteFileW(path_w) != 0);
    if (ok)
    {
        // Remove matching .csv sidecar if present
        size_t plen = strlen(full_path);
        if (plen > 5 && strcmp(full_path + plen - 5, ".frec") == 0)
        {
            char csv_path[540] = {0};
            snprintf(csv_path, sizeof(csv_path), "%.*s.csv", (int)(plen - 5), full_path);
            wchar_t csv_w[540] = {0};
            if (MultiByteToWideChar(CP_UTF8, 0, csv_path, -1, csv_w, (int)(sizeof(csv_w) / sizeof(csv_w[0]))) > 0)
                DeleteFileW(csv_w);
        }
        std::lock_guard<std::mutex> lock(g_rm_mutex);
        scan_saved_files_locked();
    }
    return ok;
}

std::vector<SavedMotionEntry> ReplayMotionManager::get_saved_files_copy()
{
    std::lock_guard<std::mutex> lock(g_rm_mutex);
    return g_saved_entries;
}

bool ReplayMotionManager::is_recording() const
{
    std::lock_guard<std::mutex> lock(g_rm_mutex);
    return g_recording;
}

ReplayMotionStatus ReplayMotionManager::get_status()
{
    std::lock_guard<std::mutex> lock(g_rm_mutex);
    ReplayMotionStatus st = {};
    st.is_recording = g_recording;
    st.has_loaded = g_has_loaded;
    st.live_frames = (uint32_t)g_rec_frames.size();
    if (g_recording && !g_rec_frames.empty())
    {
        st.live_duration_sec = (float)((g_rec_frames.back().time_ms - g_rec_first_time_ms) / 1000.0);
        st.live_last_pf_x = g_rec_frames.back().pf_x;
        st.live_last_pf_y = g_rec_frames.back().pf_y;
        st.live_speed_pf = (float)g_rec_last_speed_pf;
    }
    snprintf(st.live_beatmap, sizeof(st.live_beatmap), "%s", g_rec_beatmap);
    snprintf(st.live_mods, sizeof(st.live_mods), "%s", g_rec_mods[0] ? g_rec_mods : "NoMod");
    snprintf(st.loaded_filename, sizeof(st.loaded_filename), "%s", g_loaded_filename);
    st.loaded_profile = g_loaded_profile;
    return st;
}

MotionProfile ReplayMotionManager::get_active_profile()
{
    std::lock_guard<std::mutex> lock(g_rm_mutex);
    if (g_has_loaded && g_loaded_profile.valid)
        return g_loaded_profile;
    if (g_recording && g_rec_frames.size() >= 12)
        return compute_motion_profile(g_rec_frames, g_rec_beatmap, g_rec_source, g_rec_mods);
    return MotionProfile{};
}

static inline float catmull_rom_val(float p0, float p1, float p2, float p3, float t)
{
    const float t2 = t * t;
    const float t3 = t2 * t;
    return 0.5f * ((2.0f * p1) +
                   (-p0 + p2) * t +
                   (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                   (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

bool ReplayMotionManager::sample_path_at(double time_ms, float &out_pf_x, float &out_pf_y, uint8_t *out_keys)
{
    std::lock_guard<std::mutex> lock(g_rm_mutex);
    if (!g_has_loaded || g_loaded_frames.size() < 2)
        return false;

    const auto &f = g_loaded_frames;
    if (time_ms < f.front().time_ms - 2500.0 || time_ms > f.back().time_ms + 500.0)
        return false;

    if (time_ms <= f.front().time_ms)
    {
        out_pf_x = f.front().pf_x;
        out_pf_y = f.front().pf_y;
        if (out_keys) *out_keys = f.front().keys;
        return true;
    }
    if (time_ms >= f.back().time_ms)
    {
        out_pf_x = f.back().pf_x;
        out_pf_y = f.back().pf_y;
        if (out_keys) *out_keys = f.back().keys;
        return true;
    }

    auto it = std::lower_bound(f.begin(), f.end(), time_ms, [](const MotionFrame &mf, double t) {
        return mf.time_ms < t;
    });
    size_t idx2 = (size_t)(it - f.begin());
    if (idx2 == 0) idx2 = 1;
    if (idx2 >= f.size()) idx2 = f.size() - 1;
    size_t idx1 = idx2 - 1;
    size_t idx0 = (idx1 > 0) ? (idx1 - 1) : 0;
    size_t idx3 = (idx2 + 1 < f.size()) ? (idx2 + 1) : (f.size() - 1);

    const double span = f[idx2].time_ms - f[idx1].time_ms;
    const float u = (span > 1.0e-3) ? clampf_rm((float)((time_ms - f[idx1].time_ms) / span), 0.0f, 1.0f) : 0.0f;

    out_pf_x = clampf_rm(catmull_rom_val(f[idx0].pf_x, f[idx1].pf_x, f[idx2].pf_x, f[idx3].pf_x, u), -64.0f, 576.0f);
    out_pf_y = clampf_rm(catmull_rom_val(f[idx0].pf_y, f[idx1].pf_y, f[idx2].pf_y, f[idx3].pf_y, u), -64.0f, 448.0f);
    if (out_keys) *out_keys = f[idx1].keys;
    return true;
}

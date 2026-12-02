#ifndef NOMINMAX
#define NOMINMAX
#endif

#pragma comment(lib, "Winhttp.lib")

#include "pp_counter.h"
#include "ui/config.h"
#include "ui/colors.h"

#include "imgui.h"
#include "stb_sprintf.h"

#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

extern ImFont *font;

static std::mutex g_pp_mutex;
static PpSnapshot g_pp_snapshot;

static std::mutex g_pp_thread_mutex;
static std::thread g_pp_thread;
static std::atomic<bool> g_pp_running{ false };
static std::atomic<bool> g_pp_stop{ false };
static bool g_pp_reset_hud_pos = false;

namespace
{
size_t skip_ws(const std::string &s, size_t i, size_t end)
{
    while (i < end && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n'))
        ++i;
    return i;
}

size_t skip_json_string(const std::string &s, size_t i, size_t end)
{
    if (i >= end || s[i] != '"')
        return i;
    ++i;
    while (i < end)
    {
        if (s[i] == '\\')
        {
            i += 2;
            continue;
        }
        if (s[i] == '"')
            return i + 1;
        ++i;
    }
    return end;
}

size_t skip_json_value(const std::string &s, size_t i, size_t end)
{
    i = skip_ws(s, i, end);
    if (i >= end)
        return end;

    if (s[i] == '"')
        return skip_json_string(s, i, end);

    if (s[i] == '{' || s[i] == '[')
    {
        int depth = 0;
        while (i < end)
        {
            if (s[i] == '"')
            {
                i = skip_json_string(s, i, end);
                continue;
            }
            if (s[i] == '{' || s[i] == '[')
                ++depth;
            else if (s[i] == '}' || s[i] == ']')
            {
                --depth;
                if (depth <= 0)
                    return i + 1;
            }
            ++i;
        }
        return end;
    }

    while (i < end && s[i] != ',' && s[i] != '}' && s[i] != ']' &&
           s[i] != ' ' && s[i] != '\t' && s[i] != '\r' && s[i] != '\n')
        ++i;
    return i;
}

bool find_member_value(const std::string &s, size_t obj_start, size_t obj_end, const char *target_key, size_t &val_start, size_t &val_end)
{
    size_t i = skip_ws(s, obj_start, obj_end);
    if (i >= obj_end || s[i] != '{')
        return false;
    ++i;

    const size_t key_len = std::strlen(target_key);
    while (i < obj_end)
    {
        i = skip_ws(s, i, obj_end);
        if (i >= obj_end || s[i] == '}')
            return false;
        if (s[i] == ',')
        {
            ++i;
            continue;
        }
        if (s[i] != '"')
            return false;

        size_t ks = i + 1;
        size_t ke = skip_json_string(s, i, obj_end);
        if (ke <= ks || ke > obj_end)
            return false;
        size_t actual_len = (ke - 1) - ks;
        bool match = (actual_len == key_len) && (std::memcmp(s.data() + ks, target_key, key_len) == 0);

        i = skip_ws(s, ke, obj_end);
        if (i >= obj_end || s[i] != ':')
            return false;
        ++i;

        size_t vs = skip_ws(s, i, obj_end);
        size_t ve = skip_json_value(s, vs, obj_end);
        if (match)
        {
            val_start = vs;
            val_end = ve;
            return true;
        }
        i = ve;
    }
    return false;
}

bool read_json_number(const std::string &s, size_t obj_start, size_t obj_end, const char *key, double &out_val)
{
    size_t vs = 0, ve = 0;
    if (!find_member_value(s, obj_start, obj_end, key, vs, ve) || vs >= ve)
        return false;
    const char first = s[vs];
    if (!(first == '-' || first == '+' || std::isdigit((unsigned char)first)))
        return false;

    std::string num_str = s.substr(vs, ve - vs);
    char *endp = nullptr;
    double parsed = std::strtod(num_str.c_str(), &endp);
    if (endp == num_str.c_str())
        return false;
    out_val = parsed;
    return true;
}

bool read_json_string(const std::string &s, size_t obj_start, size_t obj_end, const char *key, std::string &out_val)
{
    size_t vs = 0, ve = 0;
    if (!find_member_value(s, obj_start, obj_end, key, vs, ve) || ve < vs + 2)
        return false;
    if (s[vs] != '"' || s[ve - 1] != '"')
        return false;

    out_val.clear();
    out_val.reserve(ve - vs - 2);
    for (size_t i = vs + 1; i + 1 < ve; ++i)
    {
        if (s[i] == '\\' && i + 2 < ve)
        {
            ++i;
            switch (s[i])
            {
            case '"': case '\\': case '/': out_val.push_back(s[i]); break;
            case 'n': out_val.push_back('\n'); break;
            case 'r': out_val.push_back('\r'); break;
            case 't': out_val.push_back('\t'); break;
            default: out_val.push_back(s[i]); break;
            }
            continue;
        }
        out_val.push_back(s[i]);
    }
    return true;
}

void assign_mods_str(const std::string &raw, PpSnapshot &out)
{
    std::memset(out.mods, 0, sizeof(out.mods));
    if (raw.empty() || raw == "NM" || raw == "None")
        return;
    std::strncpy(out.mods, raw.c_str(), sizeof(out.mods) - 1);
}

void assign_grade_or_fallback(const std::string &raw_grade, bool in_play, PpSnapshot &out)
{
    std::string g;
    for (char ch : raw_grade)
    {
        if (!std::isspace((unsigned char)ch))
            g.push_back((char)std::toupper((unsigned char)ch));
    }

    if (g == "SS")
        g = "X";
    else if (g == "SSH")
        g = "XH";

    if (g.empty() || !in_play)
    {
        if (!in_play)
            g = "XH";
        else
        {
            const int total = out.hit_300 + out.hit_100 + out.hit_50 + out.misses;
            if (total <= 0)
            {
                g = "XH";
            }
            else
            {
                const double r300 = (double)out.hit_300 / (double)total;
                const double r50 = (double)out.hit_50 / (double)total;
                if (out.hit_100 == 0 && out.hit_50 == 0 && out.misses == 0)
                    g = "X";
                else if (r300 > 0.90 && r50 <= 0.01 && out.misses == 0)
                    g = "S";
                else if ((r300 > 0.80 && out.misses == 0) || r300 > 0.90)
                    g = "A";
                else if ((r300 > 0.70 && out.misses == 0) || r300 > 0.80)
                    g = "B";
                else if (r300 > 0.60)
                    g = "C";
                else
                    g = "D";
            }
        }
    }

    std::memset(out.grade, 0, sizeof(out.grade));
    std::strncpy(out.grade, g.c_str(), sizeof(out.grade) - 1);
}

bool parse_tosu_v2(const std::string &body, PpSnapshot &out)
{
    const size_t root_s = 0;
    const size_t root_e = body.size();

    size_t state_s = 0, state_e = 0;
    size_t play_s = 0, play_e = 0;
    if (!find_member_value(body, root_s, root_e, "state", state_s, state_e) ||
        !find_member_value(body, root_s, root_e, "play", play_s, play_e))
    {
        return false;
    }

    double state_num = -1.0;
    if (read_json_number(body, state_s, state_e, "number", state_num))
        out.state_number = (int)state_num;

    size_t bm_s = 0, bm_e = 0;
    if (find_member_value(body, root_s, root_e, "beatmap", bm_s, bm_e))
    {
        size_t time_s = 0, time_e = 0;
        if (find_member_value(body, bm_s, bm_e, "time", time_s, time_e))
        {
            double live_ms = 0.0, mp3_ms = 0.0;
            if (read_json_number(body, time_s, time_e, "live", live_ms))
                out.time_current_ms = (int)live_ms;
            if (read_json_number(body, time_s, time_e, "mp3Length", mp3_ms))
                out.time_mp3_ms = (int)mp3_ms;
        }

        size_t stats_s = 0, stats_e = 0;
        if (find_member_value(body, bm_s, bm_e, "stats", stats_s, stats_e))
        {
            double mc = 0.0;
            if (read_json_number(body, stats_s, stats_e, "maxCombo", mc))
                out.max_combo = (int)mc;

            size_t bpm_s = 0, bpm_e = 0;
            if (find_member_value(body, stats_s, stats_e, "bpm", bpm_s, bpm_e))
            {
                if (!read_json_number(body, bpm_s, bpm_e, "realtime", out.bpm))
                {
                    if (!read_json_number(body, bpm_s, bpm_e, "common", out.bpm))
                        read_json_number(body, bpm_s, bpm_e, "max", out.bpm);
                }
            }

            size_t stars_s = 0, stars_e = 0;
            if (find_member_value(body, stats_s, stats_e, "stars", stars_s, stars_e))
            {
                if (!read_json_number(body, stars_s, stars_e, "total", out.stars))
                    read_json_number(body, stars_s, stars_e, "live", out.stars);
            }
        }
    }

    read_json_number(body, play_s, play_e, "accuracy", out.accuracy);
    read_json_number(body, play_s, play_e, "unstableRate", out.unstable_rate);

    size_t mods_s = 0, mods_e = 0;
    if (find_member_value(body, play_s, play_e, "mods", mods_s, mods_e))
    {
        std::string mods_str;
        if (read_json_string(body, mods_s, mods_e, "name", mods_str))
            assign_mods_str(mods_str, out);
    }

    size_t combo_s = 0, combo_e = 0;
    if (find_member_value(body, play_s, play_e, "combo", combo_s, combo_e))
    {
        double c = 0.0;
        if (read_json_number(body, combo_s, combo_e, "current", c))
            out.combo = (int)c;
    }

    size_t hits_s = 0, hits_e = 0;
    if (find_member_value(body, play_s, play_e, "hits", hits_s, hits_e))
    {
        double h300 = 0.0, h100 = 0.0, h50 = 0.0, m = 0.0, sb = 0.0;
        if (read_json_number(body, hits_s, hits_e, "300", h300))
            out.hit_300 = (int)h300;
        if (read_json_number(body, hits_s, hits_e, "100", h100))
            out.hit_100 = (int)h100;
        if (read_json_number(body, hits_s, hits_e, "50", h50))
            out.hit_50 = (int)h50;
        if (read_json_number(body, hits_s, hits_e, "0", m))
            out.misses = (int)m;
        if (read_json_number(body, hits_s, hits_e, "sliderBreaks", sb))
            out.slider_breaks = (int)sb;
    }

    size_t play_pp_s = 0, play_pp_e = 0;
    if (find_member_value(body, play_s, play_e, "pp", play_pp_s, play_pp_e))
    {
        read_json_number(body, play_pp_s, play_pp_e, "current", out.pp_current);
        read_json_number(body, play_pp_s, play_pp_e, "fc", out.pp_fc);
        read_json_number(body, play_pp_s, play_pp_e, "maxAchieved", out.pp_max_achieved);
    }

    std::string raw_grade;
    size_t rank_s = 0, rank_e = 0;
    if (find_member_value(body, play_s, play_e, "rank", rank_s, rank_e))
        read_json_string(body, rank_s, rank_e, "current", raw_grade);
    else if (find_member_value(body, play_s, play_e, "grade", rank_s, rank_e))
        read_json_string(body, rank_s, rank_e, "current", raw_grade);

    // Result screen in tosu v2 stores final stats inside resultsScreen.
    size_t res_s = 0, res_e = 0;
    if ((out.state_number == 7 || out.state_number == 14) &&
        find_member_value(body, root_s, root_e, "resultsScreen", res_s, res_e))
    {
        read_json_number(body, res_s, res_e, "accuracy", out.accuracy);
        size_t res_hits_s = 0, res_hits_e = 0;
        if (find_member_value(body, res_s, res_e, "hits", res_hits_s, res_hits_e))
        {
            double h300 = 0.0, h100 = 0.0, h50 = 0.0, m = 0.0, sb = 0.0;
            if (read_json_number(body, res_hits_s, res_hits_e, "300", h300)) out.hit_300 = (int)h300;
            if (read_json_number(body, res_hits_s, res_hits_e, "100", h100)) out.hit_100 = (int)h100;
            if (read_json_number(body, res_hits_s, res_hits_e, "50", h50)) out.hit_50 = (int)h50;
            if (read_json_number(body, res_hits_s, res_hits_e, "0", m)) out.misses = (int)m;
            if (read_json_number(body, res_hits_s, res_hits_e, "sliderBreaks", sb)) out.slider_breaks = (int)sb;
        }
        size_t res_pp_s = 0, res_pp_e = 0;
        if (find_member_value(body, res_s, res_e, "pp", res_pp_s, res_pp_e))
        {
            read_json_number(body, res_pp_s, res_pp_e, "current", out.pp_current);
            read_json_number(body, res_pp_s, res_pp_e, "fc", out.pp_fc);
        }
        if (raw_grade.empty())
            read_json_string(body, res_s, res_e, "rank", raw_grade);
    }

    size_t perf_s = 0, perf_e = 0;
    if (find_member_value(body, root_s, root_e, "performance", perf_s, perf_e))
    {
        size_t acc_s = 0, acc_e = 0;
        if (find_member_value(body, perf_s, perf_e, "accuracy", acc_s, acc_e))
        {
            read_json_number(body, acc_s, acc_e, "100", out.pp_ss);
            read_json_number(body, acc_s, acc_e, "99", out.pp_99);
            read_json_number(body, acc_s, acc_e, "98", out.pp_98);
            read_json_number(body, acc_s, acc_e, "95", out.pp_95);
        }
    }

    const bool in_play = (out.state_number == 2 || out.state_number == 7 || out.state_number == 14 || out.pp_current > 0.0);
    assign_grade_or_fallback(raw_grade, in_play, out);

    out.connected = true;
    return true;
}

bool parse_tosu_v1(const std::string &body, PpSnapshot &out)
{
    const size_t root_s = 0;
    const size_t root_e = body.size();

    size_t menu_s = 0, menu_e = 0;
    size_t gp_s = 0, gp_e = 0;
    if (!find_member_value(body, root_s, root_e, "menu", menu_s, menu_e))
        return false;

    double state_num = -1.0;
    if (read_json_number(body, menu_s, menu_e, "state", state_num))
        out.state_number = (int)state_num;

    size_t bm_s = 0, bm_e = 0;
    if (find_member_value(body, menu_s, menu_e, "bm", bm_s, bm_e))
    {
        size_t time_s = 0, time_e = 0;
        if (find_member_value(body, bm_s, bm_e, "time", time_s, time_e))
        {
            double cur_ms = 0.0, mp3_ms = 0.0;
            if (read_json_number(body, time_s, time_e, "current", cur_ms))
                out.time_current_ms = (int)cur_ms;
            if (read_json_number(body, time_s, time_e, "mp3", mp3_ms))
                out.time_mp3_ms = (int)mp3_ms;
        }

        size_t stats_s = 0, stats_e = 0;
        if (find_member_value(body, bm_s, bm_e, "stats", stats_s, stats_e))
        {
            double mc = 0.0;
            if (read_json_number(body, stats_s, stats_e, "maxCombo", mc))
                out.max_combo = (int)mc;

            size_t bpm_s = 0, bpm_e = 0;
            if (find_member_value(body, stats_s, stats_e, "BPM", bpm_s, bpm_e))
            {
                if (!read_json_number(body, bpm_s, bpm_e, "realtime", out.bpm))
                {
                    if (!read_json_number(body, bpm_s, bpm_e, "max", out.bpm))
                        read_json_number(body, bpm_s, bpm_e, "min", out.bpm);
                }
            }

            if (!read_json_number(body, stats_s, stats_e, "SR", out.stars))
                read_json_number(body, stats_s, stats_e, "fullSR", out.stars);
        }
    }

    size_t mods_s = 0, mods_e = 0;
    if (find_member_value(body, menu_s, menu_e, "mods", mods_s, mods_e))
    {
        std::string mods_str;
        if (read_json_string(body, mods_s, mods_e, "str", mods_str))
            assign_mods_str(mods_str, out);
    }

    size_t menu_pp_s = 0, menu_pp_e = 0;
    if (find_member_value(body, menu_s, menu_e, "pp", menu_pp_s, menu_pp_e))
    {
        read_json_number(body, menu_pp_s, menu_pp_e, "100", out.pp_ss);
        read_json_number(body, menu_pp_s, menu_pp_e, "99", out.pp_99);
        read_json_number(body, menu_pp_s, menu_pp_e, "98", out.pp_98);
        read_json_number(body, menu_pp_s, menu_pp_e, "95", out.pp_95);
    }

    std::string raw_grade;
    if (find_member_value(body, root_s, root_e, "gameplay", gp_s, gp_e))
    {
        read_json_number(body, gp_s, gp_e, "accuracy", out.accuracy);

        size_t combo_s = 0, combo_e = 0;
        if (find_member_value(body, gp_s, gp_e, "combo", combo_s, combo_e))
        {
            double c = 0.0;
            if (read_json_number(body, combo_s, combo_e, "current", c))
                out.combo = (int)c;
        }

        size_t hits_s = 0, hits_e = 0;
        if (find_member_value(body, gp_s, gp_e, "hits", hits_s, hits_e))
        {
            double h300 = 0.0, h100 = 0.0, h50 = 0.0, m = 0.0, sb = 0.0;
            if (read_json_number(body, hits_s, hits_e, "300", h300)) out.hit_300 = (int)h300;
            if (read_json_number(body, hits_s, hits_e, "100", h100)) out.hit_100 = (int)h100;
            if (read_json_number(body, hits_s, hits_e, "50", h50)) out.hit_50 = (int)h50;
            if (read_json_number(body, hits_s, hits_e, "0", m)) out.misses = (int)m;
            if (read_json_number(body, hits_s, hits_e, "sliderBreaks", sb)) out.slider_breaks = (int)sb;
            read_json_number(body, hits_s, hits_e, "unstableRate", out.unstable_rate);

            size_t grade_s = 0, grade_e = 0;
            if (find_member_value(body, hits_s, hits_e, "grade", grade_s, grade_e))
                read_json_string(body, grade_s, grade_e, "current", raw_grade);
        }

        size_t gp_pp_s = 0, gp_pp_e = 0;
        if (find_member_value(body, gp_s, gp_e, "pp", gp_pp_s, gp_pp_e))
        {
            read_json_number(body, gp_pp_s, gp_pp_e, "current", out.pp_current);
            read_json_number(body, gp_pp_s, gp_pp_e, "fc", out.pp_fc);
        }
    }

    const bool in_play = (out.state_number == 2 || out.state_number == 7 || out.state_number == 14 || out.pp_current > 0.0);
    assign_grade_or_fallback(raw_grade, in_play, out);

    out.connected = true;
    return true;
}

bool http_get_local(HINTERNET hConnect, const wchar_t *path, std::string &out_body, DWORD &out_status)
{
    out_body.clear();
    out_status = 0;

    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
    if (!hRequest)
        return false;

    BOOL ok = WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
              WinHttpReceiveResponse(hRequest, NULL);
    if (ok)
    {
        DWORD status_size = sizeof(out_status);
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &out_status, &status_size, WINHTTP_NO_HEADER_INDEX);

        if (out_status == 200)
        {
            DWORD avail = 0;
            while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0)
            {
                if (out_body.size() + avail > 1024 * 1024)
                    break;
                size_t old_sz = out_body.size();
                out_body.resize(old_sz + avail);
                DWORD read_bytes = 0;
                if (!WinHttpReadData(hRequest, out_body.data() + old_sz, avail, &read_bytes))
                {
                    ok = FALSE;
                    break;
                }
                out_body.resize(old_sz + read_bytes);
            }
        }
    }

    WinHttpCloseHandle(hRequest);
    return ok && out_status == 200 && !out_body.empty();
}

void pp_worker_loop()
{
    HINTERNET hSession = WinHttpOpen(L"FreedomPP/1.0", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession)
    {
        g_pp_running = false;
        return;
    }

    WinHttpSetTimeouts(hSession, 300, 400, 400, 500);
    HINTERNET hConnect = WinHttpConnect(hSession, L"127.0.0.1", 24050, 0);

    bool use_v1_fallback = false;
    std::string body;
    double peak_pp_tracker = 0.0;

    while (!g_pp_stop.load() && cfg_pp_counter_enabled)
    {
        if (!hConnect)
            hConnect = WinHttpConnect(hSession, L"127.0.0.1", 24050, 0);

        PpSnapshot snap;
        bool parsed_ok = false;

        if (hConnect)
        {
            DWORD status = 0;
            if (!use_v1_fallback)
            {
                if (http_get_local(hConnect, L"/json/v2", body, status))
                    parsed_ok = parse_tosu_v2(body, snap);
                else if (status == 404)
                    use_v1_fallback = true;
            }
            if (use_v1_fallback)
            {
                if (http_get_local(hConnect, L"/json", body, status))
                    parsed_ok = parse_tosu_v1(body, snap);
                else if (status == 404)
                    use_v1_fallback = false;
            }
        }

        if (parsed_ok && snap.state_number == 2)
        {
            if (snap.pp_current <= 0.01 && snap.combo == 0 && snap.misses == 0 && snap.hit_100 == 0 && snap.hit_50 == 0)
                peak_pp_tracker = 0.0;
            peak_pp_tracker = std::max(peak_pp_tracker, std::max(snap.pp_current, snap.pp_max_achieved));
            snap.pp_max_achieved = peak_pp_tracker;
        }
        else if (parsed_ok)
        {
            peak_pp_tracker = 0.0;
        }

        {
            std::lock_guard<std::mutex> lock(g_pp_mutex);
            g_pp_snapshot = snap;
        }

        const int sleep_ms = parsed_ok ? 90 : 1000;
        for (int elapsed = 0; elapsed < sleep_ms && !g_pp_stop.load() && cfg_pp_counter_enabled; elapsed += 50)
            Sleep(50);
    }

    if (hConnect)
        WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    g_pp_running = false;
}

void ensure_pp_worker_running()
{
    if (g_pp_stop.load() || g_pp_running.load())
        return;

    std::lock_guard<std::mutex> lock(g_pp_thread_mutex);
    if (g_pp_stop.load() || g_pp_running.load())
        return;
    if (g_pp_thread.joinable())
        g_pp_thread.join();

    g_pp_running = true;
    g_pp_thread = std::thread(pp_worker_loop);
}
} // namespace

void get_pp_snapshot_copy(PpSnapshot &out)
{
    std::lock_guard<std::mutex> lock(g_pp_mutex);
    out = g_pp_snapshot;
}

ImFont *pick_font_for_px(float target_px)
{
    ImGuiIO &io = ImGui::GetIO();
    ImFont *best = font ? font : ImGui::GetFont();
    float best_diff = 1e9f;
    for (int i = 0; i < io.Fonts->Fonts.Size; ++i)
    {
        ImFont *f = io.Fonts->Fonts[i];
        if (!f || !f->IsLoaded())
            continue;
        const float diff = std::fabs(f->FontSize - target_px);
        if (diff < best_diff)
        {
            best_diff = diff;
            best = f;
        }
    }
    return best;
}

ImU32 scale_color(int r, int g, int b, float a, float master_alpha)
{
    int ia = (int)std::clamp(a * master_alpha * 255.0f, 0.0f, 255.0f);
    return IM_COL32(r, g, b, ia);
}

void add_hgradient_rect(ImDrawList *dl, ImVec2 p_min, ImVec2 p_max, float rounding, ImU32 col_left, ImU32 col_right)
{
    if (p_max.x <= p_min.x || p_max.y <= p_min.y)
        return;

    const int vtx_start = dl->VtxBuffer.Size;
    dl->AddRectFilled(p_min, p_max, IM_COL32(255, 255, 255, 255), rounding);
    const int vtx_end = dl->VtxBuffer.Size;

    const float span = (p_max.x - p_min.x > 0.001f) ? (p_max.x - p_min.x) : 1.0f;
    const float r0 = (float)((col_left >> IM_COL32_R_SHIFT) & 0xFF);
    const float g0 = (float)((col_left >> IM_COL32_G_SHIFT) & 0xFF);
    const float b0 = (float)((col_left >> IM_COL32_B_SHIFT) & 0xFF);
    const float a0 = (float)((col_left >> IM_COL32_A_SHIFT) & 0xFF);

    const float r1 = (float)((col_right >> IM_COL32_R_SHIFT) & 0xFF);
    const float g1 = (float)((col_right >> IM_COL32_G_SHIFT) & 0xFF);
    const float b1 = (float)((col_right >> IM_COL32_B_SHIFT) & 0xFF);
    const float a1 = (float)((col_right >> IM_COL32_A_SHIFT) & 0xFF);

    for (int i = vtx_start; i < vtx_end; ++i)
    {
        ImDrawVert &v = dl->VtxBuffer[i];
        float t = std::clamp((v.pos.x - p_min.x) / span, 0.0f, 1.0f);
        const int edge_a = (int)((v.col >> IM_COL32_A_SHIFT) & 0xFF);
        const int r = (int)(r0 + (r1 - r0) * t);
        const int g = (int)(g0 + (g1 - g0) * t);
        const int b = (int)(b0 + (b1 - b0) * t);
        const int a = (int)(((a0 + (a1 - a0) * t) * (float)edge_a) / 255.0f);
        v.col = IM_COL32(r, g, b, a);
    }
}

void add_text_with_glow(ImDrawList *dl, ImFont *f, float px, ImVec2 pos, ImU32 text_col, ImU32 glow_col, const char *text)
{
    if ((glow_col >> IM_COL32_A_SHIFT) & 0xFF)
    {
        const float off = std::max(1.0f, px * 0.055f);
        dl->AddText(f, px, ImVec2(pos.x - off, pos.y), glow_col, text);
        dl->AddText(f, px, ImVec2(pos.x + off, pos.y), glow_col, text);
        dl->AddText(f, px, ImVec2(pos.x, pos.y - off), glow_col, text);
        dl->AddText(f, px, ImVec2(pos.x, pos.y + off), glow_col, text);
    }
    dl->AddText(f, px, pos, text_col, text);
}

void resolve_grade_visual(const char *raw_grade, const char *&display_txt, int &r, int &g, int &b)
{
    if (std::strcmp(raw_grade, "XH") == 0)
    {
        display_txt = "SS"; r = 224; g = 224; b = 224;
    }
    else if (std::strcmp(raw_grade, "X") == 0)
    {
        display_txt = "SS"; r = 214; g = 194; b = 83;
    }
    else if (std::strcmp(raw_grade, "SH") == 0)
    {
        display_txt = "S"; r = 224; g = 224; b = 224;
    }
    else if (std::strcmp(raw_grade, "S") == 0)
    {
        display_txt = "S"; r = 214; g = 194; b = 83;
    }
    else if (std::strcmp(raw_grade, "A") == 0)
    {
        display_txt = "A"; r = 126; g = 214; b = 83;
    }
    else if (std::strcmp(raw_grade, "B") == 0)
    {
        display_txt = "B"; r = 83; g = 212; b = 214;
    }
    else if (std::strcmp(raw_grade, "C") == 0)
    {
        display_txt = "C"; r = 214; g = 83; b = 142;
    }
    else if (std::strcmp(raw_grade, "D") == 0)
    {
        display_txt = "D"; r = 240; g = 72; b = 72;
    }
    else
    {
        display_txt = "SS"; r = 224; g = 224; b = 224;
    }
}

void smooth_towards(float &cur, float target, float speed, float dt)
{
    const float k = 1.0f - std::exp(-speed * dt);
    cur += (target - cur) * k;
}

struct PpTheme
{
    int bg_l[3];
    int bg_r[3];
    int accent[3];
    int accent2[3];
    int border[3];
    int text_dim[3];
};

const PpTheme &get_pp_theme(int idx)
{
    static const PpTheme themes[4] = {
        // 0: Freedom Sakura (Midnight Glass + Sakura Pink)
        { { 16, 16, 26 }, { 26, 22, 36 }, { 255, 115, 178 }, { 194, 61, 122 }, { 96, 72, 114 }, { 176, 172, 196 } },
        // 1: Cyber Violet
        { { 22, 22, 34 }, { 18, 16, 28 }, { 132, 102, 255 }, { 70, 42, 190 }, { 84, 74, 132 }, { 174, 172, 202 } },
        // 2: Cyan Ice
        { { 14, 22, 34 }, { 18, 30, 44 }, { 56, 189, 248 },  { 2, 132, 199 }, { 58, 106, 146 }, { 168, 196, 214 } },
        // 3: Emerald Mint
        { { 14, 24, 20 }, { 18, 32, 26 }, { 74, 222, 128 },  { 22, 163, 74 }, { 58, 112, 84 }, { 170, 202, 184 } },
    };
    return themes[std::clamp(idx, 0, 3)];
}

void draw_pp_hud()
{
    if (!cfg_pp_counter_enabled)
        return;

    ensure_pp_worker_running();

    PpSnapshot snap;
    get_pp_snapshot_copy(snap);

    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.001f, 0.05f);
    // Show PP HUD strictly while playing (state 2) or when F11 menu is open for positioning/preview.
    const bool is_playing = snap.connected && (snap.state_number == 2);
    const bool show_preview = cfg_mod_menu_visible && !is_playing;

    static float anim_pp = 0.0f;
    static float anim_fc = 0.0f;
    static float anim_peak = 0.0f;
    static float anim_ss = 0.0f;
    static float anim_progress = 0.0f;
    static float anim_vis = 0.0f;

    const float target_vis = (cfg_mod_menu_visible || is_playing) ? 1.0f : 0.0f;
    smooth_towards(anim_vis, target_vis, 12.0f, dt);

    const double src_pp = is_playing ? snap.pp_current : (snap.pp_ss > 0.0 ? snap.pp_ss : 184.6);
    const double src_fc = is_playing ? snap.pp_fc : (snap.pp_ss > 0.0 ? snap.pp_ss : 212.0);
    const double src_peak = is_playing ? std::max(snap.pp_max_achieved, snap.pp_current) : (snap.pp_ss > 0.0 ? snap.pp_ss : 190.4);
    const double src_ss = (snap.pp_ss > 0.0) ? snap.pp_ss : 245.0;

    float target_progress = show_preview ? 0.62f : 0.0f;
    if (is_playing && snap.time_mp3_ms > 0)
        target_progress = std::clamp((float)snap.time_current_ms / (float)snap.time_mp3_ms, 0.0f, 1.0f);

    smooth_towards(anim_pp, (float)src_pp, 10.0f, dt);
    smooth_towards(anim_fc, (float)src_fc, 10.0f, dt);
    smooth_towards(anim_peak, (float)src_peak, 10.0f, dt);
    smooth_towards(anim_ss, (float)src_ss, 10.0f, dt);
    smooth_towards(anim_progress, target_progress, 12.0f, dt);

    if (anim_vis < 0.01f && !cfg_mod_menu_visible)
        return;

    static ImVec2 last_hud_pos(12.0f, 34.0f);
    static ImVec2 last_hud_size(300.0f, 52.0f);
    static bool has_hud_rect = false;
    static int menu_drag_mode = 0; // 0: none, 1: move, 2: resize
    static float menu_resize_start_w = 0.0f;
    static float menu_resize_start_scale = 1.0f;
    static ImVec2 menu_resize_start_mouse(0.0f, 0.0f);
    static int alt_drag_mode = 0; // 0: none, 1: move, 2: resize
    static ImVec2 alt_drag_offset(0.0f, 0.0f);
    static float alt_resize_start_w = 0.0f;
    static float alt_resize_start_scale = 1.0f;
    static ImVec2 alt_resize_start_mouse(0.0f, 0.0f);

    ImVec2 disp = ImGui::GetIO().DisplaySize;
    const float base_u = (disp.y > 100.0f) ? std::clamp(disp.y / 1080.0f, 0.56f, 1.05f) : 0.60f;
    cfg_pp_hud_scale = std::clamp(cfg_pp_hud_scale, 0.55f, 1.80f);
    cfg_pp_hud_opacity = std::clamp(cfg_pp_hud_opacity, 0.30f, 1.00f);
    const float s = base_u * cfg_pp_hud_scale;

    const int right_rows = cfg_pp_show_details
        ? ((cfg_pp_show_map_stats ? 1 : 0) + (cfg_pp_show_acc_ur ? 1 : 0) + (cfg_pp_show_hits ? 1 : 0))
        : 0;
    const bool show_right_zone = (right_rows > 0);

    const float left_w = 276.0f * s;
    const float right_w = show_right_zone ? (268.0f * s) : 0.0f;
    const float box_w = left_w + right_w;
    const float box_h = show_right_zone ? ((right_rows >= 3) ? (92.0f * s) : (78.0f * s)) : (74.0f * s);
    const float rounding = 10.0f * s;
    const float win_w = box_w + 4.0f * s;
    const float win_h = box_h + 4.0f * s;

    if (g_pp_reset_hud_pos)
    {
        cfg_pp_hud_x = -1.0f;
        cfg_pp_hud_y = -1.0f;
        g_pp_reset_hud_pos = false;
    }

    const float handle_sz = std::clamp(16.0f * base_u, 13.0f, 24.0f);

    // Allow Alt + Left-Drag (move) or Alt + Corner-Drag (resize) directly in gameplay.
    if (!cfg_mod_menu_visible && disp.x > 100.0f && disp.y > 100.0f)
    {
        const ImVec2 mp = ImGui::GetIO().MousePos;
        const bool lmb_down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        const bool alt_down = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
        if (alt_drag_mode == 0)
        {
            if (alt_down && lmb_down && has_hud_rect &&
                mp.x >= last_hud_pos.x && mp.x <= last_hud_pos.x + last_hud_size.x &&
                mp.y >= last_hud_pos.y && mp.y <= last_hud_pos.y + last_hud_size.y)
            {
                const bool in_corner =
                    mp.x >= last_hud_pos.x + last_hud_size.x - handle_sz &&
                    mp.y >= last_hud_pos.y + last_hud_size.y - handle_sz;
                if (in_corner)
                {
                    alt_drag_mode = 2;
                    alt_resize_start_w = box_w;
                    alt_resize_start_scale = cfg_pp_hud_scale;
                    alt_resize_start_mouse = mp;
                }
                else
                {
                    alt_drag_mode = 1;
                    alt_drag_offset = ImVec2(mp.x - last_hud_pos.x, mp.y - last_hud_pos.y);
                }
            }
        }
        else if (lmb_down)
        {
            if (alt_drag_mode == 1)
            {
                cfg_pp_hud_x = std::clamp(mp.x - alt_drag_offset.x, 0.0f, std::max(0.0f, disp.x - win_w));
                cfg_pp_hud_y = std::clamp(mp.y - alt_drag_offset.y, 0.0f, std::max(0.0f, disp.y - win_h));
            }
            else if (alt_drag_mode == 2 && alt_resize_start_w > 1.0f)
            {
                const float dx = mp.x - alt_resize_start_mouse.x;
                const float dy = (mp.y - alt_resize_start_mouse.y) * 2.5f;
                const float delta = (std::fabs(dx) >= std::fabs(dy)) ? dx : dy;
                const float ratio = std::max(0.25f, (alt_resize_start_w + delta) / alt_resize_start_w);
                cfg_pp_hud_scale = std::clamp(alt_resize_start_scale * ratio, 0.55f, 1.80f);
            }
        }
        else
        {
            alt_drag_mode = 0;
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        }
    }
    else
    {
        alt_drag_mode = 0;
    }

    if (disp.x > 100.0f && disp.y > 100.0f)
    {
        float hud_x = cfg_pp_hud_x;
        float hud_y = cfg_pp_hud_y;
        if (hud_x < 0.0f || hud_y < 0.0f)
        {
            hud_x = std::max(10.0f, disp.x * 0.012f);
            hud_y = std::max(34.0f, disp.y * 0.060f);
        }
        hud_x = std::clamp(hud_x, 0.0f, std::max(0.0f, disp.x - win_w));
        hud_y = std::clamp(hud_y, 0.0f, std::max(0.0f, disp.y - win_h));
        ImGui::SetNextWindowPos(ImVec2(hud_x, hud_y), ImGuiCond_Always, ImVec2(0.0f, 0.0f));
    }

    float hover_alpha = 1.0f;
    if (!cfg_mod_menu_visible && alt_drag_mode == 0 && has_hud_rect)
    {
        ImVec2 mp = ImGui::GetIO().MousePos;
        if (mp.x >= 0.0f && mp.y >= 0.0f)
        {
            float cx = std::clamp(mp.x, last_hud_pos.x, last_hud_pos.x + last_hud_size.x);
            float cy = std::clamp(mp.y, last_hud_pos.y, last_hud_pos.y + last_hud_size.y);
            float dx = mp.x - cx;
            float dy = mp.y - cy;
            float dist = std::sqrt(dx * dx + dy * dy);
            if (dist < 90.0f)
            {
                float t = std::clamp((dist - 15.0f) / 75.0f, 0.0f, 1.0f);
                hover_alpha = 0.22f + 0.78f * t;
            }
        }
    }

    const float master_alpha = anim_vis * hover_alpha;
    const PpTheme &theme = get_pp_theme(cfg_pp_hud_theme);

    ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground;
    if (!cfg_mod_menu_visible)
        flags |= ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoMove;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    if (ImGui::Begin("##freedom_pp_hud_v2", nullptr, flags))
    {
        const ImVec2 win_pos = ImGui::GetWindowPos();
        const ImVec2 box_min(win_pos.x + 2.0f * s, win_pos.y + 2.0f * s);
        const ImVec2 box_max(box_min.x + box_w, box_min.y + box_h);
        last_hud_pos = win_pos;
        last_hud_size = ImVec2(win_w, win_h);
        has_hud_rect = true;

        bool drag_hovered = false;
        bool corner_hovered = false;
        if (cfg_mod_menu_visible)
        {
            const ImVec2 mp = ImGui::GetIO().MousePos;
            ImGui::SetCursorScreenPos(box_min);
            ImGui::InvisibleButton("##pp_hud_interact", ImVec2(box_w, box_h));
            drag_hovered = ImGui::IsItemHovered();
            corner_hovered = drag_hovered &&
                mp.x >= box_max.x - handle_sz && mp.y >= box_max.y - handle_sz;

            if (ImGui::IsItemActivated())
            {
                if (corner_hovered)
                {
                    menu_drag_mode = 2;
                    menu_resize_start_w = box_w;
                    menu_resize_start_scale = cfg_pp_hud_scale;
                    menu_resize_start_mouse = mp;
                }
                else
                {
                    menu_drag_mode = 1;
                }
            }

            if (menu_drag_mode == 2 || corner_hovered)
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);

            if (drag_hovered && !ImGui::IsItemActive())
            {
                if (corner_hovered)
                    ImGui::SetTooltip("Tarik pojok ini untuk ubah ukuran PP HUD (%.2fx)", cfg_pp_hud_scale);
                else
                    ImGui::SetTooltip("Geser untuk pindah posisi | Tarik pojok kanan-bawah untuk ubah ukuran");
            }

            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f))
            {
                if (menu_drag_mode == 1)
                {
                    if (cfg_pp_hud_x < 0.0f || cfg_pp_hud_y < 0.0f)
                    {
                        cfg_pp_hud_x = win_pos.x;
                        cfg_pp_hud_y = win_pos.y;
                    }
                    const ImVec2 delta = ImGui::GetIO().MouseDelta;
                    cfg_pp_hud_x = std::clamp(cfg_pp_hud_x + delta.x, 0.0f, std::max(0.0f, disp.x - win_w));
                    cfg_pp_hud_y = std::clamp(cfg_pp_hud_y + delta.y, 0.0f, std::max(0.0f, disp.y - win_h));
                }
                else if (menu_drag_mode == 2 && menu_resize_start_w > 1.0f)
                {
                    const float dx = mp.x - menu_resize_start_mouse.x;
                    const float dy = (mp.y - menu_resize_start_mouse.y) * 2.5f;
                    const float delta = (std::fabs(dx) >= std::fabs(dy)) ? dx : dy;
                    const float ratio = std::max(0.25f, (menu_resize_start_w + delta) / menu_resize_start_w);
                    cfg_pp_hud_scale = std::clamp(menu_resize_start_scale * ratio, 0.55f, 1.80f);
                }
            }

            if (ImGui::IsItemDeactivated())
            {
                menu_drag_mode = 0;
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            }
        }
        else
        {
            menu_drag_mode = 0;
        }

        ImDrawList *dl = ImGui::GetWindowDrawList();
        const float bg_alpha = master_alpha * cfg_pp_hud_opacity;

        // Soft ambient drop shadow.
        dl->AddRectFilled(
            ImVec2(box_min.x - 1.5f * s, box_min.y + 2.0f * s),
            ImVec2(box_max.x + 1.5f * s, box_max.y + 4.0f * s),
            scale_color(0, 0, 0, 0.42f * cfg_pp_hud_opacity, master_alpha),
            rounding);

        // Glass card background gradient.
        add_hgradient_rect(
            dl, box_min, box_max, rounding,
            scale_color(theme.bg_l[0], theme.bg_l[1], theme.bg_l[2], 1.0f, bg_alpha),
            scale_color(theme.bg_r[0], theme.bg_r[1], theme.bg_r[2], 1.0f, bg_alpha));

        // Left accent glow strip clipped inside rounded left edge.
        dl->PushClipRect(box_min, ImVec2(box_min.x + 5.0f * s, box_max.y), true);
        dl->AddRectFilled(
            box_min, ImVec2(box_min.x + 14.0f * s, box_max.y),
            scale_color(theme.accent[0], theme.accent[1], theme.accent[2], 0.90f, master_alpha),
            rounding);
        dl->PopClipRect();

        // Bottom song progress bar clipped smoothly inside the card bottom edge.
        const float prog_h = std::max(2.0f, 3.2f * s);
        const ImVec2 prog_min(box_min.x, box_max.y - prog_h);
        dl->PushClipRect(prog_min, box_max, true);
        dl->AddRectFilled(box_min, box_max, scale_color(255, 255, 255, 0.09f, master_alpha), rounding);
        if (anim_progress > 0.004f)
        {
            const float fill_x = box_min.x + box_w * anim_progress;
            dl->PushClipRect(prog_min, ImVec2(fill_x, box_max.y), true);
            add_hgradient_rect(
                dl, box_min, box_max, rounding,
                scale_color(theme.accent[0], theme.accent[1], theme.accent[2], 1.0f, master_alpha),
                scale_color(theme.accent2[0], theme.accent2[1], theme.accent2[2], 1.0f, master_alpha));
            dl->PopClipRect();
        }
        dl->PopClipRect();

        // Card border (highlights cleanly during hover/drag/resize).
        const bool interacting = cfg_mod_menu_visible || (alt_drag_mode != 0);
        const ImU32 border_col = interacting
            ? scale_color(theme.accent[0], theme.accent[1], theme.accent[2], (drag_hovered || alt_drag_mode != 0) ? 0.95f : 0.65f, master_alpha)
            : scale_color(theme.border[0], theme.border[1], theme.border[2], 0.65f, master_alpha);
        dl->AddRect(box_min, box_max, border_col, rounding, 0, (drag_hovered || alt_drag_mode != 0) ? 1.5f : 1.0f);

        // ---- Left Zone: Rank Badge + Main PP + Peak/FC/SS ----
        const float pad_x = 14.0f * s;
        const float badge_sz = std::clamp(44.0f * s, 22.0f, 82.0f);
        const ImVec2 badge_min(box_min.x + pad_x, box_min.y + (box_h - prog_h - badge_sz) * 0.5f);
        const ImVec2 badge_max(badge_min.x + badge_sz, badge_min.y + badge_sz);

        const char *grade_txt = "SS";
        int gr = 224, gg = 224, gb = 224;
        resolve_grade_visual(is_playing ? snap.grade : "XH", grade_txt, gr, gg, gb);

        const float badge_r = 8.0f * s;
        dl->AddRectFilled(badge_min, badge_max, scale_color(gr, gg, gb, 0.14f, master_alpha), badge_r);
        dl->AddRect(badge_min, badge_max, scale_color(gr, gg, gb, 0.52f, master_alpha), badge_r, 0, 1.0f);

        const float rank_px = std::clamp(26.0f * s, 14.0f, 48.0f);
        ImFont *rank_font = pick_font_for_px(rank_px);
        const ImVec2 rank_sz = rank_font->CalcTextSizeA(rank_px, FLT_MAX, 0.0f, grade_txt);
        add_text_with_glow(
            dl, rank_font, rank_px,
            ImVec2(badge_min.x + (badge_sz - rank_sz.x) * 0.5f, badge_min.y + (badge_sz - rank_sz.y) * 0.5f),
            scale_color(gr, gg, gb, 1.0f, master_alpha),
            scale_color(gr, gg, gb, 0.25f, master_alpha),
            grade_txt);

        // Main PP value + Sub metrics.
        const float tx0 = badge_max.x + 11.0f * s;
        const float avail_left_w = (box_min.x + left_w) - tx0 - 10.0f * s;

        const float pp_px = std::clamp(29.0f * s, 15.0f, 52.0f);
        const float sub_px = std::clamp(13.5f * s, 10.0f, 25.0f);
        ImFont *pp_font = pick_font_for_px(pp_px);
        ImFont *sub_font = pick_font_for_px(sub_px);

        char pp_num_buf[32];
        if (cfg_pp_decimals)
            stbsp_snprintf(pp_num_buf, sizeof(pp_num_buf), "%.1f", anim_pp);
        else
            stbsp_snprintf(pp_num_buf, sizeof(pp_num_buf), "%lld", (long long)std::llround(anim_pp));
        const char *pp_suf = " pp";

        const ImVec2 num_sz = pp_font->CalcTextSizeA(pp_px, FLT_MAX, 0.0f, pp_num_buf);
        const ImVec2 suf_sz = pp_font->CalcTextSizeA(pp_px * 0.62f, FLT_MAX, 0.0f, pp_suf);
        ImFont *suf_font = pick_font_for_px(pp_px * 0.62f);

        char sub_buf[64];
        stbsp_snprintf(sub_buf, sizeof(sub_buf), "PK %lld | FC %lld | SS %lld",
            (long long)std::llround(anim_peak),
            (long long)std::llround(anim_fc),
            (long long)std::llround(anim_ss));
        ImVec2 sub_sz = sub_font->CalcTextSizeA(sub_px, FLT_MAX, 0.0f, sub_buf);
        if (sub_sz.x > avail_left_w)
        {
            stbsp_snprintf(sub_buf, sizeof(sub_buf), "PK %lld | FC %lld",
                (long long)std::llround(anim_peak),
                (long long)std::llround(anim_fc));
            sub_sz = sub_font->CalcTextSizeA(sub_px, FLT_MAX, 0.0f, sub_buf);
        }

        const float block_h = num_sz.y + 3.0f * s + sub_sz.y;
        const float ty = box_min.y + (box_h - prog_h - block_h) * 0.5f;

        dl->AddText(pp_font, pp_px, ImVec2(tx0, ty), scale_color(248, 248, 252, 1.0f, master_alpha), pp_num_buf);
        add_text_with_glow(
            dl, suf_font, pp_px * 0.62f,
            ImVec2(tx0 + num_sz.x, ty + (num_sz.y - suf_sz.y) - 2.0f * s),
            scale_color(theme.accent[0], theme.accent[1], theme.accent[2], 1.0f, master_alpha),
            scale_color(theme.accent2[0], theme.accent2[1], theme.accent2[2], 0.45f, master_alpha),
            pp_suf);

        const bool broke = is_playing && (snap.misses >= 1 || snap.slider_breaks >= 1);
        dl->AddText(
            sub_font, sub_px,
            ImVec2(tx0, ty + num_sz.y + 3.0f * s),
            broke
                ? scale_color(theme.accent[0], theme.accent[1], theme.accent[2], 0.95f, master_alpha)
                : scale_color(theme.text_dim[0], theme.text_dim[1], theme.text_dim[2], 0.95f, master_alpha),
            sub_buf);

        // ---- Right Zone: Map Stats + Acc/Combo/UR + Hits ----
        if (show_right_zone)
        {
            const float div_x = box_min.x + left_w;
            dl->AddLine(
                ImVec2(div_x, box_min.y + 10.0f * s),
                ImVec2(div_x, box_max.y - prog_h - 10.0f * s),
                scale_color(theme.border[0], theme.border[1], theme.border[2], 0.55f, master_alpha),
                1.0f);

            const float rx0 = div_x + 13.0f * s;
            const float avail_right_w = box_max.x - rx0 - 12.0f * s;
            const float row_h = (box_h - prog_h - 12.0f * s) / (float)right_rows;
            float cur_y = box_min.y + 6.0f * s;

            // Row 1: Map Stats (Stars, BPM, Mods)
            if (cfg_pp_show_map_stats)
            {
                const float chip_px = std::clamp(13.0f * s, 9.5f, 24.0f);
                ImFont *chip_font = pick_font_for_px(chip_px);
                const float chip_h = chip_px + 6.0f * s;
                const float cy = cur_y + (row_h - chip_h) * 0.5f;
                float cx = rx0;

                const double disp_stars = (snap.connected && snap.stars > 0.0) ? snap.stars : (show_preview ? 6.42 : 0.0);
                const double disp_bpm = (snap.connected && snap.bpm > 0.0) ? snap.bpm : (show_preview ? 192.0 : 0.0);
                const char *disp_mods = (snap.connected && snap.mods[0] != '\0') ? snap.mods : (show_preview ? "HDDT" : "");

                auto draw_chip = [&](const char *txt, int r, int g, int b, float bg_a) {
                    const ImVec2 tsz = chip_font->CalcTextSizeA(chip_px, FLT_MAX, 0.0f, txt);
                    const float cw = tsz.x + 11.0f * s;
                    if (cx + cw > rx0 + avail_right_w + 2.0f)
                        return;
                    const ImVec2 cmin(cx, cy);
                    const ImVec2 cmax(cx + cw, cy + chip_h);
                    dl->AddRectFilled(cmin, cmax, scale_color(r, g, b, bg_a, master_alpha), 5.0f * s);
                    dl->AddRect(cmin, cmax, scale_color(r, g, b, 0.45f, master_alpha), 5.0f * s, 0, 1.0f);
                    dl->AddText(chip_font, chip_px,
                        ImVec2(cmin.x + (cw - tsz.x) * 0.5f, cmin.y + (chip_h - tsz.y) * 0.5f),
                        scale_color(242, 244, 250, 0.98f, master_alpha), txt);
                    cx += cw + 5.0f * s;
                };

                char sr_buf[24];
                stbsp_snprintf(sr_buf, sizeof(sr_buf), "%.2f*", disp_stars);
                draw_chip(sr_buf, 232, 188, 72, 0.16f);

                if (disp_bpm > 0.5)
                {
                    char bpm_buf[24];
                    stbsp_snprintf(bpm_buf, sizeof(bpm_buf), "%.0f BPM", disp_bpm);
                    draw_chip(bpm_buf, theme.accent[0], theme.accent[1], theme.accent[2], 0.14f);
                }

                if (disp_mods[0] != '\0')
                {
                    char mod_buf[40];
                    stbsp_snprintf(mod_buf, sizeof(mod_buf), "+%s", disp_mods);
                    draw_chip(mod_buf, 96, 198, 255, 0.16f);
                }

                cur_y += row_h;
            }

            // Row 2: Accuracy | Combo/MaxCombo | UR
            if (cfg_pp_show_acc_ur)
            {
                const float info_px = std::clamp(14.5f * s, 10.5f, 26.0f);
                ImFont *info_font = pick_font_for_px(info_px);

                const double disp_acc = is_playing ? snap.accuracy : 98.74;
                const int disp_combo = is_playing ? snap.combo : 245;
                const int disp_max_c = is_playing ? snap.max_combo : (snap.max_combo > 0 ? snap.max_combo : 510);
                const double disp_ur = is_playing ? snap.unstable_rate : 84.0;

                char info_buf[64];
                if (disp_max_c > 0)
                    stbsp_snprintf(info_buf, sizeof(info_buf), "%.2f%% | %d/%dx | UR %.0f", disp_acc, disp_combo, disp_max_c, disp_ur);
                else
                    stbsp_snprintf(info_buf, sizeof(info_buf), "%.2f%% | %dx | UR %.0f", disp_acc, disp_combo, disp_ur);

                const ImVec2 isz = info_font->CalcTextSizeA(info_px, FLT_MAX, 0.0f, info_buf);
                dl->AddText(
                    info_font, info_px,
                    ImVec2(rx0, cur_y + (row_h - isz.y) * 0.5f),
                    scale_color(238, 240, 248, 0.96f, master_alpha),
                    info_buf);

                cur_y += row_h;
            }

            // Row 3: Hits (100, 50, Miss, SliderBreak)
            if (cfg_pp_show_hits)
            {
                const float hit_px = std::clamp(13.5f * s, 10.0f, 24.0f);
                ImFont *hit_font = pick_font_for_px(hit_px);
                const float col_w = avail_right_w / 4.0f;
                const float dot_r = std::max(2.2f, 3.2f * s);

                struct HitItem
                {
                    const char *label;
                    int count;
                    int r, g, b;
                    bool highlight;
                } items[4] = {
                    { "100", is_playing ? snap.hit_100 : 3,      173, 255, 47,  true },
                    { "50",  is_playing ? snap.hit_50 : 0,       152, 110, 255, true },
                    { "X",   is_playing ? snap.misses : 1,       255, 72,  72,  true },
                    { "SB",  is_playing ? snap.slider_breaks : 0, 255, 168, 64, (is_playing ? snap.slider_breaks > 0 : false) },
                };

                for (int i = 0; i < 4; ++i)
                {
                    char hbuf[24];
                    stbsp_snprintf(hbuf, sizeof(hbuf), "%s:%d", items[i].label, items[i].count);
                    const ImVec2 hsz = hit_font->CalcTextSizeA(hit_px, FLT_MAX, 0.0f, hbuf);
                    const float hx = rx0 + col_w * (float)i;
                    const float hy = cur_y + (row_h - hsz.y) * 0.5f;

                    const int dr = items[i].highlight ? items[i].r : 140;
                    const int dg = items[i].highlight ? items[i].g : 140;
                    const int db = items[i].highlight ? items[i].b : 152;
                    dl->AddCircleFilled(ImVec2(hx + dot_r, cur_y + row_h * 0.5f), dot_r, scale_color(dr, dg, db, 1.0f, master_alpha));
                    dl->AddText(
                        hit_font, hit_px,
                        ImVec2(hx + dot_r * 2.0f + 4.0f * s, hy),
                        items[i].highlight
                            ? scale_color(238, 240, 248, 0.96f, master_alpha)
                            : scale_color(155, 158, 174, 0.78f, master_alpha),
                        hbuf);
                }
            }
        }

        // Bottom-right resize grip indicator while F11 menu is open or Alt-interacting.
        if (interacting)
        {
            const ImU32 grip_col = (corner_hovered || menu_drag_mode == 2 || alt_drag_mode == 2)
                ? IM_COL32(255, 255, 255, 245)
                : scale_color(theme.accent[0], theme.accent[1], theme.accent[2], 0.90f, master_alpha);
            const float gx = box_max.x - 4.0f * s;
            const float gy = box_max.y - 4.0f * s;
            dl->AddLine(ImVec2(gx - 7.0f * s, gy), ImVec2(gx, gy - 7.0f * s), grip_col, 1.6f);
            dl->AddLine(ImVec2(gx - 3.5f * s, gy), ImVec2(gx, gy - 3.5f * s), grip_col, 1.6f);
        }
    }
    ImGui::End();

    ImGui::PopStyleVar(2);
}

void draw_pp_settings_ui()
{
    ImGui::Text("PP Counter (tosu)");
    if (ImGui::Checkbox("Enable PP Counter##pp_enable", &cfg_pp_counter_enabled))
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    if (cfg_pp_counter_enabled)
    {
        ImGui::SameLine();
        if (ImGui::Checkbox("Details Panel##pp_details", &cfg_pp_show_details))
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        ImGui::SameLine();
        if (ImGui::Checkbox("Decimals##pp_decimals", &cfg_pp_decimals))
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);

        if (cfg_pp_show_details)
        {
            if (ImGui::Checkbox("Map (SR/BPM/Mods)##pp_map_stats", &cfg_pp_show_map_stats))
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            ImGui::SameLine();
            if (ImGui::Checkbox("Acc/Combo/UR##pp_acc_ur", &cfg_pp_show_acc_ur))
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
            ImGui::SameLine();
            if (ImGui::Checkbox("Hits##pp_hits", &cfg_pp_show_hits))
                ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        }

        const char *theme_names[] = { "Freedom Sakura", "Cyber Violet", "Cyan Ice", "Emerald Mint" };
        ImGui::PushItemWidth(ImGui::GetFontSize() * 10.5f);
        if (ImGui::Combo("Theme##pp_theme", &cfg_pp_hud_theme, theme_names, 4))
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);

        ImGui::SliderFloat("Scale##pp_scale", &cfg_pp_hud_scale, 0.55f, 1.80f, "%.2fx");
        if (ImGui::IsItemDeactivatedAfterEdit())
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        ImGui::SameLine();
        if (ImGui::Button("Reset Scale##pp_reset_scale"))
        {
            cfg_pp_hud_scale = 1.00f;
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        }

        ImGui::SliderFloat("Opacity##pp_opacity", &cfg_pp_hud_opacity, 0.30f, 1.00f, "%.2f");
        if (ImGui::IsItemDeactivatedAfterEdit())
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        ImGui::SameLine();
        if (ImGui::Button("Reset Pos##pp_reset_pos"))
        {
            cfg_pp_hud_x = -1.0f;
            cfg_pp_hud_y = -1.0f;
            g_pp_reset_hud_pos = true;
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        }
        ImGui::PopItemWidth();

        ImGui::TextDisabled("Mode: Hanya tampil saat bermain (F11 / tahan Alt: geser atau tarik pojok kanan-bawah)");

        PpSnapshot snap;
        get_pp_snapshot_copy(snap);
        if (snap.connected)
        {
            ImGui::TextColored(LOG_OK, "tosu: Connected (127.0.0.1:24050)");
            ImGui::TextDisabled("Live: %.1f pp | Peak: %.1f | FC: %.0f | SS: %.0f | %.2f* %.0f BPM",
                snap.pp_current, snap.pp_max_achieved, snap.pp_fc, snap.pp_ss, snap.stars, snap.bpm);
        }
        else
        {
            ImGui::TextColored(SILVER, "tosu: Waiting on 127.0.0.1:24050 (run via injector/tosu.exe)");
        }
    }
}

void shutdown_pp_counter()
{
    g_pp_stop = true;
    std::lock_guard<std::mutex> lock(g_pp_thread_mutex);
    if (g_pp_thread.joinable())
        g_pp_thread.join();
}

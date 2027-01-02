#ifndef NOMINMAX
#define NOMINMAX
#endif

#pragma comment(lib, "Winhttp.lib")

#include "pp_counter.h"
#include "ui/config.h"
#include "ui/colors.h"
#include "ui/ui_theme.h"

#ifdef FR_LAZER
extern bool is_lazer_menu_shown();
static inline bool pp_is_menu_open() { return is_lazer_menu_shown(); }
static const char *const PP_MENU_KEY = "F7/Ins";
#else
static inline bool pp_is_menu_open() { return cfg_mod_menu_visible; }
static const char *const PP_MENU_KEY = "F11";
#endif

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
// ---- Lightweight zero-allocation JSON scanner (single-pass per object) ----

inline size_t skip_ws(const char *s, size_t i, size_t end)
{
    while (i < end && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n'))
        ++i;
    return i;
}

inline size_t skip_json_string(const char *s, size_t i, size_t end)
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

inline size_t skip_json_value(const char *s, size_t i, size_t end)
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

inline bool parse_number_inline(const char *s, size_t vs, size_t ve, double &out_val)
{
    if (vs >= ve)
        return false;
    const char first = s[vs];
    if (!(first == '-' || first == '+' || (first >= '0' && first <= '9')))
        return false;
    // body is null-terminated and JSON numbers end at delimiter ',', '}', ']', whitespace.
    char *endp = nullptr;
    double parsed = std::strtod(s + vs, &endp);
    if (endp == s + vs)
        return false;
    out_val = parsed;
    return true;
}

inline bool key_eq(const char *s, size_t ks, size_t klen, const char *lit, size_t lit_len)
{
    return (klen == lit_len) && (std::memcmp(s + ks, lit, lit_len) == 0);
}

#define KEY_EQ(s, ks, klen, lit) key_eq((s), (ks), (klen), (lit), sizeof(lit) - 1)

// Iterate direct key/value members of a JSON object once, invoking cb(key_start, key_len, val_start, val_end).
template <typename Fn>
void scan_object(const char *s, size_t obj_start, size_t obj_end, Fn &&cb)
{
    size_t i = skip_ws(s, obj_start, obj_end);
    if (i >= obj_end || s[i] != '{')
        return;
    ++i;

    while (i < obj_end)
    {
        i = skip_ws(s, i, obj_end);
        if (i >= obj_end || s[i] == '}')
            return;
        if (s[i] == ',')
        {
            ++i;
            continue;
        }
        if (s[i] != '"')
            return;

        const size_t ks = i + 1;
        const size_t ke = skip_json_string(s, i, obj_end);
        if (ke <= ks || ke > obj_end)
            return;
        const size_t klen = (ke - 1) - ks;

        i = skip_ws(s, ke, obj_end);
        if (i >= obj_end || s[i] != ':')
            return;
        ++i;

        const size_t vs = skip_ws(s, i, obj_end);
        const size_t ve = skip_json_value(s, vs, obj_end);
        if (!cb(ks, klen, vs, ve))
            return;
        i = ve;
    }
}

void parse_hits_obj(const char *s, size_t hs, size_t he, PpSnapshot &out)
{
    scan_object(s, hs, he, [&](size_t ks, size_t klen, size_t vs, size_t ve) {
        double v = 0.0;
        if (KEY_EQ(s, ks, klen, "100") && parse_number_inline(s, vs, ve, v))
            out.hit_100 = (int)v;
        else if (KEY_EQ(s, ks, klen, "50") && parse_number_inline(s, vs, ve, v))
            out.hit_50 = (int)v;
        else if (KEY_EQ(s, ks, klen, "0") && parse_number_inline(s, vs, ve, v))
            out.misses = (int)v;
        else if (KEY_EQ(s, ks, klen, "sliderBreaks") && parse_number_inline(s, vs, ve, v))
            out.slider_breaks = (int)v;
        return true;
    });
}

void parse_pp_obj(const char *s, size_t ps, size_t pe, PpSnapshot &out)
{
    scan_object(s, ps, pe, [&](size_t ks, size_t klen, size_t vs, size_t ve) {
        if (KEY_EQ(s, ks, klen, "current"))
            parse_number_inline(s, vs, ve, out.pp_current);
        else if (KEY_EQ(s, ks, klen, "fc"))
            parse_number_inline(s, vs, ve, out.pp_fc);
        return true;
    });
}

// Single-pass zero-allocation parser for tosu /json/v2 extracting only InGame2 fields.
bool parse_tosu_v2_fast(const std::string &body, PpSnapshot &out)
{
    const char *s = body.c_str();
    const size_t end = body.size();
    bool got_state = false;
    bool got_play = false;
    size_t res_s = 0, res_e = 0;

    scan_object(s, 0, end, [&](size_t ks, size_t klen, size_t vs, size_t ve) {
        if (KEY_EQ(s, ks, klen, "state"))
        {
            got_state = true;
            scan_object(s, vs, ve, [&](size_t sk, size_t sl, size_t sv, size_t se) {
                double n = -1.0;
                if (KEY_EQ(s, sk, sl, "number") && parse_number_inline(s, sv, se, n))
                {
                    out.state_number = (int)n;
                    return false;
                }
                return true;
            });
        }
        else if (KEY_EQ(s, ks, klen, "beatmap"))
        {
            scan_object(s, vs, ve, [&](size_t bk, size_t bl, size_t bv, size_t be) {
                if (KEY_EQ(s, bk, bl, "time"))
                {
                    scan_object(s, bv, be, [&](size_t tk, size_t tl, size_t tv, size_t te) {
                        double t = 0.0;
                        if (KEY_EQ(s, tk, tl, "live") && parse_number_inline(s, tv, te, t))
                            out.time_current_ms = (int)t;
                        else if (KEY_EQ(s, tk, tl, "mp3Length") && parse_number_inline(s, tv, te, t))
                            out.time_mp3_ms = (int)t;
                        return true;
                    });
                    return false;
                }
                return true;
            });
        }
        else if (KEY_EQ(s, ks, klen, "play"))
        {
            got_play = true;
            scan_object(s, vs, ve, [&](size_t pk, size_t pl, size_t pv, size_t pe) {
                if (KEY_EQ(s, pk, pl, "hits"))
                    parse_hits_obj(s, pv, pe, out);
                else if (KEY_EQ(s, pk, pl, "pp"))
                    parse_pp_obj(s, pv, pe, out);
                return true;
            });
        }
        else if (KEY_EQ(s, ks, klen, "resultsScreen"))
        {
            res_s = vs;
            res_e = ve;
        }
        else if (KEY_EQ(s, ks, klen, "performance"))
        {
            if (out.state_number != 2)
            {
                scan_object(s, vs, ve, [&](size_t fk, size_t fl, size_t fv, size_t fe) {
                    if (KEY_EQ(s, fk, fl, "accuracy"))
                    {
                        scan_object(s, fv, fe, [&](size_t ak, size_t al, size_t av, size_t ae) {
                            if (KEY_EQ(s, ak, al, "100"))
                            {
                                parse_number_inline(s, av, ae, out.pp_ss);
                                return false;
                            }
                            return true;
                        });
                        return false;
                    }
                    return true;
                });
            }
        }
        return true;
    });

    if (!got_state || !got_play)
        return false;

    if ((out.state_number == 7 || out.state_number == 14) && res_e > res_s)
    {
        scan_object(s, res_s, res_e, [&](size_t rk, size_t rl, size_t rv, size_t re) {
            if (KEY_EQ(s, rk, rl, "hits"))
                parse_hits_obj(s, rv, re, out);
            else if (KEY_EQ(s, rk, rl, "pp"))
                parse_pp_obj(s, rv, re, out);
            return true;
        });
    }

    out.connected = true;
    return true;
}

// Single-pass zero-allocation fallback parser for tosu/gosumemory /json (v1).
bool parse_tosu_v1_fast(const std::string &body, PpSnapshot &out)
{
    const char *s = body.c_str();
    const size_t end = body.size();
    bool got_menu = false;

    scan_object(s, 0, end, [&](size_t ks, size_t klen, size_t vs, size_t ve) {
        if (KEY_EQ(s, ks, klen, "menu"))
        {
            got_menu = true;
            scan_object(s, vs, ve, [&](size_t mk, size_t ml, size_t mv, size_t me) {
                double n = 0.0;
                if (KEY_EQ(s, mk, ml, "state") && parse_number_inline(s, mv, me, n))
                {
                    out.state_number = (int)n;
                }
                else if (KEY_EQ(s, mk, ml, "bm"))
                {
                    scan_object(s, mv, me, [&](size_t bk, size_t bl, size_t bv, size_t be) {
                        if (KEY_EQ(s, bk, bl, "time"))
                        {
                            scan_object(s, bv, be, [&](size_t tk, size_t tl, size_t tv, size_t te) {
                                double t = 0.0;
                                if (KEY_EQ(s, tk, tl, "current") && parse_number_inline(s, tv, te, t))
                                    out.time_current_ms = (int)t;
                                else if (KEY_EQ(s, tk, tl, "mp3") && parse_number_inline(s, tv, te, t))
                                    out.time_mp3_ms = (int)t;
                                return true;
                            });
                            return false;
                        }
                        return true;
                    });
                }
                else if (KEY_EQ(s, mk, ml, "pp"))
                {
                    scan_object(s, mv, me, [&](size_t pk, size_t pl, size_t pv, size_t pe) {
                        if (KEY_EQ(s, pk, pl, "100"))
                        {
                            parse_number_inline(s, pv, pe, out.pp_ss);
                            return false;
                        }
                        return true;
                    });
                }
                return true;
            });
        }
        else if (KEY_EQ(s, ks, klen, "gameplay"))
        {
            scan_object(s, vs, ve, [&](size_t gk, size_t gl, size_t gv, size_t ge) {
                if (KEY_EQ(s, gk, gl, "hits"))
                    parse_hits_obj(s, gv, ge, out);
                else if (KEY_EQ(s, gk, gl, "pp"))
                    parse_pp_obj(s, gv, ge, out);
                return true;
            });
        }
        return true;
    });

    if (!got_menu)
        return false;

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
                const size_t old_sz = out_body.size();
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
    // Keep background polling below osu!'s gameplay/render threads on low-power dual-core CPUs.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

    HINTERNET hSession = WinHttpOpen(L"FreedomPP/2.0", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession)
    {
        g_pp_running = false;
        return;
    }

    WinHttpSetTimeouts(hSession, 250, 350, 350, 450);
    HINTERNET hConnect = WinHttpConnect(hSession, L"127.0.0.1", 24050, 0);

    bool use_v1_fallback = false;
    std::string body;
    body.reserve(65536);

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
                    parsed_ok = parse_tosu_v2_fast(body, snap);
                else if (status == 404)
                    use_v1_fallback = true;
            }
            if (use_v1_fallback)
            {
                if (http_get_local(hConnect, L"/json", body, status))
                    parsed_ok = parse_tosu_v1_fast(body, snap);
                else if (status == 404)
                    use_v1_fallback = false;
            }
        }

        {
            std::lock_guard<std::mutex> lock(g_pp_mutex);
            g_pp_snapshot = snap;
        }

        // Adaptive low-CPU polling: 200 ms while playing (matches tosu POLL_RATE), 650 ms in menu, 2000 ms if offline.
        const int sleep_ms = !parsed_ok ? 2000 : (snap.state_number == 2 ? 200 : 650);
        for (int elapsed = 0; elapsed < sleep_ms && !g_pp_stop.load() && cfg_pp_counter_enabled; elapsed += 100)
            Sleep((sleep_ms - elapsed < 100) ? (DWORD)(sleep_ms - elapsed) : 100);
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

inline ImU32 scale_color(int r, int g, int b, float a, float master_alpha)
{
    const int ia = (int)std::clamp(a * master_alpha * 255.0f, 0.0f, 255.0f);
    return IM_COL32(r, g, b, ia);
}

inline void smooth_towards(float &cur, float target, float speed, float dt)
{
    if (std::fabs(target - cur) < 0.002f)
    {
        cur = target;
        return;
    }
    cur += (target - cur) * (1.0f - std::exp(-speed * dt));
}

struct PpTheme
{
    int bg[3];
    int track[3];
    int accent[3];
};

const PpTheme &get_pp_theme(int idx)
{
    static const PpTheme themes[4] = {
        // 0: Dartandr Purple (InGame2 by Dartandr signature look)
        { { 14, 14, 14 }, { 39, 39, 39 }, { 104, 52, 148 } },
        // 1: Sakura Pink
        { { 16, 15, 20 }, { 44, 38, 50 }, { 236, 98, 162 } },
        // 2: Cyan Ice
        { { 13, 18, 24 }, { 34, 48, 60 }, { 56, 189, 248 } },
        // 3: Emerald Mint
        { { 13, 20, 16 }, { 34, 52, 42 }, { 64, 198, 114 } },
    };
    return themes[std::clamp(idx, 0, 3)];
}
} // namespace

void get_pp_snapshot_copy(PpSnapshot &out)
{
    std::lock_guard<std::mutex> lock(g_pp_mutex);
    out = g_pp_snapshot;
}

void draw_pp_hud()
{
    if (!cfg_pp_counter_enabled)
        return;

    ensure_pp_worker_running();

    // Non-blocking snapshot read so osu!'s render thread never stalls waiting on the worker thread.
    static PpSnapshot cached_snap;
    {
        std::unique_lock<std::mutex> lock(g_pp_mutex, std::try_to_lock);
        if (lock.owns_lock())
            cached_snap = g_pp_snapshot;
    }
    const PpSnapshot &snap = cached_snap;

    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.001f, 0.05f);
    const bool menu_shown = pp_is_menu_open();
    const bool is_playing = snap.connected && (snap.state_number == 2);
    const bool show_preview = menu_shown && !is_playing;

    static float anim_pp = 0.0f;
    static float anim_fc = 0.0f;
    static float anim_progress = 0.0f;
    static float anim_vis = 0.0f;
    static float anim_fc_vis = 0.0f;

    const float target_vis = (menu_shown || is_playing) ? 1.0f : 0.0f;
    smooth_towards(anim_vis, target_vis, 12.0f, dt);

    if (anim_vis < 0.01f && !menu_shown)
        return;

    const double src_pp = is_playing ? snap.pp_current : (snap.pp_ss > 0.0 ? snap.pp_ss : 245.0);
    const double src_fc = is_playing ? snap.pp_fc : (snap.pp_ss > 0.0 ? snap.pp_ss * 1.12 : 284.0);
    const bool has_break = is_playing ? (snap.misses > 0 || snap.slider_breaks > 0) : show_preview;

    float target_progress = show_preview ? 0.50f : 0.0f;
    if (is_playing && snap.time_mp3_ms > 0)
        target_progress = std::clamp((float)snap.time_current_ms / (float)snap.time_mp3_ms, 0.0f, 1.0f);

    smooth_towards(anim_pp, (float)src_pp, 10.0f, dt);
    smooth_towards(anim_fc, (float)src_fc, 10.0f, dt);
    smooth_towards(anim_progress, target_progress, 10.0f, dt);
    smooth_towards(anim_fc_vis, has_break ? 1.0f : 0.0f, 9.0f, dt);

    static ImVec2 last_hud_pos(12.0f, 34.0f);
    static ImVec2 last_hud_size(335.0f, 90.0f);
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

    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    const float base_u = (disp.y > 100.0f) ? std::clamp(disp.y / 1080.0f, 0.56f, 1.05f) : 0.65f;
    cfg_pp_hud_scale = std::clamp(cfg_pp_hud_scale, 0.55f, 2.20f);
    cfg_pp_hud_opacity = std::clamp(cfg_pp_hud_opacity, 0.00f, 1.00f);
    const float s = base_u * cfg_pp_hud_scale;

    // Compact PP-only card (148 x 54 px) or full InGame2 by Dartandr card (335 x 72 px + ifFcpp headroom).
    const bool pp_only = cfg_pp_only;
    const float box_w = (pp_only ? 148.0f : 335.0f) * s;
    const float box_h = (pp_only ? 54.0f : 72.0f) * s;
    const float top_pad = (pp_only ? 2.0f : 18.0f) * s;
    const float right_pad = (pp_only ? 2.0f : 24.0f) * s;
    const float rounding = 10.0f * s;
    const float win_w = box_w + right_pad + 4.0f * s;
    const float win_h = box_h + top_pad + 4.0f * s;

    if (g_pp_reset_hud_pos)
    {
        cfg_pp_hud_x = -1.0f;
        cfg_pp_hud_y = -1.0f;
        g_pp_reset_hud_pos = false;
    }

    const float handle_sz = std::clamp(18.0f * base_u, 14.0f, 26.0f);

    // Alt + Left-Drag (move) or Alt + Bottom-Right Corner Drag (resize) directly in gameplay.
    if (!menu_shown && disp.x > 100.0f && disp.y > 100.0f)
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
                const float card_max_x = last_hud_pos.x + 2.0f * s + box_w;
                const float card_max_y = last_hud_pos.y + top_pad + box_h;
                const bool in_corner =
                    mp.x >= card_max_x - handle_sz && mp.x <= card_max_x + 6.0f &&
                    mp.y >= card_max_y - handle_sz && mp.y <= card_max_y + 6.0f;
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
                cfg_pp_hud_scale = std::clamp(alt_resize_start_scale * ratio, 0.55f, 2.20f);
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
            hud_x = std::max(10.0f, disp.x * 0.014f);
            hud_y = std::max(28.0f, disp.y * 0.056f);
        }
        hud_x = std::clamp(hud_x, 0.0f, std::max(0.0f, disp.x - win_w));
        hud_y = std::clamp(hud_y, 0.0f, std::max(0.0f, disp.y - win_h));
        ImGui::SetNextWindowPos(ImVec2(hud_x, hud_y), ImGuiCond_Always, ImVec2(0.0f, 0.0f));
    }

    // Lightweight cursor auto-fade during gameplay so the HUD never obstructs circles.
    float hover_alpha = 1.0f;
    if (!menu_shown && alt_drag_mode == 0 && has_hud_rect)
    {
        const ImVec2 mp = ImGui::GetIO().MousePos;
        if (mp.x >= 0.0f && mp.y >= 0.0f)
        {
            const float cx = std::clamp(mp.x, last_hud_pos.x, last_hud_pos.x + last_hud_size.x);
            const float cy = std::clamp(mp.y, last_hud_pos.y, last_hud_pos.y + last_hud_size.y);
            const float dx = mp.x - cx;
            const float dy = mp.y - cy;
            const float d2 = dx * dx + dy * dy;
            if (d2 < 8100.0f)
            {
                const float t = std::clamp((std::sqrt(d2) - 15.0f) / 75.0f, 0.0f, 1.0f);
                hover_alpha = 0.22f + 0.78f * t;
            }
        }
    }

    const float master_alpha = anim_vis * hover_alpha;
    const PpTheme &theme = get_pp_theme(cfg_pp_hud_theme);

    // Cache ImFont* lookups (recomputed only when scale changes).
    static float cached_font_s = -1.0f;
    static ImFont *f_pp = nullptr;
    static ImFont *f_pp_suf = nullptr;
    static ImFont *f_hit = nullptr;
    static ImFont *f_fc = nullptr;
    const float pp_px = std::clamp(30.0f * s, 15.0f, 64.0f);
    const float suf_px = std::clamp(22.0f * s, 12.0f, 46.0f);
    const float hit_px = std::clamp(20.0f * s, 11.0f, 44.0f);
    const float fc_px = std::clamp(17.5f * s, 10.5f, 38.0f);
    if (std::fabs(s - cached_font_s) > 0.005f || !f_pp)
    {
        cached_font_s = s;
        f_pp = pick_font_for_px(pp_px);
        f_pp_suf = pick_font_for_px(suf_px);
        f_hit = pick_font_for_px(hit_px);
        f_fc = pick_font_for_px(fc_px);
    }

    ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground;
    if (!menu_shown)
        flags |= ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoMove;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    if (ImGui::Begin("##freedom_pp_hud_v2", nullptr, flags))
    {
        const ImVec2 win_pos = ImGui::GetWindowPos();
        const ImVec2 box_min(win_pos.x + 2.0f * s, win_pos.y + top_pad);
        const ImVec2 box_max(box_min.x + box_w, box_min.y + box_h);
        last_hud_pos = win_pos;
        last_hud_size = ImVec2(win_w, win_h);
        has_hud_rect = true;

        bool drag_hovered = false;
        bool corner_hovered = false;
        if (menu_shown)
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
                    ImGui::SetTooltip("Tarik pojok ini untuk perbesar/perkecil PP HUD (%.2fx)", cfg_pp_hud_scale);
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
                    cfg_pp_hud_scale = std::clamp(menu_resize_start_scale * ratio, 0.55f, 2.20f);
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

        // Single-batch zero-clip-rect ImDrawList rendering (minimal GPU draw calls).
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const float bg_alpha = master_alpha * cfg_pp_hud_opacity;

        // 1. Matte dark card background (#0E0E0E, rounded 10px; skipped when Opacity == 0).
        if (bg_alpha > 0.004f)
        {
            dl->AddRectFilled(
                box_min, box_max,
                scale_color(theme.bg[0], theme.bg[1], theme.bg[2], 1.0f, bg_alpha),
                rounding);
        }

        const bool interacting = menu_shown || (alt_drag_mode != 0);
        if (interacting)
        {
            dl->AddRect(
                box_min, box_max,
                scale_color(theme.accent[0], theme.accent[1], theme.accent[2], (drag_hovered || alt_drag_mode != 0) ? 0.95f : 0.60f, master_alpha),
                rounding, 0, (drag_hovered || alt_drag_mode != 0) ? 1.5f : 1.0f);
        }

        const float left_x = box_min.x + 10.0f * s;
        const float left_w = 188.0f * s;
        const ImU32 white_col = scale_color(255, 255, 255, 0.98f, master_alpha);

        if (!pp_only)
        {
            // 2. Top-left progress bar (188 x 4 px at +10, +15).
            const float prog_y = box_min.y + 14.0f * s;
            const float prog_h = std::max(2.0f, 4.0f * s);
            const float prog_r = prog_h * 0.5f;
            dl->AddRectFilled(
                ImVec2(left_x, prog_y),
                ImVec2(left_x + left_w, prog_y + prog_h),
                scale_color(theme.track[0], theme.track[1], theme.track[2], 0.95f, master_alpha),
                prog_r);
            if (anim_progress > 0.004f)
            {
                const float fill_w = std::max(prog_h, left_w * anim_progress);
                dl->AddRectFilled(
                    ImVec2(left_x, prog_y),
                    ImVec2(left_x + std::min(left_w, fill_w), prog_y + prog_h),
                    scale_color(theme.accent[0], theme.accent[1], theme.accent[2], 1.0f, master_alpha),
                    prog_r);
            }

            // 3. Bottom-left 4 hit counters (100 / 50 / Miss / SB) with signature colored mini-pills.
            const int counts[4] = {
                is_playing ? snap.hit_100 : 3,
                is_playing ? snap.hit_50 : 0,
                is_playing ? snap.misses : 1,
                is_playing ? snap.slider_breaks : 0,
            };
            static const int pill_rgb[4][3] = {
                { 50, 152, 74 },  // 100 (green)
                { 56, 78, 172 },  // 50 (blue)
                { 176, 54, 54 },  // Miss (red)
                { 153, 153, 153 } // SB (gray)
            };
            const float col_w = left_w * 0.25f;
            const float pill_w = std::max(5.0f, 10.0f * s);
            const float pill_h = std::max(2.0f, 4.0f * s);
            const float pill_y = box_max.y - 10.0f * s - pill_h;

            for (int i = 0; i < 4; ++i)
            {
                char cbuf[16];
                stbsp_snprintf(cbuf, sizeof(cbuf), "%d", counts[i]);
                const ImVec2 tsz = f_hit->CalcTextSizeA(hit_px, FLT_MAX, 0.0f, cbuf);
                const float cx = left_x + col_w * ((float)i + 0.5f);
                dl->AddText(
                    f_hit, hit_px,
                    ImVec2(cx - tsz.x * 0.5f, pill_y - tsz.y - 2.0f * s),
                    white_col, cbuf);
                dl->AddRectFilled(
                    ImVec2(cx - pill_w * 0.5f, pill_y),
                    ImVec2(cx + pill_w * 0.5f, pill_y + pill_h),
                    scale_color(pill_rgb[i][0], pill_rgb[i][1], pill_rgb[i][2], 1.0f, master_alpha),
                    pill_h * 0.5f);
            }
        }

        // 4. Main PP counter (centered in PP Only mode, right-aligned in full InGame2 mode).
        static long long last_pp_key = -999999;
        static bool last_pp_dec = false;
        static char pp_num_buf[24] = "0";
        const long long cur_pp_key = cfg_pp_decimals
            ? (long long)std::llround(anim_pp * 10.0f)
            : (long long)std::llround(anim_pp);
        if (cur_pp_key != last_pp_key || cfg_pp_decimals != last_pp_dec)
        {
            last_pp_key = cur_pp_key;
            last_pp_dec = cfg_pp_decimals;
            if (cfg_pp_decimals)
                stbsp_snprintf(pp_num_buf, sizeof(pp_num_buf), "%.1f", (double)cur_pp_key * 0.1);
            else
                stbsp_snprintf(pp_num_buf, sizeof(pp_num_buf), "%lld", cur_pp_key);
        }

        float draw_pp_px = pp_px;
        float draw_suf_px = suf_px;
        ImVec2 num_sz = f_pp->CalcTextSizeA(draw_pp_px, FLT_MAX, 0.0f, pp_num_buf);
        ImVec2 suf_sz = f_pp_suf->CalcTextSizeA(draw_suf_px, FLT_MAX, 0.0f, "pp");
        const float max_pp_w = pp_only
            ? (box_w - 18.0f * s)
            : ((box_max.x - 10.0f * s) - (left_x + left_w + 8.0f * s));
        const float total_pp_w = num_sz.x + suf_sz.x;
        if (total_pp_w > max_pp_w && total_pp_w > 1.0f)
        {
            const float shrink = max_pp_w / total_pp_w;
            draw_pp_px *= shrink;
            draw_suf_px *= shrink;
            num_sz.x *= shrink;
            num_sz.y *= shrink;
            suf_sz.x *= shrink;
            suf_sz.y *= shrink;
        }

        const float pp_x = pp_only
            ? (box_min.x + (box_w - (num_sz.x + suf_sz.x)) * 0.5f)
            : ((box_max.x - 10.0f * s) - (num_sz.x + suf_sz.x));
        const float pp_y = box_min.y + (box_h - num_sz.y) * 0.5f;
        dl->AddText(f_pp, draw_pp_px, ImVec2(pp_x, pp_y), white_col, pp_num_buf);
        dl->AddText(
            f_pp_suf, draw_suf_px,
            ImVec2(pp_x + num_sz.x, pp_y + (num_sz.y - suf_sz.y) - 1.5f * s),
            scale_color(theme.accent[0], theme.accent[1], theme.accent[2], 1.0f, master_alpha),
            "pp");

        // 5. Floating top-right ifFcpp pill (only in full mode when miss/SB > 0, or in F11 preview).
        if (!pp_only && anim_fc_vis > 0.02f)
        {
            const float fc_alpha = master_alpha * anim_fc_vis;
            static long long last_fc_key = -999999;
            static char fc_num_buf[24] = "0";
            const long long cur_fc_key = (long long)std::llround(anim_fc);
            if (cur_fc_key != last_fc_key)
            {
                last_fc_key = cur_fc_key;
                stbsp_snprintf(fc_num_buf, sizeof(fc_num_buf), "%lld", cur_fc_key);
            }

            const ImVec2 fnum_sz = f_fc->CalcTextSizeA(fc_px, FLT_MAX, 0.0f, fc_num_buf);
            const ImVec2 fsuf_sz = f_fc->CalcTextSizeA(fc_px * 0.85f, FLT_MAX, 0.0f, "pp");
            const float fpad_x = 7.0f * s;
            const float fpad_y = 3.5f * s;
            const float fpill_w = fnum_sz.x + fsuf_sz.x + fpad_x * 2.0f;
            const float fpill_h = fnum_sz.y + fpad_y * 2.0f;
            const float fcx = box_max.x - 10.0f * s;
            float fmax_x = fcx + fpill_w * 0.5f;
            const float win_right_limit = win_pos.x + win_w - 2.0f * s;
            if (fmax_x > win_right_limit)
                fmax_x = win_right_limit;
            const ImVec2 fmin(fmax_x - fpill_w, win_pos.y + 2.0f * s);
            const ImVec2 fmax(fmax_x, fmin.y + fpill_h);

            dl->AddRectFilled(
                fmin, fmax,
                scale_color(theme.bg[0], theme.bg[1], theme.bg[2], 1.0f, fc_alpha * std::max(0.75f, cfg_pp_hud_opacity)),
                8.0f * s);
            dl->AddRect(
                fmin, fmax,
                scale_color(0, 0, 0, 0.55f, fc_alpha),
                8.0f * s, 0, 1.0f);
            dl->AddText(
                f_fc, fc_px,
                ImVec2(fmin.x + fpad_x, fmin.y + fpad_y),
                scale_color(255, 255, 255, 0.98f, fc_alpha),
                fc_num_buf);
            dl->AddText(
                f_fc, fc_px * 0.85f,
                ImVec2(fmin.x + fpad_x + fnum_sz.x, fmin.y + fpad_y + (fnum_sz.y - fsuf_sz.y) - 0.5f * s),
                scale_color(theme.accent[0], theme.accent[1], theme.accent[2], 1.0f, fc_alpha),
                "pp");
        }

        // 6. Bottom-right resize grip indicator while F11 menu is open or Alt-dragging.
        if (interacting)
        {
            const ImU32 grip_col = (corner_hovered || menu_drag_mode == 2 || alt_drag_mode == 2)
                ? IM_COL32(255, 255, 255, 245)
                : scale_color(theme.accent[0], theme.accent[1], theme.accent[2], 0.92f, master_alpha);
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
    char tip_buf[220];
    if (ImGui::Checkbox("Enable PP Counter##pp_enable", &cfg_pp_counter_enabled))
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    stbsp_snprintf(tip_buf, sizeof(tip_buf), "Tampilkan/sembunyikan PP Counter saat bermain (juga tampil sebagai pratinjau saat menu %s dibuka).", PP_MENU_KEY);
    draw_help_marker(tip_buf);
    if (cfg_pp_counter_enabled)
    {
        if (ImGui::Checkbox("PP Only (Angka PP Saja)##pp_only", &cfg_pp_only))
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        draw_help_marker("Hanya tampilkan angka PP saja (sembunyikan progress bar, hit 100/50/Miss/SB, dan pil If FC).\nAtur Opacity ke 0.00 jika ingin angka PP melayang tanpa kotak latar.");

        if (ImGui::Checkbox("Decimals##pp_decimals", &cfg_pp_decimals))
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        draw_help_marker("Tampilkan 1 angka desimal pada PP utama (mis. 245.4pp vs 245pp).");

        const float fs = ImGui::GetFontSize();
        const float reset_reserve = ImGui::CalcTextSize("Reset").x + fs * 4.0f;
        const char *theme_names[] = { "Dartandr Purple", "Sakura Pink", "Cyan Ice", "Emerald Mint" };
        ImGui::TextColored(ui_theme::text_secondary, "Theme");
        draw_help_marker("Pilih warna aksen progress bar & label 'pp' (default: Dartandr Purple).");
        ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x);
        if (ImGui::Combo("##pp_theme", &cfg_pp_hud_theme, theme_names, 4))
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        ImGui::PopItemWidth();

        ImGui::PushItemWidth(get_scaled_item_width(reset_reserve));
        ImGui::SliderFloat("##pp_scale", &cfg_pp_hud_scale, 0.55f, 2.20f, "Scale: %.2fx");
        if (ImGui::IsItemDeactivatedAfterEdit())
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        ImGui::PopItemWidth();
        ImGui::SameLine(0.0f, 4.0f);
        if (ImGui::Button("Reset##pp_reset_scale"))
        {
            cfg_pp_hud_scale = 1.00f;
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        }
        stbsp_snprintf(tip_buf, sizeof(tip_buf), "Perbesar/perkecil ukuran kartu PP Counter (0.55x - 2.20x). Bisa juga tarik langsung pojok kanan-bawah kartu saat %s atau tahan Alt.", PP_MENU_KEY);
        draw_help_marker(tip_buf);

        ImGui::PushItemWidth(get_scaled_item_width(reset_reserve));
        ImGui::SliderFloat("##pp_opacity", &cfg_pp_hud_opacity, 0.00f, 1.00f, "Opacity: %.2f");
        if (ImGui::IsItemDeactivatedAfterEdit())
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        ImGui::PopItemWidth();
        ImGui::SameLine(0.0f, 4.0f);
        if (ImGui::Button("Reset##pp_reset_pos"))
        {
            cfg_pp_hud_x = -1.0f;
            cfg_pp_hud_y = -1.0f;
            g_pp_reset_hud_pos = true;
            ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        }
        draw_help_marker("Transparansi latar kartu gelap (0.00 = tanpa latar/transparan penuh, 1.00 = pekat). Reset mengembalikan posisi ke kiri atas.");

        ImGui::PushStyleColor(ImGuiCol_Text, ui_theme::text_disabled);
        ImGui::TextWrapped("Geser/ubah ukuran: buka %s (atau tahan Alt saat bermain), lalu geser kartu / tarik pojok kanan-bawah.", PP_MENU_KEY);
        ImGui::PopStyleColor();

        PpSnapshot snap;
        get_pp_snapshot_copy(snap);
        if (snap.connected)
        {
            ImGui::TextColored(ui_theme::ok, "tosu: Connected (127.0.0.1:24050)");
            ImGui::PushStyleColor(ImGuiCol_Text, ui_theme::text_secondary);
            ImGui::TextWrapped("Live: %.1f pp | If FC: %.0f pp | Hits: %d / %d / %d / SB %d",
                snap.pp_current, snap.pp_fc, snap.hit_100, snap.hit_50, snap.misses, snap.slider_breaks);
            ImGui::PopStyleColor();
        }
        else
        {
            ImGui::TextColored(ui_theme::text_disabled, "tosu: Menunggu koneksi di 127.0.0.1:24050");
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

#include "lazer/features/replay_recorder.h"
#include "features/replay_motion.h"
#include "freedom.h"
#include "lazer/sharp.h"
#include "lazer/struct_offsets.h"
#include "ui/config.h"
#include "ui/ui.h"
#include "ui/debug_log.h"
#include "imgui.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#define INT32_BYTEA(i) \
    (uint8_t)(((uint32_t)(i) & 0x000000FFu)), \
    (uint8_t)(((uint32_t)(i) & 0x0000FF00u) >> 8), \
    (uint8_t)(((uint32_t)(i) & 0x00FF0000u) >> 16), \
    (uint8_t)(((uint32_t)(i) & 0xFF000000u) >> 24)

#define INT64_BYTEA(i) \
    (uint8_t)(((i) & 0x00000000000000FFULL)), \
    (uint8_t)(((i) & 0x000000000000FF00ULL) >> 8), \
    (uint8_t)(((i) & 0x0000000000FF0000ULL) >> 16), \
    (uint8_t)(((i) & 0x00000000FF000000ULL) >> 24), \
    (uint8_t)(((i) & 0x000000FF00000000ULL) >> 32), \
    (uint8_t)(((i) & 0x0000FF0000000000ULL) >> 40), \
    (uint8_t)(((i) & 0x00FF000000000000ULL) >> 48), \
    (uint8_t)(((i) & 0xFF00000000000000ULL) >> 56)

volatile bool g_lazer_in_replay_player = false;
static volatile int g_lazer_replay_session_seq = 0;
static volatile int g_lazer_replay_rec_seq = 0;
static volatile double g_lazer_replay_rec_time_ms = 0.0;
alignas(16) static float g_lazer_replay_rec_vec2[2] = { 0.0f, 0.0f };

static volatile uintptr_t g_lazer_replay_user_str = 0;
static volatile uintptr_t g_lazer_replay_title_str = 0;
static volatile uintptr_t g_lazer_replay_artist_str = 0;
static volatile uintptr_t g_lazer_replay_diff_str = 0;
static constexpr size_t MAX_LAZER_MOD_SLOTS = 8;
static volatile uintptr_t g_lazer_replay_mod_strs[MAX_LAZER_MOD_SLOTS] = {0};

struct IlChainStep
{
    uint8_t op;
    uint32_t tok;
};

static void append_ptr_clear(std::vector<uint8_t> &out, volatile uintptr_t *dst)
{
    uint8_t buf[] = { 0x21, INT64_BYTEA((uintptr_t)dst), 0xE0, 0x16, 0xD3, 0xDF };
    out.insert(out.end(), buf, buf + sizeof(buf));
}

static void append_null_safe_string_getter(std::vector<uint8_t> &out, volatile uintptr_t *dst,
                                          const IlChainStep *steps, size_t step_cnt)
{
    append_ptr_clear(out, dst);
    if (step_cnt == 0)
        return;

    uint8_t push_addr[] = { 0x21, INT64_BYTEA((uintptr_t)dst), 0xE0, 0x02 };
    out.insert(out.end(), push_addr, push_addr + sizeof(push_addr));

    std::vector<size_t> br_patch_offsets;
    for (size_t i = 0; i < step_cnt; ++i)
    {
        if (!steps[i].tok)
            return;
        uint8_t instr[5] = { steps[i].op, INT32_BYTEA(steps[i].tok) };
        out.insert(out.end(), instr, instr + 5);
        if (i + 1 < step_cnt)
        {
            out.push_back(0x25); // dup
            br_patch_offsets.push_back(out.size());
            out.push_back(0x2C); // brfalse.s
            out.push_back(0x00);
        }
    }
    out.push_back(0xDF); // stind.i
    out.push_back(0x2B); // br.s +2
    out.push_back(0x02);
    size_t pop2_off = out.size();
    out.push_back(0x26); // pop
    out.push_back(0x26); // pop

    for (size_t br_off : br_patch_offsets)
    {
        int rel = (int)pop2_off - (int)(br_off + 2);
        out[br_off + 1] = (uint8_t)(int8_t)rel;
    }
}

static void append_mod_acronym_getter(std::vector<uint8_t> &out, volatile uintptr_t *dst,
                                      uint32_t tok_get_score, uint32_t fld_score_info,
                                      uint32_t tok_get_mods, uint32_t tok_get_acronym, uint8_t idx)
{
    append_ptr_clear(out, dst);
    if (!tok_get_score || !fld_score_info || !tok_get_mods || !tok_get_acronym)
        return;

    uint8_t push_addr[] = { 0x21, INT64_BYTEA((uintptr_t)dst), 0xE0, 0x02 };
    out.insert(out.end(), push_addr, push_addr + sizeof(push_addr));

    std::vector<size_t> br_patch_offsets;
    auto emit_op_tok = [&](uint8_t op, uint32_t tok) {
        uint8_t instr[5] = { op, INT32_BYTEA(tok) };
        out.insert(out.end(), instr, instr + 5);
    };
    auto emit_null_guard = [&]() {
        out.push_back(0x25); // dup
        br_patch_offsets.push_back(out.size());
        out.push_back(0x2C); // brfalse.s
        out.push_back(0x00);
    };

    emit_op_tok(0x28, tok_get_score);
    emit_null_guard();
    emit_op_tok(0x7B, fld_score_info);
    emit_null_guard();
    emit_op_tok(0x6F, tok_get_mods);
    emit_null_guard();

    // Bounds check: if (mods.Length <= idx) goto pop2 (keeping [&dst, mods] on stack)
    out.push_back(0x25); // dup
    out.push_back(0x8E); // ldlen
    out.push_back(0x69); // conv.i4
    out.push_back(0x1F); // ldc.i4.s
    out.push_back(idx);
    br_patch_offsets.push_back(out.size());
    out.push_back(0x31); // ble.s
    out.push_back(0x00);

    out.push_back(0x1F); // ldc.i4.s
    out.push_back(idx);
    out.push_back(0x9A); // ldelem.ref
    emit_null_guard();
    emit_op_tok(0x6F, tok_get_acronym);

    out.push_back(0xDF); // stind.i
    out.push_back(0x2B); // br.s +2
    out.push_back(0x02);
    size_t pop2_off = out.size();
    out.push_back(0x26); // pop
    out.push_back(0x26); // pop

    for (size_t br_off : br_patch_offsets)
    {
        int rel = (int)pop2_off - (int)(br_off + 2);
        out[br_off + 1] = (uint8_t)(int8_t)rel;
    }
}

static bool read_managed_u8(uintptr_t str_obj, char *out, size_t out_sz)
{
    if (!out || out_sz == 0)
        return false;
    out[0] = '\0';
    if (!str_obj || str_obj < 0x10000ULL)
        return false;

    MEMORY_BASIC_INFORMATION mbi = {};
    if (VirtualQuery((LPCVOID)str_obj, &mbi, sizeof(mbi)) == 0 || mbi.State != MEM_COMMIT)
        return false;
    constexpr DWORD readable_mask = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                                    PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if ((mbi.Protect & readable_mask) == 0 || (mbi.Protect & PAGE_GUARD))
        return false;

    uintptr_t region_end = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
    if (str_obj + SYSTEM_STRING_FIRST_CHAR_OFFSET > region_end)
        return false;

    int32_t len = *(const int32_t *)(str_obj + SYSTEM_STRING_LENGTH_OFFSET);
    if (len <= 0 || len > 240)
        return false;
    if (str_obj + SYSTEM_STRING_FIRST_CHAR_OFFSET + (size_t)len * sizeof(wchar_t) > region_end)
        return false;

    const wchar_t *wstr = (const wchar_t *)(str_obj + SYSTEM_STRING_FIRST_CHAR_OFFSET);
    int n = WideCharToMultiByte(CP_UTF8, 0, wstr, len, out, (int)out_sz - 1, 0, 0);
    if (n <= 0)
        return false;
    out[n] = '\0';
    return true;
}

static bool prepend_flag_and_original(uintptr_t base, uint32_t tok, const uint8_t *prefix, uint32_t prefix_len,
                                      uint16_t min_stack, const char *name)
{
    ManagedMethodInfo mi;
    if (!tok || !read_managed_method(base, tok, &mi) || mi.has_eh || !mi.code || mi.code_size == 0 || mi.code_size > 1024)
    {
        FR_ERROR("replay_rec: %s metadata/IL invalid", name);
        return false;
    }

    const uint32_t new_code_size = prefix_len + mi.code_size;
    const uint16_t new_max_stack = (std::max)(mi.max_stack, min_stack);
    std::vector<uint8_t> body;
    body.reserve(12 + new_code_size);
    uint8_t hdr[12] = {
        0x13, 0x30,
        (uint8_t)(new_max_stack & 0xFFu), (uint8_t)((new_max_stack >> 8) & 0xFFu),
        INT32_BYTEA(new_code_size),
        INT32_BYTEA(mi.local_sig)
    };
    body.insert(body.end(), hdr, hdr + 12);
    body.insert(body.end(), prefix, prefix + prefix_len);
    body.insert(body.end(), mi.code, mi.code + mi.code_size);
    return patch_managed_method(base, tok, body.data(), body.size(), name);
}

static bool patch_collect_replay_inputs(uintptr_t ruleset_base)
{
    uint32_t tok_collect = find_method_token(ruleset_base, "osu.Game.Rulesets.Osu.Replays", "OsuFramedReplayInputHandler", "CollectReplayInputs", 1);
    uint32_t tok_vec2 = find_type_token(ruleset_base, "osuTK", "Vector2");
    ManagedMethodInfo mi;
    if (!tok_collect || !tok_vec2 || !read_managed_method(ruleset_base, tok_collect, &mi) ||
        mi.has_eh || !mi.code || mi.code_size < 70 || mi.code_size > 512)
    {
        FR_ERROR("replay_rec: CollectReplayInputs metadata/IL invalid");
        return false;
    }

    if (mi.code[0] != 0x02 || mi.code[1] != 0x28)
    {
        FR_ERROR("replay_rec: unexpected CollectReplayInputs prologue");
        return false;
    }
    const uint8_t *cur_time_tok = mi.code + 2;

    uint32_t split_off = 0;
    for (uint32_t i = 20; i + 7 <= mi.code_size; ++i)
    {
        if (mi.code[i] == 0x16 && mi.code[i + 1] == 0x28 && mi.code[i + 6] == 0x0A)
        {
            split_off = i + 7;
            break;
        }
    }
    if (split_off == 0 || split_off >= mi.code_size)
    {
        FR_ERROR("replay_rec: CollectReplayInputs stloc.0 anchor not found");
        return false;
    }

    uint8_t probe[63] = {
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_replay_rec_seq), 0xE0, 0x25, 0x4A, 0x17, 0x58, 0x54,
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_replay_rec_time_ms), 0xE0,
        0x02, 0x28, cur_time_tok[0], cur_time_tok[1], cur_time_tok[2], cur_time_tok[3],
        0x57,
        0x21, INT64_BYTEA((uintptr_t)g_lazer_replay_rec_vec2), 0xE0,
        0x06,
        0x81, INT32_BYTEA(tok_vec2),
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_replay_rec_seq), 0xE0, 0x25, 0x4A, 0x17, 0x58, 0x54
    };

    const uint32_t new_code_size = mi.code_size + (uint32_t)sizeof(probe);
    const uint16_t new_max_stack = (std::max)(mi.max_stack, (uint16_t)4);
    std::vector<uint8_t> body;
    body.reserve(12 + new_code_size);
    uint8_t hdr[12] = {
        0x13, 0x30,
        (uint8_t)(new_max_stack & 0xFFu), (uint8_t)((new_max_stack >> 8) & 0xFFu),
        INT32_BYTEA(new_code_size),
        INT32_BYTEA(mi.local_sig)
    };
    body.insert(body.end(), hdr, hdr + 12);
    body.insert(body.end(), mi.code, mi.code + split_off);
    body.insert(body.end(), probe, probe + sizeof(probe));
    body.insert(body.end(), mi.code + split_off, mi.code + mi.code_size);

    return patch_managed_method(ruleset_base, tok_collect, body.data(), body.size(), "replay_rec_collect");
}

void init_replay_recorder_lazer(uintptr_t game_base, uintptr_t ruleset_base)
{
    g_replay_motion.init();

    if (ruleset_base && !patch_collect_replay_inputs(ruleset_base))
        FR_ERROR("replay_rec: CollectReplayInputs patch failed (non-fatal)");

    if (game_base)
    {
        uint32_t tok_prepare = find_method_token(game_base, "osu.Game.Screens.Play", "ReplayPlayer", "PrepareReplay", 0);
        uint32_t tok_get_score = find_method_token(game_base, "osu.Game.Screens.Play", "Player", "get_Score", 0);
        uint32_t fld_score_info = find_field_token(game_base, "osu.Game.Scoring", "Score", "ScoreInfo");
        uint32_t tok_get_user = find_method_token(game_base, "osu.Game.Scoring", "ScoreInfo", "get_User", 0);
        uint32_t tok_get_uname = find_method_token(game_base, "osu.Game.Users", "IUser", "get_Username", 0);
        uint32_t tok_get_binfo = find_method_token(game_base, "osu.Game.Scoring", "ScoreInfo", "get_BeatmapInfo", 0);
        uint32_t tok_get_diff = find_method_token(game_base, "osu.Game.Beatmaps", "BeatmapInfo", "get_DifficultyName", 0);
        uint32_t tok_get_meta = find_method_token(game_base, "osu.Game.Beatmaps", "BeatmapInfo", "get_Metadata", 0);
        uint32_t tok_get_title = find_method_token(game_base, "osu.Game.Beatmaps", "BeatmapMetadata", "get_Title", 0);
        uint32_t tok_get_artist = find_method_token(game_base, "osu.Game.Beatmaps", "BeatmapMetadata", "get_Artist", 0);
        uint32_t tok_get_mods = find_method_token(game_base, "osu.Game.Scoring", "ScoreInfo", "get_Mods", 0);
        uint32_t tok_imod_acr = find_method_token(game_base, "osu.Game.Rulesets.Mods", "IMod", "get_Acronym", 0);

        std::vector<uint8_t> prep_prefix;
        if (tok_get_score && fld_score_info && tok_get_user && tok_get_uname)
        {
            const IlChainStep user_chain[] = {
                {0x28, tok_get_score}, {0x7B, fld_score_info}, {0x6F, tok_get_user}, {0x6F, tok_get_uname}
            };
            append_null_safe_string_getter(prep_prefix, &g_lazer_replay_user_str, user_chain, 4);
        }
        if (tok_get_score && fld_score_info && tok_get_binfo && tok_get_diff && tok_get_meta && tok_get_title && tok_get_artist)
        {
            const IlChainStep diff_chain[] = {
                {0x28, tok_get_score}, {0x7B, fld_score_info}, {0x6F, tok_get_binfo}, {0x6F, tok_get_diff}
            };
            const IlChainStep title_chain[] = {
                {0x28, tok_get_score}, {0x7B, fld_score_info}, {0x6F, tok_get_binfo}, {0x6F, tok_get_meta}, {0x6F, tok_get_title}
            };
            const IlChainStep artist_chain[] = {
                {0x28, tok_get_score}, {0x7B, fld_score_info}, {0x6F, tok_get_binfo}, {0x6F, tok_get_meta}, {0x6F, tok_get_artist}
            };
            append_null_safe_string_getter(prep_prefix, &g_lazer_replay_diff_str, diff_chain, 4);
            append_null_safe_string_getter(prep_prefix, &g_lazer_replay_title_str, title_chain, 5);
            append_null_safe_string_getter(prep_prefix, &g_lazer_replay_artist_str, artist_chain, 5);
        }
        if (tok_get_score && fld_score_info && tok_get_mods && tok_imod_acr)
        {
            for (size_t i = 0; i < MAX_LAZER_MOD_SLOTS; ++i)
                append_mod_acronym_getter(prep_prefix, &g_lazer_replay_mod_strs[i],
                                          tok_get_score, fld_score_info, tok_get_mods, tok_imod_acr, (uint8_t)i);
        }
        uint8_t flags_tail[27] = {
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_in_replay_player), 0xE0, 0x17, 0x52,
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_replay_session_seq), 0xE0, 0x25, 0x4A, 0x17, 0x58, 0x54
        };
        prep_prefix.insert(prep_prefix.end(), flags_tail, flags_tail + sizeof(flags_tail));

        if (!prepend_flag_and_original(game_base, tok_prepare, prep_prefix.data(), (uint32_t)prep_prefix.size(), 4, "replay_rec_prepare"))
            FR_ERROR("replay_rec: ReplayPlayer.PrepareReplay patch failed (non-fatal)");

        uint32_t tok_exit = find_method_token(game_base, "osu.Game.Screens.Play", "ReplayPlayer", "OnExiting", 1);
        uint8_t exit_prefix[12] = {
            0x21, INT64_BYTEA((uintptr_t)&g_lazer_in_replay_player), 0xE0, 0x16, 0x52
        };
        if (!prepend_flag_and_original(game_base, tok_exit, exit_prefix, sizeof(exit_prefix), 3, "replay_rec_exit"))
            FR_ERROR("replay_rec: ReplayPlayer.OnExiting patch failed (non-fatal)");
    }
}

static void get_replay_beatmap_and_player(bool read_score_strings, char *out_beatmap, size_t b_sz,
                                          char *out_player, size_t p_sz, char *out_mods, size_t m_sz,
                                          const char *fallback_player)
{
    char artist[96] = {0};
    char title[112] = {0};
    char diff[96] = {0};
    char user[64] = {0};
    char mods_buf[48] = {0};
    size_t mods_len = 0;

    if (read_score_strings)
    {
        read_managed_u8(g_lazer_replay_artist_str, artist, sizeof(artist));
        read_managed_u8(g_lazer_replay_title_str, title, sizeof(title));
        read_managed_u8(g_lazer_replay_diff_str, diff, sizeof(diff));
        read_managed_u8(g_lazer_replay_user_str, user, sizeof(user));
        g_lazer_replay_artist_str = 0;
        g_lazer_replay_title_str = 0;
        g_lazer_replay_diff_str = 0;
        g_lazer_replay_user_str = 0;

        for (size_t i = 0; i < MAX_LAZER_MOD_SLOTS; ++i)
        {
            char acr[16] = {0};
            if (read_managed_u8(g_lazer_replay_mod_strs[i], acr, sizeof(acr)) && acr[0] != '\0')
            {
                for (size_t k = 0; acr[k] != '\0' && mods_len + 1 < sizeof(mods_buf); ++k)
                {
                    unsigned char c = (unsigned char)acr[k];
                    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
                        mods_buf[mods_len++] = (char)c;
                }
            }
            g_lazer_replay_mod_strs[i] = 0;
        }
        mods_buf[mods_len] = '\0';
    }

    snprintf(out_player, p_sz, "%s", user[0] ? user : (fallback_player ? fallback_player : "Player"));
    snprintf(out_mods, m_sz, "%s", mods_buf[0] ? mods_buf : (read_score_strings ? "NoMod" : "AT"));

    if (title[0] != '\0')
    {
        if (artist[0] != '\0' && diff[0] != '\0')
            snprintf(out_beatmap, b_sz, "%s - %s [%s]", artist, title, diff);
        else if (diff[0] != '\0')
            snprintf(out_beatmap, b_sz, "%s [%s]", title, diff);
        else if (artist[0] != '\0')
            snprintf(out_beatmap, b_sz, "%s - %s", artist, title);
        else
            snprintf(out_beatmap, b_sz, "%s", title);
        return;
    }

    if (strncmp(song_name_u8, "Freedom ", 8) != 0 && song_name_u8[0] != '\0')
    {
        snprintf(out_beatmap, b_sz, "%s", song_name_u8);
        return;
    }
    if (g_hwnd)
    {
        wchar_t wtitle[256] = {0};
        int wlen = GetWindowTextW(g_hwnd, wtitle, 255);
        if (wlen > 0)
        {
            char win_u8[256] = {0};
            WideCharToMultiByte(CP_UTF8, 0, wtitle, wlen, win_u8, sizeof(win_u8) - 1, 0, 0);
            const char *p = win_u8;
            if (strncmp(p, "osu!lazer - ", 12) == 0) p += 12;
            else if (strncmp(p, "osu! - ", 7) == 0) p += 7;
            if (p[0] != '\0' && strcmp(p, "osu!") != 0 && strcmp(p, "osu!lazer") != 0)
            {
                snprintf(out_beatmap, b_sz, "%s", p);
                return;
            }
        }
    }
    snprintf(out_beatmap, b_sz, "%s", song_name_u8[0] ? song_name_u8 : "Unknown Beatmap");
}

void update_replay_recorder_lazer()
{
    static int last_rec_seq = 0;
    static int last_session_seq = 0;
    static bool was_in_replay = false;
    static double last_sample_wall_time = -100.0;

    if (!cfg_replay_auto_record)
    {
        if (g_replay_motion.is_recording())
            g_replay_motion.end_session(false, false);
        was_in_replay = false;
        return;
    }

    int s1 = g_lazer_replay_rec_seq;
    double rec_t = 0.0;
    float rec_x = 0.0f, rec_y = 0.0f;
    bool got_new_sample = false;
    if ((s1 & 1) == 0 && s1 != last_rec_seq)
    {
        rec_t = g_lazer_replay_rec_time_ms;
        rec_x = g_lazer_replay_rec_vec2[0];
        rec_y = g_lazer_replay_rec_vec2[1];
        if (g_lazer_replay_rec_seq == s1)
        {
            last_rec_seq = s1;
            got_new_sample = true;
        }
    }

    const bool in_rp = g_lazer_in_replay_player;
    const int cur_sess = g_lazer_replay_session_seq;
    const double wall_now = ImGui::GetTime();

    if (in_rp && (!was_in_replay || cur_sess != last_session_seq))
    {
        if (g_replay_motion.is_recording())
            g_replay_motion.end_session(true, cfg_replay_record_csv);
        char bmap[192] = {0}, player[64] = {0}, mods[48] = {0};
        get_replay_beatmap_and_player(true, bmap, sizeof(bmap), player, sizeof(player), mods, sizeof(mods), "osu!lazer Replay");
        g_replay_motion.begin_session(bmap, player, mods);
        last_session_seq = cur_sess;
        was_in_replay = true;
    }
    else if (!in_rp && was_in_replay)
    {
        g_replay_motion.end_session(true, cfg_replay_record_csv);
        was_in_replay = false;
    }

    if (got_new_sample)
    {
        last_sample_wall_time = wall_now;
        if (!in_rp && cfg_replay_record_autoplay && !g_replay_motion.is_recording())
        {
            char bmap[192] = {0}, player[64] = {0}, mods[48] = {0};
            get_replay_beatmap_and_player(false, bmap, sizeof(bmap), player, sizeof(player), mods, sizeof(mods), "Autoplay");
            g_replay_motion.begin_session(bmap, player, mods);
        }

        if (g_replay_motion.is_recording() && (in_rp || cfg_replay_record_autoplay))
            g_replay_motion.on_sample(rec_t, rec_x, rec_y, 0, cfg_replay_rec_min_dist_pf);
    }
    else if (!in_rp && g_replay_motion.is_recording() && (wall_now - last_sample_wall_time) > 1.8)
    {
        g_replay_motion.end_session(true, cfg_replay_record_csv);
    }
}

void shutdown_replay_recorder_lazer()
{
    if (g_replay_motion.is_recording())
        g_replay_motion.end_session(true, cfg_replay_record_csv);
    g_replay_motion.shutdown();
}

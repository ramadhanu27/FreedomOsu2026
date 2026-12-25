#include "lazer/features/difficulty.h"

#include <algorithm>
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

DifficultySetting ar_setting = {
    true,       // enabled
    10.0f,      // value
    "AR",       // label
    "AR: %.1f", // fmt
};

DifficultySetting cs_setting = {
    false,      // enabled
    4.0f,       // value
    "CS",       // label
    "CS: %.1f", // fmt
};

DifficultySetting od_setting = {
    false,      // enabled
    8.0f,       // value
    "OD",       // label
    "OD: %.1f", // fmt
};

DifficultySetting dr_setting = {
    false,      // enabled
    8.0f,       // value
    "DR",       // label
    "DR: %.1f", // fmt
};

static void append_setting_il(std::vector<uint8_t> &out, const DifficultySetting &s, uint32_t tok_get_diff, uint32_t tok_setter)
{
    uint8_t chunk[35] = {
        0x21, INT64_BYTEA((uintptr_t)&s.enabled), 0xE0, 0x47, 0x2C, 0x16,
        0x08, 0x6F, INT32_BYTEA(tok_get_diff),
        0x21, INT64_BYTEA((uintptr_t)&s.value), 0xE0, 0x4E,
        0x6F, INT32_BYTEA(tok_setter)
    };
    out.insert(out.end(), chunk, chunk + sizeof(chunk));
}

bool init_difficulty(uintptr_t base)
{
    if (!base)
        return false;

    uint32_t tok_get_playable = find_method_token(base, "osu.Game.Beatmaps", "WorkingBeatmap", "GetPlayableBeatmap", 3);
    uint32_t tok_get_diff = find_method_token(base, "osu.Game.Beatmaps", "IBeatmap", "get_Difficulty", 0);
    uint32_t tok_set_ar = find_method_token(base, "osu.Game.Beatmaps", "BeatmapDifficulty", "set_ApproachRate", 1);
    uint32_t tok_set_cs = find_method_token(base, "osu.Game.Beatmaps", "BeatmapDifficulty", "set_CircleSize", 1);
    uint32_t tok_set_od = find_method_token(base, "osu.Game.Beatmaps", "BeatmapDifficulty", "set_OverallDifficulty", 1);
    uint32_t tok_set_dr = find_method_token(base, "osu.Game.Beatmaps", "BeatmapDifficulty", "set_DrainRate", 1);

    if (!tok_get_playable || !tok_get_diff || !tok_set_ar || !tok_set_cs || !tok_set_od || !tok_set_dr)
    {
        FR_ERROR("difficulty: failed to resolve metadata tokens");
        return false;
    }

    ManagedMethodInfo mi;
    if (!read_managed_method(base, tok_get_playable, &mi) || !mi.is_fat || !mi.has_eh || !mi.eh_data || mi.eh_size < 4 || mi.code_size < 400)
    {
        FR_ERROR("difficulty: unexpected GetPlayableBeatmap body (len=%u)", mi.code_size);
        return false;
    }

    // Locate the first `ldloc.2; callvirt IBeatmap.get_Difficulty()` inside the mod application block,
    // then advance to the end of its enclosing `finally` (endfinally = 0xDC).
    uint8_t needle[6] = { 0x08, 0x6F, INT32_BYTEA(tok_get_diff) };
    uint32_t anchor = 0;
    bool found_anchor = false;
    for (uint32_t i = 0; i + sizeof(needle) <= mi.code_size; ++i)
    {
        if (memcmp(mi.code + i, needle, sizeof(needle)) == 0)
        {
            anchor = i + sizeof(needle);
            found_anchor = true;
            break;
        }
    }
    if (!found_anchor)
    {
        FR_ERROR("difficulty: get_Difficulty call site not found");
        return false;
    }

    uint32_t inject_off = 0;
    for (uint32_t i = anchor; i < mi.code_size; ++i)
    {
        if (mi.code[i] == 0xDC) // endfinally
        {
            inject_off = i + 1;
            break;
        }
    }
    if (inject_off == 0 || inject_off >= mi.code_size)
    {
        FR_ERROR("difficulty: endfinally injection anchor not found");
        return false;
    }

    const uint32_t inject_len = 140u; // 4 * 35 bytes
    std::vector<uint8_t> eh_copy(mi.eh_data, mi.eh_data + mi.eh_size);
    bool fat_eh = (eh_copy[0] & 0x40u) != 0;
    size_t clause_sz = fat_eh ? 24u : 12u;
    size_t clause_cnt = (eh_copy.size() >= 4) ? (eh_copy.size() - 4) / clause_sz : 0;

    for (size_t c = 0; c < clause_cnt; ++c)
    {
        uint8_t *cl = eh_copy.data() + 4 + c * clause_sz;
        if (fat_eh)
        {
            uint32_t try_off = *(uint32_t *)(cl + 4);
            uint32_t h_off = *(uint32_t *)(cl + 12);
            uint32_t h_len = *(uint32_t *)(cl + 16);
            if (try_off < inject_off && ((uint32_t)h_off + (uint32_t)h_len) > inject_off)
            {
                FR_ERROR("difficulty: EH clause spans injection point");
                return false;
            }
            if (try_off >= inject_off)
                *(uint32_t *)(cl + 4) = try_off + inject_len;
            if (h_off >= inject_off)
                *(uint32_t *)(cl + 12) = h_off + inject_len;
        }
        else
        {
            uint16_t try_off = *(uint16_t *)(cl + 2);
            uint16_t h_off = *(uint16_t *)(cl + 5);
            uint8_t h_len = cl[7];
            if (try_off < inject_off && ((uint32_t)h_off + (uint32_t)h_len) > inject_off)
            {
                FR_ERROR("difficulty: EH clause spans injection point");
                return false;
            }
            if (try_off >= inject_off)
                *(uint16_t *)(cl + 2) = (uint16_t)(try_off + inject_len);
            if (h_off >= inject_off)
                *(uint16_t *)(cl + 5) = (uint16_t)(h_off + inject_len);
        }
    }

    uint32_t new_code_size = mi.code_size + inject_len;
    uint16_t new_max_stack = (std::max)(mi.max_stack, (uint16_t)4);

    std::vector<uint8_t> body;
    body.reserve(12 + new_code_size + 4 + eh_copy.size());

    // 12-byte Fat header
    uint16_t hdr_flags = (uint16_t)((mi.flags & 0x0FFFu) | (3u << 12));
    body.push_back((uint8_t)(hdr_flags & 0xFFu));
    body.push_back((uint8_t)((hdr_flags >> 8) & 0xFFu));
    body.push_back((uint8_t)(new_max_stack & 0xFFu));
    body.push_back((uint8_t)((new_max_stack >> 8) & 0xFFu));
    uint8_t cs_bytes[4] = { INT32_BYTEA(new_code_size) };
    body.insert(body.end(), cs_bytes, cs_bytes + 4);
    uint8_t ls_bytes[4] = { INT32_BYTEA(mi.local_sig) };
    body.insert(body.end(), ls_bytes, ls_bytes + 4);

    body.insert(body.end(), mi.code, mi.code + inject_off);
    append_setting_il(body, ar_setting, tok_get_diff, tok_set_ar);
    append_setting_il(body, cs_setting, tok_get_diff, tok_set_cs);
    append_setting_il(body, od_setting, tok_get_diff, tok_set_od);
    append_setting_il(body, dr_setting, tok_get_diff, tok_set_dr);
    body.insert(body.end(), mi.code + inject_off, mi.code + mi.code_size);

    uint32_t pad = (4u - (new_code_size & 3u)) & 3u;
    for (uint32_t p = 0; p < pad; ++p)
        body.push_back(0x00);

    body.insert(body.end(), eh_copy.begin(), eh_copy.end());
    return patch_managed_method(base, tok_get_playable, body.data(), body.size(), "difficulty");
}

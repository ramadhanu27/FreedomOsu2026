#include "lazer/scan.h"
#include "lazer/features/bypass_auth.h"
#include "lazer/features/verify_bypass.h"
#include "lazer/features/replay_recorder.h"

#define PATTERN_SCAN(out, signature, start) if (!out) out = pattern::find<signature>({ start, signature.size() })

struct CodeStart
{
    const char *name;
    uintptr_t *ptr;
};

CodeStart all_code_starts[] = {
    { .name = "OnBeatmapChanged", .ptr = &on_beatmap_changed_ptr },
};

inline bool all_code_starts_found()
{
    for (const auto &code_start : all_code_starts)
        if (!*code_start.ptr)
            return false;
    return true;
}

static bool patch_rva_boundcheck()
{
    uintptr_t coreclr_dll_base = GetModuleBaseAddress(L"coreclr.dll");
    if (!coreclr_dll_base)
    {
        FR_ERROR("GetModuleBaseAddress coreclr.dll");
        return false;
    }
    _MEMORY_BASIC_INFORMATION mbi;
    constexpr auto test_rdi { pattern::build<"F6 46 14 01"> };
    for (uint8_t *p = (uint8_t *)(coreclr_dll_base + 0x1000); VirtualQuery(p, &mbi, sizeof(mbi)) && p < (uint8_t *)(coreclr_dll_base + 0x400000); p += mbi.RegionSize)
    {
        if (mbi.State != MEM_COMMIT || mbi.Protect != PAGE_EXECUTE_READ)
            continue;

        if (mbi.RegionSize < 32 + test_rdi.size())
            continue;

        for (SIZE_T idx = 32; idx + test_rdi.size() <= mbi.RegionSize; ++idx)
        {
            uint8_t *opcodes = (uint8_t *)((uintptr_t)mbi.BaseAddress + idx);
            constexpr auto cmp_rax { pattern::build<"48 83 38 00"> };
            if (pattern::find<test_rdi>({ opcodes, test_rdi.size() }))
            {
                for (int cmp_rax_idx = 6; cmp_rax_idx < 32; ++cmp_rax_idx)
                {
                    if (pattern::find<cmp_rax>({ opcodes - cmp_rax_idx, cmp_rax.size() }))
                    {
                        BYTE nop[] = { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };
                        FR_INFO("RVA boundcheck found at coreclr.dll + 0x%08" PRIXPTR, (uintptr_t)(opcodes - cmp_rax_idx + cmp_rax.size() - coreclr_dll_base));
                        return internal_memory_patch(opcodes - cmp_rax_idx + cmp_rax.size(), nop, sizeof(nop));
                    }
                }
            }
        }
    }
    FR_ERROR("RVA boundcheck scan failed");
    return false;
}

static void scan_for_code_starts()
{
    SIZE_T alignment = 16;
    _MEMORY_BASIC_INFORMATION mbi;
    for (uint8_t *p = (uint8_t *)0x700000000000; VirtualQuery(p, &mbi, sizeof(mbi)); p += mbi.RegionSize)
    {
        if (mbi.State != MEM_COMMIT || mbi.Protect != PAGE_EXECUTE_READ)
            continue;

        if (mbi.RegionSize < on_beatmap_changed_sig.size())
            continue;

        const SIZE_T max_offset = mbi.RegionSize - on_beatmap_changed_sig.size();
        for (SIZE_T offset = 0; offset <= max_offset; offset += alignment)
        {
            uint8_t *opcodes = (uint8_t *)((uintptr_t)mbi.BaseAddress + offset);
            PATTERN_SCAN(on_beatmap_changed_ptr, on_beatmap_changed_sig, opcodes);
            if (all_code_starts_found())
                return;
        }
    }
}

void init_hooks()
{
    uintptr_t osu_game_dll_base = GetModuleBaseAddress(L"osu.Game.dll");
    if (!osu_game_dll_base)
    {
        FR_ERROR("GetModuleBaseAddress osu.Game.dll");
        return;
    }

    // NOTE(Ciremun): IL patches
    if (patch_rva_boundcheck())
    {
        // init_on_exception_submit(osu_game_dll_base);
        if (!init_difficulty(osu_game_dll_base))
            FR_ERROR("Init Difficulty failed");
        if (!init_timewarp(osu_game_dll_base))
            FR_ERROR("Init Timewarp failed");

        uintptr_t osu_ruleset_dll_base = GetModuleBaseAddress(L"osu.Game.Rulesets.Osu.dll");
        if (!init_relax(osu_ruleset_dll_base))
            FR_ERROR("Init Relax failed");
        init_aimbot_lazer(osu_ruleset_dll_base);
        init_replay_recorder_lazer(osu_game_dll_base, osu_ruleset_dll_base);

        uintptr_t osu_auth_dll_base = GetModuleBaseAddress(L"osu.Game.Auth.dll");
        if (osu_auth_dll_base && !init_bypass_auth(osu_auth_dll_base))
            FR_ERROR("Init Bypass Auth failed");
        else if (!osu_auth_dll_base)
            FR_ERROR("osu.Game.Auth.dll tidak ditemukan di memori");

        verify_auth_bypass_patch();
    }
    else
        FR_ERROR("Failed to patch RVA boundcheck");

    // NOTE(Ciremun): Hooks
    scan_for_code_starts();
    init_on_beatmap_changed(osu_game_dll_base);
}

#include "lazer/features/timewarp.h"
#include "memory.h"
#include "ui/debug_log.h"

#define INT64_BYTEA(i) \
    (uint8_t)(((i) & 0x00000000000000FFULL)), \
    (uint8_t)(((i) & 0x000000000000FF00ULL) >> 8), \
    (uint8_t)(((i) & 0x0000000000FF0000ULL) >> 16), \
    (uint8_t)(((i) & 0x00000000FF000000ULL) >> 24), \
    (uint8_t)(((i) & 0x000000FF00000000ULL) >> 32), \
    (uint8_t)(((i) & 0x0000FF0000000000ULL) >> 40), \
    (uint8_t)(((i) & 0x00FF000000000000ULL) >> 48), \
    (uint8_t)(((i) & 0xFF00000000000000ULL) >> 56)

bool timewarp_found = false;
double cfg_timewarp_rate_lazer = 2.0;

bool init_timewarp(uintptr_t base)
{
    if (!base)
        return false;

    cfg_timewarp_rate_lazer = cfg_timewarp_playback_rate / 100.0;

    // FramedBeatmapClock.set_Rate(double value) -> Token 0x0600C476 (2026.1117.0-lazer)
    // Tiny IL header: code_size = 39 -> (39 << 2) | 0x02 = 0x9E
    uint8_t methodBody[] = {
        0x9E,
        0x02,                                                       // ldarg.0
        0x7B, 0x45, 0x5E, 0x00, 0x04,                               // ldfld finalClock
        0x21, INT64_BYTEA((uintptr_t)&cfg_timewarp_enabled),        // ldc.i8 &cfg_timewarp_enabled
        0xE0,                                                       // conv.u
        0x47,                                                       // ldind.u1
        0x2C, 0x0D,                                                 // brfalse.s +13
        0x21, INT64_BYTEA((uintptr_t)&cfg_timewarp_rate_lazer),     // ldc.i8 &cfg_timewarp_rate_lazer
        0xE0,                                                       // conv.u
        0x4F,                                                       // ldind.r8
        0x2B, 0x01,                                                 // br.s +1
        0x03,                                                       // ldarg.1
        0x6F, 0xD7, 0x41, 0x00, 0x0A,                               // callvirt IAdjustableClock.set_Rate
        0x2A                                                        // ret
    };

    MEM_ADDRESS_REQUIREMENTS req = {};
    req.LowestStartingAddress = (PVOID)(base);
    req.HighestEndingAddress = NULL;
    req.Alignment = 0;

    MEM_EXTENDED_PARAMETER ext[1] = {};
    ext[0].Type = MemExtendedParameterAddressRequirements;
    ext[0].Pointer = &req;

    uintptr_t methodBodyLoc = (uintptr_t)VirtualAlloc2(0, 0, sizeof(methodBody), MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READ, ext, 1);
    if (!methodBodyLoc)
    {
        FR_ERROR("timewarp: VirtualAlloc2 failed: %d", GetLastError());
        return false;
    }

    if (!internal_memory_patch((BYTE *)methodBodyLoc, methodBody, sizeof(methodBody)))
    {
        FR_ERROR("timewarp: method body patch failed");
        return false;
    }

    uint32_t *oldRVA = (uint32_t *)token_to_rva(base, 0x0600C476);
    if (!oldRVA)
    {
        FR_ERROR("timewarp: token_to_rva failed");
        return false;
    }

    uint32_t newRVA = (uint32_t)(methodBodyLoc - base);
    FR_INFO("timewarp old RVA: 0x%08" PRIX32, *oldRVA);
    FR_INFO("timewarp new RVA: 0x%08" PRIX32, newRVA);
    if (!internal_memory_patch(oldRVA, &newRVA, sizeof(uint32_t)))
    {
        FR_ERROR("timewarp: RVA patch failed");
        return false;
    }

    timewarp_found = true;
    return true;
}

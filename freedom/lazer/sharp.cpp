#include "lazer/sharp.h"
#include "memory.h"

#pragma pack(push, 1)
typedef struct {
    uint32_t Signature;
    uint16_t MajorVersion;
    uint16_t MinorVersion;
    uint32_t Reserved;
    uint32_t VersionLength;
    uint16_t Flags;
    uint16_t Streams;
} METADATA_HEADER;

typedef struct {
    uint32_t Offset;
    uint32_t Size;
} STREAM_HEADER;

typedef struct {
    uint32_t Reserved;
    uint8_t MajorVersion;
    uint8_t MinorVersion;
    uint8_t HeapSizes;
    uint8_t Reserved2;
    uint64_t Valid;
    uint64_t Sorted;
} TABLES_HEADER;
#pragma pack(pop)

typedef struct
{
    uint8_t *method_table;
    size_t row_size;
} SharpCTX;

static inline size_t table_row_size(int table_idx, uint8_t heap_sizes)
{
    bool string_heap = (heap_sizes & 0x01) != 0;
    bool guid_heap = (heap_sizes & 0x02) != 0;
    bool blob_heap = (heap_sizes & 0x04) != 0;
    switch (table_idx)
    {
        // Module - 2 bytes generation, 4 bytes name, 3 GUIDs
        case 0x00: return 2 + (string_heap ? 4 : 2) + (guid_heap ? 12 : 6);
        // TypeRef - Resolution scope + name + namespace
        case 0x01: return 2 + (string_heap ? 4 : 2) + (string_heap ? 4 : 2);
        // TypeDef - Flags (4), name, namespace, extends, field list, method list
        case 0x02: return 4 + (string_heap ? 4 : 2) + (string_heap ? 4 : 2) + 2 + 2 + 2;
        // Field - Flags (2), name, signature
        case 0x04: return 2 + (string_heap ? 4 : 2) + (blob_heap ? 4 : 2);
        default: return 0;
    }
}

SharpCTX method_table(uintptr_t base)
{
    SharpCTX ctx = {0};

    IMAGE_DOS_HEADER *dos_header = (IMAGE_DOS_HEADER *)base;
    if (dos_header->e_magic != IMAGE_DOS_SIGNATURE)
        return ctx;

    IMAGE_NT_HEADERS64 *nt_headers = (IMAGE_NT_HEADERS64 *)((uint8_t *)base + dos_header->e_lfanew);
    if (nt_headers->Signature != IMAGE_NT_SIGNATURE)
        return ctx;

    uint32_t cli_rva = nt_headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR].VirtualAddress;
    if (!cli_rva)
        return ctx;

    IMAGE_COR20_HEADER *cli_header = (IMAGE_COR20_HEADER *)((uint8_t *)base + cli_rva);
    uint8_t *metadata_root = (uint8_t *)base + cli_header->MetaData.VirtualAddress;

    METADATA_HEADER *metadata_header = (METADATA_HEADER *)metadata_root;
    if (metadata_header->Signature != 0x424A5342)
        return ctx;

    STREAM_HEADER *stream = (STREAM_HEADER *)((uint8_t *)metadata_header + sizeof(METADATA_HEADER) + metadata_header->VersionLength);
    TABLES_HEADER *tables = 0;

    for (int i = 0; i < metadata_header->Streams; i++)
    {
        const char *stream_name = (const char *)((uint8_t *)stream + sizeof(STREAM_HEADER));
        if (strcmp(stream_name, "#~") == 0)
        {
            tables = (TABLES_HEADER *)(metadata_root + stream->Offset);
            break;
        }
        stream = (STREAM_HEADER *)((uint8_t *)stream + sizeof(STREAM_HEADER) + strlen(stream_name) + 1);
        stream = (STREAM_HEADER *)(((uintptr_t)stream + 3) & ~3);
    }

    if (!tables)
        return ctx;

    size_t offset = 0;
    uint8_t *m_rows = (uint8_t *)tables + sizeof(TABLES_HEADER);
    for (int row = 0; row < 64; ++row)
    {
        if (!(tables->Valid & (1ULL << row)))
            continue;
        offset += *(uint32_t *)m_rows * table_row_size(row, tables->HeapSizes);
        m_rows += sizeof(uint32_t);
    }

    bool string_heap = (tables->HeapSizes & 0x01) != 0;
    bool blob_heap = (tables->HeapSizes & 0x04) != 0;

    ctx.method_table = m_rows + offset;
    ctx.row_size = 4 + 2 + 2 + (string_heap ? 4 : 2) + (blob_heap ? 4 : 2) + 2;

    FR_INFO("Sharp method table: %" PRIXPTR, (uintptr_t)ctx.method_table);
    FR_INFO("Sharp row size: %zu", ctx.row_size);

    return ctx;
}

uint32_t *token_to_rva(uintptr_t base, uint32_t token)
{
    static SharpCTX ctx = {0};
    static uintptr_t cached_base = 0;
    if (!ctx.method_table || cached_base != base)
    {
        ctx = method_table(base);
        cached_base = base;
    }

    uint8_t table_idx = (token >> 24) & 0x3F;
    uint32_t row_idx = token & 0x00FFFFFF;
    if (table_idx != 0x06 || row_idx == 0)
        return 0;

    return (uint32_t *)(ctx.method_table + (row_idx - 1) * ctx.row_size);
}

static uintptr_t alloc_near_module(uintptr_t base, size_t size, const char *name)
{
    SYSTEM_INFO si = {};
    GetSystemInfo(&si);
    const uintptr_t gran = (si.dwAllocationGranularity >= 0x10000) ? (uintptr_t)si.dwAllocationGranularity : 0x10000ULL;
    const uintptr_t max_addr = (uintptr_t)si.lpMaximumApplicationAddress;
    // VirtualAlloc2 requires HighestEndingAddress + 1 to be allocation-granularity aligned
    const uintptr_t max_end = (max_addr > gran) ? (((max_addr + 1ULL) & ~(gran - 1ULL)) - 1ULL) : max_addr;
    const uintptr_t lo = (base + gran - 1ULL) & ~(gran - 1ULL);

    const uintptr_t spans[2] = { 0x7FFF0000ULL, 0xFFFF0000ULL };
    DWORD last_err = 0;
    for (uintptr_t span : spans)
    {
        uintptr_t raw_hi = (base <= (UINTPTR_MAX - span)) ? (base + span) : max_end;
        uintptr_t hi = raw_hi & ~(gran - 1ULL);
        if (hi == 0)
            continue;
        hi -= 1ULL;
        if (hi > max_end)
            hi = max_end;
        if (hi <= lo)
            continue;

        MEM_ADDRESS_REQUIREMENTS req = {};
        req.LowestStartingAddress = (PVOID)lo;
        req.HighestEndingAddress = (PVOID)hi;
        req.Alignment = 0;

        MEM_EXTENDED_PARAMETER ext[1] = {};
        ext[0].Type = MemExtendedParameterAddressRequirements;
        ext[0].Pointer = &req;

        uintptr_t loc = (uintptr_t)VirtualAlloc2(0, 0, size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READ, ext, 1);
        if (loc)
        {
            if (loc >= base && (loc - base) <= 0xFFFFFFFFULL)
                return loc;
            VirtualFree((LPVOID)loc, 0, MEM_RELEASE);
        }
        last_err = GetLastError();
    }

    FR_ERROR("%s: VirtualAlloc2 failed: %lu", name, (unsigned long)last_err);
    return 0;
}

bool patch_managed_method(uintptr_t base, uint32_t token, void *method_body, size_t body_size, const char *name)
{
    uintptr_t methodBodyLoc = alloc_near_module(base, body_size, name);
    if (!methodBodyLoc)
        return false;

    if (!internal_memory_patch((BYTE *)methodBodyLoc, method_body, (unsigned int)body_size))
    {
        FR_ERROR("%s: method body patch failed", name);
        return false;
    }

    uint32_t *oldRVA = token_to_rva(base, token);
    if (!oldRVA)
    {
        FR_ERROR("%s: token_to_rva failed (0x%08" PRIX32 ")", name, token);
        return false;
    }

    uint32_t newRVA = (uint32_t)(methodBodyLoc - base);
    FR_INFO("%s old RVA: 0x%08" PRIX32, name, *oldRVA);
    FR_INFO("%s new RVA: 0x%08" PRIX32, name, newRVA);
    if (!internal_memory_patch(oldRVA, &newRVA, sizeof(uint32_t)))
    {
        FR_ERROR("%s: RVA patch failed", name);
        return false;
    }

    return true;
}

#include "lazer/sharp.h"
#include "memory.h"

#include <cstring>

#pragma pack(push, 1)
typedef struct {
    uint32_t Signature;
    uint16_t MajorVersion;
    uint16_t MinorVersion;
    uint32_t Reserved;
    uint32_t VersionLength;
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

struct SharpMeta
{
    uintptr_t base = 0;
    const uint8_t *strings_heap = nullptr;
    uint32_t strings_size = 0;
    const uint8_t *blob_heap = nullptr;
    uint32_t blob_size = 0;

    uint8_t str_sz = 2;
    uint8_t guid_sz = 2;
    uint8_t blob_sz = 2;
    uint8_t rs_sz = 2;
    uint8_t tdor_sz = 2;
    uint8_t mrp_sz = 2;
    uint8_t td_idx_sz = 2;
    uint8_t fld_idx_sz = 2;
    uint8_t mtd_idx_sz = 2;
    uint8_t prm_idx_sz = 2;

    uint32_t row_counts[64] = {};
    uint8_t *table_ptr[11] = {};
    size_t row_size[11] = {};
    bool valid = false;
};

static inline uint32_t read_le_idx(const uint8_t *p, uint8_t sz)
{
    if (sz == 4)
        return *(const uint32_t *)p;
    return *(const uint16_t *)p;
}

static inline uint32_t read_comp_uint(const uint8_t *p, size_t *bytes_read)
{
    uint8_t b0 = p[0];
    if ((b0 & 0x80u) == 0)
    {
        if (bytes_read) *bytes_read = 1;
        return b0;
    }
    if ((b0 & 0xC0u) == 0x80u)
    {
        if (bytes_read) *bytes_read = 2;
        return ((uint32_t)(b0 & 0x3Fu) << 8) | p[1];
    }
    if (bytes_read) *bytes_read = 4;
    return ((uint32_t)(b0 & 0x1Fu) << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static inline const char *get_meta_string(const SharpMeta &m, uint32_t off)
{
    if (!m.strings_heap || off >= m.strings_size)
        return "";
    return (const char *)(m.strings_heap + off);
}

static inline uint32_t max_rows4(const SharpMeta &m, int t0, int t1, int t2, int t3)
{
    uint32_t r = m.row_counts[t0];
    if (t1 >= 0 && m.row_counts[t1] > r) r = m.row_counts[t1];
    if (t2 >= 0 && m.row_counts[t2] > r) r = m.row_counts[t2];
    if (t3 >= 0 && m.row_counts[t3] > r) r = m.row_counts[t3];
    return r;
}

static bool parse_sharp_meta(uintptr_t base, SharpMeta *out)
{
    if (!base || !out)
        return false;

    SharpMeta m = {};
    m.base = base;

    IMAGE_DOS_HEADER *dos_header = (IMAGE_DOS_HEADER *)base;
    if (dos_header->e_magic != IMAGE_DOS_SIGNATURE)
        return false;

    IMAGE_NT_HEADERS64 *nt_headers = (IMAGE_NT_HEADERS64 *)((uint8_t *)base + dos_header->e_lfanew);
    if (nt_headers->Signature != IMAGE_NT_SIGNATURE)
        return false;

    uint32_t img_size = nt_headers->OptionalHeader.SizeOfImage;
    uint32_t cli_rva = nt_headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR].VirtualAddress;
    if (!cli_rva || cli_rva + sizeof(IMAGE_COR20_HEADER) > img_size)
        return false;

    IMAGE_COR20_HEADER *cli_header = (IMAGE_COR20_HEADER *)((uint8_t *)base + cli_rva);
    uint32_t md_rva = cli_header->MetaData.VirtualAddress;
    uint32_t md_size = cli_header->MetaData.Size;
    if (!md_rva || md_size < sizeof(METADATA_HEADER) + 4u || md_rva > img_size || md_size > img_size - md_rva)
        return false;

    uint8_t *metadata_root = (uint8_t *)base + md_rva;
    uint8_t *md_end = metadata_root + md_size;

    METADATA_HEADER *metadata_header = (METADATA_HEADER *)metadata_root;
    if (metadata_header->Signature != 0x424A5342)
        return false;

    uint32_t vlen_aligned = (metadata_header->VersionLength + 3u) & ~3u;
    if (metadata_header->VersionLength > md_size || sizeof(METADATA_HEADER) + (size_t)vlen_aligned + 4u > md_size)
        return false;

    uint16_t stream_count = *(const uint16_t *)(metadata_root + sizeof(METADATA_HEADER) + vlen_aligned + 2u);
    uint8_t *stream_ptr = metadata_root + sizeof(METADATA_HEADER) + vlen_aligned + 4u;
    TABLES_HEADER *tables = nullptr;
    uint8_t *tables_end = nullptr;

    for (uint16_t i = 0; i < stream_count; i++)
    {
        if (stream_ptr + sizeof(STREAM_HEADER) > md_end)
            return false;
        STREAM_HEADER *stream = (STREAM_HEADER *)stream_ptr;
        const char *stream_name = (const char *)(stream_ptr + sizeof(STREAM_HEADER));
        size_t max_name = (size_t)(md_end - (const uint8_t *)stream_name);
        size_t name_len = strnlen(stream_name, max_name);
        if (name_len >= max_name)
            return false;
        if (stream->Offset > md_size || stream->Size > md_size - stream->Offset)
            return false;

        if (strcmp(stream_name, "#~") == 0)
        {
            tables = (TABLES_HEADER *)(metadata_root + stream->Offset);
            tables_end = metadata_root + stream->Offset + stream->Size;
        }
        else if (strcmp(stream_name, "#Strings") == 0)
        {
            m.strings_heap = metadata_root + stream->Offset;
            m.strings_size = stream->Size;
        }
        else if (strcmp(stream_name, "#Blob") == 0)
        {
            m.blob_heap = metadata_root + stream->Offset;
            m.blob_size = stream->Size;
        }
        stream_ptr += sizeof(STREAM_HEADER) + name_len + 1u;
        stream_ptr = (uint8_t *)(((uintptr_t)stream_ptr + 3u) & ~(uintptr_t)3u);
    }

    if (!tables || !m.strings_heap || (uint8_t *)tables + sizeof(TABLES_HEADER) > tables_end)
        return false;

    uint8_t *counts_ptr = (uint8_t *)tables + sizeof(TABLES_HEADER);
    for (int tbl = 0; tbl < 64; ++tbl)
    {
        if (tables->Valid & (1ULL << tbl))
        {
            if (counts_ptr + sizeof(uint32_t) > tables_end)
                return false;
            m.row_counts[tbl] = *(uint32_t *)counts_ptr;
            counts_ptr += sizeof(uint32_t);
        }
    }

    m.str_sz = (tables->HeapSizes & 0x01) ? 4 : 2;
    m.guid_sz = (tables->HeapSizes & 0x02) ? 4 : 2;
    m.blob_sz = (tables->HeapSizes & 0x04) ? 4 : 2;

    uint32_t rs_max = max_rows4(m, 0x00, 0x1A, 0x23, 0x01);
    uint32_t tdor_max = max_rows4(m, 0x02, 0x01, 0x1B, -1);
    uint32_t mrp_max = max_rows4(m, 0x02, 0x01, 0x1A, 0x06);
    if (m.row_counts[0x1B] > mrp_max) mrp_max = m.row_counts[0x1B];

    m.rs_sz = (rs_max < (1u << 14)) ? 2 : 4;
    m.tdor_sz = (tdor_max < (1u << 14)) ? 2 : 4;
    m.mrp_sz = (mrp_max < (1u << 13)) ? 2 : 4;
    m.td_idx_sz = (m.row_counts[0x02] < 65536u) ? 2 : 4;
    m.fld_idx_sz = (m.row_counts[0x04] < 65536u) ? 2 : 4;
    m.mtd_idx_sz = (m.row_counts[0x06] < 65536u) ? 2 : 4;
    m.prm_idx_sz = (m.row_counts[0x08] < 65536u) ? 2 : 4;

    m.row_size[0x00] = 2 + m.str_sz + m.guid_sz * 3;
    m.row_size[0x01] = m.rs_sz + m.str_sz * 2;
    m.row_size[0x02] = 4 + m.str_sz * 2 + m.tdor_sz + m.fld_idx_sz + m.mtd_idx_sz;
    m.row_size[0x03] = m.fld_idx_sz;
    m.row_size[0x04] = 2 + m.str_sz + m.blob_sz;
    m.row_size[0x05] = m.mtd_idx_sz;
    m.row_size[0x06] = 4 + 2 + 2 + m.str_sz + m.blob_sz + m.prm_idx_sz;
    m.row_size[0x07] = m.prm_idx_sz;
    m.row_size[0x08] = 2 + 2 + m.str_sz;
    m.row_size[0x09] = m.td_idx_sz + m.tdor_sz;
    m.row_size[0x0A] = m.mrp_sz + m.str_sz + m.blob_sz;

    uint8_t *cur = counts_ptr;
    for (int tbl = 0; tbl <= 0x0A; ++tbl)
    {
        if (tables->Valid & (1ULL << tbl))
        {
            size_t tbl_bytes = (size_t)m.row_counts[tbl] * m.row_size[tbl];
            if (tbl_bytes > (size_t)(tables_end - cur))
                return false;
            m.table_ptr[tbl] = cur;
            cur += tbl_bytes;
        }
    }

    m.valid = (m.table_ptr[0x02] != nullptr && m.table_ptr[0x06] != nullptr);
    if (!m.valid)
        return false;

    *out = m;
    return true;
}

static const SharpMeta *get_sharp_meta(uintptr_t base)
{
    static SharpMeta cache[6] = {};
    static int next_slot = 0;
    for (int i = 0; i < 6; ++i)
    {
        if (cache[i].valid && cache[i].base == base)
            return &cache[i];
    }
    SharpMeta fresh;
    if (!parse_sharp_meta(base, &fresh))
        return nullptr;
    cache[next_slot] = fresh;
    const SharpMeta *ret = &cache[next_slot];
    next_slot = (next_slot + 1) % 6;
    FR_INFO("Sharp method table: %" PRIXPTR " (rows=%u)", (uintptr_t)ret->table_ptr[0x06], ret->row_counts[0x06]);
    return ret;
}

static int find_typedef_row(const SharpMeta &m, const char *ns, const char *type_name)
{
    if (!type_name)
        return 0;
    const char *want_ns = ns ? ns : "";
    const uint32_t td_cnt = m.row_counts[0x02];
    const size_t rsz = m.row_size[0x02];
    const uint8_t *td = m.table_ptr[0x02];

    for (uint32_t i = 0; i < td_cnt; ++i)
    {
        const uint8_t *row = td + (size_t)i * rsz;
        uint32_t name_off = read_le_idx(row + 4, m.str_sz);
        uint32_t ns_off = read_le_idx(row + 4 + m.str_sz, m.str_sz);
        if (strcmp(get_meta_string(m, name_off), type_name) == 0 &&
            strcmp(get_meta_string(m, ns_off), want_ns) == 0)
        {
            return (int)(i + 1);
        }
    }
    return 0;
}

static int method_sig_param_count(const SharpMeta &m, uint32_t blob_off)
{
    if (!m.blob_heap || blob_off == 0 || blob_off >= m.blob_size)
        return -1;
    const uint8_t *b = m.blob_heap + blob_off;
    size_t hdr_len = 0;
    uint32_t sig_len = read_comp_uint(b, &hdr_len);
    if (sig_len < 2 || blob_off + hdr_len + sig_len > m.blob_size)
        return -1;
    const uint8_t *sig = b + hdr_len;
    size_t pos = 1;
    if (sig[0] & 0x10u) // IMAGE_CEE_CS_CALLCONV_GENERIC
    {
        size_t gl = 0;
        read_comp_uint(sig + pos, &gl);
        pos += gl;
    }
    if (pos >= sig_len)
        return -1;
    size_t pl = 0;
    return (int)read_comp_uint(sig + pos, &pl);
}

uint32_t *token_to_rva(uintptr_t base, uint32_t token)
{
    const SharpMeta *m = get_sharp_meta(base);
    if (!m)
        return nullptr;

    uint8_t table_idx = (token >> 24) & 0x3F;
    uint32_t row_idx = token & 0x00FFFFFF;
    if (table_idx != 0x06 || row_idx == 0 || row_idx > m->row_counts[0x06])
        return nullptr;

    return (uint32_t *)(m->table_ptr[0x06] + (size_t)(row_idx - 1) * m->row_size[0x06]);
}

uint32_t find_method_token(uintptr_t base, const char *ns, const char *type_name, const char *method_name, int param_count)
{
    const SharpMeta *m = get_sharp_meta(base);
    if (!m || !method_name)
        return 0;

    int td_row = find_typedef_row(*m, ns, type_name);
    if (td_row <= 0)
        return 0;

    const size_t td_rsz = m->row_size[0x02];
    const uint8_t *td_row_ptr = m->table_ptr[0x02] + (size_t)(td_row - 1) * td_rsz;
    const size_t mlist_off = 4 + m->str_sz * 2 + m->tdor_sz + m->fld_idx_sz;

    uint32_t m_start = read_le_idx(td_row_ptr + mlist_off, m->mtd_idx_sz);
    uint32_t m_end = m->row_counts[0x06] + 1;
    if ((uint32_t)td_row < m->row_counts[0x02])
        m_end = read_le_idx(td_row_ptr + td_rsz + mlist_off, m->mtd_idx_sz);
    if (m_end > m->row_counts[0x06] + 1)
        m_end = m->row_counts[0x06] + 1;

    const uint8_t *mt = m->table_ptr[0x06];
    const size_t m_rsz = m->row_size[0x06];
    for (uint32_t r = m_start; r < m_end && r > 0; ++r)
    {
        const uint8_t *mr = mt + (size_t)(r - 1) * m_rsz;
        uint32_t name_off = read_le_idx(mr + 8, m->str_sz);
        if (strcmp(get_meta_string(*m, name_off), method_name) != 0)
            continue;
        if (param_count >= 0)
        {
            uint32_t sig_off = read_le_idx(mr + 8 + m->str_sz, m->blob_sz);
            if (method_sig_param_count(*m, sig_off) != param_count)
                continue;
        }
        return 0x06000000u | r;
    }
    return 0;
}

uint32_t find_field_token(uintptr_t base, const char *ns, const char *type_name, const char *field_name)
{
    const SharpMeta *m = get_sharp_meta(base);
    if (!m || !m->table_ptr[0x04] || !field_name)
        return 0;

    int td_row = find_typedef_row(*m, ns, type_name);
    if (td_row <= 0)
        return 0;

    const size_t td_rsz = m->row_size[0x02];
    const uint8_t *td_row_ptr = m->table_ptr[0x02] + (size_t)(td_row - 1) * td_rsz;
    const size_t flist_off = 4 + m->str_sz * 2 + m->tdor_sz;

    uint32_t f_start = read_le_idx(td_row_ptr + flist_off, m->fld_idx_sz);
    uint32_t f_end = m->row_counts[0x04] + 1;
    if ((uint32_t)td_row < m->row_counts[0x02])
        f_end = read_le_idx(td_row_ptr + td_rsz + flist_off, m->fld_idx_sz);
    if (f_end > m->row_counts[0x04] + 1)
        f_end = m->row_counts[0x04] + 1;

    const uint8_t *ft = m->table_ptr[0x04];
    const size_t f_rsz = m->row_size[0x04];
    for (uint32_t r = f_start; r < f_end && r > 0; ++r)
    {
        const uint8_t *fr = ft + (size_t)(r - 1) * f_rsz;
        uint32_t name_off = read_le_idx(fr + 2, m->str_sz);
        if (strcmp(get_meta_string(*m, name_off), field_name) == 0)
            return 0x04000000u | r;
    }
    return 0;
}

uint32_t find_memberref_token(uintptr_t base, const char *ns, const char *type_name, const char *member_name)
{
    const SharpMeta *m = get_sharp_meta(base);
    if (!m || !m->table_ptr[0x0A] || !type_name || !member_name)
        return 0;

    const char *want_ns = ns ? ns : "";
    uint32_t want_coded = 0;

    int td_row = find_typedef_row(*m, ns, type_name);
    if (td_row > 0)
    {
        want_coded = ((uint32_t)td_row << 3) | 0u; // Tag 0 = TypeDef
    }
    else if (m->table_ptr[0x01])
    {
        const uint8_t *tr = m->table_ptr[0x01];
        const size_t tr_rsz = m->row_size[0x01];
        for (uint32_t i = 0; i < m->row_counts[0x01]; ++i)
        {
            const uint8_t *row = tr + (size_t)i * tr_rsz;
            uint32_t name_off = read_le_idx(row + m->rs_sz, m->str_sz);
            uint32_t ns_off = read_le_idx(row + m->rs_sz + m->str_sz, m->str_sz);
            if (strcmp(get_meta_string(*m, name_off), type_name) == 0 &&
                strcmp(get_meta_string(*m, ns_off), want_ns) == 0)
            {
                want_coded = ((i + 1u) << 3) | 1u; // Tag 1 = TypeRef
                break;
            }
        }
    }

    if (!want_coded)
        return 0;

    const uint8_t *mrt = m->table_ptr[0x0A];
    const size_t mr_rsz = m->row_size[0x0A];
    for (uint32_t i = 0; i < m->row_counts[0x0A]; ++i)
    {
        const uint8_t *row = mrt + (size_t)i * mr_rsz;
        uint32_t parent_coded = read_le_idx(row, m->mrp_sz);
        if (parent_coded != want_coded)
            continue;
        uint32_t name_off = read_le_idx(row + m->mrp_sz, m->str_sz);
        if (strcmp(get_meta_string(*m, name_off), member_name) == 0)
            return 0x0A000000u | (i + 1u);
    }
    return 0;
}

uint32_t find_type_token(uintptr_t base, const char *ns, const char *type_name)
{
    const SharpMeta *m = get_sharp_meta(base);
    if (!m || !type_name)
        return 0;

    int td_row = find_typedef_row(*m, ns, type_name);
    if (td_row > 0)
        return 0x02000000u | (uint32_t)td_row;

    if (m->table_ptr[0x01])
    {
        const char *want_ns = ns ? ns : "";
        const uint8_t *tr = m->table_ptr[0x01];
        const size_t tr_rsz = m->row_size[0x01];
        for (uint32_t i = 0; i < m->row_counts[0x01]; ++i)
        {
            const uint8_t *row = tr + (size_t)i * tr_rsz;
            uint32_t name_off = read_le_idx(row + m->rs_sz, m->str_sz);
            uint32_t ns_off = read_le_idx(row + m->rs_sz + m->str_sz, m->str_sz);
            if (strcmp(get_meta_string(*m, name_off), type_name) == 0 &&
                strcmp(get_meta_string(*m, ns_off), want_ns) == 0)
            {
                return 0x01000000u | (i + 1u);
            }
        }
    }
    return 0;
}

bool read_managed_method(uintptr_t base, uint32_t token, ManagedMethodInfo *out)
{
    if (!out)
        return false;
    *out = {};
    uint32_t *rva_ptr = token_to_rva(base, token);
    if (!rva_ptr || *rva_ptr == 0)
        return false;

    const uint8_t *p = (const uint8_t *)base + *rva_ptr;
    uint8_t b0 = p[0];
    if ((b0 & 0x03u) == 0x02u)
    {
        out->is_fat = false;
        out->has_eh = false;
        out->flags = b0 & 0x03u;
        out->max_stack = 8;
        out->code_size = b0 >> 2;
        out->local_sig = 0;
        out->code = p + 1;
        return true;
    }
    if ((b0 & 0x03u) == 0x03u)
    {
        uint16_t flags = *(const uint16_t *)p;
        size_t hdr_size = (size_t)(flags >> 12) * 4u;
        if (hdr_size < 12)
            return false;
        out->is_fat = true;
        out->has_eh = (flags & 0x0008u) != 0;
        out->flags = flags;
        out->max_stack = *(const uint16_t *)(p + 2);
        out->code_size = *(const uint32_t *)(p + 4);
        out->local_sig = *(const uint32_t *)(p + 8);
        out->code = p + hdr_size;
        if (out->has_eh)
        {
            size_t eh_off = (hdr_size + out->code_size + 3u) & ~3u;
            const uint8_t *eh = p + eh_off;
            size_t sz = (eh[0] & 0x40u)
                ? (size_t)(eh[1] | (eh[2] << 8) | (eh[3] << 16))
                : (size_t)eh[1];
            out->eh_data = eh;
            out->eh_size = sz;
        }
        return true;
    }
    return false;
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

bool patch_verified_method(uintptr_t base, const char *ns, const char *type_name, const char *method_name,
                           int param_count, uint32_t expected_orig_il_len, uint32_t fallback_token,
                           void *method_body, size_t body_size, const char *name)
{
    uint32_t tok = find_method_token(base, ns, type_name, method_name, param_count);
    if (!tok)
        tok = fallback_token;
    if (!tok)
    {
        FR_ERROR("%s: method token not found", name);
        return false;
    }

    ManagedMethodInfo mi;
    if (!read_managed_method(base, tok, &mi) || mi.code_size != expected_orig_il_len)
    {
        FR_ERROR("%s: IL mismatch on 0x%08" PRIX32 " (got %u, expected %u)", name, tok, mi.code_size, expected_orig_il_len);
        return false;
    }

    return patch_managed_method(base, tok, method_body, body_size, name);
}

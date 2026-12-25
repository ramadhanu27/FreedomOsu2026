#pragma once

#include <windows.h>

#include <stdint.h>
#include <stddef.h>
#include <inttypes.h>

#include "ui/debug_log.h"

struct ManagedMethodInfo
{
    bool is_fat = false;
    bool has_eh = false;
    uint16_t flags = 0;
    uint16_t max_stack = 8;
    uint32_t code_size = 0;
    uint32_t local_sig = 0;
    const uint8_t *code = nullptr;
    const uint8_t *eh_data = nullptr;
    size_t eh_size = 0;
};

uint32_t *token_to_rva(uintptr_t base, uint32_t token);
bool patch_managed_method(uintptr_t base, uint32_t token, void *method_body, size_t body_size, const char *name);
uint32_t find_method_token(uintptr_t base, const char *ns, const char *type_name, const char *method_name, int param_count = -1);
uint32_t find_field_token(uintptr_t base, const char *ns, const char *type_name, const char *field_name);
uint32_t find_memberref_token(uintptr_t base, const char *ns, const char *type_name, const char *member_name);
uint32_t find_type_token(uintptr_t base, const char *ns, const char *type_name);
bool read_managed_method(uintptr_t base, uint32_t token, ManagedMethodInfo *out);
bool patch_verified_method(uintptr_t base, const char *ns, const char *type_name, const char *method_name,
                           int param_count, uint32_t expected_orig_il_len, uint32_t fallback_token,
                           void *method_body, size_t body_size, const char *name);

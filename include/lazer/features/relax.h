#pragma once

#include <stdint.h>
#include <inttypes.h>

#include "ui/config.h"
#include "lazer/sharp.h"

extern bool relax_found;
extern volatile int32_t g_lazer_relax_hit_seq;
extern double g_lazer_relax_last_hit_toff;
extern bool g_lazer_relax_hold_active;
extern bool g_lazer_relax_slider_or_spinner;
extern char g_lazer_relax_last_key;

bool init_relax(uintptr_t ruleset_base);
void update_relax_lazer();
void relax_lazer_release_key();

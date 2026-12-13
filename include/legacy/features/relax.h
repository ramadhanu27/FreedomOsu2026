#pragma once

#include "legacy/input.h"

#include "ui/config.h"

extern int32_t g_legacy_relax_last_offset_ms;
extern char g_legacy_relax_last_key;

void relax_on_beatmap_load();
void relax_release_active_key();
void update_relax(Circle &circle, const int32_t audio_time);
void update_relax_beatmap(const int32_t audio_time);

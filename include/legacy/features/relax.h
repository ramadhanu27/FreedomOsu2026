#pragma once

#include "legacy/input.h"

#include "ui/config.h"

void relax_on_beatmap_load();
void relax_release_active_key();
void update_relax(Circle &circle, const int32_t audio_time);
void update_relax_beatmap(const int32_t audio_time);

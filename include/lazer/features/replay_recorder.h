#pragma once

#include <stdint.h>

extern volatile bool g_lazer_in_replay_player;

void init_replay_recorder_lazer(uintptr_t game_base, uintptr_t ruleset_base);
void update_replay_recorder_lazer();
void shutdown_replay_recorder_lazer();

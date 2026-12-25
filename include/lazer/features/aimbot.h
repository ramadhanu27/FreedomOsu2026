#pragma once

#include <stdint.h>
#include "ui/config.h"

extern bool aimbot_found;
extern uint8_t g_lazer_quad_buf[64];
extern uint8_t g_lazer_vec2_buf[16];
extern volatile double g_lazer_best_time_offset;
extern volatile bool g_lazer_has_target;
extern float g_lazer_aim_vec2[2];
extern volatile bool g_lazer_aim_override;
extern volatile bool g_lazer_clock_running;
extern volatile double g_lazer_clock_time_ms;
extern volatile double g_lazer_clock_rate;
extern volatile int g_lazer_replay_path_state;
extern double g_lazer_relax_offset_ms;
extern float g_lazer_debug_tx;
extern float g_lazer_debug_ty;
extern int g_lazer_debug_count;
extern double g_lazer_debug_time_off;
extern int g_lazer_debug_move_count;
extern volatile int g_lazer_cursor_update_count;
extern volatile int g_lazer_cursor_apply_count;

void init_aimbot_lazer(uintptr_t ruleset_base);
void update_aimbot_lazer();
bool is_lazer_gameplay_active();

#include "lazer/features/aimbot.h"
#include "lazer/features/relax.h"
#include "lazer/features/timewarp.h"
#include "memory.h"
#include "ui/debug_log.h"
#include "imgui.h"

#include <windows.h>
#include <cmath>
#include <cstdint>

#define INT64_BYTEA(i) \
    (uint8_t)(((i) & 0x00000000000000FFULL)), \
    (uint8_t)(((i) & 0x000000000000FF00ULL) >> 8), \
    (uint8_t)(((i) & 0x0000000000FF0000ULL) >> 16), \
    (uint8_t)(((i) & 0x00000000FF000000ULL) >> 24), \
    (uint8_t)(((i) & 0x000000FF00000000ULL) >> 32), \
    (uint8_t)(((i) & 0x0000FF0000000000ULL) >> 40), \
    (uint8_t)(((i) & 0x00FF000000000000ULL) >> 48), \
    (uint8_t)(((i) & 0xFF00000000000000ULL) >> 56)

extern HWND g_hwnd;

bool aimbot_found = false;
alignas(16) uint8_t g_lazer_quad_buf[64] = {0};
alignas(16) uint8_t g_lazer_vec2_buf[16] = {0};
volatile double g_lazer_best_time_offset = -1e9;
volatile bool g_lazer_has_target = false;
alignas(16) float g_lazer_aim_vec2[2] = { 0.0f, 0.0f };
volatile bool g_lazer_aim_override = false;
double g_lazer_relax_offset_ms = 0.0;
float g_lazer_debug_tx = 0.0f;
float g_lazer_debug_ty = 0.0f;
int g_lazer_debug_count = 0;
double g_lazer_debug_time_off = 0.0;
int g_lazer_debug_move_count = 0;
volatile int g_lazer_cursor_update_count = 0;
volatile int g_lazer_cursor_apply_count = 0;

static uint32_t lazer_rng_state = 0x9E3779B9u;
static float cur_x = 0.0f;
static float cur_y = 0.0f;
static bool cur_init = false;
static float start_x = 0.0f;
static float start_y = 0.0f;
static float target_x = 0.0f;
static float target_y = 0.0f;
static float off_x = 0.0f;
static float off_y = 0.0f;
static float ctrl_x = 0.0f;
static float ctrl_y = 0.0f;
static float move_elapsed = 0.0f;
static float move_duration = 0.15f;
static float prev_tx = -1e9f;
static float prev_ty = -1e9f;
static float wrist_sign = 1.0f;

static int wander_mode = 0; // 0: Flow, 1: Rest, 2: Drift, 3: Fidget
static float wander_vx = 0.0f;
static float wander_vy = 0.0f;
static float wander_ax = 0.0f;
static float wander_ay = 0.0f;
static float wander_sx = 0.0f;
static float wander_sy = 0.0f;
static float wander_cx = 0.0f;
static float wander_cy = 0.0f;
static float wander_phase = 0.0f;
static float wander_sub = 0.0f;
static float wander_dir = 1.0f;
static float wander_ratio = 1.0f;
static float wander_ratio_tgt = 1.0f;
static float wander_elapsed = 0.0f;
static float wander_duration = 1.2f;
static bool wander_init = false;

static inline float next_rand()
{
    uint32_t x = lazer_rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    lazer_rng_state = x;
    return (float)(x & 0x00FFFFFFu) / (float)0x01000000u;
}

static inline float wrist_ease(float t)
{
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    float eo = 1.0f - powf(1.0f - t, 2.2f);
    float sm = t * t * (3.0f - 2.0f * t);
    return 0.60f * eo + 0.40f * sm;
}

static void move_client_mouse(float cx, float cy)
{
    cur_x = cx;
    cur_y = cy;
    cur_init = true;

    g_lazer_aim_vec2[0] = cx;
    g_lazer_aim_vec2[1] = cy;
    g_lazer_aim_override = true;
    g_lazer_debug_move_count++;
}

void init_aimbot_lazer(uintptr_t ruleset_base)
{
    if (!ruleset_base)
    {
        FR_ERROR("aimbot: osu.Game.Rulesets.Osu.dll not loaded");
        aimbot_found = false;
        return;
    }

    // OsuCursorContainer.Update()
    // Token 0x06000171 in osu.Game.Rulesets.Osu.dll (2026.1117.0-lazer)
    // Prefix (99 bytes) + Original IL (61 bytes) = 160 bytes (0xA0)
    uint8_t methodBody[] = {
        // Fat header: Flags=0x3013, MaxStack=4, CodeSize=160, LocalSig=0x11000038
        0x13, 0x30, 0x04, 0x00, 0xA0, 0x00, 0x00, 0x00, 0x38, 0x00, 0x00, 0x11,

        // Telemetry: g_lazer_cursor_update_count++ (15 bytes)
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_cursor_update_count),
        0xE0, 0x25, 0x4A, 0x17, 0x58, 0x54,

        // Aimbot cursor override prefix (84 bytes)
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_aim_override),
        0xE0,
        0x47,
        0x2C, 0x47,
        0x02,
        0x28, 0x66, 0x04, 0x00, 0x0A,
        0x2C, 0x3F,
        0x73, 0x8E, 0x01, 0x00, 0x0A,
        0x25,
        0x21, INT64_BYTEA((uintptr_t)g_lazer_aim_vec2),
        0xE0,
        0x71, 0x2C, 0x00, 0x00, 0x01,
        0x7D, 0x91, 0x01, 0x00, 0x0A,
        0x02,
        0x28, 0x66, 0x04, 0x00, 0x0A,
        0x7B, 0x92, 0x01, 0x00, 0x0A,
        0x02,
        0x28, 0x66, 0x04, 0x00, 0x0A,
        0x6F, 0x93, 0x01, 0x00, 0x0A,

        // Telemetry: g_lazer_cursor_apply_count++ (15 bytes)
        0x21, INT64_BYTEA((uintptr_t)&g_lazer_cursor_apply_count),
        0xE0, 0x25, 0x4A, 0x17, 0x58, 0x54,

        // Original OsuCursorContainer.Update IL (61 bytes)
        0x02, 0x28, 0x33, 0x02, 0x00, 0x0A, 0x02, 0x7B, 0x82, 0x00, 0x00, 0x04, 0x6F, 0xBF, 0x01, 0x00,
        0x0A, 0x75, 0x20, 0x00, 0x00, 0x02, 0x0A, 0x06, 0x2C, 0x22, 0x06, 0x02, 0x28, 0x69, 0x01, 0x00,
        0x06, 0x6F, 0x52, 0x01, 0x00, 0x06, 0x6F, 0x33, 0x01, 0x00, 0x06, 0x06, 0x02, 0x28, 0x69, 0x01,
        0x00, 0x06, 0x6F, 0x53, 0x01, 0x00, 0x06, 0x6F, 0x35, 0x01, 0x00, 0x06, 0x2A
    };

    MEM_ADDRESS_REQUIREMENTS req = {};
    req.LowestStartingAddress = (PVOID)(ruleset_base);
    req.HighestEndingAddress = NULL;
    req.Alignment = 0;

    MEM_EXTENDED_PARAMETER ext[1] = {};
    ext[0].Type = MemExtendedParameterAddressRequirements;
    ext[0].Pointer = &req;

    uintptr_t methodBodyLoc = (uintptr_t)VirtualAlloc2(0, 0, sizeof(methodBody), MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READ, ext, 1);
    if (!methodBodyLoc)
    {
        FR_ERROR("aimbot: VirtualAlloc2 failed: %d", GetLastError());
        aimbot_found = false;
        return;
    }

    if (!internal_memory_patch((BYTE *)methodBodyLoc, methodBody, sizeof(methodBody)))
    {
        FR_ERROR("aimbot: method body patch failed");
        aimbot_found = false;
        return;
    }

    uint32_t *oldRVA = (uint32_t *)token_to_rva(ruleset_base, 0x06000171);
    if (!oldRVA)
    {
        FR_ERROR("aimbot: token_to_rva failed");
        aimbot_found = false;
        return;
    }

    uint32_t newRVA = (uint32_t)(methodBodyLoc - ruleset_base);
    FR_INFO("aimbot old RVA: 0x%08" PRIX32, *oldRVA);
    FR_INFO("aimbot new RVA: 0x%08" PRIX32, newRVA);
    if (!internal_memory_patch(oldRVA, &newRVA, sizeof(uint32_t)))
    {
        FR_ERROR("aimbot: RVA patch failed");
        aimbot_found = false;
        return;
    }

    aimbot_found = relax_found;
}

// Spring-damped continuous steering in screen space so break states transition without dead stops
static void steer_lazer_idle(float des_x, float des_y, float des_vx, float des_vy,
                             float pos_gain, float vel_gain, float max_accel, float max_speed, float dt)
{
    const float tvx = des_vx + (des_x - cur_x) * pos_gain;
    const float tvy = des_vy + (des_y - cur_y) * pos_gain;
    float ax = (tvx - wander_vx) * vel_gain;
    float ay = (tvy - wander_vy) * vel_gain;
    const float alen = sqrtf(ax * ax + ay * ay);
    if (alen > max_accel && alen > 1.0e-5f)
    {
        ax *= max_accel / alen;
        ay *= max_accel / alen;
    }
    wander_vx += ax * dt;
    wander_vy += ay * dt;
    const float vlen = sqrtf(wander_vx * wander_vx + wander_vy * wander_vy);
    if (vlen > max_speed && vlen > 1.0e-5f)
    {
        wander_vx *= max_speed / vlen;
        wander_vy *= max_speed / vlen;
    }
    cur_x += wander_vx * dt;
    cur_y += wander_vy * dt;
}

static void pick_lazer_idle_mode(float w, float h, bool is_entry)
{
    const int style = ImClamp(cfg_aimbot_idle_style, 0, 2);
    const float rest_ratio = ImClamp(cfg_aimbot_idle_rest_bias / 100.0f, 0.0f, 1.0f);
    float eff_rest = 0.0f;
    if (style == 0) eff_rest = ImClamp(rest_ratio * 0.90f, 0.0f, 0.85f);
    else if (style == 2) eff_rest = ImClamp(0.45f + 0.48f * rest_ratio, 0.0f, 0.92f);

    wander_elapsed = 0.0f;
    const float r = next_rand();
    int next_mode = 0;
    if (style == 1)
        next_mode = (r < 0.72f) ? 0 : ((r < 0.92f) ? 2 : 3);
    else if (wander_mode == 1)
        next_mode = (r < 0.58f) ? 2 : ((r < 0.76f) ? 3 : 0);
    else if (r < eff_rest && (!is_entry || style == 2 || next_rand() < 0.65f))
        next_mode = 1;
    else if (r < eff_rest + 0.16f)
        next_mode = 3;
    else
        next_mode = (next_rand() < 0.58f) ? 0 : 2;

    wander_mode = next_mode;
    if (wander_mode == 0)
    {
        if (is_entry)
        {
            const float dx = cur_x - w * 0.5f;
            const float dy = cur_y - h * 0.5f;
            wander_phase = (dx * dx + dy * dy > 100.0f) ? atan2f(dy, dx) : (next_rand() * 6.2831853f);
            wander_sub = next_rand() * 6.2831853f;
            wander_dir = (next_rand() >= 0.5f) ? 1.0f : -1.0f;
            wander_ratio = (next_rand() < 0.45f) ? 2.0f : 1.0f;
            wander_ratio_tgt = wander_ratio;
        }
        else
        {
            wander_ratio_tgt = (next_rand() < 0.55f) ? 2.0f : 1.0f;
            if (next_rand() < 0.25f) wander_dir = -wander_dir;
        }
        wander_duration = 1.6f + next_rand() * 1.6f;
    }
    else if (wander_mode == 1)
    {
        const float coast_x = cur_x + wander_vx * 0.20f;
        const float coast_y = cur_y + wander_vy * 0.20f;
        wander_ax = ImClamp(0.65f * coast_x + 0.35f * w * (0.36f + next_rand() * 0.28f), w * 0.18f, w * 0.82f);
        wander_ay = ImClamp(0.65f * coast_y + 0.35f * h * (0.44f + next_rand() * 0.26f), h * 0.22f, h * 0.82f);
        wander_duration = 0.95f + next_rand() * (1.0f + eff_rest);
    }
    else if (wander_mode == 2)
    {
        wander_sx = cur_x;
        wander_sy = cur_y;
        wander_ax = w * (0.24f + next_rand() * 0.52f);
        wander_ay = h * (0.24f + next_rand() * 0.54f);
        const float mx = (wander_sx + wander_ax) * 0.5f;
        const float my = (wander_sy + wander_ay) * 0.5f;
        const float dx = wander_ax - wander_sx;
        const float dy = wander_ay - wander_sy;
        const float d = sqrtf(dx * dx + dy * dy);
        if (d > 10.0f)
        {
            const float bow = d * (0.14f + 0.16f * next_rand()) * ((next_rand() >= 0.5f) ? 1.0f : -1.0f);
            wander_cx = ImClamp(mx + (-dy / d) * bow, w * 0.14f, w * 0.86f);
            wander_cy = ImClamp(my + (dx / d) * bow, h * 0.14f, h * 0.86f);
        }
        else
        {
            wander_cx = mx;
            wander_cy = my;
        }
        wander_duration = 0.95f + next_rand() * 0.95f;
    }
    else
    {
        wander_ax = ImClamp(cur_x + wander_vx * 0.08f, w * 0.18f, w * 0.82f);
        wander_ay = ImClamp(cur_y + wander_vy * 0.08f, h * 0.20f, h * 0.80f);
        wander_phase = next_rand() * 6.2831853f;
        wander_duration = 0.45f + next_rand() * 0.38f;
    }
}

static void update_lazer_idle_wander(float w, float h, float dt)
{
    if (!wander_init)
    {
        wander_vx = 0.0f;
        wander_vy = 0.0f;
        pick_lazer_idle_mode(w, h, true);
        wander_init = true;
    }

    wander_elapsed += dt;
    if (wander_elapsed >= wander_duration)
        pick_lazer_idle_mode(w, h, false);

    const float scale = h / 480.0f;
    const float speed_px = ImClamp(cfg_aimbot_wander_speed, 120.0f, 1200.0f) * scale;

    if (wander_mode == 0)
    {
        const float base_spd = ImClamp(cfg_aimbot_wander_speed, 120.0f, 1200.0f);
        const float omega = (base_spd / 135.0f) * (0.76f + 0.24f * sinf(wander_sub));
        wander_phase += wander_dir * omega * dt;
        wander_sub += dt * 0.65f;
        wander_ratio += (wander_ratio_tgt - wander_ratio) * (1.0f - expf(-1.5f * dt));

        const float cx = w * 0.50f + (w * 0.05f) * sinf(wander_sub * 0.43f);
        const float cy = h * 0.50f + (h * 0.045f) * cosf(wander_sub * 0.37f);
        const float rx = w * 0.20f + (w * 0.04f) * sinf(wander_sub * 0.29f + 0.7f);
        const float ry = h * 0.18f + (h * 0.04f) * cosf(wander_sub * 0.31f + 1.2f);
        const float th = wander_phase;
        const float th_y = th * wander_ratio + 0.4f * sinf(wander_sub * 0.5f);
        const float tilt = 0.28f * sinf(wander_sub * 0.23f);
        const float ct = cosf(tilt), st = sinf(tilt);
        const float lx = rx * cosf(th);
        const float ly = ry * sinf(th_y);
        const float des_x = cx + lx * ct - ly * st;
        const float des_y = cy + lx * st + ly * ct;

        const float dth = wander_dir * omega;
        const float dlx = -rx * sinf(th) * dth;
        const float dly = ry * cosf(th_y) * dth * wander_ratio;
        const float dvx = dlx * ct - dly * st;
        const float dvy = dlx * st + dly * ct;
        steer_lazer_idle(des_x, des_y, dvx, dvy, 3.6f, 8.2f, speed_px * 4.2f, speed_px * 1.10f, dt);
    }
    else if (wander_mode == 1)
    {
        const float bx = (1.1f * sinf(wander_elapsed * 1.7f) + 0.4f * cosf(wander_elapsed * 3.1f)) * scale;
        const float by = (1.3f * cosf(wander_elapsed * 1.3f) + 0.4f * sinf(wander_elapsed * 2.7f)) * scale;
        steer_lazer_idle(wander_ax + bx, wander_ay + by, 0.0f, 0.0f, 4.5f, 7.5f, speed_px * 3.2f, speed_px * 0.75f, dt);
    }
    else if (wander_mode == 2)
    {
        const float T = (wander_duration > 0.2f) ? wander_duration : 1.0f;
        const float u = ImClamp(wander_elapsed / T, 0.0f, 1.0f);
        const float u2 = u * u, u3 = u2 * u;
        const float s = u3 * (u * (u * 6.0f - 15.0f) + 10.0f);
        const float a = 1.0f - s;
        const float des_x = a * a * wander_sx + 2.0f * a * s * wander_cx + s * s * wander_ax;
        const float des_y = a * a * wander_sy + 2.0f * a * s * wander_cy + s * s * wander_ay;
        const float ds_dt = (30.0f * u2 * (1.0f - u) * (1.0f - u)) / T;
        const float dvx = (2.0f * a * (wander_cx - wander_sx) + 2.0f * s * (wander_ax - wander_cx)) * ds_dt;
        const float dvy = (2.0f * a * (wander_cy - wander_sy) + 2.0f * s * (wander_ay - wander_cy)) * ds_dt;
        steer_lazer_idle(des_x, des_y, dvx, dvy, 5.5f, 8.5f, speed_px * 3.5f, speed_px * 0.65f, dt);
    }
    else
    {
        const float T = (wander_duration > 0.2f) ? wander_duration : 0.6f;
        const float u = ImClamp(wander_elapsed / T, 0.0f, 1.0f);
        const float env = sinf(u * 3.14159265f);
        const float amp = 20.0f * scale * env;
        const float ph = wander_elapsed * 16.0f;
        const float ca = cosf(wander_phase), sa = sinf(wander_phase);
        const float wx = amp * sinf(ph);
        const float wy = amp * 0.45f * sinf(ph * 2.0f + 0.6f);
        const float dwx = amp * 16.0f * cosf(ph);
        const float dwy = amp * 0.90f * 16.0f * cosf(ph * 2.0f + 0.6f);
        steer_lazer_idle(wander_ax + wx * ca - wy * sa, wander_ay + wx * sa + wy * ca,
                         dwx * ca - dwy * sa, dwx * sa + dwy * ca, 12.0f, 16.0f, speed_px * 5.5f, speed_px * 1.15f, dt);
    }

    cur_x = ImClamp(cur_x, w * 0.08f, w * 0.92f);
    cur_y = ImClamp(cur_y, h * 0.08f, h * 0.92f);
    move_client_mouse(cur_x, cur_y);
}

void update_aimbot_lazer()
{
    // Update human timing spread offset for Relax
    static double last_offset_roll = 0.0;
    double now = ImGui::GetTime();
    if (now - last_offset_roll > 0.06)
    {
        last_offset_roll = now;
        float r = next_rand() * next_rand();
        g_lazer_relax_offset_ms = -(double)(r * cfg_relax_timing_spread);
    }

    bool has_tgt = g_lazer_has_target;
    float *q = (float *)g_lazer_quad_buf;
    float raw_tx = *(float *)(g_lazer_vec2_buf);
    float raw_ty = *(float *)(g_lazer_vec2_buf + 4);
    if (raw_tx == 0.0f && raw_ty == 0.0f)
    {
        raw_tx = (q[0] + q[6]) * 0.5f;
        raw_ty = (q[1] + q[7]) * 0.5f;
    }
    if (has_tgt)
    {
        g_lazer_debug_tx = raw_tx;
        g_lazer_debug_ty = raw_ty;
        g_lazer_debug_count++;
        g_lazer_debug_time_off = g_lazer_best_time_offset;
    }
    double time_off = g_lazer_best_time_offset;

    g_lazer_best_time_offset = -1e9;
    g_lazer_has_target = false;

    static double last_hitobject_seen_time = -100.0;
    if (has_tgt)
        last_hitobject_seen_time = now;

    if (!cfg_aimbot_lock || !g_hwnd || ImGui::GetIO().WantCaptureMouse)
    {
        g_lazer_aim_override = false;
        wander_init = false;
        return;
    }

    if (!cur_init)
    {
        ImVec2 disp = ImGui::GetIO().DisplaySize;
        cur_x = disp.x > 1.0f ? disp.x * 0.5f : 400.0f;
        cur_y = disp.y > 1.0f ? disp.y * 0.5f : 300.0f;
        cur_init = true;
    }

    float dt = ImGui::GetIO().DeltaTime;
    if (dt <= 0.0f) dt = 0.016f;
    if (dt > 0.04f) dt = 0.04f;

    // Wait until the note is within approach window before locking onto it
    double lead_ms = (double)cfg_fraction_modifier * 1000.0 + 180.0;
    if (lead_ms < 280.0) lead_ms = 280.0;
    if (lead_ms > 580.0) lead_ms = 580.0;

    if (!has_tgt)
    {
        // Only idle-wander during breaks while objects were recently active so menus keep free mouse control
        if (cfg_aimbot_idle_wander && (now - last_hitobject_seen_time) < 3.5 && (now - last_hitobject_seen_time) > 0.25)
        {
            ImVec2 disp = ImGui::GetIO().DisplaySize;
            if (disp.x > 100.0f && disp.y > 100.0f)
                update_lazer_idle_wander(disp.x, disp.y, dt);
        }
        else
        {
            wander_init = false;
            if ((now - last_hitobject_seen_time) >= 3.5)
                g_lazer_aim_override = false;
        }
        return;
    }

    if (time_off < -lead_ms)
        return;

    wander_init = false;

    float d_prev = std::sqrt((raw_tx - prev_tx) * (raw_tx - prev_tx) + (raw_ty - prev_ty) * (raw_ty - prev_ty));
    if (d_prev > 12.0f)
    {
        prev_tx = raw_tx;
        prev_ty = raw_ty;
        start_x = cur_x;
        start_y = cur_y;

        if (cfg_aimbot_random_offset > 0.0f)
        {
            constexpr float TWO_PI = 6.2831853f;
            float a = next_rand() * TWO_PI;
            float r = std::sqrt(next_rand()) * cfg_aimbot_random_offset;
            off_x = r * cosf(a);
            off_y = r * sinf(a);
        }
        else
        {
            off_x = 0.0f;
            off_y = 0.0f;
        }

        target_x = raw_tx + off_x;
        target_y = raw_ty + off_y;

        float dx = target_x - start_x;
        float dy = target_y - start_y;
        float dist = std::sqrt(dx * dx + dy * dy);
        ctrl_x = 0.0f;
        ctrl_y = 0.0f;
        if (dist > 10.0f && cfg_aimbot_arc_strength > 0.0f)
        {
            wrist_sign = -wrist_sign;
            float mag = dist * cfg_aimbot_arc_strength * (0.6f + next_rand() * 0.8f) * wrist_sign;
            ctrl_x = (-dy / dist) * mag;
            ctrl_y = (dx / dist) * mag;
        }

        double rate = (cfg_timewarp_enabled && cfg_timewarp_rate_lazer > 0.05) ? cfg_timewarp_rate_lazer : 1.0;
        float dist_dur = (dist / 1800.0f) / (float)rate;
        float base_dur = cfg_fraction_modifier / (float)rate;
        float desired = (dist_dur > base_dur) ? dist_dur : base_dur;
        float time_left = (float)((-time_off - 20.0) / (1000.0 * rate));
        if (time_left < 0.025f) time_left = 0.025f;
        move_duration = (desired < time_left) ? desired : time_left;
        move_elapsed = 0.0f;
    }
    else
    {
        target_x = raw_tx + off_x;
        target_y = raw_ty + off_y;
    }

    if (move_duration > 0.0f && move_elapsed < move_duration)
    {
        float t = wrist_ease(move_elapsed / move_duration);
        float aw = 2.0f * (1.0f - t) * t;
        float x = start_x + (target_x - start_x) * t + aw * ctrl_x;
        float y = start_y + (target_y - start_y) * t + aw * ctrl_y;
        move_elapsed += dt;
        move_client_mouse(x, y);
    }
    else
    {
        float tnow = (float)ImGui::GetTime();
        float hx = 3.2f * sinf(tnow * 6.5f) + 1.2f * cosf(tnow * 11.3f);
        float hy = 3.2f * cosf(tnow * 5.3f) + 1.2f * sinf(tnow * 9.7f);
        move_client_mouse(target_x + hx, target_y + hy);
    }
}

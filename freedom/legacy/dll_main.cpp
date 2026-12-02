#pragma comment(lib, "Winhttp.lib")
#pragma comment(lib, "Opengl32.lib")

#include <d3d9.h>

#include <atomic>
#include <cmath>
#include <cstdint>

#include "legacy/scan.h"
#include "legacy/parse.h"
#include "legacy/input.h"
#include "legacy/hitobject.h"

#include "ui/ui.h"
#include "pp_counter.h"

typedef IDirect3D9* (WINAPI *Direct3DCreate9T)(UINT SDKVersion);
typedef HRESULT (WINAPI *Direct3DCreate9ExT)(UINT SDKVersion, IDirect3D9Ex **ppD3D);
typedef HRESULT (__stdcall *td3d9_device_present)(IDirect3DDevice9 *, CONST RECT *, CONST RECT *, HWND, CONST RGNDATA *);
typedef HRESULT (__stdcall *td3d9_device_present_ex)(IDirect3DDevice9Ex *, CONST RECT *, CONST RECT *, HWND, CONST RGNDATA *, DWORD);
typedef HRESULT (__stdcall *td3d9_swapchain_present)(IDirect3DSwapChain9 *, CONST RECT *, CONST RECT *, HWND, CONST RGNDATA *, DWORD);
typedef HRESULT (__stdcall *td3d9_end_scene)(IDirect3DDevice9 *);

static bool init = false;

HWND g_hwnd = NULL;
HANDLE g_process = NULL;
HMODULE g_module = NULL;
LPVOID g_config_path = NULL;
IDirect3DDevice9 *g_d3d9_device = 0;

bool compatibility_mode = false;

static td3d9_device_present o_d3d9_device_present = nullptr;
static td3d9_device_present_ex o_d3d9_device_present_ex = nullptr;
static td3d9_swapchain_present o_d3d9_swapchain_present = nullptr;
static td3d9_end_scene o_d3d9_end_scene = nullptr;
static std::atomic<DWORD> g_present_tid{ 0 };
static std::atomic<bool> g_present_seen{ false };
static std::atomic<DWORD> g_last_present_tick{ 0 };
static std::atomic<DWORD> g_hook_install_tick{ 0 };

static DWORD WINAPI unload_dll_impl()
{
    Sleep(2000);
    shutdown_pp_counter();
    destroy_ui();
    // FreeLibrary(g_module);
#ifdef FR_LOG_TO_CONSOLE
    FreeConsole();
#endif // FR_LOG_TO_CONSOLE
    return 0;
}

void unload_dll()
{
    destroy_hooks();
    CloseHandle(CreateThread(0, 0, (LPTHREAD_START_ROUTINE)unload_dll_impl, 0, 0, 0));
}

static inline void imgui_new_frame()
{
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    process_hitobject();

    if (ImGui::IsKeyPressed(ImGuiKey_F11, false))
    {
        cfg_mod_menu_visible = !cfg_mod_menu_visible;
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
    }

    draw_debug_log();
    draw_pp_hud();
    ImGui::GetIO().MouseDrawCursor = ImGui::GetIO().WantCaptureMouse;

    update_ui();
    if (!cfg_mod_menu_visible && !cfg_show_debug_log)
        ImGui::GetIO().MouseDrawCursor = false;

    ImGui::EndFrame();
    ImGui::Render();
}

struct PresentGuard
{
    bool active = false;
    PresentGuard()
    {
        const DWORD tid = GetCurrentThreadId();
        DWORD expected = 0;
        if (g_present_tid.compare_exchange_strong(expected, tid))
            active = true;
    }
    ~PresentGuard()
    {
        if (active)
            g_present_tid.store(0);
    }
};

// Render only onto the final SwapChain BackBuffer during Present so ImGui never bakes into offscreen slider FBOs.
static void render_d3d9_present(IDirect3DDevice9 *pDevice, IDirect3DSwapChain9 *pSwapChain)
{
    if (!pDevice)
        return;
    if (init && pDevice != g_d3d9_device)
        return;

    IDirect3DSurface9 *pBackBuffer = nullptr;
    HRESULT hr = pSwapChain
        ? pSwapChain->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &pBackBuffer)
        : pDevice->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &pBackBuffer);
    if (FAILED(hr) || !pBackBuffer)
        return;

    D3DSURFACE_DESC desc = {};
    if (FAILED(pBackBuffer->GetDesc(&desc)) || desc.Width < 200 || desc.Height < 200)
    {
        pBackBuffer->Release();
        return;
    }

    g_present_seen.store(true);
    g_last_present_tick.store(GetTickCount());

    if (!init)
    {
        if (pSwapChain)
        {
            D3DPRESENT_PARAMETERS pp = {};
            if (SUCCEEDED(pSwapChain->GetPresentParameters(&pp)) && pp.hDeviceWindow && IsWindowVisible(pp.hDeviceWindow))
                g_hwnd = pp.hDeviceWindow;
        }
        init = true;

        srand((unsigned int)time(NULL));
        g_process = GetCurrentProcess();
        g_d3d9_device = pDevice;

        init_ui(pDevice);
        CloseHandle(CreateThread(0, 0, (LPTHREAD_START_ROUTINE)init_hooks, 0, 0, 0));
    }

    ImGui_ImplDX9_NewFrame();
    imgui_new_frame();

    IDirect3DSurface9 *pOldRT = nullptr;
    IDirect3DSurface9 *pOldDS = nullptr;
    pDevice->GetRenderTarget(0, &pOldRT);
    pDevice->GetDepthStencilSurface(&pOldDS);

    if (pOldRT != pBackBuffer)
        pDevice->SetRenderTarget(0, pBackBuffer);
    if (pOldDS)
        pDevice->SetDepthStencilSurface(nullptr);

    if (SUCCEEDED(pDevice->BeginScene()))
    {
        ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
        pDevice->EndScene();
    }

    if (pOldRT && pOldRT != pBackBuffer)
        pDevice->SetRenderTarget(0, pOldRT);
    if (pOldDS)
        pDevice->SetDepthStencilSurface(pOldDS);
    if (pOldRT)
        pOldRT->Release();
    if (pOldDS)
        pOldDS->Release();

    pBackBuffer->Release();
}

static HRESULT __stdcall hk_d3d9_swapchain_present(IDirect3DSwapChain9 *pSwapChain, CONST RECT *pSourceRect, CONST RECT *pDestRect, HWND hDestWindowOverride, CONST RGNDATA *pDirtyRegion, DWORD dwFlags)
{
    PresentGuard guard;
    if (guard.active && pSwapChain)
    {
        IDirect3DDevice9 *pDevice = nullptr;
        if (SUCCEEDED(pSwapChain->GetDevice(&pDevice)) && pDevice)
        {
            render_d3d9_present(pDevice, pSwapChain);
            pDevice->Release();
        }
    }
    return o_d3d9_swapchain_present(pSwapChain, pSourceRect, pDestRect, hDestWindowOverride, pDirtyRegion, dwFlags);
}

static HRESULT __stdcall hk_d3d9_device_present(IDirect3DDevice9 *pDevice, CONST RECT *pSourceRect, CONST RECT *pDestRect, HWND hDestWindowOverride, CONST RGNDATA *pDirtyRegion)
{
    PresentGuard guard;
    if (guard.active && pDevice)
        render_d3d9_present(pDevice, nullptr);
    return o_d3d9_device_present(pDevice, pSourceRect, pDestRect, hDestWindowOverride, pDirtyRegion);
}

static HRESULT __stdcall hk_d3d9_device_present_ex(IDirect3DDevice9Ex *pDevice, CONST RECT *pSourceRect, CONST RECT *pDestRect, HWND hDestWindowOverride, CONST RGNDATA *pDirtyRegion, DWORD dwFlags)
{
    PresentGuard guard;
    if (guard.active && pDevice)
        render_d3d9_present(pDevice, nullptr);
    return o_d3d9_device_present_ex(pDevice, pSourceRect, pDestRect, hDestWindowOverride, pDirtyRegion, dwFlags);
}

// Fallback when Present is bypassed by a graphics proxy: render only when Viewport and RenderTarget match the full client window.
static HRESULT __stdcall hk_d3d9_end_scene(IDirect3DDevice9 *pDevice)
{
    if (pDevice && g_present_tid.load() == 0)
    {
        const DWORD now = GetTickCount();
        const bool present_alive = g_present_seen.load() && (now - g_last_present_tick.load() < 2000);
        if (!present_alive && (now - g_hook_install_tick.load() > 600))
        {
            RECT rc = {};
            if (g_hwnd && GetClientRect(g_hwnd, &rc))
            {
                const int win_w = rc.right - rc.left;
                const int win_h = rc.bottom - rc.top;
                if (win_w >= 200 && win_h >= 200)
                {
                    D3DVIEWPORT9 vp = {};
                    IDirect3DSurface9 *pRT = nullptr;
                    D3DSURFACE_DESC rt_desc = {};
                    if (SUCCEEDED(pDevice->GetViewport(&vp)) &&
                        SUCCEEDED(pDevice->GetRenderTarget(0, &pRT)) && pRT)
                    {
                        const bool ok_desc = SUCCEEDED(pRT->GetDesc(&rt_desc));
                        pRT->Release();
                        if (ok_desc &&
                            vp.X == 0 && vp.Y == 0 &&
                            std::abs((int)vp.Width - win_w) <= 2 &&
                            std::abs((int)vp.Height - win_h) <= 2 &&
                            (int)rt_desc.Width == win_w &&
                            (int)rt_desc.Height == win_h)
                        {
                            if (!init)
                            {
                                init = true;
                                srand((unsigned int)time(NULL));
                                g_process = GetCurrentProcess();
                                g_d3d9_device = pDevice;
                                init_ui(pDevice);
                                CloseHandle(CreateThread(0, 0, (LPTHREAD_START_ROUTINE)init_hooks, 0, 0, 0));
                            }
                            if (pDevice == g_d3d9_device)
                            {
                                ImGui_ImplDX9_NewFrame();
                                imgui_new_frame();
                                ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
                            }
                        }
                    }
                }
            }
        }
    }
    return o_d3d9_end_scene(pDevice);
}

__declspec(naked) void opengl_update()
{
    if (!init)
    {
        init = true;

        srand((unsigned int)time(NULL));
        g_process = GetCurrentProcess();
        g_hwnd = WindowFromDC(wglGetCurrentDC());

        init_ui();
        CloseHandle(CreateThread(0, 0, (LPTHREAD_START_ROUTINE)init_hooks, 0, 0, 0));
    }

    ImGui_ImplOpenGL3_NewFrame();
    imgui_new_frame();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

    __asm {
        jmp [wglSwapBuffersGateway]
    }
}

struct EnumWinSearch
{
    DWORD pid = 0;
    HWND main_hwnd = NULL;
    HWND fallback_hwnd = NULL;
};

static inline BOOL CALLBACK EnumWindowsCallback(HWND handle, LPARAM lParam)
{
    EnumWinSearch *search = reinterpret_cast<EnumWinSearch *>(lParam);
    DWORD wndProcId = 0;
    GetWindowThreadProcessId(handle, &wndProcId);
    if (search->pid != wndProcId)
        return TRUE;

    if (!search->fallback_hwnd)
        search->fallback_hwnd = handle;

    if (IsWindowVisible(handle) && GetWindow(handle, GW_OWNER) == NULL)
    {
        RECT rc = {};
        if (GetClientRect(handle, &rc) && (rc.right - rc.left) >= 200 && (rc.bottom - rc.top) >= 200)
        {
            search->main_hwnd = handle;
            return FALSE;
        }
    }
    return TRUE;
}

static inline HWND GetProcessWindow()
{
    EnumWinSearch search = {};
    search.pid = GetCurrentProcessId();
    EnumWindows(EnumWindowsCallback, reinterpret_cast<LPARAM>(&search));
    g_hwnd = search.main_hwnd ? search.main_hwnd : search.fallback_hwnd;
    return g_hwnd;
}

struct D3D9PresentTargets
{
    void *device_present = nullptr;
    void *device_present_ex = nullptr;
    void *swapchain_present = nullptr;
    void *device_end_scene = nullptr;
};

static inline void extract_swapchain_present(IDirect3DDevice9 *pDevice, D3D9PresentTargets &targets)
{
    if (!pDevice || targets.swapchain_present)
        return;
    IDirect3DSwapChain9 *pSwapChain = nullptr;
    if (SUCCEEDED(pDevice->GetSwapChain(0, &pSwapChain)) && pSwapChain)
    {
        void **scvt = *reinterpret_cast<void ***>(pSwapChain);
        targets.swapchain_present = scvt[3];
        pSwapChain->Release();
    }
}

static inline bool get_d3d9_present_targets(D3D9PresentTargets &targets)
{
    HMODULE d3d9 = GetModuleHandleA("d3d9.dll");
    if (!d3d9)
        return false;

    HWND hwnd = GetProcessWindow();
    if (!hwnd)
        return false;

    Direct3DCreate9T d3d9_create = (Direct3DCreate9T)GetProcAddress(d3d9, "Direct3DCreate9");
    if (d3d9_create)
    {
        IDirect3D9 *pD3D = d3d9_create(D3D_SDK_VERSION);
        if (pD3D)
        {
            IDirect3DDevice9 *pDummyDevice = nullptr;
            D3DPRESENT_PARAMETERS d3dpp = {};
            d3dpp.Windowed = FALSE;
            d3dpp.SwapEffect = D3DSWAPEFFECT_DISCARD;
            d3dpp.hDeviceWindow = hwnd;

            HRESULT hr = pD3D->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hwnd, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &d3dpp, &pDummyDevice);
            if (FAILED(hr))
            {
                d3dpp.Windowed = TRUE;
                d3dpp.BackBufferFormat = D3DFMT_UNKNOWN;
                hr = pD3D->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hwnd, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &d3dpp, &pDummyDevice);
            }
            if (SUCCEEDED(hr) && pDummyDevice)
            {
                void **vt = *reinterpret_cast<void ***>(pDummyDevice);
                targets.device_present = vt[17];
                targets.device_end_scene = vt[42];
                extract_swapchain_present(pDummyDevice, targets);
                pDummyDevice->Release();
            }
            pD3D->Release();
        }
    }

    Direct3DCreate9ExT d3d9_create_ex = (Direct3DCreate9ExT)GetProcAddress(d3d9, "Direct3DCreate9Ex");
    if (d3d9_create_ex)
    {
        IDirect3D9Ex *pD3DEx = nullptr;
        if (SUCCEEDED(d3d9_create_ex(D3D_SDK_VERSION, &pD3DEx)) && pD3DEx)
        {
            IDirect3DDevice9Ex *pDummyEx = nullptr;
            D3DPRESENT_PARAMETERS d3dpp = {};
            d3dpp.Windowed = TRUE;
            d3dpp.SwapEffect = D3DSWAPEFFECT_DISCARD;
            d3dpp.hDeviceWindow = hwnd;
            if (SUCCEEDED(pD3DEx->CreateDeviceEx(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hwnd, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &d3dpp, nullptr, &pDummyEx)) && pDummyEx)
            {
                void **vt = *reinterpret_cast<void ***>(pDummyEx);
                if (!targets.device_present)
                    targets.device_present = vt[17];
                if (!targets.device_end_scene)
                    targets.device_end_scene = vt[42];
                targets.device_present_ex = vt[121];
                extract_swapchain_present(pDummyEx, targets);
                pDummyEx->Release();
            }
            pD3DEx->Release();
        }
    }

    return targets.swapchain_present || targets.device_present || targets.device_present_ex || targets.device_end_scene;
}

static inline uintptr_t detect_x86_prologue_len(const BYTE *p)
{
    if (!p)
        return 0;
    if (p[0] == 0x8B && p[1] == 0xFF && p[2] == 0x55 && p[3] == 0x8B && p[4] == 0xEC)
        return 5;
    if (p[0] == 0x6A && (p[2] == 0xB8 || p[2] == 0x68))
        return 7;
    if (p[0] == 0x55 && p[1] == 0x8B && p[2] == 0xEC)
    {
        if (p[3] == 0x83 && p[4] == 0xEC)
            return 6;
        if (p[3] == 0x81 && p[4] == 0xEC)
            return 9;
        if (p[3] >= 0x50 && p[3] <= 0x57 && p[4] >= 0x50 && p[4] <= 0x57)
            return 5;
    }
    return 0;
}

static inline BYTE *create_jmp_gateway(BYTE *real_target)
{
    BYTE *gw = (BYTE *)VirtualAlloc(0, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!gw)
        return nullptr;
    gw[0] = 0xE9;
    *(int32_t *)(gw + 1) = (int32_t)(real_target - (gw + 5));
    return gw;
}

static inline void install_d3d9_hook(Hook<Trampoline32> &hook, void *target, void *detour, void **gateway_out)
{
    BYTE *p = (BYTE *)target;
    if (!p)
        return;

    // Chain cleanly if an overlay or hybrid graphics shim already patched Present with EB F9 or E9 rel32.
    if (p[0] == 0xEB && p[1] == 0xF9 && p[-5] == 0xE9)
        p -= 5;

    if (p[0] == 0xE9)
    {
        BYTE *real_target = p + 5 + *(int32_t *)(p + 1);
        BYTE *gw = create_jmp_gateway(real_target);
        if (!gw)
            return;
        hook = Hook<Trampoline32>(p, (BYTE *)detour, (BYTE *)gateway_out, 5);
        hook.free_gateway = false;
        memcpy(hook.originalBytes, p, 5);
        *(uintptr_t *)gateway_out = (uintptr_t)gw;
        detour_32(p, (BYTE *)detour, 5);
        hook.enabled = true;
        return;
    }

    const uintptr_t len = detect_x86_prologue_len(p);
    if (!len)
        return;
    hook = Hook<Trampoline32>(p, (BYTE *)detour, (BYTE *)gateway_out, len);
    hook.free_gateway = false;
    hook.Enable();
}

DWORD WINAPI freedom_main(HMODULE hModule)
{
    g_module = hModule;

#ifdef FR_LOG_TO_CONSOLE
    AllocConsole();
    FILE *f;
    freopen_s(&f, "CONOUT$", "w", stdout);
    freopen_s(&f, "CONOUT$", "w", stderr);
#endif // FR_LOG_TO_CONSOLE

    SwapBuffersHook = Hook<Trampoline32>("wglSwapBuffers", "opengl32.dll", (BYTE *)opengl_update, (BYTE *)&wglSwapBuffersGateway, 5);
    SwapBuffersHook.free_gateway = false;
    SwapBuffersHook.src += 14;
    SwapBuffersHook.Enable();

    // NOTE(Ciremun): one second is enough... right?
    Sleep(1000);

    if (!init)
    {
        // NOTE(Ciremun): Compatibility Mode
        SwapBuffersHook.Disable();
        compatibility_mode = true;
        D3D9PresentTargets targets = {};
        if (get_d3d9_present_targets(targets))
        {
            g_hook_install_tick.store(GetTickCount());
            if (targets.swapchain_present)
                install_d3d9_hook(SwapBuffersHook, targets.swapchain_present, (void *)hk_d3d9_swapchain_present, (void **)&o_d3d9_swapchain_present);
            if (targets.device_present && targets.device_present != targets.swapchain_present)
            {
                Hook<Trampoline32> &dev_hook = SwapBuffersHook.enabled ? D3D9DevicePresentHook : SwapBuffersHook;
                install_d3d9_hook(dev_hook, targets.device_present, (void *)hk_d3d9_device_present, (void **)&o_d3d9_device_present);
            }
            if (targets.device_present_ex && targets.device_present_ex != targets.swapchain_present && targets.device_present_ex != targets.device_present)
                install_d3d9_hook(D3D9PresentExHook, targets.device_present_ex, (void *)hk_d3d9_device_present_ex, (void **)&o_d3d9_device_present_ex);
            if (targets.device_end_scene)
                install_d3d9_hook(D3D9EndSceneHook, targets.device_end_scene, (void *)hk_d3d9_end_scene, (void **)&o_d3d9_end_scene);
        }
    }

    return 0;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved)
{
    if (ul_reason_for_call == DLL_PROCESS_ATTACH)
    {
        g_config_path = lpReserved;
        CloseHandle(CreateThread(0, 0, (LPTHREAD_START_ROUTINE)freedom_main, hModule, 0, 0));
    }
    return TRUE;
}

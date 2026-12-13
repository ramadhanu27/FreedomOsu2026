#pragma once

#include <windows.h>

#include <thread>

#define STR_HELPER(x) #x
#define STR(x) STR_HELPER(x)

#ifndef GIT_COMMIT_HASH
#define GIT_COMMIT_HASH Release
#endif // GIT_COMMIT_HASH

#define FR_VERSION "v0.95 [FreedomOsu2026]"

extern HWND g_hwnd;
extern HMODULE g_module;
extern HANDLE g_process;

void unload_dll();

#include "lazer/features/verify_bypass.h"
#include "lazer/sharp.h"
#include "ui/debug_log.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <direct.h>
#include <errno.h>
#include <shlwapi.h>
#pragma comment(lib, "shlwapi.lib")

static std::wstring get_project_log_dir()
{
    // Coba dapatkan folder tempat freedom-lazer.dll berada
    HMODULE hMod = GetModuleHandleW(L"freedom-lazer.dll");
    wchar_t dllPath[MAX_PATH] = {0};
    DWORD len = GetModuleFileNameW(hMod, dllPath, MAX_PATH);
    if (len > 0)
    {
        PathRemoveFileSpecW(dllPath);
        std::wstring dir = dllPath;
        dir += L"\\log";
        return dir;
    }

    // Fallback: gunakan working directory proses saat ini
    wchar_t cwd[MAX_PATH] = {0};
    if (GetCurrentDirectoryW(MAX_PATH, cwd) > 0)
    {
        std::wstring dir = cwd;
        dir += L"\\log";
        return dir;
    }

    return L"log";
}

bool verify_auth_bypass_patch()
{
    uintptr_t base = (uintptr_t)GetModuleHandleW(L"osu.Game.Auth.dll");
    if (!base)
    {
        FR_ERROR("verify: osu.Game.Auth.dll tidak ditemukan di memori");
        return false;
    }

    // Tentukan folder log di samping freedom-lazer.dll (folder project)
    std::wstring logDir = get_project_log_dir();
    if (!CreateDirectoryW(logDir.c_str(), NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
    {
        FR_ERROR("verify: gagal buat folder log: %s", logDir.c_str());
    }

    // Cari lokasi metadata tempat RVA method 0x060005c2 disimpan
    uint32_t *rva_ptr = token_to_rva(base, 0x060005c2);
    if (!rva_ptr)
    {
        FR_ERROR("verify: token_to_rva(0x060005c2) gagal");
        return false;
    }

    // Baca RVA yang disimpan di metadata (harusnya new RVA jika patch berhasil)
    uint32_t stored_rva = *rva_ptr;

    // Alamat method body baru di memori
    uintptr_t method_body_addr = base + stored_rva;

    // Baca 2 bytes pertama (tiny header + ret)
    uint8_t header[2] = {0, 0};
    memcpy(header, (void*)method_body_addr, sizeof(header));

    bool ok = (header[0] == 0x06 && header[1] == 0x2A);

    // Log ke console/debug via FR_INFO/FR_ERROR
    FR_INFO("verify: osu.Game.Auth.dll base = 0x%p", (void*)base);
    FR_INFO("verify: metadata RVA ptr = 0x%p, stored RVA = 0x%08X", (void*)rva_ptr, stored_rva);
    FR_INFO("verify: method body addr = 0x%p", (void*)method_body_addr);
    FR_INFO("verify: method body bytes = %02X %02X", header[0], header[1]);
    FR_INFO("verify: auth loader bypass = %s", ok ? "AKTIF (ret)" : "TIDAK AKTIF");

    // Tulis ke file log/debug.txt di folder project
    std::wstring logFile = logDir + L"\\debug.txt";
    std::ofstream log_file(logFile, std::ios::app);
    if (log_file.is_open())
    {
        log_file << "[verify] osu.Game.Auth.dll base = 0x" << std::hex << base << std::endl;
        log_file << "[verify] metadata RVA ptr = 0x" << (uintptr_t)rva_ptr << ", stored RVA = 0x" << stored_rva << std::endl;
        log_file << "[verify] method body addr = 0x" << method_body_addr << std::endl;
        log_file << "[verify] method body bytes = " << (int)header[0] << " " << (int)header[1] << std::endl;
        log_file << "[verify] auth loader bypass = " << (ok ? "AKTIF (ret)" : "TIDAK AKTIF") << std::endl;
        log_file << "----------------------------------------" << std::endl;
        log_file.close();
    }
    else
    {
        FR_ERROR("verify: gagal buka file log untuk ditulis: %s", logFile.c_str());
    }

    return ok;
}

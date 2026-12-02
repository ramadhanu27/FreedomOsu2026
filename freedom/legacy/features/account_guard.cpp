#include "legacy/features/account_guard.h"
#include "legacy/scan.h"

#include <windows.h>
#include <winhttp.h>
#include <cstdio>
#include <cstring>
#include <thread>

bool account_guard_multi_detected = false;
BanchoStatus account_bancho_status = BanchoStatus::Unknown;
char account_bancho_status_text[128] = "Belum dicek";
char account_manual_username[32] = {0};
char account_public_ip[64] = "Belum dicek";
char account_device_info[160] = "Memuat...";

static bool device_info_loaded = false;
static bool ip_check_started = false;

static std::vector<AccountRecord> account_records;
static bool history_loaded = false;
static std::string last_checked_client_id;
static std::string last_checked_username;

static std::string get_history_path(const char *ini_path)
{
    if (!ini_path || !ini_path[0])
        return "accounts_history.txt";

    std::string path(ini_path);
    size_t pos = path.find_last_of("\\/");
    if (pos != std::string::npos)
        return path.substr(0, pos + 1) + "accounts_history.txt";

    return "accounts_history.txt";
}

static void load_history(const std::string &history_path)
{
    account_records.clear();
    FILE *f = fopen(history_path.c_str(), "r");
    if (!f)
    {
        history_loaded = true;
        return;
    }

    char line[256];
    while (fgets(line, sizeof(line), f))
    {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';

        char *sep = strchr(line, '|');
        if (!sep)
            continue;

        *sep = '\0';
        std::string cid(line);
        std::string uname(sep + 1);
        if (!cid.empty())
            account_records.push_back({ cid, uname });
    }

    fclose(f);
    history_loaded = true;
}

static void append_history(const std::string &history_path, const std::string &cid, const std::string &uname)
{
    FILE *f = fopen(history_path.c_str(), "a");
    if (!f)
        return;
    fprintf(f, "%s|%s\n", cid.c_str(), uname.c_str());
    fclose(f);
}

static void evaluate_multi_account()
{
    account_guard_multi_detected = false;
    for (size_t i = 0; i < account_records.size(); ++i)
    {
        const auto &a = account_records[i];
        if (a.username.empty() || a.username == "(unknown)")
            continue;

        for (size_t j = i + 1; j < account_records.size(); ++j)
        {
            const auto &b = account_records[j];
            if (b.username.empty() || b.username == "(unknown)")
                continue;

            if (a.client_id == b.client_id && a.username != b.username)
            {
                account_guard_multi_detected = true;
                return;
            }
        }
    }
}

void update_account_guard(const char *ini_path)
{
    if (!device_info_loaded)
        refresh_device_info();

    if (!ip_check_started)
    {
        ip_check_started = true;
        check_public_ip_async();
    }

    std::string history_path = get_history_path(ini_path);
    if (!history_loaded)
    {
        load_history(history_path);
        evaluate_multi_account();
    }

    if (osu_client_id[0] == '\0')
        return;

    std::string cid(osu_client_id);
    std::string uname = (osu_username[0] != '\0') ? std::string(osu_username) : std::string("(unknown)");

    if (cid == last_checked_client_id && uname == last_checked_username)
        return;

    last_checked_client_id = cid;
    last_checked_username = uname;

    bool exists = false;
    for (const auto &rec : account_records)
    {
        if (rec.client_id == cid && rec.username == uname)
        {
            exists = true;
            break;
        }
    }

    if (!exists)
    {
        account_records.push_back({ cid, uname });
        append_history(history_path, cid, uname);
    }

    evaluate_multi_account();
}

void clear_account_guard_history(const char *ini_path)
{
    std::string history_path = get_history_path(ini_path);
    FILE *f = fopen(history_path.c_str(), "w");
    if (f)
        fclose(f);

    account_records.clear();
    account_guard_multi_detected = false;
    last_checked_client_id.clear();
    last_checked_username.clear();
}

const std::vector<AccountRecord> &get_account_guard_records()
{
    return account_records;
}

static std::wstring build_user_path_w(const char *username)
{
    std::wstring path = L"/users/";
    for (const unsigned char *p = (const unsigned char *)username; *p; ++p)
    {
        unsigned char c = *p;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')
        {
            path.push_back((wchar_t)c);
        }
        else
        {
            wchar_t hex[4];
            swprintf(hex, 4, L"%%%02X", c);
            path += hex;
        }
    }
    return path;
}

void check_bancho_account_status_async(const char *username, const char *ini_path)
{
    if (!username || !username[0])
    {
        account_bancho_status = BanchoStatus::Error;
        snprintf(account_bancho_status_text, sizeof(account_bancho_status_text), "Isi username dulu");
        return;
    }

    std::string uname(username);
    if (osu_client_id[0] != '\0')
    {
        std::string cid(osu_client_id);
        std::string history_path = get_history_path(ini_path);
        bool exists = false;
        for (const auto &rec : account_records)
        {
            if (rec.client_id == cid && rec.username == uname)
            {
                exists = true;
                break;
            }
        }
        if (!exists)
        {
            account_records.push_back({ cid, uname });
            append_history(history_path, cid, uname);
            evaluate_multi_account();
        }
    }

    account_bancho_status = BanchoStatus::Checking;
    snprintf(account_bancho_status_text, sizeof(account_bancho_status_text), "Mengecek ke osu.ppy.sh...");

    std::thread([uname]() {
        HINTERNET hSession = WinHttpOpen(L"Freedom/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!hSession)
        {
            account_bancho_status = BanchoStatus::Error;
            snprintf(account_bancho_status_text, sizeof(account_bancho_status_text), "Gagal inisialisasi WinHTTP");
            return;
        }

        HINTERNET hConnect = WinHttpConnect(hSession, L"osu.ppy.sh", INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (!hConnect)
        {
            WinHttpCloseHandle(hSession);
            account_bancho_status = BanchoStatus::Error;
            snprintf(account_bancho_status_text, sizeof(account_bancho_status_text), "Gagal terhubung ke osu.ppy.sh");
            return;
        }

        std::wstring path = build_user_path_w(uname.c_str());
        HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path.c_str(), NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (!hRequest)
        {
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            account_bancho_status = BanchoStatus::Error;
            snprintf(account_bancho_status_text, sizeof(account_bancho_status_text), "Gagal membuat request");
            return;
        }

        BOOL sent = WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
        if (sent && WinHttpReceiveResponse(hRequest, NULL))
        {
            DWORD status_code = 0;
            DWORD size = sizeof(status_code);
            if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &size, WINHTTP_NO_HEADER_INDEX))
            {
                if (status_code == 200)
                {
                    account_bancho_status = BanchoStatus::Normal;
                    snprintf(account_bancho_status_text, sizeof(account_bancho_status_text), "Normal / Publik (HTTP 200)");
                }
                else if (status_code == 404)
                {
                    account_bancho_status = BanchoStatus::Restricted;
                    snprintf(account_bancho_status_text, sizeof(account_bancho_status_text), "TERKENA RESTRICT / 404 (HTTP 404)");
                }
                else
                {
                    account_bancho_status = BanchoStatus::Error;
                    snprintf(account_bancho_status_text, sizeof(account_bancho_status_text), "Status tidak pasti (HTTP %lu)", status_code);
                }
            }
            else
            {
                account_bancho_status = BanchoStatus::Error;
                snprintf(account_bancho_status_text, sizeof(account_bancho_status_text), "Gagal membaca status HTTP");
            }
        }
        else
        {
            account_bancho_status = BanchoStatus::Error;
            snprintf(account_bancho_status_text, sizeof(account_bancho_status_text), "Request gagal / timeout");
        }

        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
    }).detach();
}

void refresh_device_info()
{
    char comp_name[64] = "Unknown";
    DWORD comp_len = sizeof(comp_name);
    GetComputerNameA(comp_name, &comp_len);

    SYSTEM_INFO sys_info = {};
    GetNativeSystemInfo(&sys_info);

    MEMORYSTATUSEX mem_status = {};
    mem_status.dwLength = sizeof(mem_status);
    GlobalMemoryStatusEx(&mem_status);
    unsigned long ram_gb = (unsigned long)((mem_status.ullTotalPhys + (1024ULL * 1024ULL * 512ULL)) / (1024ULL * 1024ULL * 1024ULL));

    int scr_w = GetSystemMetrics(SM_CXSCREEN);
    int scr_h = GetSystemMetrics(SM_CYSCREEN);

    snprintf(account_device_info, sizeof(account_device_info), "%s | %lu Cores | %lu GB RAM | %dx%d",
             comp_name, (unsigned long)sys_info.dwNumberOfProcessors, ram_gb, scr_w, scr_h);
    device_info_loaded = true;
}

void check_public_ip_async()
{
    snprintf(account_public_ip, sizeof(account_public_ip), "Mengecek IP...");

    std::thread([]() {
        HINTERNET hSession = WinHttpOpen(L"Freedom/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!hSession)
        {
            snprintf(account_public_ip, sizeof(account_public_ip), "Gagal init WinHTTP");
            return;
        }

        HINTERNET hConnect = WinHttpConnect(hSession, L"api.ipify.org", INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (!hConnect)
        {
            WinHttpCloseHandle(hSession);
            snprintf(account_public_ip, sizeof(account_public_ip), "Gagal konek ipify");
            return;
        }

        HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", L"/", NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (!hRequest)
        {
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            snprintf(account_public_ip, sizeof(account_public_ip), "Gagal buat request");
            return;
        }

        BOOL sent = WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
        if (sent && WinHttpReceiveResponse(hRequest, NULL))
        {
            char buf[64] = {0};
            DWORD bytes_read = 0;
            if (WinHttpReadData(hRequest, buf, sizeof(buf) - 1, &bytes_read) && bytes_read > 0)
            {
                buf[bytes_read] = '\0';
                while (bytes_read > 0 && (buf[bytes_read - 1] == '\n' || buf[bytes_read - 1] == '\r' || buf[bytes_read - 1] == ' '))
                    buf[--bytes_read] = '\0';
                snprintf(account_public_ip, sizeof(account_public_ip), "%s", buf);
            }
            else
            {
                snprintf(account_public_ip, sizeof(account_public_ip), "IP tidak terbaca");
            }
        }
        else
        {
            snprintf(account_public_ip, sizeof(account_public_ip), "Gagal cek IP");
        }

        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
    }).detach();
}

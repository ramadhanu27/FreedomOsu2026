#pragma once

#include <string>
#include <vector>

struct AccountRecord
{
    std::string client_id;
    std::string username;
};

enum class BanchoStatus
{
    Unknown = 0,
    Checking,
    Normal,
    Restricted,
    Error
};

extern bool account_guard_multi_detected;
extern BanchoStatus account_bancho_status;
extern char account_bancho_status_text[128];
extern char account_manual_username[32];
extern char account_public_ip[64];
extern char account_device_info[160];

void update_account_guard(const char *ini_path);
void clear_account_guard_history(const char *ini_path);
const std::vector<AccountRecord> &get_account_guard_records();
void check_bancho_account_status_async(const char *username, const char *ini_path);
void check_public_ip_async();
void refresh_device_info();

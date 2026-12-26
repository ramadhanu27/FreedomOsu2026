#include "lazer/features/bypass_auth.h"
#include "lazer/sharp.h"
#include "memory.h"
#include "ui/debug_log.h"

#include <cstring>

bool init_bypass_auth(uintptr_t auth_base)
{
    if (!auth_base)
        return false;

    bool ok = true;

    // osu.Game.Auth.Loader.\u0006 (0x060005c2) -> ret
    // Neutralisasi method loader yang di-obfusasi yang dipanggil saat startup
    {
        uint8_t methodBody[] = {
            0x06, // tiny header: code_size = 1, format = tiny
            0x2A  // ret
        };
        if (!patch_managed_method(auth_base, 0x060005c2, methodBody, sizeof(methodBody), "bypass_auth_loader_call"))
        {
            FR_ERROR("bypass_auth: gagal patch Loader.\u0006 (0x060005c2)");
            ok = false;
        }
        else
        {
            FR_INFO("bypass_auth: Loader.\u0006 (0x060005c2) di-patch ke ret");
        }
    }

    // osu.Game.Auth.Loader.Dispose (0x060005c3) -> ret
    // Neutralisasi method Dispose yang juga memanggil helper obfuscation
    {
        uint8_t methodBody[] = {
            0x06,
            0x2A
        };
        if (!patch_managed_method(auth_base, 0x060005c3, methodBody, sizeof(methodBody), "bypass_auth_loader_dispose"))
        {
            FR_ERROR("bypass_auth: gagal patch Loader.Dispose (0x060005c3)");
            ok = false;
        }
        else
        {
            FR_INFO("bypass_auth: Loader.Dispose (0x060005c3) di-patch ke ret");
        }
    }

    return ok;
}

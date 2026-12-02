#pragma once

#include "memory.h"

#include "ui/debug_log.h"

#include "lazer/signatures.h"
#include "lazer/features/difficulty.h"
#include "lazer/features/timewarp.h"
#include "lazer/features/relax.h"
#include "lazer/features/aimbot.h"
#include "lazer/events/beatmap_changed.h"
#include "lazer/events/exception_submit.h"

void init_hooks();

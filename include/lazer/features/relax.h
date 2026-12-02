#pragma once

#include <stdint.h>
#include <inttypes.h>

#include "ui/config.h"
#include "lazer/sharp.h"

extern bool relax_found;

bool init_relax(uintptr_t ruleset_base);

#pragma once

#include <stdint.h>
#include <inttypes.h>

#include "ui/config.h"
#include "lazer/sharp.h"

extern bool timewarp_found;
extern double cfg_timewarp_rate_lazer;

bool init_timewarp(uintptr_t base);

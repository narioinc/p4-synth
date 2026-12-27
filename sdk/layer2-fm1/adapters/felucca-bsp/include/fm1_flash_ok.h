#pragma once
#include <stdint.h>

/* On P4-1 Synth, FM-1 persistent storage is backed by the dedicated 1 MB fm1_stor partition. */
#define FM1B_FLASH_JEDEC_OK(id) ((void)(id), 1)

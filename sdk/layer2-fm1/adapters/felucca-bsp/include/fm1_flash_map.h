#pragma once
#include <stdint.h>

/* Universal FM-1 flash region constants (matches 1 MB fm1_stor partition) */
#define FL_JEDEC_OK(id)  ((id) != 0u && (id) != 0xFFFFFFu)
#define FL_OTA           0x000BB000u
#define FL_OTA_SECTORS   5u
#define FL_APP_LO        0x00002000u
#define FL_APP_HI        0x00097000u

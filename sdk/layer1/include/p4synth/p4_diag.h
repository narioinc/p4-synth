#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_diag.h
 * @brief Lightweight USB-Serial live diagnostics & microSD directory inspector for p4-tools.
 *
 * Started automatically by p4synth_init(). Listens non-intrusively on console stdin for:
 *   - "P4DIAG?"         -> emits @@P4DIAG:{...} JSON (firmware, DSP CPU, RAM, NVS, SD, OTA slots)
 *   - "P4SDLS:<path>"   -> emits @@P4SDLS:{...} JSON listing /sdcard/<path> entries
 *   - "P4REBOOT"        -> performs clean p4_ota_reboot()
 */
esp_err_t p4_diag_start(void);

#ifdef __cplusplus
}
#endif

---
sidebar_position: 4
title: p4-port v2 CLI & Auto-Build Engine
---

# `p4-port v2` Universal Porting Engine (`tools/p4-port/p4_port.py`)

`p4-port v2` is the single-command CLI that turns **any unmodified M-VAVE FM-1 repository** into a flashable ESP32-P4 firmware image in `.p4-port-build/` without touching a single byte of the upstream repo.

## CLI Reference

```bash
# 1. Detect adapter family (felucca-bsp, sloop3-hal, fm1-open)
python3 tools/p4-port/p4_port.py detect <github-url-or-local-path>

# 2. Cross-compile unmodified FM-1 firmware to ESP32-P4 RISC-V
python3 tools/p4-port/p4_port.py build <github-url-or-local-path>

# 3. Cross-compile AND flash directly to Waveshare ESP32-P4
python3 tools/p4-port/p4_port.py build <github-url-or-local-path> --flash /dev/ttyACM1

# 4. Override adapter family manually
python3 tools/p4-port/p4_port.py build ./my-fm1-repo --adapter felucca-bsp --flash /dev/ttyACM1
```

## How `p4-port v2` Eliminates Per-Firmware Maintenance

### 1. Dynamic Upstream Asset Generator Execution (`run_upstream_generators`)
Instead of hardcoding every fork's font/icon/drum-map scripts, `p4-port v2` dynamically imports the upstream repository's own `tools/build.py` in a Python subprocess, redirects `mod.GEN` and `mod.OUT` into `.p4-port-build/projects/<app>/gen/`, and invokes `mod.generate()` directly.

### 2. Per-File Symlink Overlay (`virt/src` + `virt/hal`)
Creates a real directory `virt/src/` with symlinks to every upstream file in `firmware/src/`, paired with `virt/hal -> sdk/layer2-fm1/adapters/felucca-bsp/include`. Relative includes like `#include "../hal/fm1_usb.h"` transparently resolve to our pure-C99 P4 shims.

### 3. Automatic Linker Fragment Discovery (`write_auto_lf`)
Scans every `.c` and `.h` file in the upstream repository for `__attribute__((...section("NAME")...))`, filters out standard ELF sections, and automatically generates `p4_felucca.lf` or `p4_sloop3.lf` — routing custom code sections (`*text*`, `tw_xt*`, `.xtext*`) to `flash_text` and custom data/BSS pools (`.low*`, `.pool*`, `.bootbss*`) safely into RAM.

### 4. Zero-Edit Entry Wrapper
- For `felucca-bsp`: `felucca_p4_wrap.c` namespaces bare-metal `libc.c` (`#define memcpy felucca_memcpy`, `memcmp`, `memset`) before `#include "felucca.c"` and runs `fm1_main()` on Core 0.
- For `sloop3-hal`: compiles upstream `fw/main.c` with `-DHOST -Dapp_main=fm1_target_main -include p4_sloop3_compat.h` and invokes `fm1_target_main(0)` on Core 0.

---
sidebar_position: 4
title: p4-port v2 CLI & 3-Tier Auto-Build Engine
---

# `p4-port v2` 3-Tier Universal Porting Engine (`tools/p4-port/p4_port.py`)

`p4-port v2` is the single-command CLI that turns **any unmodified M-VAVE FM-1 repository** (or universal `.wasm`/`.aot` build) into a flashable ESP32-P4 firmware image in `.p4-port-build/` without touching a single byte of the upstream repo.

---

## 3-Tier Porting Strategy

When you run `detect` or `build`, `p4-port` explicitly reports which Layer 2 porting tier is selected:

1. **Level 2 — Portable Host (`fm1-base`, `sloop3-hal`)**: Preferred native RISC-V compilation against clean portable host APIs (`app/fm1.toml` or `hal/fm1/`).
2. **Level 1 — BSP Shim (`felucca-bsp`, `fm1-open`)**: Native RISC-V compilation against pure-C99 bare-metal JieLi BSP shims (`fm1_*.h` or `fm1_engine_control.h`).
3. **Level 3 — WAMR AOT Catch-All (`wasm-vibe`)**: Universal WebAssembly Flash-XIP AOT host (`sdk/layer2-fm1/adapters/wasm-vibe/vibe_wasm_p4.c`). Used **only with user consent**:
   - In an **interactive terminal**, if neither Level 2 nor Level 1 matches (or a native build fails), `p4-port` pauses and asks:
     `Proceed with Level 3 (WAMR) fallback for '<app>'? [y/N]:`
   - In **non-interactive / CI scripts**, pass `--allow-wasm` to auto-approve Level 3 or `--no-wasm` to strictly enforce native Level 1/2 builds only.

---

## CLI Reference

```bash
# 1. List all adapters and their Layer 2 porting tier (Level 2 / Level 1 / Level 3)
python3 tools/p4-port/p4_port.py list-adapters

# 2. Detect adapter family AND porting tier before building
python3 tools/p4-port/p4_port.py detect <github-url-or-local-path>

# 3. Cross-compile unmodified FM-1 firmware to ESP32-P4 RISC-V
#    (prompts before falling back to Level 3 WAMR if Level 1/2 are unavailable)
python3 tools/p4-port/p4_port.py build <github-url-or-local-path>

# 4. Cross-compile AND flash directly to Waveshare ESP32-P4
python3 tools/p4-port/p4_port.py build <github-url-or-local-path> --flash /dev/ttyACM0

# 5. Override adapter family manually
python3 tools/p4-port/p4_port.py build ./my-fm1-repo --adapter felucca-bsp --flash /dev/ttyACM0

# 6. Non-interactive Level 3 WAMR opt-in (auto-fallback or direct .wasm/.aot)
python3 tools/p4-port/p4_port.py build <github-url> --allow-wasm
python3 tools/p4-port/p4_port.py build ./synth.wasm --fw-id my_synth --flash /dev/ttyACM0

# 7. Strict native-only mode (never prompt or fall back to Level 3 WAMR)
python3 tools/p4-port/p4_port.py build <github-url> --no-wasm
```

### `build` Flags

| Flag | Default | Description |
| :--- | :--- | :--- |
| `--adapter` | `auto` | Force a specific adapter: `auto`, `fm1-base`, `sloop3-hal`, `felucca-bsp`, `fm1-open`, `wasm-vibe`. |
| `--allow-wasm` | `false` | Automatically fall back to **Level 3 (WAMR)** without prompting when Level 1/2 are unavailable or fail. |
| `--no-wasm` | `false` | Disable both interactive prompting and Level 3 WAMR fallback (strict native-only CI mode). |
| `--wasm <path/url>` | `None` | Explicit `.wasm` or `.aot` file/URL for Level 3 WAMR builds. |
| `--fw-id <id>` | `""` | Firmware Hub ID used for Level 3 universal `.wasm` lookup and app naming. |
| `--flash, -p <port>` | `None` | Flash the compiled ESP32-P4 firmware immediately to `<port>` (e.g. `/dev/ttyACM0`). |

---

## How `p4-port v2` Eliminates Per-Firmware Maintenance

### 1. Dynamic Upstream Asset Generator Execution (`run_upstream_generators`)
Instead of hardcoding every fork's font/icon/drum-map scripts, `p4-port v2` dynamically imports the upstream repository's own `tools/build.py` in a Python subprocess, redirects `mod.GEN` and `mod.OUT` into `.p4-port-build/projects/<app>/gen/`, and invokes `mod.generate()` directly.

### 2. Per-File Symlink Overlay (`virt/src` + `virt/hal`)
Creates a real directory `virt/src/` with symlinks to every upstream file in `firmware/src/`, paired with `virt/hal -> sdk/layer2-fm1/adapters/felucca-bsp/include`. Relative includes like `#include "../hal/fm1_usb.h"` transparently resolve to our pure-C99 P4 shims.

### 3. Automatic Linker Fragment Discovery (`write_auto_lf`)
Scans every `.c` and `.h` file in the upstream repository for `__attribute__((...section("NAME")...))`, filters out standard ELF sections, and automatically generates `p4_felucca.lf` or `p4_sloop3.lf` — routing custom code sections (`*text*`, `tw_xt*`, `.xtext*`) to `flash_text` and custom data/BSS pools (`.low*`, `.pool*`, `.bootbss*`) safely into 32 MB PSRAM (`extern_ram`).

### 4. Zero-Edit Entry Wrapper
- For `felucca-bsp`: `felucca_p4_wrap.c` namespaces bare-metal `libc.c` (`#define memcpy felucca_memcpy`, `memcmp`, `memset`) before `#include "felucca.c"` and runs `fm1_main()` on Core 0.
- For `sloop3-hal`: compiles upstream `fw/main.c` with `-DHOST -Dapp_main=fm1_target_main -include p4_sloop3_compat.h` and invokes `fm1_target_main(0)` on Core 0.
- For `wasm-vibe` (Level 3): compiles the `.wasm` module with `wamrc --xip` into Flash-XIP AOT code and mounts it inside `vibe_wasm_p4.c` backed by `fm1_virt` and Layer 1 audio/display.

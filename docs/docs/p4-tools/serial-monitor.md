---
id: serial-monitor
title: Live Serial Monitor & Crash Decoder
sidebar_label: Serial Monitor
---

# Live Serial Monitor & Crash Decoder

The **Serial Monitor** streams 115200-baud UART0 logs from your P4-1 Synth with automatic log-level coloring and instant crash/panic highlighting.

![p4-tools Live Serial Monitor](/img/p4-tools/p4-tools-monitor.png)

## Features
- **Severity Highlighting**: Automatically color-codes `I (...)` (info), `W (...)` (warning), `E (...)` (error), and highlights **`Guru Meditation`**, **`assert failed`**, **`Backtrace:`**, **`abort()`**, and **`task_wdt`** lines in red.
- **Live Filter**: Type any ESP-IDF log tag (e.g. `p4_ota`, `p4_audio`, `p4_sdio_link`, `p4_diag`) in **Filter logs…** to narrow output in real time.
- **Copy Report**: Click **Copy Report** to copy the captured log buffer to your clipboard for bug reports or troubleshooting.

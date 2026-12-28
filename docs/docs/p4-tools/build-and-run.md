---
id: build-and-run
title: Building & Running p4-tools Locally
sidebar_label: Build & Run Locally
---

# Building & Running `p4-tools` Locally

Pre-built installers are published on [GitHub Releases](https://github.com/narioinc/p4-synth/releases), or you can compile `p4-tools` directly from source in `tools/p4-tools/`.

## Prerequisites

- **Rust** (`1.93+` via [rustup.rs](https://rustup.rs))
- **Node.js** (`20+` for building the Vite + TypeScript UI bundle)
- **Linux only** (for the Tauri v2 desktop window):
  ```bash
  sudo apt update
  sudo apt install -y libwebkit2gtk-4.1-dev libappindicator3-dev librsvg2-dev patchelf libudev-dev
  ```
- **macOS**: Xcode Command Line Tools (`xcode-select --install`)
- **Windows**: Visual Studio C++ Build Tools + WebView2 (pre-installed on Windows 11)

---

## 1. Build the Frontend UI Bundle

```bash
cd tools/p4-tools/ui
npm install
npm run build
```

This compiles the TypeScript UI into `tools/p4-tools/ui/dist/`.

---

## 2. Build & Run the Standalone Desktop Executable

`tools/p4-tools/src-tauri/Cargo.toml` enables Tauri's `custom-protocol` feature by default, so `cargo build --release` produces a **single self-contained executable** with the UI embedded inside (no `localhost` server or `tauri-cli` required):

```bash
cd tools/p4-tools/src-tauri
cargo build --release
```

Run the compiled executable directly:
- **Linux**: `./target/release/p4-tools-desktop`
- **macOS**: `./target/release/p4-tools-desktop`
- **Windows**: `.\target\release\p4-tools-desktop.exe`

### Optional: Package OS Installers (`.deb`, `.AppImage`, `.dmg`, `.msi`)
If you want to generate native installers locally with `tauri-cli`, install it with `--locked`:
```bash
cargo install tauri-cli --version "^2" --locked
cd tools/p4-tools/src-tauri
cargo tauri build
```

---

## 3. Build & Run the Headless CLI Executable

The pure-Rust CLI needs **no WebKitGTK or Node.js** and builds in ~20 seconds:

```bash
cd tools/p4-tools
cargo build --release -p p4-tools-cli
./target/release/p4-tools detect
```

> **Linux USB Permissions**: If `/dev/ttyACM*` returns `Permission denied`, add your user to the `dialout` group once and re-login:
> ```bash
> sudo usermod -aG dialout $USER
> ```

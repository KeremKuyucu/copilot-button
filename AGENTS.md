# AGENTS.md

Guidance for AI coding agents and contributors working in **Copilot Button**.

## Overview & Stack

**Copilot Button** is a lightweight, single-executable Windows 10/11 (64-bit) tray utility (GPL-3.0) that intercepts the laptop Copilot key (`LWin + LShift + F23`) and maps 1–4 taps and press-and-hold (including Push-to-Talk) to audio, media, lock-screen, or app-launch actions without leaking `Win`/`Shift` to the Start Menu.

- **Language & Subsystem:** C++20 (`UNICODE`, `_UNICODE`, `WIN32_LEAN_AND_MEAN`), Win32 GUI subsystem (no console window).
- **Platform APIs:** Win32 low-level keyboard hook & `SendInput`, Windows Core Audio COM, C++/WinRT GSMTC media control, GDI/GDI+/DWM overlays, UI Automation taskbar probing, Shell tray/AppBar APIs, Registry/Start Menu shortcuts, and Task Scheduler.
- **Toolchain:** MSYS2 MinGW-w64 UCRT64 (`g++` 11+ / C++20, `windres`, `cppwinrt`, CMake 3.20+, Ninja). `CMakeLists.txt` enforces GNU/MinGW and rejects other compilers.

## Build & Release

Build output is always written to the repository root as `CopilotButton.exe`.

- **MinGW Direct Build (Local):**
  ```cmd
  scripts\build.bat
  ```
- **CMake + Ninja (MSYS2 UCRT64 — matches CI; see `.github/workflows/ci.yml` for required packages):**
  ```bash
  cmake -B build -S . -DCMAKE_BUILD_TYPE=Release -G "Ninja"
  cmake --build build --config Release --parallel
  ```
- **Versioning & Release:** Run `scripts\bump-version.bat <X.Y.Z>` to update version metadata across `resources/app.rc`, `resources/app.manifest`, `src/AppRegister.cpp`, and `README.md`, commit, tag `v<X.Y.Z>`, and push. Pushing a `v*` tag triggers `.github/workflows/release.yml`, which calls `.github/workflows/ci.yml` first, verifies version consistency, generates optional Gemini release notes, signs `CopilotButton.exe` via `$RUNNER_TEMP\signing.pfx`, generates `SHA256SUMS.txt`, and publishes the GitHub Release.

## Architecture & Module Map

| File(s) | Responsibility |
|---|---|
| `include/Config.hpp` | Defines available actions and all compile-time user configuration settings. |
| `src/main.cpp` | Entry point handling CLI flags (`--version`, `--uninstall`, `--portable`), single-instance/relocation flow, STA COM setup, UIPI filters, and the hidden host window message loop. |
| `include/KeyHookLogic.hpp`, `src/KeyHookLogic.cpp` | Pure, Win32-free Copilot key state machine (anti-leak transitions, `VK_PACKET` guard, atomic early-flush, stuck-modifier recovery, tap/hold/PTT logic). |
| `include/KeyHook.hpp`, `src/KeyHook.cpp` | `WH_KEYBOARD_LL` Win32 adapter that translates hook/timer events to `KeyHookLogic`, injects tagged `SendInput` batches, and notifies `onPttChanged`. |
| `include/Actions.hpp`, `src/Actions.cpp` | Dispatches configured actions to audio, system lock, or custom app launch, applies PTT state changes (`HandlePttStateChanged`), and shows action toast feedback. |
| `include/Audio.hpp`, `src/Audio.cpp` | Controls mic/master mute and deafen states via Core Audio, sends media keys, plays feedback sounds, and listens for external audio/device changes. |
| `include/MediaTracker.hpp`, `src/MediaTracker.cpp` | Tracks active Windows SMTC media sessions and album art on background threads and exposes direct SMTC transport control. |
| `include/Osd.hpp`, `src/Osd.cpp` | Renders the click-through action toast and interactive taskbar-aware media card, adapting layout or hiding around fullscreen apps and taskbar items. |
| `include/MicOverlay.hpp`, `src/MicOverlay.cpp` | Displays a persistent, click-through, DPI-aware `MICROPHONE MUTED` badge while the microphone is muted. |
| `include/Tray.hpp`, `src/Tray.cpp` | Manages the system tray icon, `TaskbarCreated` recovery, and right-click exit menu. |
| `include/AppRegister.hpp`, `src/AppRegister.cpp` | Handles portable detection, self-relocation, Windows app/Start Menu/Uninstall registration, Task Scheduler auto-start, and uninstallation. |
| `resources/` | Application icon, Win32 version/manifest resource script, and elevation/DPI manifest. |
| `scripts/` | Local MinGW build script, version-bump/tag-push script, and Copilot key timing probe. |
| `tests/KeyHookTests.cpp` | Standalone CTest unit tests for `KeyHookLogic` (no Win32 hook/UI dependencies). |
| `.github/` | Reusable CI and release workflows, release-note generator script, and release template. |

## Critical Invariants & Gotchas

- **Compile-Time Config Only:** All user settings live in `include/Config.hpp`; do not add an external `config.ini`.
- **Dual Build Lists:** Adding a `.cpp` source file requires updating **both** `CMakeLists.txt` and `scripts/build.bat`.
- **Keyboard Hook (`KeyHook.cpp`, `KeyHookLogic.cpp`):**
  - **Self-Injection Guard:** Tag every `SendInput` call inside `KeyHook.cpp` with `MAGIC_INJECTED_TAG` in `dwExtraInfo`; `KeyHookLogic::IsOurInjectedKey` passes tagged events straight through so synthetic keys never recurse.
  - **`VK_PACKET` Guard:** `KeyHookLogic::IsCopilotKey()` must reject `VK_PACKET` — Unicode injectors (e.g., RDP) place `'n'` in `scanCode`, colliding with the Copilot scan code.
  - **Decoupled PTT & Responsiveness:** `KeyHook` / `KeyHookLogic` must stay decoupled from `Audio.hpp` and `Osd.hpp` (route PTT changes via `onPttChanged` -> `HandlePttStateChanged`). `KeyHook::Uninstall()` / `ResetOnUninstall()` must silently re-mute the mic if Push-to-Talk is active. Never run blocking I/O, sleeps, or synchronous WinRT `.get()` calls inside `LowLevelProc` or Windows will silently unhook it.
- **Media Control & State (`Audio.cpp`, `MediaTracker.cpp`):**
  - `SendMediaKey` must try direct SMTC control (`MediaTracker::TrySendMediaCommand`) first and fall back to `SendInput` only when no active SMTC session handles it.
  - Clear current track metadata and pending thumbnail state on `Stopped`/`Closed`, empty titles, or failed property fetches so the media OSD never shows stale track info.
- **Threading & COM Apartments:**
  - The main UI thread runs COM **STA**; `MediaTracker` worker/thumbnail threads run WinRT **MTA**; `OsdManager`'s taskbar probe thread runs COM **MTA**.
  - Core Audio callbacks run on audio RPC threads and must never touch Win32 UI directly — marshal background notifications to the host window via `PostMessageW`.
- **Elevation, UIPI & Auto-Start:**
  - `resources/app.manifest` requires `requireAdministrator` so the keyboard hook works over elevated windows and anti-cheat games.
  - Because `explorer.exe` runs at Medium Integrity, any window message expected from Explorer must be allowlisted via `ChangeWindowMessageFilter` / `ChangeWindowMessageFilterEx` in `src/main.cpp`.
  - Explorer ignores `HKCU\...\Run` for elevated binaries at logon; auto-start must use Windows Task Scheduler (`/rl highest`) instead of the `Run` key.
- **Local Testing Hazard (Self-Relocation):**
  - Without portable mode (`--portable`, `/portable`, or a sibling `portable.flag`), launching terminates existing instances, copies the binary to `%LOCALAPPDATA%\CopilotButton\`, modifies Task Scheduler/Registry/Start Menu, and **deletes the original `.exe`**. Always launch local builds as `CopilotButton.exe --portable`.
- **GDI & Overlay Hygiene:**
  - Restore previous GDI objects via `SelectObject` before deleting DCs or bitmaps during off-screen double-buffered rendering (`MicOverlay.cpp`, `Osd.cpp`).
  - The media OSD relies on color-key transparency (`LWA_COLORKEY | LWA_ALPHA`) and paints resting button hitboxes with a non-key color so hover/click hit-testing works without a visible card backdrop; preserve this separation.

## Coding Conventions

- **Structure & APIs:** Use PascalCase `.hpp`/`.cpp` pairs in `include/` and `src/` (except `src/main.cpp`), `#pragma once` with `WIN32_LEAN_AND_MEAN`, and wide Win32 APIs (`*W`, `std::wstring`, `L"..."`).
- **Comments & Strings:** Existing source comments and `scripts/*.bat` output are mostly Turkish with English technical terms; README, OSD tips, tray menu, and release notes are English (uninstall dialogs and unknown-track fallback are Turkish). Match surrounding file style.
- **Commits:** Use concise English Conventional Commits (e.g., `fix(media): ...`, `feat(osd): ...`, `chore: bump version to X.Y.Z`).

## Verification

1. **Clean CMake + Ninja Release build (`-Wall -Wextra -Werror`, zero warnings):**
   ```powershell
   Remove-Item -Recurse -Force build -ErrorAction SilentlyContinue
   cmake -B build -S . -DCMAKE_BUILD_TYPE=Release -G "Ninja"
   cmake --build build --config Release --parallel
   ```
2. **Unit tests (CTest):**
   ```powershell
   ctest --test-dir build --output-on-failure
   ```
3. **Static linking check:** Run `objdump -p CopilotButton.exe` and confirm no `libstdc++`, `libgcc`, `libwinpthread`, or `msys-` DLL imports.
4. **CLI smoke test (no relocation):** Run `.\CopilotButton.exe --version | Out-Null` (requires elevated shell if UAC is enabled) and confirm exit code `0` and `CopilotButton.exe` remains in place.
5. **Direct MinGW build & sync check:** Run `scripts\build.bat` and verify every `src/*.cpp` is listed in both `CMakeLists.txt` and `scripts/build.bat`.
6. **Release script check** (if touching `.github/scripts/`):
   ```powershell
   python -m py_compile .github/scripts/generate_release_notes.py
   ```
7. **Manual runtime checklist:** Follow `docs/TESTING.md` (always launch with `CopilotButton.exe --portable`).

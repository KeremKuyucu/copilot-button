# AGENTS.md

Copilot Button is a single-exe Windows 10/11 tray utility (C++20, Win32) that remaps the laptop Copilot key. See `docs/architecture.md` for modules and the key state machine.

## Build & Test

Toolchain: MSYS2 MinGW-w64 UCRT64 only. Output goes to the repo root as `CopilotButton.exe`.

```bash
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release -G "Ninja"
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

`scripts\build.bat` is the direct build without tests; it also builds `CopilotButtonSetup.exe` when Inno Setup is installed. Manual checks are in `docs/TESTING.md`.

## Gotchas

- The engine (`CopilotButton.exe`) must never install, register or delete anything; that belongs in `installer/CopilotButton.iss`. Running the installer locally replaces the user's installed app, so ask first.
- `scripts\release.bat X.Y.Z` commits, tags **and pushes**, which triggers a public release. Never run it unless asked.
- A new `.cpp` must be added to both `CMakeLists.txt` and `scripts/build.bat` (CI checks this).
- All settings live in `include/Config.hpp`; do not add an external config file.
- `KeyHookLogic` stays free of Win32 calls and audio code so it can be unit tested. Add a test in `tests/KeyHookTests.cpp` for every state machine change.
- Tag every `SendInput` in `KeyHook.cpp` with `MAGIC_INJECTED_TAG`, and never block or sleep in `LowLevelProc`; Windows silently removes slow hooks.
- `IsCopilotKey()` must reject `VK_PACKET`: Unicode `'n'` has the same scan code as the Copilot key.
- `KeyHook` runs on its own thread so slow actions cannot stall the keyboard. Its callbacks, like Core Audio callbacks, run off the main thread: do no work in them, only `PostMessageW` to the host window.
- The app runs without administrator rights (`asInvoker`), so keys pressed in elevated windows never reach the hook. Do not add features that need elevation.

## Conventions

- Source comments and script output are Turkish; README, docs and tray menu are English. Match the surrounding file.
- Use wide Win32 APIs (`*W`) and English Conventional Commits, e.g. `fix(hook): ...`.

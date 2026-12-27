# Copilot Button

A small Windows utility I built for myself to remap my laptop's Copilot key (`LWin + LShift + F23` / `VK_LAUNCH_APP1`) without leaking `Win` or `Shift` to the Start Menu.

> **Note:** This project was written for my own setup and daily workflow, so its features, defaults, and behavior are tailored to my preferences. If you want to use it or change how it works, feel free to fork the repository and adjust it to your needs.

## What It Does

- Intercepts the Copilot key via a low-level keyboard hook (`WH_KEYBOARD_LL`) without breaking normal `Win+*` or `Shift+*` shortcuts.
- Maps 1–4 taps and press-and-hold to actions (`MicMute`, `PushToTalk`, `PlayPause`, `NextTrack`, `PrevTrack`, `MasterMute`, `ToggleDeafen`, `LockScreen`, `PinWindow`, `CustomApp`, `None`).
- Mutes both the default and the default communications microphone (the one Discord and Teams use).
- Shows a persistent microphone mute status overlay when muted, visible only to you: it is left out of screen sharing and screenshots.
- All settings are compiled directly from `include/Config.hpp` (no external config file).

## Usage

Download and run `CopilotButtonSetup.exe`. It installs to `%LOCALAPPDATA%\Programs\CopilotButton\` for the current user, optionally starts the app when you sign in, and does not need administrator rights. When upgrading from 4.0.0 or older, Windows may ask for permission once to remove the old elevated startup task.

- **Administrator windows:** Windows hides key presses from normal apps while an elevated window (Task Manager, an admin terminal, some games) has focus, so the Copilot key is not intercepted there.
- **Version check:** Run `CopilotButton.exe --version` to exit immediately with code `0` without starting the tray UI.
- **Uninstall:** Remove from **Windows Settings > Installed apps**.

## Configuration

There is no external `config.ini`. Edit the values in `include/Config.hpp` (actions, `customAppPath`, timings, sound and overlay options) and rebuild.

### Want different settings?

If you'd like to use the app with other settings but don't want to build it yourself, [open an issue](https://github.com/KeremKuyucu/copilot-button/issues/new) and I'll make a build for you. Please include:

- The action for each gesture: 1, 2, 3 and 4 taps, and press-and-hold (see the action list above)
- The app path, if you want `CustomApp`
- Any changes to tap/hold timing, autostart or sound effects

## Building

Requires Windows 10/11 (64-bit) and MSYS2 MinGW-w64 UCRT64 (`g++` 11+, C++20, `windres`, CMake 3.20+, Ninja).

**MinGW (Direct):**
```cmd
scripts\build.bat
```

This also creates `CopilotButtonSetup.exe` if [Inno Setup](https://jrsoftware.org/isinfo.php) 6.3+ is installed.

**CMake + Ninja (MSYS2 UCRT64) & Unit Tests:**
```bash
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release -G "Ninja"
cmake --build build --config Release --parallel
ctest --test-dir build --output-on-failure
```

## License

[GPL-3.0](LICENSE)

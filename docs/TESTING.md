# Manual Runtime Testing Checklist

Run the automated CTest unit-test suite (`ctest --test-dir build --output-on-failure`) and verify a clean `-Wall -Wextra -Werror` MSYS2 UCRT64 build first, then run through the manual checks below on Windows 10/11.

> **Important:** Always launch local builds with `CopilotButton.exe --portable` (or place a temporary `portable.flag` next to the binary) so it does not relocate itself to `%ProgramFiles%\CopilotButton\`, modify Task Scheduler/Registry/Start Menu, and delete the repo-root `.exe`.

## KeyHook & Anti-Leak
- Test 1, 2, 3, and 4 Copilot key taps, plus press-and-hold (and Push-to-Talk if configured).
- Test fast `LShift` + letter typing, `Shift + Click`, standalone `LWin` (Start Menu), `Win+D`, and `Win+Shift+S`.
- Verify no stuck `Win` or `Shift` keys remain after gestures.
- Press `Win+L`, unlock, then press `Win+E`: Explorer must open on the first try. Repeat after a UAC prompt.
- Verify Unicode `VK_PACKET` `'n'` input (e.g., over Remote Desktop) is not intercepted.

## Audio & MicOverlay
- Toggle mic mute, master mute, and deafen via Copilot actions.
- Toggle mic mute externally (Windows Settings or headset button) and switch the default capture device.
- Confirm the `MICROPHONE MUTED` badge tracks mute state accurately and scales cleanly across DPI changes.

## Media Controls
- Verify Play/Pause, Next, and Previous via Copilot hotkey actions (`SendInput` media keys).

## Install & Uninstall (non-portable, use a copy of the `.exe`)
- Confirm the app relocates to `%ProgramFiles%\CopilotButton\` and removes an old `%LOCALAPPDATA%\CopilotButton\` install.
- On battery, sign out and in: the app must start, and must keep running when AC power is unplugged.
- Uninstall, wait a few seconds before closing the final message, and confirm the install folder is gone.

## Window Pinning
- Tap 4 times on a normal window: it stays above others and a rising tone plays. Repeat: it is released and a falling tone plays.
- Tap 4 times on the desktop: nothing is pinned and a low double tone plays.

## Tray & Shutdown
- Right-click the tray icon and select `Exit`.
- Confirm the tray icon is removed, `WH_KEYBOARD_LL` is unhooked, and the process exits cleanly with no orphan instances.

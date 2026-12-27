# Manual Runtime Testing Checklist

Run the automated CTest unit-test suite (`ctest --test-dir build --output-on-failure`) and verify a clean `-Wall -Wextra -Werror` MSYS2 UCRT64 build first, then run through the manual checks below on Windows 10/11.

> Exit any running instance from the tray first: a second instance exits immediately. `CopilotButton.exe` can be run from any folder and never installs anything.

## KeyHook & Anti-Leak
- Test 1, 2, 3, and 4 Copilot key taps, plus press-and-hold (and Push-to-Talk if configured). The 4th tap acts at once; a 5th quick tap does nothing.
- Type while the held action launches its app: no key is delayed or lost.
- Set `customAppPath` to a missing file and hold the key: a low double tone plays.
- Put the PC to sleep and wake it: the Copilot key works on the first press.
- Test fast `LShift` + letter typing, `Shift + Click`, standalone `LWin` (Start Menu), `Win+D`, and `Win+Shift+S`.
- Verify no stuck `Win` or `Shift` keys remain after gestures.
- Press `Win+L`, unlock, then press `Win+E`: Explorer must open on the first try. Repeat after a UAC prompt.
- With an elevated window focused, the Copilot key is not intercepted; after switching back, `Win`, `Shift` and the Copilot key work normally.
- Verify Unicode `VK_PACKET` `'n'` input (e.g., over Remote Desktop) is not intercepted.

## Audio & MicOverlay
- Toggle mic mute, master mute, and deafen via Copilot actions.
- Toggle mic mute externally (Windows Settings or headset button) and switch the default capture device.
- Set different default and default communications microphones: one tap mutes both, and unmuting either one in Windows Settings hides the badge.
- Take a screenshot or share the screen while muted: the badge stays on your display but is missing from the capture.
- Confirm the `MICROPHONE MUTED` badge tracks mute state accurately and scales cleanly across DPI changes.

## Media Controls
- Verify Play/Pause, Next, and Previous via Copilot hotkey actions (`SendInput` media keys).

## Installer (`CopilotButtonSetup.exe`)
- Install over a running 4.0.0: it closes, the old folder, Installed apps entry and scheduled task are gone, and only one entry remains.
- Confirm no UAC prompt appears except the one that removes the old scheduled task.
- With the startup option on, sign out and in (also on battery): the app starts. Reinstall with it off: the app no longer starts.
- Uninstall from Windows Settings while the app is running: it closes and the install folder is removed.

## Window Pinning
- Tap 4 times on a normal window: it stays above others and a rising tone plays. Repeat: it is released and a falling tone plays.
- Tap 4 times on the desktop: nothing is pinned and a low double tone plays.

## Tray & Shutdown
- Right-click the tray icon and select `Exit`.
- Confirm the tray icon is removed, `WH_KEYBOARD_LL` is unhooked, and the process exits cleanly with no orphan instances.

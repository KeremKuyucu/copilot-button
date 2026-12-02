# Manual Runtime Testing Checklist

Run the automated CTest unit-test suite (`ctest --test-dir build --output-on-failure`) and verify a clean `-Wall -Wextra -Werror` MSYS2 UCRT64 build first, then run through the manual checks below on Windows 10/11.

> **Important:** Always launch local builds with `CopilotButton.exe --portable` (or place a temporary `portable.flag` next to the binary) so it does not relocate itself to `%LOCALAPPDATA%\CopilotButton\`, modify Task Scheduler/Registry/Start Menu, and delete the repo-root `.exe`.

## KeyHook & Anti-Leak
- Test 1, 2, 3, and 4 Copilot key taps, plus press-and-hold (and Push-to-Talk if configured).
- Test fast `LShift` + letter typing, `Shift + Click`, standalone `LWin` (Start Menu), `Win+D`, and `Win+Shift+S`.
- Verify no stuck `Win` or `Shift` keys remain after gestures.
- Verify Unicode `VK_PACKET` `'n'` input (e.g., over Remote Desktop) is not intercepted.

## Audio & MicOverlay
- Toggle mic mute, master mute, and deafen via Copilot actions.
- Toggle mic mute externally (Windows Settings or headset button) and switch the default capture device.
- Confirm the `MICROPHONE MUTED` badge tracks mute state accurately and scales cleanly across DPI changes.

## MediaTracker & Media OSD
- Verify Play/Pause, Next, and Previous via both hotkey actions and clickable media card buttons:
  - With an active SMTC player (e.g., Spotify or Chrome) to verify direct SMTC control.
  - With no active SMTC session to verify the `SendInput` fallback.
- Confirm album art updates cleanly and the card hides when playback stops or the player closes.
- Confirm the card hides over fullscreen apps.
- Confirm dynamic width/tier shrinking (`Full` -> `CompactControls` -> `MiniPlay` -> hidden) when taskbar items change.
- Confirm recovery after restarting `explorer.exe`.

## Tray & Shutdown
- Right-click the tray icon and select `Exit`.
- Confirm the tray icon is removed, `WH_KEYBOARD_LL` is unhooked, and the process exits cleanly with no orphan instances.

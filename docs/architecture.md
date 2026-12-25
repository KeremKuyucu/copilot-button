# Copilot Button — System Architecture

This document describes the internal architecture, threading and Win32 message-loop model, `WH_KEYBOARD_LL` Copilot key capture state machine, known edge cases, and hardware timing characterization workflow for **Copilot Button** (v4.0.0, Win32 / C++20).

---

## 1. High-Level Component Architecture

Copilot Button is a single-binary, elevated (`requireAdministrator`) Windows desktop utility (`SUBSYSTEM:WINDOWS`, no console window) built with C++20, Win32, COM (Core Audio), and GDI/DWM. Configuration is compile-time fixed in [include/Config.hpp](../include/Config.hpp).

### Module Map

| Module | Files | Responsibility |
| --- | --- | --- |
| **Entry & Lifecycle Host** | [src/main.cpp](../src/main.cpp) | CLI dispatch (`--version`, `--uninstall`, `--portable`, `--delete-source`), self-relocation, single-instance enforcement, COM STA initialization, hidden host window (`CopilotButtonHost` / `HostWndProc`), UIPI message filter exceptions, and main `GetMessageW` pump. |
| **Static Configuration** | [include/Config.hpp](../include/Config.hpp) | `Action` enum and `Config` struct defining tap/hold actions, timing thresholds (`doubleTapMs = 250`, `holdMs = 250`), autostart, and audio FX. |
| **KeyHook State Machine** | [include/KeyHookLogic.hpp](../include/KeyHookLogic.hpp), [src/KeyHookLogic.cpp](../src/KeyHookLogic.cpp) | Pure, Win32-free Scenario A Copilot key state machine (`CopState`, zero-delay `LShift`, `VK_PACKET` guard, atomic early-flush, stuck-modifier recovery, multi-tap counting, hold/PTT state). |
| **Keyboard Hook Adapter** | [include/KeyHook.hpp](../include/KeyHook.hpp), [src/KeyHook.cpp](../src/KeyHook.cpp) | Global `WH_KEYBOARD_LL` adapter translating hook/timer events to `KeyHookLogic`, injecting `MAGIC_INJECTED_TAG` `SendInput` batches (`BuildKeyboardInput` / `SendSyntheticKeys`), and notifying `PttStateCallback`. |
| **Action Dispatcher** | [include/Actions.hpp](../include/Actions.hpp), [src/Actions.cpp](../src/Actions.cpp) | Maps resolved `Action` values to Core Audio mute/deafen calls, `SendInput` media keys, `LockWorkStation()`, always-on-top window pinning, or `ShellExecuteW` app launches, and applies PTT state (`HandlePttStateChanged`). |
| **Audio Subsystem** | [include/Audio.hpp](../include/Audio.hpp), [src/Audio.cpp](../src/Audio.cpp) | Core Audio COM (`IMMDeviceEnumerator`, `IAudioEndpointVolume`) for capture/render mute state, `PlaySoundW` feedback FX, event-driven `IAudioEndpointVolumeCallback` / `IMMNotificationClient` listeners, and `SendMediaKey()` (`SendInput`). |
| **Persistent Mic Badge** | [include/MicOverlay.hpp](../include/MicOverlay.hpp), [src/MicOverlay.cpp](../src/MicOverlay.cpp) | Click-through (`WS_EX_TRANSPARENT`), DPI-aware topmost pill (`CopilotMicOverlayClass`) displaying `MICROPHONE MUTED` whenever the default capture endpoint is muted. |
| **System Tray** | [include/Tray.hpp](../include/Tray.hpp), [src/Tray.cpp](../src/Tray.cpp) | `Shell_NotifyIconW` (`NOTIFYICON_VERSION_4`) tray icon with `TaskbarCreated` recovery and right-click Exit context menu. |
| **Registration & Install** | [include/AppRegister.hpp](../include/AppRegister.hpp), [src/AppRegister.cpp](../src/AppRegister.cpp) | Self-relocation to `%ProgramFiles%\CopilotButton\CopilotButton.exe`, AUMID + Start Menu `.lnk` + `App Paths` + `Apps & Features` Uninstall registry entries, Task Scheduler (`/rl highest`) autostart, and full uninstall cleanup. |
| **Manifest & Resources** | [resources/app.manifest](../resources/app.manifest), [resources/app.rc](../resources/app.rc) | Embeds `requireAdministrator`, Per-Monitor V2 DPI awareness, Windows 10/11 compatibility GUID, and application icon (`IDI_APP_ICON = 101`). |
| **Unit Tests** | [tests/KeyHookTests.cpp](../tests/KeyHookTests.cpp) | Standalone CTest suite verifying `KeyHookLogic` transitions, `MAGIC_INJECTED_TAG`, `VK_PACKET` guard, atomic early-flush, stuck-modifier recovery, trailing window, and PTT behavior. |

### Component & Thread Interaction Diagram

```mermaid
flowchart LR
    subgraph UI["Main Thread (COM STA + Win32 Message Loop)"]
        Host["HostWndProc\n(CopilotButtonHost)"]
        Hook["KeyHook + KeyHookLogic\nWH_KEYBOARD_LL + 3 Win32 Timers"]
        Act["Actions::DispatchAction\nHandlePttStateChanged"]
        MicUI["MicOverlay\n(CopilotMicOverlayClass)"]
        Tray["TrayManager\n(Shell_NotifyIconW)"]

        Hook -->|"ActionCallback"| Act
        Hook -->|"PttStateCallback"| Act
        Hook -->|"PttStateCallback (not silent)"| Host
        Host -->|"WM_USER_MIC_STATE_CHANGED"| MicUI
        Host -->|"WM_USER_TRAY_ICON\nTaskbarCreated"| Tray
    end

    subgraph CoreAudio["Core Audio RPC Threads"]
        EPV["MicEndpointCallback\n(IAudioEndpointVolumeCallback)"]
        Dev["MicDeviceNotificationClient\n(IMMNotificationClient)"]
    end

    EPV -->|"PostMessage\nWM_USER_MIC_STATE_CHANGED"| Host
    Dev -->|"PostMessage\nWM_USER_AUDIO_DEVICE_CHANGED"| Host
```

---

## 2. Process Startup, Privileges & Threading Model

### Startup & Installation Lifecycle (`src/main.cpp`, `src/AppRegister.cpp`)

1. **Version smoke short-circuit**: If invoked with `--version` or `/version`, `WinMain` returns `0` immediately before relocation, single-instance checks, COM/UI setup, or the message loop.
2. **Uninstall short-circuit**: If invoked with `--uninstall` or `/uninstall`, runs `UninstallApp(silent)` (supports `--silent`, `/silent`, `/quiet`, `/qn`, `/S`) and exits.
2. **Portable vs Installed mode**: `IsPortableMode()` checks `--portable`, `/portable`, or a sibling `portable.flag` file.
   - In non-portable mode, `CheckAndPerformSelfRelocate()` copies the executable to `%ProgramFiles%\CopilotButton\CopilotButton.exe` (admin-writable only, because the logon task runs it elevated without a UAC prompt), terminates any older running instance, relaunches with `--delete-source "<oldPath>"`, and exits the original process.
   - The relocated instance calls `CleanupOldSourceIfRequested(hWnd)`, which attempts `DeleteFileW` immediately and, if the old binary is still locked, retries via a 500 ms Win32 timer on the host window up to 20 times.
3. **Single instance**: `EnsureSingleInstance()` terminates any existing `CopilotButton.exe` process via `CreateToolhelp32Snapshot` + `TerminateProcess`, waits 50 ms, and acquires `Global\CopilotButton_SingleInstance_Mutex`.
4. **Elevation & UIPI**: Because [resources/app.manifest](../resources/app.manifest) specifies `level="requireAdministrator"` (required so `WH_KEYBOARD_LL` sees input when elevated apps/games have focus), Windows UIPI blocks messages from Medium-IL `explorer.exe` by default. `main.cpp` explicitly allows `WM_CLOSE`, `WM_USER_TRAY_ICON`, `WM_COMMAND`, and `TaskbarCreated` via both `ChangeWindowMessageFilter` and `ChangeWindowMessageFilterEx`.
5. **Autostart via Task Scheduler**: Windows Explorer silently skips `HKCU\...\Run` entries whose binaries require elevation. `SetAutoStartRegistry()` therefore deletes any stale `HKCU\...\Run\CopilotButton` value and manages the `CopilotButton` logon task through the Task Scheduler COM API (`HighestAvailable`, allowed on battery, no execution time limit). The task is only registered when running from the install directory.

### Threads & Concurrency Boundaries

All Win32 window state, GDI rendering, and `KeyHook` state machine variables are strictly single-threaded on the **Main UI STA Thread**. Background threads never mutate UI objects directly; they communicate via `PostMessageW` to `HostWndProc`.

| Thread | Apartment / Loop | Responsibilities & Synchronization |
| --- | --- | --- |
| **Main UI Thread** | COM STA (`COINIT_APARTMENTTHREADED \| COINIT_DISABLE_OLE1DDE`), `GetMessageW` pump | Runs `HostWndProc`, `KeyHook::LowLevelProc` and its 3 Win32 timers, `TrayManager`, `MicOverlay`, and the transient `CleanupOldSourceIfRequested` Win32 timer (when relocating). |
| **Core Audio Callback Threads** | OS-managed RPC / MMDevApi threads | `MicEndpointCallback::OnNotify` posts `WM_USER_MIC_STATE_CHANGED`; `MicDeviceNotificationClient::OnDefaultDeviceChanged` / `OnDeviceStateChanged` posts `WM_USER_AUDIO_DEVICE_CHANGED` (which re-attaches `IAudioEndpointVolume` on the main thread via `RefreshMicNotification()`). |

### Internal `HostWndProc` Message Map (`src/main.cpp`)

| Message | Value | Producer | Handler Action |
| --- | --- | --- | --- |
| `WM_USER_TRAY_ICON` | `WM_USER + 100` | Windows Shell (`NOTIFYICON_VERSION_4`) | Opens tray context menu on right-click / `WM_CONTEXTMENU`. |
| `WM_USER_MIC_STATE_CHANGED` | `WM_USER + 101` | Core Audio callback, `KeyHook` PTT, `ActionCallback` | Updates `MicOverlay::SetMuted(wParam != 0)`. |
| `WM_USER_AUDIO_DEVICE_CHANGED` | `WM_USER + 105` | `MicDeviceNotificationClient` | Calls `RefreshMicNotification()` to re-bind default capture endpoint and refreshes `MicOverlay`. |
| `g_uTaskbarRestart` | `RegisterWindowMessageW(L"TaskbarCreated")` | `explorer.exe` restart | Reinstalls tray icon (`TrayManager::Reinstall`). |

---

## 3. Deep Dive: `WH_KEYBOARD_LL` Copilot Key Capture State Machine (`KeyHook` / `KeyHookLogic`)

On Windows 11 Copilot+ / Copilot-key keyboards, pressing the dedicated hardware Copilot key does **not** send a single virtual key. Instead, keyboard firmware emits a rapid synthetic 3-key chord: **`LWin` + `LShift` + `F23`** (with scan code `0x6E`, or on some OEMs `VK_LAUNCH_APP1` `0xB6`).

If a hook simply waits for `F23` to arrive before swallowing it, Windows has already received `LWin DOWN` and `LShift DOWN`, leaking the Start Menu or `Win+Shift` hotkeys. `KeyHook` ([include/KeyHook.hpp](../include/KeyHook.hpp), [src/KeyHook.cpp](../src/KeyHook.cpp)) delegates all state transitions to the Win32-free `KeyHookLogic` engine ([include/KeyHookLogic.hpp](../include/KeyHookLogic.hpp), [src/KeyHookLogic.cpp](../src/KeyHookLogic.cpp)), which implements a **zero-delay `LShift` / Scenario A anti-leak** state machine.

### Key Classification & Guards

| Helper | Rule | Rationale |
| --- | --- | --- |
| `IsOurInjectedKey(ev)` | `ev.dwExtraInfo == MAGIC_INJECTED_TAG` (`0xC0F1107`) | Every internal `SendInput` call inside `SendSyntheticKeys` tags `ki.dwExtraInfo = 0xC0F1107`. Checked first in `ProcessKeyEvent` so replayed keys bypass the hook completely without recursing, while external software-injected keys are not blindly ignored. |
| `IsWinKey(vk)` | `vk == VK_LWIN` (`0x5B`) | Intercepts Left Win only (`VK_RWIN` passes straight through). |
| `IsShiftKey(vk)` | `vk == VK_LSHIFT` (`0xA0`) | Intercepts Left Shift only (`VK_RSHIFT` passes straight through). |
| `IsCopilotKey(ev)` | `ev.vkCode != VK_PACKET` **and** (`vkCode == 0x86` (`VK_F23`) \|\| `vkCode == 0xB6` (`VK_LAUNCH_APP1`) \|\| `(scanCode & 0xFF) == 0x6E`) | **Critical `VK_PACKET` guard**: `KEYEVENTF_UNICODE` injectors (such as Chrome Remote Desktop) emit `vkCode == VK_PACKET` (`0xE7`) with the UTF-16 code unit placed in `scanCode`. Lowercase `'n'` is `0x006E`, which collides with `SC_COP = 0x6E`. Rejecting `VK_PACKET` prevents typing `'n'` over remote desktop from firing the Copilot button. |

### Timers Owned by `KeyHook`

All three timers are bound to the hidden host window `m_msgWnd` on the main STA thread via `HookTimer` and cleaned up in `KeyHook::Uninstall()` (`KeyHookLogic::ResetOnUninstall()`):

| Timer ID | Constant | Duration | Callback | Purpose |
| --- | --- | --- | --- | --- |
| `1` | `TIMER_ID_HOLD` (`HookTimer::Hold`) | `m_cfg.holdMs` (250 ms) | `OnHoldTimer` | Fires while Copilot key stays held; triggers `Action::PushToTalk` (via `onPttChanged(true, false)`) or `m_cfg.holdAction` (`CustomApp`). |
| `2` | `TIMER_ID_MULTIPRESS` (`HookTimer::MultiPress`) | `m_cfg.doubleTapMs` (250 ms) | `OnMultiPressTimer` | Collects consecutive short taps (`m_tapCount` = 1..4) and dispatches `action1`..`action4` when the inter-tap window expires. |
| `3` | `TIMER_ID_WIN_PASS` (`HookTimer::WinPass`) | **25 ms** (fixed) | `OnWinPassTimer` | Delay window holding back `LWin DOWN` (and any suppressed `LShift`) while waiting for `F23`. On expiry, replays `LWin` (or `LWin+LShift`) and enters `CopState::Passed`. |

### Anti-Leak Modifier State Machine

A single state enum (`CopState`: `Idle`, `Waiting`, `Copilot`, `Passed`), `m_lshiftPassedDown` / `m_shiftSuppressed` flags, and 1-shot trailing release flags (`m_swallowTrailingWinUp`, `m_swallowTrailingShiftUp` bounded by `m_copilotJustReleased` = `nowMs + 80`) govern modifier suppression with **0 ms delay on normal `LShift`**:

```mermaid
stateDiagram-v2
    [*] --> Idle

    state "CopState (LWin / Copilot)" as Cop {
        Idle --> Waiting : LWin DOWN\n[start 25ms WinPass]
        Waiting --> Copilot : CopilotKey DOWN\n[kill WinPass, recover if Passed/LShift]
        Waiting --> Passed : 25ms WinPass expires\nOR other key DOWN\n[atomic SendInput flush]
        Waiting --> Idle : LWin UP\n[kill WinPass,\nEmitWinTap / EmitWinTapKeepShift]
        Passed --> Idle : LWin UP\n[EmitWinUp]
        Passed --> Copilot : CopilotKey DOWN\n[mask Start Menu (0xE8) + LIFO UP]
        Copilot --> Idle : CopilotKey UP\n[arm 1-shot 80ms trailing flags]
    }
```

#### Step-by-Step Event Flows

1. **Normal Copilot Chord (`LWin -> LShift -> F23` within 25 ms)**:
   - `LWin DOWN`: `m_copState = Waiting`, starts 25 ms `HookTimer::WinPass`, returns `true` (swallowed).
   - `LShift DOWN` (while `m_copState == Waiting` and `!m_lshiftPassedDown`): sets `m_shiftSuppressed = true`, returns `true` (swallowed).
   - `F23 DOWN`: kills `WinPass`, sets `m_copState = Copilot`, `m_shiftSuppressed = false`. Because `wasShiftSuppressed` is `true` and `wasWinPassed` is `false`, zero synthetic keys are emitted. Guards against firmware auto-repeat via `m_isKeyDown`. Kills `MultiPress`, starts `Hold` (`holdMs`), returns `true`.
   - Auto-repeat `LWin DOWN` / `LShift DOWN` / `F23 DOWN` while held: all swallowed (`return true`).
   - `F23 UP`: sets `m_copState = Idle`, arms 1-shot `m_swallowTrailingWinUp` / `m_swallowTrailingShiftUp` with `m_copilotJustReleased = nowMs + 80`, kills `Hold`, handles PTT release (`onPttChanged(false, false)`) or increments `m_tapCount` and starts `MultiPress`.
   - Trailing `LShift UP` & `LWin UP` (within 80 ms): each consumes its 1-shot flag and is swallowed cleanly; subsequent immediate `LShift` presses pass with 0 ms delay.

2. **Quick Genuine `LWin` Tap (< 25 ms)**:
   - `LWin DOWN` -> `Waiting` (swallowed).
   - `LWin UP` before 25 ms -> kills `WinPass`, sets `Idle`, injects `EmitWinTap()` (`LWin DOWN + UP`) — or `EmitWinTapKeepShift()` (`LWin DOWN + LShift DOWN + LWin UP`) if `m_shiftSuppressed` was set so `LShift` stays held.

3. **Held Genuine `LWin` / `Win+X` Shortcut**:
   - If held > 25 ms: `OnWinPassTimer` sets `m_copState = Passed` and injects `EmitWinDown()` (or `EmitWinAndShiftDown()` if Shift was suppressed). Subsequent `LWin UP` injects `EmitWinUp()`.
   - If another key (`R`, `E`, `D`, `Left`, `VK_PACKET`, etc.) is pressed before 25 ms: `HandleOtherKey` kills `WinPass`, sets `Passed`, and calls `FlushWaitingWithKey()` to inject `[LWin DOWN, (LShift DOWN), triggeringKey]` in a single atomic `SendInput` batch, returning `true`.

4. **Standalone `LShift` Press**:
   - In `CopState::Idle` or `CopState::Passed`, `LShift DOWN` / `LShift UP` pass directly through `CallNextHookEx` with **0 ms delay** (tracking `m_lshiftPassedDown`, self-healed via `GetAsyncKeyState(VK_LSHIFT)` if needed).

5. **Multi-Tap, Hold & PTT Resolution (`OnHoldTimer`, `OnMultiPressTimer`, `ResetOnUninstall`)**:
   - Holding Copilot for `>= holdMs` (250 ms) sets `m_holdTriggered = true` and either triggers `onPttChanged(true, false)` (for `Action::PushToTalk`) or dispatches `m_cfg.holdAction`.
   - Short release (`!m_holdTriggered`) increments `m_tapCount` and starts `MultiPress` (`doubleTapMs = 250`), dispatching `action1`..`action4`.
   - `KeyHook::Uninstall()` calls `ResetOnUninstall()` to cancel all 3 timers and silently re-mute the mic (`onPttChanged(false, true)`) if PTT was active.
   - `EVENT_SYSTEM_DESKTOPSWITCH` (lock screen, UAC) calls `ResetOnDesktopSwitch()`, since key-ups on the secure desktop never reach the hook. As a fallback, an `LWin` down in `Passed` more than `WIN_REPEAT_GAP_MS` after the previous one is treated as a new press.

---

## 4. Resolved Pitfalls & Remaining Design Notes

The key hook edge cases discovered during audit are now fixed in `KeyHookLogic` and covered by unit tests in [tests/KeyHookTests.cpp](../tests/KeyHookTests.cpp):

- **Stuck Modifier Recovery (`EmitCopilotModifierRecovery`)**: If `F23 DOWN` arrives after `WinPass` expired (`CopState::Passed`) or while `LShift` was already passed (`m_lshiftPassedDown` / reverse chord), `HandleCopilotKey` atomically injects `[VK_MENU_MASK (0xE8) DOWN, VK_MENU_MASK UP, (LShift UP), (LWin UP)]` in LIFO order before entering `Copilot`, suppressing both the Start Menu and Sticky Keys.
- **Atomic Early Flush (`FlushWaitingWithKey`)**: Pressing another key while `CopState::Waiting` swallows the triggering key and emits `[LWin DOWN, (LShift DOWN), triggeringKey]` in a single `MAGIC_INJECTED_TAG`-tagged `SendInput` batch (handling `VK_PACKET` `KEYEVENTF_UNICODE`, scancode-only events, and `LLKHF_EXTENDED` excluding `VK_RSHIFT`), eliminating reordering races.
- **Idle Orphan `UP` Passthrough**: Releasing `LWin` or `LShift` while `Idle` falls through to `CallNextHookEx` rather than being swallowed.

---

## 5. Hardware Copilot Key Timing & Sequence

Different laptop OEMs and keyboard controllers emit the Copilot chord in slightly different orders and with different inter-key delays (often sub-millisecond on PS/2/internal EC keyboards, or 1–12 ms on USB HID / Bluetooth polling intervals). Measuring the target hardware once eliminates guesswork when tuning `KeyHook` timers and deciding whether `LShift` needs buffering at all.

### How to Run the Timing Probe

Use the standalone read-only probe script [scripts/copilot-key-probe.ps1](../scripts/copilot-key-probe.ps1). It installs a temporary `WH_KEYBOARD_LL` hook that **never swallows or injects keys** (always calls `CallNextHookEx`) and records `QueryPerformanceCounter` (`System.Diagnostics.Stopwatch`) timestamps in milliseconds.

```powershell
# 1. Recommended: temporarily close CopilotButton.exe (via Tray -> Exit) so you measure
#    pure raw hardware events without MAGIC_INJECTED_TAG replays.
#    (If CopilotButton.exe stays running, start this probe AFTER CopilotButton.exe so
#    LIFO hook ordering lets the probe see raw hardware events first.)

# 2. Open an elevated (Administrator) PowerShell prompt (required if CopilotButton.exe or
#    another elevated window has focus, due to Windows UIPI), then run:
.\scripts\copilot-key-probe.ps1

# Optional: log ALL keys (useful to test fast Shift+Letter or Win+Key early-flush timing)
.\scripts\copilot-key-probe.ps1 -AllKeys

# Optional: compile-only syntax verification (does not install a hook)
.\scripts\copilot-key-probe.ps1 -CompileOnly
```

Press **`ESC`** or **`Ctrl+C`** to exit cleanly and uninstall the hook.

#### Recommended Test Matrix While Probing
1. **Short Copilot tap** (repeat 5× to capture min/median/max skew).
2. **Double Copilot tap** (verify burst grouping & release-to-press gap).
3. **Long Copilot hold (>500 ms)** (verify which keys auto-repeat while held and exact release order).
4. **Standalone `LWin` tap** and **`LShift` + letter** (with `-AllKeys`) to establish baseline human timing.

### The Two Hardware Scenarios

#### Scenario A: `LWin -> LShift -> F23` (Most Common Windows 11 Spec)

```text
t = 0.000 ms   DOWN  VK_LWIN   (0x5B)  SC=0x005B  EXTENDED
t = +X.XXX ms  DOWN  VK_LSHIFT (0xA0)  SC=0x002A
t = +Y.YYY ms  DOWN  VK_F23    (0x86)  SC=0x006E
... (key held; F23 or chord may auto-repeat) ...
t = +H.HHH ms  UP    VK_F23    (0x86)  SC=0x006E
t = +R1 ms     UP    VK_LSHIFT (0xA0)  SC=0x002A
t = +R2 ms     UP    VK_LWIN   (0x5B)  SC=0x005B  EXTENDED
```

- **Key property**: `VK_LWIN` always arrives **first**. `VK_LSHIFT` never precedes `VK_LWIN` for a Copilot press.
- **Architectural consequence**:
  - `KeyHook` **does not need a 15 ms `LShift` delay timer** at all. Standalone `LShift` passes through immediately via `CallNextHookEx`, eliminating typing lag and Shift ordering races.
  - `LShift` only needs to be suppressed when `m_copState == CopState::Waiting` or `CopState::Copilot` (or during the trailing release window).
  - `TIMER_ID_WIN_PASS` should be set comfortably above the maximum observed `Δ(LWin -> F23)` (currently 25 ms).

#### Scenario B: `LShift -> LWin -> F23` (Reversed Modifier Order on Some Firmware/ECs)

```text
t = 0.000 ms   DOWN  VK_LSHIFT (0xA0)  SC=0x002A
t = +X.XXX ms  DOWN  VK_LWIN   (0x5B)  SC=0x005B  EXTENDED
t = +Y.YYY ms  DOWN  VK_F23    (0x86)  SC=0x006E
... (key held) ...
t = +H.HHH ms  UP    VK_F23    (0x86)  SC=0x006E
t = +R1 ms     UP    VK_LWIN   (0x5B)  SC=0x005B  EXTENDED
t = +R2 ms     UP    VK_LSHIFT (0xA0)  SC=0x002A
```

- **Key property**: `VK_LSHIFT` arrives **before** `VK_LWIN`.
- **Architectural consequence**:
  - `LShift` would have to be buffered briefly until `LWin` arrives (or a short timer expires), **or** released on `F23 DOWN` via `EmitCopilotModifierRecovery`.
  - Any `LShift` buffering timer would need to be cancelled when `LWin DOWN` arrives so `LShift` cannot expire mid-chord and leak.
  - Early-flush on a normal key `DOWN` while `LShift` is waiting would need atomic batch-reinjection via `SendInput`.

---

### Measured Hardware Timings (Verified via `scripts/copilot-key-probe.ps1`)

> **Status**: **Verified on target hardware — Scenario A (`LWin -> LShift -> F23`) confirmed 100%** across single tap, fast double-tap, and long hold/auto-repeat captures.

#### Capture Summary

| Field | Measured Value |
| --- | --- |
| **Detected Scenario** | **Scenario A (`LWin -> LShift -> F23`)** — 100% consistent across every tap and every hold auto-repeat |
| **CopilotButton.exe Running?** | No (clean raw hardware capture) |
| **Press Order (every tap & repeat)** | `VK_LWIN (0x5B)` -> `VK_LSHIFT (0xA0)` -> `VK_F23 (0x86)` |
| **Release Order (consistent)** | `VK_F23 (0x86)` -> `VK_LSHIFT (0xA0)` -> `VK_LWIN (0x5B)` |

#### Raw Event Signature

| Role | Virtual Key (Hex) | Scan Code (Hex) | Flags | Auto-Repeats on Hold? |
| --- | --- | --- | --- | --- |
| **Key 1 (First DOWN)** | `VK_LWIN (0x5B)` | `0x005B` | `EXTENDED` | **Yes** (part of full 3-key chord repeat) |
| **Key 2 (Second DOWN)** | `VK_LSHIFT (0xA0)` | `0x002A` | `-` | **Yes** (part of full 3-key chord repeat) |
| **Key 3 (Trigger DOWN)** | `VK_F23 (0x86)` | `0x006E` | `-` | **Yes** (part of full 3-key chord repeat) |

#### Measured Latencies (Single Tap, Fast Double-Tap & Hold/Auto-Repeat)

| Metric | Min (ms) | Typical / Observed | Max (ms) | Design Margin / Notes |
| --- | --- | --- | --- | --- |
| **Press: `LWin DOWN -> LShift DOWN`** | `0.972 ms` | `~1.1–2.7 ms` | `8.790 ms` | First cold tap hit `8.790 ms` |
| **Press: `LShift DOWN -> F23 DOWN`** | `0.856 ms` | — | `1.900 ms` | Consistently `< 2 ms` |
| **Total press skew: `LWin DOWN -> F23 DOWN`** | `2.001 ms` | — | `9.645 ms` | Comfortably inside `TIMER_ID_WIN_PASS = 25 ms` (~2.6× headroom) |
| **Release: `F23 UP -> LShift UP`** | `1.916 ms` | — | `3.984 ms` | Always releases `LShift` before `LWin` |
| **Release: `LShift UP -> LWin UP`** | `2.870 ms` | — | `5.174 ms` | |
| **Total trailing release span: `F23 UP -> LWin UP`** | `6.724 ms` | — | `7.136 ms` | Tight ~7 ms tail after `F23 UP` |
| **Hold initial auto-repeat delay** | — | `~494.7 ms` | — | Standard ~500 ms keyboard repeat delay |
| **Hold auto-repeat period** | `~28 ms` | `~28–30 ms` (~33 Hz) | `~30 ms` | **Every repeat emits the full 3-key chord** (`LWin DOWN -> LShift DOWN -> F23 DOWN`; 12 consecutive full chords observed in `368 ms`) |
| **Fast double-tap gap (`Tap 1 LWin UP -> Tap 2 LWin DOWN`)** | — | `53.735 ms` | — | **Critical**: `< 80 ms` old `m_copilotJustReleased` window! |

#### Key Design Takeaways from Hardware Measurements

1. **Zero-latency `LShift` is safe**: Because `VK_LWIN` precedes `VK_LSHIFT` 100% of the time (including cold taps and every auto-repeat), standalone `LShift` never needs a delay timer.
2. **Full-chord auto-repeat must be swallowed**: Holding the Copilot key repeats the entire `LWin -> LShift -> F23` triplet every ~28–30 ms, so `CopState::Copilot` must continue swallowing all three `DOWN` events while held.
3. **25 ms `TIMER_ID_WIN_PASS` has strong headroom**: Worst-case observed `LWin -> F23` skew is `9.645 ms` (cold tap), leaving `> 15 ms` margin under normal load while still keeping a stuck-modifier recovery path for extreme CPU spikes.
4. **Trailing suppression vs. fast double-tap (`53.735 ms < 80 ms`)**: A fast double-tap can start Tap 2's `LWin DOWN` only `53.7 ms` after Tap 1's `LWin UP`, whereas the actual hardware trailing release (`F23 UP -> LShift UP -> LWin UP`) finishes in just `6.7–7.1 ms`. Trailing `UP` suppression should be tight or flag-scoped per trailing key (consumed once each trailing `LShift UP` / `LWin UP` is swallowed, or cleared on next `LWin DOWN`) rather than relying solely on a wide 80 ms blind window.

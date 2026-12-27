#include "KeyHookLogic.hpp"
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

struct TimerRecord {
    HookTimer timer;
    DWORD     ms = 0;
};

struct PttEvent {
    bool active = false;
    bool silent = false;
};

struct TestHarness {
    KeyHookLogic                       logic;
    std::vector<std::vector<SyntheticKey>> sentBatches;
    std::vector<TimerRecord>           setTimers;
    std::vector<HookTimer>             killedTimers;
    std::vector<Action>                actions;
    std::vector<PttEvent>              pttEvents;
    bool                               lshiftDown = false;

    explicit TestHarness(const Config& cfg = Config{}) {
        KeyHookHost host{};
        host.sendKeys = [this](const std::vector<SyntheticKey>& keys) {
            sentBatches.push_back(keys);
        };
        host.setTimer = [this](HookTimer t, DWORD ms) {
            setTimers.push_back({ t, ms });
        };
        host.killTimer = [this](HookTimer t) {
            killedTimers.push_back(t);
        };
        host.isLShiftPhysicallyDown = [this]() {
            return lshiftDown;
        };
        host.onAction = [this](Action act) {
            actions.push_back(act);
        };
        host.onPttChanged = [this](bool active, bool silent) {
            pttEvents.push_back({ active, silent });
        };
        logic.Init(std::move(host));
        logic.UpdateConfig(cfg);
    }

    void ClearLogs() {
        sentBatches.clear();
        setTimers.clear();
        killedTimers.clear();
        actions.clear();
        pttEvents.clear();
    }

    bool PressWin(ULONGLONG nowMs, bool down) {
        return logic.ProcessKeyEvent({ VK_LWIN, 0x5B, LLKHF_EXTENDED, 0, down }, nowMs);
    }

    bool PressShift(ULONGLONG nowMs, bool down) {
        lshiftDown = down;
        return logic.ProcessKeyEvent({ VK_LSHIFT, 0x2A, 0, 0, down }, nowMs);
    }

    bool PressF23(ULONGLONG nowMs, bool down) {
        return logic.ProcessKeyEvent({ KeyHookLogic::VK_COP1, KeyHookLogic::SC_COP, 0, 0, down }, nowMs);
    }

    // Full LWin -> LShift -> F23 tap (45 ms)
    void Tap(ULONGLONG t) {
        PressWin(t, true);
        PressShift(t + 2, true);
        PressF23(t + 4, true);
        PressF23(t + 40, false);
        PressShift(t + 42, false);
        PressWin(t + 45, false);
    }

    bool PressKey(DWORD vk, DWORD scan, ULONGLONG nowMs, bool down, DWORD flags = 0) {
        return logic.ProcessKeyEvent({ vk, scan, flags, 0, down }, nowMs);
    }
};

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::ostringstream oss;                                              \
            oss << "Assertion failed at line " << __LINE__ << ": " << #cond;     \
            throw std::runtime_error(oss.str());                                 \
        }                                                                        \
    } while (0)

void TestMagicTagPassthrough() {
    TestHarness h;
    KeyEvent injected{ VK_LWIN, 0x5B, LLKHF_EXTENDED, KeyHookLogic::MAGIC_INJECTED_TAG, true };
    CHECK(!h.logic.ProcessKeyEvent(injected, 100));
    CHECK(h.logic.State() == KeyHookLogic::CopState::Idle);
    CHECK(h.sentBatches.empty());
    CHECK(h.setTimers.empty());
}

void TestVkPacketGuardAndUnicodeFlush() {
    TestHarness h;
    // VK_PACKET with scanCode 0x6E ('n') must NEVER be treated as Copilot
    KeyEvent packetN{ VK_PACKET, 0x6E, 0, 0, true };
    CHECK(!h.logic.ProcessKeyEvent(packetN, 100));
    CHECK(h.logic.State() == KeyHookLogic::CopState::Idle);
    CHECK(h.sentBatches.empty());

    // Pressing VK_PACKET ('n') while LWin is Waiting flushes LWin + KEYEVENTF_UNICODE
    CHECK(h.PressWin(200, true));
    CHECK(h.logic.ProcessKeyEvent(packetN, 205));
    CHECK(h.logic.State() == KeyHookLogic::CopState::Passed);
    CHECK(h.sentBatches.size() == 1);
    CHECK(h.sentBatches[0].size() == 2);
    CHECK(h.sentBatches[0][0].vk == VK_LWIN);
    CHECK(h.sentBatches[0][1].vk == 0);
    CHECK(h.sentBatches[0][1].scan == 0x6E);
    CHECK(h.sentBatches[0][1].flags == KEYEVENTF_UNICODE);
    CHECK(!h.sentBatches[0][1].useVkScan);
}

void TestZeroLatencyLShiftInIdle() {
    TestHarness h;
    CHECK(!h.PressShift(100, true));
    CHECK(!h.PressKey('A', 0x1E, 102, true));
    CHECK(!h.PressKey('A', 0x1E, 120, false));
    CHECK(!h.PressShift(130, false));
    CHECK(h.sentBatches.empty());
    CHECK(h.setTimers.empty());
    CHECK(h.logic.State() == KeyHookLogic::CopState::Idle);
}

void TestStandaloneWinTapAndAtomicEarlyFlush() {
    // 1. Standalone LWin tap (<25ms)
    {
        TestHarness h;
        CHECK(h.PressWin(100, true));
        CHECK(h.logic.State() == KeyHookLogic::CopState::Waiting);
        CHECK(h.setTimers.size() == 1 && h.setTimers[0].timer == HookTimer::WinPass);

        CHECK(h.PressWin(115, false));
        CHECK(h.logic.State() == KeyHookLogic::CopState::Idle);
        CHECK(h.sentBatches.size() == 1);
        CHECK(h.sentBatches[0].size() == 2);
        CHECK(h.sentBatches[0][0].vk == VK_LWIN && h.sentBatches[0][0].flags == KEYEVENTF_EXTENDEDKEY);
        CHECK(h.sentBatches[0][1].vk == VK_LWIN && h.sentBatches[0][1].flags == (KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP));
    }

    // 2. Atomic early flush for Win + Left Arrow (<25ms) preserves extended flag
    {
        TestHarness h;
        CHECK(h.PressWin(100, true));
        CHECK(h.PressKey(VK_LEFT, 0x4B, 110, true, LLKHF_EXTENDED));
        CHECK(h.logic.State() == KeyHookLogic::CopState::Passed);
        CHECK(h.sentBatches.size() == 1);
        CHECK(h.sentBatches[0].size() == 2);
        CHECK(h.sentBatches[0][0].vk == VK_LWIN);
        CHECK(h.sentBatches[0][1].vk == VK_LEFT);
        CHECK((h.sentBatches[0][1].flags & KEYEVENTF_EXTENDEDKEY) != 0);
        CHECK(h.PressWin(150, false));
        CHECK(h.logic.State() == KeyHookLogic::CopState::Idle);
        CHECK(h.sentBatches.size() == 2);
        CHECK(h.sentBatches[1].size() == 1);
        CHECK(h.sentBatches[1][0].vk == VK_LWIN && (h.sentBatches[1][0].flags & KEYEVENTF_KEYUP) != 0);
    }

    // 3. Atomic early flush for Win + Shift + S (<25ms)
    {
        TestHarness h;
        CHECK(h.PressWin(100, true));
        CHECK(h.PressShift(103, true));
        CHECK(h.PressKey('S', 0x1F, 112, true));
        CHECK(h.sentBatches.size() == 1);
        CHECK(h.sentBatches[0].size() == 3);
        CHECK(h.sentBatches[0][0].vk == VK_LWIN);
        CHECK(h.sentBatches[0][1].vk == VK_LSHIFT);
        CHECK(h.sentBatches[0][2].vk == 'S');
    }
}

void TestStandardCopilotChordZeroLeak() {
    TestHarness h;
    CHECK(h.PressWin(100, true));
    CHECK(h.PressShift(103, true));
    CHECK(h.PressF23(105, true));
    CHECK(h.logic.State() == KeyHookLogic::CopState::Copilot);
    CHECK(h.sentBatches.empty());

    // Auto-repeat full 3-key chord swallowed
    CHECK(h.PressWin(135, true));
    CHECK(h.PressShift(136, true));
    CHECK(h.PressF23(137, true));
    CHECK(h.sentBatches.empty());

    // Release sequence: F23 -> LShift -> LWin
    CHECK(h.PressF23(180, false));
    CHECK(h.logic.State() == KeyHookLogic::CopState::Idle);
    CHECK(h.PressShift(182, false));
    CHECK(h.PressWin(186, false));
    CHECK(h.sentBatches.empty());
}

void TestLateF23AndReverseChordRecovery() {
    // 1. Late F23 (>25ms after WinPass timer fired)
    {
        TestHarness h;
        CHECK(h.PressWin(100, true));
        CHECK(h.PressShift(103, true));
        h.logic.OnWinPassTimer(); // >25ms: transitions to Passed and sends LWin+LShift down
        CHECK(h.logic.State() == KeyHookLogic::CopState::Passed);
        h.ClearLogs();

        CHECK(h.PressF23(135, true));
        CHECK(h.logic.State() == KeyHookLogic::CopState::Copilot);
        CHECK(h.sentBatches.size() == 1);
        const auto& rec = h.sentBatches[0];
        CHECK(rec.size() == 4);
        CHECK(rec[0].vk == KeyHookLogic::VK_MENU_MASK && rec[0].flags == 0);
        CHECK(rec[1].vk == KeyHookLogic::VK_MENU_MASK && rec[1].flags == KEYEVENTF_KEYUP);
        CHECK(rec[2].vk == VK_LSHIFT && rec[2].flags == KEYEVENTF_KEYUP);
        CHECK(rec[3].vk == VK_LWIN && rec[3].flags == (KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP));
    }

    // 2. Reverse chord (LShift -> LWin -> F23)
    {
        TestHarness h;
        CHECK(!h.PressShift(100, true)); // 0ms pass
        CHECK(h.PressWin(102, true));
        CHECK(h.PressF23(104, true));
        CHECK(h.sentBatches.size() == 1);
        const auto& rec = h.sentBatches[0];
        CHECK(rec.size() == 3);
        CHECK(rec[0].vk == KeyHookLogic::VK_MENU_MASK && rec[0].flags == 0);
        CHECK(rec[1].vk == KeyHookLogic::VK_MENU_MASK && rec[1].flags == KEYEVENTF_KEYUP);
        CHECK(rec[2].vk == VK_LSHIFT && rec[2].flags == KEYEVENTF_KEYUP);
    }
}

void TestTrailingReleaseWindow() {
    // Within 80ms: trailing LShift Up and LWin Up are swallowed (1-shot)
    {
        TestHarness h;
        CHECK(h.PressWin(100, true));
        CHECK(h.PressShift(102, true));
        CHECK(h.PressF23(104, true));
        CHECK(h.PressF23(150, false));
        CHECK(h.PressShift(152, false)); // < 230ms -> swallowed
        CHECK(h.PressWin(155, false));   // < 230ms -> swallowed

        // Subsequent immediate LShift press (< 230ms) passes cleanly (1-shot already consumed)
        CHECK(!h.PressShift(190, true));
        CHECK(!h.PressShift(210, false));
    }

    // At/after 80ms: trailing Up is NOT swallowed
    {
        TestHarness h;
        CHECK(h.PressWin(100, true));
        CHECK(h.PressShift(102, true));
        CHECK(h.PressF23(104, true));
        CHECK(h.PressF23(150, false));
        CHECK(!h.PressShift(230, false)); // 150 + 80 == 230 -> passed through
        CHECK(!h.PressWin(235, false));   // passed through
    }
}

void TestTapsHoldAndPtt() {
    Config cfg;
    cfg.action1    = Action::MicMute;
    cfg.action2    = Action::PlayPause;
    cfg.action3    = Action::NextTrack;
    cfg.action4    = Action::PrevTrack;
    cfg.holdAction = Action::CustomApp;

    // 1..4 taps
    for (int taps = 1; taps <= 4; ++taps) {
        TestHarness h(cfg);
        ULONGLONG t = 100;
        for (int i = 0; i < taps; ++i) {
            h.PressWin(t, true);
            h.PressShift(t + 2, true);
            h.PressF23(t + 4, true);
            h.PressF23(t + 40, false);
            h.PressShift(t + 42, false);
            h.PressWin(t + 45, false);
            t += 100;
        }
        h.logic.OnMultiPressTimer();
        CHECK(h.actions.size() == 1);
        Action expected = (taps == 1) ? cfg.action1
                        : (taps == 2) ? cfg.action2
                        : (taps == 3) ? cfg.action3
                                      : cfg.action4;
        CHECK(h.actions[0] == expected);
    }

    // Hold action
    {
        TestHarness h(cfg);
        h.PressWin(100, true);
        h.PressShift(102, true);
        h.PressF23(104, true);
        h.logic.OnHoldTimer();
        CHECK(h.actions.size() == 1 && h.actions[0] == Action::CustomApp);
        h.PressF23(400, false);
        h.logic.OnMultiPressTimer();
        CHECK(h.actions.size() == 1); // No tap fired after hold
    }

    // PTT activate -> release
    {
        Config pttCfg = cfg;
        pttCfg.holdAction = Action::PushToTalk;
        TestHarness h(pttCfg);
        h.PressWin(100, true);
        h.PressShift(102, true);
        h.PressF23(104, true);
        h.logic.OnHoldTimer();
        CHECK(h.logic.IsPttActive());
        CHECK(h.pttEvents.size() == 1 && h.pttEvents[0].active && !h.pttEvents[0].silent);

        h.PressF23(400, false);
        CHECK(!h.logic.IsPttActive());
        CHECK(h.pttEvents.size() == 2 && !h.pttEvents[1].active && !h.pttEvents[1].silent);
    }

    // PTT forced silent mic re-mute on Uninstall
    {
        Config pttCfg = cfg;
        pttCfg.holdAction = Action::PushToTalk;
        TestHarness h(pttCfg);
        h.PressWin(100, true);
        h.PressShift(102, true);
        h.PressF23(104, true);
        h.logic.OnHoldTimer();
        CHECK(h.logic.IsPttActive());

        h.logic.ResetOnUninstall();
        CHECK(!h.logic.IsPttActive());
        CHECK(h.pttEvents.size() == 2 && !h.pttEvents[1].active && h.pttEvents[1].silent);
    }
}

void TestLostKeyUpRecovery() {
    // Win+L: LWin-up is lost on the secure desktop, next press must still work
    {
        TestHarness h;
        h.PressWin(1000, true);
        h.logic.OnWinPassTimer();
        CHECK(h.PressWin(1500, true)); // auto-repeat stays swallowed
        CHECK(h.logic.State() == KeyHookLogic::CopState::Passed);
        h.PressKey('L', 0x26, 1600, true);
        h.ClearLogs();

        CHECK(h.PressWin(9000, true));
        CHECK(h.logic.State() == KeyHookLogic::CopState::Waiting);
        CHECK(h.PressKey('E', 0x12, 9010, true));
        CHECK(h.sentBatches.size() == 1 && h.sentBatches[0].size() == 2);
        CHECK(h.sentBatches[0][0].vk == VK_LWIN && h.sentBatches[0][1].vk == 'E');
    }

    // Desktop switch while Copilot is held must not leave Win/Shift swallowed
    {
        Config cfg;
        cfg.holdAction = Action::PushToTalk;
        TestHarness h(cfg);
        h.PressWin(1000, true);
        h.PressShift(1002, true);
        h.PressF23(1004, true);
        h.logic.OnHoldTimer();
        CHECK(h.logic.IsPttActive());

        h.logic.ResetOnDesktopSwitch();
        CHECK(h.logic.State() == KeyHookLogic::CopState::Idle);
        CHECK(!h.logic.IsPttActive());
        CHECK(h.pttEvents.size() == 2 && !h.pttEvents[1].active && !h.pttEvents[1].silent);
        CHECK(!h.PressShift(1100, true));
        CHECK(!h.PressShift(1150, false));
        CHECK(h.PressF23(1200, true));
        CHECK(h.logic.State() == KeyHookLogic::CopState::Copilot);
    }
}

void TestImmediateTapDispatch() {
    Config cfg;
    cfg.action1    = Action::MicMute;
    cfg.action2    = Action::PlayPause;
    cfg.action3    = Action::NextTrack;
    cfg.action4    = Action::PinWindow;
    cfg.holdAction = Action::PushToTalk;

    // Fewer taps wait for the window, the 4th fires at once, extra taps are ignored
    {
        TestHarness h(cfg);
        for (int i = 0; i < 3; ++i) h.Tap(100 + i * 100);
        CHECK(h.actions.empty());
        h.Tap(400);
        CHECK(h.actions.size() == 1 && h.actions[0] == Action::PinWindow);
        h.Tap(500);
        CHECK(h.actions.size() == 1);
        CHECK(!h.setTimers.empty() && h.setTimers.back().timer == HookTimer::MultiPress);
        h.logic.OnMultiPressTimer();
        CHECK(h.actions.size() == 1);

        // The next burst starts from zero
        h.Tap(1000);
        CHECK(h.actions.size() == 1);
        h.logic.OnMultiPressTimer();
        CHECK(h.actions.size() == 2 && h.actions[1] == Action::MicMute);
    }

    // Only a single tap is mapped: no wait at all
    {
        Config single = cfg;
        single.action2 = single.action3 = single.action4 = Action::None;
        TestHarness h(single);
        h.Tap(100);
        CHECK(h.actions.size() == 1 && h.actions[0] == Action::MicMute);
        h.logic.OnMultiPressTimer();
        CHECK(h.actions.size() == 1);
    }

    // A gap in the mapping still waits for the longer burst
    {
        Config gap = cfg;
        gap.action2 = gap.action3 = Action::None;
        TestHarness h(gap);
        h.Tap(100);
        CHECK(h.actions.empty());
    }

    // Tap, then push-to-talk: the first tap must not leak into the next burst
    {
        TestHarness h(cfg);
        h.Tap(100);
        h.PressF23(200, true);
        h.logic.OnHoldTimer();
        CHECK(h.logic.IsPttActive());
        h.PressF23(900, false);
        h.Tap(2000);
        h.logic.OnMultiPressTimer();
        CHECK(h.actions.size() == 1 && h.actions[0] == Action::MicMute);
    }
}

void TestStaleTimerMessages() {
    Config cfg;
    cfg.action1    = Action::MicMute;
    cfg.action2    = Action::PlayPause;
    cfg.holdAction = Action::PushToTalk;

    // Hold timer delivered after the key is released must not open the microphone
    {
        TestHarness h(cfg);
        h.Tap(100);
        h.logic.OnHoldTimer();
        CHECK(!h.logic.IsPttActive());
        CHECK(h.pttEvents.empty());
        h.logic.OnMultiPressTimer();
        CHECK(h.actions.size() == 1 && h.actions[0] == Action::MicMute);
    }

    // Multi-press timer delivered during the next press must not split the burst
    {
        TestHarness h(cfg);
        h.Tap(100);
        h.PressF23(300, true);
        h.logic.OnMultiPressTimer();
        CHECK(h.actions.empty());
        h.PressF23(340, false);
        h.logic.OnMultiPressTimer();
        CHECK(h.actions.size() == 1 && h.actions[0] == Action::PlayPause);
    }
}

} // namespace

int main() {
    TestMagicTagPassthrough();
    TestVkPacketGuardAndUnicodeFlush();
    TestZeroLatencyLShiftInIdle();
    TestStandaloneWinTapAndAtomicEarlyFlush();
    TestStandardCopilotChordZeroLeak();
    TestLateF23AndReverseChordRecovery();
    TestTrailingReleaseWindow();
    TestTapsHoldAndPtt();
    TestLostKeyUpRecovery();
    TestImmediateTapDispatch();
    TestStaleTimerMessages();
    std::cout << "All 11 KeyHookLogic test suites passed.\n";
    return 0;
}

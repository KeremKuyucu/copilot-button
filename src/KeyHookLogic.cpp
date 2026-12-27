// KeyHookLogic.cpp – Donanımdan bağımsız Copilot tuşu durum makinesi
// Sıfır gecikmeli LShift, stuck-modifier kurtarma ve atomik early-flush mantığı.
// ──────────────────────────────────────────────────────────────────
#include "KeyHookLogic.hpp"
#include <utility>

static bool IsWinKey(DWORD vk) {
    return (vk == VK_LWIN);
}

static bool IsShiftKey(DWORD vk) {
    return (vk == VK_LSHIFT);
}

bool KeyHookLogic::IsOurInjectedKey(const KeyEvent& ev) {
    return (ev.dwExtraInfo == MAGIC_INJECTED_TAG);
}

bool KeyHookLogic::IsCopilotKey(const KeyEvent& ev) {
    // VK_PACKET (ör. Chrome Uzak Masaüstü KEYEVENTF_UNICODE) olaylarında scanCode
    // donanım tarama kodu değil UTF-16 karakter kodudur ('n' = 0x6E == SC_COP).
    if (ev.vkCode == VK_PACKET) {
        return false;
    }
    return (ev.vkCode == VK_COP1 ||
            ev.vkCode == VK_COP2 ||
            (ev.scanCode & 0xFF) == SC_COP);
}

void KeyHookLogic::Init(KeyHookHost host) {
    m_host = std::move(host);
}

void KeyHookLogic::UpdateConfig(const Config& cfg) {
    m_cfg = cfg;
}

void KeyHookLogic::EmitWinDown() {
    if (m_host.sendKeys) {
        m_host.sendKeys({
            { VK_LWIN, 0, KEYEVENTF_EXTENDEDKEY, true }
        });
    }
}

void KeyHookLogic::EmitWinUp() {
    if (m_host.sendKeys) {
        m_host.sendKeys({
            { VK_LWIN, 0, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP, true }
        });
    }
}

void KeyHookLogic::EmitWinTap() {
    if (m_host.sendKeys) {
        m_host.sendKeys({
            { VK_LWIN, 0, KEYEVENTF_EXTENDEDKEY, true },
            { VK_LWIN, 0, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP, true }
        });
    }
}

void KeyHookLogic::EmitWinTapKeepShift() {
    if (m_host.sendKeys) {
        m_host.sendKeys({
            { VK_LWIN,   0, KEYEVENTF_EXTENDEDKEY, true },
            { VK_LSHIFT, 0, 0,                     true },
            { VK_LWIN,   0, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP, true }
        });
    }
}

void KeyHookLogic::EmitWinAndShiftDown() {
    if (m_host.sendKeys) {
        m_host.sendKeys({
            { VK_LWIN,   0, KEYEVENTF_EXTENDEDKEY, true },
            { VK_LSHIFT, 0, 0,                     true }
        });
    }
}

void KeyHookLogic::EmitCopilotModifierRecovery(bool releaseWin, bool releaseShift) {
    if ((!releaseWin && !releaseShift) || !m_host.sendKeys) {
        return;
    }

    std::vector<SyntheticKey> batch;
    batch.reserve(4);
    batch.push_back({ VK_MENU_MASK, 0, 0,               false });
    batch.push_back({ VK_MENU_MASK, 0, KEYEVENTF_KEYUP, false });

    if (releaseShift) {
        batch.push_back({ VK_LSHIFT, 0, KEYEVENTF_KEYUP, true });
    }
    if (releaseWin) {
        batch.push_back({ VK_LWIN, 0, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP, true });
    }

    m_host.sendKeys(batch);
}

void KeyHookLogic::FlushWaitingWithKey(const KeyEvent& ev, bool includeShift) {
    if (!m_host.sendKeys) {
        return;
    }

    std::vector<SyntheticKey> batch;
    batch.reserve(3);
    batch.push_back({ VK_LWIN, 0, KEYEVENTF_EXTENDEDKEY, true });

    if (includeShift) {
        batch.push_back({ VK_LSHIFT, 0, 0, true });
    }

    SyntheticKey trig{};
    trig.useVkScan = false;
    if (ev.vkCode == VK_PACKET) {
        trig.vk    = 0;
        trig.scan  = static_cast<WORD>(ev.scanCode);
        trig.flags = KEYEVENTF_UNICODE;
    } else if (ev.vkCode == 0 && ev.scanCode != 0) {
        trig.vk    = 0;
        trig.scan  = static_cast<WORD>(ev.scanCode);
        trig.flags = KEYEVENTF_SCANCODE;
        if (ev.flags & LLKHF_EXTENDED) {
            trig.flags |= KEYEVENTF_EXTENDEDKEY;
        }
    } else {
        trig.vk    = static_cast<WORD>(ev.vkCode);
        trig.scan  = static_cast<WORD>(ev.scanCode);
        trig.flags = 0;
        if ((ev.flags & LLKHF_EXTENDED) && ev.vkCode != VK_RSHIFT) {
            trig.flags |= KEYEVENTF_EXTENDEDKEY;
        }
    }
    batch.push_back(trig);

    m_host.sendKeys(batch);
}

void KeyHookLogic::OnWinPassTimer() {
    if (m_host.killTimer) {
        m_host.killTimer(HookTimer::WinPass);
    }
    if (m_copState == CopState::Waiting) {
        m_copState = CopState::Passed;
        if (m_shiftSuppressed) {
            m_shiftSuppressed  = false;
            m_lshiftPassedDown = true;
            EmitWinAndShiftDown();
        } else {
            EmitWinDown();
        }
    }
}

void KeyHookLogic::OnHoldTimer() {
    if (m_host.killTimer) {
        m_host.killTimer(HookTimer::Hold);
    }
    // KillTimer kuyruktaki WM_TIMER'ı silmez; tuş bırakıldıysa bas-konuş mikrofonu açık bırakmasın.
    if (!m_isKeyDown) {
        return;
    }
    m_holdTriggered = true;

    if (m_cfg.holdAction == Action::PushToTalk) {
        m_pttActive = true;
        if (m_host.onPttChanged) {
            m_host.onPttChanged(true, false);
        }
    } else if (m_cfg.holdAction != Action::None) {
        if (m_host.onAction) {
            m_host.onAction(m_cfg.holdAction);
        }
    }
}

void KeyHookLogic::OnMultiPressTimer() {
    if (m_host.killTimer) {
        m_host.killTimer(HookTimer::MultiPress);
    }
    // Tuş yeniden basılıyken gelen gecikmiş WM_TIMER seriyi bölmesin; bırakınca zamanlayıcı yeniden kurulur.
    if (m_isKeyDown) {
        return;
    }

    const int  count      = m_tapCount;
    const bool dispatched = m_tapsDispatched;
    ResetTaps();

    if (!dispatched) {
        DispatchTaps(count);
    }
}

Action KeyHookLogic::ActionForTaps(int count) const {
    switch (count) {
        case 1:  return m_cfg.action1;
        case 2:  return m_cfg.action2;
        case 3:  return m_cfg.action3;
        case 4:  return m_cfg.action4;
        default: return Action::None;
    }
}

bool KeyHookLogic::HasActionAboveTaps(int count) const {
    for (int i = count + 1; i <= MAX_TAPS; ++i) {
        if (ActionForTaps(i) != Action::None) {
            return true;
        }
    }
    return false;
}

void KeyHookLogic::DispatchTaps(int count) {
    const Action act = ActionForTaps(count);
    if (act != Action::None && m_host.onAction) {
        m_host.onAction(act);
    }
}

void KeyHookLogic::ResetTaps() {
    m_tapCount       = 0;
    m_tapsDispatched = false;
}

void KeyHookLogic::ResetOnUninstall() {
    if (m_host.killTimer) {
        m_host.killTimer(HookTimer::Hold);
        m_host.killTimer(HookTimer::MultiPress);
        m_host.killTimer(HookTimer::WinPass);
    }
    if (m_pttActive) {
        m_pttActive = false;
        if (m_host.onPttChanged) {
            m_host.onPttChanged(false, true);
        }
    }
}

void KeyHookLogic::ResetOnDesktopSwitch() {
    if (m_host.killTimer) {
        m_host.killTimer(HookTimer::Hold);
        m_host.killTimer(HookTimer::MultiPress);
        m_host.killTimer(HookTimer::WinPass);
    }

    m_isKeyDown              = false;
    m_holdTriggered          = false;
    ResetTaps();
    m_copState               = CopState::Idle;
    m_shiftSuppressed        = false;
    m_lshiftPassedDown       = false;
    m_copSawWin              = false;
    m_copSawShift            = false;
    m_swallowTrailingWinUp   = false;
    m_swallowTrailingShiftUp = false;

    if (m_pttActive) {
        m_pttActive = false;
        if (m_host.onPttChanged) {
            m_host.onPttChanged(false, false);
        }
    }
}

bool KeyHookLogic::HandleWinKey(const KeyEvent& ev, ULONGLONG nowMs) {
    if (ev.isDown) {
        const bool isRepeat = (nowMs - m_lastWinDownMs) < WIN_REPEAT_GAP_MS;
        m_lastWinDownMs = nowMs;

        if (m_copState == CopState::Copilot) {
            m_copSawWin = true;
            return true;
        }
        if (m_copState == CopState::Waiting ||
            (m_copState == CopState::Passed && isRepeat)) {
            return true;
        }
        // Passed + uzun ara: önceki LWin-up kaçırılmış (ör. Win+L); yeni basış olarak işle.

        if (m_swallowTrailingWinUp) {
            if (nowMs < m_copilotJustReleased) {
                return true;
            }
            m_swallowTrailingWinUp = false;
        }

        m_copState = CopState::Waiting;
        if (m_host.killTimer) m_host.killTimer(HookTimer::WinPass);
        if (m_host.setTimer)  m_host.setTimer(HookTimer::WinPass, WIN_PASS_DELAY_MS);
        return true;
    }

    // Up
    if (m_copState == CopState::Copilot) {
        m_copSawWin = false;
        return true;
    }

    if (m_swallowTrailingWinUp) {
        m_swallowTrailingWinUp = false;
        if (nowMs < m_copilotJustReleased) {
            return true;
        }
    }

    if (m_copState == CopState::Waiting) {
        if (m_host.killTimer) m_host.killTimer(HookTimer::WinPass);
        m_copState = CopState::Idle;
        if (m_shiftSuppressed) {
            m_shiftSuppressed  = false;
            m_lshiftPassedDown = true;
            EmitWinTapKeepShift();
        } else {
            EmitWinTap();
        }
        return true;
    }

    if (m_copState == CopState::Passed) {
        m_copState = CopState::Idle;
        EmitWinUp();
        return true;
    }

    return false;
}

bool KeyHookLogic::HandleShiftKey(const KeyEvent& ev, ULONGLONG nowMs) {
    if (ev.isDown) {
        if (m_copState == CopState::Copilot) {
            m_copSawShift = true;
            return true;
        }
        if (m_copState == CopState::Waiting) {
            if (m_lshiftPassedDown && m_host.isLShiftPhysicallyDown && !m_host.isLShiftPhysicallyDown()) {
                m_lshiftPassedDown = false;
            }
            if (!m_lshiftPassedDown) {
                m_shiftSuppressed = true;
                return true;
            }
            return false;
        }

        if (m_swallowTrailingShiftUp) {
            if (nowMs < m_copilotJustReleased) {
                return true;
            }
            m_swallowTrailingShiftUp = false;
        }

        m_lshiftPassedDown = true;
        return false;
    }

    // Up
    if (m_copState == CopState::Copilot) {
        m_shiftSuppressed = false;
        m_copSawShift     = false;
        return true;
    }

    if (m_swallowTrailingShiftUp) {
        m_swallowTrailingShiftUp = false;
        if (nowMs < m_copilotJustReleased) {
            m_shiftSuppressed = false;
            return true;
        }
    }

    if (m_shiftSuppressed) {
        m_shiftSuppressed = false;
        return true;
    }

    m_lshiftPassedDown = false;
    return false;
}

bool KeyHookLogic::HandleCopilotKey(const KeyEvent& ev, ULONGLONG nowMs) {
    if (ev.isDown) {
        if (m_isKeyDown) {
            return true;
        }

        if (m_host.killTimer) m_host.killTimer(HookTimer::WinPass);

        CopState prevCopState   = m_copState;
        bool wasShiftSuppressed = m_shiftSuppressed;
        bool wasWinPassed       = (prevCopState == CopState::Passed);
        bool wasShiftPassed     = !wasShiftSuppressed &&
                                  (m_lshiftPassedDown ||
                                   (m_host.isLShiftPhysicallyDown && m_host.isLShiftPhysicallyDown()));

        m_copState               = CopState::Copilot;
        m_shiftSuppressed        = false;
        m_lshiftPassedDown       = false;
        m_copSawWin              = (prevCopState == CopState::Waiting ||
                                    prevCopState == CopState::Passed);
        m_copSawShift            = (wasShiftSuppressed || wasShiftPassed);
        m_swallowTrailingWinUp   = false;
        m_swallowTrailingShiftUp = false;
        m_isKeyDown              = true;
        m_holdTriggered          = false;

        if (wasWinPassed || wasShiftPassed) {
            EmitCopilotModifierRecovery(wasWinPassed, wasShiftPassed);
        }

        if (m_host.killTimer) m_host.killTimer(HookTimer::MultiPress);
        if (m_host.setTimer)  m_host.setTimer(HookTimer::Hold, m_cfg.holdMs);
        return true;
    }

    // Up
    if (!m_isKeyDown) {
        return true;
    }

    m_isKeyDown              = false;
    m_copState               = CopState::Idle;
    m_shiftSuppressed        = false;
    m_swallowTrailingWinUp   = m_copSawWin;
    m_swallowTrailingShiftUp = m_copSawShift;
    m_copSawWin              = false;
    m_copSawShift            = false;
    m_copilotJustReleased    = nowMs + TRAILING_RELEASE_MS;

    if (m_host.killTimer) m_host.killTimer(HookTimer::Hold);

    if (m_pttActive) {
        m_pttActive = false;
        ResetTaps();
        if (m_host.onPttChanged) {
            m_host.onPttChanged(false, false);
        }
        return true;
    }

    if (m_holdTriggered) {
        ResetTaps();
        return true;
    }

    m_tapCount++;
    if (m_host.killTimer) m_host.killTimer(HookTimer::MultiPress);
    if (m_host.setTimer)  m_host.setTimer(HookTimer::MultiPress, m_cfg.doubleTapMs);

    // Daha uzun bir seriye eylem atanmamışsa beklemeye gerek yok. Zamanlayıcı yine de çalışır:
    // aynı serideki fazladan tıklamalar yeni bir tek tıklama sayılmaz.
    if (!m_tapsDispatched && !HasActionAboveTaps(m_tapCount)) {
        m_tapsDispatched = true;
        DispatchTaps(m_tapCount);
    }
    return true;
}

bool KeyHookLogic::HandleOtherKey(const KeyEvent& ev) {
    if (ev.isDown && m_copState == CopState::Waiting) {
        if (m_host.killTimer) m_host.killTimer(HookTimer::WinPass);
        m_copState = CopState::Passed;
        bool includeShift = m_shiftSuppressed;
        if (includeShift) {
            m_shiftSuppressed  = false;
            m_lshiftPassedDown = true;
        }
        FlushWaitingWithKey(ev, includeShift);
        return true;
    }
    return false;
}

bool KeyHookLogic::ProcessKeyEvent(const KeyEvent& ev, ULONGLONG nowMs) {
    if (IsOurInjectedKey(ev)) {
        return false;
    }
    if (IsWinKey(ev.vkCode)) {
        return HandleWinKey(ev, nowMs);
    }
    if (IsShiftKey(ev.vkCode)) {
        return HandleShiftKey(ev, nowMs);
    }
    if (IsCopilotKey(ev)) {
        return HandleCopilotKey(ev, nowMs);
    }
    return HandleOtherKey(ev);
}

// KeyHook.cpp – WH_KEYBOARD_LL Win32 adaptörü
// Durum makinesi mantığı KeyHookLogic içinde izole edilmiştir.
// ──────────────────────────────────────────────────────────────────
#include "KeyHook.hpp"
#include <vector>

KeyHook* KeyHook::s_instance = nullptr;

// ─────────────────────────────────────────────
//  Güvenli Tuş Enjeksiyonu (SendInput)
//  Tüm enjeksiyonlara MAGIC_INJECTED_TAG verilir,
//  böylece hook döngüsüne asla girmezler.
// ─────────────────────────────────────────────
static INPUT BuildKeyboardInput(const SyntheticKey& sk) {
    INPUT in = {};
    in.type           = INPUT_KEYBOARD;
    in.ki.wVk         = sk.vk;
    in.ki.wScan       = sk.useVkScan
        ? static_cast<WORD>(MapVirtualKeyW(sk.vk, MAPVK_VK_TO_VSC))
        : sk.scan;
    in.ki.dwFlags     = sk.flags;
    in.ki.dwExtraInfo = KeyHookLogic::MAGIC_INJECTED_TAG;
    return in;
}

static void SendSyntheticKeys(const std::vector<SyntheticKey>& keys) {
    if (keys.empty()) {
        return;
    }
    std::vector<INPUT> inputs;
    inputs.reserve(keys.size());
    for (const auto& sk : keys) {
        inputs.push_back(BuildKeyboardInput(sk));
    }
    SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
}

// ─────────────────────────────────────────────
//  Kurulum / Kaldırma
// ─────────────────────────────────────────────
bool KeyHook::Install(ActionCallback cb, HWND msgWnd, PttStateCallback onPttChanged) {
    m_callback     = std::move(cb);
    m_msgWnd       = msgWnd;
    m_onPttChanged = std::move(onPttChanged);
    s_instance     = this;

    KeyHookHost host{};
    host.sendKeys = [](const std::vector<SyntheticKey>& keys) {
        SendSyntheticKeys(keys);
    };
    host.setTimer = [this](HookTimer timer, DWORD ms) {
        if (!m_msgWnd) {
            return;
        }
        TIMERPROC proc = nullptr;
        switch (timer) {
            case HookTimer::Hold:       proc = OnHoldTimer; break;
            case HookTimer::MultiPress: proc = OnMultiPressTimer; break;
            case HookTimer::WinPass:    proc = OnWinPassTimer; break;
        }
        SetTimer(m_msgWnd, static_cast<UINT_PTR>(timer), ms, proc);
    };
    host.killTimer = [this](HookTimer timer) {
        if (m_msgWnd) {
            KillTimer(m_msgWnd, static_cast<UINT_PTR>(timer));
        }
    };
    host.isLShiftPhysicallyDown = []() {
        return (GetAsyncKeyState(VK_LSHIFT) & 0x8000) != 0;
    };
    host.onAction = [this](Action act) {
        if (m_callback) {
            m_callback(act);
        }
    };
    host.onPttChanged = [this](bool active, bool silent) {
        if (m_onPttChanged) {
            m_onPttChanged(active, silent);
        }
    };
    m_logic.Init(std::move(host));

    m_hook = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelProc, GetModuleHandleW(nullptr), 0);
    if (!m_hook) {
        return false;
    }

    m_deskHook = SetWinEventHook(EVENT_SYSTEM_DESKTOPSWITCH, EVENT_SYSTEM_DESKTOPSWITCH,
                                 nullptr, OnDesktopSwitch, 0, 0, WINEVENT_OUTOFCONTEXT);
    return true;
}

KeyHook::~KeyHook() { Uninstall(); }

void KeyHook::Uninstall() {
    if (m_hook) {
        UnhookWindowsHookEx(m_hook);
        m_hook = nullptr;
    }
    if (m_deskHook) {
        UnhookWinEvent(m_deskHook);
        m_deskHook = nullptr;
    }
    m_logic.ResetOnUninstall();
}

void KeyHook::UpdateConfig(const Config& cfg) {
    m_logic.UpdateConfig(cfg);
}

void CALLBACK KeyHook::OnDesktopSwitch(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
    if (s_instance) {
        s_instance->m_logic.ResetOnDesktopSwitch();
    }
}

void CALLBACK KeyHook::OnWinPassTimer(HWND, UINT, UINT_PTR, DWORD) {
    if (s_instance) {
        s_instance->m_logic.OnWinPassTimer();
    }
}

void CALLBACK KeyHook::OnHoldTimer(HWND, UINT, UINT_PTR, DWORD) {
    if (s_instance) {
        s_instance->m_logic.OnHoldTimer();
    }
}

void CALLBACK KeyHook::OnMultiPressTimer(HWND, UINT, UINT_PTR, DWORD) {
    if (s_instance) {
        s_instance->m_logic.OnMultiPressTimer();
    }
}

// ─────────────────────────────────────────────
//  Ana Klavye Kancası (LowLevelProc)
// ─────────────────────────────────────────────
LRESULT CALLBACK KeyHook::LowLevelProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode < 0)
        return CallNextHookEx(nullptr, nCode, wParam, lParam);

    auto* kb = reinterpret_cast<KBDLLHOOKSTRUCT*>(lParam);
    auto* h  = s_instance;
    if (!h) return CallNextHookEx(nullptr, nCode, wParam, lParam);

    KeyEvent ev{};
    ev.vkCode      = kb->vkCode;
    ev.scanCode    = kb->scanCode;
    ev.flags       = kb->flags;
    ev.dwExtraInfo = kb->dwExtraInfo;
    ev.isDown      = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);

    if (h->m_logic.ProcessKeyEvent(ev, GetTickCount64())) {
        return 1;
    }

    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

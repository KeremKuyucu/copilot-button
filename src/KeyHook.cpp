// KeyHook.cpp – WH_KEYBOARD_LL Win32 adaptörü
// Durum makinesi mantığı KeyHookLogic içinde izole edilmiştir.
// ──────────────────────────────────────────────────────────────────
#include "KeyHook.hpp"
#include <vector>

KeyHook* KeyHook::s_instance = nullptr;

static constexpr UINT WM_HOOK_RENEW = WM_APP + 1;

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
bool KeyHook::Install(ActionCallback cb, PttStateCallback onPttChanged) {
    if (m_thread) {
        return false;
    }
    m_callback     = std::move(cb);
    m_onPttChanged = std::move(onPttChanged);
    s_instance     = this;

    KeyHookHost host{};
    host.sendKeys = [](const std::vector<SyntheticKey>& keys) {
        SendSyntheticKeys(keys);
    };
    host.setTimer = [this](HookTimer timer, DWORD ms) {
        if (!m_timerWnd) {
            return;
        }
        TIMERPROC proc = nullptr;
        switch (timer) {
            case HookTimer::Hold:       proc = OnHoldTimer; break;
            case HookTimer::MultiPress: proc = OnMultiPressTimer; break;
            case HookTimer::WinPass:    proc = OnWinPassTimer; break;
        }
        SetTimer(m_timerWnd, static_cast<UINT_PTR>(timer), ms, proc);
    };
    host.killTimer = [this](HookTimer timer) {
        if (m_timerWnd) {
            KillTimer(m_timerWnd, static_cast<UINT_PTR>(timer));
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

    m_ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!m_ready) {
        return false;
    }
    m_thread = CreateThread(nullptr, 0, ThreadProc, this, 0, &m_threadId);
    if (m_thread) {
        // Kurulum başarısızsa thread hemen biter
        HANDLE waits[] = { m_ready, m_thread };
        WaitForMultipleObjects(2, waits, FALSE, INFINITE);
    }
    const bool installed = m_thread && WaitForSingleObject(m_ready, 0) == WAIT_OBJECT_0;
    CloseHandle(m_ready);
    m_ready = nullptr;

    if (!installed) {
        Uninstall();
    }
    return installed;
}

KeyHook::~KeyHook() { Uninstall(); }

void KeyHook::Uninstall() {
    if (m_thread) {
        PostThreadMessageW(m_threadId, WM_QUIT, 0, 0);
        WaitForSingleObject(m_thread, INFINITE);
        CloseHandle(m_thread);
        m_thread   = nullptr;
        m_threadId = 0;
    }
    // Kanca thread'i bitti; durum makinesine buradan güvenle erişilir.
    m_logic.ResetOnUninstall();
}

void KeyHook::RequestRenew() {
    if (m_thread) {
        PostThreadMessageW(m_threadId, WM_HOOK_RENEW, 0, 0);
    }
}

// ─────────────────────────────────────────────
//  Kanca thread'i
// ─────────────────────────────────────────────
DWORD WINAPI KeyHook::ThreadProc(LPVOID param) {
    static_cast<KeyHook*>(param)->RunHookThread();
    return 0;
}

void KeyHook::RunHookThread() {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    m_timerWnd = CreateWindowExW(0, L"STATIC", nullptr, 0, 0, 0, 0, 0,
                                 HWND_MESSAGE, nullptr, hInst, nullptr);
    if (m_timerWnd) {
        m_hook = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelProc, hInst, 0);
    }

    if (m_hook) {
        m_deskHook = SetWinEventHook(EVENT_SYSTEM_DESKTOPSWITCH, EVENT_SYSTEM_DESKTOPSWITCH,
                                     nullptr, OnDesktopSwitch, 0, 0, WINEVENT_OUTOFCONTEXT);
        SetEvent(m_ready);

        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (!msg.hwnd && msg.message == WM_HOOK_RENEW) {
                Renew();
                continue;
            }
            DispatchMessageW(&msg);
        }
    }

    if (m_deskHook) {
        UnhookWinEvent(m_deskHook);
        m_deskHook = nullptr;
    }
    if (m_hook) {
        UnhookWindowsHookEx(m_hook);
        m_hook = nullptr;
    }
    if (m_timerWnd) {
        DestroyWindow(m_timerWnd);
        m_timerWnd = nullptr;
    }
}

// Windows'un sessizce düşürmüş olabileceği kancayı tazeler ve kaçan tuş bırakmaları temizler.
void KeyHook::Renew() {
    m_logic.ResetOnDesktopSwitch();

    // Önce yenisi kurulur; kurulamazsa eskisi yerinde kalır.
    HHOOK fresh = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelProc, GetModuleHandleW(nullptr), 0);
    if (!fresh) {
        return;
    }
    if (m_hook) {
        UnhookWindowsHookEx(m_hook);
    }
    m_hook = fresh;
}

void KeyHook::UpdateConfig(const Config& cfg) {
    m_logic.UpdateConfig(cfg);
}

void CALLBACK KeyHook::OnDesktopSwitch(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
    if (s_instance) {
        s_instance->Renew();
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

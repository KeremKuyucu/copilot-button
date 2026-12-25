#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <functional>
#include "Config.hpp"
#include "KeyHookLogic.hpp"

// ─────────────────────────────────────────────
//  Timer ID'leri
// ─────────────────────────────────────────────
static constexpr UINT TIMER_ID_HOLD       = static_cast<UINT>(HookTimer::Hold);
static constexpr UINT TIMER_ID_MULTIPRESS = static_cast<UINT>(HookTimer::MultiPress);
static constexpr UINT TIMER_ID_WIN_PASS   = static_cast<UINT>(HookTimer::WinPass);

using ActionCallback   = std::function<void(Action)>;
using PttStateCallback = std::function<void(bool active, bool silent)>;

class KeyHook {
public:
    KeyHook() = default;
    ~KeyHook();

    bool Install(ActionCallback cb, HWND msgWnd, PttStateCallback onPttChanged = nullptr);
    void Uninstall();
    void UpdateConfig(const Config& cfg);

private:
    static LRESULT CALLBACK LowLevelProc(int nCode, WPARAM wParam, LPARAM lParam);

    // Zamanlayıcı geri dönüşleri
    static void CALLBACK OnHoldTimer(HWND, UINT, UINT_PTR, DWORD);
    static void CALLBACK OnMultiPressTimer(HWND, UINT, UINT_PTR, DWORD);
    static void CALLBACK OnWinPassTimer(HWND, UINT, UINT_PTR, DWORD);

    // Kilit ekranı / UAC gibi masaüstü değişimleri
    static void CALLBACK OnDesktopSwitch(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);

    static KeyHook* s_instance;

    HHOOK            m_hook       = nullptr;
    HWINEVENTHOOK    m_deskHook   = nullptr;
    HWND             m_msgWnd     = nullptr;   // SetTimer için pencere
    ActionCallback   m_callback;
    PttStateCallback m_onPttChanged;
    KeyHookLogic     m_logic;
};

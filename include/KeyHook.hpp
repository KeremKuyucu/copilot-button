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

// Kanca, zamanlayıcılar ve durum makinesi kendi thread'inde çalışır; böylece yavaş bir eylem
// (uygulama başlatma, ses aygıtı) klavyeyi bekletmez ve Windows kancayı düşürmez.
class KeyHook {
public:
    KeyHook() = default;
    ~KeyHook();

    // Geri çağrılar kanca thread'inde çalışır: beklememeli, işi PostMessageW ile devretmelidir.
    // Tek istisna Uninstall'ın sessiz PTT bildirimidir; Uninstall'ı çağıran thread'de gelir.
    bool Install(ActionCallback cb, PttStateCallback onPttChanged = nullptr);
    void Uninstall();
    // Install'dan önce çağrılmalıdır.
    void UpdateConfig(const Config& cfg);
    // Kancayı yeniden kurar (uykudan dönüş); herhangi bir thread'den çağrılabilir.
    void RequestRenew();

private:
    static DWORD WINAPI ThreadProc(LPVOID param);
    void RunHookThread();
    void Renew();

    static LRESULT CALLBACK LowLevelProc(int nCode, WPARAM wParam, LPARAM lParam);

    // Zamanlayıcı geri dönüşleri
    static void CALLBACK OnHoldTimer(HWND, UINT, UINT_PTR, DWORD);
    static void CALLBACK OnMultiPressTimer(HWND, UINT, UINT_PTR, DWORD);
    static void CALLBACK OnWinPassTimer(HWND, UINT, UINT_PTR, DWORD);

    // Kilit ekranı / UAC gibi masaüstü değişimleri
    static void CALLBACK OnDesktopSwitch(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);

    static KeyHook* s_instance;

    HANDLE           m_thread     = nullptr;
    DWORD            m_threadId   = 0;
    HANDLE           m_ready      = nullptr;   // Kurulum sonucu belli olunca işaretlenir

    // Yalnızca kanca thread'i kullanır
    HHOOK            m_hook       = nullptr;
    HWINEVENTHOOK    m_deskHook   = nullptr;
    HWND             m_timerWnd   = nullptr;   // SetTimer için ileti penceresi
    ActionCallback   m_callback;
    PttStateCallback m_onPttChanged;
    KeyHookLogic     m_logic;
};

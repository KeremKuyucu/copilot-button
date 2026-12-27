#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdint>
#include <functional>
#include <vector>
#include "Config.hpp"

// ─────────────────────────────────────────────
//  Saf durum makinesi tipleri (Win32 API çağrısı içermez)
// ─────────────────────────────────────────────
enum class HookTimer {
    Hold       = 1,
    MultiPress = 2,
    WinPass    = 3
};

struct KeyEvent {
    DWORD     vkCode      = 0;
    DWORD     scanCode    = 0;
    DWORD     flags       = 0;
    ULONG_PTR dwExtraInfo = 0;
    bool      isDown      = false;
};

struct SyntheticKey {
    WORD  vk        = 0;
    WORD  scan      = 0;
    DWORD flags     = 0;
    bool  useVkScan = true;  // true: host wScan'i MapVirtualKeyW(vk) ile doldurur
};

struct KeyHookHost {
    std::function<void(const std::vector<SyntheticKey>&)> sendKeys;
    std::function<void(HookTimer, DWORD)>                 setTimer;
    std::function<void(HookTimer)>                        killTimer;
    std::function<bool()>                                 isLShiftPhysicallyDown;
    std::function<void(Action)>                           onAction;
    std::function<void(bool active, bool silent)>         onPttChanged;
};

class KeyHookLogic {
public:
    static constexpr DWORD     VK_COP1             = 0x86;       // VK_F23
    static constexpr DWORD     VK_COP2             = 0xB6;       // VK_LAUNCH_APP1
    static constexpr DWORD     SC_COP              = 0x06E;      // SC06E
    static constexpr WORD      VK_MENU_MASK        = 0xE8;       // Başlat Menüsü / Yapışkan Tuşlar maskesi
    static constexpr ULONG_PTR MAGIC_INJECTED_TAG  = 0xC0F1107;  // Öz-enjeksiyon imzası
    static constexpr DWORD     WIN_PASS_DELAY_MS   = 25;
    static constexpr ULONGLONG TRAILING_RELEASE_MS = 80;
    static constexpr ULONGLONG WIN_REPEAT_GAP_MS   = 1500;       // Bundan uzun aradan sonraki LWin-down otomatik tekrar olamaz
    static constexpr int       MAX_TAPS            = 4;

    enum class CopState { Idle, Waiting, Copilot, Passed };

    void Init(KeyHookHost host);
    void UpdateConfig(const Config& cfg);

    // true döndürürse olay yutulur (hook zincirinde return 1), false ise geçirilir.
    bool ProcessKeyEvent(const KeyEvent& ev, ULONGLONG nowMs);

    void OnWinPassTimer();
    void OnHoldTimer();
    void OnMultiPressTimer();
    void ResetOnUninstall();
    // Masaüstü değişiminde (kilit ekranı, UAC) ve uykuda tuş bırakma olayları hook'a ulaşmaz; durumu temizler.
    void ResetOnDesktopSwitch();

    static bool IsOurInjectedKey(const KeyEvent& ev);
    static bool IsCopilotKey(const KeyEvent& ev);

    CopState State() const { return m_copState; }
    bool     IsPttActive() const { return m_pttActive; }

private:
    bool HandleWinKey(const KeyEvent& ev, ULONGLONG nowMs);
    bool HandleShiftKey(const KeyEvent& ev, ULONGLONG nowMs);
    bool HandleCopilotKey(const KeyEvent& ev, ULONGLONG nowMs);
    bool HandleOtherKey(const KeyEvent& ev);

    Action ActionForTaps(int count) const;
    bool   HasActionAboveTaps(int count) const;
    void   DispatchTaps(int count);
    void   ResetTaps();

    void EmitWinDown();
    void EmitWinUp();
    void EmitWinTap();
    void EmitWinTapKeepShift();
    void EmitWinAndShiftDown();
    void EmitCopilotModifierRecovery(bool releaseWin, bool releaseShift);
    void FlushWaitingWithKey(const KeyEvent& ev, bool includeShift);

    KeyHookHost m_host;
    Config      m_cfg;

    bool      m_isKeyDown              = false;
    bool      m_holdTriggered          = false;
    bool      m_pttActive              = false;
    int       m_tapCount               = 0;
    bool      m_tapsDispatched         = false;  // Seri süre dolmadan çalıştırıldı; kalan tıklamalar yok sayılır

    CopState  m_copState               = CopState::Idle;
    bool      m_shiftSuppressed        = false;
    bool      m_lshiftPassedDown       = false;
    bool      m_copSawWin              = false;
    bool      m_copSawShift            = false;
    bool      m_swallowTrailingWinUp   = false;
    bool      m_swallowTrailingShiftUp = false;
    ULONGLONG m_copilotJustReleased    = 0;
    ULONGLONG m_lastWinDownMs          = 0;
};

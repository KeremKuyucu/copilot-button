// main.cpp – Copilot Button (Hafif, tek parça sistem tepsisi ve klavye denetleyicisi)
// Konsol penceresi açılmaz (-mwindows / SUBSYSTEM:WINDOWS)
// Normal kullanıcı yetkisiyle çalışır; kurulum ve otomatik başlatma installer/ içindedir.

#include <windows.h>
#include <objbase.h>
#include <string>
#include <shellapi.h>
#include <shobjidl.h>

#include "Config.hpp"
#include "KeyHook.hpp"
#include "Audio.hpp"
#include "Actions.hpp"
#include "MicOverlay.hpp"
#include "Tray.hpp"

// ─────────────────────────────────────────────
//  Özel mesajlar (Thread-safe dahili bildirimler)
// ─────────────────────────────────────────────
static constexpr UINT WM_USER_MIC_STATE_CHANGED    = WM_USER + 101;
static constexpr UINT WM_USER_ACTION               = WM_USER + 102;   // wParam: Action
static constexpr UINT WM_USER_PTT_CHANGED          = WM_USER + 103;   // wParam: bas-konuş etkin mi
static constexpr UINT WM_USER_AUDIO_DEVICE_CHANGED = WM_USER + 105;

static const wchar_t* APP_WND_CLASS   = L"CopilotButtonHost";
static const wchar_t* APP_MUTEX_NAME  = L"Local\\CopilotButton_SingleInstance_Mutex";
static const wchar_t* APP_ID          = L"KeremKuyucu.CopilotButton";

static Config          g_cfg;
static MicOverlay*     g_pMicOverlay     = nullptr;
static KeyHook*        g_pHook           = nullptr;
static TrayManager*    g_pTray           = nullptr;
static UINT            g_uTaskbarRestart = 0;
static HANDLE          g_hAppMutex       = nullptr;
static bool            g_pttActive       = false;   // Mikrofonu bas-konuş açtı

static void UpdateMicBadge() {
    if (g_pMicOverlay) {
        g_pMicOverlay->SetMuted(GetMicMuteState());
    }
}

static LRESULT CALLBACK HostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == g_uTaskbarRestart) {
        if (g_pTray) {
            g_pTray->Reinstall();
        }
        return 0;
    }

    switch (msg) {
        case WM_USER_TRAY_ICON:
            if (g_pTray) {
                g_pTray->HandleMessage(wParam, lParam);
            }
            return 0;

        case WM_USER_ACTION:
            DispatchAction(static_cast<Action>(wParam), g_cfg);
            UpdateMicBadge();
            return 0;

        case WM_USER_PTT_CHANGED:
            g_pttActive = (wParam != 0);
            HandlePttStateChanged(g_pttActive, false, g_cfg);
            UpdateMicBadge();
            return 0;

        case WM_USER_MIC_STATE_CHANGED:
            UpdateMicBadge();
            return 0;

        case WM_USER_AUDIO_DEVICE_CHANGED:
            RefreshMicNotification();
            UpdateMicBadge();
            return 0;

        case WM_POWERBROADCAST:
            if (wParam == PBT_APMRESUMEAUTOMATIC && g_pHook) {
                g_pHook->RequestRenew();
            }
            return TRUE;

        case WM_SETTINGCHANGE:
        case WM_DISPLAYCHANGE:
            if (g_pMicOverlay) {
                g_pMicOverlay->RefreshPosition();
            }
            return 0;

        case WM_CLOSE:
            if (g_pTray) {
                g_pTray->Uninstall();
            }
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// Komut satırı bayrağı denetimi (büyük/küçük harf duyarsız, tam argüman eşleşmesi)
static bool HasCommandLineFlag(const wchar_t* flag) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return false;

    bool found = false;
    for (int i = 1; i < argc && !found; ++i) {
        found = (_wcsicmp(argv[i], flag) == 0);
    }
    LocalFree(argv);
    return found;
}

// Pencere denetimi, farklı mutex adı kullanan ve yönetici olarak çalışan 4.0.0'ı da yakalar.
static bool EnsureSingleInstance() {
    g_hAppMutex = CreateMutexW(nullptr, TRUE, APP_MUTEX_NAME);
    if (!g_hAppMutex || GetLastError() == ERROR_ALREADY_EXISTS) return false;
    return FindWindowW(APP_WND_CLASS, nullptr) == nullptr;
}

// ─────────────────────────────────────────────
//  WinMain – Giriş noktası
// ─────────────────────────────────────────────
int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int) {
    if (HasCommandLineFlag(L"--version") || HasCommandLineFlag(L"/version")) {
        return 0;
    }

    if (!EnsureSingleInstance()) return 0;

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    SetCurrentProcessExplicitAppUserModelID(APP_ID);

    g_uTaskbarRestart = RegisterWindowMessageW(L"TaskbarCreated");

    // ── Gizli bildirim ve tray host penceresi ─────────────────────────
    WNDCLASSEXW wc     = {};
    wc.cbSize          = sizeof(wc);
    wc.hInstance       = hInst;
    wc.lpfnWndProc     = HostWndProc;
    wc.lpszClassName   = APP_WND_CLASS;
    RegisterClassExW(&wc);

    HWND hWnd = CreateWindowExW(0, APP_WND_CLASS, APP_WND_CLASS,
                                WS_POPUP, 0, 0, 0, 0,
                                nullptr, nullptr, hInst, nullptr);

    // ── Kalıcı Mikrofon Rozeti ────────────────────────────────────────
    MicOverlay micOverlay(g_cfg.hideBadgeFromCapture);
    g_pMicOverlay = &micOverlay;
    micOverlay.Create();

    UpdateMicBadge();

    // ── Sistem Tepsisi (Tray Icon) ───────────────────────────────────
    TrayManager tray;
    g_pTray = &tray;
    tray.Install(
        hWnd,
        [hWnd]() {
            // Çıkış
            PostMessageW(hWnd, WM_CLOSE, 0, 0);
        }
    );

    // ── Harici Mikrofon Senkronizasyonu (Core Audio Callback) ─────────
    RegisterMicNotification(
        [hWnd]() {
            if (hWnd && IsWindow(hWnd)) {
                PostMessageW(hWnd, WM_USER_MIC_STATE_CHANGED, 0, 0);
            }
        },
        [hWnd]() {
            if (hWnd && IsWindow(hWnd)) {
                PostMessageW(hWnd, WM_USER_AUDIO_DEVICE_CHANGED, 0, 0);
            }
        }
    );

    // ── Keyboard hook (kendi thread'inde; eylemler buraya iletiyle gelir) ─
    KeyHook hook;
    g_pHook = &hook;
    hook.UpdateConfig(g_cfg);

    bool installed = hook.Install(
        [hWnd](Action act) {
            PostMessageW(hWnd, WM_USER_ACTION, static_cast<WPARAM>(act), 0);
        },
        [hWnd](bool active, bool silent) {
            // Sessiz bildirim yalnızca kapanışta gelir; mikrofonu aşağıda ana thread kapatır.
            if (!silent) {
                PostMessageW(hWnd, WM_USER_PTT_CHANGED, active ? 1 : 0, 0);
            }
        }
    );

    if (!installed) {
        UnregisterMicNotification();
        micOverlay.Destroy();
        g_pMicOverlay = nullptr;
        tray.Uninstall();
        g_pTray = nullptr;
        CoUninitialize();
        if (g_hAppMutex) CloseHandle(g_hAppMutex);
        return 2;
    }

    // Modern Standby'da uyanma bildirimi yalnızca kayıtlı pencerelere gelir
    HPOWERNOTIFY powerNotify = RegisterSuspendResumeNotification(hWnd, DEVICE_NOTIFY_WINDOW_HANDLE);

    // ── Mesaj döngüsü ─────────────────────────────────────────────────
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (powerNotify) UnregisterSuspendResumeNotification(powerNotify);
    hook.Uninstall();
    g_pHook = nullptr;
    if (g_pttActive) {
        // Tuş basılıyken çıkıldı ya da bırakma iletisi pencereyle birlikte kayboldu
        HandlePttStateChanged(false, true, g_cfg);
    }
    UnregisterMicNotification();
    micOverlay.Destroy();
    g_pMicOverlay = nullptr;
    tray.Uninstall();
    g_pTray = nullptr;

    CoUninitialize();
    if (g_hAppMutex) CloseHandle(g_hAppMutex);
    return 0;
}

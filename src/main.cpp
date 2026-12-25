// main.cpp – Copilot Button (Hafif, tek parça sistem tepsisi ve klavye denetleyicisi)
// Konsol penceresi açılmaz (-mwindows / SUBSYSTEM:WINDOWS)
// requireAdministrator yetkisi app.manifest ile sağlanır.

#include <windows.h>
#include <objbase.h>
#include <string>
#include <tlhelp32.h>
#include <shellapi.h>

#include "Config.hpp"
#include "KeyHook.hpp"
#include "Audio.hpp"
#include "Actions.hpp"
#include "MicOverlay.hpp"
#include "Tray.hpp"
#include "AppRegister.hpp"

// ─────────────────────────────────────────────
//  Özel mesajlar (Thread-safe dahili bildirimler)
// ─────────────────────────────────────────────
static constexpr UINT WM_USER_MIC_STATE_CHANGED    = WM_USER + 101;
static constexpr UINT WM_USER_AUDIO_DEVICE_CHANGED = WM_USER + 105;

static const wchar_t* APP_WND_CLASS   = L"CopilotButtonHost";
static const wchar_t* APP_MUTEX_NAME  = L"Global\\CopilotButton_SingleInstance_Mutex";

static Config          g_cfg;
static MicOverlay*     g_pMicOverlay     = nullptr;
static KeyHook*        g_pHook           = nullptr;
static TrayManager*    g_pTray           = nullptr;
static UINT            g_uTaskbarRestart = 0;
static HANDLE          g_hAppMutex       = nullptr;
static bool            g_isPortable      = false;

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

        case WM_USER_MIC_STATE_CHANGED:
            if (g_pMicOverlay) {
                g_pMicOverlay->SetMuted(wParam != 0);
            }
            return 0;

        case WM_USER_AUDIO_DEVICE_CHANGED:
            RefreshMicNotification();
            if (g_pMicOverlay) {
                g_pMicOverlay->SetMuted(GetMicMuteState());
            }
            return 0;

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

// ─────────────────────────────────────────────
//  Eski veya askıda kalan CopilotButton örneklerini sonlandır
// ─────────────────────────────────────────────
static void TerminateOldInstances() {
    DWORD currentPid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;

    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof(entry);

    if (Process32FirstW(snap, &entry)) {
        do {
            if (_wcsicmp(entry.szExeFile, L"CopilotButton.exe") == 0 &&
                entry.th32ProcessID != currentPid) {
                HANDLE hProc = OpenProcess(PROCESS_TERMINATE, FALSE, entry.th32ProcessID);
                if (hProc) {
                    TerminateProcess(hProc, 0);
                    CloseHandle(hProc);
                }
            }
        } while (Process32NextW(snap, &entry));
    }
    CloseHandle(snap);
}

static bool EnsureSingleInstance() {
    TerminateOldInstances();
    Sleep(50);
    g_hAppMutex = CreateMutexW(nullptr, TRUE, APP_MUTEX_NAME);
    return (GetLastError() != ERROR_ALREADY_EXISTS);
}

// ─────────────────────────────────────────────
//  WinMain – Giriş noktası
// ─────────────────────────────────────────────
int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int) {
    if (HasCommandLineFlag(L"--version") || HasCommandLineFlag(L"/version")) {
        return 0;
    }

    // ── Kaldırma (Uninstall) argümanı denetimi ────────────────────────
    if (HasCommandLineFlag(L"--uninstall") || HasCommandLineFlag(L"/uninstall")) {
        bool silent = (HasCommandLineFlag(L"--silent") ||
                       HasCommandLineFlag(L"/silent")  ||
                       HasCommandLineFlag(L"/quiet")   ||
                       HasCommandLineFlag(L"/qn")      ||
                       HasCommandLineFlag(L"/S"));
        UninstallApp(silent);
        return 0;
    }

    g_isPortable = IsPortableMode();

    // ── Taşınabilir modda değilse %ProgramFiles%\CopilotButton klasörüne taşı ──
    if (!g_isPortable) {
        if (CheckAndPerformSelfRelocate()) {
            return 0;
        }
    }

    if (!EnsureSingleInstance()) return 0;

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    // ── Windows'a tanıt (AUMID + Başlat Menüsü Kısayolu + Ayarlar Listesi) ─
    // Taşıma başarısız olduysa kullanıcı tarafından yazılabilir bir yol kaydedilmez.
    const bool isInstalled = !g_isPortable && IsRunningFromInstallDir();
    if (isInstalled) {
        RegisterAppWithWindows();
    }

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

    // ── UIPI (User Interface Privilege Isolation) Filtreleri ──────────
    // CopilotButton requireAdministrator ile çalıştığı için, Medium Integrity
    // düzeyindeki explorer.exe tarafından gönderilen tepsi simgesi ve görev
    // çubuğu yeniden başlatma mesajları varsayılan olarak Windows tarafından
    // engellenir. Tepsi simgesinin sorunsuz çalışması için mesajlara izin verilir:
    ChangeWindowMessageFilter(WM_CLOSE, MSGFLT_ADD);
    ChangeWindowMessageFilter(WM_USER_TRAY_ICON, MSGFLT_ADD);
    ChangeWindowMessageFilter(WM_COMMAND, MSGFLT_ADD);
    if (g_uTaskbarRestart != 0) {
        ChangeWindowMessageFilter(g_uTaskbarRestart, MSGFLT_ADD);
    }

    if (hWnd) {
        ChangeWindowMessageFilterEx(hWnd, WM_CLOSE, MSGFLT_ALLOW, nullptr);
        ChangeWindowMessageFilterEx(hWnd, WM_USER_TRAY_ICON, MSGFLT_ALLOW, nullptr);
        ChangeWindowMessageFilterEx(hWnd, WM_COMMAND, MSGFLT_ALLOW, nullptr);
        if (g_uTaskbarRestart != 0) {
            ChangeWindowMessageFilterEx(hWnd, g_uTaskbarRestart, MSGFLT_ALLOW, nullptr);
        }
    }

    // ── Sabit yapılandırma (include/Config.hpp) ───────────────────────
    if (isInstalled) {
        CleanupOldSourceIfRequested(hWnd);
        RemoveLegacyInstall();
        SetAutoStartRegistry(g_cfg.autoStart);
    }

    // ── Kalıcı Mikrofon Rozeti ────────────────────────────────────────
    MicOverlay micOverlay;
    g_pMicOverlay = &micOverlay;
    micOverlay.Create();

    bool initialMicMute = GetMicMuteState();
    micOverlay.SetMuted(initialMicMute);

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
        [hWnd](bool isMuted) {
            if (hWnd && IsWindow(hWnd)) {
                PostMessageW(hWnd, WM_USER_MIC_STATE_CHANGED, isMuted ? 1 : 0, 0);
            }
        },
        [hWnd]() {
            if (hWnd && IsWindow(hWnd)) {
                PostMessageW(hWnd, WM_USER_AUDIO_DEVICE_CHANGED, 0, 0);
            }
        }
    );

    // ── Keyboard hook ─────────────────────────────────────────────────
    KeyHook hook;
    g_pHook = &hook;
    hook.UpdateConfig(g_cfg);

    bool installed = hook.Install(
        [&](Action act) {
            DispatchAction(act, g_cfg);

            bool m = GetMicMuteState();
            PostMessageW(hWnd, WM_USER_MIC_STATE_CHANGED, m ? 1 : 0, 0);
        },
        hWnd,
        [hWnd](bool active, bool silent) {
            HandlePttStateChanged(active, silent, g_cfg);
            if (!silent && hWnd && IsWindow(hWnd)) {
                PostMessageW(hWnd, WM_USER_MIC_STATE_CHANGED, active ? 0 : 1, 0);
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

    // ── Mesaj döngüsü ─────────────────────────────────────────────────
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    hook.Uninstall();
    g_pHook = nullptr;
    UnregisterMicNotification();
    micOverlay.Destroy();
    g_pMicOverlay = nullptr;
    tray.Uninstall();
    g_pTray = nullptr;

    CoUninitialize();
    if (g_hAppMutex) CloseHandle(g_hAppMutex);
    return 0;
}

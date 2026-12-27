// Actions.cpp – Eylem dağıtıcı
#include "Actions.hpp"
#include "Config.hpp"
#include "Audio.hpp"
#include <windows.h>
#include <shellapi.h>

static std::wstring ExpandEnvPath(const std::wstring& path) {
    if (path.find(L'%') == std::wstring::npos) return path;
    DWORD len = ExpandEnvironmentStringsW(path.c_str(), nullptr, 0);
    if (len == 0) return path;
    std::wstring expanded(len, L'\0');
    DWORD written = ExpandEnvironmentStringsW(path.c_str(), expanded.data(), len);
    if (written == 0 || written > len) return path;
    expanded.resize(written - 1);
    return expanded;
}

static bool LaunchCustomApp(const std::wstring& path) {
    if (path.empty()) {
        return false;
    }
    std::wstring resolvedPath = ExpandEnvPath(path);
    HINSTANCE result = ShellExecuteW(nullptr, L"open", resolvedPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(result) > 32;   // 32 ve altı hata kodudur
}

static bool IsTopmost(HWND hwnd) {
    return (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
}

static bool IsShellWindow(HWND hwnd) {
    wchar_t cls[64] = {};
    GetClassNameW(hwnd, cls, 64);
    return _wcsicmp(cls, L"Progman") == 0 ||
           _wcsicmp(cls, L"WorkerW") == 0 ||
           _wcsicmp(cls, L"Shell_TrayWnd") == 0 ||
           _wcsicmp(cls, L"Shell_SecondaryTrayWnd") == 0;
}

// Pencerenin "her zaman üstte" durumunu değiştirir; sonucu pencereden okuyarak doğrular.
static PinResult TogglePinned(HWND hwnd) {
    // Yanıt vermeyen pencerede SetWindowPos ana thread'i kilitler
    if (!hwnd || IsShellWindow(hwnd) || IsHungAppWindow(hwnd)) {
        return PinResult::Failed;
    }

    const bool pin = !IsTopmost(hwnd);
    SetWindowPos(hwnd, pin ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (IsTopmost(hwnd) != pin) {
        return PinResult::Failed;
    }
    return pin ? PinResult::Pinned : PinResult::Unpinned;
}

void DispatchAction(Action act, const Config& cfg) {
    switch (act) {
        case Action::MicMute: {
            ToggleMicMute();
            bool isMuted = GetMicMuteState();
            if (cfg.soundFxEnabled) PlayMicSound(isMuted);
            break;
        }

        case Action::MasterMute:
            ToggleMasterMute();
            break;

        case Action::ToggleDeafen: {
            ToggleDeafen();
            bool mic = GetMicMuteState();
            if (cfg.soundFxEnabled) PlayMicSound(mic);
            break;
        }

        case Action::PlayPause:
            SendMediaKey(VK_MEDIA_PLAY_PAUSE);
            break;

        case Action::NextTrack:
            SendMediaKey(VK_MEDIA_NEXT_TRACK);
            break;

        case Action::PrevTrack:
            SendMediaKey(VK_MEDIA_PREV_TRACK);
            break;

        case Action::LockScreen:
            LockWorkStation();
            break;

        case Action::PinWindow: {
            PinResult result = TogglePinned(GetForegroundWindow());
            if (cfg.soundFxEnabled) PlayPinSound(result);
            break;
        }

        case Action::CustomApp:
            if (!LaunchCustomApp(cfg.customAppPath) && cfg.soundFxEnabled) PlayErrorSound();
            break;

        case Action::PushToTalk:
        case Action::None:
        default:
            break;
    }
}

void HandlePttStateChanged(bool active, bool silent, const Config& cfg) {
    SetMicMuteState(!active);
    if (silent) {
        return;
    }
    if (cfg.soundFxEnabled) {
        PlayMicSound(!active);
    }
}

// Actions.cpp – Eylem dağıtıcı
#include "Actions.hpp"
#include "Config.hpp"
#include "Audio.hpp"
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <exdisp.h>
#include <shldisp.h>
#include <oleauto.h>

// Explorer (Medium Integrity) üzerinden ShellExecute çağırarak hedef uygulamayı
// yönetici yetkisi miras almadan normal kullanıcı yetkisiyle başlatır.
static bool ShellExecuteUnelevated(const std::wstring& path) {
    IShellWindows* psw = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER,
                                  IID_PPV_ARGS(&psw));
    if (FAILED(hr) || !psw) return false;

    VARIANT vtLoc = {};
    vtLoc.vt = VT_I4;
    vtLoc.lVal = CSIDL_DESKTOP;
    VARIANT vtEmpty = {};
    long hwnd = 0;
    IDispatch* pdispDesktop = nullptr;
    hr = psw->FindWindowSW(&vtLoc, &vtEmpty, SWC_DESKTOP, &hwnd, SWFO_NEEDDISPATCH, &pdispDesktop);
    psw->Release();
    if (FAILED(hr) || !pdispDesktop) return false;

    IServiceProvider* psp = nullptr;
    hr = pdispDesktop->QueryInterface(IID_PPV_ARGS(&psp));
    pdispDesktop->Release();
    if (FAILED(hr) || !psp) return false;

    IShellBrowser* psb = nullptr;
    hr = psp->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&psb));
    psp->Release();
    if (FAILED(hr) || !psb) return false;

    IShellView* psv = nullptr;
    hr = psb->QueryActiveShellView(&psv);
    psb->Release();
    if (FAILED(hr) || !psv) return false;

    IDispatch* pdispView = nullptr;
    hr = psv->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARGS(&pdispView));
    psv->Release();
    if (FAILED(hr) || !pdispView) return false;

    IShellFolderViewDual* psfvd = nullptr;
    hr = pdispView->QueryInterface(IID_PPV_ARGS(&psfvd));
    pdispView->Release();
    if (FAILED(hr) || !psfvd) return false;

    IDispatch* pdispApp = nullptr;
    hr = psfvd->get_Application(&pdispApp);
    psfvd->Release();
    if (FAILED(hr) || !pdispApp) return false;

    IShellDispatch2* psd = nullptr;
    hr = pdispApp->QueryInterface(IID_PPV_ARGS(&psd));
    pdispApp->Release();
    if (FAILED(hr) || !psd) return false;

    BSTR bstrFile = SysAllocString(path.c_str());
    VARIANT vArgs = {};
    VARIANT vDir = {};
    VARIANT vOp = {};
    vOp.vt = VT_BSTR;
    vOp.bstrVal = SysAllocString(L"open");
    VARIANT vShow = {};
    vShow.vt = VT_I4;
    vShow.lVal = SW_SHOWNORMAL;

    if (bstrFile && vOp.bstrVal) {
        hr = psd->ShellExecute(bstrFile, vArgs, vDir, vOp, vShow);
    } else {
        hr = E_OUTOFMEMORY;
    }

    if (bstrFile) SysFreeString(bstrFile);
    VariantClear(&vOp);
    psd->Release();

    return SUCCEEDED(hr);
}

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

static void LaunchCustomApp(const std::wstring& path) {
    if (path.empty()) {
        return;
    }
    std::wstring resolvedPath = ExpandEnvPath(path);
    if (!ShellExecuteUnelevated(resolvedPath)) {
        ShellExecuteW(nullptr, L"open", resolvedPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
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

        case Action::CustomApp:
            LaunchCustomApp(cfg.customAppPath);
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

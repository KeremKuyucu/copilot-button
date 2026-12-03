// Actions.cpp – Eylem dağıtıcı ve anlık OSD gösterimi
#include "Actions.hpp"
#include "Config.hpp"
#include "Audio.hpp"
#include "Osd.hpp"
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <exdisp.h>
#include <shldisp.h>
#include <oleauto.h>

static std::wstring GetAppName(const std::wstring& path) {
    if (path.find(L"Gemini") != std::wstring::npos) return L"Gemini";
    if (path.find(L"spotify:") != std::wstring::npos) return L"Spotify";
    size_t lastSlash = path.find_last_of(L"\\/");
    std::wstring name = (lastSlash != std::wstring::npos) ? path.substr(lastSlash + 1) : path;
    if (name.length() > 4 && name.substr(name.length() - 4) == L".exe") {
        name = name.substr(0, name.length() - 4);
    }
    return name.empty() ? L"Application" : name;
}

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
        OsdManager::Instance().ShowTip(L"⚠️ Custom app path not set");
        return;
    }
    std::wstring resolvedPath = ExpandEnvPath(path);
    std::wstring name = GetAppName(resolvedPath);
    OsdManager::Instance().ShowTip(L"🚀 Launching " + name);
    if (!ShellExecuteUnelevated(resolvedPath)) {
        ShellExecuteW(nullptr, L"open", resolvedPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

void DispatchAction(Action act, const Config& cfg) {
    auto& osd = OsdManager::Instance();

    switch (act) {
        case Action::MicMute: {
            ToggleMicMute();
            bool isMuted = GetMicMuteState();
            if (cfg.soundFxEnabled) PlayMicSound(isMuted);
            osd.ShowTip(isMuted ? L"🎙️ Mic Muted" : L"🎙️ Mic Unmuted");
            break;
        }

        case Action::MasterMute: {
            ToggleMasterMute();
            bool isMuted = GetMasterMuteState();
            osd.ShowTip(isMuted ? L"🔇 Sound Muted" : L"🔊 Sound Unmuted");
            break;
        }

        case Action::ToggleDeafen: {
            ToggleDeafen();
            bool mic = GetMicMuteState();
            bool master = GetMasterMuteState();
            if (cfg.soundFxEnabled) PlayMicSound(mic);
            if (mic && master)
                osd.ShowTip(L"🔕 Deafened");
            else if (!mic && !master)
                osd.ShowTip(L"🔔 Undeafened");
            else
                osd.ShowTip(L"🔕 Sound & Mic Updated");
            break;
        }

        case Action::PlayPause:
            SendMediaKey(VK_MEDIA_PLAY_PAUSE);
            osd.ShowTip(L"⏯️ Play / Pause");
            break;

        case Action::NextTrack:
            SendMediaKey(VK_MEDIA_NEXT_TRACK);
            osd.ShowTip(L"⏭️ Next Track");
            break;

        case Action::PrevTrack:
            SendMediaKey(VK_MEDIA_PREV_TRACK);
            osd.ShowTip(L"⏮️ Prev Track");
            break;

        case Action::LockScreen:
            osd.ShowTip(L"🔒 Lock Screen", 1200);
            Sleep(200);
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
    OsdManager::Instance().ShowTip(active ? L"🎙️ PTT — Active" : L"🎙️ PTT — Muted");
}

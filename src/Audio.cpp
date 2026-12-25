// Audio.cpp – Core Audio COM ile ses yönetimi ve harici bildirim izleme
#include "Audio.hpp"
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <mmsystem.h>
#include <objbase.h>
#include <cmath>
#include <vector>

// ─────────────────────────────────────────────
//  IAudioEndpointVolume alma yardımcısı
// ─────────────────────────────────────────────
static IAudioEndpointVolume* GetEPV(EDataFlow flow) {
    IMMDeviceEnumerator* pEnum = nullptr;
    HRESULT hr = CoCreateInstance(
        __uuidof(MMDeviceEnumerator), nullptr,
        CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
        reinterpret_cast<void**>(&pEnum));
    if (FAILED(hr)) return nullptr;

    IMMDevice* pDevice = nullptr;
    hr = pEnum->GetDefaultAudioEndpoint(flow, eConsole, &pDevice);
    if (FAILED(hr) && flow == eCapture) {
        hr = pEnum->GetDefaultAudioEndpoint(flow, eCommunications, &pDevice);
    }
    pEnum->Release();
    if (FAILED(hr) || !pDevice) return nullptr;

    IAudioEndpointVolume* pEPV = nullptr;
    hr = pDevice->Activate(__uuidof(IAudioEndpointVolume),
                           CLSCTX_ALL, nullptr,
                           reinterpret_cast<void**>(&pEPV));
    pDevice->Release();
    return SUCCEEDED(hr) ? pEPV : nullptr;
}

static IAudioEndpointVolume* GetDefaultCaptureEPV() { return GetEPV(eCapture); }
static IAudioEndpointVolume* GetDefaultRenderEPV()  { return GetEPV(eRender);  }

// ─────────────────────────────────────────────
//  Mikrofon – Get / Set / Toggle
// ─────────────────────────────────────────────
bool GetMicMuteState() {
    auto* epv = GetDefaultCaptureEPV();
    if (!epv) return false;
    BOOL m = FALSE;
    epv->GetMute(&m);
    epv->Release();
    return m != FALSE;
}

void SetMicMuteState(bool mute) {
    auto* epv = GetDefaultCaptureEPV();
    if (!epv) return;
    epv->SetMute(mute ? TRUE : FALSE, nullptr);
    epv->Release();
}

void ToggleMicMute() {
    SetMicMuteState(!GetMicMuteState());
}

// ─────────────────────────────────────────────
//  Master ses – Get / Set / Toggle
// ─────────────────────────────────────────────
bool GetMasterMuteState() {
    auto* epv = GetDefaultRenderEPV();
    if (!epv) return false;
    BOOL m = FALSE;
    epv->GetMute(&m);
    epv->Release();
    return m != FALSE;
}

static void SetMasterMuteState(bool mute) {
    auto* epv = GetDefaultRenderEPV();
    if (!epv) return;
    epv->SetMute(mute ? TRUE : FALSE, nullptr);
    epv->Release();
}

void ToggleMasterMute() {
    SetMasterMuteState(!GetMasterMuteState());
}

// ─────────────────────────────────────────────
//  ToggleDeafen – hem mic hem master
// ─────────────────────────────────────────────
void ToggleDeafen() {
    bool mic    = GetMicMuteState();
    bool master = GetMasterMuteState();

    // Herhangi biri açıksa ikisini de sustur; ikisi de kapalıysa aç
    bool shouldMute = (!mic || !master);

    SetMicMuteState(shouldMute);
    SetMasterMuteState(shouldMute);
}

// ─────────────────────────────────────────────
//  Medya tuşları (SendInput)
// ─────────────────────────────────────────────
void SendMediaKey(WORD vk) {
    INPUT in[2] = {};
    in[0].type       = INPUT_KEYBOARD;
    in[0].ki.wVk     = vk;
    in[0].ki.wScan   = 0;
    in[0].ki.dwFlags = KEYEVENTF_EXTENDEDKEY;
    in[1].type       = INPUT_KEYBOARD;
    in[1].ki.wVk     = vk;
    in[1].ki.wScan   = 0;
    in[1].ki.dwFlags = KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP;
    SendInput(2, in, sizeof(INPUT));
}

// ─────────────────────────────────────────────
//  Ses efekti – Windows Media klasöründen
// ─────────────────────────────────────────────
static bool TryPlayMedia(const wchar_t* file) {
    wchar_t winDir[MAX_PATH];
    GetWindowsDirectoryW(winDir, MAX_PATH);
    wchar_t path[MAX_PATH];
    wsprintfW(path, L"%s\\Media\\%s", winDir, file);
    return PlaySoundW(path, nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT) != FALSE;
}

void PlayMicSound(bool muted) {
    if (muted) {
        if (!TryPlayMedia(L"Speech Off.wav"))
            TryPlayMedia(L"Windows Pop-up Blocked.wav");
    } else {
        if (!TryPlayMedia(L"Speech On.wav"))
            TryPlayMedia(L"Windows Navigation Start.wav");
    }
}

// İki notalık kısa ve yumuşak bir ton üretir (bellekte 16 bit mono WAV)
static std::vector<BYTE> BuildTwoToneWav(double firstHz, double secondHz) {
    constexpr DWORD  RATE       = 44100;
    constexpr DWORD  NOTE_LEN   = RATE * 90 / 1000;   // Nota başına 90 ms
    constexpr double AMPLITUDE  = 32767.0 * 0.12;
    constexpr double PI         = 3.14159265358979323846;
    constexpr DWORD  DATA_BYTES = NOTE_LEN * 2 * sizeof(short);

    std::vector<BYTE> wav;
    wav.reserve(44 + DATA_BYTES);
    auto tag = [&](const char* t) { wav.insert(wav.end(), t, t + 4); };
    auto put = [&](DWORD v, int bytes) {
        for (int i = 0; i < bytes; ++i) wav.push_back(static_cast<BYTE>(v >> (8 * i)));
    };

    tag("RIFF"); put(36 + DATA_BYTES, 4); tag("WAVE");
    tag("fmt "); put(16, 4); put(1, 2); put(1, 2); put(RATE, 4); put(RATE * 2, 4); put(2, 2); put(16, 2);
    tag("data"); put(DATA_BYTES, 4);

    for (double hz : { firstHz, secondHz }) {
        for (DWORD n = 0; n < NOTE_LEN; ++n) {
            // Yarım sinüs zarf: nota başında ve sonunda çıtırtı olmaz
            double envelope = std::sin(PI * n / NOTE_LEN);
            double sample   = AMPLITUDE * envelope * std::sin(2.0 * PI * hz * n / RATE);
            put(static_cast<DWORD>(static_cast<int>(sample)), 2);
        }
    }
    return wav;
}

void PlayPinSound(PinResult result) {
    // SND_ASYNC çalarken belleği okur; tamponlar bu yüzden statiktir.
    static const std::vector<BYTE> pinned   = BuildTwoToneWav(660.0, 880.0);   // Yükselen
    static const std::vector<BYTE> unpinned = BuildTwoToneWav(880.0, 660.0);   // Alçalan
    static const std::vector<BYTE> failed   = BuildTwoToneWav(330.0, 330.0);   // Kalın, çift

    const std::vector<BYTE>& wav = (result == PinResult::Pinned)   ? pinned
                                 : (result == PinResult::Unpinned) ? unpinned
                                                                   : failed;
    PlaySoundW(reinterpret_cast<LPCWSTR>(wav.data()), nullptr,
               SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

// ─────────────────────────────────────────────
//  Harici mikrofon değişikliği dinleyicisi
//  IAudioEndpointVolumeCallback (Event-driven)
// ─────────────────────────────────────────────
class MicEndpointCallback : public IAudioEndpointVolumeCallback {
public:
    virtual ~MicEndpointCallback() = default;

    MicEndpointCallback(MicChangeCallback cb)
        : m_ref(1), m_cb(std::move(cb)) {}

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IAudioEndpointVolumeCallback)) {
            *ppv = static_cast<IAudioEndpointVolumeCallback*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override {
        return InterlockedIncrement(&m_ref);
    }

    STDMETHODIMP_(ULONG) Release() override {
        ULONG ref = InterlockedDecrement(&m_ref);
        if (ref == 0) delete this;
        return ref;
    }

    STDMETHODIMP OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA pNotify) override {
        if (pNotify && m_cb) {
            m_cb(pNotify->bMuted != FALSE);
        }
        return S_OK;
    }

private:
    LONG m_ref;
    MicChangeCallback m_cb;
};

class MicDeviceNotificationClient : public IMMNotificationClient {
public:
    virtual ~MicDeviceNotificationClient() = default;

    explicit MicDeviceNotificationClient(AudioDeviceChangeCallback cb)
        : m_ref(1), m_cb(std::move(cb)) {}

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMMNotificationClient)) {
            *ppv = static_cast<IMMNotificationClient*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override {
        return InterlockedIncrement(&m_ref);
    }

    STDMETHODIMP_(ULONG) Release() override {
        ULONG ref = InterlockedDecrement(&m_ref);
        if (ref == 0) delete this;
        return ref;
    }

    STDMETHODIMP OnDeviceStateChanged(LPCWSTR, DWORD) override {
        if (m_cb) m_cb();
        return S_OK;
    }

    STDMETHODIMP OnDeviceAdded(LPCWSTR) override {
        return S_OK;
    }

    STDMETHODIMP OnDeviceRemoved(LPCWSTR) override {
        return S_OK;
    }

    STDMETHODIMP OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
        if (flow == eCapture && (role == eConsole || role == eCommunications) && m_cb) {
            m_cb();
        }
        return S_OK;
    }

    STDMETHODIMP OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override {
        return S_OK;
    }

private:
    LONG m_ref;
    AudioDeviceChangeCallback m_cb;
};

static IMMDeviceEnumerator*         g_pDeviceEnum   = nullptr;
static MicDeviceNotificationClient* g_pDeviceNotify = nullptr;
static IAudioEndpointVolume*        g_pObservedEPV  = nullptr;
static MicEndpointCallback*         g_pMicCallback  = nullptr;
static MicChangeCallback            g_savedMicCb;

static void DetachMicEndpoint() {
    if (g_pObservedEPV && g_pMicCallback) {
        g_pObservedEPV->UnregisterControlChangeNotify(g_pMicCallback);
    }
    if (g_pMicCallback) {
        g_pMicCallback->Release();
        g_pMicCallback = nullptr;
    }
    if (g_pObservedEPV) {
        g_pObservedEPV->Release();
        g_pObservedEPV = nullptr;
    }
}

static void AttachMicEndpoint() {
    DetachMicEndpoint();
    if (!g_savedMicCb) return;

    g_pObservedEPV = GetDefaultCaptureEPV();
    if (!g_pObservedEPV) return;

    g_pMicCallback = new MicEndpointCallback(g_savedMicCb);
    HRESULT hr = g_pObservedEPV->RegisterControlChangeNotify(g_pMicCallback);
    if (FAILED(hr)) {
        DetachMicEndpoint();
    }
}

bool RegisterMicNotification(MicChangeCallback cb, AudioDeviceChangeCallback onDeviceChanged) {
    UnregisterMicNotification();
    g_savedMicCb = std::move(cb);

    if (onDeviceChanged) {
        HRESULT hrEnum = CoCreateInstance(
            __uuidof(MMDeviceEnumerator), nullptr,
            CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
            reinterpret_cast<void**>(&g_pDeviceEnum));
        if (SUCCEEDED(hrEnum) && g_pDeviceEnum) {
            g_pDeviceNotify = new MicDeviceNotificationClient(std::move(onDeviceChanged));
            HRESULT hrReg = g_pDeviceEnum->RegisterEndpointNotificationCallback(g_pDeviceNotify);
            if (FAILED(hrReg)) {
                g_pDeviceNotify->Release();
                g_pDeviceNotify = nullptr;
                g_pDeviceEnum->Release();
                g_pDeviceEnum = nullptr;
            }
        }
    }

    AttachMicEndpoint();
    return (g_pObservedEPV != nullptr || g_pDeviceNotify != nullptr);
}

bool RefreshMicNotification() {
    AttachMicEndpoint();
    return g_pObservedEPV != nullptr;
}

void UnregisterMicNotification() {
    DetachMicEndpoint();

    if (g_pDeviceEnum && g_pDeviceNotify) {
        g_pDeviceEnum->UnregisterEndpointNotificationCallback(g_pDeviceNotify);
    }
    if (g_pDeviceNotify) {
        g_pDeviceNotify->Release();
        g_pDeviceNotify = nullptr;
    }
    if (g_pDeviceEnum) {
        g_pDeviceEnum->Release();
        g_pDeviceEnum = nullptr;
    }
    g_savedMicCb = nullptr;
}

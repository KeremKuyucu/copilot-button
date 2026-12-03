#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <string>

// ─────────────────────────────────────────────
//  Eylem listesi
// ─────────────────────────────────────────────
enum class Action : int {
    None = 0,
    MicMute,
    MasterMute,
    ToggleDeafen,
    PlayPause,
    NextTrack,
    PrevTrack,
    LockScreen,
    CustomApp,
    PushToTalk
};

// ─────────────────────────────────────────────
//  Yapılandırma — tüm ayarlar burada sabit olarak tanımlıdır
// ─────────────────────────────────────────────
struct Config {
    // Tıklama ve basılı tutma eylemleri
    // Kullanılabilir Action alternatifleri:
    //   Action::None         - Eylem yok (devre dışı)
    //   Action::MicMute      - Mikrofonu sustur / aç
    //   Action::MasterMute   - Sistem sesini sustur / aç
    //   Action::ToggleDeafen - Mikrofon ve sistem sesini birlikte sustur / aç
    //   Action::PlayPause    - Medya oynat / duraklat
    //   Action::NextTrack    - Sonraki parça
    //   Action::PrevTrack    - Önceki parça
    //   Action::LockScreen   - Ekranı kilitle
    //   Action::CustomApp    - customAppPath ile belirtilen uygulamayı başlat
    //   Action::PushToTalk   - Bas-konuş (yalnızca holdAction için; basılı tutunca mikrofonu açar)
    Action       action1           = Action::MicMute;     // Tek tıklama
    Action       action2           = Action::PlayPause;   // Çift tıklama
    Action       action3           = Action::NextTrack;   // Üçlü tıklama
    Action       action4           = Action::None;        // Dörtlü tıklama
    Action       holdAction        = Action::CustomApp;   // Basılı tutma (holdMs)
    std::wstring customAppPath     = L"C:\\Users\\kerem\\AppData\\Local\\Programs\\antigravity\\Antigravity.exe";

    // Tıklama ve basılı tutma zamanlamaları (milisaniye)
    DWORD        doubleTapMs        = 250;
    DWORD        holdMs             = 250;

    // Sistem ve ses davranışları
    bool         autoStart          = true;   // Taşınabilir mod dışında Windows başlangıcında otomatik çalışır
    bool         soundFxEnabled     = true;   // Mikrofon susturma/açma ses efektleri

    // Medya ve bildirim OSD ayarları
    bool         mediaTrackOsd      = true;   // Medya parça değişiminde OSD göster
    bool         mediaOsdPersistent = true;   // Sürekli medya OSD kartı (tam ekranda gizlenir)
    std::wstring mediaOsdPosition   = L"BottomLeft";       // BottomLeft, BottomRight, TopLeft, TopRight, Center
    std::wstring osdPosition        = L"TopLeft";          // TopLeft, TopRight, BottomLeft, BottomRight, Center
    COLORREF     osdColor           = RGB(0, 229, 255);    // #00E5FF
    int          osdFontSize        = 10;
    DWORD        osdDurationMs      = 1500;
    bool         osdFadeEnabled     = true;
};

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
    PinWindow,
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
    //   Action::PinWindow    - Etkin pencereyi her zaman üstte tut / bırak
    //   Action::CustomApp    - customAppPath ile belirtilen uygulamayı başlat
    //   Action::PushToTalk   - Bas-konuş (yalnızca holdAction için; basılı tutunca mikrofonu açar)
    Action       action1           = Action::MicMute;     // Tek tıklama
    Action       action2           = Action::PlayPause;   // Çift tıklama
    Action       action3           = Action::NextTrack;   // Üçlü tıklama
    Action       action4           = Action::PinWindow;   // Dörtlü tıklama
    Action       holdAction        = Action::CustomApp;   // Basılı tutma (holdMs)
    std::wstring customAppPath     = L"%LOCALAPPDATA%\\Programs\\antigravity\\Antigravity.exe";

    // Tıklama ve basılı tutma zamanlamaları (milisaniye)
    DWORD        doubleTapMs        = 250;
    DWORD        holdMs             = 250;

    // Ses davranışları
    bool         soundFxEnabled     = true;   // Mikrofon, pencere sabitleme ve hata ses efektleri

    // Susturma rozeti
    bool         hideBadgeFromCapture = true; // Ekran paylaşımı, kayıt ve ekran görüntülerinde gizle
};

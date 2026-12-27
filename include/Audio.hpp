#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <functional>

// ─────────────────────────────────────────────
//  Mikrofon işlemleri
//  Varsayılan ve varsayılan iletişim (Discord, Teams) mikrofonlarını birlikte yönetir.
// ─────────────────────────────────────────────
bool GetMicMuteState();   // Yalnızca hepsi susturulmuşsa true
void SetMicMuteState(bool mute);
void ToggleMicMute();

// ─────────────────────────────────────────────
//  Master ses işlemleri
// ─────────────────────────────────────────────
bool GetMasterMuteState();
void ToggleMasterMute();

// ─────────────────────────────────────────────
//  Hem mikrofon hem master sesini aynı anda sustur/aç
// ─────────────────────────────────────────────
void ToggleDeafen();

// ─────────────────────────────────────────────
//  Medya tuşları
// ─────────────────────────────────────────────
void SendMediaKey(WORD vk);

// ─────────────────────────────────────────────
//  Ses efekti oynat (Windows Media klasöründen)
// ─────────────────────────────────────────────
void PlayMicSound(bool muted);

void PlayErrorSound();

enum class PinResult { Pinned, Unpinned, Failed };
void PlayPinSound(PinResult result);

// ─────────────────────────────────────────────
//  Harici mikrofon durumu izleme (Event-driven)
//  Donanım kulaklık düğmesi veya Windows ayarlarından
//  gelen değişiklikleri anında yakalar.
// ─────────────────────────────────────────────
using MicChangeCallback         = std::function<void()>;   // Güncel durum GetMicMuteState() ile okunur
using AudioDeviceChangeCallback = std::function<void()>;
bool RegisterMicNotification(MicChangeCallback cb, AudioDeviceChangeCallback onDeviceChanged = nullptr);
bool RefreshMicNotification();
void UnregisterMicNotification();

#pragma once
#include "Config.hpp"

// Eylem dağıtıcı – tek giriş noktası
void DispatchAction(Action act, const Config& cfg);

// Push-to-Talk durum değişikliğini mikrofon, ses efekti ve OSD'ye uygular
void HandlePttStateChanged(bool active, bool silent, const Config& cfg);

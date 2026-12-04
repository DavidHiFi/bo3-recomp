// Files shipped with the app (Android: the APK's assets; iOS: the bundle; desktop: next to the executable or in the working folder).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

bool HostLoadAsset(const char* name, std::vector<uint8_t>& out);

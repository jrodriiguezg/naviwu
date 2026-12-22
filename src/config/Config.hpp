#pragma once

#include <string>

namespace config {

struct AppConfig {
    std::string url;
    std::string user;
    std::string password;
    int bitrate = 192;
    bool covers = false;
};

struct ConfigLoadResult {
    bool ok = false;
    bool fileFound = false;
    AppConfig config;
    std::string error;
};

constexpr const char* kPrimaryConfigPath =
    "fs:/vol/external01/wiiu/apps/naviwu/config.ini";
constexpr const char* kLegacyConfigPath =
    "fs:/vol/external01/wiiu/apps/navidrome-wiiu/config.ini";

ConfigLoadResult loadFromFile(const std::string& path = "");

} // namespace config

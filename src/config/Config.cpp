#include "config/Config.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sys/stat.h>

namespace config {

namespace {

std::string trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string toLower(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

bool parseBool(const std::string& value, bool fallback) {
    const std::string lower = toLower(trim(value));
    if (lower == "1" || lower == "true" || lower == "yes" || lower == "on" || lower == "si") {
        return true;
    }
    if (lower == "0" || lower == "false" || lower == "no" || lower == "off") {
        return false;
    }
    return fallback;
}

} // namespace

ConfigLoadResult loadFromFile(const std::string& path) {
    ConfigLoadResult res;

    std::string resolvedPath = path;
    struct stat st {};
    if (resolvedPath.empty()) {
        if (stat(kPrimaryConfigPath, &st) == 0) {
            resolvedPath = kPrimaryConfigPath;
        } else if (stat(kLegacyConfigPath, &st) == 0) {
            resolvedPath = kLegacyConfigPath;
        } else {
            res.fileFound = false;
            res.error = "No se encontró config.ini en la SD "
                        "(sd:/wiiu/apps/naviwu/config.ini).";
            return res;
        }
    } else if (stat(resolvedPath.c_str(), &st) != 0) {
        res.fileFound = false;
        res.error = "No se encontró el archivo de configuración en la SD.";
        return res;
    }
    res.fileFound = true;

    std::ifstream in(resolvedPath);
    if (!in.is_open()) {
        res.error = "No se pudo abrir config.ini para lectura.";
        return res;
    }

    std::string line;
    int lineNum = 0;
    while (std::getline(in, line)) {
        ++lineNum;
        // Quitar BOM UTF-8 si el usuario editó el archivo en Windows.
        if (lineNum == 1 && line.size() >= 3 &&
            static_cast<unsigned char>(line[0]) == 0xEF &&
            static_cast<unsigned char>(line[1]) == 0xBB &&
            static_cast<unsigned char>(line[2]) == 0xBF) {
            line.erase(0, 3);
        }

        const std::string cleaned = trim(line);
        if (cleaned.empty() || cleaned[0] == '#' || cleaned[0] == ';' || cleaned[0] == '[') {
            continue;
        }

        const size_t eq = cleaned.find('=');
        if (eq == std::string::npos) {
            continue;
        }

        const std::string key = toLower(trim(cleaned.substr(0, eq)));
        std::string val = trim(cleaned.substr(eq + 1));

        // Quitar comillas envolventes opcionales ("..." o '...').
        if (val.size() >= 2 &&
            ((val.front() == '"' && val.back() == '"') ||
             (val.front() == '\'' && val.back() == '\''))) {
            val = val.substr(1, val.size() - 2);
        }

        if (key == "url" || key == "server" || key == "server_url") {
            while (!val.empty() && val.back() == '/') {
                val.pop_back();
            }
            res.config.url = val;
        } else if (key == "user" || key == "username") {
            res.config.user = val;
        } else if (key == "password" || key == "pass") {
            res.config.password = val;
        } else if (key == "bitrate" || key == "maxbitrate") {
            try {
                int br = std::stoi(val);
                if (br >= 0 && br <= 320) {
                    res.config.bitrate = br;
                }
            } catch (...) {
                // Mantener valor por defecto 192
            }
        } else if (key == "covers" || key == "cover_art") {
            res.config.covers = parseBool(val, false);
        }
    }

    if (res.config.url.empty()) {
        res.error = "Falta el campo 'url=' en config.ini (ej. url=http://192.168.1.100:4533).";
        return res;
    }
    if (res.config.url.rfind("http://", 0) != 0 && res.config.url.rfind("https://", 0) != 0) {
        res.error = "El campo 'url' debe empezar por http:// o https://.";
        return res;
    }
    if (res.config.user.empty()) {
        res.error = "Falta el campo 'user=' en config.ini.";
        return res;
    }
    if (res.config.password.empty()) {
        res.error = "Falta el campo 'password=' en config.ini.";
        return res;
    }

    res.ok = true;
    return res;
}

} // namespace config

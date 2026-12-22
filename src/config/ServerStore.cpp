#include "config/ServerStore.hpp"
#include "config/Config.hpp"
#include "i18n/I18n.hpp"
#include "net/Md5.hpp"

#include <jansson.h>

#include <cctype>
#include <cstdio>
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

std::string jsonStr(json_t* obj, const char* key) {
    if (!json_is_object(obj)) return {};
    json_t* val = json_object_get(obj, key);
    if (json_is_string(val)) {
        return std::string(json_string_value(val));
    }
    return {};
}

int jsonInt(json_t* obj, const char* key, int fallback) {
    if (!json_is_object(obj)) return fallback;
    json_t* val = json_object_get(obj, key);
    if (json_is_integer(val)) {
        return static_cast<int>(json_integer_value(val));
    }
    return fallback;
}

bool fileExists(const char* path) {
    struct stat st {};
    return stat(path, &st) == 0;
}

void ensureAppDirectory() {
    mkdir("fs:/vol/external01/wiiu", 0777);
    mkdir("fs:/vol/external01/wiiu/apps", 0777);
    mkdir("fs:/vol/external01/wiiu/apps/naviwu", 0777);
}

std::string inferNameFromUrl(const std::string& url) {
    std::string host = url;
    const size_t schemePos = host.find("://");
    if (schemePos != std::string::npos) {
        host.erase(0, schemePos + 3);
    }
    const size_t slashPos = host.find('/');
    if (slashPos != std::string::npos) {
        host.resize(slashPos);
    }
    return host.empty() ? std::string("Mi servidor") : host;
}

} // namespace

std::string ServerStore::normalizeUrl(const std::string& rawUrl) {
    std::string u = trim(rawUrl);
    while (!u.empty() && u.back() == '/') {
        u.pop_back();
    }
    return u;
}

void ServerStore::setCredentials(ServerProfile& profile, const std::string& plainPassword) {
    profile.salt = net::generateSalt(12);
    profile.token = net::md5Hex(plainPassword + profile.salt);
}

bool ServerStore::validateProfile(const ServerProfile& profile, std::string& outError) {
    const std::string url = normalizeUrl(profile.url);
    if (trim(profile.name).empty()) {
        outError = i18n::tr("Introduce un nombre para el servidor.",
                            "Enter a name for the server.");
        return false;
    }
    if (url.empty()) {
        outError = i18n::tr("Introduce la URL del servidor (ej. http://192.168.1.100:4533).",
                            "Enter the server URL (e.g. http://192.168.1.100:4533).");
        return false;
    }
    if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0) {
        outError = i18n::tr("La URL debe empezar por http:// o https://.",
                            "URL must start with http:// or https://.");
        return false;
    }
    if (trim(profile.user).empty()) {
        outError = i18n::tr("Introduce el nombre de usuario.",
                            "Enter the username.");
        return false;
    }
    if (profile.salt.empty() || profile.token.empty()) {
        outError = i18n::tr("Introduce la contraseña del usuario.",
                            "Enter the user password.");
        return false;
    }
    return true;
}

bool ServerStore::loadOrImport(ServerStoreData& outData, std::string& outError) {
    outData = ServerStoreData{};

    if (fileExists(kServersFilePath)) {
        json_error_t jerr {};
        json_t* root = json_load_file(kServersFilePath, 0, &jerr);
        if (!root) {
            outError = i18n::tr("No se pudo leer servers.json en la SD.",
                                "Could not read servers.json from the SD card.");
            return false;
        }

        const int activeIdx = jsonInt(root, "activeIndex", 0);
        const std::string lang = trim(jsonStr(root, "language"));
        if (!lang.empty()) {
            outData.language = lang;
        }
        json_t* arr = json_object_get(root, "servers");
        if (json_is_array(arr)) {
            const size_t n = json_array_size(arr);
            outData.servers.reserve(n);
            for (size_t i = 0; i < n; ++i) {
                json_t* item = json_array_get(arr, i);
                if (!json_is_object(item)) continue;

                ServerProfile p;
                p.name = trim(jsonStr(item, "name"));
                p.url = normalizeUrl(jsonStr(item, "url"));
                p.user = trim(jsonStr(item, "user"));
                p.salt = trim(jsonStr(item, "salt"));
                p.token = trim(jsonStr(item, "token"));
                p.bitrate = jsonInt(item, "bitrate", 192);
                if (p.bitrate < 0 || p.bitrate > 320) p.bitrate = 192;
                if (p.name.empty()) p.name = inferNameFromUrl(p.url);

                if (!p.url.empty() && !p.user.empty() && !p.salt.empty() && !p.token.empty()) {
                    outData.servers.push_back(std::move(p));
                }
            }
        }
        json_decref(root);

        if (outData.servers.empty()) {
            outData.activeIndex = -1;
        } else if (activeIdx >= 0 && activeIdx < static_cast<int>(outData.servers.size())) {
            outData.activeIndex = activeIdx;
        } else {
            outData.activeIndex = 0;
        }
        return true;
    }

    // Primera ejecución sin servers.json: importar config.ini si existe.
    const ConfigLoadResult ini = loadFromFile();
    if (ini.ok) {
        ServerProfile p;
        p.name = inferNameFromUrl(ini.config.url);
        p.url = normalizeUrl(ini.config.url);
        p.user = ini.config.user;
        p.bitrate = ini.config.bitrate;
        setCredentials(p, ini.config.password);

        outData.servers.push_back(std::move(p));
        outData.activeIndex = 0;
        outData.importedFromIni = true;

        std::string saveErr;
        save(outData, saveErr); // Guardar ya en formato salt+token (sin contraseña en claro).
        return true;
    }

    // No hay servidores configurados: estado válido para abrir la pantalla de Servidores.
    outData.activeIndex = -1;
    return true;
}

bool ServerStore::save(const ServerStoreData& data, std::string& outError) {
    ensureAppDirectory();

    json_t* root = json_object();
    json_object_set_new(root, "version", json_integer(1));
    json_object_set_new(root, "activeIndex", json_integer(data.activeIndex));
    json_object_set_new(root, "language", json_string(data.language.empty() ? "auto" : data.language.c_str()));

    json_t* arr = json_array();
    for (const auto& p : data.servers) {
        json_t* obj = json_object();
        json_object_set_new(obj, "name", json_string(p.name.c_str()));
        json_object_set_new(obj, "url", json_string(normalizeUrl(p.url).c_str()));
        json_object_set_new(obj, "user", json_string(p.user.c_str()));
        json_object_set_new(obj, "salt", json_string(p.salt.c_str()));
        json_object_set_new(obj, "token", json_string(p.token.c_str()));
        json_object_set_new(obj, "bitrate", json_integer(p.bitrate));
        json_array_append_new(arr, obj);
    }
    json_object_set_new(root, "servers", arr);

    const std::string tmpPath = std::string(kServersFilePath) + ".tmp";
    const int dumpRc = json_dump_file(root, tmpPath.c_str(), JSON_INDENT(2));
    json_decref(root);

    if (dumpRc != 0) {
        outError = i18n::tr("No se pudo escribir servers.json en la tarjeta SD.",
                            "Could not write servers.json to the SD card.");
        return false;
    }

    // Reemplazo seguro en FAT32: borrar anterior si rename falla sobre existente.
    if (std::rename(tmpPath.c_str(), kServersFilePath) != 0) {
        std::remove(kServersFilePath);
        if (std::rename(tmpPath.c_str(), kServersFilePath) != 0) {
            std::remove(tmpPath.c_str());
            outError = i18n::tr("No se pudo actualizar servers.json en la tarjeta SD.",
                                "Could not update servers.json on the SD card.");
            return false;
        }
    }
    return true;
}

} // namespace config

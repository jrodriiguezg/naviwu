#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace config {

// Perfil de servidor Navidrome/Subsonic.
// En disco se guardan salt + token (md5(password + salt)), nunca la contraseña en claro.
struct ServerProfile {
    std::string name;
    std::string url;
    std::string user;
    std::string salt;
    std::string token;
    int bitrate = 192;
};

struct ServerStoreData {
    std::vector<ServerProfile> servers;
    int activeIndex = -1; // -1 si no hay servidores configurados
    std::string language = "auto"; // "auto", "es", "en"
    bool importedFromIni = false;
};

constexpr const char* kServersFilePath =
    "fs:/vol/external01/wiiu/apps/naviwu/servers.json";

class ServerStore {
public:
    // Carga servers.json; si no existe, intenta importar config.ini (naviwu o navidrome-wiiu)
    // convirtiendo password en salt + token y guardando servers.json.
    static bool loadOrImport(ServerStoreData& outData, std::string& outError);

    // Guarda todos los servidores y el índice activo en servers.json (sin contraseñas en claro).
    static bool save(const ServerStoreData& data, std::string& outError);

    // Calcula salt + token a partir de una contraseña en claro.
    static void setCredentials(ServerProfile& profile, const std::string& plainPassword);

    // Valida los campos de un servidor antes de probar/guardar.
    static bool validateProfile(const ServerProfile& profile, std::string& outError);

    // Normaliza la URL (recorta espacios y barras finales).
    static std::string normalizeUrl(const std::string& rawUrl);
};

} // namespace config

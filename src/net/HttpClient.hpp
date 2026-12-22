#pragma once

#include <curl/curl.h>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace net {

struct HttpResponse {
    bool ok = false;
    long httpCode = 0;
    CURLcode curlCode = CURLE_OK;
    long elapsedMs = 0;
    std::string body;
    std::string error;
};

struct StreamResult {
    bool ok = false;
    bool aborted = false;
    long httpCode = 0;
    CURLcode curlCode = CURLE_OK;
    uint64_t bytesReceived = 0;
    std::string error;
};

struct StreamCallbacks {
    // Recibe cada chunk descargado. Devolver false cancela la descarga limpiamente.
    std::function<bool(const uint8_t* data, size_t size)> onData;
    // Consultado periódicamente por libcurl; devolver true aborta inmediatamente.
    std::function<bool()> shouldAbort;
    // Si devuelve true, pausa la recepción HTTP (CURLPAUSE_RECV) para no agotar RAM ni disparar timeouts al pausar.
    std::function<bool()> shouldPause;
};

class HttpClient {
public:
    HttpClient() = default;
    ~HttpClient() = default;

    // Petición HTTP GET completa en memoria (para respuestas JSON pequeñas).
    HttpResponse get(const std::string& url, long connectTimeoutSec = 5, long totalTimeoutSec = 10) const;

    // Descarga en streaming chunk a chunk sin cargar el archivo completo en memoria.
    // Usa timeout de conexión y de velocidad mínima para detectar caídas de red.
    StreamResult streamGet(const std::string& url,
                           const StreamCallbacks& callbacks,
                           long connectTimeoutSec = 6,
                           long lowSpeedLimitBytesPerSec = 1024,
                           long lowSpeedTimeSec = 10) const;

    // Codifica un valor de parámetro query URL.
    static std::string urlEncode(const std::string& value);

    // Traduce CURLcode a un mensaje comprensible.
    static std::string describeCurlError(CURLcode code, const char* detail);
};

} // namespace net

#include "net/HttpClient.hpp"
#include "i18n/I18n.hpp"

#include <chrono>
#include <cstring>
#include <sys/stat.h>

namespace net {

namespace {

const char* resolveCaBundlePath() {
    static const char* cachedPath = nullptr;
    static bool checked = false;
    if (!checked) {
        checked = true;
        struct stat st {};
        if (stat("fs:/vol/content/cacert.pem", &st) == 0 && st.st_size > 1024) {
            cachedPath = "fs:/vol/content/cacert.pem";
        } else if (stat("/vol/content/cacert.pem", &st) == 0 && st.st_size > 1024) {
            cachedPath = "/vol/content/cacert.pem";
        }
    }
    return cachedPath;
}

void configureTls(CURL* curl) {
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    const char* caPath = resolveCaBundlePath();
    if (caPath) {
        curl_easy_setopt(curl, CURLOPT_CAINFO, caPath);
    }
}

size_t writeStringCallback(void* contents, size_t size, size_t nmemb, void* userp) {
    const size_t total = size * nmemb;
    auto* str = static_cast<std::string*>(userp);
    str->append(static_cast<const char*>(contents), total);
    return total;
}

struct StreamContext {
    CURL* curl = nullptr;
    const StreamCallbacks* callbacks = nullptr;
    uint64_t bytesReceived = 0;
    bool aborted = false;
    bool paused = false;
    bool badHttpStatus = false;
    bool nonAudioResponse = false;
    long httpCode = 0;
    std::string errorPreview;
    bool checkedHeaders = false;
};

size_t streamWriteCallback(void* contents, size_t size, size_t nmemb, void* userp) {
    const size_t total = size * nmemb;
    auto* ctx = static_cast<StreamContext*>(userp);

    if (ctx->callbacks && ctx->callbacks->shouldAbort && ctx->callbacks->shouldAbort()) {
        ctx->aborted = true;
        return 0;
    }

    if (ctx->callbacks && ctx->callbacks->shouldPause && ctx->callbacks->shouldPause()) {
        ctx->paused = true;
        return CURL_WRITEFUNC_PAUSE;
    }

    if (!ctx->checkedHeaders) {
        ctx->checkedHeaders = true;
        curl_easy_getinfo(ctx->curl, CURLINFO_RESPONSE_CODE, &ctx->httpCode);
        if (ctx->httpCode >= 400) {
            ctx->badHttpStatus = true;
            return 0;
        }
        char* contentType = nullptr;
        if (curl_easy_getinfo(ctx->curl, CURLINFO_CONTENT_TYPE, &contentType) == CURLE_OK && contentType) {
            if (std::strstr(contentType, "application/json") != nullptr ||
                std::strstr(contentType, "text/xml") != nullptr ||
                std::strstr(contentType, "application/xml") != nullptr ||
                std::strstr(contentType, "text/html") != nullptr) {
                ctx->nonAudioResponse = true;
                const size_t previewLen = total < 200 ? total : 200;
                ctx->errorPreview.assign(static_cast<const char*>(contents), previewLen);
                return 0;
            }
        }
    }

    ctx->bytesReceived += total;
    if (ctx->callbacks && ctx->callbacks->onData) {
        if (!ctx->callbacks->onData(static_cast<const uint8_t*>(contents), total)) {
            ctx->aborted = true;
            return 0;
        }
    }
    return total;
}

int streamProgressCallback(void* clientp, curl_off_t /*dltotal*/, curl_off_t /*dlnow*/,
                           curl_off_t /*ultotal*/, curl_off_t /*ulnow*/) {
    auto* ctx = static_cast<StreamContext*>(clientp);
    if (ctx->callbacks && ctx->callbacks->shouldAbort && ctx->callbacks->shouldAbort()) {
        ctx->aborted = true;
        return 1; // Aborta curl_easy_perform inmediatamente.
    }
    if (ctx->paused && ctx->callbacks && ctx->callbacks->shouldPause && !ctx->callbacks->shouldPause()) {
        ctx->paused = false;
        curl_easy_pause(ctx->curl, CURLPAUSE_CONT);
    }
    return 0;
}

} // namespace

HttpResponse HttpClient::get(const std::string& url, long connectTimeoutSec, long totalTimeoutSec) const {
    HttpResponse resp;
    CURL* curl = curl_easy_init();
    if (!curl) {
        resp.error = "No se pudo crear la sesión HTTP (curl_easy_init).";
        return resp;
    }

    char errBuf[CURL_ERROR_SIZE] = {};
    const auto t0 = std::chrono::steady_clock::now();

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeStringCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &resp.body);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errBuf);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, connectTimeoutSec);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, totalTimeoutSec);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "NaviWU/0.1");
    configureTls(curl);

    resp.curlCode = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &resp.httpCode);

    const auto t1 = std::chrono::steady_clock::now();
    resp.elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();

    curl_easy_cleanup(curl);

    if (resp.curlCode != CURLE_OK) {
        resp.error = describeCurlError(resp.curlCode, errBuf);
        return resp;
    }

    if (resp.httpCode < 200 || resp.httpCode >= 300) {
        resp.error = i18n::trs("El servidor respondió con código HTTP ",
                               "Server returned HTTP status ") +
                     std::to_string(resp.httpCode) + ".";
        return resp;
    }

    resp.ok = true;
    return resp;
}

StreamResult HttpClient::streamGet(const std::string& url,
                                   const StreamCallbacks& callbacks,
                                   long connectTimeoutSec,
                                   long lowSpeedLimitBytesPerSec,
                                   long lowSpeedTimeSec) const {
    StreamResult out;
    CURL* curl = curl_easy_init();
    if (!curl) {
        out.error = "No se pudo crear la sesión de streaming (curl_easy_init).";
        return out;
    }

    StreamContext ctx;
    ctx.curl = curl;
    ctx.callbacks = &callbacks;
    char errBuf[CURL_ERROR_SIZE] = {};

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, streamWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, streamProgressCallback);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &ctx);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errBuf);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, connectTimeoutSec);
    // Sin timeout total (una canción puede durar muchos minutos), pero sí detección de corte de red:
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 0L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, lowSpeedLimitBytesPerSec);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, lowSpeedTimeSec);
    curl_easy_setopt(curl, CURLOPT_BUFFERSIZE, 16384L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "NaviWU/0.1");
    configureTls(curl);

    CURLM* multi = curl_multi_init();
    if (!multi) {
        curl_easy_cleanup(curl);
        out.error = "No se pudo inicializar curl_multi_init.";
        return out;
    }

    curl_multi_add_handle(multi, curl);

    int stillRunning = 1;
    out.curlCode = CURLE_OK;

    while (stillRunning > 0) {
        if (callbacks.shouldAbort && callbacks.shouldAbort()) {
            ctx.aborted = true;
            break;
        }
        if (ctx.paused && callbacks.shouldPause && !callbacks.shouldPause()) {
            ctx.paused = false;
            curl_easy_pause(curl, CURLPAUSE_CONT);
        }

        const CURLMcode mc = curl_multi_perform(multi, &stillRunning);
        if (mc != CURLM_OK) {
            out.curlCode = CURLE_RECV_ERROR;
            break;
        }

        int msgsLeft = 0;
        while (CURLMsg* msg = curl_multi_info_read(multi, &msgsLeft)) {
            if (msg->msg == CURLMSG_DONE) {
                out.curlCode = msg->data.result;
                stillRunning = 0;
            }
        }

        if (stillRunning > 0) {
            curl_multi_poll(multi, nullptr, 0, 50, nullptr);
        }
    }

    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &out.httpCode);
    out.bytesReceived = ctx.bytesReceived;
    out.aborted = ctx.aborted;

    curl_multi_remove_handle(multi, curl);
    curl_multi_cleanup(multi);
    curl_easy_cleanup(curl);

    if (ctx.aborted) {
        out.ok = false;
        return out;
    }

    if (ctx.badHttpStatus || (out.httpCode >= 400)) {
        out.error = i18n::trs("El servidor devolvió HTTP ", "Server returned HTTP ") +
                    std::to_string(out.httpCode) +
                    i18n::tr(" al solicitar el stream de audio.", " while requesting the audio stream.");
        return out;
    }

    if (ctx.nonAudioResponse) {
        out.error = i18n::tr("Navidrome devolvió un error en lugar de audio MP3 (revisa transcodificación).",
                             "Server returned an error instead of MP3 audio (check transcoding).");
        return out;
    }

    if (out.curlCode != CURLE_OK) {
        out.error = describeCurlError(out.curlCode, errBuf);
        return out;
    }

    if (out.bytesReceived == 0) {
        out.error = i18n::tr("El servidor cerró el stream sin enviar datos de audio.",
                             "Server closed the stream without sending audio data.");
        return out;
    }

    out.ok = true;
    return out;
}

std::string HttpClient::urlEncode(const std::string& value) {
    CURL* curl = curl_easy_init();
    if (!curl) {
        return value;
    }
    char* encoded = curl_easy_escape(curl, value.c_str(), static_cast<int>(value.size()));
    std::string out = encoded ? std::string(encoded) : value;
    if (encoded) {
        curl_free(encoded);
    }
    curl_easy_cleanup(curl);
    return out;
}

std::string HttpClient::describeCurlError(CURLcode code, const char* detail) {
    switch (code) {
        case CURLE_COULDNT_RESOLVE_HOST:
            return i18n::tr("No se pudo resolver el servidor (DNS). Prueba con la IP local.",
                            "Could not resolve server hostname (DNS). Try using the IP address.");
        case CURLE_COULDNT_CONNECT:
            return i18n::tr("No se pudo conectar al servidor. Comprueba IP, puerto y que esté encendido.",
                            "Could not connect to server. Check IP, port, and server status.");
        case CURLE_OPERATION_TIMEDOUT:
            return i18n::tr("Se agotó el tiempo de espera o se perdió la conexión de red.",
                            "Connection timed out or network connection was lost.");
        case CURLE_RECV_ERROR:
        case CURLE_SEND_ERROR:
        case CURLE_PARTIAL_FILE:
            return i18n::tr("Se interrumpió la conexión de red durante la transmisión.",
                            "Network connection was interrupted during transfer.");
        case CURLE_PEER_FAILED_VERIFICATION:
            return i18n::tr("Certificado HTTPS no válido o fecha/hora incorrecta en la Wii U.",
                            "Invalid HTTPS certificate or wrong Wii U system date/time.");
        case CURLE_SSL_CACERT_BADFILE:
            return i18n::tr("No se encontró el almacén de certificados raíz (cacert.pem).",
                            "Root CA certificate bundle (cacert.pem) not found.");
        case CURLE_SSL_CONNECT_ERROR:
            return i18n::tr("Error TLS/HTTPS: comprueba que el servidor soporta TLS 1.2.",
                            "TLS/HTTPS error: make sure the server supports TLS 1.2.");
        default: {
            std::string msg = i18n::trs("Error de red (curl ", "Network error (curl ") +
                              std::to_string(static_cast<int>(code)) + "): ";
            if (detail && detail[0] != '\0') {
                msg += detail;
            } else {
                msg += curl_easy_strerror(code);
            }
            return msg;
        }
    }
}

} // namespace net

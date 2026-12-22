#include "net/NetworkManager.hpp"

#include <curl/curl.h>
#include <nn/ac.h>

#include <cstdio>
#include <cstdint>

namespace net {

NetworkManager::NetworkManager() {
    if (NNResult_IsSuccess(ACInitialize())) {
        acInitialized_ = true;
    }
    if (curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK) {
        curlInitialized_ = true;
    }
}

NetworkManager::~NetworkManager() {
    if (curlInitialized_) {
        curl_global_cleanup();
        curlInitialized_ = false;
    }
    if (acInitialized_) {
        ACFinalize();
        acInitialized_ = false;
    }
}

bool NetworkManager::isConnected() const {
    if (!acInitialized_) {
        return false;
    }
    BOOL connected = FALSE;
    if (NNResult_IsFailure(ACIsApplicationConnected(&connected))) {
        return false;
    }
    return connected == TRUE;
}

bool NetworkManager::ensureConnected(std::string& outError) {
    if (!acInitialized_) {
        outError = "No se pudo inicializar el subsistema de red (nn::ac).";
        return false;
    }
    if (!curlInitialized_) {
        outError = "No se pudo inicializar libcurl.";
        return false;
    }

    if (isConnected()) {
        return true;
    }

    // Intentar conectar con el perfil de red por defecto de la Wii U.
    const NNResult res = ACConnect();
    if (NNResult_IsFailure(res) || !isConnected()) {
        outError = "La Wii U no tiene conexión de red activa. "
                   "Revisa Wi-Fi o adaptador LAN en Ajustes de la consola.";
        return false;
    }
    return true;
}

std::string NetworkManager::localIpAddress() const {
    if (!acInitialized_) {
        return "(sin red)";
    }
    uint32_t ip = 0;
    if (NNResult_IsFailure(ACGetAssignedAddress(&ip)) || ip == 0) {
        return "(sin IP)";
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%u.%u.%u.%u",
                  (ip >> 24U) & 0xFFU,
                  (ip >> 16U) & 0xFFU,
                  (ip >> 8U) & 0xFFU,
                  ip & 0xFFU);
    return std::string(buf);
}

} // namespace net

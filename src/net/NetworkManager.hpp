#pragma once

#include <string>

namespace net {

// Inicializa nn::ac y libcurl de forma independiente de SDL2.
class NetworkManager {
public:
    NetworkManager();
    ~NetworkManager();

    NetworkManager(const NetworkManager&) = delete;
    NetworkManager& operator=(const NetworkManager&) = delete;

    // Verifica que la Wii U tenga red activa; intenta conectar con ACConnect si es necesario.
    bool ensureConnected(std::string& outError);

    bool isConnected() const;
    std::string localIpAddress() const;

private:
    bool acInitialized_ = false;
    bool curlInitialized_ = false;
};

} // namespace net

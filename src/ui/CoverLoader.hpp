#pragma once

#include <SDL.h>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace ui {

// Carga en segundo plano únicamente la carátula de la canción actual (a 400 px).
// Descarta automáticamente cualquier descarga obsoleta si la canción cambia antes de terminar.
class CoverLoader {
public:
    CoverLoader();
    ~CoverLoader();

    CoverLoader(const CoverLoader&) = delete;
    CoverLoader& operator=(const CoverLoader&) = delete;

    // Solicita la carátula para coverId/url. Si coverId cambia, limpia la textura actual
    // y descarta cualquier descarga anterior en curso.
    void request(const std::string& coverId, const std::string& url);

    // Limpia la carátula actual (por ejemplo al detener reproducción o cambiar de servidor).
    void clear();

    // Llamar en el hilo principal una vez por fotograma para subir la textura lista a SDL.
    void poll(SDL_Renderer* renderer);

    // Devuelve la textura actual o nullptr si no hay carátula lista (mostrar marcador).
    SDL_Texture* texture() const { return currentTexture_; }

    void shutdown();

private:
    struct Job {
        uint32_t generation = 0;
        std::string url;
    };

    void workerLoop();
    void destroyTexture();

    std::atomic<uint32_t> activeGeneration_{0};
    std::string activeCoverId_;
    SDL_Texture* currentTexture_ = nullptr;

    std::mutex mutex_;
    std::condition_variable cv_;
    bool quit_ = false;
    bool hasPendingJob_ = false;
    Job pendingJob_;

    SDL_Surface* readySurface_ = nullptr;
    uint32_t readyGeneration_ = 0;

    std::thread worker_;
};

} // namespace ui

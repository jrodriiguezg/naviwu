#include "ui/CoverLoader.hpp"
#include "net/HttpClient.hpp"

#include <SDL_image.h>

namespace ui {

CoverLoader::CoverLoader() {
    worker_ = std::thread(&CoverLoader::workerLoop, this);
}

CoverLoader::~CoverLoader() {
    shutdown();
}

void CoverLoader::shutdown() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (quit_) {
            destroyTexture();
            return;
        }
        quit_ = true;
        hasPendingJob_ = false;
        activeGeneration_.fetch_add(1);
    }
    cv_.notify_all();

    if (worker_.joinable()) {
        worker_.join();
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (readySurface_) {
            SDL_FreeSurface(readySurface_);
            readySurface_ = nullptr;
        }
    }
    destroyTexture();
}

void CoverLoader::destroyTexture() {
    if (currentTexture_) {
        SDL_DestroyTexture(currentTexture_);
        currentTexture_ = nullptr;
    }
}

void CoverLoader::clear() {
    activeGeneration_.fetch_add(1);
    activeCoverId_.clear();
    destroyTexture();

    std::lock_guard<std::mutex> lock(mutex_);
    hasPendingJob_ = false;
    if (readySurface_) {
        SDL_FreeSurface(readySurface_);
        readySurface_ = nullptr;
    }
}

void CoverLoader::request(const std::string& coverId, const std::string& url) {
    if (coverId.empty() || url.empty()) {
        clear();
        return;
    }

    // Si es la misma carátula (mismo álbum) y ya la tenemos o está en curso, no parpadear ni re-descargar.
    if (coverId == activeCoverId_) {
        return;
    }

    const uint32_t gen = activeGeneration_.fetch_add(1) + 1;
    activeCoverId_ = coverId;
    destroyTexture();

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (readySurface_) {
            SDL_FreeSurface(readySurface_);
            readySurface_ = nullptr;
        }
        pendingJob_ = Job{gen, url};
        hasPendingJob_ = true;
    }
    cv_.notify_one();
}

void CoverLoader::poll(SDL_Renderer* renderer) {
    SDL_Surface* surf = nullptr;
    uint32_t surfGen = 0;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (readySurface_) {
            surf = readySurface_;
            surfGen = readyGeneration_;
            readySurface_ = nullptr;
        }
    }

    if (!surf) {
        return;
    }

    // Descartar si la canción cambió mientras se subía la superficie.
    if (surfGen != activeGeneration_.load() || !renderer) {
        SDL_FreeSurface(surf);
        return;
    }

    destroyTexture();
    currentTexture_ = SDL_CreateTextureFromSurface(renderer, surf);
    if (currentTexture_) {
        SDL_SetTextureScaleMode(currentTexture_, SDL_ScaleModeLinear);
    }
    SDL_FreeSurface(surf);
}

void CoverLoader::workerLoop() {
    net::HttpClient http;

    while (true) {
        Job job;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this]() { return quit_ || hasPendingJob_; });
            if (quit_) {
                return;
            }
            job = std::move(pendingJob_);
            hasPendingJob_ = false;
        }

        if (job.generation != activeGeneration_.load()) {
            continue;
        }

        const net::HttpResponse resp = http.get(job.url, 4, 8);
        if (!resp.ok || resp.body.empty()) {
            continue;
        }

        // Descartar antes de decodificar si ya cambió de canción.
        if (job.generation != activeGeneration_.load()) {
            continue;
        }

        SDL_RWops* rw = SDL_RWFromConstMem(resp.body.data(), static_cast<int>(resp.body.size()));
        if (!rw) {
            continue;
        }
        SDL_Surface* decoded = IMG_Load_RW(rw, 1);
        if (!decoded) {
            continue;
        }

        // Descartar tras decodificar si ya cambió de canción.
        if (job.generation != activeGeneration_.load()) {
            SDL_FreeSurface(decoded);
            continue;
        }

        std::lock_guard<std::mutex> lock(mutex_);
        if (quit_ || job.generation != activeGeneration_.load()) {
            SDL_FreeSurface(decoded);
            continue;
        }
        if (readySurface_) {
            SDL_FreeSurface(readySurface_);
        }
        readySurface_ = decoded;
        readyGeneration_ = job.generation;
    }
}

} // namespace ui

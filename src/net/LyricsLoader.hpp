#pragma once

#include "config/ServerStore.hpp"
#include "net/SubsonicTypes.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace net {

enum class LyricsStatus {
    Idle,
    Loading,
    Found,
    NotFound,
    Error
};

struct LyricsSnapshot {
    LyricsStatus status = LyricsStatus::Idle;
    std::string songId;
    LyricsData data;
    std::string error;
};

// Carga asíncrona de letras para la canción actual (1 hilo persistente, sin SDL2).
// Descarta automáticamente respuestas obsoletas si la canción cambia antes de terminar.
class LyricsLoader {
public:
    LyricsLoader();
    ~LyricsLoader();

    LyricsLoader(const LyricsLoader&) = delete;
    LyricsLoader& operator=(const LyricsLoader&) = delete;

    void request(const config::ServerProfile& profile, const Song& song);
    void clear();
    void shutdown();

    LyricsSnapshot snapshot() const;

private:
    struct Job {
        uint32_t generation = 0;
        config::ServerProfile profile;
        Song song;
    };

    void workerLoop();

    std::atomic<uint32_t> activeGeneration_{0};

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    bool quit_ = false;
    bool hasPendingJob_ = false;
    Job pendingJob_;
    LyricsSnapshot state_;

    std::thread worker_;
};

} // namespace net

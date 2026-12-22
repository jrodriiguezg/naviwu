#include "net/LyricsLoader.hpp"
#include "net/SubsonicClient.hpp"

namespace net {

LyricsLoader::LyricsLoader() {
    worker_ = std::thread(&LyricsLoader::workerLoop, this);
}

LyricsLoader::~LyricsLoader() {
    shutdown();
}

void LyricsLoader::shutdown() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (quit_) return;
        quit_ = true;
        hasPendingJob_ = false;
        activeGeneration_.fetch_add(1);
    }
    cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
}

void LyricsLoader::clear() {
    activeGeneration_.fetch_add(1);
    std::lock_guard<std::mutex> lock(mutex_);
    hasPendingJob_ = false;
    state_ = LyricsSnapshot{};
}

void LyricsLoader::request(const config::ServerProfile& profile, const Song& song) {
    if (song.id.empty()) {
        clear();
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_.songId == song.id &&
            (state_.status == LyricsStatus::Loading ||
             state_.status == LyricsStatus::Found ||
             state_.status == LyricsStatus::NotFound)) {
            return;
        }
    }

    const uint32_t gen = activeGeneration_.fetch_add(1) + 1;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        state_ = LyricsSnapshot{};
        state_.status = LyricsStatus::Loading;
        state_.songId = song.id;
        pendingJob_ = Job{gen, profile, song};
        hasPendingJob_ = true;
    }
    cv_.notify_one();
}

LyricsSnapshot LyricsLoader::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}

void LyricsLoader::workerLoop() {
    while (true) {
        Job job;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this]() { return quit_ || hasPendingJob_; });
            if (quit_) return;
            job = std::move(pendingJob_);
            hasPendingJob_ = false;
        }

        if (job.generation != activeGeneration_.load()) {
            continue;
        }

        SubsonicClient cli(job.profile);
        const LyricsResult res = cli.getLyrics(job.song);

        if (job.generation != activeGeneration_.load()) {
            continue;
        }

        std::lock_guard<std::mutex> lock(mutex_);
        if (quit_ || job.generation != activeGeneration_.load()) {
            continue;
        }

        state_.songId = job.song.id;
        if (!res.ok) {
            state_.status = LyricsStatus::Error;
            state_.error = res.error;
            state_.data = LyricsData{};
        } else if (res.found && !res.lyrics.lines.empty()) {
            state_.status = LyricsStatus::Found;
            state_.data = res.lyrics;
            state_.error.clear();
        } else {
            state_.status = LyricsStatus::NotFound;
            state_.data = LyricsData{};
            state_.error.clear();
        }
    }
}

} // namespace net

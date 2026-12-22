#include "audio/PlaybackQueue.hpp"

#include <algorithm>
#include <chrono>
#include <numeric>
#include <random>

namespace audio {

void PlaybackQueue::setTracks(std::vector<net::Song> tracks, size_t startIndex) {
    tracks_ = std::move(tracks);
    if (tracks_.empty()) {
        order_.clear();
        currentIndex_ = 0;
        return;
    }
    if (startIndex >= tracks_.size()) {
        startIndex = 0;
    }
    rebuildOrder(startIndex);
}

void PlaybackQueue::appendTrack(const net::Song& track) {
    const size_t newTrackIdx = tracks_.size();
    tracks_.push_back(track);
    order_.push_back(newTrackIdx);
    if (tracks_.size() == 1) {
        currentIndex_ = 0;
    }
}

void PlaybackQueue::clear() {
    tracks_.clear();
    order_.clear();
    currentIndex_ = 0;
}

const net::Song* PlaybackQueue::current() const {
    if (order_.empty() || currentIndex_ >= order_.size()) {
        return nullptr;
    }
    return &tracks_[order_[currentIndex_]];
}

const net::Song* PlaybackQueue::trackAtOrder(size_t orderIndex) const {
    if (orderIndex >= order_.size()) {
        return nullptr;
    }
    return &tracks_[order_[orderIndex]];
}

bool PlaybackQueue::hasNext() const {
    return !order_.empty() && (currentIndex_ + 1) < order_.size();
}

bool PlaybackQueue::hasPrev() const {
    return !order_.empty() && currentIndex_ > 0;
}

const net::Song* PlaybackQueue::next() {
    if (!hasNext()) {
        return nullptr;
    }
    ++currentIndex_;
    return current();
}

const net::Song* PlaybackQueue::prev() {
    if (!hasPrev()) {
        return nullptr;
    }
    --currentIndex_;
    return current();
}

const net::Song* PlaybackQueue::select(size_t index) {
    if (index >= order_.size()) {
        return nullptr;
    }
    currentIndex_ = index;
    return current();
}

void PlaybackQueue::setShuffle(bool enabled) {
    if (shuffle_ == enabled) {
        return;
    }
    shuffle_ = enabled;
    if (tracks_.empty()) {
        return;
    }
    const size_t activeTrack = (currentIndex_ < order_.size()) ? order_[currentIndex_] : 0;
    rebuildOrder(activeTrack);
}

void PlaybackQueue::rebuildOrder(size_t keepTrackIndex) {
    order_.resize(tracks_.size());
    std::iota(order_.begin(), order_.end(), 0);

    if (!shuffle_) {
        currentIndex_ = keepTrackIndex;
        return;
    }

    const auto seed = static_cast<uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    std::mt19937_64 rng(seed);

    // Poner la pista actual al inicio y barajar el resto.
    std::swap(order_[0], order_[keepTrackIndex]);
    if (order_.size() > 1) {
        std::shuffle(order_.begin() + 1, order_.end(), rng);
    }
    currentIndex_ = 0;
}

} // namespace audio

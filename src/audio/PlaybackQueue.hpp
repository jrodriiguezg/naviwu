#pragma once

#include "net/SubsonicTypes.hpp"

#include <cstddef>
#include <vector>

namespace audio {

// Cola de reproducción independiente de SDL2.
class PlaybackQueue {
public:
    void setTracks(std::vector<net::Song> tracks, size_t startIndex = 0);
    void appendTrack(const net::Song& track);
    void clear();

    bool empty() const { return tracks_.empty(); }
    size_t size() const { return tracks_.size(); }
    size_t currentIndex() const { return currentIndex_; }

    const net::Song* current() const;
    bool hasNext() const;
    bool hasPrev() const;

    const net::Song* next();
    const net::Song* prev();
    const net::Song* select(size_t index);

    void setShuffle(bool enabled);
    bool isShuffle() const { return shuffle_; }

    const std::vector<net::Song>& tracks() const { return tracks_; }
    const net::Song* trackAtOrder(size_t orderIndex) const;

private:
    void rebuildOrder(size_t keepTrackIndex);

    std::vector<net::Song> tracks_;
    std::vector<size_t> order_;
    size_t currentIndex_ = 0; // Índice dentro de order_
    bool shuffle_ = false;
};

} // namespace audio

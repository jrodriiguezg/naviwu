#pragma once

#include "audio/IAudioOutput.hpp"
#include "audio/RingBuffer.hpp"
#include "net/SubsonicTypes.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace audio {

enum class PlayerState {
    Stopped,
    Connecting,
    Buffering,
    Playing,
    Paused,
    Finished,
    Error
};

struct PlayerSnapshot {
    PlayerState state = PlayerState::Stopped;
    net::Song song;
    int sampleRate = 0;
    int channels = 0;
    int elapsedSec = 0;
    int elapsedMs = 0;
    int bufferedMs = 0;
    int bufferPercent = 0;
    uint64_t bytesDownloaded = 0;
    uint32_t underrunCount = 0;
    bool downloadComplete = false;
    std::string error;
};

// Reproductor por streaming HTTP -> MP3 -> RingBuffer PCM -> IAudioOutput.
// 100% independiente de SDL2.
class StreamPlayer {
public:
    explicit StreamPlayer(IAudioOutput& output);
    ~StreamPlayer();

    StreamPlayer(const StreamPlayer&) = delete;
    StreamPlayer& operator=(const StreamPlayer&) = delete;

    // Inicia streaming en hilo aparte (cancela la reproducción anterior al instante).
    void play(const net::Song& song, const std::string& streamUrl);
    void stop();

    void setPaused(bool paused);
    void togglePause();

    // Llamar al suspender/reanudar desde el menú HOME.
    void onEnterBackground();
    void onEnterForeground();

    bool isActivePlayback() const;
    PlayerSnapshot snapshot() const;

    static const char* stateName(PlayerState state);

private:
    void workerMain(net::Song song, std::string streamUrl);
    size_t onAudioRender(int16_t* dstSamples, size_t frameCount);
    void setError(const std::string& message);

    IAudioOutput& output_;
    // ~5,9 s de PCM a 44,1 kHz estéreo (1 MB de RAM). Suficiente colchón sin descargar todo.
    PcmRingBuffer ringBuffer_{524288};

    std::thread workerThread_;
    std::atomic<bool> stopRequested_{false};
    std::atomic<bool> userPaused_{false};
    std::atomic<bool> backgroundPaused_{false};
    std::atomic<bool> rebuffering_{false};
    std::atomic<bool> downloadFinished_{false};
    std::atomic<bool> downloadFailed_{false};

    std::atomic<int> sampleRate_{0};
    std::atomic<int> channels_{0};
    std::atomic<uint32_t> playedFrames_{0};
    std::atomic<uint32_t> bytesDownloaded_{0};
    std::atomic<uint32_t> underrunCount_{0};
    std::atomic<PlayerState> state_{PlayerState::Stopped};

    mutable std::mutex infoMutex_;
    net::Song currentSong_;
    std::string lastError_;
};

} // namespace audio

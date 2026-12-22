#include "audio/StreamPlayer.hpp"
#include "audio/Mp3Decoder.hpp"
#include "i18n/I18n.hpp"
#include "net/HttpClient.hpp"

#include <chrono>
#include <cstring>

namespace audio {

namespace {
// Tiempo de pre-buffer antes de arrancar audio (~1,2 s) y tras un corte momentáneo (~0,8 s).
constexpr int kInitialPrebufferMs = 1200;
constexpr int kRebufferResumeMs = 800;
constexpr size_t kDecodeChunkSamples = 8192;
} // namespace

StreamPlayer::StreamPlayer(IAudioOutput& output) : output_(output) {}

StreamPlayer::~StreamPlayer() {
    stop();
}

void StreamPlayer::play(const net::Song& song, const std::string& streamUrl) {
    stop();

    stopRequested_.store(false);
    userPaused_.store(false);
    backgroundPaused_.store(false);
    rebuffering_.store(true);
    downloadFinished_.store(false);
    downloadFailed_.store(false);

    sampleRate_.store(0);
    channels_.store(0);
    playedFrames_.store(0);
    bytesDownloaded_.store(0);
    underrunCount_.store(0);
    ringBuffer_.clear();

    {
        std::lock_guard<std::mutex> lock(infoMutex_);
        currentSong_ = song;
        lastError_.clear();
    }

    state_.store(PlayerState::Connecting);
    workerThread_ = std::thread(&StreamPlayer::workerMain, this, song, streamUrl);
}

void StreamPlayer::stop() {
    stopRequested_.store(true);

    if (workerThread_.joinable()) {
        workerThread_.join();
    }

    output_.close();
    ringBuffer_.clear();
    userPaused_.store(false);
    backgroundPaused_.store(false);
    rebuffering_.store(false);
    downloadFinished_.store(false);
    downloadFailed_.store(false);
    state_.store(PlayerState::Stopped);
}

void StreamPlayer::setPaused(bool paused) {
    const PlayerState st = state_.load();
    if (st != PlayerState::Playing && st != PlayerState::Paused && st != PlayerState::Buffering) {
        return;
    }

    userPaused_.store(paused);
    if (output_.isOpen()) {
        output_.setPaused(paused || backgroundPaused_.load());
    }

    if (paused) {
        state_.store(PlayerState::Paused);
    } else if (rebuffering_.load()) {
        state_.store(PlayerState::Buffering);
    } else {
        state_.store(PlayerState::Playing);
    }
}

void StreamPlayer::togglePause() {
    setPaused(!userPaused_.load());
}

void StreamPlayer::onEnterBackground() {
    backgroundPaused_.store(true);
    if (output_.isOpen()) {
        output_.setPaused(true);
    }
}

void StreamPlayer::onEnterForeground() {
    backgroundPaused_.store(false);
    const PlayerState st = state_.load();
    if (output_.isOpen() && !userPaused_.load() &&
        (st == PlayerState::Playing || st == PlayerState::Buffering)) {
        output_.setPaused(false);
    }
}

bool StreamPlayer::isActivePlayback() const {
    const PlayerState st = state_.load();
    return st == PlayerState::Connecting ||
           st == PlayerState::Buffering ||
           st == PlayerState::Playing;
}

void StreamPlayer::setError(const std::string& message) {
    {
        std::lock_guard<std::mutex> lock(infoMutex_);
        lastError_ = message;
    }
    downloadFailed_.store(true);
    state_.store(PlayerState::Error);
}

PlayerSnapshot StreamPlayer::snapshot() const {
    PlayerSnapshot snap;
    snap.state = state_.load();
    snap.sampleRate = sampleRate_.load();
    snap.channels = channels_.load();
    snap.bytesDownloaded = bytesDownloaded_.load();
    snap.underrunCount = underrunCount_.load();
    snap.downloadComplete = downloadFinished_.load();

    if (snap.sampleRate > 0 && snap.channels > 0) {
        const uint64_t frames = static_cast<uint64_t>(playedFrames_.load());
        snap.elapsedSec = static_cast<int>(frames / static_cast<uint64_t>(snap.sampleRate));
        snap.elapsedMs = static_cast<int>((frames * 1000ULL) / static_cast<uint64_t>(snap.sampleRate));
        const size_t availSamples = ringBuffer_.availableRead();
        const size_t availFrames = availSamples / static_cast<size_t>(snap.channels);
        snap.bufferedMs = static_cast<int>((availFrames * 1000ULL) / static_cast<size_t>(snap.sampleRate));
        snap.bufferPercent = static_cast<int>((availSamples * 100ULL) / ringBuffer_.capacity());
    }

    {
        std::lock_guard<std::mutex> lock(infoMutex_);
        snap.song = currentSong_;
        snap.error = lastError_;
    }
    return snap;
}

size_t StreamPlayer::onAudioRender(int16_t* dstSamples, size_t frameCount) {
    const int ch = channels_.load();
    const int sr = sampleRate_.load();
    const size_t neededSamples = frameCount * static_cast<size_t>(ch > 0 ? ch : 2);

    if (stopRequested_.load() || userPaused_.load() || backgroundPaused_.load() || sr <= 0 || ch <= 0) {
        std::memset(dstSamples, 0, neededSamples * sizeof(int16_t));
        return frameCount;
    }

    // Si estamos haciendo pre-buffer o re-buffering, esperar umbral o fin de descarga.
    if (rebuffering_.load()) {
        const size_t resumeThreshold =
            (static_cast<size_t>(sr) * static_cast<size_t>(ch) * kRebufferResumeMs) / 1000U;
        if (ringBuffer_.availableRead() >= resumeThreshold || downloadFinished_.load()) {
            rebuffering_.store(false);
            if (!userPaused_.load()) {
                state_.store(PlayerState::Playing);
            }
        } else {
            std::memset(dstSamples, 0, neededSamples * sizeof(int16_t));
            return frameCount;
        }
    }

    const size_t gotSamples = ringBuffer_.read(dstSamples, neededSamples);
    if (gotSamples > 0) {
        playedFrames_.fetch_add(static_cast<uint32_t>(gotSamples / static_cast<size_t>(ch)),
                                std::memory_order_relaxed);
    }

    if (gotSamples < neededSamples) {
        std::memset(dstSamples + gotSamples, 0, (neededSamples - gotSamples) * sizeof(int16_t));

        if (downloadFinished_.load()) {
            if (ringBuffer_.availableRead() == 0) {
                if (downloadFailed_.load()) {
                    state_.store(PlayerState::Error);
                } else {
                    state_.store(PlayerState::Finished);
                }
            }
        } else {
            // Corte temporal de red / velocidad lenta: re-buffer limpio sin repetir muestras.
            underrunCount_.fetch_add(1, std::memory_order_relaxed);
            rebuffering_.store(true);
            state_.store(PlayerState::Buffering);
        }
    }

    return frameCount;
}

void StreamPlayer::workerMain(net::Song /*song*/, std::string streamUrl) {
    Mp3Decoder decoder;
    std::string decErr;
    if (!decoder.init(decErr)) {
        setError(decErr);
        return;
    }

    int16_t pcmBuf[kDecodeChunkSamples];
    bool audioStarted = false;
    bool outputOpened = false;
    std::string streamErr;

    auto pushSamplesWithBackpressure = [&](const int16_t* data, size_t count) -> bool {
        size_t offset = 0;
        while (offset < count && !stopRequested_.load()) {
            const size_t written = ringBuffer_.write(data + offset, count - offset);
            offset += written;

            // Comprobar si alcanzamos el umbral inicial de pre-buffer para empezar a sonar.
            if (outputOpened && !audioStarted) {
                const int sr = sampleRate_.load();
                const int ch = channels_.load();
                const size_t startThreshold =
                    (static_cast<size_t>(sr) * static_cast<size_t>(ch) * kInitialPrebufferMs) / 1000U;
                if (ringBuffer_.availableRead() >= startThreshold) {
                    rebuffering_.store(false);
                    audioStarted = true;
                    if (!userPaused_.load()) {
                        state_.store(PlayerState::Playing);
                    }
                    output_.setPaused(userPaused_.load() || backgroundPaused_.load());
                }
            }

            if (offset < count) {
                // El ring buffer está lleno (~5-6 s por delante): esperar sin saturar CPU ni RAM.
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
        }
        return !stopRequested_.load();
    };

    auto openOutputIfNeeded = [&]() -> bool {
        if (outputOpened &&
            output_.sampleRate() == decoder.sampleRate() &&
            output_.channels() == decoder.channels()) {
            return true;
        }
        sampleRate_.store(decoder.sampleRate());
        channels_.store(decoder.channels());

        if (!output_.open(decoder.sampleRate(), decoder.channels(),
                          [this](int16_t* dst, size_t frames) {
                              return onAudioRender(dst, frames);
                          })) {
            streamErr = i18n::tr("No se pudo abrir el dispositivo de salida de audio.",
                                 "Could not open audio output device.");
            return false;
        }
        output_.setPaused(true);
        outputOpened = true;
        state_.store(PlayerState::Buffering);
        return true;
    };

    auto drainDecoder = [&]() -> bool {
        while (!stopRequested_.load()) {
            size_t decodedSamples = 0;
            const DecodeStatus ds = decoder.decode(pcmBuf, kDecodeChunkSamples, decodedSamples, decErr);
            if (ds == DecodeStatus::NewFormat) {
                if (!openOutputIfNeeded()) {
                    return false;
                }
                if (decodedSamples > 0 && !pushSamplesWithBackpressure(pcmBuf, decodedSamples)) {
                    return false;
                }
                continue;
            }
            if (ds == DecodeStatus::Ok) {
                if (decoder.hasFormat() && !outputOpened) {
                    if (!openOutputIfNeeded()) {
                        return false;
                    }
                }
                if (decodedSamples > 0 && !pushSamplesWithBackpressure(pcmBuf, decodedSamples)) {
                    return false;
                }
                continue;
            }
            if (ds == DecodeStatus::NeedMore || ds == DecodeStatus::Done) {
                if (decodedSamples > 0 && !pushSamplesWithBackpressure(pcmBuf, decodedSamples)) {
                    return false;
                }
                return true;
            }
            streamErr = decErr;
            return false;
        }
        return false;
    };

    net::HttpClient http;
    net::StreamCallbacks callbacks;
    callbacks.shouldAbort = [this]() {
        return stopRequested_.load();
    };
    callbacks.shouldPause = [this]() {
        // Pausar recepción HTTP si el buffer PCM ya tiene >70% lleno (evita descargar de más
        // y evita falsos timeouts de low-speed cuando el usuario pausa o entra al menú HOME).
        constexpr size_t kMinFreeSamples = 163840; // ~1,8 s libres de margen para 1 chunk de 16 KB
        return ringBuffer_.availableWrite() < kMinFreeSamples;
    };
    callbacks.onData = [&](const uint8_t* data, size_t size) -> bool {
        if (stopRequested_.load()) {
            return false;
        }
        bytesDownloaded_.fetch_add(static_cast<uint32_t>(size), std::memory_order_relaxed);
        if (state_.load() == PlayerState::Connecting) {
            state_.store(PlayerState::Buffering);
        }

        if (!decoder.feed(data, size, decErr)) {
            streamErr = decErr;
            return false;
        }
        return drainDecoder();
    };

    // Conexión en streaming con detección de caída de red (low-speed: <1 KB/s durante 10 s).
    const net::StreamResult sr = http.streamGet(streamUrl, callbacks, 6, 1024, 10);

    if (stopRequested_.load()) {
        return;
    }

    // Drenar últimos frames que queden en libmpg123 si la descarga terminó bien.
    if (sr.ok) {
        drainDecoder();
    }

    if (!sr.ok && !sr.aborted) {
        const std::string errMsg = !streamErr.empty() ? streamErr : sr.error;
        {
            std::lock_guard<std::mutex> lock(infoMutex_);
            lastError_ = errMsg;
        }
        downloadFailed_.store(true);
        downloadFinished_.store(true);

        // Si nunca llegó a sonar nada o ya no queda buffer, mostrar error de inmediato.
        if (!outputOpened || ringBuffer_.availableRead() == 0) {
            state_.store(PlayerState::Error);
        } else if (!audioStarted) {
            // Queda algo en buffer, pero preferimos reportar el fallo claramente.
            state_.store(PlayerState::Error);
        }
        return;
    }

    if (!streamErr.empty()) {
        setError(streamErr);
        return;
    }

    // Canción corta que terminó de descargarse antes de llenar el umbral de pre-buffer.
    downloadFinished_.store(true);
    if (outputOpened && !audioStarted && ringBuffer_.availableRead() > 0) {
        rebuffering_.store(false);
        audioStarted = true;
        if (!userPaused_.load()) {
            state_.store(PlayerState::Playing);
        }
        output_.setPaused(userPaused_.load() || backgroundPaused_.load());
    } else if (!outputOpened) {
        setError(i18n::tr("El stream recibido no contenía frames MP3 válidos.",
                          "Stream did not contain valid MP3 audio frames."));
    }
}

const char* StreamPlayer::stateName(PlayerState state) {
    switch (state) {
        case PlayerState::Stopped:    return i18n::tr("Detenido", "Stopped");
        case PlayerState::Connecting: return i18n::tr("Conectando...", "Connecting...");
        case PlayerState::Buffering:  return i18n::tr("Cargando...", "Buffering...");
        case PlayerState::Playing:    return i18n::tr("Reproduciendo", "Playing");
        case PlayerState::Paused:     return i18n::tr("En pausa", "Paused");
        case PlayerState::Finished:   return i18n::tr("Finalizada", "Finished");
        case PlayerState::Error:      return i18n::tr("Error", "Error");
        default:                      return "?";
    }
}

} // namespace audio

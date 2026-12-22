#include "ui/SdlAudioOutput.hpp"

#include <cstring>

namespace ui {

SdlAudioOutput::~SdlAudioOutput() {
    close();
}

void SdlAudioOutput::sdlAudioCallback(void* userdata, Uint8* stream, int len) {
    auto* self = static_cast<SdlAudioOutput*>(userdata);
    const int ch = (self->channels_ > 0) ? self->channels_ : 2;
    const size_t bytesPerFrame = static_cast<size_t>(ch) * sizeof(int16_t);
    const size_t frameCount = static_cast<size_t>(len) / bytesPerFrame;

    if (!self->callback_ || frameCount == 0) {
        std::memset(stream, 0, static_cast<size_t>(len));
        return;
    }

    auto* dst = reinterpret_cast<int16_t*>(stream);
    const size_t writtenFrames = self->callback_(dst, frameCount);
    if (writtenFrames < frameCount) {
        const size_t writtenBytes = writtenFrames * bytesPerFrame;
        std::memset(stream + writtenBytes, 0, static_cast<size_t>(len) - writtenBytes);
    }
}

bool SdlAudioOutput::open(int sampleRate, int channels, audio::AudioRenderCallback callback) {
    close();

    std::lock_guard<std::mutex> lock(mutex_);
    callback_ = std::move(callback);

    SDL_AudioSpec desired {};
    SDL_AudioSpec obtained {};
    desired.freq = sampleRate;
    desired.format = AUDIO_S16SYS; // Endianness nativo del host (big-endian en PowerPC Wii U).
    desired.channels = static_cast<Uint8>(channels);
    desired.samples = 2048;        // ~42-46 ms: estable en Wii U AX sin chasquidos.
    desired.callback = &SdlAudioOutput::sdlAudioCallback;
    desired.userdata = this;

    // allowed_changes = 0: SDL garantiza el formato solicitado exacto.
    const SDL_AudioDeviceID dev = SDL_OpenAudioDevice(nullptr, 0, &desired, &obtained, 0);
    if (dev == 0) {
        callback_ = nullptr;
        return false;
    }

    deviceId_ = dev;
    sampleRate_ = obtained.freq;
    channels_ = obtained.channels;
    return true;
}

void SdlAudioOutput::close() {
    SDL_AudioDeviceID dev = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        dev = deviceId_;
        deviceId_ = 0;
        sampleRate_ = 0;
        channels_ = 0;
    }

    // Cerrar fuera del mutex para evitar deadlock con el hilo de callback de SDL.
    if (dev != 0) {
        SDL_PauseAudioDevice(dev, 1);
        SDL_CloseAudioDevice(dev);
    }

    std::lock_guard<std::mutex> lock(mutex_);
    callback_ = nullptr;
}

void SdlAudioOutput::setPaused(bool paused) {
    SDL_AudioDeviceID dev = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        dev = deviceId_;
    }
    if (dev != 0) {
        SDL_PauseAudioDevice(dev, paused ? 1 : 0);
    }
}

bool SdlAudioOutput::isOpen() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return deviceId_ != 0;
}

int SdlAudioOutput::sampleRate() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return sampleRate_;
}

int SdlAudioOutput::channels() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return channels_;
}

} // namespace ui

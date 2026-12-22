#pragma once

#include "audio/IAudioOutput.hpp"

#include <SDL.h>
#include <mutex>

namespace ui {

// Implementación SDL2 de audio::IAudioOutput.
// Toda la dependencia de SDL2 Audio queda aislada en esta clase.
class SdlAudioOutput final : public audio::IAudioOutput {
public:
    SdlAudioOutput() = default;
    ~SdlAudioOutput() override;

    SdlAudioOutput(const SdlAudioOutput&) = delete;
    SdlAudioOutput& operator=(const SdlAudioOutput&) = delete;

    bool open(int sampleRate, int channels, audio::AudioRenderCallback callback) override;
    void close() override;
    void setPaused(bool paused) override;
    bool isOpen() const override;
    int sampleRate() const override;
    int channels() const override;

private:
    static void sdlAudioCallback(void* userdata, Uint8* stream, int len);

    mutable std::mutex mutex_;
    SDL_AudioDeviceID deviceId_ = 0;
    int sampleRate_ = 0;
    int channels_ = 0;
    audio::AudioRenderCallback callback_;
};

} // namespace ui

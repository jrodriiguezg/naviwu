#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>

namespace audio {

// Callback que rellena dstSamples con hasta frameCount * channels muestras PCM int16 (endian nativo).
// Devuelve el número de frames escritos.
using AudioRenderCallback = std::function<size_t(int16_t* dstSamples, size_t frameCount)>;

// Interfaz abstracta de salida de audio (independiente de SDL2 para reutilizar el núcleo en Fase 2/WUPS).
class IAudioOutput {
public:
    virtual ~IAudioOutput() = default;

    virtual bool open(int sampleRate, int channels, AudioRenderCallback callback) = 0;
    virtual void close() = 0;
    virtual void setPaused(bool paused) = 0;
    virtual bool isOpen() const = 0;
    virtual int sampleRate() const = 0;
    virtual int channels() const = 0;
};

} // namespace audio

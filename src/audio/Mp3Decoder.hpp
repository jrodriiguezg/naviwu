#pragma once

#include <mpg123.h>
#include <cstddef>
#include <cstdint>
#include <string>

namespace audio {

enum class DecodeStatus {
    Ok,
    NewFormat,
    NeedMore,
    Done,
    Error
};

// Decodificador MP3 en modo streaming (mpg123_open_feed / mpg123_feed / mpg123_read).
// Produce PCM 16-bit signed estéreo en endianness nativo del host (big-endian en Wii U).
// Independiente de SDL2.
class Mp3Decoder {
public:
    Mp3Decoder();
    ~Mp3Decoder();

    Mp3Decoder(const Mp3Decoder&) = delete;
    Mp3Decoder& operator=(const Mp3Decoder&) = delete;

    bool init(std::string& outError);
    void close();

    bool feed(const uint8_t* data, size_t size, std::string& outError);
    DecodeStatus decode(int16_t* outPcm, size_t maxSamples, size_t& outSamples, std::string& outError);

    int sampleRate() const { return sampleRate_; }
    int channels() const { return channels_; }
    bool hasFormat() const { return hasFormat_; }

private:
    mpg123_handle* handle_ = nullptr;
    int sampleRate_ = 0;
    int channels_ = 0;
    bool hasFormat_ = false;
};

} // namespace audio

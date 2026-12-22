#include "audio/Mp3Decoder.hpp"

#include <mutex>

namespace audio {

namespace {
std::once_flag gMpg123InitFlag;
int gMpg123InitErr = MPG123_OK;
} // namespace

Mp3Decoder::Mp3Decoder() = default;

Mp3Decoder::~Mp3Decoder() {
    close();
}

bool Mp3Decoder::init(std::string& outError) {
    close();

    std::call_once(gMpg123InitFlag, []() {
        gMpg123InitErr = mpg123_init();
    });
    if (gMpg123InitErr != MPG123_OK) {
        outError = "No se pudo inicializar libmpg123.";
        return false;
    }

    int err = MPG123_OK;
    handle_ = mpg123_new(nullptr, &err);
    if (!handle_) {
        outError = std::string("Error creando decodificador MP3: ") + mpg123_plain_strerror(err);
        return false;
    }

    // Forzar estéreo y silenciar salidas por stderr en consola.
    mpg123_param(handle_, MPG123_ADD_FLAGS, MPG123_FORCE_STEREO | MPG123_QUIET, 0.0);

    // Restringir a 16-bit signed estéreo en frecuencias estándar (sin resampler interno de mpg123).
    mpg123_format_none(handle_);
    static constexpr long kRates[] = {48000, 44100, 32000, 24000, 22050, 16000};
    for (long rate : kRates) {
        mpg123_format(handle_, rate, MPG123_STEREO, MPG123_ENC_SIGNED_16);
    }

    err = mpg123_open_feed(handle_);
    if (err != MPG123_OK) {
        outError = std::string("Error abriendo mpg123_open_feed: ") + mpg123_strerror(handle_);
        close();
        return false;
    }

    sampleRate_ = 0;
    channels_ = 0;
    hasFormat_ = false;
    return true;
}

void Mp3Decoder::close() {
    if (handle_) {
        mpg123_close(handle_);
        mpg123_delete(handle_);
        handle_ = nullptr;
    }
    sampleRate_ = 0;
    channels_ = 0;
    hasFormat_ = false;
}

bool Mp3Decoder::feed(const uint8_t* data, size_t size, std::string& outError) {
    if (!handle_) {
        outError = "Decodificador MP3 no inicializado.";
        return false;
    }
    const int err = mpg123_feed(handle_, data, size);
    if (err != MPG123_OK) {
        outError = std::string("Error alimentando datos MP3: ") + mpg123_strerror(handle_);
        return false;
    }
    return true;
}

DecodeStatus Mp3Decoder::decode(int16_t* outPcm, size_t maxSamples, size_t& outSamples,
                                std::string& outError) {
    outSamples = 0;
    if (!handle_) {
        outError = "Decodificador MP3 no inicializado.";
        return DecodeStatus::Error;
    }

    size_t doneBytes = 0;
    const int err = mpg123_read(handle_,
                                reinterpret_cast<unsigned char*>(outPcm),
                                maxSamples * sizeof(int16_t),
                                &doneBytes);
    outSamples = doneBytes / sizeof(int16_t);

    if (err == MPG123_NEW_FORMAT) {
        long rate = 0;
        int channels = 0;
        int encoding = 0;
        if (mpg123_getformat(handle_, &rate, &channels, &encoding) != MPG123_OK) {
            outError = "No se pudo leer el formato de audio del stream MP3.";
            return DecodeStatus::Error;
        }
        sampleRate_ = static_cast<int>(rate);
        channels_ = channels;
        hasFormat_ = true;
        return DecodeStatus::NewFormat;
    }

    if (err == MPG123_OK) {
        return DecodeStatus::Ok;
    }
    if (err == MPG123_NEED_MORE) {
        return DecodeStatus::NeedMore;
    }
    if (err == MPG123_DONE) {
        return DecodeStatus::Done;
    }

    outError = std::string("Error decodificando MP3: ") + mpg123_strerror(handle_);
    return DecodeStatus::Error;
}

} // namespace audio

#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace audio {

// Ring buffer lock-free SPSC (1 hilo productor HTTP/decodificación, 1 hilo consumidor de audio).
// Sin mutex en el callback de audio para evitar bloqueos y chasquidos.
class PcmRingBuffer {
public:
    // Capacidad en muestras int16 (se añade 1 slot centinela internamente).
    explicit PcmRingBuffer(size_t capacitySamples)
        : buffer_(capacitySamples + 1), capacity_(capacitySamples + 1) {}

    // Solo debe llamarse cuando productor y consumidor están detenidos.
    void clear() {
        head_.store(0, std::memory_order_relaxed);
        tail_.store(0, std::memory_order_relaxed);
    }

    size_t capacity() const {
        return capacity_ - 1;
    }

    size_t availableRead() const {
        const size_t head = head_.load(std::memory_order_acquire);
        const size_t tail = tail_.load(std::memory_order_relaxed);
        return (head >= tail) ? (head - tail) : (capacity_ - tail + head);
    }

    size_t availableWrite() const {
        const size_t head = head_.load(std::memory_order_relaxed);
        const size_t tail = tail_.load(std::memory_order_acquire);
        if (tail > head) {
            return tail - head - 1;
        }
        return (capacity_ - head) + tail - 1;
    }

    // Escribe hasta count muestras; devuelve cuántas se escribieron.
    size_t write(const int16_t* src, size_t count) {
        const size_t freeSpace = availableWrite();
        const size_t toWrite = std::min(count, freeSpace);
        if (toWrite == 0) {
            return 0;
        }

        const size_t head = head_.load(std::memory_order_relaxed);
        const size_t firstPart = std::min(toWrite, capacity_ - head);
        std::memcpy(buffer_.data() + head, src, firstPart * sizeof(int16_t));

        const size_t secondPart = toWrite - firstPart;
        if (secondPart > 0) {
            std::memcpy(buffer_.data(), src + firstPart, secondPart * sizeof(int16_t));
        }

        const size_t nextHead = (head + toWrite) % capacity_;
        head_.store(nextHead, std::memory_order_release);
        return toWrite;
    }

    // Lee hasta count muestras; devuelve cuántas se leyeron.
    size_t read(int16_t* dst, size_t count) {
        const size_t avail = availableRead();
        const size_t toRead = std::min(count, avail);
        if (toRead == 0) {
            return 0;
        }

        const size_t tail = tail_.load(std::memory_order_relaxed);
        const size_t firstPart = std::min(toRead, capacity_ - tail);
        std::memcpy(dst, buffer_.data() + tail, firstPart * sizeof(int16_t));

        const size_t secondPart = toRead - firstPart;
        if (secondPart > 0) {
            std::memcpy(dst + firstPart, buffer_.data(), secondPart * sizeof(int16_t));
        }

        const size_t nextTail = (tail + toRead) % capacity_;
        tail_.store(nextTail, std::memory_order_release);
        return toRead;
    }

private:
    std::vector<int16_t> buffer_;
    const size_t capacity_;
    std::atomic<size_t> head_{0};
    std::atomic<size_t> tail_{0};
};

} // namespace audio

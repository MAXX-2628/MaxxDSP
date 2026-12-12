#pragma once

#include <cstdint>
#include <vector>
#include <atomic>
#include <algorithm>
#include <bit>

#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4324) // structure was padded due to alignment specifier
#endif

namespace maxxdsp::audio {

template <typename T>
class SpscRingBuffer {
public:
    explicit SpscRingBuffer(size_t capacity) {
        // Enforce power-of-two capacity for fast bitwise masking
        m_capacity = std::bit_ceil(std::max<size_t>(capacity, 16));
        m_mask = m_capacity - 1;
        m_buffer.resize(m_capacity);
        m_writeIndex.store(0, std::memory_order_relaxed);
        m_readIndex.store(0, std::memory_order_relaxed);
    }

    [[nodiscard]] size_t capacity() const noexcept { return m_capacity; }

    [[nodiscard]] size_t availableToRead() const noexcept {
        const size_t w = m_writeIndex.load(std::memory_order_acquire);
        const size_t r = m_readIndex.load(std::memory_order_relaxed);
        return w - r;
    }

    [[nodiscard]] size_t availableToWrite() const noexcept {
        const size_t r = m_readIndex.load(std::memory_order_acquire);
        const size_t w = m_writeIndex.load(std::memory_order_relaxed);
        return m_capacity - (w - r);
    }

    // Single-producer write
    size_t write(const T* data, size_t count) noexcept {
        const size_t writeable = std::min(count, availableToWrite());
        if (writeable == 0) return 0;

        const size_t w = m_writeIndex.load(std::memory_order_relaxed);
        const size_t idx = w & m_mask;
        const size_t firstPart = std::min(writeable, m_capacity - idx);
        const size_t secondPart = writeable - firstPart;

        std::copy_n(data, firstPart, m_buffer.data() + idx);
        if (secondPart > 0) {
            std::copy_n(data + firstPart, secondPart, m_buffer.data());
        }

        m_writeIndex.store(w + writeable, std::memory_order_release);
        return writeable;
    }

    // Single-consumer read (copies and advances read pointer)
    size_t read(T* outData, size_t count) noexcept {
        const size_t readable = std::min(count, availableToRead());
        if (readable == 0) return 0;

        const size_t r = m_readIndex.load(std::memory_order_relaxed);
        const size_t idx = r & m_mask;
        const size_t firstPart = std::min(readable, m_capacity - idx);
        const size_t secondPart = readable - firstPart;

        std::copy_n(m_buffer.data() + idx, firstPart, outData);
        if (secondPart > 0) {
            std::copy_n(m_buffer.data(), secondPart, outData + firstPart);
        }

        m_readIndex.store(r + readable, std::memory_order_release);
        return readable;
    }

    // Single-consumer peek (copies data WITHOUT advancing read pointer)
    size_t peek(T* outData, size_t count) const noexcept {
        const size_t readable = std::min(count, availableToRead());
        if (readable == 0) return 0;

        const size_t r = m_readIndex.load(std::memory_order_relaxed);
        const size_t idx = r & m_mask;
        const size_t firstPart = std::min(readable, m_capacity - idx);
        const size_t secondPart = readable - firstPart;

        std::copy_n(m_buffer.data() + idx, firstPart, outData);
        if (secondPart > 0) {
            std::copy_n(m_buffer.data(), secondPart, outData + firstPart);
        }

        return readable;
    }

    // Single-consumer discard (advances read pointer without copying)
    size_t discard(size_t count) noexcept {
        const size_t discardable = std::min(count, availableToRead());
        if (discardable == 0) return 0;

        const size_t r = m_readIndex.load(std::memory_order_relaxed);
        m_readIndex.store(r + discardable, std::memory_order_release);
        return discardable;
    }

    void reset() noexcept {
        m_writeIndex.store(0, std::memory_order_relaxed);
        m_readIndex.store(0, std::memory_order_relaxed);
    }

private:
    size_t m_capacity;
    size_t m_mask;
    std::vector<T> m_buffer;
    alignas(64) std::atomic<size_t> m_writeIndex{0};
    alignas(64) std::atomic<size_t> m_readIndex{0};
};

} // namespace maxxdsp::audio

#if defined(_MSC_VER)
#pragma warning(pop)
#endif


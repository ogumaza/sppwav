// SPDX-License-Identifier: MIT

// The inputs that the tests build in code: xorshift bytes, and a test signal for the encoder. Both use integers only.
// Every platform then builds the same input.

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace sppwav::testing
{

// The xorshift32 generator (shifts 13, 17 and 5).
class XorShift
{
public:
    explicit XorShift(uint32_t seed) : x_(seed)
    {
    }

    uint32_t Next()
    {
        x_ ^= x_ << 13;
        x_ ^= x_ >> 17;
        x_ ^= x_ << 5;

        return x_;
    }

    // The low byte of the next state.
    uint8_t Byte()
    {
        return static_cast<uint8_t>(Next());
    }

    // The next state as a value from -`amplitude` to `amplitude` - 1.
    int32_t Noise(int32_t amplitude)
    {
        return static_cast<int32_t>(Next() % static_cast<uint32_t>(2 * amplitude)) - amplitude;
    }

private:
    uint32_t x_;
};

// The parts of the encoder's test signal, in samples at 32 kHz.
inline constexpr std::size_t kVoiceEnd = 9600;    // a voice: a sawtooth that falls from 400 to 160 Hz, and noise
inline constexpr std::size_t kSilenceEnd = 12800; // silence
inline constexpr std::size_t kNoiseEnd = 16000;   // loud noise, more than a frame's bits can code
inline constexpr std::size_t kSignalEnd = 16100;  // a square wave of 1 kHz that ends inside a frame

inline std::vector<int16_t> TestSignal()
{
    XorShift random(0x2545f491);
    std::vector<int16_t> samples(kSignalEnd);
    int32_t phase = 0;
    for (std::size_t t = 0; t < kVoiceEnd; ++t)
    {
        const auto period = static_cast<int32_t>(80 + t / 80);
        const auto level = static_cast<int32_t>(std::min<std::size_t>(t * 4, 12000));
        phase = (phase + 1) % period;
        samples[t] = static_cast<int16_t>(level * (2 * phase - period) / period + random.Noise(level / 10 + 1));
    }

    for (std::size_t t = kSilenceEnd; t < kNoiseEnd; ++t)
    {
        samples[t] = static_cast<int16_t>(random.Noise(30000));
    }

    for (std::size_t t = kNoiseEnd; t < kSignalEnd; ++t)
    {
        samples[t] = static_cast<int16_t>(t % 32 < 16 ? 8000 : -8000);
    }

    return samples;
}

} // namespace sppwav::testing

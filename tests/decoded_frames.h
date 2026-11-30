// SPDX-License-Identifier: MIT

// The decode of a run of frames with the coefficients of each frame, and the hash of 16-bit values that the tests
// compare.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "xsflib/sha256.h"
#include "xsflib/testing/samples_sha256.h"

#include "sppwav/g7221/decoder.h"

namespace sppwav::testing
{

// The coefficients and the samples of frames, 640 of each for a frame, the numbers of the frames with an error, and the
// samples that the overlap of the last frame leaves after it (Decoder::Flush).
struct DecodedFrames
{
    std::vector<int16_t> coefficients;
    std::vector<int16_t> samples;
    std::vector<std::size_t> errors;
    std::array<int16_t, g7221::kFrameSamples> tail = {};
};

// Decodes the whole frames of `frames`, each of `frame_bytes` bytes, in turn with one new decoder.
inline DecodedFrames DecodeFrames(std::span<const uint8_t> frames, std::size_t frame_bytes,
                                  const g7221::Arithmetic& arithmetic)
{
    g7221::Decoder decoder(frame_bytes, arithmetic);
    DecodedFrames decoded;
    for (std::size_t at = 0; at + frame_bytes <= frames.size(); at += frame_bytes)
    {
        const std::array<int16_t, g7221::kFrameSamples> samples = decoder.DecodeFrame(frames.subspan(at, frame_bytes));
        decoded.coefficients.insert(decoded.coefficients.end(), decoder.Coefficients().begin(),
                                    decoder.Coefficients().end());
        decoded.samples.insert(decoded.samples.end(), samples.begin(), samples.end());
        if (decoder.HadFrameError())
        {
            decoded.errors.push_back(at / frame_bytes);
        }
    }

    decoded.tail = decoder.Flush();

    return decoded;
}

// The SHA-256 of `values` as 16-bit little-endian bytes: 64 lowercase hex digits.
inline std::string Sha256Hex(std::span<const int16_t> values)
{
    return xsflib::Sha256::Hex(xsflib::Sha256::Of(xsflib::testing::SampleBytes(values)));
}

} // namespace sppwav::testing

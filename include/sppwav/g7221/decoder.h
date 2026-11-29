// SPDX-License-Identifier: MIT

// The decoder of ITU-T G.722.1 Annex C, the 14 kHz mode: 32 kHz samples, 640 a frame, 28 regions of 20 coefficients.
// Its samples are those of the decoder in the code of New Love Plus+ (CTR-P-BLPJ), bit for bit. That decoder differs
// from the Recommendation's text in two ways. It reads 5 categorization control bits. C.2 g of Annex C names four. It
// also reads frames of any multiple of 16 bits. C.2 g names 480, 640 and 960 bits. The game's frames have 368 bits
// (18,400 bit/s).
//
// The steps follow clause 4 and Annex C: the envelope (4.1), the categorizations (4.2 and clause 6), the coefficients
// (4.3 to 4.5) and the inverse transform (4.7, transform.h). The arithmetic is that of the game's routines, at the
// addresses in code.bin loaded at 0x100000 that each step names.
//
// Two reads of a damaged frame differ from the game. The game reads the memory around its data there, and this decoder
// reads zeros. The envelope and the categorization bits are read with no test of the frame's end, and the bits past it
// are 0. A region whose rms_index is under -24, the first entry of the table of levels, has a level of 0. The text's
// range of rms_index ends at -15 in these terms (clause 3.2). The encoder (encoder.h) makes neither kind of frame.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "sppwav/g7221/mode.h"
#include "sppwav/g7221/transform.h"

namespace sppwav::g7221
{

// The random numbers of the noise fill: four 16-bit values (0x75e5ac). A new decoder starts them at 1 (0x142658).
struct NoiseRandom
{
    std::array<uint16_t, 4> values = {1, 1, 1, 1};

    // The next value: the first plus the fourth, plus 1 when bit 15 of the sum is set, kept to 16 bits. The values move
    // up one place, and the new one becomes the first.
    uint16_t Next();
};

// A decoder of frames of a fixed size. The random numbers and the overlap of the inverse transform persist from one
// frame to the next.
class Decoder
{
public:
    // The game's frames come from a bit rate in steps of 800 bit/s. Each step adds 16 bits to a frame. `frame_bytes`
    // has to be even, from kMinFrameBytes to kMaxFrameBytes. Throws std::invalid_argument for another size.
    explicit Decoder(std::size_t frame_bytes);

    std::size_t FrameBytes() const
    {
        return frame_bytes_;
    }

    // Decodes a frame of FrameBytes() bytes, 16-bit little-endian words, to 640 samples.
    std::array<int16_t, kFrameSamples> DecodeFrame(std::span<const uint8_t> frame);

    // The 640 samples that the overlap of the last frame produces with no frame after it: the inverse transform of
    // coefficients of 0. The game's mixer produces them when it runs once more after a clip's last frame (0x1420dc).
    std::array<int16_t, kFrameSamples> Flush();

    // The coefficients of the last frame: those that DecodeFrame decoded, or zeros after Flush.
    const std::array<int16_t, kFrameSamples>& Coefficients() const
    {
        return coefficients_;
    }

private:
    std::size_t frame_bytes_;
    NoiseRandom random_;
    InverseTransform transform_;
    std::array<int16_t, kFrameSamples> coefficients_ = {};
};

// Decodes `frames`, frames of `frame_bytes` bytes one after another, with a new decoder: 640 samples for each frame.
// Throws std::invalid_argument for a `frame_bytes` that Decoder refuses, and for `frames` that aren't a whole number of
// frames.
std::vector<int16_t> Decode(std::span<const uint8_t> frames, std::size_t frame_bytes);

} // namespace sppwav::g7221

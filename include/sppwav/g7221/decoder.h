// SPDX-License-Identifier: MIT

// The decoder of ITU-T G.722.1 Annex C, the 14 kHz mode: 32 kHz samples, 640 a frame, 28 regions of 20 coefficients.
// Its samples are those of the decoder in the code of a game, bit for bit: New Love Plus+ (CTR-P-BLPJ) or Love Plus+
// for the Nintendo DS (NTR-BOXJ), by the arithmetic (mode.h). The games' decoders differ from the Recommendation's text
// in two ways. They read 5 categorization control bits. C.2 g of Annex C names four. They also read frames of any
// multiple of 16 bits. C.2 g names 480, 640 and 960 bits. The frames of New Love Plus+ have 368 bits (18,400 bit/s),
// and those of Love Plus+ 320 bits (16,000 bit/s).
//
// The steps follow clause 4 and Annex C: the envelope (4.1), the categorizations (4.2 and clause 6), the coefficients
// (4.3 to 4.5) and the inverse transform (4.7, transform.h). The arithmetic is that of the game's routines, at the
// addresses that each step names: below 0x2000000 in the code.bin of New Love Plus+, loaded at 0x100000, and from there
// on in the ARM9 binary of Love Plus+, loaded at 0x2000000.
//
// Two reads of a damaged frame differ from the game. The game reads the memory around its data there, and this decoder
// reads zeros. The envelope and the categorization bits are read with no test of the frame's end, and the bits past it
// are 0. A region whose rms_index is under -24, the first entry of the table of levels, has a level of 0. The text's
// range of rms_index ends at -15 in these terms (clause 3.2). Love Plus+ plays no frame with a lower rms_index: such a
// frame has an error there. The encoder (encoder.h) makes neither kind of frame.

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

// The random numbers of the noise fill: four 16-bit values (0x75e5ac, 0x2001b24). A new decoder starts them at 1
// (0x142658, 0x20019e4).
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
    // The games' frames come from a bit rate in steps of 800 bit/s. Each step adds 16 bits to a frame. `frame_bytes`
    // has to be even, from kMinFrameBytes to kMaxFrameBytes. Throws std::invalid_argument for another size.
    // `arithmetic` has to outlive the decoder.
    Decoder(std::size_t frame_bytes, const Arithmetic& arithmetic);

    std::size_t FrameBytes() const
    {
        return frame_bytes_;
    }

    // Decodes a frame of FrameBytes() bytes, 16-bit little-endian words, to 640 samples. In an arithmetic that checks
    // frames, a frame with an error plays the coefficients of the last frame without one. The second such frame in a
    // row plays zeros, and so does each after it.
    std::array<int16_t, kFrameSamples> DecodeFrame(std::span<const uint8_t> frame);

    // The 640 samples that the overlap of the last frame produces with no frame after it: the inverse transform of
    // coefficients of 0. The mixer of New Love Plus+ produces them when it runs once more after a clip's last frame
    // (0x1420dc).
    std::array<int16_t, kFrameSamples> Flush();

    // The coefficients of the last frame: those that DecodeFrame played, or zeros after Flush.
    const std::array<int16_t, kFrameSamples>& Coefficients() const
    {
        return coefficients_;
    }

    // Whether the last frame that DecodeFrame decoded had an error. False after Flush, and always false in an
    // arithmetic that doesn't check frames.
    bool HadFrameError() const
    {
        return frame_error_;
    }

private:
    std::size_t frame_bytes_;
    const Arithmetic* arithmetic_;
    NoiseRandom random_;
    InverseTransform transform_;
    std::array<int16_t, kFrameSamples> coefficients_ = {};
    std::array<int16_t, kFrameSamples> last_good_ = {}; // what the next frame with an error plays
    int last_good_scale_ = 0;
    bool frame_error_ = false;
};

// Decodes `frames`, frames of `frame_bytes` bytes one after another, with a new decoder: 640 samples for each frame.
// Throws std::invalid_argument for a `frame_bytes` that Decoder refuses, and for `frames` that aren't a whole number of
// frames.
std::vector<int16_t> Decode(std::span<const uint8_t> frames, std::size_t frame_bytes, const Arithmetic& arithmetic);

} // namespace sppwav::g7221

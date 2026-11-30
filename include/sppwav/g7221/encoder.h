// SPDX-License-Identifier: MIT

// The encoder of ITU-T G.722.1 Annex C, the 14 kHz mode of New Love Plus+ (CTR-P-BLPJ) and of Love Plus+ for the
// Nintendo DS (NTR-BOXJ): 32 kHz samples, 640 a frame, 28 regions and the 5 categorization bits that the games'
// decoders read. The arithmetic (mode.h) is that of the decoder that plays the frames. The encoder follows clause 3 of
// the Recommendation: the MLT (3.1, transform.h), the envelope (3.2 and 3.3), the categorizations (3.4), the
// quantization and coding of the coefficients (3.5), the choice of a categorization (3.6) and the bit stream (3.7
// and 3.8).
//
// The codes are the paths to the leaves of the games' decoding trees. A few vector indices have no leaf in the trees.
// The encoder codes the nearest vector that has one.
//
// Where the game checks frames, every frame passes the check. Each rms_index is in the text's range, the bits that no
// code uses are ones, and a frame whose bits run out has the last categorization.

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "sppwav/g7221/mode.h"
#include "sppwav/g7221/transform.h"

namespace sppwav::g7221
{

// Codes the coefficients of one frame, in the scale of ForwardTransform, into `frame`: 16-bit little-endian words, each
// written from its top bit. The size of `frame` sets the bits of the frame: an even number of bytes, from
// kMinFrameBytes to kMaxFrameBytes. Throws std::invalid_argument for another size. The bits that no code uses are ones
// (3.6). A NaN coefficient counts as 0. Where the envelope and the categorization bits take more than the frame, the
// encoder raises the quietest regions until they fit: the games' decoders read those bits past the end of a frame.
// Where the offset search is unsigned, 32 bits are left after them too.
void EncodeFrame(std::span<const double, kFrameSamples> coefficients, const Arithmetic& arithmetic,
                 std::span<uint8_t> frame);

// Codes `samples` into frames of `frame_bytes` bytes, with sample t at sample t of the decode. Frame k is the MLT of
// the samples of blocks k and k + 1, 640 samples a block. Zeros pad the samples to a whole block. A block of zeros
// follows the last. N blocks of samples, the last one whole or not, make N frames. Throws std::invalid_argument if
// `frame_bytes` is odd, under kMinFrameBytes or over kMaxFrameBytes.
std::vector<uint8_t> Encode(std::span<const int16_t> samples, std::size_t frame_bytes, const Arithmetic& arithmetic);

} // namespace sppwav::g7221

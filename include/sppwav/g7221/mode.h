// SPDX-License-Identifier: MIT

// The constants of the mode of ITU-T G.722.1 Annex C that New Love Plus+ (CTR-P-BLPJ) uses: the 14 kHz mode, with the 5
// categorization bits that the game's decoder reads (0x75e6a0). The encoder and the decoder share them.

#pragma once

#include <cstddef>
#include <cstdint>

namespace sppwav::g7221
{

// The sample rate of the 14 kHz mode, and the samples of a frame of 20 ms. A frame has as many coefficients.
inline constexpr uint32_t kSampleRate = 32000;
inline constexpr int kFrameSamples = 640;

// The regions of the 14 kHz mode, and the coefficients in each. The coefficients from 560 on are always 0.
inline constexpr int kRegions = 28;
inline constexpr int kRegionSize = 20;

// The categorization bits that the game reads, and the categorizations that they select from.
inline constexpr int kCategorizationBits = 5;
inline constexpr int kCategorizations = 32;

// The bits of rms_index(0) at the start of a frame. The game subtracts kRegionZeroBias from their value (0x75e0c0).
inline constexpr int kRegionZeroBits = 5;
inline constexpr int kRegionZeroBias = 7;

// The smallest and the largest frame that the encoder and the decoder accept. 10 bytes have room for a level envelope
// (68 bits) and the categorization bits. A smaller frame ends before them, and the game's decoder reads them with no
// test of the frame's end. With frames of at most 1 MiB, the counts of bits stay within an int.
inline constexpr std::size_t kMinFrameBytes = 10;
inline constexpr std::size_t kMaxFrameBytes = std::size_t{1} << 20;

} // namespace sppwav::g7221

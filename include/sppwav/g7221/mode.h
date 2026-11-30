// SPDX-License-Identifier: MIT

// The constants of the mode of ITU-T G.722.1 Annex C that New Love Plus+ (CTR-P-BLPJ) and Love Plus+ for the Nintendo
// DS (NTR-BOXJ) use: the 14 kHz mode, with the 5 categorization bits that the games' decoders read (0x75e6a0 in the
// code.bin of New Love Plus+, 0x2001180 in the ARM9 binary of Love Plus+). The encoder and the decoder share them. The
// games read the same bits, and compute the samples in different arithmetic: Arithmetic describes it.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace sppwav::g7221
{

// The codec's sample rate in the 14 kHz mode, and the samples of a frame of 20 ms. A frame has as many coefficients.
inline constexpr uint32_t kSampleRate = 32000;
inline constexpr int kFrameSamples = 640;

// The regions of the 14 kHz mode, and the coefficients in each. The coefficients from 560 on are always 0.
inline constexpr int kRegions = 28;
inline constexpr int kRegionSize = 20;

// The categorization bits that the games read, and the categorizations that they select from.
inline constexpr int kCategorizationBits = 5;
inline constexpr int kCategorizations = 32;

// The bits of rms_index(0) at the start of a frame. The games subtract kRegionZeroBias from their value (0x75e0c0).
inline constexpr int kRegionZeroBits = 5;
inline constexpr int kRegionZeroBias = 7;

// The smallest and the largest frame that the encoder and the decoder accept. 10 bytes have room for a level envelope
// (68 bits) and the categorization bits. A smaller frame ends before them, and the games' decoders read them with no
// test of the frame's end. With frames of at most 1 MiB, the counts of bits stay within an int.
inline constexpr std::size_t kMinFrameBytes = 10;
inline constexpr std::size_t kMaxFrameBytes = std::size_t{1} << 20;

// The rotations of the DCT-IV's stages, one table for each stage: pairs of cos and msin.
using CosMsinTables = std::array<std::span<const std::array<int16_t, 2>>, 6>;

// The arithmetic of a game's decoder: the tables of its inverse transform, and each step that the games compute in
// another way. The encoder uses the arithmetic of the decoder that plays its frames.
struct Arithmetic
{
    // The tables of the inverse transform (src/g7221/tables.h).
    const std::array<std::array<int16_t, 10>, 10>* dct_core;
    const CosMsinTables* cos_msin;
    const std::array<int16_t, kFrameSamples>* window;

    // The scale of the forward transform that makes the game's inverse transform return the samples, and the phase of
    // its window: w(n) is sin(pi / 2560 * (2n + phase)) for n from 0 to 639, and w(1279 - n) is the same.
    double forward_scale;
    int forward_window_phase;

    // The 10-point core of the DCT-IV rounds its 32-bit sum after a shift by 14, not before the shift by 15. The two
    // differ only where the sum is within 0x4000 of the largest 32-bit value: the half added before the shift wraps.
    bool core_rounds_after_shift;

    // A frame has a block scale s, from -1 to 9: its levels are those of rms_index + 2s, and the samples of the DCT-IV
    // are shifted right by s before the window. A game without it has an s of 0 in every frame.
    bool has_block_scale;

    // What is added to a coefficient before its shift by 12, and to the amplitude of the noise fill before its shift by
    // 15.
    int32_t coefficient_rounding;
    int32_t noise_rounding;

    // The search of clause 6 for the offset compares the expected bits as unsigned numbers. With fewer than 32 bits
    // left, no sum passes.
    bool offset_search_is_unsigned;

    // A balance whose region is already in category 7 is skipped and doesn't count. Otherwise the region gets category
    // 8, and its coefficients are 0.
    bool skips_full_categories;

    // A frame with an error plays the last frame without one again, once, and zeros after that (DecodeFrame).
    bool checks_frames;
};

// The arithmetic of New Love Plus+ and of Love Plus+ for the Nintendo DS.
extern const Arithmetic kNewLovePlusPlus;
extern const Arithmetic kLovePlusPlusDs;

} // namespace sppwav::g7221

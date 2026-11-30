// SPDX-License-Identifier: MIT

// The tables of the decoders of New Love Plus+ (CTR-P-BLPJ) and of Love Plus+ for the Nintendo DS (NTR-BOXJ).
// tables.cpp cites the address of each one. The two games have the same tables but for those of the inverse transform:
// the kDs tables are those of Love Plus+. The tables relate to the text of ITU-T G.722.1 (05/2005), Annex C included,
// in these ways:
//
// - kExpectedBits, kVectorDimension, kMaxIndex, kVectorsPerRegion and kNoiseFill match Tables 1 to 4.
// - kMaxIndexPlusOneInverse follows from Table 2.
// - kStandardDeviation has the steps of sqrt(2) of clause 3.2: entry i is 2^((i - 24) / 2), rounded, for i from 0 to
//   53. The text states twice that for each index. The scale of the transform absorbs the factor.
// - kEnvelopeTree has the 24 differences from -12 to +11 of clause 3.3 as leaves, and its rows from 13 on repeat row 13
//   (C.2 f).
// - kCentroid has kmax + 1 values in each row (C.2 f). The text doesn't list the values.
// - kWindow is the sine window of C.2 c times 18317, within 1. kDsWindow is the sine at n, not at n + 0.5, times 18095,
//   within 3.1.
// - The text doesn't list the codes of the trees, kDctCore, kCosMsin, their kDs forms or kDctRoundingBits.

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "sppwav/g7221/mode.h"

namespace sppwav::g7221
{

// The bits that the coefficients of a region of each category use on average (Table 1).
extern const std::array<int32_t, 8> kExpectedBits;

// The coefficients in each vector of a category (Table 3, vd).
extern const std::array<int32_t, 8> kVectorDimension;

// The largest quantization index of a category (Table 2, kmax).
extern const std::array<int32_t, 8> kMaxIndex;

// 32768 / (kmax + 1), rounded down, plus 1: 1 / (kmax + 1) in Q15, a little high. The decoder splits a vector index
// with it.
extern const std::array<int32_t, 8> kMaxIndexPlusOneInverse;

// The vectors in a region of each category (Table 3, vpr).
extern const std::array<int32_t, 8> kVectorsPerRegion;

// The noise-fill constants of categories 5, 6 and 7 in Q15 (Table 4).
extern const std::array<int32_t, 3> kNoiseFill;

// The level of a region, indexed by its rms_index + 24, for an rms_index from -24 to 29.
extern const std::array<int32_t, 54> kStandardDeviation;

// The reconstruction values of the quantization indices of categories 0 to 6, in Q12.
extern const std::array<std::array<int32_t, 16>, 7> kCentroid;

// The decoding trees of the envelope's differences, a row for each region. A node's two entries are the next node for a
// bit of 0 and of 1. An entry of 0 or less is a leaf: the difference is its negative less 12. Row 0 is unused, and the
// regions from 13 on use row 13.
extern const std::array<std::array<std::array<int32_t, 2>, 23>, 14> kEnvelopeTree;

// The decoding tree of the envelope's difference of `region`, a region from 1 on.
inline std::span<const std::array<int32_t, 2>> EnvelopeTreeOf(int region)
{
    return kEnvelopeTree[static_cast<std::size_t>(std::min(region, 13))];
}

// The decoding trees of the vector indices of categories 0 to 6, in the form of kEnvelopeTree. A leaf's negative is the
// vector index.
extern const std::array<std::span<const std::array<int32_t, 2>>, 7> kVectorTree;

// The 10-point transform at the core of the DCT-IV, in Q15. Both matrices are symmetric.
extern const std::array<std::array<int16_t, 10>, 10> kDctCore;
extern const std::array<std::array<int16_t, 10>, 10> kDsDctCore;

// The rotations of the DCT-IV's stages, for blocks of 20, 40, 80, 160, 320 and 640 points: a pair of cos and msin for
// each point of a block's first half, in Q14.
extern const CosMsinTables kCosMsin;
extern const CosMsinTables kDsCosMsin;

// The rounding bits of the DCT-IV's first stage, two for each pair of coefficients, from the top bit of each word.
extern const std::array<uint32_t, 20> kDctRoundingBits;

// The window w(n) of the inverse transform for n from 0 to 639.
extern const std::array<int16_t, 640> kWindow;
extern const std::array<int16_t, 640> kDsWindow;

} // namespace sppwav::g7221

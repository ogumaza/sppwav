// SPDX-License-Identifier: MIT

// The steps that the encoder and the decoder share: the check of a frame's size, the block scale of an envelope, the
// level of a region, the categorization procedure of clause 6, the split of a vector index and the value that the
// decoder computes for a quantization index. The encoder has to compute them exactly as the decoder does. Otherwise the
// decoder reads the coefficients with the wrong categories or the wrong sign bits.
//
// The addresses are in the code.bin of New Love Plus+, loaded at 0x100000. Those from 0x2000000 are in the ARM9 binary
// of Love Plus+ for the Nintendo DS.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "sppwav/g7221/mode.h"

namespace sppwav::g7221
{

// A value for each region: an rms_index or a category.
using Categories = std::array<int, kRegions>;

// For each categorization after the first, the region whose category it raises, in order.
using Balances = std::array<int, kCategorizations - 1>;

// The range of rms_index in 3.2, in the decoder's terms: the text's index less kRegionZeroBias. The text states -8 to
// 31.
inline constexpr int kMinRmsIndex = -8 - kRegionZeroBias;
inline constexpr int kMaxRmsIndex = 31 - kRegionZeroBias;

// The most coefficients in a vector (Table 3).
inline constexpr int kMaxVectorDimension = 5;

// The quantization indices of the coefficients of a vector, in their order. A category with fewer coefficients in a
// vector leaves the rest 0.
using VectorIndices = std::array<int, kMaxVectorDimension>;

// Throws std::invalid_argument unless `frame_bytes` is even, from kMinFrameBytes to kMaxFrameBytes. The games' frames
// come from a bit rate in steps of 800 bit/s. Each step adds 16 bits to a frame.
void CheckFrameBytes(std::size_t frame_bytes);

// The block scale of a frame with the envelope `rms_index` (0x2001314), or 0 in an arithmetic without one. From 9 down
// to -1, the scale is the first where the levels of the frame, halved for each step down, sum to less than 8, and the
// largest index of the table of levels, less 2 for each step down, is at most 28. -1 is the end of the search.
int BlockScale(const Categories& rms_index, const Arithmetic& arithmetic);

// The level of a region of `rms_index` in a frame of block scale `block_scale`, from kStandardDeviation (0x75e254,
// 0x200139c). An index of the level over 29 counts as 29. An index under -24 gives 0, the value that the rule of the
// table rounds to. The games index their tables with no lower bound there and read the words before the table. The
// text's range of rms_index ends at -15 in these terms (clause 3.2). Only a damaged frame goes lower: its differences
// can take an rms_index down to -331. Love Plus+ has no upper bound either. The block scale keeps the index of every
// frame that it plays from -17 to 22.
int32_t RegionLevel(int rms_index, int block_scale);

// The categorization procedure of clause 6 (0x75c3dc and 0x75c500, 0x2000cc4), for 32 categorizations. Returns
// categorization 0, and writes the balances that lead to the others to `balances`. Two details follow the games, not
// the text: a search that finds no region keeps the region of the search before, and halving rounds down.
Categories Categorize(const Categories& rms_index, int available_bits, const Arithmetic& arithmetic,
                      Balances& balances);

// Categorization `selected`: `categories` (categorization 0) with the first `selected` balances applied (0x75e6d8,
// 0x20013e0). The arithmetic says what becomes of a balance whose region is already in category 7.
Categories SelectCategorization(Categories categories, const Balances& balances, int selected,
                                const Arithmetic& arithmetic);

// The quantization indices of vector index `index` of `category`, a category from 0 to 6 (0x766338). The games divide
// by kmax + 1 with a multiplication by kMaxIndexPlusOneInverse. For every index below (kmax + 1) to the power of the
// vector's dimension, the result is that of the division.
VectorIndices SplitVectorIndex(int index, int category);

// The count of the indices of `k` that aren't 0. The decoder reads as many sign bits after the vector's code.
int NonzeroCount(const VectorIndices& k);

// The value that the decoder gives a coefficient of quantization index `k` in a region of `category` and `level`,
// before its sign (0x75e378, 0x20015a0): the centroid times the level in Q12, rounded as the arithmetic says and
// saturated to 16 bits. Love Plus+ doesn't saturate, and no value of a frame that it plays reaches the limit. The value
// is never negative. Only a value over 0 uses one of the vector's sign bits.
int32_t Magnitude(int category, int k, int32_t level, const Arithmetic& arithmetic);

} // namespace sppwav::g7221

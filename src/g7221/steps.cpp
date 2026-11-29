// SPDX-License-Identifier: MIT

#include "g7221/steps.h"

#include <algorithm>
#include <stdexcept>
#include <string>

#include "g7221/tables.h"

namespace sppwav::g7221
{

namespace
{

// The range of rms_index that kStandardDeviation covers (0x75e254).
constexpr int kMinLevelIndex = -24;
constexpr int kMaxLevelIndex = 29;

// The threshold of 3.4.1 for 14 regions, scaled to the regions of the mode (0x75c3f0).
constexpr int kEstimateThreshold = 320 * (kRegions / 14);

int ExpectedBits(const Categories& categories)
{
    int sum = 0;
    for (int category : categories)
    {
        sum += kExpectedBits[static_cast<std::size_t>(category)];
    }

    return sum;
}

Categories CategoriesAt(const Categories& rms_index, int offset)
{
    Categories categories;
    for (int r = 0; r < kRegions; ++r)
    {
        categories[r] = std::clamp((offset - rms_index[r]) >> 1, 0, 7);
    }

    return categories;
}

} // namespace

void CheckFrameBytes(std::size_t frame_bytes)
{
    if (frame_bytes < kMinFrameBytes || frame_bytes % 2 != 0 || frame_bytes > kMaxFrameBytes)
    {
        throw std::invalid_argument("a G.722.1 frame has an even number of bytes, from " +
                                    std::to_string(kMinFrameBytes) + " to " + std::to_string(kMaxFrameBytes));
    }
}

int32_t RegionLevel(int rms_index)
{
    if (rms_index < kMinLevelIndex)
    {
        return 0;
    }

    return kStandardDeviation[static_cast<std::size_t>(std::min(rms_index, kMaxLevelIndex) - kMinLevelIndex)];
}

Categories Categorize(const Categories& rms_index, int available_bits, Balances& balances)
{
    if (available_bits > kEstimateThreshold)
    {
        available_bits = kEstimateThreshold + ((available_bits - kEstimateThreshold) * 5 >> 3);
    }

    // The offset: the largest whose expected bits reach the estimate less 32, by halving steps.
    int offset = -32;
    for (int delta = 32; delta > 0; delta >>= 1)
    {
        if (ExpectedBits(CategoriesAt(rms_index, offset + delta)) >= available_bits - 32)
        {
            offset += delta;
        }
    }

    // Each further categorization lowers a category of the largest one or raises one of the smallest one. `lowered` and
    // `raised` are the regions of the last search of each kind. A search that finds no region keeps its region.
    Categories max_categories = CategoriesAt(rms_index, offset);
    Categories min_categories = max_categories;
    int max_bits = ExpectedBits(max_categories);
    int min_bits = max_bits;
    std::array<int, 2 * kCategorizations> order = {};
    int max_pointer = kCategorizations;
    int min_pointer = kCategorizations;
    int lowered = 0;
    int raised = 0;
    for (int count = 1; count < kCategorizations; ++count)
    {
        if (max_bits + min_bits <= 2 * available_bits)
        {
            int best = 128;
            for (int r = 0; r < kRegions; ++r)
            {
                const int value = offset - rms_index[r] - 2 * max_categories[r];
                if (max_categories[r] > 0 && value < best)
                {
                    best = value;
                    lowered = r;
                }
            }

            order[--max_pointer] = lowered;
            max_bits -= kExpectedBits[static_cast<std::size_t>(max_categories[lowered])];
            max_categories[lowered] = std::max(max_categories[lowered] - 1, 0);
            max_bits += kExpectedBits[static_cast<std::size_t>(max_categories[lowered])];
        }
        else
        {
            int best = -128;
            for (int r = kRegions - 1; r >= 0; --r)
            {
                const int value = offset - rms_index[r] - 2 * min_categories[r];
                if (min_categories[r] < 7 && value > best)
                {
                    best = value;
                    raised = r;
                }
            }

            order[min_pointer++] = raised;
            min_bits -= kExpectedBits[static_cast<std::size_t>(min_categories[raised])];
            min_categories[raised] = std::min(min_categories[raised] + 1, 7);
            min_bits += kExpectedBits[static_cast<std::size_t>(min_categories[raised])];
        }
    }

    std::copy_n(order.begin() + max_pointer, balances.size(), balances.begin());

    return max_categories;
}

Categories SelectCategorization(Categories categories, const Balances& balances, int selected)
{
    for (std::size_t i = 0; selected > 0 && i < balances.size(); ++i)
    {
        int& category = categories[static_cast<std::size_t>(balances[i])];
        if (category < 7)
        {
            ++category;
            --selected;
        }
    }

    return categories;
}

VectorIndices SplitVectorIndex(int index, int category)
{
    const int dimension = kVectorDimension[static_cast<std::size_t>(category)];
    const int base = kMaxIndex[static_cast<std::size_t>(category)] + 1;
    const int inverse = kMaxIndexPlusOneInverse[static_cast<std::size_t>(category)];
    VectorIndices k = {};
    for (int j = dimension - 1; j >= 0; --j)
    {
        const int quotient = (index * inverse) >> 15;
        k[static_cast<std::size_t>(j)] = index - quotient * base;
        index = quotient;
    }

    return k;
}

int NonzeroCount(const VectorIndices& k)
{
    return static_cast<int>(std::count_if(k.begin(), k.end(), [](int value) { return value != 0; }));
}

int32_t Magnitude(int category, int k, int32_t level)
{
    const int32_t centroid = kCentroid[static_cast<std::size_t>(category)][static_cast<std::size_t>(k)];
    return std::min((centroid * level + 0x800) >> 12, 32767);
}

} // namespace sppwav::g7221

// SPDX-License-Identifier: MIT

#include "sppwav/g7221/decoder.h"

#include <stdexcept>
#include <string>
#include <vector>

#include "xsflib/bits.h"
#include "xsflib/bytes.h"

#include "g7221/steps.h"
#include "g7221/tables.h"

namespace sppwav::g7221
{

namespace
{

// The bits of a frame, from the top of each 16-bit word (the reader at 0x142454). A read past the end of the frame
// returns 0. The game would read the bytes after it. The decoder keeps a count of the bits left, lowers it by what each
// step reads, and tests it before it reads a vector: that count is BitsLeft().
using FrameBits = xsflib::MsbBitReader<uint16_t>;

// Walks the decoding tree `tree` from node 0, a bit a node, and returns the leaf's value (0 or less).
int WalkTree(FrameBits& bits, std::span<const std::array<int32_t, 2>> tree)
{
    int node = 0;
    do
    {
        node = tree[static_cast<std::size_t>(node)][bits.Bit()];
    } while (node > 0);

    return node;
}

// The envelope (0x75e0c0): rms_index of region 0 from 5 bits less 7, then the difference of each other region from its
// tree. Writes the level of each region to `levels`.
Categories DecodeEnvelope(FrameBits& bits, std::array<int32_t, kRegions>& levels)
{
    Categories rms_index;
    rms_index[0] = static_cast<int>(bits.Bits(kRegionZeroBits)) - kRegionZeroBias;
    for (int r = 1; r < kRegions; ++r)
    {
        const int leaf = WalkTree(bits, EnvelopeTreeOf(r));
        rms_index[r] = rms_index[r - 1] - leaf - 12;
    }

    for (int r = 0; r < kRegions; ++r)
    {
        levels[r] = RegionLevel(rms_index[r]);
    }

    return rms_index;
}

// Decodes the vectors of a region of category 0 to 6 into `out` (0x75e378). Returns false when the bits run out.
bool DecodeVectors(FrameBits& bits, int category, int32_t level, std::span<int16_t> out)
{
    const std::size_t c = static_cast<std::size_t>(category);
    const int dimension = kVectorDimension[c];
    std::size_t next = 0;
    for (int n = 0; n < kVectorsPerRegion[c]; ++n)
    {
        int node = 0;
        do
        {
            if (bits.BitsLeft() <= 0)
            {
                return false;
            }

            node = kVectorTree[c][static_cast<std::size_t>(node)][bits.Bit()];
        } while (node > 0);

        const VectorIndices k = SplitVectorIndex(-node, category);
        const int nonzero = NonzeroCount(k);
        if (bits.BitsLeft() < nonzero)
        {
            return false;
        }

        // The sign bits: one is read for each nonzero index, the first at the top. A 1 is positive. A coefficient of 0
        // uses no sign bit. The next coefficient uses that bit instead (0x75e4b4).
        const int signs = static_cast<int>(bits.Bits(nonzero));
        int mask = nonzero > 0 ? 1 << (nonzero - 1) : 0;
        for (int j = 0; j < dimension; ++j)
        {
            int32_t coefficient = Magnitude(category, k[static_cast<std::size_t>(j)], level);
            if (coefficient > 0)
            {
                if ((signs & mask) == 0)
                {
                    coefficient = -coefficient;
                }

                mask >>= 1;
            }

            out[next++] = static_cast<int16_t>(coefficient);
        }
    }

    return true;
}

// The noise fill of a region of category 5, 6 or 7 (0x75e50c). Category 7 fills every coefficient, the others only the
// zeros. Each half of the region uses a new random value. Each filled coefficient uses the next bit of that value, from
// the bottom, as its sign. The amplitude is the level times the constant of the category in Q15, rounded. The game
// saturates it to 16 bits. No level reaches that limit: the largest level and constant give 16383.
void FillNoise(int category, int32_t level, NoiseRandom& random, std::span<int16_t> out)
{
    const int32_t amplitude = (kNoiseFill[static_cast<std::size_t>(category - 5)] * level + 0x4000) >> 15;
    for (int half = 0; half < 2; ++half)
    {
        int signs = random.Next();
        for (int i = 0; i < kRegionSize / 2; ++i)
        {
            int16_t& coefficient = out[static_cast<std::size_t>(half * kRegionSize / 2 + i)];
            if (category == 7 || coefficient == 0)
            {
                coefficient = static_cast<int16_t>((signs & 1) != 0 ? amplitude : -amplitude);
                signs >>= 1;
            }
        }
    }
}

// Decodes the coefficients of one frame of `words`, 16-bit words whose bits are read from the top (0x75e69c). The frame
// has 16 bits for each word. The noise fill draws its signs from `random`.
std::array<int16_t, kFrameSamples> DecodeCoefficients(std::span<const uint16_t> words, NoiseRandom& random)
{
    FrameBits bits(words);
    std::array<int32_t, kRegions> levels;
    const Categories rms_index = DecodeEnvelope(bits, levels);

    // The categorization: the procedure, then the balances up to the transmitted one.
    const int selected = static_cast<int>(bits.Bits(kCategorizationBits));
    Balances balances;
    const Categories first = Categorize(rms_index, static_cast<int>(bits.BitsLeft()), balances);
    const Categories categories = SelectCategorization(first, balances, selected);

    // The coefficients, region by region (0x75e2b8). When the bits run out, the region and every later one become
    // category 7.
    std::array<int16_t, kFrameSamples> coefficients = {};
    bool out_of_bits = false;
    for (int r = 0; r < kRegions; ++r)
    {
        const std::span<int16_t> region(coefficients.data() + r * kRegionSize, kRegionSize);
        int category = out_of_bits ? 7 : categories[r];
        if (category < 7 && !DecodeVectors(bits, category, levels[r], region))
        {
            out_of_bits = true;
            category = 7;
        }

        if (category >= 5)
        {
            FillNoise(category, levels[r], random, region);
        }
    }

    return coefficients;
}

} // namespace

uint16_t NoiseRandom::Next()
{
    uint32_t sum = uint32_t{values[0]} + values[3];
    sum += (sum >> 15) & 1;
    values = {static_cast<uint16_t>(sum), values[0], values[1], values[2]};

    return values[0];
}

Decoder::Decoder(std::size_t frame_bytes) : frame_bytes_(frame_bytes)
{
    CheckFrameBytes(frame_bytes);
}

std::array<int16_t, kFrameSamples> Decoder::DecodeFrame(std::span<const uint8_t> frame)
{
    if (frame.size() != frame_bytes_)
    {
        throw std::invalid_argument("the frame has " + std::to_string(frame.size()) + " bytes, not " +
                                    std::to_string(frame_bytes_));
    }

    std::vector<uint16_t> words(frame_bytes_ / 2);
    for (std::size_t i = 0; i < words.size(); ++i)
    {
        words[i] = xsflib::LoadLe16(frame.data() + 2 * i);
    }

    coefficients_ = DecodeCoefficients(words, random_);

    return transform_.Run(coefficients_);
}

std::array<int16_t, kFrameSamples> Decoder::Flush()
{
    coefficients_ = {};

    return transform_.Run(coefficients_);
}

std::vector<int16_t> Decode(std::span<const uint8_t> frames, std::size_t frame_bytes)
{
    Decoder decoder(frame_bytes);
    if (frames.size() % frame_bytes != 0)
    {
        throw std::invalid_argument(std::to_string(frames.size()) + " bytes aren't a whole number of " +
                                    std::to_string(frame_bytes) + "-byte frames");
    }

    std::vector<int16_t> samples;
    samples.reserve(frames.size() / frame_bytes * kFrameSamples);
    for (std::size_t at = 0; at < frames.size(); at += frame_bytes)
    {
        const std::array<int16_t, kFrameSamples> frame = decoder.DecodeFrame(frames.subspan(at, frame_bytes));
        samples.insert(samples.end(), frame.begin(), frame.end());
    }

    return samples;
}

} // namespace sppwav::g7221

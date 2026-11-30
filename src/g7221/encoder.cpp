// SPDX-License-Identifier: MIT

#include "sppwav/g7221/encoder.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "xsflib/bytes.h"

#include "g7221/steps.h"
#include "g7221/tables.h"

namespace sppwav::g7221
{

namespace
{

// The smallest rms_index of region 0 in 3.2, in the decoder's terms. The text states 1.
constexpr int kMinRegionZeroIndex = 1 - kRegionZeroBias;

// The differences of rms_index that the envelope's trees code (3.3).
constexpr int kMinDifference = -12;
constexpr int kMaxDifference = 11;

// The categories that code their coefficients, and the step size and the dead zone of each (Table 2).
constexpr int kCodedCategories = 7;
constexpr std::array<double, kCodedCategories> kStepSize = {0.35355339059327373, 0.5, 0.70710678118654752, 1.0,
                                                            1.4142135623730951,  2.0, 2.8284271247461903};
constexpr std::array<double, kCodedCategories> kDeadZone = {0.3, 0.33, 0.36, 0.39, 0.42, 0.45, 0.5};

// The bits that a frame has to have left after the categorization bits where the search of clause 6 for the offset is
// unsigned: it compares with the bits left less 32 (0x20020b0).
constexpr int kSearchBits = 32;

// The most vectors in a region (Table 3).
constexpr int kMaxVectors = 10;

// A code: its bits, the first in the highest place, and its length. A length of 0 is no code.
struct Code
{
    uint32_t bits = 0;
    int length = 0;
};

// Records the code of each leaf below `node` of `tree`: the path from the root, a bit for each step. A leaf of value v
// gets the code at -v.
void CollectCodes(std::span<const std::array<int32_t, 2>> tree, int node, Code path, std::vector<Code>& codes)
{
    for (uint32_t bit = 0; bit < 2; ++bit)
    {
        const int next = tree[static_cast<std::size_t>(node)][bit];
        const Code code = {.bits = (path.bits << 1) | bit, .length = path.length + 1};
        if (next > 0)
        {
            CollectCodes(tree, next, code, codes);
        }
        else
        {
            codes.at(static_cast<std::size_t>(-next)) = code;
        }
    }
}

// The codes of a category's vector indices, and for each index the index that the encoder codes in its place: itself
// when it has a code, else the vector with a code whose centroids are nearest to its centroids, the shortest code with
// its sign bits among equals, and the lowest index among those.
struct VectorCodes
{
    std::vector<Code> codes;
    std::vector<int> coded_as;
};

VectorCodes MakeVectorCodes(int category)
{
    const std::size_t c = static_cast<std::size_t>(category);
    int count = 1;
    for (int j = 0; j < kVectorDimension[c]; ++j)
    {
        count *= kMaxIndex[c] + 1;
    }

    VectorCodes result;
    result.codes.resize(static_cast<std::size_t>(count));
    CollectCodes(kVectorTree[c], 0, {}, result.codes);

    result.coded_as.resize(result.codes.size());
    for (int index = 0; index < count; ++index)
    {
        const VectorIndices k = SplitVectorIndex(index, category);
        int best = -1;
        int64_t best_distance = std::numeric_limits<int64_t>::max();
        int best_bits = 0;
        for (int other = 0; other < count; ++other)
        {
            const Code& code = result.codes[static_cast<std::size_t>(other)];
            if (code.length == 0)
            {
                continue;
            }

            const VectorIndices l = SplitVectorIndex(other, category);
            int64_t distance = 0;
            for (int j = 0; j < kVectorDimension[c]; ++j)
            {
                const int64_t d = kCentroid[c][static_cast<std::size_t>(k[static_cast<std::size_t>(j)])] -
                                  kCentroid[c][static_cast<std::size_t>(l[static_cast<std::size_t>(j)])];
                distance += d * d;
            }

            const int bits = code.length + NonzeroCount(l);
            if (distance < best_distance || (distance == best_distance && bits < best_bits))
            {
                best = other;
                best_distance = distance;
                best_bits = bits;
            }
        }

        result.coded_as[static_cast<std::size_t>(index)] = best;
    }

    return result;
}

// The codes of the envelope's differences for each region from 1 on, at the difference less kMinDifference.
using EnvelopeCodes = std::array<std::vector<Code>, kRegions>;

EnvelopeCodes MakeEnvelopeCodes()
{
    EnvelopeCodes codes;
    for (int r = 1; r < kRegions; ++r)
    {
        std::vector<Code>& region = codes[static_cast<std::size_t>(r)];
        region.resize(kMaxDifference - kMinDifference + 1);
        CollectCodes(EnvelopeTreeOf(r), 0, {}, region);
    }

    return codes;
}

struct CodeTables
{
    EnvelopeCodes envelope;
    std::array<VectorCodes, kCodedCategories> vectors;
};

const CodeTables& Tables()
{
    static const CodeTables kTables = []
    {
        CodeTables tables;
        tables.envelope = MakeEnvelopeCodes();
        for (int c = 0; c < kCodedCategories; ++c)
        {
            tables.vectors[static_cast<std::size_t>(c)] = MakeVectorCodes(c);
        }

        return tables;
    }();

    return kTables;
}

// The bits of a frame, written from the top of each 16-bit word. Bits past the end of the frame are dropped.
class BitWriter
{
public:
    explicit BitWriter(std::size_t words) : words_(words)
    {
    }

    void Put(uint32_t bits, int count)
    {
        for (int i = count - 1; i >= 0; --i)
        {
            const std::size_t word = position_ / 16;
            if (word < words_.size() && ((bits >> i) & 1) != 0)
            {
                words_[word] = static_cast<uint16_t>(words_[word] | (0x8000u >> (position_ % 16)));
            }

            ++position_;
        }
    }

    int BitsLeft() const
    {
        return std::max(static_cast<int>(16 * words_.size()) - static_cast<int>(position_), 0);
    }

    void FillWithOnes()
    {
        while (position_ < 16 * words_.size())
        {
            Put(1, 1);
        }
    }

    const std::vector<uint16_t>& Words() const
    {
        return words_;
    }

private:
    std::vector<uint16_t> words_;
    std::size_t position_ = 0;
};

// The bits of a region coded in one category: for each vector, its code and then its sign bits.
struct RegionBits
{
    int total = 0;
    int pieces = 0;
    std::array<Code, 2 * kMaxVectors> piece = {};
};

// Quantizes the 20 coefficients of a region of `level` in `category` and codes them (3.5 and 3.7). The coefficients are
// times `block_gain` in the scale of `level`. The decoder reads a sign bit for each nonzero quantization index. It
// assigns the bits in turn to the coefficients whose values come out over 0 (0x75e378, 0x20015c8). A nonzero index
// whose value comes out as 0 at a low level therefore uses a sign bit at the end of the vector's bits. The encoder
// writes a one there.
RegionBits CodeRegion(std::span<const double> coefficients, double block_gain, int32_t level, int category,
                      const Arithmetic& arithmetic)
{
    const std::size_t c = static_cast<std::size_t>(category);
    const VectorCodes& codes = Tables().vectors[c];
    const int dimension = kVectorDimension[c];
    const int base = kMaxIndex[c] + 1;
    const double scale = level > 0 ? block_gain / (kStepSize[c] * level) : 0.0;

    RegionBits bits;
    for (int n = 0; n < kVectorsPerRegion[c]; ++n)
    {
        const std::span<const double> vector = coefficients.subspan(static_cast<std::size_t>(n * dimension));
        int index = 0;
        for (int j = 0; j < dimension; ++j)
        {
            // A NaN counts as 0. An infinity maps to the largest index. A level of 0 maps every value to index 0.
            const double value = vector[static_cast<std::size_t>(j)];
            const double magnitude = std::isnan(value) ? 0.0 : std::abs(value);
            const double k =
                scale > 0.0 ? std::min(magnitude * scale + kDeadZone[c], static_cast<double>(kMaxIndex[c])) : 0.0;
            index = index * base + static_cast<int>(k);
        }

        index = codes.coded_as[static_cast<std::size_t>(index)];
        const VectorIndices k = SplitVectorIndex(index, category);
        const int nonzero = NonzeroCount(k);
        uint32_t signs = 0;
        int sign_count = 0;
        for (int j = 0; j < dimension; ++j)
        {
            if (Magnitude(category, k[static_cast<std::size_t>(j)], level, arithmetic) > 0)
            {
                signs = (signs << 1) | (vector[static_cast<std::size_t>(j)] >= 0.0 ? 1u : 0u);
                ++sign_count;
            }
        }

        signs = (signs << (nonzero - sign_count)) | ((1u << (nonzero - sign_count)) - 1);
        const Code& code = codes.codes[static_cast<std::size_t>(index)];
        bits.piece[static_cast<std::size_t>(bits.pieces++)] = code;
        bits.piece[static_cast<std::size_t>(bits.pieces++)] = {.bits = signs, .length = nonzero};
        bits.total += code.length + nonzero;
    }

    return bits;
}

// The rms_index of each region (3.2): the nearest level in the log domain, 2^(i / 2) for rms_index i in the decoder's
// terms, within the text's range. Then the valleys are raised until each difference can be coded (3.3).
Categories QuantizeEnvelope(std::span<const double, kFrameSamples> coefficients)
{
    constexpr double kHalfStep = 0.70710678118654752; // 2^-0.5
    Categories rms_index;
    for (int r = 0; r < kRegions; ++r)
    {
        double energy = 0.0;
        for (int i = 0; i < kRegionSize; ++i)
        {
            const double value = coefficients[static_cast<std::size_t>(r * kRegionSize + i)];
            energy += std::isnan(value) ? 0.0 : value * value;
        }

        const double mean = energy / kRegionSize;
        int index = kMaxRmsIndex;
        while (index > kMinRmsIndex && mean < std::ldexp(kHalfStep, index))
        {
            --index;
        }

        rms_index[r] = r == 0 ? std::max(index, kMinRegionZeroIndex) : index;
    }

    for (int r = kRegions - 2; r >= 0; --r)
    {
        rms_index[r] = std::max(rms_index[r], rms_index[r + 1] - kMaxDifference);
    }

    for (int r = 1; r < kRegions; ++r)
    {
        rms_index[r] = std::max(rms_index[r], rms_index[r - 1] + kMinDifference);
    }

    return rms_index;
}

// The code of the difference of region `r`, a region from 1 on, in the envelope `rms_index`.
const Code& DifferenceCode(const Categories& rms_index, int r)
{
    return Tables().envelope[static_cast<std::size_t>(r)]
                            [static_cast<std::size_t>(rms_index[r] - rms_index[r - 1] - kMinDifference)];
}

// The bits of the envelope of `rms_index`: those of region 0, then the code of each difference.
int EnvelopeBits(const Categories& rms_index)
{
    int bits = kRegionZeroBits;
    for (int r = 1; r < kRegions; ++r)
    {
        bits += DifferenceCode(rms_index, r).length;
    }

    return bits;
}

// Raises the lowest regions of `rms_index`, a step at a time, until the envelope has at most `bits` bits. The decoder
// reads the envelope and the categorization bits with no test of the frame's end (0x75e0c0, 0x75e6a0). The games would
// read what a frame has no room for from the memory after the frame. An envelope of the text's range can have 385
// bits, more than a frame of 368: its regions rise and fall by 24 dB or more from one to the next. A level envelope has
// 68 bits, and the smallest frame has room for it (kMinFrameBytes). Frames of under 14 bytes have no room for
// kSearchBits after it. The test for a level envelope ends the loop there.
Categories FitEnvelope(Categories rms_index, int bits)
{
    while (EnvelopeBits(rms_index) > bits)
    {
        const auto [lowest, highest] = std::minmax_element(rms_index.begin(), rms_index.end());
        if (*lowest == *highest)
        {
            break;
        }

        const int floor = *lowest + 1;
        for (int& index : rms_index)
        {
            index = std::max(index, floor);
        }
    }

    return rms_index;
}

} // namespace

void EncodeFrame(std::span<const double, kFrameSamples> coefficients, const Arithmetic& arithmetic,
                 std::span<uint8_t> frame)
{
    CheckFrameBytes(frame.size());

    BitWriter writer(frame.size() / 2);
    const int frame_bits = static_cast<int>(8 * frame.size());

    // The envelope: rms_index(0) in 5 bits, then the code of each difference.
    const int reserved_bits = kCategorizationBits + (arithmetic.offset_search_is_unsigned ? kSearchBits : 0);
    const Categories rms_index = FitEnvelope(QuantizeEnvelope(coefficients), frame_bits - reserved_bits);
    writer.Put(static_cast<uint32_t>(rms_index[0] + kRegionZeroBias), kRegionZeroBits);
    for (int r = 1; r < kRegions; ++r)
    {
        const Code& code = DifferenceCode(rms_index, r);
        writer.Put(code.bits, code.length);
    }

    // The bits of each region in each category that codes coefficients.
    const int block_scale = BlockScale(rms_index, arithmetic);
    const double block_gain = std::ldexp(1.0, block_scale);
    std::array<std::array<RegionBits, kCodedCategories>, kRegions> regions;
    for (int r = 0; r < kRegions; ++r)
    {
        const std::span<const double> region(coefficients.data() + r * kRegionSize, kRegionSize);
        for (int c = 0; c < kCodedCategories; ++c)
        {
            regions[r][static_cast<std::size_t>(c)] =
                CodeRegion(region, block_gain, RegionLevel(rms_index[r], block_scale), c, arithmetic);
        }
    }

    // The categorization (3.6): the first that fits the bits left, else the one that requires the fewest. A game that
    // checks frames plays a frame whose bits run out only in the last categorization.
    const int available_bits = frame_bits - EnvelopeBits(rms_index) - kCategorizationBits;
    Balances balances;
    const Categories first = Categorize(rms_index, available_bits, arithmetic, balances);
    int selected = 0;
    int fewest = std::numeric_limits<int>::max();
    for (int s = 0; s < kCategorizations; ++s)
    {
        const Categories categories = SelectCategorization(first, balances, s, arithmetic);
        int total = 0;
        for (int r = 0; r < kRegions; ++r)
        {
            total += categories[r] < kCodedCategories ? regions[r][static_cast<std::size_t>(categories[r])].total : 0;
        }

        if (total < fewest || (arithmetic.checks_frames && s == kCategorizations - 1))
        {
            selected = s;
            fewest = total;
        }

        if (total <= available_bits)
        {
            selected = s;
            break;
        }
    }

    // The categorization bits, then the regions in order. The writer drops what doesn't fit. The decoder reads the
    // regions from there on as category 7 (0x75e2b8, 0x200162c). A game that checks frames also checks that the bits
    // where a vector's sign bits don't fit are ones.
    writer.Put(static_cast<uint32_t>(selected), kCategorizationBits);
    const Categories categories = SelectCategorization(first, balances, selected, arithmetic);
    for (int r = 0; r < kRegions; ++r)
    {
        if (categories[r] < kCodedCategories)
        {
            const RegionBits& bits = regions[r][static_cast<std::size_t>(categories[r])];
            for (int i = 0; i < bits.pieces; i += 2)
            {
                const Code& code = bits.piece[static_cast<std::size_t>(i)];
                const Code& signs = bits.piece[static_cast<std::size_t>(i + 1)];
                writer.Put(code.bits, code.length);
                if (arithmetic.checks_frames && signs.length > writer.BitsLeft())
                {
                    writer.FillWithOnes();
                }

                writer.Put(signs.bits, signs.length);
            }
        }
    }

    writer.FillWithOnes();
    for (std::size_t i = 0; i < writer.Words().size(); ++i)
    {
        xsflib::StoreLe16(frame.data() + 2 * i, writer.Words()[i]);
    }
}

std::vector<uint8_t> Encode(std::span<const int16_t> samples, std::size_t frame_bytes, const Arithmetic& arithmetic)
{
    CheckFrameBytes(frame_bytes);

    // Blocks 0 to N - 1 contain the samples and the padding, and block N the zeros after them.
    const std::size_t frames = (samples.size() + kFrameSamples - 1) / kFrameSamples;
    std::vector<int16_t> blocks(samples.begin(), samples.end());
    blocks.resize((frames + 1) * kFrameSamples);

    std::vector<uint8_t> bytes(frames * frame_bytes);
    for (std::size_t k = 0; k < frames; ++k)
    {
        const std::span<const int16_t, 2 * kFrameSamples> window(blocks.data() + k * kFrameSamples, 2 * kFrameSamples);
        const std::array<double, kFrameSamples> coefficients = ForwardTransform(window, arithmetic);
        EncodeFrame(coefficients, arithmetic, std::span<uint8_t>(bytes).subspan(k * frame_bytes, frame_bytes));
    }

    return bytes;
}

} // namespace sppwav::g7221

// SPDX-License-Identifier: MIT

// The decoder on synthetic frames: the SHA-256 of the coefficients and of the samples that it decodes from each set of
// frames. Together the sets reach the decoder's rare paths: bits that run out inside a code, both searches of clause 6
// that find no region, balances that reach a region already in category 7, and values that saturate in the inverse
// transform. Sets of 40-byte frames do the same for the arithmetic of Love Plus+ for the Nintendo DS (NTR-BOXJ): each
// block scale, each kind of frame error, the repeat of the frame before and the rare paths.
//
//     sppwav_g7221_test                   runs the tests
//     sppwav_g7221_test --write <folder>  writes the frames of the tests into <folder>: synthetic.frames and
//                                         rare.frames (46 bytes a frame), big.frames (256 bytes a frame),
//                                         and ds_synthetic.frames and ds_rare.frames (40 bytes a frame)

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

#include "xsflib/sha256.h"
#include "xsflib/testing/check.h"
#include "xsflib/testing/write_mode.h"

#include "decoded_frames.h"
#include "sppwav/g7221/decoder.h"
#include "test_signals.h"

namespace
{

using sppwav::g7221::kLovePlusPlusDs;
using sppwav::g7221::kNewLovePlusPlus;
using sppwav::testing::DecodedFrames;
using sppwav::testing::DecodeFrames;
using sppwav::testing::Sha256Hex;

constexpr std::size_t kFrameBytes = 46;

// Appends `count` frames of `size` bytes: each is `prefix`, a run of bits packed into bytes from the first bit, then
// bytes of `random`, with the bytes of each 16-bit word swapped into little-endian order.
void AppendFrames(std::vector<uint8_t>& frames, std::span<const uint8_t> prefix, int count, std::size_t size,
                  sppwav::testing::XorShift& random)
{
    for (int frame = 0; frame < count; ++frame)
    {
        std::vector<uint8_t> bits(prefix.begin(), prefix.end());
        while (bits.size() < size)
        {
            bits.push_back(random.Byte());
        }

        for (std::size_t i = 0; i < size; i += 2)
        {
            frames.push_back(bits[i + 1]);
            frames.push_back(bits[i]);
        }
    }
}

// The bits of an envelope whose rms_index is 24 in every region: 11111 for region 0, then the code of a difference of 0
// in each other region's tree.
constexpr std::array<uint8_t, 9> kLoudEnvelope = {0xfd, 0x38, 0xc2, 0xf4, 0xfe, 0xaa, 0xaa, 0xaa, 0xa0};

// The xorshift frames of SyntheticFrames, and those among them that the set leaves out: a region of each has an
// rms_index under -24, below the table of levels. TestLevelsBelowTable covers such frames.
constexpr std::size_t kStreamFrames = 80;
constexpr std::array<std::size_t, 20> kBelowTable = {1,  8,  18, 21, 22, 25, 33, 34, 35, 39,
                                                     40, 43, 45, 48, 52, 53, 56, 63, 65, 69};

// 91 frames: all ones, the 60 frames of kStreamFrames frames of xorshift bytes that aren't in kBelowTable, and 30 loud
// frames of kLoudEnvelope.
std::vector<uint8_t> SyntheticFrames()
{
    std::vector<uint8_t> frames(kFrameBytes, 0xff);
    sppwav::testing::XorShift random(0x12345678);
    for (std::size_t frame = 0; frame < kStreamFrames; ++frame)
    {
        std::array<uint8_t, kFrameBytes> bytes;
        for (uint8_t& byte : bytes)
        {
            byte = random.Byte();
        }

        if (std::find(kBelowTable.begin(), kBelowTable.end(), frame) == kBelowTable.end())
        {
            frames.insert(frames.end(), bytes.begin(), bytes.end());
        }
    }

    AppendFrames(frames, kLoudEnvelope, 30, kFrameBytes, random);

    return frames;
}

// What a set of frames gives: the SHA-256 of the frames, of their coefficients and of their samples, and the frames
// that have an error, or none to leave the errors unchecked.
struct Expected
{
    const char* frames;
    const char* coefficients;
    const char* samples;
    std::optional<std::vector<std::size_t>> errors = std::vector<std::size_t>();
};

void CheckFrames(const std::vector<uint8_t>& frames, std::size_t frame_bytes,
                 const sppwav::g7221::Arithmetic& arithmetic, const Expected& expected)
{
    XSFLIB_REQUIRE(xsflib::Sha256::Hex(xsflib::Sha256::Of(frames)) == expected.frames);

    const DecodedFrames decoded = DecodeFrames(frames, frame_bytes, arithmetic);

    XSFLIB_CHECK(Sha256Hex(decoded.coefficients) == expected.coefficients);
    XSFLIB_CHECK(Sha256Hex(decoded.samples) == expected.samples);
    XSFLIB_CHECK(!expected.errors || decoded.errors == *expected.errors);
    XSFLIB_CHECK(sppwav::g7221::Decode(frames, frame_bytes, arithmetic) == decoded.samples);
}

void TestSyntheticFrames()
{
    CheckFrames(SyntheticFrames(), kFrameBytes, kNewLovePlusPlus,
                {"36a69034178d203a2171ee89ba390918fb2b94281c1cb65dc60f1fc644a65448",
                 "3fba2a7540ee24948b668b999d0510dd349158ea9be96ff02ac0c2d90fb8294e",
                 "53216849e5107ccb0e2c42de8cb49a80646d74635d3e1e1c2a3eb9285aab47d3"});
}

// Envelopes whose rms_index is -7 in region 0, -19 in region 1, then -25 (kDeep25) or -26 (kDeep26) in every other
// region, each with the categorization bits after it.
constexpr std::array<uint8_t, 9> kDeep25 = {0x04, 0x78, 0xc2, 0xf4, 0xfe, 0xaa, 0xaa, 0xaa, 0xa0};
constexpr std::array<uint8_t, 9> kDeep26 = {0x04, 0x0c, 0x61, 0x7a, 0x7f, 0x55, 0x55, 0x55, 0x50};

// A region with an rms_index under -24 has a level of 0, as the regions from -24 to -3 have: the rule of the table of
// levels, 2^(rms_index / 2), rounds to 0 there. Every coefficient of such a frame is 0, whatever bits follow the
// envelope, and so is every sample.
void TestLevelsBelowTable()
{
    sppwav::testing::XorShift random(0x9e3779b9);
    std::vector<uint8_t> frames;
    AppendFrames(frames, kDeep25, 20, kFrameBytes, random);
    AppendFrames(frames, kDeep26, 20, kFrameBytes, random);

    const DecodedFrames decoded = DecodeFrames(frames, kFrameBytes, kNewLovePlusPlus);

    XSFLIB_CHECK(decoded.coefficients == std::vector<int16_t>(40 * sppwav::g7221::kFrameSamples));
    XSFLIB_CHECK(decoded.samples == std::vector<int16_t>(40 * sppwav::g7221::kFrameSamples));
}

// Envelopes for the decoder's rare paths, each with the categorization bits after it: envelopes of 357 to 361 bits and
// the categorization bits 11111. From 2 to 6 bits are left for the coefficients. The categorization's search for a
// region to raise finds none, and the balances reach regions that are already in category 7.
constexpr std::array<std::array<uint8_t, 46>, 4> kLong = {{
    {0x24, 0xfc, 0x04, 0xbc, 0x50, 0xbd, 0x6f, 0xbf, 0x1f, 0xcb, 0x70, 0x22, 0xa0, 0x3f, 0x5b, 0xaf,
     0x2f, 0x70, 0x5b, 0x64, 0x0a, 0x9c, 0xc2, 0x73, 0x69, 0xcc, 0x21, 0x39, 0xb4, 0xe6, 0x53, 0x9b,
     0x4e, 0x71, 0x39, 0xb4, 0xe6, 0x53, 0x98, 0x4e, 0x60, 0xa7, 0x36, 0x9c, 0xdf, 0xc0},
    {0x24, 0xfe, 0x09, 0x78, 0xa1, 0x16, 0xfb, 0xf1, 0xe6, 0x5b, 0x81, 0x15, 0x83, 0xf6, 0xba, 0xc5,
     0xee, 0x0b, 0xb5, 0x90, 0x22, 0x73, 0x09, 0xcd, 0xa7, 0x32, 0x9d, 0x4e, 0x6d, 0x39, 0x84, 0xe6,
     0xd3, 0x9a, 0x4e, 0xa7, 0x34, 0x9c, 0xe2, 0x73, 0x09, 0xd4, 0xe6, 0xd3, 0x9b, 0xf8},
    {0x24, 0xfc, 0x04, 0xba, 0x85, 0x96, 0xfb, 0xf1, 0x65, 0x04, 0x54, 0x87, 0x6e, 0xb1, 0x7b, 0xa2,
     0xed, 0x64, 0x08, 0x9c, 0xe2, 0x73, 0x29, 0xcc, 0x27, 0x36, 0x9c, 0xca, 0x73, 0x69, 0xcc, 0x27,
     0x36, 0x9c, 0xe2, 0x73, 0x09, 0xcc, 0x27, 0x36, 0x9c, 0xda, 0x73, 0x69, 0xcd, 0x7c},
    {0x7c, 0xfc, 0x84, 0xbd, 0xa1, 0x4b, 0x7c, 0xf8, 0xf3, 0x2d, 0x82, 0x2a, 0x03, 0xf5, 0xba, 0xe1,
     0x7b, 0x82, 0xee, 0x59, 0x03, 0x27, 0x34, 0x9c, 0xd2, 0x13, 0x9b, 0x4e, 0x69, 0x39, 0xc4, 0xe6,
     0x13, 0x9b, 0x4e, 0x61, 0x39, 0xd4, 0xe6, 0xd3, 0x9a, 0x4e, 0x63, 0xe9, 0xce, 0x7c},
}};

// rms_index 24 in region 0 and 35 in every other region, then categorization 0, in frames of 256 bytes (2,048 bits).
// Every region starts in category 0, and the search for a region to lower finds none.
constexpr std::array<uint8_t, 11> kBig = {0xfc, 0xfd, 0x9c, 0x61, 0x7a, 0x7f, 0x55, 0x55, 0x55, 0x50, 0x00};
constexpr std::size_t kBigFrameBytes = 256;

// The four kLong frames. Each one is a whole frame of bits, and AppendFrames draws nothing from `random`.
std::vector<uint8_t> RareFrames()
{
    sppwav::testing::XorShift random(0x9e3779b9);
    std::vector<uint8_t> frames;
    for (const std::array<uint8_t, 46>& bits : kLong)
    {
        AppendFrames(frames, bits, 1, kFrameBytes, random);
    }

    return frames;
}

// Four frames of 256 bytes: kBig, then xorshift bytes.
std::vector<uint8_t> BigFrames()
{
    sppwav::testing::XorShift random(0x9e3779b9);
    std::vector<uint8_t> frames;
    AppendFrames(frames, kBig, 4, kBigFrameBytes, random);

    return frames;
}

void TestRarePaths()
{
    CheckFrames(RareFrames(), kFrameBytes, kNewLovePlusPlus,
                {"fa40c6975b06a988b9243356c58c0cec1c0f475dbf77932e731d73f9a16b2b73",
                 "167858a86695fab77ea5c67e1d19a2d0d94a3b09e58c341b1e00c84e82ca053e",
                 "717668f70d7f5df1ea566a9d88dd0bd2a8d84fce71dcc74297ffc9f2e574e3d5"});
    CheckFrames(BigFrames(), kBigFrameBytes, kNewLovePlusPlus,
                {"98f0672ad919d26893425843a00d9ac3d263b337c892494c27050f8d65509f8a",
                 "386e4455740dde9ff18d0dc829cdc2d262c5cde604a016450a345671d07c4f11",
                 "6651aefdcbae9cdf2764fdce2e4941921d51846efe90a2e45a43ec08fd1819a1"});
}

// The frames of Love Plus+ (320 bits).
constexpr std::size_t kDsFrameBytes = 40;

// The bits of a level envelope, the categorization bits 11111 and 7 ones. Region 0 has an rms_index of 24.
constexpr std::array<uint8_t, 10> kDsLoudEnvelope = {0xfd, 0x38, 0xc2, 0xf4, 0xfe, 0xaa, 0xaa, 0xaa, 0xaf, 0xff};

// All ones, 20 frames of xorshift bytes, three frames for each level envelope, from an rms_index of -7 to 24, and 30 of
// the loudest. After the envelope, the frames of each level have the categorization bits 01111, 8 xorshift bytes and
// ones. Most of them have no error. The loudest have xorshift bytes to their end.
std::vector<uint8_t> DsSyntheticFrames()
{
    constexpr int kRandomFrames = 20;
    constexpr int kLevelFrames = 3;
    std::vector<uint8_t> frames(kDsFrameBytes, 0xff);
    sppwav::testing::XorShift random(0x12345678);
    AppendFrames(frames, {}, kRandomFrames, kDsFrameBytes, random);
    for (int frame = 0; frame < 32 * kLevelFrames; ++frame)
    {
        std::array<uint8_t, kDsFrameBytes> bits;
        bits.fill(0xff);
        std::copy(kDsLoudEnvelope.begin(), kDsLoudEnvelope.end(), bits.begin());
        bits[0] = static_cast<uint8_t>(frame / kLevelFrames << 3 | (kDsLoudEnvelope[0] & 7));
        bits[8] = 0xa7;
        for (std::size_t i = kDsLoudEnvelope.size(); i < kDsLoudEnvelope.size() + 8; ++i)
        {
            bits[i] = random.Byte();
        }

        AppendFrames(frames, bits, 1, kDsFrameBytes, random);
    }

    AppendFrames(frames, kDsLoudEnvelope, 30, kDsFrameBytes, random);

    return frames;
}

// Frames for the rare paths of the DS decoder, each a whole frame of bits:
// - a loud frame with a sum in the core of the DCT-IV that rounds up to 2^31. It's the first frame: the sum depends
//   on the random values of a new decoder.
// - envelopes that leave 14, 19 and 8 bits after the categorization bits 11111, where the search of clause 6 passes no
//   offset. The bits run out in a code, in a code, and at a vector's sign bits.
// - envelopes that leave 33, 36 and 39 bits, whose balances raise a region over category 7.
// - a loud frame whose bits run out at sign bits that don't fit, with ones there but for the first.
constexpr std::array<std::array<uint8_t, kDsFrameBytes>, 8> kDsRare = {
    {{0xfd, 0x38, 0xc2, 0xf4, 0xfe, 0xaa, 0xaa, 0xaa, 0xaf, 0xff, 0x39, 0x47, 0x8c, 0x28,
      0xb1, 0xb3, 0x1f, 0xcf, 0xe0, 0x0c, 0xaa, 0x66, 0x44, 0x08, 0xe1, 0x27, 0x0f, 0x76,
      0x76, 0xc7, 0x4c, 0x5d, 0xe3, 0x1b, 0x56, 0x5e, 0xca, 0x24, 0x23, 0x0d},
     {0x2c, 0xfe, 0x09, 0x79, 0xa1, 0x65, 0xaf, 0xc6, 0xcb, 0x78, 0x45, 0x48, 0x7e, 0xd7,
      0x5d, 0x2f, 0x61, 0x76, 0xb2, 0x14, 0xe1, 0x39, 0x84, 0xbc, 0x9c, 0xe2, 0x64, 0xc8,
      0x4e, 0x75, 0x39, 0x94, 0xc9, 0xce, 0xa7, 0x32, 0x95, 0x27, 0xf9, 0x1e},
     {0x44, 0xfd, 0x84, 0x50, 0xbd, 0x6f, 0x35, 0x96, 0xfa, 0x87, 0xd7, 0x42, 0xf4, 0x2c,
      0xb2, 0x0a, 0x73, 0x89, 0xc2, 0x73, 0xa9, 0xcd, 0x27, 0x32, 0x9c, 0xca, 0x73, 0x69,
      0xce, 0x27, 0x32, 0x9c, 0xda, 0xa7, 0x79, 0x32, 0x72, 0xf8, 0x5f, 0x4b},
     {0x24, 0xf8, 0x25, 0xe6, 0x85, 0x2d, 0xdf, 0xe5, 0xc2, 0x20, 0x7e, 0x9b, 0xe9, 0x7b,
      0xc2, 0xef, 0xb2, 0x1f, 0xa7, 0x3a, 0x9c, 0xc0, 0x4e, 0x71, 0x39, 0xd4, 0xe7, 0x53,
      0x24, 0x4e, 0x61, 0x39, 0xaf, 0xa7, 0x32, 0x9c, 0xe2, 0x73, 0x3f, 0xa5},
     {0x0c, 0xfd, 0x04, 0xbf, 0xa0, 0x5a, 0x7c, 0x79, 0x96, 0xf0, 0x8b, 0x0f, 0xd3, 0x7c,
      0xac, 0x5b, 0x61, 0x32, 0x54, 0xe7, 0x13, 0x9f, 0xf4, 0xe6, 0x50, 0xa9, 0xd4, 0xe6,
      0x52, 0xa7, 0x30, 0x95, 0x39, 0xd4, 0xe6, 0x3f, 0xff, 0xff, 0xff, 0xff},
     {0x14, 0xff, 0x09, 0x7d, 0x47, 0xff, 0x96, 0x04, 0x61, 0xfe, 0xeb, 0x16, 0x37, 0x64,
      0x29, 0xce, 0xa7, 0x3d, 0x39, 0xc4, 0xe1, 0x39, 0x27, 0xa7, 0x09, 0xcd, 0x79, 0x39,
      0xd4, 0xe6, 0x17, 0xc9, 0xce, 0xa7, 0x35, 0xff, 0xff, 0xff, 0xff, 0xff},
     {0x3c, 0xfd, 0x84, 0xbf, 0x22, 0xdf, 0x3e, 0x3f, 0x98, 0x28, 0x7e, 0x9a, 0x2e, 0x65,
      0x90, 0x22, 0x73, 0x49, 0xbb, 0x5f, 0x42, 0x73, 0x69, 0xce, 0xa7, 0x34, 0x9c, 0xda,
      0x73, 0x09, 0xce, 0x27, 0x3d, 0x39, 0xdf, 0xff, 0xff, 0xff, 0xff, 0xff},
     {0xfd, 0x38, 0xc2, 0xf4, 0xfe, 0xaa, 0xaa, 0xaa, 0xaf, 0xff, 0x3c, 0x55, 0xe8, 0xe3,
      0xbb, 0x30, 0x65, 0x13, 0x47, 0x04, 0x4e, 0x30, 0x14, 0x40, 0x27, 0x79, 0x21, 0x93,
      0xd7, 0x19, 0x2b, 0x73, 0x17, 0xee, 0x67, 0x3c, 0x28, 0x93, 0xf9, 0x93}}};

// Level envelopes but for the first differences, each with the categorization bits 11111 and ones after it. Their
// rms_index is 24 and -15 in the regions from 1 on, the ends of the range that has no error, and 25 and -16 past the
// ends. kDsScale8 has an rms_index of 6 in region 0 and -6 in the others: its block scale is 8. kDsLargest29 has 5 in
// region 0 and -7 in the others, and kDsLargest28 has 4 and -8. Their levels sum to less than 8. The index of their
// largest level, 29 and 28, alone sets the block scale: 8 and 9.
constexpr std::array<uint8_t, 9> kDsHighest = {0xfd, 0x38, 0xc2, 0xf4, 0xfe, 0xaa, 0xaa, 0xaa, 0xaf};
constexpr std::array<uint8_t, 9> kDsLowest = {0x03, 0x9c, 0x61, 0x7a, 0x7f, 0x55, 0x55, 0x55, 0x57};
constexpr std::array<uint8_t, 9> kDsTooHigh = {0xfa, 0x1c, 0x61, 0x7a, 0x7f, 0x55, 0x55, 0x55, 0x57};
constexpr std::array<uint8_t, 9> kDsScale8 = {0x6c, 0x1c, 0x61, 0x7a, 0x7f, 0x55, 0x55, 0x55, 0x57};
constexpr std::array<uint8_t, 9> kDsTooLow = {0x02, 0x8e, 0x30, 0xbd, 0x3f, 0xaa, 0xaa, 0xaa, 0xab};
constexpr std::array<uint8_t, 9> kDsLargest29 = {0x64, 0x1c, 0x61, 0x7a, 0x7f, 0x55, 0x55, 0x55, 0x57};
constexpr std::array<uint8_t, 9> kDsLargest28 = {0x5c, 0x1c, 0x61, 0x7a, 0x7f, 0x55, 0x55, 0x55, 0x57};

// Envelopes of 284 and of 283 bits with every rms_index in the range, each with the categorization bits 11111 and ones.
// They leave 31 and 32 bits. The search of clause 6 requires 32 to pass an offset.
constexpr std::array<uint8_t, kDsFrameBytes> kDs31BitsLeft = {
    0x9c, 0xfd, 0x92, 0x30, 0xbd, 0x18, 0xbb, 0xec, 0x81, 0xd3, 0x99, 0x4e, 0x75, 0x39,
    0x94, 0xe7, 0x53, 0x99, 0x4e, 0x75, 0x39, 0x94, 0xe6, 0xd3, 0x99, 0x4e, 0x6d, 0x39,
    0x94, 0xe6, 0xd3, 0x99, 0x4e, 0x6d, 0x39, 0x9f, 0xff, 0xff, 0xff, 0xff};
constexpr std::array<uint8_t, kDsFrameBytes> kDs32BitsLeft = {
    0x9c, 0xfd, 0x92, 0x30, 0xbd, 0x31, 0x77, 0xd9, 0x03, 0xa7, 0x32, 0x9c, 0xe2, 0x73,
    0x29, 0xcd, 0xa7, 0x32, 0x9c, 0xda, 0x73, 0x29, 0xcd, 0xa7, 0x32, 0x9c, 0xda, 0x73,
    0x29, 0xcd, 0xa7, 0x32, 0x9c, 0xda, 0x73, 0x3f, 0xff, 0xff, 0xff, 0xff};

// The kDsRare frames, with a frame of each kind of error after the loud ones: a zero among the bits that no code uses,
// bits that run out in categorization 0, and an rms_index past each end of the range. The first frame with an error
// repeats the frame before it, and the second in a row is zeros. Then the frames at the bound of the block scale, the
// frame of kDs31BitsLeft, a loud frame whose bits run out in categorization 30, the last one where that is an error,
// and the frame of kDs32BitsLeft.
std::vector<uint8_t> DsRareFrames()
{
    sppwav::testing::XorShift random(0x9e3779b9);
    std::vector<uint8_t> frames;
    const auto add_bits = [&](const std::array<uint8_t, kDsFrameBytes>& bits)
    {
        AppendFrames(frames, bits, 1, kDsFrameBytes, random);
    };
    const auto add_envelope = [&](const std::array<uint8_t, 9>& envelope)
    {
        std::array<uint8_t, kDsFrameBytes> bits;
        bits.fill(0xff);
        std::copy(envelope.begin(), envelope.end(), bits.begin());
        add_bits(bits);
    };

    std::array<uint8_t, kDsFrameBytes> zero_in_fill = kDsRare[4];
    zero_in_fill.back() = 0xfe;
    std::array<uint8_t, kDsFrameBytes> short_of_bits = kDsRare[0];
    short_of_bits[8] = 0xa0;
    short_of_bits[9] = 0x7f;
    std::array<uint8_t, kDsFrameBytes> short_in_30 = kDsRare[0];
    short_in_30[9] = 0x7f;

    for (const std::array<uint8_t, kDsFrameBytes>& bits : kDsRare)
    {
        add_bits(bits);
    }

    add_bits(zero_in_fill);
    add_bits(zero_in_fill);
    add_bits(kDsRare[7]);
    add_bits(short_of_bits);
    add_bits(kDsRare[0]);
    add_envelope(kDsTooHigh);
    add_envelope(kDsHighest);
    add_envelope(kDsTooLow);
    add_envelope(kDsTooHigh);
    add_envelope(kDsLowest);
    add_envelope(kDsScale8);
    add_envelope(kDsLargest29);
    add_envelope(kDsLargest28);
    add_bits(kDs31BitsLeft);
    add_bits(short_in_30);
    add_bits(kDs32BitsLeft);

    return frames;
}

void TestDsFrames()
{
    CheckFrames(DsSyntheticFrames(), kDsFrameBytes, kLovePlusPlusDs,
                {"3d8a1680f5cac788bbb45c37942f988c06f97a55ad406a9cf427ab6d7d9ca6bb",
                 "03adf343aff1b8072edc0b19f7251aec0454fdc7ede2088d0138b7bfc4a36f60",
                 "563192a55868d8cebfb74a1a19363740bfe2301978b05741d4ebf2f12e373aec", std::nullopt});
    CheckFrames(DsRareFrames(), kDsFrameBytes, kLovePlusPlusDs,
                {"023260880b2e379d8cf2575376659099d241af8e8df368672393439e20f900e2",
                 "e29dfe0eb6d2378c40a7e5fc2ed2f5f80fef3feec926aac1e5fe737079d687a0",
                 "b99f2a9a9871066d64c2922af49d31e5684213c1b2b23aef3e5e684269db1982",
                 std::vector<std::size_t>{8, 9, 11, 13, 15, 16, 22}});
}

// The first 40 bytes of an envelope of 385 bits.
constexpr std::array<uint8_t, kDsFrameBytes> kDsPastEnd = {0x1c, 0xfc, 0x04, 0xbc, 0x50, 0xb8, 0xb7, 0xcf, 0x8f, 0xe5,
                                                           0xb8, 0x11, 0x50, 0x1f, 0xa2, 0xeb, 0x85, 0xee, 0x0b, 0xb9,
                                                           0x64, 0x08, 0x9c, 0xda, 0x73, 0x69, 0xcc, 0xa7, 0x36, 0x9c,
                                                           0xca, 0x73, 0x69, 0xcc, 0x27, 0x36, 0x9c, 0xc2, 0x73, 0x69};

// A frame whose envelope ends past the frame reads zeros there, and not the frame that follows. The categorization bits
// are then 0, and bits that run out in categorization 0 are an error. The frame of ones that follows would have given
// categorization 31, where they are none.
void TestDsPastEnd()
{
    sppwav::testing::XorShift random(0x9e3779b9);
    std::vector<uint8_t> frames;
    AppendFrames(frames, kDsPastEnd, 1, kDsFrameBytes, random);
    frames.resize(2 * kDsFrameBytes, 0xff);

    const DecodedFrames decoded = DecodeFrames(frames, kDsFrameBytes, kLovePlusPlusDs);

    XSFLIB_CHECK(!decoded.errors.empty() && decoded.errors.front() == 0);
    XSFLIB_CHECK(std::all_of(decoded.coefficients.begin(), decoded.coefficients.begin() + sppwav::g7221::kFrameSamples,
                             [](int16_t coefficient) { return coefficient == 0; }));
}

void TestFrameSizes()
{
    using sppwav::g7221::kMaxFrameBytes;
    sppwav::g7221::Decoder decoder(46, kNewLovePlusPlus);
    const std::vector<uint8_t> short_frame(44);

    XSFLIB_CHECK(decoder.FrameBytes() == 46);
    XSFLIB_CHECK(sppwav::g7221::Decoder(kMaxFrameBytes, kNewLovePlusPlus).FrameBytes() == kMaxFrameBytes);
    XSFLIB_CHECK(
        xsflib::testing::Throws<std::invalid_argument>([] { sppwav::g7221::Decoder odd(45, kNewLovePlusPlus); }));
    XSFLIB_CHECK(
        xsflib::testing::Throws<std::invalid_argument>([] { sppwav::g7221::Decoder empty(0, kNewLovePlusPlus); }));
    XSFLIB_CHECK(
        xsflib::testing::Throws<std::invalid_argument>([] { sppwav::g7221::Decoder small(8, kNewLovePlusPlus); }));
    XSFLIB_CHECK(sppwav::g7221::Decoder(sppwav::g7221::kMinFrameBytes, kNewLovePlusPlus).FrameBytes() == 10);
    XSFLIB_CHECK(xsflib::testing::Throws<std::invalid_argument>(
        [] { sppwav::g7221::Decoder huge(kMaxFrameBytes + 2, kNewLovePlusPlus); }));
    XSFLIB_CHECK(xsflib::testing::Throws<std::invalid_argument>([&] { decoder.DecodeFrame(short_frame); }));

    // Decode accepts whole frames only.
    XSFLIB_CHECK(sppwav::g7221::Decode({}, 46, kNewLovePlusPlus).empty());
    XSFLIB_CHECK(sppwav::g7221::Decode(std::vector<uint8_t>(92), 46, kNewLovePlusPlus).size() ==
                 2 * sppwav::g7221::kFrameSamples);
    XSFLIB_CHECK(xsflib::testing::Throws<std::invalid_argument>(
        [&] { sppwav::g7221::Decode(short_frame, 46, kNewLovePlusPlus); }));
    XSFLIB_CHECK(xsflib::testing::Throws<std::invalid_argument>(
        [&] { sppwav::g7221::Decode(short_frame, 45, kNewLovePlusPlus); }));
}

} // namespace

int main(int argc, char** argv)
{
    if (const std::optional<std::filesystem::path> folder = xsflib::testing::WriteFolder(argc, argv))
    {
        return xsflib::testing::WriteFiles("g7221 --write", *folder,
                                           {{"synthetic.frames", SyntheticFrames()},
                                            {"rare.frames", RareFrames()},
                                            {"big.frames", BigFrames()},
                                            {"ds_synthetic.frames", DsSyntheticFrames()},
                                            {"ds_rare.frames", DsRareFrames()}});
    }

    return xsflib::testing::RunTest("g7221",
                                    []
                                    {
                                        TestSyntheticFrames();
                                        TestLevelsBelowTable();
                                        TestRarePaths();
                                        TestDsFrames();
                                        TestDsPastEnd();
                                        TestFrameSizes();
                                    });
}

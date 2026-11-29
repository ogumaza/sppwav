// SPDX-License-Identifier: MIT

// The decoder on synthetic frames: the SHA-256 of the coefficients and of the samples that it decodes from each set of
// frames. Together the sets reach the decoder's rare paths: bits that run out inside a code, both searches of clause 6
// that find no region, balances that reach a region already in category 7, and values that saturate in the inverse
// transform.
//
//     sppwav_g7221_test                   runs the tests
//     sppwav_g7221_test --write <folder>  writes the frames of the tests into <folder>: synthetic.frames and
//                                         rare.frames (46 bytes a frame), and big.frames (256 bytes a frame)

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "xsflib/sha256.h"
#include "xsflib/testing/check.h"
#include "xsflib/testing/write_mode.h"

#include "decoded_frames.h"
#include "sppwav/g7221/decoder.h"
#include "test_signals.h"

namespace
{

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

void TestSyntheticFrames()
{
    const std::vector<uint8_t> frames = SyntheticFrames();
    XSFLIB_REQUIRE(xsflib::Sha256::Hex(xsflib::Sha256::Of(frames)) ==
                   "36a69034178d203a2171ee89ba390918fb2b94281c1cb65dc60f1fc644a65448");

    const DecodedFrames decoded = DecodeFrames(frames, kFrameBytes);

    XSFLIB_CHECK(Sha256Hex(decoded.coefficients) == "3fba2a7540ee24948b668b999d0510dd349158ea9be96ff02ac0c2d90fb8294e");
    XSFLIB_CHECK(Sha256Hex(decoded.samples) == "53216849e5107ccb0e2c42de8cb49a80646d74635d3e1e1c2a3eb9285aab47d3");
    XSFLIB_CHECK(sppwav::g7221::Decode(frames, kFrameBytes) == decoded.samples);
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

    const DecodedFrames decoded = DecodeFrames(frames, kFrameBytes);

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
    const std::vector<uint8_t> frames = RareFrames();
    const std::vector<uint8_t> big_frames = BigFrames();
    XSFLIB_REQUIRE(xsflib::Sha256::Hex(xsflib::Sha256::Of(frames)) ==
                   "fa40c6975b06a988b9243356c58c0cec1c0f475dbf77932e731d73f9a16b2b73");
    XSFLIB_REQUIRE(xsflib::Sha256::Hex(xsflib::Sha256::Of(big_frames)) ==
                   "98f0672ad919d26893425843a00d9ac3d263b337c892494c27050f8d65509f8a");

    const DecodedFrames decoded = DecodeFrames(frames, kFrameBytes);
    const DecodedFrames big_decoded = DecodeFrames(big_frames, kBigFrameBytes);

    XSFLIB_CHECK(Sha256Hex(decoded.coefficients) == "167858a86695fab77ea5c67e1d19a2d0d94a3b09e58c341b1e00c84e82ca053e");
    XSFLIB_CHECK(Sha256Hex(decoded.samples) == "717668f70d7f5df1ea566a9d88dd0bd2a8d84fce71dcc74297ffc9f2e574e3d5");
    XSFLIB_CHECK(Sha256Hex(big_decoded.coefficients) ==
                 "386e4455740dde9ff18d0dc829cdc2d262c5cde604a016450a345671d07c4f11");
    XSFLIB_CHECK(Sha256Hex(big_decoded.samples) == "6651aefdcbae9cdf2764fdce2e4941921d51846efe90a2e45a43ec08fd1819a1");
}

void TestFrameSizes()
{
    using sppwav::g7221::kMaxFrameBytes;
    sppwav::g7221::Decoder decoder(46);
    const std::vector<uint8_t> short_frame(44);

    XSFLIB_CHECK(decoder.FrameBytes() == 46);
    XSFLIB_CHECK(sppwav::g7221::Decoder(kMaxFrameBytes).FrameBytes() == kMaxFrameBytes);
    XSFLIB_CHECK(xsflib::testing::Throws<std::invalid_argument>([] { sppwav::g7221::Decoder odd(45); }));
    XSFLIB_CHECK(xsflib::testing::Throws<std::invalid_argument>([] { sppwav::g7221::Decoder empty(0); }));
    XSFLIB_CHECK(xsflib::testing::Throws<std::invalid_argument>([] { sppwav::g7221::Decoder small(8); }));
    XSFLIB_CHECK(sppwav::g7221::Decoder(sppwav::g7221::kMinFrameBytes).FrameBytes() == 10);
    XSFLIB_CHECK(
        xsflib::testing::Throws<std::invalid_argument>([] { sppwav::g7221::Decoder huge(kMaxFrameBytes + 2); }));
    XSFLIB_CHECK(xsflib::testing::Throws<std::invalid_argument>([&] { decoder.DecodeFrame(short_frame); }));

    // Decode accepts whole frames only.
    XSFLIB_CHECK(sppwav::g7221::Decode({}, 46).empty());
    XSFLIB_CHECK(sppwav::g7221::Decode(std::vector<uint8_t>(92), 46).size() == 2 * sppwav::g7221::kFrameSamples);
    XSFLIB_CHECK(xsflib::testing::Throws<std::invalid_argument>([&] { sppwav::g7221::Decode(short_frame, 46); }));
    XSFLIB_CHECK(xsflib::testing::Throws<std::invalid_argument>([&] { sppwav::g7221::Decode(short_frame, 45); }));
}

} // namespace

int main(int argc, char** argv)
{
    if (const std::optional<std::filesystem::path> folder = xsflib::testing::WriteFolder(argc, argv))
    {
        return xsflib::testing::WriteFiles(
            "g7221 --write", *folder,
            {{"synthetic.frames", SyntheticFrames()}, {"rare.frames", RareFrames()}, {"big.frames", BigFrames()}});
    }

    return xsflib::testing::RunTest("g7221",
                                    []
                                    {
                                        TestSyntheticFrames();
                                        TestLevelsBelowTable();
                                        TestRarePaths();
                                        TestFrameSizes();
                                    });
}

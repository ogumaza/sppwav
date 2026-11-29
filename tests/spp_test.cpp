// SPDX-License-Identifier: MIT

// The voice pack's settings, index and clips, on files built by hand in the layouts that New Love Plus+ (CTR-P-BLPJ)
// reads.

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "xsflib/binary.h"
#include "xsflib/testing/check.h"

#include "decoded_frames.h"
#include "pack_files.h"
#include "sppwav/spp/lip_sync.h"
#include "sppwav/spp/pack.h"

namespace
{

using sppwav::testing::LipSyncFile;
using sppwav::testing::SettingsFile;
using sppwav::testing::Words;

void TestSettings()
{
    const std::vector<uint8_t> dpb = SettingsFile();

    const sppwav::spp::Settings settings = sppwav::spp::ReadSettings(dpb);

    XSFLIB_CHECK(settings.rate_steps == 23);
    XSFLIB_CHECK(settings.bandwidth_shift == 1);
    XSFLIB_CHECK(settings.channels_and_routing == 1);
    XSFLIB_CHECK(settings.word3 == 16);
    XSFLIB_CHECK(settings.BitRate() == 18400);
    XSFLIB_CHECK(settings.Bandwidth() == 14000);
    XSFLIB_CHECK(settings.Channels() == 1);
    XSFLIB_CHECK(settings.FrameBytes() == 46);
    XSFLIB_CHECK(sppwav::spp::ReadSettings(Words({23, 0, 0x101, 16})).Bandwidth() == 7000);
    XSFLIB_CHECK(sppwav::spp::ReadSettings(Words({23, 0, 0x101, 16})).Channels() == 1);
    XSFLIB_CHECK(sppwav::spp::ReadSettings(Words({23, 2, 1, 16})).Bandwidth() == 0);
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>([] { sppwav::spp::ReadSettings(Words({23, 1, 1})); }));
}

void TestIndex()
{
    const std::vector<uint8_t> index = Words({0, 46, 46, 0, 46, 92, 138, 0});

    const std::vector<sppwav::spp::Clip> clips = sppwav::spp::ReadIndex(index, 138);

    XSFLIB_REQUIRE(clips.size() == 3);
    XSFLIB_CHECK(clips[0].offset == 0 && clips[0].length == 46);
    XSFLIB_CHECK(clips[1].offset == 46 && clips[1].length == 0);
    XSFLIB_CHECK(clips[2].offset == 46 && clips[2].length == 92);
    XSFLIB_CHECK(sppwav::spp::ReadIndex(Words({0, 0}), 0).empty());
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>([] { sppwav::spp::ReadIndex({}, 0); }));
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>([] { sppwav::spp::ReadIndex(Words({0, 46, 46}), 46); }));
    XSFLIB_CHECK(
        xsflib::testing::Throws<xsflib::FormatError>([] { sppwav::spp::ReadIndex(Words({0, 46, 92, 0}), 46); }));
    XSFLIB_CHECK(
        xsflib::testing::Throws<xsflib::FormatError>([] { sppwav::spp::ReadIndex(Words({0, 46, 46, 1}), 46); }));
    XSFLIB_CHECK(
        xsflib::testing::Throws<xsflib::FormatError>([] { sppwav::spp::ReadIndex(Words({0, 92, 46, 0}), 46); }));
}

void TestClips()
{
    std::vector<uint8_t> pack(3 * 46);
    for (std::size_t i = 0; i < pack.size(); ++i)
    {
        pack[i] = static_cast<uint8_t>(i * 37 + 11);
    }

    // The samples of DecodeClip are those of a new decoder on the clip's frames in turn.
    const sppwav::spp::Settings settings = sppwav::spp::ReadSettings(SettingsFile());
    const std::vector<int16_t> expected =
        sppwav::testing::DecodeFrames(std::span<const uint8_t>(pack).subspan(46), 46).samples;

    const std::span<const uint8_t> clip = sppwav::spp::ClipBytes(pack, {.offset = 46, .length = 92});
    const std::vector<int16_t> samples = sppwav::spp::DecodeClip(clip, settings);

    XSFLIB_CHECK(clip.data() == pack.data() + 46 && clip.size() == 92);
    XSFLIB_CHECK(samples == expected);
    XSFLIB_CHECK(sppwav::spp::ClipBytes(pack, {.offset = 138, .length = 0}).empty());
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>(
        [&] { sppwav::spp::ClipBytes(pack, {.offset = 92, .length = 47}); }));
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>(
        [&] { sppwav::spp::ClipBytes(pack, {.offset = 139, .length = 0}); }));
    XSFLIB_CHECK(sppwav::spp::DecodeClip({}, settings).empty());
    XSFLIB_CHECK(
        xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::DecodeClip(clip.first(45), settings); }));
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>(
        [&] { sppwav::spp::DecodeClip(clip, sppwav::spp::ReadSettings(Words({23, 0, 1, 16}))); }));
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>(
        [&] { sppwav::spp::DecodeClip(clip, sppwav::spp::ReadSettings(Words({23, 1, 2, 16}))); }));
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>(
        [&] { sppwav::spp::DecodeClip(clip, sppwav::spp::ReadSettings(Words({0, 1, 1, 16}))); }));

    // Frames of 10 bytes to 1 MiB: bit rates of 5 and of 0x80000 steps are the first and the last that the codec
    // accepts.
    sppwav::spp::CheckSupported(sppwav::spp::ReadSettings(Words({5, 1, 1, 16})));
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>(
        [] { sppwav::spp::CheckSupported(sppwav::spp::ReadSettings(Words({4, 1, 1, 16}))); }));
    sppwav::spp::CheckSupported(sppwav::spp::ReadSettings(Words({0x80000, 1, 1, 16})));
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>(
        [] { sppwav::spp::CheckSupported(sppwav::spp::ReadSettings(Words({0x80001, 1, 1, 16}))); }));
}

// The index that WriteIndex writes reads back, and LayOutClips puts clips one after another.
void TestWriteIndex()
{
    const std::vector<uint32_t> lengths = {46, 0, 92};

    const std::vector<sppwav::spp::Clip> clips = sppwav::spp::LayOutClips(lengths);
    const std::vector<uint8_t> index = sppwav::spp::WriteIndex(clips, 138);

    XSFLIB_CHECK(index == Words({0, 46, 46, 0, 46, 92, 138, 0}));
    XSFLIB_CHECK(sppwav::spp::ReadIndex(index, 138).size() == 3);
    XSFLIB_CHECK(sppwav::spp::LayOutClips({}).empty());
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>(
        [] { sppwav::spp::LayOutClips(std::vector<uint32_t>{0xFFFFFFFFu, 1}); }));
}

// A lip-sync file of two clips of 46 and 92 bytes: a header of 16 bytes, two entries of 8, and 4 bytes of mouth shapes.
void TestLipSync()
{
    const std::vector<uint32_t> lengths = {46, 92};
    std::vector<uint8_t> lip = LipSyncFile(lengths);
    XSFLIB_REQUIRE(lip.size() == 36);

    const std::size_t count = sppwav::spp::LipSyncClipCount(lip);
    const uint32_t first_length = sppwav::spp::LipSyncLength(lip, 0);
    sppwav::spp::SetLipSyncLength(lip, 1, 0x01020304);

    XSFLIB_CHECK(count == 2);
    XSFLIB_CHECK(first_length == 15);
    XSFLIB_CHECK(sppwav::spp::LipSyncLength(lip, 1) == 0x01020304);
    XSFLIB_CHECK(lip[28] == 1 && lip[29] == 2 && lip[30] == 3 && lip[31] == 4);
    XSFLIB_CHECK(sppwav::spp::LipSyncLengthOf(46) == 15);
    XSFLIB_CHECK(sppwav::spp::LipSyncLengthOf(92) == 30);

    // The files that aren't lip-sync files.
    std::vector<uint8_t> wrong_magic = LipSyncFile(lengths);
    wrong_magic[0] = 'X';
    std::vector<uint8_t> wrong_size = LipSyncFile(lengths);
    wrong_size.push_back(0);
    std::vector<uint8_t> too_many = LipSyncFile(lengths);
    too_many[15] = 9;
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::LipSyncClipCount(wrong_magic); }));
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::LipSyncClipCount(wrong_size); }));
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::LipSyncClipCount(too_many); }));
    XSFLIB_CHECK(
        xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::LipSyncClipCount(std::span(lip).first(8)); }));
}

// EncodeClip codes whole frames and refuses what the game can't play. ImportClip keeps a clip when the samples equal
// its decode, and codes other samples.
void TestEncodeAndImport()
{
    const sppwav::spp::Settings settings = sppwav::spp::ReadSettings(SettingsFile());
    std::vector<int16_t> samples(1300);
    for (std::size_t i = 0; i < samples.size(); ++i)
    {
        samples[i] = static_cast<int16_t>((i % 50) * 400 - 10000);
    }

    const std::vector<uint8_t> clip = sppwav::spp::EncodeClip(samples, settings);
    std::vector<int16_t> decoded = sppwav::spp::DecodeClip(clip, settings);
    const sppwav::spp::ImportedClip same = sppwav::spp::ImportClip(clip, decoded, settings);
    decoded[700] = static_cast<int16_t>(decoded[700] + 1);
    const sppwav::spp::ImportedClip changed = sppwav::spp::ImportClip(clip, decoded, settings);
    const sppwav::spp::ImportedClip shorter = sppwav::spp::ImportClip(clip, std::span(decoded).first(1280), settings);

    XSFLIB_CHECK(clip.size() == 3 * 46);
    XSFLIB_CHECK(decoded.size() == 3 * 640);
    XSFLIB_CHECK(same.kept && same.bytes == clip);
    XSFLIB_CHECK(!changed.kept && changed.bytes == sppwav::spp::EncodeClip(decoded, settings));
    XSFLIB_CHECK(!shorter.kept && shorter.bytes.size() == 2 * 46);
    XSFLIB_CHECK(sppwav::spp::ImportClip({}, {}, settings).kept);

    // The longest clip that the game loads: 8,548 frames.
    const std::vector<int16_t> longest(8548 * 640);
    const std::vector<int16_t> too_long(8548 * 640 + 1);
    XSFLIB_CHECK(sppwav::spp::EncodeClip(longest, settings).size() == 8548 * 46);
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::EncodeClip(too_long, settings); }));
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::EncodeClip({}, settings); }));
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>(
        [&] { sppwav::spp::EncodeClip(samples, sppwav::spp::ReadSettings(Words({23, 0, 1, 16}))); }));
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::ImportClip(clip, {}, settings); }));
}

} // namespace

int main()
{
    return xsflib::testing::RunTest("spp",
                                    []
                                    {
                                        TestSettings();
                                        TestIndex();
                                        TestClips();
                                        TestWriteIndex();
                                        TestLipSync();
                                        TestEncodeAndImport();
                                    });
}

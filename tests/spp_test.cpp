// SPDX-License-Identifier: MIT

// The voice pack's settings, index and clips, on files built by hand in the layouts that New Love Plus+ (CTR-P-BLPJ)
// and Love Plus+ for the Nintendo DS (NTR-BOXJ) read.

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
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
    const sppwav::spp::Form form = sppwav::testing::Form3ds();
    const std::vector<uint8_t> index = Words({0, 46, 46, 0, 46, 92, 138, 0});

    const std::vector<sppwav::spp::Clip> clips = sppwav::spp::ReadIndex(index, 138, form).clips;

    XSFLIB_REQUIRE(clips.size() == 3);
    XSFLIB_CHECK(clips[0].offset == 0 && clips[0].length == 46);
    XSFLIB_CHECK(clips[1].offset == 46 && clips[1].length == 0);
    XSFLIB_CHECK(clips[2].offset == 46 && clips[2].length == 92);
    XSFLIB_CHECK(sppwav::spp::ReadIndex(Words({0, 0}), 0, form).clips.empty());
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::ReadIndex({}, 0, form); }));
    XSFLIB_CHECK(
        xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::ReadIndex(Words({0, 46, 46}), 46, form); }));
    XSFLIB_CHECK(
        xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::ReadIndex(Words({0, 46, 92, 0}), 46, form); }));
    XSFLIB_CHECK(
        xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::ReadIndex(Words({0, 46, 46, 1}), 46, form); }));
    XSFLIB_CHECK(
        xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::ReadIndex(Words({0, 92, 46, 0}), 46, form); }));

    // A clip whose end is the pack's size only in 32 bits.
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>(
        [&] { sppwav::spp::ReadIndex(Words({0xffffffd2, 92, 46, 0}), 46, form); }));
}

void TestClips()
{
    std::vector<uint8_t> pack(3 * 46);
    for (std::size_t i = 0; i < pack.size(); ++i)
    {
        pack[i] = static_cast<uint8_t>(i * 37 + 11);
    }

    // The samples of DecodeClip are those of a new decoder on the clip's frames in turn.
    const sppwav::spp::Form form = sppwav::testing::Form3ds();
    const std::vector<int16_t> expected =
        sppwav::testing::DecodeFrames(std::span<const uint8_t>(pack).subspan(46), 46, sppwav::g7221::kNewLovePlusPlus)
            .samples;

    const std::span<const uint8_t> clip = sppwav::spp::ClipBytes(pack, {.offset = 46, .length = 92});
    const std::vector<int16_t> samples = sppwav::spp::DecodeClip(clip, form);

    XSFLIB_CHECK(clip.data() == pack.data() + 46 && clip.size() == 92);
    XSFLIB_CHECK(samples == expected);
    XSFLIB_CHECK(sppwav::spp::ClipBytes(pack, {.offset = 138, .length = 0}).empty());
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>(
        [&] { sppwav::spp::ClipBytes(pack, {.offset = 92, .length = 47}); }));
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>(
        [&] { sppwav::spp::ClipBytes(pack, {.offset = 139, .length = 0}); }));
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>(
        [&] { sppwav::spp::ClipBytes(pack, {.offset = 0xffffffff, .length = 47}); }));
    XSFLIB_CHECK(sppwav::spp::DecodeClip({}, form).empty());
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::DecodeClip(clip.first(45), form); }));

    // The settings of another mode.
    for (const std::vector<uint8_t>& dpb : {Words({23, 0, 1, 16}), Words({23, 1, 2, 16}), Words({0, 1, 1, 16})})
    {
        XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>(
            [&dpb] { sppwav::spp::FormOf(sppwav::spp::ReadSettings(dpb)); }));
    }

    // Frames of 10 bytes to 1 MiB: bit rates of 5 and of 0x80000 steps are the first and the last that the codec
    // accepts.
    XSFLIB_CHECK(sppwav::spp::FormOf(sppwav::spp::ReadSettings(Words({5, 1, 1, 16}))).frame_bytes == 10);
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>(
        [] { sppwav::spp::FormOf(sppwav::spp::ReadSettings(Words({4, 1, 1, 16}))); }));
    XSFLIB_CHECK(sppwav::spp::FormOf(sppwav::spp::ReadSettings(Words({0x80000, 1, 1, 16}))).frame_bytes == 1 << 20);
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>(
        [] { sppwav::spp::FormOf(sppwav::spp::ReadSettings(Words({0x80001, 1, 1, 16}))); }));
}

// The index that WriteIndex writes reads back, and LayOutClips puts clips one after another.
void TestWriteIndex()
{
    const sppwav::spp::Form form = sppwav::testing::Form3ds();
    const std::vector<uint32_t> lengths = {46, 0, 92};

    const std::vector<sppwav::spp::Clip> clips = sppwav::spp::LayOutClips(lengths, form);
    const std::vector<uint8_t> index = sppwav::spp::WriteIndex({.clips = clips}, 138, form);

    XSFLIB_CHECK(index == Words({0, 46, 46, 0, 46, 92, 138, 0}));
    XSFLIB_CHECK(sppwav::spp::ReadIndex(index, 138, form).clips.size() == 3);
    XSFLIB_CHECK(sppwav::spp::LayOutClips({}, form).empty());
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>(
        [&] { sppwav::spp::LayOutClips(std::vector<uint32_t>{0xFFFFFFFFu, 1}, form); }));
}

// The index of a DS pack: in samples, 16 to a byte, with no end mark.
void TestDsIndex()
{
    using sppwav::spp::kDsForm;
    const std::vector<uint8_t> index = Words({0, 640, 640, 1280, 0x12345678, 0});

    const sppwav::spp::Index read = sppwav::spp::ReadIndex(index, 120, kDsForm);

    // Two clips, and a pair of length 0 that is none.
    XSFLIB_REQUIRE(read.clips.size() == 2);
    XSFLIB_CHECK(read.clips[0].offset == 0 && read.clips[0].length == 40);
    XSFLIB_CHECK(read.clips[1].offset == 40 && read.clips[1].length == 80);
    XSFLIB_CHECK(read.trailing_pairs == Words({0x12345678, 0}));
    XSFLIB_CHECK(sppwav::spp::WriteIndex(read, 120, kDsForm) == index);

    // No such pair, two of them, and nothing else. A pair of length 0 before a clip is a clip.
    const std::vector<std::pair<std::vector<uint8_t>, uint64_t>> others = {
        {Words({0, 640}), 40},
        {Words({0, 640, 7, 0, 9, 0}), 40},
        {Words({3, 0}), 0},
        {Words({0, 640, 640, 0, 640, 640}), 80},
    };
    for (const auto& [other, pack_size] : others)
    {
        XSFLIB_CHECK(sppwav::spp::WriteIndex(sppwav::spp::ReadIndex(other, pack_size, kDsForm), pack_size, kDsForm) ==
                     other);
    }

    XSFLIB_CHECK(sppwav::spp::ReadIndex(Words({0, 640}), 40, kDsForm).trailing_pairs.empty());
    XSFLIB_CHECK(sppwav::spp::ReadIndex(Words({0, 640, 7, 0, 9, 0}), 40, kDsForm).clips.size() == 1);
    XSFLIB_CHECK(sppwav::spp::ReadIndex(Words({3, 0}), 0, kDsForm).clips.empty());
    XSFLIB_CHECK(sppwav::spp::ReadIndex(Words({0, 640, 640, 0, 640, 640}), 80, kDsForm).clips.size() == 3);

    // No whole pairs, and an offset and a length that are no whole bytes. Apart from that, each index but the empty one
    // fits its pack.
    const std::string part_of_byte =
        "clip 0 isn't a whole number of bytes: the index gives its offset and its length in samples, 16 to a byte";
    const std::vector<std::pair<std::vector<uint8_t>, std::string>> refused = {
        {Words({}), "the index has 0 bytes, not a whole number of 8-byte entries"},
        {Words({0, 640, 640}), "the index has 12 bytes, not a whole number of 8-byte entries"},
        {Words({8, 640}), part_of_byte},
        {Words({0, 648}), part_of_byte},
    };
    for (const auto& [bytes, message] : refused)
    {
        XSFLIB_CHECK(xsflib::testing::ErrorOf<xsflib::FormatError>(
                         [&] { sppwav::spp::ReadIndex(bytes, 40, kDsForm); }) == message);
    }
}

// The highest end of the clips of a DS index must be the size of the pack. Otherwise, the index is of another pack.
void TestDsIndexOfAnotherPack()
{
    using sppwav::spp::kDsForm;
    const auto error = [](const std::vector<uint8_t>& index, uint64_t pack_size)
    {
        const auto read = [&index, pack_size]
        {
            sppwav::spp::ReadIndex(index, pack_size, kDsForm);
        };

        return xsflib::testing::ErrorOf<xsflib::FormatError>(read);
    };

    // A pack of the right size, one that is a byte or a frame too long, and one that is too short.
    const std::vector<uint8_t> index = Words({0, 640, 640, 1280});
    const std::string ends_at_120 = "the index is of another pack: its clips end at byte 120, and this pack has ";
    XSFLIB_CHECK(sppwav::spp::ReadIndex(index, 120, kDsForm).clips.size() == 2);
    XSFLIB_CHECK(error(index, 121) == ends_at_120 + "121 bytes");
    XSFLIB_CHECK(error(index, 160) == ends_at_120 + "160 bytes");
    XSFLIB_CHECK(error(index, 119) == ends_at_120 + "119 bytes");
    XSFLIB_CHECK(error(index, 80) == ends_at_120 + "80 bytes");

    // A size that is the same only in 32 bits.
    XSFLIB_CHECK(error(index, 0x100000078) == ends_at_120 + "4294967416 bytes");

    // The clips in another order: the highest end counts, not the end of the last clip.
    XSFLIB_CHECK(sppwav::spp::ReadIndex(Words({640, 1280, 0, 640}), 120, kDsForm).clips.size() == 2);
    XSFLIB_CHECK(error(Words({640, 1280, 0, 640}), 40) == ends_at_120 + "40 bytes");

    // The offset of a pair of length 0 at the end is no end of a clip.
    XSFLIB_CHECK(error(Words({0, 640, 640, 1280, 2560, 0}), 160) == ends_at_120 + "160 bytes");

    // An index without clips is of an empty pack.
    XSFLIB_CHECK(error(Words({0, 0}), 40) ==
                 "the index is of another pack: its clips end at byte 0, and this pack has 40 bytes");

    // The 3DS form reports a clip that runs past the end by its number, and requires no clip at the pack's end.
    const sppwav::spp::Form form = sppwav::testing::Form3ds();
    XSFLIB_CHECK(xsflib::testing::ErrorOf<xsflib::FormatError>(
                     [&] { sppwav::spp::ReadIndex(Words({0, 46, 46, 92, 92, 0}), 92, form); }) ==
                 "clip 1 runs past the end of the pack");
    XSFLIB_CHECK(xsflib::testing::ErrorOf<xsflib::FormatError>(
                     [&] { sppwav::spp::ReadIndex(Words({0, 46, 92, 0}), 138, form); }) ==
                 "the index is of another pack: it doesn't end with this pack's size (138 bytes) and 0");
    XSFLIB_CHECK(sppwav::spp::ReadIndex(Words({0, 46, 92, 0}), 92, form).clips.size() == 1);
}

// The clips of a DS pack laid out with a longer clip, and the size that the index has no room for: 2^32 samples.
void TestDsLayout()
{
    using sppwav::spp::kDsForm;
    const std::vector<uint32_t> lengths = {120, 80};

    const std::vector<sppwav::spp::Clip> clips = sppwav::spp::LayOutClips(lengths, kDsForm);
    const std::vector<uint8_t> index =
        sppwav::spp::WriteIndex({.clips = clips, .trailing_pairs = Words({5, 0})}, 200, kDsForm);

    XSFLIB_CHECK(index == Words({0, 1920, 1920, 1280, 5, 0}));
    const std::vector<uint32_t> largest = {0x8000000, 0x8000000 - 16};
    const std::vector<uint32_t> too_large = {0x8000000, 0x8000000};
    XSFLIB_CHECK(sppwav::spp::LayOutClips(largest, kDsForm).size() == 2);
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::LayOutClips(too_large, kDsForm); }));
}

// The clips of a DS pack: whole frames of 40 bytes, at least 2 and at most 1,640 frames for an import. A clip of 1
// frame that hasn't changed keeps its bytes.
void TestDsClips()
{
    using sppwav::spp::kDsForm;
    const std::vector<int16_t> samples(1300, 1000);

    const std::vector<uint8_t> clip = sppwav::spp::EncodeClip(samples, kDsForm);
    const std::vector<int16_t> decoded = sppwav::spp::DecodeClip(clip, kDsForm);
    const sppwav::spp::ImportedClip same = sppwav::spp::ImportClip(clip, decoded, kDsForm);

    XSFLIB_CHECK(clip.size() == 3 * 40);
    XSFLIB_CHECK(decoded.size() == 3 * 640);
    XSFLIB_CHECK(same.kept && same.bytes == clip);
    XSFLIB_CHECK(!sppwav::spp::ImportClip(clip, samples, kDsForm).kept);
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>(
        [&] { sppwav::spp::DecodeClip(std::span(clip).first(41), kDsForm); }));

    const std::vector<int16_t> one_frame(640, 1000);
    const std::vector<int16_t> two_frames(641, 1000);
    const std::vector<uint8_t> short_clip(clip.begin(), clip.begin() + 40);
    const std::vector<int16_t> short_decode = sppwav::spp::DecodeClip(short_clip, kDsForm);
    const sppwav::spp::ImportedClip same_short = sppwav::spp::ImportClip(short_clip, short_decode, kDsForm);
    XSFLIB_CHECK(same_short.kept && same_short.bytes == short_clip);
    XSFLIB_CHECK(sppwav::spp::ImportClip(short_clip, two_frames, kDsForm).bytes.size() == 2 * 40);
    XSFLIB_CHECK(xsflib::testing::ErrorOf<xsflib::FormatError>(
                     [&] { sppwav::spp::ImportClip(short_clip, one_frame, kDsForm); }) ==
                 "too short: the game can play part of another clip after it. Add silence up to 1280 samples.");

    const std::vector<int16_t> longest(1640 * 640);
    const std::vector<int16_t> too_long(1640 * 640 + 1);
    XSFLIB_CHECK(sppwav::spp::EncodeClip(longest, kDsForm).size() == 1640 * 40);
    XSFLIB_CHECK(xsflib::testing::ErrorOf<xsflib::FormatError>([&] { sppwav::spp::EncodeClip(too_long, kDsForm); }) ==
                 "32.08 s of samples, more than the 32.07 s that the game plays in a clip");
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
    std::vector<uint8_t> longer_magic = LipSyncFile(lengths);
    longer_magic[7] = '2';
    std::vector<uint8_t> wrong_size = LipSyncFile(lengths);
    wrong_size.push_back(0);
    std::vector<uint8_t> too_many = LipSyncFile(lengths);
    too_many[15] = 9;
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::LipSyncClipCount(wrong_magic); }));
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::LipSyncClipCount(longer_magic); }));
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::LipSyncClipCount(wrong_size); }));
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::LipSyncClipCount(too_many); }));
    XSFLIB_CHECK(
        xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::LipSyncClipCount(std::span(lip).first(8)); }));
}

// EncodeClip codes whole frames and refuses what the game can't play. ImportClip keeps a clip when the samples equal
// its decode, and codes other samples. It codes any samples for a clip that isn't whole frames: 320 samples for a clip
// of 23 bytes too.
void TestEncodeAndImport()
{
    const sppwav::spp::Form form = sppwav::testing::Form3ds();
    std::vector<int16_t> samples(1300);
    for (std::size_t i = 0; i < samples.size(); ++i)
    {
        samples[i] = static_cast<int16_t>((i % 50) * 400 - 10000);
    }

    const std::vector<uint8_t> clip = sppwav::spp::EncodeClip(samples, form);
    std::vector<int16_t> decoded = sppwav::spp::DecodeClip(clip, form);
    const sppwav::spp::ImportedClip same = sppwav::spp::ImportClip(clip, decoded, form);
    decoded[700] = static_cast<int16_t>(decoded[700] + 1);
    const sppwav::spp::ImportedClip changed = sppwav::spp::ImportClip(clip, decoded, form);
    const sppwav::spp::ImportedClip shorter = sppwav::spp::ImportClip(clip, std::span(decoded).first(1280), form);

    XSFLIB_CHECK(clip.size() == 3 * 46);
    XSFLIB_CHECK(decoded.size() == 3 * 640);
    XSFLIB_CHECK(same.kept && same.bytes == clip);
    XSFLIB_CHECK(!changed.kept && changed.bytes == sppwav::spp::EncodeClip(decoded, form));
    XSFLIB_CHECK(!shorter.kept && shorter.bytes.size() == 2 * 46);
    XSFLIB_CHECK(sppwav::spp::ImportClip({}, {}, form).kept);
    XSFLIB_CHECK(sppwav::spp::ImportClip(std::span(clip).first(23), std::span(decoded).first(320), form).bytes.size() ==
                 46);

    // The longest clip that the game loads: 8,548 frames.
    const std::vector<int16_t> longest(8548 * 640);
    const std::vector<int16_t> too_long(8548 * 640 + 1);
    XSFLIB_CHECK(sppwav::spp::EncodeClip(longest, form).size() == 8548 * 46);
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::EncodeClip(too_long, form); }));
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::EncodeClip({}, form); }));
    XSFLIB_CHECK(xsflib::testing::Throws<xsflib::FormatError>([&] { sppwav::spp::ImportClip(clip, {}, form); }));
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
                                        TestDsIndex();
                                        TestDsIndexOfAnotherPack();
                                        TestDsLayout();
                                        TestDsClips();
                                        TestLipSync();
                                        TestEncodeAndImport();
                                    });
}

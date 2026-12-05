// SPDX-License-Identifier: MIT

// The export and the import of two small packs that the test builds: three clips coded from the encoder's test signal.
// One pack has an index, settings and a lip-sync file in the layouts that New Love Plus+ (CTR-P-BLPJ) reads. The other
// has the index that Love Plus+ for the Nintendo DS (NTR-BOXJ) reads.
//
//     sppwav_tool_test                   runs the tests
//     sppwav_tool_test --write <folder>  empties <folder> and writes the files of the sppwav_cli tests into it: the
//                                        small packs, two packs whose clips aren't whole frames, folders of WAV
//                                        files that the import refuses, folders of scripts, and lists of clips

#include "tool.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "xsflib/bytes.h"
#include "xsflib/files.h"
#include "xsflib/testing/check.h"
#include "xsflib/testing/files.h"
#include "xsflib/testing/temp_folder.h"
#include "xsflib/testing/write_mode.h"
#include "xsflib/wav.h"

#include "pack_files.h"
#include "script_files.h"
#include "sppwav/g7221/encoder.h"
#include "sppwav/spp/lip_sync.h"
#include "sppwav/spp/pack.h"
#include "test_signals.h"

namespace
{

namespace fs = std::filesystem;

using xsflib::testing::ReadTestFile;

// The sample rate of the WAV files of both forms.
constexpr uint32_t kWavRate = 32728;

const sppwav::spp::Form form = sppwav::testing::Form3ds();

// The clips of the small pack: the voice of the test signal, its noise and square wave, and a frame of silence.
std::vector<std::vector<int16_t>> SmallPackClips()
{
    const std::vector<int16_t> signal = sppwav::testing::TestSignal();

    return {
        std::vector<int16_t>(signal.begin(), signal.begin() + 3200),
        std::vector<int16_t>(signal.begin() + sppwav::testing::kSilenceEnd, signal.end()),
        std::vector<int16_t>(640),
    };
}

// The clips of the small pack in `pack_form`, one after another, and the length of each.
struct SmallPack
{
    std::vector<uint8_t> bytes;
    std::vector<uint32_t> lengths;
};

SmallPack EncodeSmallPack(const sppwav::spp::Form& pack_form)
{
    SmallPack pack;
    for (const std::vector<int16_t>& samples : SmallPackClips())
    {
        const std::vector<uint8_t> clip = sppwav::g7221::Encode(samples, pack_form.frame_bytes, *pack_form.arithmetic);
        pack.bytes.insert(pack.bytes.end(), clip.begin(), clip.end());
        pack.lengths.push_back(static_cast<uint32_t>(clip.size()));
    }

    return pack;
}

// Writes the small pack of the DS form into `folder`: DsVoice.spp and dsvoice.vtb (the name of the index in another
// case), with a pair of length 0 at the end of the index.
void WriteSmallDsPack(const fs::path& folder)
{
    using sppwav::spp::kDsForm;
    const SmallPack pack = EncodeSmallPack(kDsForm);
    const sppwav::spp::Index index = {.clips = sppwav::spp::LayOutClips(pack.lengths, kDsForm),
                                      .trailing_pairs = sppwav::testing::Words({0x12345678, 0})};

    fs::create_directories(folder);
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "DsVoice.spp", pack.bytes));
    XSFLIB_REQUIRE(
        !xsflib::WriteFile(folder / "dsvoice.vtb", sppwav::spp::WriteIndex(index, pack.bytes.size(), kDsForm)));
}

// Writes the small pack of the 3DS form into `folder`: Voice.spp, voice.bin (the name of the index in another case, as
// in the game), Voice.dpb and Voice.lip.
void WriteSmallPack(const fs::path& folder)
{
    const auto [pack, lengths] = EncodeSmallPack(form);
    const std::vector<sppwav::spp::Clip> clips = sppwav::spp::LayOutClips(lengths, form);

    fs::create_directories(folder);
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "Voice.spp", pack));
    XSFLIB_REQUIRE(
        !xsflib::WriteFile(folder / "voice.bin", sppwav::spp::WriteIndex({.clips = clips}, pack.size(), form)));
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "Voice.dpb", sppwav::testing::SettingsFile()));
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "Voice.lip", sppwav::testing::LipSyncFile(lengths)));
}

// The lines of a/one.dbin2 of WriteScripts.
std::vector<sppwav::testing::ScriptLine> OneLines()
{
    return {{.parts = {0x4000, 0x0001}, .voices = {{2, 0}, {0, 100}}}, {.parts = {2}, .voices = {{2, 0}, {3, 0}}}};
}

// a/one.dbin2 of WriteScripts, with the text of its line 1.
std::vector<uint8_t> OneScript(std::string_view last)
{
    return sppwav::testing::BuildScript({sppwav::testing::BuildBlock(OneLines(), {"Voice", "Both", last})});
}

// The list of clips of the small pack and the scripts of WriteScripts, with the text of a/one.dbin2's line 1.
std::string ListOfClips(std::string_view last)
{
    return "clip\tscript\tline\ttext\n"
           "0\tTWO.DBIN2\t0\tTwo\\nrows\n"
           "0\ta/one.dbin2\t0\tBoth\n"
           "1\t\t\t\n"
           "2\ta/one.dbin2\t0\tBoth\n"
           "2\ta/one.dbin2\t1\t" +
           std::string(last) + "\n";
}

// Writes two folders of scripts for the small pack into `folder`. `scripts` has a/one.dbin2 and TWO.DBIN2, whose lines
// play the clips 0 and 2, a file of another kind, and ._one.dbin2, a file of the kind that macOS keeps beside a file on
// a drive without extended attributes. `broken_scripts` has the first of them and a file that isn't a script. `lists`
// has the lists of clips of the sppwav_cli tests: unchanged, with a changed line, with a first row that isn't the names
// of the columns, and with a row of five columns. `lists/expected` has the script that the changed list gives.
// `lists/layered` has a copy of the scripts, as a folder of files that replace the game's files has.
void WriteScripts(const fs::path& folder)
{
    const std::vector<uint8_t> one = OneScript("Last");
    const std::vector<uint8_t> two = sppwav::testing::BuildScript(
        {sppwav::testing::BuildBlock({{.parts = {0}, .voices = {{0, 0}}}}, {"Two\nrows"})});
    const fs::path scripts = folder / "scripts";
    const fs::path broken = folder / "broken_scripts";
    const fs::path lists = folder / "lists";
    const auto write_text = [](const fs::path& file, const std::string& text)
    {
        XSFLIB_REQUIRE(!xsflib::WriteFile(file, std::vector<uint8_t>(text.begin(), text.end())));
    };

    fs::create_directories(scripts / "a");
    fs::create_directories(broken);
    fs::create_directories(lists / "expected" / "a");
    fs::create_directories(lists / "layered" / "a");
    XSFLIB_REQUIRE(!xsflib::WriteFile(scripts / "a" / "one.dbin2", one));
    XSFLIB_REQUIRE(!xsflib::WriteFile(scripts / "a" / "one.sbin2", std::vector<uint8_t>(16)));
    XSFLIB_REQUIRE(!xsflib::WriteFile(scripts / "a" / "._one.dbin2", std::vector<uint8_t>(82)));
    XSFLIB_REQUIRE(!xsflib::WriteFile(scripts / "TWO.DBIN2", two));
    XSFLIB_REQUIRE(!xsflib::WriteFile(broken / "one.dbin2", one));
    XSFLIB_REQUIRE(!xsflib::WriteFile(broken / "bad.dbin2", std::vector<uint8_t>(16)));
    write_text(lists / "unchanged.tsv", ListOfClips("Last"));
    write_text(lists / "edited.tsv", ListOfClips("Last, edited"));
    write_text(lists / "bad_header.tsv", "clip,script,line,text\n");
    write_text(lists / "bad_row.tsv", "clip\tscript\tline\ttext\n2\ta/one.dbin2\t1\tLast\textra\n");
    XSFLIB_REQUIRE(!xsflib::WriteFile(lists / "expected" / "a" / "one.dbin2", OneScript("Last, edited")));
    XSFLIB_REQUIRE(!xsflib::WriteFile(lists / "layered" / "a" / "one.dbin2", one));
    XSFLIB_REQUIRE(!xsflib::WriteFile(lists / "layered" / "TWO.DBIN2", two));
}

sppwav::tool::Options Options()
{
    return {.threads = 2};
}

// A WAV file: a header of `format`, `channels`, `rate` and `bits`, then the bytes `samples`.
std::vector<uint8_t> WavWithHeader(uint16_t format, uint16_t channels, uint32_t rate, uint16_t bits,
                                   const std::vector<uint8_t>& samples)
{
    const std::array<uint8_t, 44> header =
        xsflib::WavHeader(format, channels, rate, bits, static_cast<uint32_t>(samples.size()));
    std::vector<uint8_t> file(header.begin(), header.end());
    file.insert(file.end(), samples.begin(), samples.end());

    return file;
}

// Writes the pack `name` of the 3DS form into `folder`, with its index and its settings. Each of its `count` clips has
// 45 bytes, with frames of 46 bytes: the export of each clip fails.
void WriteBrokenPack(const fs::path& folder, const std::string& name, std::size_t count)
{
    const std::vector<uint32_t> lengths(count, 45);
    const std::vector<sppwav::spp::Clip> clips = sppwav::spp::LayOutClips(lengths, form);
    const std::vector<uint8_t> pack(count * 45);

    fs::create_directories(folder);
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / (name + ".spp"), pack));
    XSFLIB_REQUIRE(
        !xsflib::WriteFile(folder / (name + ".bin"), sppwav::spp::WriteIndex({.clips = clips}, pack.size(), form)));
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / (name + ".dpb"), sppwav::testing::SettingsFile()));
}

// Writes two folders of one WAV file for clip 1 into `folder`, both at 32,000 Hz, the rate of the files that sppwav
// 0.1.0 exported: old_rate with a 16-bit mono file, and old_rate_stereo with a 16-bit stereo file. old_rate also has
// ._1.wav, a file of the kind that macOS keeps beside 1.wav on a drive without extended attributes.
void WriteOldRateFolders(const fs::path& folder)
{
    const std::vector<uint8_t> samples(4 * 640);

    fs::create_directories(folder / "old_rate");
    fs::create_directories(folder / "old_rate_stereo");
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "old_rate" / "._1.wav", std::vector<uint8_t>(82)));
    XSFLIB_REQUIRE(
        !xsflib::WriteFile(folder / "old_rate" / "1.wav", WavWithHeader(xsflib::kWavPcm, 1, 32000, 16, samples)));
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "old_rate_stereo" / "1.wav",
                                      WavWithHeader(xsflib::kWavPcm, 2, 32000, 16, samples)));
}

// Exports the pack `pack_name` of `pack_form` in `folder`, with the index `index_name`, and imports the unchanged
// export. The export writes the decode of each clip. The import writes the pack's `files` as they were, byte for byte,
// and no other file. The new pack exports like the first.
void CheckRoundTrip(const fs::path& folder, const std::string& pack_name, const std::string& index_name,
                    const sppwav::spp::Form& pack_form, const std::vector<std::string>& files)
{
    const std::vector<uint8_t> pack = ReadTestFile(folder / (pack_name + ".spp"));
    const std::vector<sppwav::spp::Clip> clips =
        sppwav::spp::ReadIndex(ReadTestFile(folder / index_name), pack.size(), pack_form).clips;
    const fs::path wavs = folder / (pack_name + "_sppwav");
    const fs::path new_folder = folder / (pack_name + "_sppwav_pack");

    const int exported = sppwav::tool::ExportPack(folder / (pack_name + ".spp"), Options());
    const int imported = sppwav::tool::ImportFolder(wavs, Options());

    XSFLIB_REQUIRE(exported == 0 && imported == 0);
    XSFLIB_REQUIRE(clips.size() == 3);
    XSFLIB_CHECK(static_cast<std::size_t>(
                     std::distance(fs::directory_iterator(new_folder), fs::directory_iterator())) == files.size());
    for (const std::string& name : files)
    {
        XSFLIB_CHECK(ReadTestFile(new_folder / name) == ReadTestFile(folder / name));
    }

    XSFLIB_CHECK(sppwav::tool::ExportPack(new_folder / (pack_name + ".spp"), Options()) == 0);
    for (std::size_t i = 0; i < clips.size(); ++i)
    {
        const std::string name = std::to_string(i) + ".wav";
        const std::vector<int16_t> samples = sppwav::spp::DecodeClip(sppwav::spp::ClipBytes(pack, clips[i]), pack_form);
        XSFLIB_CHECK(ReadTestFile(wavs / name) == xsflib::WavFile(samples, 1, kWavRate));
        XSFLIB_CHECK(ReadTestFile(new_folder / (pack_name + "_sppwav") / name) == ReadTestFile(wavs / name));
    }
}

// The round trip of a 3DS pack: the pack, the index, the settings and the lip-sync file stay as they were.
void TestRoundTrip()
{
    const xsflib::testing::TempFolder temp("sppwav_round_trip");
    WriteSmallPack(temp.Path());
    CheckRoundTrip(temp.Path(), "Voice", "voice.bin", form, {"Voice.spp", "voice.bin", "Voice.dpb", "Voice.lip"});
}

// The round trip of a DS pack: the pack and the index stay as they were. A clip of another length changes its pair of
// the index and the offsets after it, and the pair of length 0 stays. There's no lip-sync file to read or to write, and
// --lip is ignored.
void TestDsPack()
{
    using sppwav::spp::kDsForm;
    const xsflib::testing::TempFolder temp("sppwav_ds_pack");
    WriteSmallDsPack(temp.Path());
    CheckRoundTrip(temp.Path(), "DsVoice", "dsvoice.vtb", kDsForm, {"DsVoice.spp", "dsvoice.vtb"});

    const std::vector<uint8_t> pack = ReadTestFile(temp.Path() / "DsVoice.spp");
    const std::vector<sppwav::spp::Clip> clips =
        sppwav::spp::ReadIndex(ReadTestFile(temp.Path() / "dsvoice.vtb"), pack.size(), kDsForm).clips;
    const fs::path folder = temp.Path() / "DsVoice_sppwav";
    const fs::path new_folder = temp.Path() / "DsVoice_sppwav_pack";
    fs::remove_all(new_folder);

    // Clip 0 becomes 3 frames, and --lip names a file that isn't there. A lip-sync file beside the pack isn't written.
    const std::vector<int16_t> samples(1300, 1000);
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "0.wav", xsflib::WavFile(samples, 1, kWavRate)));
    XSFLIB_REQUIRE(
        !xsflib::WriteFile(temp.Path() / "DsVoice.lip", sppwav::testing::LipSyncFile(std::vector<uint32_t>(3, 40))));
    sppwav::tool::Options with_lip = Options();
    with_lip.lip = temp.Path() / "missing.lip";
    XSFLIB_REQUIRE(sppwav::tool::ImportFolder(folder, with_lip) == 0);

    const std::vector<uint8_t> new_pack = ReadTestFile(new_folder / "DsVoice.spp");
    const sppwav::spp::Index new_index =
        sppwav::spp::ReadIndex(ReadTestFile(new_folder / "dsvoice.vtb"), new_pack.size(), kDsForm);
    XSFLIB_REQUIRE(new_index.clips.size() == 3);
    XSFLIB_CHECK(new_index.clips[0].offset == 0 && new_index.clips[0].length == 3 * 40);
    XSFLIB_CHECK(new_index.clips[1].offset == 3 * 40 && new_index.clips[1].length == clips[1].length);
    XSFLIB_CHECK(new_index.clips[2].offset == 3 * 40 + clips[1].length && new_index.clips[2].length == clips[2].length);
    XSFLIB_CHECK(new_index.trailing_pairs == sppwav::testing::Words({0x12345678, 0}));
    const std::vector<uint8_t> clip = sppwav::spp::EncodeClip(samples, kDsForm);
    XSFLIB_CHECK(std::equal(clip.begin(), clip.end(), new_pack.begin()));
    XSFLIB_CHECK(std::equal(pack.begin() + clips[1].offset, pack.end(), new_pack.begin() + 3 * 40, new_pack.end()));
    XSFLIB_CHECK(!fs::exists(new_folder / "DsVoice.lip"));

    // A WAV file at the codec's rate is refused, and so is a changed one that would make a clip of 1 frame. Nothing is
    // written.
    fs::remove_all(new_folder);
    for (const std::vector<uint8_t>& refused :
         {xsflib::WavFile(samples, 1, 32000), xsflib::WavFile(std::span(samples).first(640), 1, kWavRate)})
    {
        XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "0.wav", refused));
        XSFLIB_CHECK(sppwav::tool::ImportFolder(folder, Options()) == 1);
        XSFLIB_CHECK(!fs::exists(new_folder));
    }
}

// A DS pack beside the index of another version of it. The export and the import with --pack refuse the pack, whether
// it is longer or shorter than the clips of the index, and write nothing. The pack of the index is read.
void TestDsIndexOfAnotherPack()
{
    const xsflib::testing::TempFolder temp("sppwav_ds_other_pack");
    WriteSmallDsPack(temp.Path());
    const std::vector<uint8_t> pack = ReadTestFile(temp.Path() / "DsVoice.spp");
    const fs::path folder = temp.Path() / "mine";
    const fs::path wavs = temp.Path() / "DsVoice_sppwav";
    const fs::path output = temp.Path() / "mine_pack";
    fs::create_directories(folder);
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "0.wav", xsflib::WavFile(std::vector<int16_t>(1280, 100), 1, kWavRate)));
    sppwav::tool::Options with_pack = Options();
    with_pack.pack = temp.Path() / "DsVoice.spp";

    for (const std::size_t size : {pack.size() + 40, pack.size() - 40})
    {
        std::vector<uint8_t> other = pack;
        other.resize(size);
        XSFLIB_REQUIRE(!xsflib::WriteFile(with_pack.pack, other));
        const std::string message = "the index is of another pack: its clips end at byte " +
                                    std::to_string(pack.size()) + ", and this pack has " + std::to_string(size) +
                                    " bytes";

        const std::string export_error =
            xsflib::testing::ErrorOf<std::runtime_error>([&] { sppwav::tool::ExportPack(with_pack.pack, Options()); });
        const std::string import_error =
            xsflib::testing::ErrorOf<std::runtime_error>([&] { sppwav::tool::ImportFolder(folder, with_pack); });

        XSFLIB_CHECK(export_error == message);
        XSFLIB_CHECK(import_error == "DsVoice.spp: " + message);
        XSFLIB_CHECK(!fs::exists(wavs) && !fs::exists(output));
    }

    XSFLIB_REQUIRE(!xsflib::WriteFile(with_pack.pack, pack));
    XSFLIB_CHECK(sppwav::tool::ExportPack(with_pack.pack, Options()) == 0);
    XSFLIB_CHECK(sppwav::tool::ImportFolder(folder, with_pack) == 0);
    XSFLIB_CHECK(fs::exists(wavs / "0.wav") && fs::exists(output / "DsVoice.spp"));
}

// The files beside a pack select its form. One of the two files of a 3DS pack beside a DS pack doesn't change the form.
void TestForms()
{
    const xsflib::testing::TempFolder temp("sppwav_forms");
    WriteSmallPack(temp.Path());
    WriteSmallDsPack(temp.Path());
    const auto export_error = [&temp](const fs::path& file)
    {
        return xsflib::testing::ErrorOf<std::runtime_error>(
            [&] { sppwav::tool::ExportPack(temp.Path() / file, Options()); });
    };

    XSFLIB_CHECK(export_error("dsvoice.vtb") == "this is the index of a pack. Give the pack itself (.spp).");
    XSFLIB_CHECK(export_error("Voice.dpb") == "this is the settings file of a pack. Give the pack itself (.spp).");
    for (const auto& [from, to] : {std::pair("voice.bin", "dsvoice.bin"), std::pair("Voice.dpb", "DsVoice.dpb")})
    {
        fs::copy_file(temp.Path() / from, temp.Path() / to);
        const sppwav::tool::Pack ds_pack = sppwav::tool::ReadPack(temp.Path() / "DsVoice.spp");
        XSFLIB_CHECK(!ds_pack.files.settings && ds_pack.files.index.filename() == "dsvoice.vtb");
        fs::remove(temp.Path() / to);
    }

    fs::copy_file(temp.Path() / "dsvoice.vtb", temp.Path() / "voice.VTB");
    XSFLIB_CHECK(export_error("Voice.spp") ==
                 "voice.VTB, the index of a DS pack, and voice.bin, the index of a 3DS pack, are both beside the pack. "
                 "Keep only the pack's index.");
    fs::remove(temp.Path() / "voice.VTB");
    fs::remove(temp.Path() / "Voice.dpb");
    XSFLIB_CHECK(export_error("Voice.spp") == "the pack's settings (Voice.dpb) must be beside it, with its name.");
    fs::remove(temp.Path() / "voice.bin");
    XSFLIB_CHECK(
        export_error("Voice.spp") ==
        "the pack's index (Voice.bin) and settings (Voice.dpb), or the index of a DS pack (Voice.vtb), must be "
        "beside it, with its name.");
}

// A changed clip is coded again. The clips after it move, and the new length of the clip is written to the lip-sync
// file.
void TestChangedClip()
{
    const xsflib::testing::TempFolder temp("sppwav_changed_clip");
    WriteSmallPack(temp.Path());
    const std::vector<uint8_t> pack = ReadTestFile(temp.Path() / "Voice.spp");

    // The lip-sync file has a length for clip 0 that sppwav wouldn't write. The import leaves it.
    std::vector<uint8_t> lip = ReadTestFile(temp.Path() / "Voice.lip");
    sppwav::spp::SetLipSyncLength(lip, 0, 7);
    XSFLIB_REQUIRE(!xsflib::WriteFile(temp.Path() / "Voice.lip", lip));
    const std::vector<sppwav::spp::Clip> clips =
        sppwav::spp::ReadIndex(ReadTestFile(temp.Path() / "voice.bin"), pack.size(), form).clips;
    XSFLIB_REQUIRE(sppwav::tool::ExportPack(temp.Path() / "Voice.spp", Options()) == 0);

    // Clip 1 becomes the voice of the test signal, 2,000 samples longer than clip 0. Clips 0 and 2 aren't imported.
    std::vector<int16_t> samples = sppwav::testing::TestSignal();
    samples.resize(5200);
    const fs::path folder = temp.Path() / "Voice_sppwav";
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "1.wav", xsflib::WavFile(samples, 1, kWavRate)));
    fs::remove(folder / "0.wav");
    fs::remove(folder / "2.wav");

    const int imported = sppwav::tool::ImportFolder(folder, Options());

    XSFLIB_REQUIRE(imported == 0);
    const std::vector<uint8_t> clip = sppwav::spp::EncodeClip(samples, form);
    const std::vector<uint8_t> new_pack = ReadTestFile(temp.Path() / "Voice_sppwav_pack" / "Voice.spp");
    const std::vector<sppwav::spp::Clip> new_clips =
        sppwav::spp::ReadIndex(ReadTestFile(temp.Path() / "Voice_sppwav_pack" / "voice.bin"), new_pack.size(), form)
            .clips;
    const std::vector<uint8_t> new_lip = ReadTestFile(temp.Path() / "Voice_sppwav_pack" / "Voice.lip");
    XSFLIB_REQUIRE(new_clips.size() == 3);
    XSFLIB_CHECK(clip.size() == 9 * 46);
    XSFLIB_CHECK(new_clips[0].offset == 0 && new_clips[0].length == clips[0].length);
    XSFLIB_CHECK(new_clips[1].offset == clips[0].length && new_clips[1].length == clip.size());
    XSFLIB_CHECK(new_clips[2].offset == clips[0].length + clip.size() && new_clips[2].length == clips[2].length);

    const auto bytes_of = [](const std::vector<uint8_t>& from, const sppwav::spp::Clip& at)
    {
        const std::span<const uint8_t> span = sppwav::spp::ClipBytes(from, at);
        return std::vector<uint8_t>(span.begin(), span.end());
    };

    XSFLIB_CHECK(bytes_of(new_pack, new_clips[0]) == bytes_of(pack, clips[0]));
    XSFLIB_CHECK(bytes_of(new_pack, new_clips[1]) == clip);
    XSFLIB_CHECK(bytes_of(new_pack, new_clips[2]) == bytes_of(pack, clips[2]));
    XSFLIB_CHECK(sppwav::spp::LipSyncLength(new_lip, 1) == 9 * 46 / 3);
    std::vector<uint8_t> expected_lip = lip;
    sppwav::spp::SetLipSyncLength(expected_lip, 1, 9 * 46 / 3);
    XSFLIB_CHECK(new_lip == expected_lip);
}

// Each WAV file that sppwav can't import fails the import, and nothing is written.
void TestRefusedWav()
{
    const std::vector<uint8_t> two_samples = {0x10, 0x00, 0x20, 0x00};
    const std::vector<std::pair<const char*, std::vector<uint8_t>>> refused = {
        {"44.1 kHz", WavWithHeader(xsflib::kWavPcm, 1, 44100, 16, two_samples)},
        {"the rate of 0.1.0", WavWithHeader(xsflib::kWavPcm, 1, 32000, 16, two_samples)},
        {"stereo", WavWithHeader(xsflib::kWavPcm, 2, kWavRate, 16, two_samples)},
        {"8-bit", WavWithHeader(xsflib::kWavPcm, 1, kWavRate, 8, {0x80, 0x81})},
        {"float", WavWithHeader(xsflib::kWavFloat, 1, kWavRate, 32, {0, 0, 0, 0})},
        {"no samples", WavWithHeader(xsflib::kWavPcm, 1, kWavRate, 16, {})},
        {"not a WAV file", {'R', 'I', 'F', 'F'}},
    };

    for (const auto& [what, wav] : refused)
    {
        const xsflib::testing::TempFolder temp("sppwav_refused_wav");
        WriteSmallPack(temp.Path());
        fs::create_directories(temp.Path() / "Voice_sppwav");
        XSFLIB_REQUIRE(!xsflib::WriteFile(temp.Path() / "Voice_sppwav" / "1.wav", wav));

        const int imported = sppwav::tool::ImportFolder(temp.Path() / "Voice_sppwav", Options());

        if (imported != 1 || fs::exists(temp.Path() / "Voice_sppwav_pack"))
        {
            std::fprintf(stderr, "not refused: %s\n", what);
        }

        XSFLIB_CHECK(imported == 1);
        XSFLIB_CHECK(!fs::exists(temp.Path() / "Voice_sppwav_pack"));
    }
}

// The folders and files that the import refuses, and the options that name the pack and the lip-sync file.
void TestFolders()
{
    const xsflib::testing::TempFolder temp("sppwav_folders");
    WriteSmallPack(temp.Path());
    const fs::path folder = temp.Path() / "Voice_sppwav";
    fs::create_directories(folder);
    const std::vector<uint8_t> wav = xsflib::WavFile(std::vector<int16_t>(700, 100), 1, kWavRate);

    // A number the pack doesn't have, and two files of one clip.
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "3.wav", wav));
    XSFLIB_CHECK(xsflib::testing::Throws<std::runtime_error>([&] { sppwav::tool::ImportFolder(folder, Options()); }));
    fs::remove(folder / "3.wav");
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "1.wav", wav));
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "01.WAV", wav));
    XSFLIB_CHECK(xsflib::testing::Throws<std::runtime_error>([&] { sppwav::tool::ImportFolder(folder, Options()); }));
    fs::remove(folder / "01.WAV");

    // A folder with no WAV file of a clip: nothing to import, and nothing written. A name that isn't a number is
    // skipped.
    fs::remove(folder / "1.wav");
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "notes.wav", wav));
    XSFLIB_CHECK(xsflib::testing::Throws<std::runtime_error>([&] { sppwav::tool::ImportFolder(folder, Options()); }));
    XSFLIB_CHECK(!fs::exists(temp.Path() / "Voice_sppwav_pack"));
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "1.wav", wav));

    // Clip 1 changes length. Without the lip-sync file, the import stops. --lip names it. notes.wav is still beside
    // 1.wav. The import skips it: a file that it took for a clip would stop the import or fail.
    fs::rename(temp.Path() / "Voice.lip", temp.Path() / "elsewhere.dat");
    XSFLIB_CHECK(xsflib::testing::Throws<std::runtime_error>([&] { sppwav::tool::ImportFolder(folder, Options()); }));

    // A changed clip that keeps its length requires no lip-sync file: clip 2 is one frame.
    fs::rename(folder / "1.wav", temp.Path() / "1.wav");
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "2.wav", xsflib::WavFile(std::vector<int16_t>(640, 100), 1, kWavRate)));
    XSFLIB_CHECK(sppwav::tool::ImportFolder(folder, Options()) == 0);
    fs::remove(folder / "2.wav");
    fs::remove_all(temp.Path() / "Voice_sppwav_pack");
    fs::rename(temp.Path() / "1.wav", folder / "1.wav");

    sppwav::tool::Options with_lip = Options();
    with_lip.lip = temp.Path() / "elsewhere.dat";
    XSFLIB_CHECK(sppwav::tool::ImportFolder(folder, with_lip) == 0);
    XSFLIB_CHECK(fs::exists(temp.Path() / "Voice_sppwav_pack" / "elsewhere.dat"));

    // Another folder name requires --pack. --output names the output.
    fs::rename(folder, temp.Path() / "mine");
    XSFLIB_CHECK(xsflib::testing::Throws<std::runtime_error>(
        [&] { sppwav::tool::ImportFolder(temp.Path() / "mine", with_lip); }));
    with_lip.pack = temp.Path() / "Voice.spp";
    with_lip.output = temp.Path() / "out";
    XSFLIB_CHECK(sppwav::tool::ImportFolder(temp.Path() / "mine", with_lip) == 0);
    XSFLIB_CHECK(fs::exists(temp.Path() / "out" / "Voice.spp"));

    // A pack that isn't there, and another file in place of the pack: its index, its lip-sync file and a WAV file.
    sppwav::tool::Options missing_pack = with_lip;
    missing_pack.pack = temp.Path() / "Other.spp";
    XSFLIB_CHECK(xsflib::testing::Throws<std::runtime_error>(
        [&] { sppwav::tool::ImportFolder(temp.Path() / "mine", missing_pack); }));
    const auto export_error = [&temp](const fs::path& file)
    {
        return xsflib::testing::ErrorOf<std::runtime_error>(
            [&] { sppwav::tool::ExportPack(temp.Path() / file, Options()); });
    };

    XSFLIB_CHECK(export_error("voice.bin") == "this is the index of a pack. Give the pack itself (.spp).");
    XSFLIB_CHECK(export_error("elsewhere.LIP") == "this is the lip-sync file of a pack. Give the pack itself (.spp).");
    XSFLIB_CHECK(export_error(fs::path("mine") / "1.wav") ==
                 "this is a WAV file. Give the folder of WAV files to import them.");
    XSFLIB_CHECK(!fs::exists(temp.Path() / "voice_sppwav"));

    // A pack without its index.
    fs::remove(temp.Path() / "voice.bin");
    XSFLIB_CHECK(xsflib::testing::Throws<std::runtime_error>(
        [&] { sppwav::tool::ExportPack(temp.Path() / "Voice.spp", Options()); }));
}

// An import never writes over the files that it reads, and reads the lip-sync file before it writes. A pack named
// without its folder is the one in the current folder, with the files beside it.
void TestOutputs()
{
    const xsflib::testing::TempFolder temp("sppwav_outputs");
    WriteSmallPack(temp.Path());
    const std::vector<uint8_t> pack = ReadTestFile(temp.Path() / "Voice.spp");
    const std::vector<uint8_t> lip = ReadTestFile(temp.Path() / "Voice.lip");
    const fs::path folder = temp.Path() / "Voice_sppwav";
    fs::create_directories(folder);
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "1.wav", xsflib::WavFile(std::vector<int16_t>(700, 100), 1, kWavRate)));

    // The folder of the pack as the output.
    sppwav::tool::Options into_pack_folder = Options();
    into_pack_folder.output = temp.Path();
    XSFLIB_CHECK(
        xsflib::testing::Throws<std::runtime_error>([&] { sppwav::tool::ImportFolder(folder, into_pack_folder); }));
    XSFLIB_CHECK(ReadTestFile(temp.Path() / "Voice.spp") == pack);
    XSFLIB_CHECK(ReadTestFile(temp.Path() / "Voice.lip") == lip);

    // The folder of the lip-sync file as the output.
    fs::create_directories(temp.Path() / "lips");
    fs::rename(temp.Path() / "Voice.lip", temp.Path() / "lips" / "Voice.lip");
    sppwav::tool::Options into_lip_folder = Options();
    into_lip_folder.lip = temp.Path() / "lips" / "Voice.lip";
    into_lip_folder.output = temp.Path() / "lips";
    XSFLIB_CHECK(
        xsflib::testing::Throws<std::runtime_error>([&] { sppwav::tool::ImportFolder(folder, into_lip_folder); }));
    XSFLIB_CHECK(ReadTestFile(temp.Path() / "lips" / "Voice.lip") == lip);
    XSFLIB_CHECK(!fs::exists(temp.Path() / "lips" / "Voice.spp"));

    // A lip-sync file of another pack: nothing is written.
    std::vector<uint8_t> other_lip = lip;
    other_lip[15] = 2;
    XSFLIB_REQUIRE(!xsflib::WriteFile(temp.Path() / "lips" / "Other.lip", other_lip));
    sppwav::tool::Options wrong_lip = Options();
    wrong_lip.lip = temp.Path() / "lips" / "Other.lip";
    XSFLIB_CHECK(xsflib::testing::Throws<std::runtime_error>([&] { sppwav::tool::ImportFolder(folder, wrong_lip); }));
    XSFLIB_CHECK(!fs::exists(temp.Path() / "Voice_sppwav_pack"));

    // A bare name is a pack in the current folder: --pack finds the lip-sync file beside it, and the export finds the
    // index and the settings.
    fs::rename(temp.Path() / "lips" / "Voice.lip", temp.Path() / "Voice.lip");
    fs::rename(folder, temp.Path() / "mine");
    const fs::path current = fs::current_path();
    fs::current_path(temp.Path());
    sppwav::tool::Options bare_pack = Options();
    bare_pack.pack = "Voice.spp";
    const int imported = sppwav::tool::ImportFolder(temp.Path() / "mine", bare_pack);
    const int exported = sppwav::tool::ExportPack("Voice.spp", Options());
    fs::current_path(current);

    XSFLIB_CHECK(imported == 0);
    XSFLIB_CHECK(fs::exists(temp.Path() / "mine_pack" / "Voice.lip"));
    XSFLIB_CHECK(exported == 0);
    XSFLIB_CHECK(fs::exists(temp.Path() / "Voice_sppwav" / "2.wav"));

    // The pack that the first import wrote as the pack of a second one: the output folder without --output is the
    // folder of that pack.
    sppwav::tool::Options second = Options();
    second.pack = temp.Path() / "mine_pack" / "Voice.spp";
    const std::vector<uint8_t> first_pack = ReadTestFile(second.pack);
    XSFLIB_CHECK(
        xsflib::testing::Throws<std::runtime_error>([&] { sppwav::tool::ImportFolder(temp.Path() / "mine", second); }));
    XSFLIB_CHECK(ReadTestFile(second.pack) == first_pack);

    // --output names the folder of an export.
    sppwav::tool::Options elsewhere = Options();
    elsewhere.output = temp.Path() / "wavs";
    XSFLIB_CHECK(sppwav::tool::ExportPack(temp.Path() / "Voice.spp", elsewhere) == 0);
    XSFLIB_CHECK(fs::exists(temp.Path() / "wavs" / "2.wav"));
}

// --pack names the pack of an import, also where the folder has the name of the export of another pack.
void TestPackOption()
{
    const xsflib::testing::TempFolder temp("sppwav_pack_option");
    WriteSmallPack(temp.Path());
    WriteSmallDsPack(temp.Path());
    const fs::path folder = temp.Path() / "Voice_sppwav";
    fs::create_directories(folder);
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "2.wav", xsflib::WavFile(std::vector<int16_t>(1280, 100), 1, kWavRate)));
    sppwav::tool::Options ds_pack = Options();
    ds_pack.pack = temp.Path() / "DsVoice.spp";

    const int imported = sppwav::tool::ImportFolder(folder, ds_pack);

    XSFLIB_CHECK(imported == 0);
    XSFLIB_CHECK(fs::exists(temp.Path() / "Voice_sppwav_pack" / "DsVoice.spp"));
    XSFLIB_CHECK(!fs::exists(temp.Path() / "Voice_sppwav_pack" / "Voice.spp"));
}

// The lip-sync file in the folder where New Love Plus+ keeps it: SystemData/Lipsync, two folders above Plus/Sound, the
// folder of the pack. A file of another pack beside it doesn't count. Two files that fit the pack stop the import.
void TestLipSyncSearch()
{
    const xsflib::testing::TempFolder temp("sppwav_lip_sync_search");
    const fs::path sound = temp.Path() / "Plus" / "Sound";
    const fs::path lip_sync = temp.Path() / "SystemData" / "Lipsync";
    WriteSmallPack(sound);
    fs::create_directories(lip_sync);
    fs::rename(sound / "Voice.lip", lip_sync / "lipsync.lip");
    const std::vector<uint32_t> other_lengths = {46, 46};
    XSFLIB_REQUIRE(!xsflib::WriteFile(lip_sync / "other.lip", sppwav::testing::LipSyncFile(other_lengths)));
    const fs::path folder = sound / "Voice_sppwav";
    fs::create_directories(folder);
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "1.wav", xsflib::WavFile(std::vector<int16_t>(700, 100), 1, kWavRate)));

    const int imported = sppwav::tool::ImportFolder(folder, Options());

    // 700 samples are two frames of 46 bytes.
    XSFLIB_REQUIRE(imported == 0);
    XSFLIB_CHECK(sppwav::spp::LipSyncLength(ReadTestFile(sound / "Voice_sppwav_pack" / "lipsync.lip"), 1) ==
                 2 * 46 / 3);
    XSFLIB_CHECK(!fs::exists(sound / "Voice_sppwav_pack" / "other.lip"));

    fs::copy_file(lip_sync / "lipsync.lip", sound / "Voice.lip");
    XSFLIB_CHECK(xsflib::testing::Throws<std::runtime_error>([&] { sppwav::tool::ImportFolder(folder, Options()); }));

    // A pack in SystemData/Lipsync itself: the two places of the search are one folder, and its file counts once.
    WriteSmallPack(lip_sync);
    fs::remove(lip_sync / "lipsync.lip");
    fs::remove(lip_sync / "other.lip");
    fs::create_directories(lip_sync / "Voice_sppwav");
    fs::copy_file(folder / "1.wav", lip_sync / "Voice_sppwav" / "1.wav");
    XSFLIB_CHECK(sppwav::tool::ImportFolder(lip_sync / "Voice_sppwav", Options()) == 0);
}

// --scripts writes the list of the clips into the folder of the export, with the scripts in the order of their paths.
// An import of the folder ignores the list, and an export without --scripts writes none.
void TestClipList()
{
    const xsflib::testing::TempFolder temp("sppwav_clip_list");
    WriteSmallPack(temp.Path());
    WriteScripts(temp.Path());
    sppwav::tool::Options with_scripts = Options();
    const fs::path wavs = temp.Path() / "Voice_sppwav";

    for (const fs::path& scripts : {temp.Path() / "scripts", temp.Path() / "scripts" / ""})
    {
        fs::remove_all(wavs);
        with_scripts.scripts = scripts;

        const int exported = sppwav::tool::ExportPack(temp.Path() / "Voice.spp", with_scripts);

        XSFLIB_REQUIRE(exported == 0);
        const std::vector<uint8_t> list = ReadTestFile(wavs / "clips.tsv");
        XSFLIB_CHECK(std::string(list.begin(), list.end()) ==
                     "clip\tscript\tline\ttext\n"
                     "0\tTWO.DBIN2\t0\tTwo\\nrows\n"
                     "0\ta/one.dbin2\t0\tBoth\n"
                     "1\t\t\t\n"
                     "2\ta/one.dbin2\t0\tBoth\n"
                     "2\ta/one.dbin2\t1\tLast\n");
    }

    with_scripts.scripts = temp.Path() / "missing";
    XSFLIB_CHECK(sppwav::tool::ImportFolder(wavs, with_scripts) == 0);
    XSFLIB_CHECK(ReadTestFile(temp.Path() / "Voice_sppwav_pack" / "Voice.spp") ==
                 ReadTestFile(temp.Path() / "Voice.spp"));
    XSFLIB_CHECK(!fs::exists(temp.Path() / "Voice_sppwav_pack" / "clips.tsv"));

    // An export without --scripts writes no list. It keeps the list of an earlier export.
    const std::vector<uint8_t> list = ReadTestFile(wavs / "clips.tsv");
    XSFLIB_CHECK(sppwav::tool::ExportPack(temp.Path() / "Voice.spp", Options()) == 0);
    XSFLIB_CHECK(ReadTestFile(wavs / "clips.tsv") == list);
    fs::remove_all(wavs);
    XSFLIB_CHECK(sppwav::tool::ExportPack(temp.Path() / "Voice.spp", Options()) == 0);
    XSFLIB_CHECK(fs::exists(wavs / "2.wav") && !fs::exists(wavs / "clips.tsv"));
}

// A script that can't be read: the clips are exported, the list isn't written, the list of an earlier export is removed
// and the export fails. A list that can't be written fails the export too, after the clips. A DS pack, a folder that
// isn't there and a folder without scripts stop the export before it writes anything.
void TestRefusedScripts()
{
    const xsflib::testing::TempFolder temp("sppwav_refused_scripts");
    WriteSmallPack(temp.Path());
    WriteSmallDsPack(temp.Path());
    WriteScripts(temp.Path());
    sppwav::tool::Options with_scripts = Options();
    const fs::path wavs = temp.Path() / "Voice_sppwav";
    const auto export_error = [&](const char* pack)
    {
        return xsflib::testing::ErrorOf<std::runtime_error>(
            [&] { sppwav::tool::ExportPack(temp.Path() / pack, with_scripts); });
    };

    with_scripts.scripts = temp.Path() / "missing";
    XSFLIB_CHECK(export_error("Voice.spp") == "can't read the folder " + xsflib::Utf8(with_scripts.scripts));
    with_scripts.scripts = temp.Path() / "scripts" / "a" / "none";
    fs::create_directories(with_scripts.scripts);
    XSFLIB_CHECK(export_error("Voice.spp") == "no script (.dbin2) in " + xsflib::Utf8(with_scripts.scripts));
    with_scripts.scripts = temp.Path() / "scripts";
    XSFLIB_CHECK(export_error("DsVoice.spp") == "--scripts reads the scripts of New Love Plus+. This is a DS pack.");
    XSFLIB_CHECK(!fs::exists(wavs) && !fs::exists(temp.Path() / "DsVoice_sppwav"));

    XSFLIB_REQUIRE(sppwav::tool::ExportPack(temp.Path() / "Voice.spp", with_scripts) == 0);
    XSFLIB_REQUIRE(fs::exists(wavs / "clips.tsv"));
    fs::remove(wavs / "2.wav");
    with_scripts.scripts = temp.Path() / "broken_scripts";
    XSFLIB_CHECK(sppwav::tool::ExportPack(temp.Path() / "Voice.spp", with_scripts) == 1);
    XSFLIB_CHECK(fs::exists(wavs / "2.wav") && !fs::exists(wavs / "clips.tsv"));

    fs::create_directories(wavs / "clips.tsv" / "folder");
    fs::remove(wavs / "2.wav");
    with_scripts.scripts = temp.Path() / "scripts";
    XSFLIB_CHECK(sppwav::tool::ExportPack(temp.Path() / "Voice.spp", with_scripts) == 1);
    XSFLIB_CHECK(fs::exists(wavs / "2.wav") && fs::exists(wavs / "clips.tsv" / "folder"));
}

// The import of a list's text into the scripts: only the scripts with a changed line are written, at their paths below
// the folder of the scripts, into <list>_scripts or --output. An unchanged list writes nothing.
void TestListImport()
{
    const xsflib::testing::TempFolder temp("sppwav_list_import");
    WriteScripts(temp.Path());
    sppwav::tool::Options with_scripts = Options();
    with_scripts.scripts = temp.Path() / "scripts";
    const fs::path lists = temp.Path() / "lists";

    const int imported = sppwav::tool::ImportList(lists / "edited.tsv", with_scripts);

    XSFLIB_CHECK(imported == 0);
    XSFLIB_CHECK(ReadTestFile(lists / "edited_scripts" / "a" / "one.dbin2") == OneScript("Last, edited"));
    XSFLIB_CHECK(!fs::exists(lists / "edited_scripts" / "TWO.DBIN2"));

    XSFLIB_CHECK(sppwav::tool::ImportList(lists / "unchanged.tsv", with_scripts) == 0);
    XSFLIB_CHECK(!fs::exists(lists / "unchanged_scripts"));

    with_scripts.output = temp.Path() / "out";
    XSFLIB_CHECK(sppwav::tool::ImportList(lists / "edited.tsv", with_scripts) == 0);
    XSFLIB_CHECK(ReadTestFile(temp.Path() / "out" / "a" / "one.dbin2") == OneScript("Last, edited"));
}

// The lists that the import refuses as a whole, and the rows and the scripts that fail: nothing is written.
void TestRefusedLists()
{
    const xsflib::testing::TempFolder temp("sppwav_refused_lists");
    WriteScripts(temp.Path());
    sppwav::tool::Options with_scripts = Options();
    const fs::path lists = temp.Path() / "lists";
    const auto error = [&](const char* list)
    {
        return xsflib::testing::ErrorOf<std::runtime_error>([&]
                                                            { sppwav::tool::ImportList(lists / list, with_scripts); });
    };

    XSFLIB_CHECK(error("edited.tsv") ==
                 "a list imports its text into the scripts of New Love Plus+. Name their folder with --scripts.");
    with_scripts.scripts = temp.Path() / "scripts";
    XSFLIB_CHECK(error("bad_header.tsv").starts_with("the first row isn't the names of the columns of clips.tsv"));
    for (const fs::path& output : {temp.Path() / "scripts", temp.Path() / "scripts" / "a" / "new"})
    {
        with_scripts.output = output;
        XSFLIB_CHECK(error("edited.tsv") == "the output folder " + xsflib::Utf8(output) +
                                                " is in the folder of the scripts. A later export would read the "
                                                "scripts written there as the game's. Choose another folder.");
    }

    with_scripts.output.clear();
    XSFLIB_CHECK(sppwav::tool::ImportList(lists / "bad_row.tsv", with_scripts) == 1);
    XSFLIB_CHECK(!fs::exists(lists / "bad_row_scripts"));

    // A list of the broken scripts: bad.dbin2 can't be read, and one.dbin2 has no line 2.
    const std::string rows = "clip\tscript\tline\ttext\n2\tbad.dbin2\t0\tx\n2\tone.dbin2\t1\tNew\n0\tone.dbin2\t2\tx\n";
    XSFLIB_REQUIRE(!xsflib::WriteFile(lists / "broken.tsv", std::vector<uint8_t>(rows.begin(), rows.end())));
    with_scripts.scripts = temp.Path() / "broken_scripts";
    XSFLIB_CHECK(sppwav::tool::ImportList(lists / "broken.tsv", with_scripts) == 1);
    XSFLIB_CHECK(!fs::exists(lists / "broken_scripts"));
}

// The names of an export have the digits of the highest clip number: 00.wav to 10.wav for a pack of 11 clips.
void TestNumberDigits()
{
    using sppwav::spp::kDsForm;
    const xsflib::testing::TempFolder temp("sppwav_number_digits");
    const std::vector<uint8_t> frame = sppwav::g7221::Encode(std::vector<int16_t>(640), 40, *kDsForm.arithmetic);
    std::vector<uint8_t> pack;
    for (int clip = 0; clip < 11; ++clip)
    {
        pack.insert(pack.end(), frame.begin(), frame.end());
    }

    const std::vector<uint32_t> lengths(11, 40);
    const sppwav::spp::Index index = {.clips = sppwav::spp::LayOutClips(lengths, kDsForm)};
    XSFLIB_REQUIRE(!xsflib::WriteFile(temp.Path() / "Eleven.spp", pack));
    XSFLIB_REQUIRE(
        !xsflib::WriteFile(temp.Path() / "Eleven.vtb", sppwav::spp::WriteIndex(index, pack.size(), kDsForm)));

    const int exported = sppwav::tool::ExportPack(temp.Path() / "Eleven.spp", Options());

    XSFLIB_CHECK(exported == 0);
    XSFLIB_CHECK(fs::exists(temp.Path() / "Eleven_sppwav" / "00.wav"));
    XSFLIB_CHECK(fs::exists(temp.Path() / "Eleven_sppwav" / "10.wav"));
    XSFLIB_CHECK(!fs::exists(temp.Path() / "Eleven_sppwav" / "0.wav"));
}

// A clip that isn't whole frames fails by itself: the export writes the other clips and returns 1.
void TestExportFailure()
{
    const xsflib::testing::TempFolder temp("sppwav_export_failure");
    WriteSmallPack(temp.Path());
    std::vector<uint8_t> index = ReadTestFile(temp.Path() / "voice.bin");
    XSFLIB_REQUIRE(index.size() == 4 * 8);
    xsflib::StoreLe32(index.data() + 8 + 4, xsflib::LoadLe32(index.data() + 8 + 4) - 1);
    XSFLIB_REQUIRE(!xsflib::WriteFile(temp.Path() / "voice.bin", index));

    const int exported = sppwav::tool::ExportPack(temp.Path() / "Voice.spp", Options());

    XSFLIB_CHECK(exported == 1);
    XSFLIB_CHECK(fs::exists(temp.Path() / "Voice_sppwav" / "0.wav"));
    XSFLIB_CHECK(!fs::exists(temp.Path() / "Voice_sppwav" / "1.wav"));
    XSFLIB_CHECK(fs::exists(temp.Path() / "Voice_sppwav" / "2.wav"));
}

} // namespace

int main(int argc, char** argv)
{
    if (const std::optional<fs::path> folder = xsflib::testing::WriteFolder(argc, argv))
    {
        fs::remove_all(*folder);

        const auto write = [&folder]
        {
            WriteSmallPack(*folder);
            WriteSmallDsPack(*folder);
            WriteBrokenPack(*folder, "Broken", 24);
            WriteBrokenPack(*folder, "Broken20", 20);
            WriteOldRateFolders(*folder);
            WriteScripts(*folder);
        };

        return xsflib::testing::RunTest("tool --write", write);
    }

    return xsflib::testing::RunTest("tool",
                                    []
                                    {
                                        TestRoundTrip();
                                        TestDsPack();
                                        TestDsIndexOfAnotherPack();
                                        TestForms();
                                        TestChangedClip();
                                        TestRefusedWav();
                                        TestFolders();
                                        TestOutputs();
                                        TestPackOption();
                                        TestLipSyncSearch();
                                        TestClipList();
                                        TestRefusedScripts();
                                        TestListImport();
                                        TestRefusedLists();
                                        TestNumberDigits();
                                        TestExportFailure();
                                    });
}

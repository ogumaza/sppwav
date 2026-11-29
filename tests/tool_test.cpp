// SPDX-License-Identifier: MIT

// The export and the import of a small pack that the test builds: three clips coded from the encoder's test signal,
// with an index, settings and a lip-sync file in the layouts that New Love Plus+ (CTR-P-BLPJ) reads.
//
//     sppwav_tool_test                   runs the tests
//     sppwav_tool_test --write <folder>  empties <folder> and writes the small pack into it, for the sppwav_cli tests

#include "tool.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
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
#include "sppwav/spp/lip_sync.h"
#include "sppwav/spp/pack.h"
#include "test_signals.h"

namespace
{

namespace fs = std::filesystem;

using xsflib::testing::ReadTestFile;

const sppwav::spp::Settings settings = sppwav::spp::ReadSettings(sppwav::testing::SettingsFile());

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

// Writes the small pack into `folder`: Voice.spp, voice.bin (the name of the index in another case, as in the game),
// Voice.dpb and Voice.lip.
void WriteSmallPack(const fs::path& folder)
{
    std::vector<uint8_t> pack;
    std::vector<uint32_t> lengths;
    for (const std::vector<int16_t>& samples : SmallPackClips())
    {
        const std::vector<uint8_t> clip = sppwav::spp::EncodeClip(samples, settings);
        pack.insert(pack.end(), clip.begin(), clip.end());
        lengths.push_back(static_cast<uint32_t>(clip.size()));
    }

    const std::vector<sppwav::spp::Clip> clips = sppwav::spp::LayOutClips(lengths);

    fs::create_directories(folder);
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "Voice.spp", pack));
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "voice.bin", sppwav::spp::WriteIndex(clips, pack.size())));
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "Voice.dpb", sppwav::testing::SettingsFile()));
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "Voice.lip", sppwav::testing::LipSyncFile(lengths)));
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

// The export writes the decode of each clip. The import of the unchanged export writes the pack, the index, the
// settings and the lip-sync file as they were, byte for byte. The new pack exports like the first.
void TestRoundTrip()
{
    const xsflib::testing::TempFolder temp("sppwav_round_trip");
    WriteSmallPack(temp.Path());
    const std::vector<uint8_t> pack = ReadTestFile(temp.Path() / "Voice.spp");
    const std::vector<sppwav::spp::Clip> clips =
        sppwav::spp::ReadIndex(ReadTestFile(temp.Path() / "voice.bin"), pack.size());

    const int exported = sppwav::tool::ExportPack(temp.Path() / "Voice.spp", Options());
    const int imported = sppwav::tool::ImportFolder(temp.Path() / "Voice_sppwav", Options());

    XSFLIB_CHECK(exported == 0);
    XSFLIB_CHECK(imported == 0);
    for (std::size_t i = 0; i < clips.size(); ++i)
    {
        const std::vector<int16_t> samples = sppwav::spp::DecodeClip(sppwav::spp::ClipBytes(pack, clips[i]), settings);
        XSFLIB_CHECK(ReadTestFile(temp.Path() / "Voice_sppwav" / (std::to_string(i) + ".wav")) ==
                     xsflib::WavFile(samples, 1, 32000));
    }

    for (const char* name : {"Voice.spp", "voice.bin", "Voice.dpb", "Voice.lip"})
    {
        XSFLIB_CHECK(ReadTestFile(temp.Path() / "Voice_sppwav_pack" / name) == ReadTestFile(temp.Path() / name));
    }

    const fs::path new_folder = temp.Path() / "Voice_sppwav_pack";
    XSFLIB_CHECK(sppwav::tool::ExportPack(new_folder / "Voice.spp", Options()) == 0);
    for (std::size_t i = 0; i < clips.size(); ++i)
    {
        const std::string name = std::to_string(i) + ".wav";
        XSFLIB_CHECK(ReadTestFile(new_folder / "Voice_sppwav" / name) ==
                     ReadTestFile(temp.Path() / "Voice_sppwav" / name));
    }
}

// A changed clip is coded again. The clips after it move, and the new length of the clip is written to the lip-sync
// file.
void TestChangedClip()
{
    const xsflib::testing::TempFolder temp("sppwav_changed_clip");
    WriteSmallPack(temp.Path());
    const std::vector<uint8_t> pack = ReadTestFile(temp.Path() / "Voice.spp");
    const std::vector<uint8_t> lip = ReadTestFile(temp.Path() / "Voice.lip");
    const std::vector<sppwav::spp::Clip> clips =
        sppwav::spp::ReadIndex(ReadTestFile(temp.Path() / "voice.bin"), pack.size());
    XSFLIB_REQUIRE(sppwav::tool::ExportPack(temp.Path() / "Voice.spp", Options()) == 0);

    // Clip 1 becomes the voice of the test signal, 2,000 samples longer than clip 0. Clips 0 and 2 aren't imported.
    std::vector<int16_t> samples = sppwav::testing::TestSignal();
    samples.resize(5200);
    const fs::path folder = temp.Path() / "Voice_sppwav";
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "1.wav", xsflib::WavFile(samples, 1, 32000)));
    fs::remove(folder / "0.wav");
    fs::remove(folder / "2.wav");

    const int imported = sppwav::tool::ImportFolder(folder, Options());

    XSFLIB_REQUIRE(imported == 0);
    const std::vector<uint8_t> clip = sppwav::spp::EncodeClip(samples, settings);
    const std::vector<uint8_t> new_pack = ReadTestFile(temp.Path() / "Voice_sppwav_pack" / "Voice.spp");
    const std::vector<sppwav::spp::Clip> new_clips =
        sppwav::spp::ReadIndex(ReadTestFile(temp.Path() / "Voice_sppwav_pack" / "voice.bin"), new_pack.size());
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
        {"stereo", WavWithHeader(xsflib::kWavPcm, 2, 32000, 16, two_samples)},
        {"8-bit", WavWithHeader(xsflib::kWavPcm, 1, 32000, 8, {0x80, 0x81})},
        {"float", WavWithHeader(xsflib::kWavFloat, 1, 32000, 32, {0, 0, 0, 0})},
        {"no samples", WavWithHeader(xsflib::kWavPcm, 1, 32000, 16, {})},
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
    const std::vector<uint8_t> wav = xsflib::WavFile(std::vector<int16_t>(700, 100), 1, 32000);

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
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "1.wav", xsflib::WavFile(std::vector<int16_t>(700, 100), 1, 32000)));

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
    XSFLIB_REQUIRE(!xsflib::WriteFile(folder / "1.wav", xsflib::WavFile(std::vector<int16_t>(700, 100), 1, 32000)));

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

        return xsflib::testing::RunTest("tool --write", [&] { WriteSmallPack(*folder); });
    }

    return xsflib::testing::RunTest("tool",
                                    []
                                    {
                                        TestRoundTrip();
                                        TestChangedClip();
                                        TestRefusedWav();
                                        TestFolders();
                                        TestOutputs();
                                        TestLipSyncSearch();
                                        TestExportFailure();
                                    });
}

// SPDX-License-Identifier: MIT

// The records of New Love Plus+'s (CTR-P-BLPJ) script data files on files that the test builds: the round trip of the
// reader and the writer, the edits of the texts of lines, and the limits of a block and of a text.
//
//     sppwav_script_file_test                   runs the tests
//     sppwav_script_file_test --write <folder>  writes the edited files and the files at the limits into <folder>,
//                                               with expected.tsv, the list of their clips (100 clips)

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "xsflib/binary.h"
#include "xsflib/bytes.h"
#include "xsflib/testing/check.h"
#include "xsflib/testing/write_mode.h"

#include "script_files.h"
#include "script_samples.h"
#include "sppwav/script/clip_list.h"
#include "sppwav/script/file.h"
#include "sppwav/script/lines.h"

namespace
{

namespace script = sppwav::script;

using sppwav::testing::BuildBlock;
using sppwav::testing::BuildScript;
using sppwav::testing::KeyedFile;
using sppwav::testing::PlainFile;
using sppwav::testing::ScriptLine;

using Bytes = std::vector<uint8_t>;
using Texts = std::map<std::size_t, std::string>;

Bytes RoundTrip(const Bytes& file)
{
    return script::WriteScript(script::ReadScript(file));
}

// The bytes of `file` with `texts` set.
Bytes Edited(const Bytes& file, const Texts& texts)
{
    script::ScriptFile records = script::ReadScript(file);
    script::SetTexts(records, texts);

    return script::WriteScript(records);
}

// A file of three blocks with the traits of the game's files: a shared string, a string that no part uses, a line
// without a name, a block without lines, and blocks whose sizes leave 0 and 4 bytes to a multiple of 8, with bytes that
// aren't zeros after them.
Bytes TraitsFile()
{
    return BuildScript({BuildBlock({{.parts = {0x4000, 0x0001}, .voices = {{1, 0}}},
                                    {.parts = {0x0002}, .voices = {{2, 0}}},
                                    {.parts = {0x0001}, .voices = {{3, 0}}}},
                                   {"Name", "Shared", "Alone", "Unused"}),
                        BuildBlock({}, {"x"}), BuildBlock({{.parts = {0x0000}, .voices = {{4, 0}}}}, {"abcdefg"})},
                       {{}, {0x01, 0x02, 0x03, 0x04}, {0xFF, 0xEE, 0xDD, 0xCC}});
}

void TestRoundTrip()
{
    const Bytes traits = TraitsFile();

    XSFLIB_REQUIRE(traits.size() == 64 + 136 + 20 + 4 + 52 + 4);
    XSFLIB_CHECK(RoundTrip(PlainFile()) == PlainFile());
    XSFLIB_CHECK(RoundTrip(KeyedFile()) == KeyedFile());
    XSFLIB_CHECK(RoundTrip(traits) == traits);
    XSFLIB_CHECK(RoundTrip(BuildScript({})) == BuildScript({}));
}

// The fourth word of the directory is written as the count of blocks, whatever the file had.
void TestFourthWord()
{
    Bytes other = TraitsFile();
    other[15] = 7;

    XSFLIB_CHECK(RoundTrip(other) == TraitsFile());
}

// The reader follows the offsets of the directory. A file whose blocks are in the reverse of the directory's order
// reads as the same records, and is written in the order of the directory.
void TestBlocksInAnotherOrder()
{
    const Bytes traits = TraitsFile();
    const xsflib::Reader directory(traits, true);
    Bytes reordered(traits.begin(), traits.begin() + 64);
    for (std::size_t block = 3; block-- > 0;)
    {
        const std::size_t offset = directory.U32(16 + 16 * block + 8);
        const std::size_t size = (directory.U32(16 + 16 * block + 12) + 7) / 8 * 8;
        xsflib::StoreBe32(&reordered[16 + 16 * block + 8], static_cast<uint32_t>(reordered.size()));
        reordered.insert(reordered.end(), traits.begin() + static_cast<std::ptrdiff_t>(offset),
                         traits.begin() + static_cast<std::ptrdiff_t>(offset + size));
    }

    XSFLIB_REQUIRE(reordered.size() == traits.size() && reordered != traits);
    XSFLIB_CHECK(script::ReadScript(reordered) == script::ReadScript(traits));
    XSFLIB_CHECK(RoundTrip(reordered) == traits);
}

// A block of one line with a name, and a block after it whose offset moves when the first one changes size.
Bytes OneLineFile(std::string_view text)
{
    return BuildScript({BuildBlock({{.parts = {0x4000, 0x0001}, .voices = {{10, 0}}}}, {"Name", text}),
                        BuildBlock({{.parts = {0x0000}, .voices = {{11, 0}}}}, {"After"})});
}

// The text of a line whose string no other part uses, longer and shorter, across each remainder of the padding to 4
// bytes, and empty. The string keeps its number.
void TestOneLine()
{
    const Bytes file = OneLineFile("Hi");
    for (const std::string_view text : {"", "a", "ab", "abc", "abcd", "abcde", "Hello there, a longer line"})
    {
        const Bytes edited = Edited(file, {{0, std::string(text)}});

        XSFLIB_CHECK(edited == OneLineFile(text));
        const std::vector<script::Line> lines = script::ReadLines(edited);
        XSFLIB_REQUIRE(lines.size() == 2);
        XSFLIB_CHECK(lines[0].text == text);
        XSFLIB_CHECK(lines[1].text == "After");
    }

    XSFLIB_CHECK(Edited(file, {{0, "Hi"}}) == file);
}

// A block of two lines that share string 1, after a string of a name.
Bytes SharedFile(std::vector<ScriptLine> lines, const std::vector<std::string_view>& strings)
{
    return BuildScript({BuildBlock(lines, strings)});
}

// The lines of a block that share string 1: line 0 and line 1 with a voice each.
std::vector<ScriptLine> SharingLines(uint16_t second_part)
{
    return {{.parts = {0x4000, 0x0001}, .voices = {{12, 0}}}, {.parts = {second_part}, .voices = {{13, 0}}}};
}

// The rules for a string that two lines share: a string keeps the uses that keep its text, a string whose every use
// changes gets the text of its first line, and the other new texts get new strings at the end, one for each text.
void TestSharedStrings()
{
    const Bytes file = SharedFile(SharingLines(0x0001), {"N", "Shared"});

    // One user changes: it gets a new string.
    XSFLIB_CHECK(Edited(file, {{1, "Mine"}}) == SharedFile(SharingLines(0x0002), {"N", "Shared", "Mine"}));
    XSFLIB_CHECK(Edited(file, {{0, "Mine"}}) == SharedFile({{.parts = {0x4000, 0x0002}, .voices = {{12, 0}}},
                                                            {.parts = {0x0001}, .voices = {{13, 0}}}},
                                                           {"N", "Shared", "Mine"}));

    // Every user to one text, and to two texts.
    XSFLIB_CHECK(Edited(file, {{0, "Both"}, {1, "Both"}}) == SharedFile(SharingLines(0x0001), {"N", "Both"}));
    XSFLIB_CHECK(Edited(file, {{0, "X"}, {1, "Y"}}) == SharedFile(SharingLines(0x0002), {"N", "X", "Y"}));

    // A string that is the line's text and its speaker's name keeps the name.
    const std::vector<ScriptLine> named = {{.parts = {0x4001, 0x0001}, .voices = {{14, 0}}}};
    XSFLIB_CHECK(Edited(SharedFile(named, {"N", "Ann"}), {{0, "Hi"}}) ==
                 SharedFile({{.parts = {0x4001, 0x0002}, .voices = {{14, 0}}}}, {"N", "Ann", "Hi"}));

    // Two lines of strings with other users get one new string for their one new text.
    const std::vector<ScriptLine> four = {{.parts = {0x0001}, .voices = {{15, 0}}},
                                          {.parts = {0x0001}, .voices = {{16, 0}}},
                                          {.parts = {0x0002}, .voices = {{17, 0}}},
                                          {.parts = {0x0002}, .voices = {{18, 0}}}};
    std::vector<ScriptLine> after = four;
    after[0].parts = {0x0003};
    after[2].parts = {0x0003};
    XSFLIB_CHECK(Edited(SharedFile(four, {"N", "A", "B"}), {{0, "Same"}, {2, "Same"}}) ==
                 SharedFile(after, {"N", "A", "B", "Same"}));
}

// The keyed file: the block and the directory keep their keys, and the bytes after the block stay.
void TestKeyedEdit()
{
    const Bytes expected(std::begin(sppwav::testing::kKeyedFileEdited), std::end(sppwav::testing::kKeyedFileEdited));

    XSFLIB_CHECK(Edited(KeyedFile(), {{1, "A longer second line, now edited."}}) == expected);
}

// The texts that SetTexts refuses, with the file unchanged.
void TestRefusedEdits()
{
    const script::ScriptFile plain = script::ReadScript(PlainFile());
    const auto error = [&plain](const Texts& texts)
    {
        script::ScriptFile file = plain;
        const std::string message =
            xsflib::testing::ErrorOf<xsflib::FormatError>([&] { script::SetTexts(file, texts); });
        XSFLIB_CHECK(file == plain);
        return message;
    };
    const std::string not_one = ": its text isn't one string, and sppwav changes only such texts";

    XSFLIB_CHECK(error({{0, "ok"}, {7, "x"}}) == "line 7: the script has 7 lines");
    XSFLIB_CHECK(error({{0, std::string(511, 'a')}}) ==
                 "line 0: the text has 511 bytes, and the game shows at most 510");
    XSFLIB_CHECK(error({{3, "two strings"}}) == "line 3" + not_one);
    XSFLIB_CHECK(error({{4, "missing string"}}) == "line 4" + not_one);
    XSFLIB_CHECK(error({{6, "no text part"}}) == "line 6" + not_one);

    const Bytes variable = BuildScript({BuildBlock({{.parts = {0x8000}, .voices = {{1, 0}}}}, {"x"})});
    script::ScriptFile file = script::ReadScript(variable);
    XSFLIB_CHECK(xsflib::testing::ErrorOf<xsflib::FormatError>([&] { script::SetTexts(file, {{0, "y"}}); }) ==
                 "line 0" + not_one);
}

// A block of one line, voice `number`, with the text "Line" and strings that no part uses, of `size` bytes: a multiple
// of 4.
std::vector<uint8_t> BlockOfSize(std::size_t size, uint32_t number)
{
    // The header, the offsets of the line, the voice record, the text record, and the offset and the record of "Line".
    // A string of n bytes uses 4 bytes of offset and 2 + n bytes, padded to 4.
    std::size_t left = size - (12 + 8 + 12 + 4 + 4 + 8);
    std::vector<std::string> fillers;
    while (left > 0)
    {
        const std::size_t n = left <= 406 ? left - 6 : (left - 408 < 8 ? 396 : 400);
        fillers.push_back(std::string(n, 'f'));
        left -= 4 + (2 + n + 3) / 4 * 4;
    }

    std::vector<std::string_view> strings = {"Line"};
    strings.insert(strings.end(), fillers.begin(), fillers.end());
    const std::vector<uint8_t> block = BuildBlock({{.parts = {0x0000}, .voices = {{number, 0}}}}, strings);
    XSFLIB_CHECK(block.size() == size);

    return block;
}

// The files of the limits: a text of 510 bytes and one of 511, a block of 16,352 bytes and one of 16,356. Blocks are
// 4-byte multiples, and 16,356 is the next size after the limit. The writer refuses the second text and the second
// block, and the test builds them. A block of one line follows. Its line is line 2 in both files: the game refuses the
// large block of the second file, and the lines of that block still count.
Bytes LimitsFile(bool over)
{
    const std::string text(over ? 511 : 510, 'a');

    return BuildScript({BuildBlock({{.parts = {0x0000}, .voices = {{over ? 1u : 0u, 0}}}}, {text}),
                        BlockOfSize(over ? script::kMaxBlockBytes + 4 : script::kMaxBlockBytes, over ? 3 : 2),
                        BuildBlock({{.parts = {0x0000}, .voices = {{4, 0}}}}, {"After"})});
}

void TestLimits()
{
    XSFLIB_CHECK(Edited(PlainFile(), {{0, std::string(510, 'a')}}).size() > PlainFile().size());

    const Bytes at = LimitsFile(false);
    const Bytes over = LimitsFile(true);
    const std::string over_block =
        "line 1 makes a block of 16356 bytes, 4 over the game's limit of 16352. Shorten its text.";

    XSFLIB_CHECK(RoundTrip(at) == at);
    XSFLIB_CHECK(xsflib::testing::ErrorOf<xsflib::FormatError>([&] { RoundTrip(over); }) == over_block);
    XSFLIB_CHECK(script::ReadLines(over)[2].place == 2);

    // A block of two lines and a block without lines over the limit. Each string uses 8,208 bytes: its offset and 8,204
    // bytes of record.
    const std::string half(8200, 'h');
    const Bytes two = BuildScript({BuildBlock({{.parts = {0x0000}}, {.parts = {0x0001}}}, {half, half})});
    XSFLIB_CHECK(xsflib::testing::ErrorOf<xsflib::FormatError>([&] { RoundTrip(two); }) ==
                 "lines 0 to 1 make a block of 16460 bytes, 108 over the game's limit of 16352. Shorten their texts.");
    const Bytes none = BuildScript({BuildBlock({}, {half, half})});
    XSFLIB_CHECK(xsflib::testing::ErrorOf<xsflib::FormatError>([&] { RoundTrip(none); }) ==
                 "a block without lines has 16428 bytes, 76 over the game's limit of 16352.");

    // An edit that makes a block one step too large.
    const Bytes edited = Edited(at, {{1, "Line"}});
    XSFLIB_CHECK(edited == at);
    XSFLIB_CHECK(xsflib::testing::ErrorOf<xsflib::FormatError>([&] { Edited(at, {{1, "Line!!!"}}); }) == over_block);
}

// The edits of the tests in one file, for a run of the game's code: the blocks of TestOneLine and TestSharedStrings.
Bytes EditsFile()
{
    const Bytes one = OneLineFile("Hi");
    std::vector<Bytes> blocks;
    script::ScriptFile records = script::ReadScript(one);
    const script::ScriptFile shared = script::ReadScript(SharedFile(SharingLines(0x0001), {"N", "Shared"}));
    for (int copy = 0; copy < 4; ++copy)
    {
        // The game finds a block by its identifier. Each copy gets the next one, as BuildScript numbers them.
        records.blocks.push_back(shared.blocks[0]);
        records.blocks.back().identifier[4] = static_cast<uint8_t>(records.blocks.size() - 1);
    }

    // Line 2 and 3 are the first copy, 4 and 5 the second and so on.
    script::SetTexts(records, {{0, "abcde"}, {3, "Mine"}, {4, "Both"}, {5, "Both"}, {6, "X"}, {7, "Y"}, {8, "Z"}});

    return script::WriteScript(records);
}

void TestEditsFile()
{
    const std::vector<script::Line> lines = script::ReadLines(EditsFile());

    XSFLIB_REQUIRE(lines.size() == 10);
    const std::vector<std::string_view> texts = {"abcde", "After", "Shared", "Mine", "Both",
                                                 "Both",  "X",     "Y",      "Z",    "Shared"};
    for (std::size_t line = 0; line < lines.size(); ++line)
    {
        XSFLIB_CHECK(lines[line].place == line);
        XSFLIB_CHECK(lines[line].text == texts[line]);
    }
}

// The files of --write, and the list of their clips.
int WriteFilesFor(const std::filesystem::path& folder)
{
    const std::vector<std::pair<const char*, Bytes>> files = {
        {"edits.dbin2", EditsFile()},
        {"keyed.dbin2", Edited(KeyedFile(), {{1, "A longer second line, now edited."}})},
        {"limits_at.dbin2", LimitsFile(false)},
        {"limits_over.dbin2", LimitsFile(true)}};
    std::vector<script::Script> scripts;
    for (const auto& [name, bytes] : files)
    {
        if (std::string_view(name) != "limits_over.dbin2")
        {
            scripts.push_back({.path = name, .lines = script::ReadLines(bytes)});
        }
    }

    const std::string list = script::ListClips(scripts, 100).text;
    std::vector<std::pair<const char*, Bytes>> written = files;
    written.emplace_back("expected.tsv", Bytes(list.begin(), list.end()));

    return xsflib::testing::WriteFiles("script_file --write", folder, written);
}

} // namespace

int main(int argc, char** argv)
{
    if (const std::optional<std::filesystem::path> folder = xsflib::testing::WriteFolder(argc, argv))
    {
        return WriteFilesFor(*folder);
    }

    return xsflib::testing::RunTest("script_file",
                                    []
                                    {
                                        TestRoundTrip();
                                        TestFourthWord();
                                        TestBlocksInAnotherOrder();
                                        TestOneLine();
                                        TestSharedStrings();
                                        TestKeyedEdit();
                                        TestRefusedEdits();
                                        TestLimits();
                                        TestEditsFile();
                                    });
}

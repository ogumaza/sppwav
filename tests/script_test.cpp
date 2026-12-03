// SPDX-License-Identifier: MIT

// The scripts of New Love Plus+ (CTR-P-BLPJ) on files that the test builds: the lines that play voices, the numbers of
// the clips, and the list of the clips (clips.tsv).
//
//     sppwav_script_test                   runs the tests
//     sppwav_script_test --write <folder>  writes the script data files of the tests into <folder>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "xsflib/binary.h"
#include "xsflib/testing/check.h"
#include "xsflib/testing/write_mode.h"

#include "script_files.h"
#include "sppwav/script/clip_list.h"
#include "sppwav/script/lines.h"

namespace
{

using sppwav::script::ClipOfNumber;
using sppwav::script::Line;
using sppwav::script::ListClips;
using sppwav::script::ReadLines;
using sppwav::script::Script;
using sppwav::testing::ScriptBlock;
using sppwav::testing::ScriptFile;

// A file of two blocks, with the parts and the voices that a line can have:
// - a line with a name and a text, and one with a text alone;
// - a line without a voice;
// - a text of two strings, one with every character that the list escapes, with parts of the other kinds between them;
// - a part whose string the block doesn't have;
// - a line that names a clip twice, a number of the second range, and two numbers that are no clips.
std::vector<uint8_t> PlainFile()
{
    const std::vector<std::string_view> strings = {"Name", "Hello", "tab\tline\nreturn\rback\\slash", "\xE3\x81\x82!"};

    return ScriptFile({
        ScriptBlock({{.parts = {0x4000, 0x0001}, .voices = {{7, 0}}},
                     {.parts = {0x4000, 0x0002}},
                     {.parts = {0x0003}, .voices = {{0x10000001, 0}, {7, 500}}},
                     {.parts = {0x0002, 0x2001, 0x6001, 0xC001, 0x0003}, .voices = {{3, 0}, {3, 100}}}},
                    strings),
        ScriptBlock({{.parts = {0x4001, 0x0004}, .voices = {{2, 0}}},
                     {.parts = {0x0000}, .voices = {{0xFFFF0001, 0}, {9, 0}, {0x20000003, 0}}},
                     {.voices = {{7, 0}}}},
                    strings),
    });
}

// The file of one block and two lines, stored with keys: 1F 35 52 C7 for the directory and 9B 02 E4 6D for the block.
constexpr uint8_t kKeyedFile[] = {
    0x44, 0x42, 0x4E, 0x32, 0x1F, 0x35, 0x52, 0xC7, 0xE0, 0x74, 0x8A, 0xA6, 0x3B, 0x51, 0x6E, 0x03, 0x01, 0x00,
    0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x57, 0x6D, 0x8A, 0x3E, 0x34, 0x51, 0xE5, 0x75, 0x53, 0x44, 0x4C, 0x32,
    0x9B, 0x02, 0xE4, 0x6D, 0xBE, 0xE0, 0x49, 0x28, 0x4F, 0xB6, 0x98, 0x94, 0x23, 0x05, 0x29, 0xA2, 0x72, 0x96,
    0xFD, 0xF1, 0x03, 0x6A, 0x4C, 0x4E, 0xD7, 0xB9, 0xDD, 0x16, 0x26, 0x4A, 0xB1, 0xCA, 0xB7, 0x1E, 0x00, 0x56,
    0x8B, 0x6F, 0xD1, 0xF8, 0xDA, 0xFF, 0x65, 0x46, 0x6B, 0xD0, 0xB4, 0xD8, 0x3F, 0x20, 0x45, 0xAC, 0x8E, 0xB3,
    0x19, 0xFB, 0x1F, 0x86, 0x68, 0x8C, 0xF3, 0xD7, 0xF9, 0x61, 0x53, 0x16, 0xCD, 0xAF, 0xD3, 0x3A, 0x0C, 0x40,
    0xA7, 0x8B, 0xAD, 0x14, 0xF6, 0xE0, 0x81, 0x66, 0xD1, 0x81, 0xB9, 0x97, 0x3E, 0x3D, 0x76, 0x9C, 0xC2, 0xAB,
    0x15, 0x71, 0x52, 0xD0, 0xF7, 0xDC, 0x2F, 0x9C, 0x74, 0x18, 0x3B, 0xAF, 0x9C, 0xBB, 0xCF, 0x3A, 0x51, 0x32,
    0xA6, 0x8B, 0xC9, 0x2A, 0x46, 0x5E, 0xF8, 0x5F, 0xD0, 0x6F, 0x8F, 0x7F, 0x19, 0x3D, 0x77, 0x8C, 0xA7, 0x99,
    0x71, 0x47, 0x20, 0xD1, 0x80, 0xB2, 0x44, 0x64, 0x52, 0xFD, 0x09, 0xB0,
};

std::vector<uint8_t> KeyedFile()
{
    return {std::begin(kKeyedFile), std::end(kKeyedFile)};
}

Script PlainScript()
{
    return {.path = "plain.dbin2", .lines = ReadLines(PlainFile())};
}

void CheckLine(const Line& line, std::size_t place, const std::vector<uint32_t>& numbers, std::string_view text)
{
    XSFLIB_CHECK(line.place == place);
    XSFLIB_CHECK(line.numbers == numbers);
    XSFLIB_CHECK(line.text == text);
}

void TestLines()
{
    const std::vector<Line> lines = ReadLines(PlainFile());

    XSFLIB_REQUIRE(lines.size() == 6);
    CheckLine(lines[0], 0, {7}, "Hello");
    CheckLine(lines[1], 2, {0x10000001, 7}, "\xE3\x81\x82!");
    CheckLine(lines[2], 3, {3, 3}, "tab\tline\nreturn\rback\\slash\xE3\x81\x82!");
    CheckLine(lines[3], 4, {2}, "");
    CheckLine(lines[4], 5, {0xFFFF0001, 9, 0x20000003}, "Name");
    CheckLine(lines[5], 6, {7}, "");
}

// The bytes of a file with keys. Both of its parts are long enough for every byte of the key and for the product of its
// last byte to pass 8 bits.
void TestKeys()
{
    const std::vector<Line> lines = ReadLines(KeyedFile());

    XSFLIB_REQUIRE(lines.size() == 2);
    CheckLine(lines[0], 0, {1}, "The first made-up line.");
    CheckLine(lines[1], 1, {70000, 0x10000002}, "The second\nhas two voices.");
}

void TestClipNumbers()
{
    constexpr std::size_t kCount = 90000;

    XSFLIB_CHECK(ClipOfNumber(0, kCount) == 0u);
    XSFLIB_CHECK(ClipOfNumber(89999, kCount) == 89999u);
    XSFLIB_CHECK(!ClipOfNumber(90000, kCount));
    XSFLIB_CHECK(ClipOfNumber(0x10000000, kCount) == 84867u);
    XSFLIB_CHECK(ClipOfNumber(0x10000000 + 5132, kCount) == 89999u);
    XSFLIB_CHECK(!ClipOfNumber(0x10000000 + 5133, kCount));
    XSFLIB_CHECK(!ClipOfNumber(0x10FFFFFF, kCount));
    XSFLIB_CHECK(!ClipOfNumber(0x11000000, kCount));
    XSFLIB_CHECK(!ClipOfNumber(0xFFFF0000, kCount));
    XSFLIB_CHECK(!ClipOfNumber(0xFFFFFFFF, kCount));
    XSFLIB_CHECK(!ClipOfNumber(0x10000000, 84867));
}

// A part of a text that isn't in the script, text that isn't UTF-8, other files, and files that end anywhere before
// their last record.
void TestRefused()
{
    const auto error = [](const std::vector<uint8_t>& file)
    {
        return xsflib::testing::ErrorOf<xsflib::FormatError>([&file] { ReadLines(file); });
    };
    const auto one_line = [](uint16_t part, std::string_view string, uint32_t voice_count)
    {
        sppwav::testing::ScriptLine line = {.parts = {part}};
        line.voices.resize(voice_count);
        return ScriptFile({ScriptBlock({line}, {string})});
    };

    XSFLIB_CHECK(error(one_line(0x8000, "x", 1)) == "a line's text contains a variable, which sppwav doesn't support");
    XSFLIB_CHECK(error(one_line(0, "\x82\xA0", 1)) == "a line's text isn't UTF-8");
    XSFLIB_CHECK(ReadLines(one_line(0x8000, "\x82\xA0", 0)).empty());
    XSFLIB_CHECK(ReadLines(ScriptFile({})).empty());

    XSFLIB_CHECK(error({}) == "not a script of New Love Plus+: DBN2 is missing");
    XSFLIB_CHECK(error({'S', 'B', 'N', '2', 0, 0, 0, 0, 0, 0, 0, 0}) ==
                 "not a script of New Love Plus+: DBN2 is missing");
    XSFLIB_CHECK(error(ScriptFile({std::vector<uint8_t>(16)})) == "not a script of New Love Plus+: SDL2 is missing");

    const std::vector<uint8_t> file = one_line(0, "x", 1);
    for (std::size_t size = 8; size < file.size(); ++size)
    {
        XSFLIB_CHECK(error({file.begin(), file.begin() + static_cast<std::ptrdiff_t>(size)}) ==
                     "the script is cut short or damaged");
    }
}

void TestList()
{
    const std::vector<Script> scripts = {{.path = "keyed\t.dbin2", .lines = ReadLines(KeyedFile())}, PlainScript()};

    const sppwav::script::ClipList list = ListClips(scripts, 11);

    XSFLIB_CHECK(list.clips_with_line == 5);
    XSFLIB_CHECK(list.text ==
                 "clip\tscript\tline\ttext\n"
                 "00\t\t\t\n"
                 "01\tkeyed\\t.dbin2\t0\tThe first made-up line.\n"
                 "02\tplain.dbin2\t4\t\n"
                 "03\tplain.dbin2\t3\ttab\\tline\\nreturn\\rback\\\\slash\xE3\x81\x82!\n"
                 "04\t\t\t\n"
                 "05\t\t\t\n"
                 "06\t\t\t\n"
                 "07\tplain.dbin2\t0\tHello\n"
                 "07\tplain.dbin2\t2\t\xE3\x81\x82!\n"
                 "07\tplain.dbin2\t6\t\n"
                 "08\t\t\t\n"
                 "09\tplain.dbin2\t5\tName\n"
                 "10\t\t\t\n");
    XSFLIB_CHECK(ListClips({}, 0).text == "clip\tscript\tline\ttext\n");

    // The clips of the numbers 0x10000001 and 0x10000002 in a pack of 84,870 clips, the last two.
    const std::string long_list = ListClips(scripts, 84870).text;
    XSFLIB_CHECK(
        long_list.ends_with("84867\t\t\t\n"
                            "84868\tplain.dbin2\t2\t\xE3\x81\x82!\n"
                            "84869\tkeyed\\t.dbin2\t1\tThe second\\nhas two voices.\n"));
}

} // namespace

int main(int argc, char** argv)
{
    if (const std::optional<std::filesystem::path> folder = xsflib::testing::WriteFolder(argc, argv))
    {
        return xsflib::testing::WriteFiles("script --write", *folder,
                                           {{"plain.dbin2", PlainFile()}, {"keyed.dbin2", KeyedFile()}});
    }

    return xsflib::testing::RunTest("script",
                                    []
                                    {
                                        TestLines();
                                        TestKeys();
                                        TestClipNumbers();
                                        TestRefused();
                                        TestList();
                                    });
}

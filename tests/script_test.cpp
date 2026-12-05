// SPDX-License-Identifier: MIT

// The scripts of New Love Plus+ (CTR-P-BLPJ) on files that the test builds: the lines that play voices, the numbers of
// the clips, and the list of the clips (clips.tsv).
//
//     sppwav_script_test                   runs the tests
//     sppwav_script_test --write <folder>  writes the script data files of the tests into <folder>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "xsflib/binary.h"
#include "xsflib/testing/check.h"
#include "xsflib/testing/write_mode.h"

#include "script_files.h"
#include "script_samples.h"
#include "sppwav/script/clip_list.h"
#include "sppwav/script/lines.h"

namespace
{

using sppwav::script::ClipOfNumber;
using sppwav::script::ClipRow;
using sppwav::script::Line;
using sppwav::script::ListClips;
using sppwav::script::ReadClipList;
using sppwav::script::ReadLines;
using sppwav::script::ReadScript;
using sppwav::script::Script;
using sppwav::script::TextsOfRows;
using sppwav::testing::BuildBlock;
using sppwav::testing::BuildScript;
using sppwav::testing::KeyedFile;
using sppwav::testing::PlainFile;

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
// the end of their last block. The 4 bytes after the block aren't read.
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
        return BuildScript({BuildBlock({line}, {string})});
    };

    XSFLIB_CHECK(error(one_line(0x8000, "x", 1)) == "a line's text contains a variable, which sppwav doesn't support");
    XSFLIB_CHECK(error(one_line(0, "\x82\xA0", 1)) == "a line's text isn't UTF-8");
    XSFLIB_CHECK(ReadLines(one_line(0x8000, "\x82\xA0", 0)).empty());
    XSFLIB_CHECK(ReadLines(BuildScript({})).empty());

    XSFLIB_CHECK(error({}) == "not a script of New Love Plus+: DBN2 is missing");
    XSFLIB_CHECK(error({'S', 'B', 'N', '2', 0, 0, 0, 0, 0, 0, 0, 0}) ==
                 "not a script of New Love Plus+: DBN2 is missing");
    XSFLIB_CHECK(error(BuildScript({std::vector<uint8_t>(16)})) == "not a script of New Love Plus+: SDL2 is missing");

    const std::vector<uint8_t> file = one_line(0, "x", 1);
    XSFLIB_REQUIRE(file.size() == 80);
    XSFLIB_CHECK(ReadLines({file.begin(), file.end() - 4}).size() == 1);
    for (std::size_t size = 8; size < file.size() - 4; ++size)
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

// The rows of a list: the byte order mark, the carriage returns, the empty rows, the rows that name no line and the
// escapes. Leading zeros and quotes stay.
void TestReadList()
{
    const std::string list =
        "\xEF\xBB\xBF"
        "clip\tscript\tline\ttext\r\n"
        "00\t\t\t\r\n"
        "01\n"
        "\n"
        "007\ta\\\\b\\t.dbin2\t002\t\"say\" hi\\n\\r\\t\\\\\r\n"
        "8\tplain.dbin2\t0\t";

    const sppwav::script::ClipRows read = ReadClipList(list);

    XSFLIB_CHECK(read.errors.empty());
    XSFLIB_REQUIRE(read.rows.size() == 2);
    XSFLIB_CHECK(read.rows[0].row == 5);
    XSFLIB_CHECK(read.rows[0].clip == 7);
    XSFLIB_CHECK(read.rows[0].script == "a\\b\t.dbin2");
    XSFLIB_CHECK(read.rows[0].line == 2);
    XSFLIB_CHECK(read.rows[0].text == "\"say\" hi\n\r\t\\");
    XSFLIB_CHECK(read.rows[1].row == 6);
    XSFLIB_CHECK(read.rows[1].clip == 8);
    XSFLIB_CHECK(read.rows[1].script == "plain.dbin2");
    XSFLIB_CHECK(read.rows[1].line == 0);
    XSFLIB_CHECK(read.rows[1].text.empty());

    // The list that ListClips writes reads back as its rows.
    const std::string written = ListClips(std::vector<sppwav::script::Script>{PlainScript()}, 11).text;
    const sppwav::script::ClipRows back = ReadClipList(written);
    XSFLIB_CHECK(back.errors.empty());
    XSFLIB_REQUIRE(back.rows.size() == 6);
    XSFLIB_CHECK(back.rows[1].text == "tab\tline\nreturn\rback\\slash\xE3\x81\x82!");
}

// A list that isn't one, and each row that ReadClipList refuses.
void TestRefusedList()
{
    const auto error = [](std::string_view list)
    {
        return xsflib::testing::ErrorOf<xsflib::FormatError>([list] { ReadClipList(list); });
    };
    const std::string columns =
        "the first row isn't the names of the columns of clips.tsv: clip, script, line and "
        "text, separated by tabs";

    XSFLIB_CHECK(error("") == columns);
    XSFLIB_CHECK(error("clip\tscript\tline\n") == columns);
    XSFLIB_CHECK(error("clip,script,line,text\n") == columns);
    XSFLIB_CHECK(error("clip\tscript\tline\ttext\n1\ta.dbin2\t0\t\x82\xA0\n") == "the list isn't UTF-8 text");

    const sppwav::script::ClipRows read = ReadClipList(
        "clip\tscript\tline\ttext\n"
        "x\ta.dbin2\t0\tt\n"
        "-1\ta.dbin2\t0\tt\n"
        "1\ta.dbin2\tx\tt\n"
        "1\ta.dbin2\t\tt\n"
        "1\t\t0\tt\n"
        "1\t\t\tt\n"
        "1\ta.dbin2\t0\n"
        "1\ta.dbin2\t0\tt\textra\n"
        "1\ta.dbin2\t0\ta\\qb\n"
        "1\ta.dbin2\t0\ta\\\n"
        "1\ta\\x.dbin2\t0\ta\n");

    const std::string backslash = ": a backslash isn't one of \\t, \\n, \\r and \\\\. Write a backslash as \\\\.";
    XSFLIB_CHECK(read.rows.empty());
    XSFLIB_CHECK(read.errors ==
                 std::vector<std::string>({"row 2: the clip 'x' isn't a number", "row 3: the clip '-1' isn't a number",
                                           "row 4: the line 'x' isn't a number", "row 5: the line '' isn't a number",
                                           "row 6: it has a line or a text and no script",
                                           "row 7: it has a line or a text and no script",
                                           "row 8: it has 3 columns, not 4", "row 9: it has 5 columns, not 4",
                                           "row 10" + backslash, "row 11" + backslash, "row 12" + backslash}));
}

// The texts that rows set in the two files of the tests: unchanged rows, two rows of one line that agree, and a changed
// and an unchanged row of one line.
void TestTextsOfRows()
{
    const std::map<std::string, sppwav::script::ScriptFile> scripts = {{"plain.dbin2", ReadScript(PlainFile())},
                                                                       {"keyed.dbin2", ReadScript(KeyedFile())}};
    const std::vector<ClipRow> rows = {
        {.row = 2, .clip = 7, .script = "plain.dbin2", .line = 0, .text = "Hello"},
        {.row = 3, .clip = 7, .script = "plain.dbin2", .line = 0, .text = "Hi"},
        {.row = 4, .clip = 84868, .script = "plain.dbin2", .line = 2, .text = "\xE3\x81\x82!"},
        {.row = 5, .clip = 7, .script = "plain.dbin2", .line = 2, .text = "Other"},
        {.row = 6, .clip = 84868, .script = "plain.dbin2", .line = 2, .text = "Other"},
        {.row = 7, .clip = 1, .script = "keyed.dbin2", .line = 0, .text = "New"},
        {.row = 8, .clip = 9, .script = "plain.dbin2", .line = 5, .text = std::string(510, 'a')},
    };

    const sppwav::script::ListTexts texts = TextsOfRows(rows, scripts);

    XSFLIB_CHECK(texts.errors.empty());
    using Lines = std::map<std::size_t, std::string>;
    const std::map<std::string, Lines> expected = {
        {"keyed.dbin2", {{0, "New"}}}, {"plain.dbin2", {{0, "Hi"}, {2, "Other"}, {5, std::string(510, 'a')}}}};
    XSFLIB_CHECK(texts.texts == expected);
    XSFLIB_CHECK(TextsOfRows({rows.data(), 1}, scripts).texts.empty());
}

// The rows of texts with quotes, as Excel saves them: the field in quotes, and each quote inside doubled. A row whose
// text is the script's text in that form is unchanged. A changed row sets its text as written, quotes and all.
void TestQuotedRows()
{
    const std::map<std::string, sppwav::script::ScriptFile> scripts = {
        {"quotes.dbin2", ReadScript(BuildScript({BuildBlock({{.parts = {0x0000}, .voices = {{1, 0}}},
                                                             {.parts = {0x0001}, .voices = {{2, 0}}},
                                                             {.parts = {0x0002}, .voices = {{3, 0}}}},
                                                            {"Say \"hi\"", "\"Quoted\"", "a \"b\" c"})}))}};
    const std::vector<ClipRow> rows = {
        {.row = 2, .clip = 1, .script = "quotes.dbin2", .line = 0, .text = "\"Say \"\"hi\"\"\""},
        {.row = 3, .clip = 2, .script = "quotes.dbin2", .line = 1, .text = "\"\"\"Quoted\"\"\""},
        {.row = 4, .clip = 2, .script = "quotes.dbin2", .line = 1, .text = "\"Quoted\""},
        {.row = 5, .clip = 3, .script = "quotes.dbin2", .line = 2, .text = "\"a \"\"b\"\" d\""},
    };

    const sppwav::script::ListTexts texts = TextsOfRows(rows, scripts);

    XSFLIB_CHECK(texts.errors.empty());
    using Lines = std::map<std::size_t, std::string>;
    const std::map<std::string, Lines> expected = {{"quotes.dbin2", {{2, "\"a \"\"b\"\" d\""}}}};
    XSFLIB_CHECK(texts.texts == expected);
}

// The rows that don't fit the scripts.
void TestRefusedRows()
{
    const std::map<std::string, sppwav::script::ScriptFile> scripts = {
        {"plain.dbin2", ReadScript(PlainFile())},
        {"variable.dbin2",
         ReadScript(BuildScript({BuildBlock({{.parts = {0x8001}, .voices = {{1, 0}}}}, {"x", "y"})}))}};
    const std::vector<ClipRow> rows = {
        {.row = 2, .clip = 7, .script = "missing.dbin2", .line = 0, .text = "x"},
        {.row = 10, .clip = 1, .script = "variable.dbin2", .line = 0, .text = "x"},
        {.row = 11, .clip = 1, .script = "variable.dbin2", .line = 0, .text = "y"},
        {.row = 3, .clip = 7, .script = "missing.dbin2", .line = 1, .text = "x"},
        {.row = 4, .clip = 7, .script = "plain.dbin2", .line = 7, .text = "x"},
        {.row = 5, .clip = 8, .script = "plain.dbin2", .line = 0, .text = "Hello"},
        {.row = 6, .clip = 7, .script = "plain.dbin2", .line = 1, .text = "x"},
        {.row = 7, .clip = 9, .script = "plain.dbin2", .line = 5, .text = std::string(511, 'a')},
        {.row = 8, .clip = 9, .script = "plain.dbin2", .line = 5, .text = "a"},
        {.row = 9, .clip = 9, .script = "plain.dbin2", .line = 5, .text = "b"},
    };

    const sppwav::script::ListTexts texts = TextsOfRows(rows, scripts);

    const std::string only_text = ". Only the text column is imported.";
    XSFLIB_CHECK(texts.errors ==
                 std::vector<std::string>({"row 2: the script folder has no missing.dbin2",
                                           "variable.dbin2: a line's text contains a variable, which sppwav doesn't "
                                           "support",
                                           "row 4: plain.dbin2 has 7 lines. It has no line 7.",
                                           "row 5: line 0 of plain.dbin2 doesn't play clip 8" + only_text,
                                           "row 6: line 1 of plain.dbin2 doesn't play clip 7" + only_text,
                                           "row 7: the text has 511 bytes, and the game shows at most 510",
                                           "rows 8 and 9 change line 5 of plain.dbin2 to different texts"}));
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
                                        TestReadList();
                                        TestRefusedList();
                                        TestTextsOfRows();
                                        TestQuotedRows();
                                        TestRefusedRows();
                                    });
}

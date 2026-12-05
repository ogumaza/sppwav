// SPDX-License-Identifier: MIT

// The list of a pack's clips with the lines of the scripts that play them (clips.tsv), and the texts that an edited
// list sets.

#pragma once

#include <cstddef>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "sppwav/script/file.h"
#include "sppwav/script/lines.h"

namespace sppwav::script
{

// A script data file: its path below the folder of scripts, with slashes, and its lines that play a voice.
struct Script
{
    std::string path;
    std::vector<Line> lines;
};

// The list, and the count of the clips that a line plays.
struct ClipList
{
    std::string text;
    std::size_t clips_with_line = 0;
};

// The list of the clips of a pack of `clip_count` clips: UTF-8 text of columns separated by tabs, with a first row of
// their names and a line feed after each row. The columns are the clip's name (spp::ClipName), the path of the script,
// the line's place in the script and the line's text. There's one row for each pair of a clip and a line that
// plays it, in the order of the clips, of `scripts` and of the lines. A clip that no line plays has one row with the
// other columns empty. A tab, a line feed, a carriage return and a backslash in a path or a text are written as \t, \n,
// \r and two backslashes.
ClipList ListClips(std::span<const Script> scripts, std::size_t clip_count);

// A row of a list that names a line.
struct ClipRow
{
    std::size_t row = 0;  // the row's place in the file, from 1 for the column names, as a spreadsheet counts rows
    std::size_t clip = 0; // the clip
    std::string script;   // the path of the script
    std::size_t line = 0; // the line's place in the script
    std::string text;     // the text
};

// The rows of a list and the errors of the rows that ReadClipList refuses.
struct ClipRows
{
    std::vector<ClipRow> rows;
    std::vector<std::string> errors;
};

// The rows of `list`, a list in the form that ListClips writes, that name a line. A byte order mark at the start and a
// carriage return at the end of a row are dropped, and so is an empty row. A row with the clip alone, or with the other
// three fields empty, names no line and is skipped. The clip and the line are decimal numbers. The path and the text
// are unescaped, and no quoting is undone. Each row that isn't valid gets an error in the result. The error names the
// row: a row without four fields, a number that isn't one, a row with a line or a text and no script, and a backslash
// that isn't one of the four escapes. Throws xsflib::FormatError when the list isn't UTF-8 or the first row isn't the
// names of the columns.
ClipRows ReadClipList(std::string_view list);

// The texts that `rows` set, and the errors of the rows that don't fit the scripts.
struct ListTexts
{
    std::map<std::string, std::map<std::size_t, std::string>> texts; // by the path of the script and the line's place
    std::vector<std::string> errors;
};

// The texts that `rows` set in `scripts`, the files of the scripts by their paths. A row's clip must be the clip of a
// voice of its line (ClipOfNumber, in a pack of any size). A row whose text is the line's text in the script sets
// nothing. So does a row whose text is the line's text in quotes, with each quote inside doubled: Excel saves a field
// with a quote that way, and a user may not have edited the row. A changed row sets its text as written. The rows of
// one line that differ from the script must agree. The first row of a script that `scripts` doesn't have gets an
// error. A script that LinesOf refuses gets one error, with its path. A row also gets an error for a line beyond the
// script's lines, a clip that the line doesn't play, a text over kMaxTextBytes, and a text of a line that another row
// sets to another text.
ListTexts TextsOfRows(std::span<const ClipRow> rows, const std::map<std::string, ScriptFile>& scripts);

} // namespace sppwav::script

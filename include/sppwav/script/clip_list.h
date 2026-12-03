// SPDX-License-Identifier: MIT

// The list of a pack's clips with the lines of the scripts that play them (clips.tsv).

#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <vector>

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

} // namespace sppwav::script

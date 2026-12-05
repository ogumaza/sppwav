// SPDX-License-Identifier: MIT

// The lines of a script data file (`.dbin2`) of New Love Plus+ (CTR-P-BLPJ) that play clips of the voice pack. `file.h`
// describes the file.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "sppwav/script/file.h"

namespace sppwav::script
{

// A line that plays at least one voice.
struct Line
{
    std::size_t place = 0;         // the line's place among all the lines of the file, from 0
    std::vector<uint32_t> numbers; // the numbers of its voices, as the file has them
    std::string text;              // its text, in UTF-8
};

// The lines of `file` that play a voice, in the order of the directory and of the lines in each block. The game adds
// nothing to a text for a part whose string the block doesn't have (0x6ee60c), and LinesOf doesn't either. Throws
// xsflib::FormatError for a line whose text contains a variable or isn't UTF-8.
std::vector<Line> LinesOf(const ScriptFile& file);

// The lines of the script data file `dbin2` that play a voice: LinesOf(ReadScript(dbin2)). Throws xsflib::FormatError
// if the file isn't valid, and for a line whose text contains a variable or isn't UTF-8.
std::vector<Line> ReadLines(std::span<const uint8_t> dbin2);

// The clip of the pack for `number`, the number of a voice in a line, in a pack of `clip_count` clips. The number
// 0x10000000 + n is clip 84867 + n (0x6f4aec). Returns nothing for a number that isn't a clip of the pack.
std::optional<std::size_t> ClipOfNumber(uint32_t number, std::size_t clip_count);

} // namespace sppwav::script

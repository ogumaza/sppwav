// SPDX-License-Identifier: MIT

// The lines of a script data file (`.dbin2`) of New Love Plus+ (CTR-P-BLPJ) that play clips of the voice pack. The
// game has these files in `/script/bin/`. The layout is as the game's code reads it, in code.bin loaded at 0x100000.
// All the numbers are big-endian.
//
// - The file starts with a directory: "DBN2", a key of 4 bytes, the count of blocks (0x6ef004) and a 32-bit word that
//   this code doesn't read. An entry of 16 bytes follows for each block: 8 bytes of identifier, then the offset of the
//   block in the file and its size, two 32-bit words (0x6ed118, 0x6ed12c).
// - A block starts with "SDL2" and a key of 4 bytes. Then come two 16-bit counts, of lines and of strings (0x6ec884,
//   0x6ec904). For each line, two 32-bit words follow: the offsets of its text record and its voice record in the block
//   (0x6ec8a4). The 32-bit offset of each string comes last (0x6ec920).
// - A text record is a 16-bit count and that many 16-bit parts (0x6ee498, 0x6ee4d0). Bits 13 and 14 of a part select
//   what the part belongs to: 0 is the line itself (0x6ee710), and 2 is the name of the speaker (0x6ee720). With bit 15
//   clear, the low 13 bits are the number of a string (0x6ee604). With bit 15 set, they're the number of a variable of
//   the game (0x6ee530). The text is the strings of its parts, one after another.
// - A string is a 16-bit count of bytes and the bytes, in UTF-8.
// - A voice record is a 32-bit count, then two 32-bit words for each voice: the number of a clip and a delay
//   (0x6edcc8 to 0x6edcf8).
//
// In the directory and in each block, the bytes from 8 on are stored combined with the key by an exclusive or. The byte
// for offset o is key[o % 3] + key[3] * (o / 3), in 8 bits (0x6ee010, 0x6ee074).

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace sppwav::script
{

// A line that plays at least one voice.
struct Line
{
    std::size_t place = 0;         // the line's place among all the lines of the file, from 0
    std::vector<uint32_t> numbers; // the numbers of its voices, as the file has them
    std::string text;              // its text, in UTF-8
};

// The lines of the script data file `dbin2` that play a voice, in the order of the directory and of the lines in each
// block. Throws xsflib::FormatError if the file isn't valid, and for a line whose text contains a variable or isn't
// UTF-8.
std::vector<Line> ReadLines(std::span<const uint8_t> dbin2);

// The clip of the pack for `number`, the number of a voice in a line, in a pack of `clip_count` clips. The number
// 0x10000000 + n is clip 84867 + n (0x6f4aec). Returns nothing for a number that isn't a clip of the pack.
std::optional<std::size_t> ClipOfNumber(uint32_t number, std::size_t clip_count);

} // namespace sppwav::script

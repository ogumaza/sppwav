// SPDX-License-Identifier: MIT

// A script data file (`.dbin2`) of New Love Plus+ (CTR-P-BLPJ): its records, read and written in the layout of the
// game's files. The game has these files in `/script/bin/`. The layout is as the game's code reads it, in code.bin
// loaded at 0x100000. All the numbers are big-endian.
//
// - The file starts with a directory: "DBN2", a key of 4 bytes, the count of blocks (0x6ef004) and the count of blocks
//   again. An entry of 16 bytes follows for each block: 8 bytes of identifier, then the offset of the block in the file
//   and its size, two 32-bit words (0x6ed118, 0x6ed12c).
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
//
// The game's files have one layout, and WriteScript writes it. The blocks follow the directory in its order, each at a
// multiple of 8 bytes. In a block, the voice records of the lines come first, then their text records, then the
// strings, each in the order of the tables. A text record and a string end with zeros to a multiple of 4 bytes. The 4
// bytes after a block whose size isn't a multiple of 8 aren't zeros, and the game reads none of them.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace sppwav::script
{

// The size of the buffer that the game reads a block into (0x3fe0 at 0x6ef0a0). The game's read refuses a larger block
// (0x6ee954).
inline constexpr std::size_t kMaxBlockBytes = 16352;

// The most bytes that the text of a line can have. The game copies a line's text into a buffer of 512 bytes (0x6efbf0),
// and leaves out a string that doesn't fit with the end of the text (0x6ee628).
inline constexpr std::size_t kMaxTextBytes = 510;

// The bits of a part of a text record: bit 15 marks a variable, bits 13 and 14 the kind of the part, and the low 13
// bits are the number of a string or of a variable.
inline constexpr uint16_t kPartVariable = 0x8000;
inline constexpr uint16_t kPartKind = 0x6000;
inline constexpr uint16_t kPartNumber = 0x1FFF;

// A voice of a line: the number of a clip, and a delay.
struct Voice
{
    uint32_t number = 0;
    uint32_t delay = 0;

    bool operator==(const Voice&) const = default;
};

// A line of a block: the parts of its text record, and its voices.
struct LineRecord
{
    std::vector<uint16_t> parts;
    std::vector<Voice> voices;

    bool operator==(const LineRecord&) const = default;
};

// A block of lines.
struct Block
{
    std::array<uint8_t, 8> identifier = {};
    std::array<uint8_t, 4> key = {};
    std::vector<LineRecord> lines;
    std::vector<std::string> strings; // the bytes of each string
    std::vector<uint8_t> padding;     // the bytes after the block to the next multiple of 8 in the file, as stored

    bool operator==(const Block&) const = default;
};

// The records of a script data file.
struct ScriptFile
{
    std::array<uint8_t, 4> key = {}; // the key of the directory
    std::vector<Block> blocks;       // in the order of the directory

    bool operator==(const ScriptFile&) const = default;
};

// The records of the script data file `dbin2`. The reader follows the offsets of the file, wherever they point. The
// fourth word of the directory isn't read. Throws xsflib::FormatError if the file isn't valid.
ScriptFile ReadScript(std::span<const uint8_t> dbin2);

// The bytes of `file` in the layout of the game's files. The fourth word of the directory is the count of blocks, as in
// every file of the game. A block whose size isn't a multiple of 8 is followed by its padding when the padding has the
// size of the gap, and by zeros otherwise. WriteScript(ReadScript(f)) is f for every file of the game. Throws
// xsflib::FormatError for a block over kMaxBlockBytes. The message names the first and the last line of the block.
std::vector<uint8_t> WriteScript(const ScriptFile& file);

// The count of the lines of `file`.
std::size_t LineCount(const ScriptFile& file);

// Sets the text of each line of `texts`, by its place among all the lines of the file, from 0. A line keeps its name
// and its voices. In each block, a string keeps the uses that keep its text. A string whose every use changes gets the
// new text of its first line, and its lines with that text keep it. Each other new text gets a new string at the end of
// the block's strings, in the order of the lines, one for all the lines of the block with that text. A text equal to
// the line's text changes nothing. Throws xsflib::FormatError for a place beyond the lines, for a text over
// kMaxTextBytes, and for a line whose text isn't one string of its block: one part of kind 0 with bit 15 clear. The
// file is unchanged then.
void SetTexts(ScriptFile& file, const std::map<std::size_t, std::string>& texts);

} // namespace sppwav::script

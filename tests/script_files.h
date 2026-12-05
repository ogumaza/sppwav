// SPDX-License-Identifier: MIT

// Script data files (.dbin2) that the tests build by hand, in the layout of New Love Plus+'s (CTR-P-BLPJ) files. Their
// keys are zeros, so their bytes are plain. This is the one test writer of the format, beside the library's writer
// (script::WriteScript in src/script/file.cpp). It calls none of the library's code. A mistake in the library's layout
// then fails a test.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

#include "xsflib/bytes.h"

namespace sppwav::testing
{

// A line of a block: the parts of its text record, and the number and the delay of each of its voices.
struct ScriptLine
{
    std::vector<uint16_t> parts;
    std::vector<std::pair<uint32_t, uint32_t>> voices;
};

// A block with `lines` and `strings`. The records follow the tables: the voice records, the text records and the
// strings. A text record and a string end with zeros to a multiple of 4 bytes.
inline std::vector<uint8_t> BuildBlock(const std::vector<ScriptLine>& lines,
                                       const std::vector<std::string_view>& strings)
{
    std::vector<uint8_t> records;
    const std::size_t records_at = 12 + 8 * lines.size() + 4 * strings.size();
    const auto here = [&]
    {
        return static_cast<uint32_t>(records_at + records.size());
    };
    const auto pad = [&]
    {
        while (records.size() % 4 != 0)
        {
            records.push_back(0);
        }
    };

    std::vector<uint32_t> voice_offsets;
    for (const ScriptLine& line : lines)
    {
        voice_offsets.push_back(here());
        xsflib::AppendBe32(records, static_cast<uint32_t>(line.voices.size()));
        for (const auto& [number, delay] : line.voices)
        {
            xsflib::AppendBe32(records, number);
            xsflib::AppendBe32(records, delay);
        }
    }

    std::vector<uint32_t> text_offsets;
    for (const ScriptLine& line : lines)
    {
        text_offsets.push_back(here());
        xsflib::AppendBe16(records, static_cast<uint16_t>(line.parts.size()));
        for (const uint16_t part : line.parts)
        {
            xsflib::AppendBe16(records, part);
        }

        pad();
    }

    std::vector<uint32_t> string_offsets;
    for (const std::string_view string : strings)
    {
        string_offsets.push_back(here());
        xsflib::AppendBe16(records, static_cast<uint16_t>(string.size()));
        records.insert(records.end(), string.begin(), string.end());
        pad();
    }

    std::vector<uint8_t> block = {'S', 'D', 'L', '2', 0, 0, 0, 0};
    xsflib::AppendBe16(block, static_cast<uint16_t>(lines.size()));
    xsflib::AppendBe16(block, static_cast<uint16_t>(strings.size()));
    for (std::size_t line = 0; line < lines.size(); ++line)
    {
        xsflib::AppendBe32(block, text_offsets[line]);
        xsflib::AppendBe32(block, voice_offsets[line]);
    }

    for (const uint32_t offset : string_offsets)
    {
        xsflib::AppendBe32(block, offset);
    }

    block.insert(block.end(), records.begin(), records.end());

    return block;
}

// The bytes after each block of a file whose size isn't a multiple of 8. The game's files have bytes there that aren't
// zeros. A block without bytes of the gap's size here gets zeros.
using Paddings = std::vector<std::vector<uint8_t>>;

// A script data file of `blocks`, in the order of the directory, each at a multiple of 8 bytes. The fourth word of the
// directory is the count of blocks.
inline std::vector<uint8_t> BuildScript(const std::vector<std::vector<uint8_t>>& blocks, const Paddings& paddings = {})
{
    std::vector<uint8_t> bodies;
    std::vector<uint32_t> offsets;
    for (std::size_t i = 0; i < blocks.size(); ++i)
    {
        offsets.push_back(static_cast<uint32_t>(16 + 16 * blocks.size() + bodies.size()));
        bodies.insert(bodies.end(), blocks[i].begin(), blocks[i].end());
        const std::vector<uint8_t> zeros((8 - bodies.size() % 8) % 8);
        const std::vector<uint8_t>& padding =
            i < paddings.size() && paddings[i].size() == zeros.size() ? paddings[i] : zeros;
        bodies.insert(bodies.end(), padding.begin(), padding.end());
    }

    std::vector<uint8_t> file = {'D', 'B', 'N', '2', 0, 0, 0, 0};
    xsflib::AppendBe32(file, static_cast<uint32_t>(blocks.size()));
    xsflib::AppendBe32(file, static_cast<uint32_t>(blocks.size()));
    for (std::size_t i = 0; i < blocks.size(); ++i)
    {
        xsflib::AppendBe32(file, 0x01000000);
        xsflib::AppendBe32(file, static_cast<uint32_t>(i << 24 | 0x40000));
        xsflib::AppendBe32(file, offsets[i]);
        xsflib::AppendBe32(file, static_cast<uint32_t>(blocks[i].size()));
    }

    file.insert(file.end(), bodies.begin(), bodies.end());

    return file;
}

} // namespace sppwav::testing

// SPDX-License-Identifier: MIT

// Script data files (.dbin2) that the tests build by hand, in the layout that New Love Plus+ (CTR-P-BLPJ) reads. Their
// keys are zeros, so their bytes are plain.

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

// A block with `lines` and `strings`. The records follow the offsets: the text records, the voice records, the strings.
inline std::vector<uint8_t> ScriptBlock(const std::vector<ScriptLine>& lines,
                                        const std::vector<std::string_view>& strings)
{
    std::vector<uint8_t> records;
    const std::size_t records_at = 12 + 8 * lines.size() + 4 * strings.size();
    const auto here = [&]
    {
        return static_cast<uint32_t>(records_at + records.size());
    };

    std::vector<uint32_t> text_offsets;
    for (const ScriptLine& line : lines)
    {
        text_offsets.push_back(here());
        xsflib::AppendBe16(records, static_cast<uint16_t>(line.parts.size()));
        for (const uint16_t part : line.parts)
        {
            xsflib::AppendBe16(records, part);
        }
    }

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

    std::vector<uint32_t> string_offsets;
    for (const std::string_view string : strings)
    {
        string_offsets.push_back(here());
        xsflib::AppendBe16(records, static_cast<uint16_t>(string.size()));
        records.insert(records.end(), string.begin(), string.end());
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

// A script data file of `blocks`. The blocks are in the file in the reverse of their order in the directory.
inline std::vector<uint8_t> ScriptFile(const std::vector<std::vector<uint8_t>>& blocks)
{
    std::vector<uint8_t> bodies;
    std::vector<uint32_t> offsets(blocks.size());
    for (std::size_t i = blocks.size(); i-- > 0;)
    {
        offsets[i] = static_cast<uint32_t>(16 + 16 * blocks.size() + bodies.size());
        bodies.insert(bodies.end(), blocks[i].begin(), blocks[i].end());
    }

    std::vector<uint8_t> file = {'D', 'B', 'N', '2', 0, 0, 0, 0};
    xsflib::AppendBe32(file, static_cast<uint32_t>(blocks.size()));
    xsflib::AppendBe32(file, 0);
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

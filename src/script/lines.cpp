// SPDX-License-Identifier: MIT

#include "sppwav/script/lines.h"

#include "xsflib/binary.h"
#include "xsflib/utf8.h"

namespace sppwav::script
{

namespace
{

// The text of `line` in `block`, without the name of the speaker.
std::string TextOf(const Block& block, const LineRecord& line)
{
    std::string text;
    for (const uint16_t part : line.parts)
    {
        if ((part & kPartKind) != 0)
        {
            continue;
        }

        if ((part & kPartVariable) != 0)
        {
            throw xsflib::FormatError("a line's text contains a variable, which sppwav doesn't support");
        }

        if (part < block.strings.size())
        {
            text += block.strings[part];
        }
    }

    if (!xsflib::IsUtf8(text))
    {
        throw xsflib::FormatError("a line's text isn't UTF-8");
    }

    return text;
}

} // namespace

std::vector<Line> LinesOf(const ScriptFile& file)
{
    std::vector<Line> lines;
    std::size_t place = 0;
    for (const Block& block : file.blocks)
    {
        for (const LineRecord& line : block.lines)
        {
            if (!line.voices.empty())
            {
                Line& voiced = lines.emplace_back(Line{.place = place, .text = TextOf(block, line)});
                for (const Voice& voice : line.voices)
                {
                    voiced.numbers.push_back(voice.number);
                }
            }

            ++place;
        }
    }

    return lines;
}

std::vector<Line> ReadLines(std::span<const uint8_t> dbin2)
{
    return LinesOf(ReadScript(dbin2));
}

std::optional<std::size_t> ClipOfNumber(uint32_t number, std::size_t clip_count)
{
    static constexpr uint32_t kSecondRange = 0x10000000;
    static constexpr std::size_t kSecondRangeClip = 84867;
    const std::size_t clip =
        (number & 0xFF000000) == kSecondRange ? kSecondRangeClip + (number - kSecondRange) : std::size_t{number};

    return clip < clip_count ? std::optional(clip) : std::nullopt;
}

} // namespace sppwav::script

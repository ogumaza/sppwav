// SPDX-License-Identifier: MIT

#include "sppwav/script/clip_list.h"

#include <cstdint>
#include <optional>
#include <string_view>

#include "sppwav/spp/pack.h"

namespace sppwav::script
{

namespace
{

// A line that plays a clip.
struct Use
{
    const Script* script = nullptr;
    const Line* line = nullptr;
};

// The lines that play each clip of a pack of `clip_count` clips. A line that plays a clip twice counts once.
std::vector<std::vector<Use>> UsesOfClips(std::span<const Script> scripts, std::size_t clip_count)
{
    std::vector<std::vector<Use>> uses(clip_count);
    for (const Script& script : scripts)
    {
        for (const Line& line : script.lines)
        {
            for (const uint32_t number : line.numbers)
            {
                const std::optional<std::size_t> clip = ClipOfNumber(number, clip_count);
                if (clip && (uses[*clip].empty() || uses[*clip].back().line != &line))
                {
                    uses[*clip].push_back({.script = &script, .line = &line});
                }
            }
        }
    }

    return uses;
}

void AppendEscaped(std::string& out, std::string_view text)
{
    for (const char c : text)
    {
        switch (c)
        {
        case '\t':
            out += "\\t";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\\':
            out += "\\\\";
            break;
        default:
            out += c;
            break;
        }
    }
}

} // namespace

ClipList ListClips(std::span<const Script> scripts, std::size_t clip_count)
{
    ClipList list = {.text = "clip\tscript\tline\ttext\n"};
    const std::vector<std::vector<Use>> uses = UsesOfClips(scripts, clip_count);
    for (std::size_t clip = 0; clip < clip_count; ++clip)
    {
        const std::string name = spp::ClipName(clip, clip_count);
        for (const Use& use : uses[clip])
        {
            list.text += name + '\t';
            AppendEscaped(list.text, use.script->path);
            list.text += '\t' + std::to_string(use.line->place) + '\t';
            AppendEscaped(list.text, use.line->text);
            list.text += '\n';
        }

        if (uses[clip].empty())
        {
            list.text += name + "\t\t\t\n";
        }
        else
        {
            ++list.clips_with_line;
        }
    }

    return list;
}

} // namespace sppwav::script

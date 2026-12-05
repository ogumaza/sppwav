// SPDX-License-Identifier: MIT

#include "sppwav/script/clip_list.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <set>
#include <string_view>
#include <utility>

#include "xsflib/binary.h"
#include "xsflib/text.h"
#include "xsflib/utf8.h"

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

// The text that AppendEscaped wrote as `text`. Returns nothing for a backslash that isn't one of its escapes.
std::optional<std::string> Unescaped(std::string_view text)
{
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] != '\\')
        {
            out += text[i];
            continue;
        }

        const char escaped = i + 1 < text.size() ? text[++i] : '\0';
        switch (escaped)
        {
        case 't':
            out += '\t';
            break;
        case 'n':
            out += '\n';
            break;
        case 'r':
            out += '\r';
            break;
        case '\\':
            out += '\\';
            break;
        default:
            return std::nullopt;
        }
    }

    return out;
}

// The parts of `text` between the characters `separator`, in order. A text without one is one part.
std::vector<std::string_view> Split(std::string_view text, char separator)
{
    std::vector<std::string_view> parts;
    for (std::size_t start = 0;;)
    {
        const std::size_t end = text.find(separator, start);
        parts.push_back(text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
        if (end == std::string_view::npos)
        {
            return parts;
        }

        start = end + 1;
    }
}

// A whole number of decimal digits, such as a clip or a line.
std::optional<std::size_t> Number(std::string_view text)
{
    const std::optional<int64_t> number = xsflib::ParseInteger(text, {.base = 10, .minus = false});
    return number ? std::optional(static_cast<std::size_t>(*number)) : std::nullopt;
}

// The row of `fields`, the row `row` of the list, or the error that ReadClipList gives it. A row that names no line is
// nothing, with no error.
std::optional<ClipRow> ReadRow(std::size_t row, std::span<const std::string_view> fields, std::string& error)
{
    const std::string name = "row " + std::to_string(row) + ": ";
    if (fields.size() == 1)
    {
        return std::nullopt;
    }

    if (fields.size() != 4)
    {
        error = name + "it has " + std::to_string(fields.size()) + " columns, not 4";
        return std::nullopt;
    }

    const std::optional<std::size_t> clip = Number(fields[0]);
    if (!clip)
    {
        error = name + "the clip '" + std::string(fields[0]) + "' isn't a number";
        return std::nullopt;
    }

    if (fields[1].empty() && fields[2].empty() && fields[3].empty())
    {
        return std::nullopt;
    }

    if (fields[1].empty())
    {
        error = name + "it has a line or a text and no script";
        return std::nullopt;
    }

    const std::optional<std::size_t> line = Number(fields[2]);
    if (!line)
    {
        error = name + "the line '" + std::string(fields[2]) + "' isn't a number";
        return std::nullopt;
    }

    const std::optional<std::string> script = Unescaped(fields[1]);
    const std::optional<std::string> text = Unescaped(fields[3]);
    if (!script || !text)
    {
        error = name + "a backslash isn't one of \\t, \\n, \\r and \\\\. Write a backslash as \\\\.";
        return std::nullopt;
    }

    return ClipRow{.row = row, .clip = *clip, .script = *script, .line = *line, .text = *text};
}

// The count of the lines of a script, and its lines that play a voice by their places.
struct ScriptLines
{
    std::size_t count = 0;
    std::map<std::size_t, Line> voiced;
};

// `text` with the quoting of a spreadsheet undone: the quotes around it dropped, and each pair of quotes inside made
// one. Excel saves a tab-separated field that contains a quote that way. Returns nothing for a text without the quotes
// around it.
std::optional<std::string> Unquoted(std::string_view text)
{
    if (text.size() < 2 || !text.starts_with('"') || !text.ends_with('"'))
    {
        return std::nullopt;
    }

    std::string out;
    const std::string_view inside = text.substr(1, text.size() - 2);
    for (std::size_t i = 0; i < inside.size(); ++i)
    {
        out += inside[i];
        if (inside[i] == '"' && i + 1 < inside.size() && inside[i + 1] == '"')
        {
            ++i;
        }
    }

    return out;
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

ClipRows ReadClipList(std::string_view list)
{
    static constexpr std::string_view kByteOrderMark = "\xEF\xBB\xBF";
    static constexpr std::string_view kColumns = "clip\tscript\tline\ttext";
    if (list.starts_with(kByteOrderMark))
    {
        list.remove_prefix(kByteOrderMark.size());
    }

    if (!xsflib::IsUtf8(list))
    {
        throw xsflib::FormatError("the list isn't UTF-8 text");
    }

    ClipRows read;
    const std::vector<std::string_view> rows = Split(list, '\n');
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        std::string_view row = rows[i];
        if (row.ends_with('\r'))
        {
            row.remove_suffix(1);
        }

        if (i == 0 && row != kColumns)
        {
            throw xsflib::FormatError(
                "the first row isn't the names of the columns of clips.tsv: clip, script, line "
                "and text, separated by tabs");
        }

        if (i == 0 || row.empty())
        {
            continue;
        }

        std::string error;
        const std::vector<std::string_view> fields = Split(row, '\t');
        if (std::optional<ClipRow> clip_row = ReadRow(i + 1, fields, error))
        {
            read.rows.push_back(std::move(*clip_row));
        }
        else if (!error.empty())
        {
            read.errors.push_back(std::move(error));
        }
    }

    return read;
}

ListTexts TextsOfRows(std::span<const ClipRow> rows, const std::map<std::string, ScriptFile>& scripts)
{
    // The list names the clips of the game's pack. The size of the pack doesn't matter here.
    static constexpr std::size_t kAnyCount = std::numeric_limits<std::size_t>::max();
    ListTexts result;
    std::map<std::string, ScriptLines> lines;
    std::set<std::string> missing; // the scripts that `scripts` doesn't have or LinesOf refuses, each reported once
    std::map<std::pair<std::string, std::size_t>, const ClipRow*> changed;
    for (const ClipRow& row : rows)
    {
        const std::string name = "row " + std::to_string(row.row) + ": ";
        const auto script = scripts.find(row.script);
        if (script == scripts.end())
        {
            if (missing.insert(row.script).second)
            {
                result.errors.push_back(name + "the script folder has no " + row.script);
            }

            continue;
        }

        if (missing.contains(row.script))
        {
            continue;
        }

        auto [at, added] = lines.try_emplace(row.script);
        if (added)
        {
            at->second.count = LineCount(script->second);
            try
            {
                for (Line& line : LinesOf(script->second))
                {
                    at->second.voiced.emplace(line.place, std::move(line));
                }
            }
            catch (const xsflib::FormatError& e)
            {
                result.errors.push_back(row.script + ": " + e.what());
                missing.insert(row.script);
                continue;
            }
        }

        const ScriptLines& known = at->second;
        const std::string line_name = "line " + std::to_string(row.line) + " of " + row.script;
        if (row.line >= known.count)
        {
            result.errors.push_back(name + row.script + " has " + std::to_string(known.count) +
                                    " lines. It has no line " + std::to_string(row.line) + ".");
            continue;
        }

        const auto line = known.voiced.find(row.line);
        const auto plays = [&](uint32_t number)
        {
            return ClipOfNumber(number, kAnyCount) == row.clip;
        };
        if (line == known.voiced.end() || std::none_of(line->second.numbers.begin(), line->second.numbers.end(), plays))
        {
            result.errors.push_back(name + line_name + " doesn't play clip " + std::to_string(row.clip) +
                                    ". Only the text column is imported.");
            continue;
        }

        if (row.text == line->second.text || Unquoted(row.text) == line->second.text)
        {
            continue;
        }

        if (row.text.size() > kMaxTextBytes)
        {
            result.errors.push_back(name + "the text has " + std::to_string(row.text.size()) +
                                    " bytes, and the game shows at most " + std::to_string(kMaxTextBytes));
            continue;
        }

        const auto [other, first] = changed.emplace(std::pair(row.script, row.line), &row);
        if (!first && other->second->text != row.text)
        {
            result.errors.push_back("rows " + std::to_string(other->second->row) + " and " + std::to_string(row.row) +
                                    " change " + line_name + " to different texts");
        }
    }

    for (const auto& [key, row] : changed)
    {
        result.texts[key.first][key.second] = row->text;
    }

    return result;
}

} // namespace sppwav::script

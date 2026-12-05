// SPDX-License-Identifier: MIT

#include "sppwav/script/file.h"

#include <algorithm>
#include <optional>
#include <string_view>
#include <utility>

#include "xsflib/binary.h"
#include "xsflib/bytes.h"

namespace sppwav::script
{

namespace
{

// The bytes of the magic and the key. They're stored plain.
constexpr std::size_t kPlainBytes = 8;

// The header of a directory and an entry of it.
constexpr std::size_t kDirectoryHeaderBytes = 16;
constexpr std::size_t kEntryBytes = 16;

// The header of a block: the magic, the key and the two counts.
constexpr std::size_t kBlockHeaderBytes = 12;

// The records and the strings end at a multiple of this, and the blocks start at a multiple of kBlockAlignment.
constexpr std::size_t kRecordAlignment = 4;
constexpr std::size_t kBlockAlignment = 8;

constexpr xsflib::ReaderOptions kReaderOptions = {.bounds_message = xsflib::BoundsMessage::kFixed,
                                                  .fixed_message = "the script is cut short or damaged"};

xsflib::Reader PartReader(std::span<const uint8_t> bytes)
{
    return xsflib::Reader(bytes, true, kReaderOptions);
}

// The bytes of `part`, a directory or a block, with the key of its bytes 4 to 7 applied: the stored bytes of plain
// bytes, and the plain bytes of stored bytes.
std::vector<uint8_t> ApplyKey(std::span<const uint8_t> part)
{
    std::vector<uint8_t> bytes(part.begin(), part.end());
    const std::span<const uint8_t> key = part.subspan(4, 4);
    for (std::size_t o = kPlainBytes; o < bytes.size(); ++o)
    {
        bytes[o] ^= static_cast<uint8_t>(key[o % 3] + key[3] * (o / 3));
    }

    return bytes;
}

// The plain bytes of `part`, a directory or a block with `magic`. Throws xsflib::FormatError when the part starts with
// something else.
std::vector<uint8_t> PlainBytes(std::span<const uint8_t> part, const char* magic)
{
    if (part.size() < kPlainBytes || !PartReader(part).Magic(0, magic))
    {
        throw xsflib::FormatError(std::string("not a script of New Love Plus+: ") + magic + " is missing");
    }

    return ApplyKey(part);
}

// A copy of the alignment helper planned for xsflib. It goes once xsflib has the helper.
std::size_t Aligned(std::size_t size, std::size_t alignment)
{
    return (size + alignment - 1) / alignment * alignment;
}

template <std::size_t N>
std::array<uint8_t, N> ArrayOf(std::span<const uint8_t> bytes)
{
    std::array<uint8_t, N> array;
    std::copy_n(bytes.begin(), N, array.begin());

    return array;
}

// The block of the plain bytes `plain`, with the bytes `padding` after it.
Block ReadBlock(std::span<const uint8_t> plain, std::span<const uint8_t> padding)
{
    const xsflib::Reader reader = PartReader(plain);
    const std::size_t line_count = reader.U16(8);
    const std::size_t string_count = reader.U16(10);
    Block block = {.key = ArrayOf<4>(plain.subspan(4, 4)), .padding = {padding.begin(), padding.end()}};
    for (std::size_t line = 0; line < line_count; ++line)
    {
        LineRecord& record = block.lines.emplace_back();
        const std::size_t text = reader.U32(kBlockHeaderBytes + 8 * line);
        const std::size_t part_count = reader.U16(text);
        for (std::size_t i = 0; i < part_count; ++i)
        {
            record.parts.push_back(reader.U16(text + 2 + 2 * i));
        }

        const std::size_t voices = reader.U32(kBlockHeaderBytes + 8 * line + 4);
        const std::size_t voice_count = reader.U32(voices);
        for (std::size_t i = 0; i < voice_count; ++i)
        {
            record.voices.push_back(
                {.number = reader.U32(voices + 4 + 8 * i), .delay = reader.U32(voices + 8 + 8 * i)});
        }
    }

    for (std::size_t i = 0; i < string_count; ++i)
    {
        const std::size_t string = reader.U32(kBlockHeaderBytes + 8 * line_count + 4 * i);
        const std::span<const uint8_t> bytes = reader.Sub(string + 2, reader.U16(string));
        block.strings.emplace_back(bytes.begin(), bytes.end());
    }

    return block;
}

// The bytes of `block` with a key of zeros, in the layout of the game's files. The records follow the tables: the voice
// records, the text records and the strings. The tests build files of the same layout with a second writer, written by
// hand (tests/script_files.h).
std::vector<uint8_t> PlainBlock(const Block& block)
{
    const std::size_t tables = kBlockHeaderBytes + 8 * block.lines.size() + 4 * block.strings.size();
    std::vector<uint8_t> records;
    const auto here = [&]
    {
        return static_cast<uint32_t>(tables + records.size());
    };

    std::vector<uint32_t> voice_offsets;
    for (const LineRecord& line : block.lines)
    {
        voice_offsets.push_back(here());
        xsflib::AppendBe32(records, static_cast<uint32_t>(line.voices.size()));
        for (const Voice& voice : line.voices)
        {
            xsflib::AppendBe32(records, voice.number);
            xsflib::AppendBe32(records, voice.delay);
        }
    }

    std::vector<uint32_t> text_offsets;
    for (const LineRecord& line : block.lines)
    {
        text_offsets.push_back(here());
        xsflib::AppendBe16(records, static_cast<uint16_t>(line.parts.size()));
        for (const uint16_t part : line.parts)
        {
            xsflib::AppendBe16(records, part);
        }

        records.resize(Aligned(records.size(), kRecordAlignment));
    }

    std::vector<uint32_t> string_offsets;
    for (const std::string& string : block.strings)
    {
        string_offsets.push_back(here());
        xsflib::AppendBe16(records, static_cast<uint16_t>(string.size()));
        records.insert(records.end(), string.begin(), string.end());
        records.resize(Aligned(records.size(), kRecordAlignment));
    }

    std::vector<uint8_t> plain = {'S', 'D', 'L', '2'};
    plain.insert(plain.end(), block.key.begin(), block.key.end());
    xsflib::AppendBe16(plain, static_cast<uint16_t>(block.lines.size()));
    xsflib::AppendBe16(plain, static_cast<uint16_t>(block.strings.size()));
    for (std::size_t line = 0; line < block.lines.size(); ++line)
    {
        xsflib::AppendBe32(plain, text_offsets[line]);
        xsflib::AppendBe32(plain, voice_offsets[line]);
    }

    for (const uint32_t offset : string_offsets)
    {
        xsflib::AppendBe32(plain, offset);
    }

    plain.insert(plain.end(), records.begin(), records.end());

    return plain;
}

// The number of the string of `line`'s text: the one part of kind 0 with bit 15 clear, naming a string of `block`.
// Returns nothing for any other text record.
std::optional<std::size_t> TextString(const Block& block, const LineRecord& line)
{
    std::optional<std::size_t> string;
    for (const uint16_t part : line.parts)
    {
        if ((part & kPartKind) != 0)
        {
            continue;
        }

        if (string || (part & kPartVariable) != 0 || part >= block.strings.size())
        {
            return std::nullopt;
        }

        string = part;
    }

    return string;
}

// The place of the part of `line` that SetTexts changes: the one of kind 0.
uint16_t& TextPart(LineRecord& line)
{
    return *std::find_if(line.parts.begin(), line.parts.end(), [](uint16_t part) { return (part & kPartKind) == 0; });
}

// Sets the texts of `texts`, by the line's index in `block`, as SetTexts describes. The texts differ from the lines'
// texts, and each line's text is one string of the block.
void SetBlockTexts(Block& block, const std::map<std::size_t, std::string_view>& texts)
{
    // The uses of each string that keep their text, of any kind. A string without one is free for a new text.
    std::vector<bool> kept(block.strings.size(), false);
    for (std::size_t line = 0; line < block.lines.size(); ++line)
    {
        for (const uint16_t part : block.lines[line].parts)
        {
            const bool changes = (part & kPartKind) == 0 && texts.contains(line);
            if ((part & kPartVariable) == 0 && (part & kPartNumber) < kept.size() && !changes)
            {
                kept[part & kPartNumber] = true;
            }
        }
    }

    std::map<std::size_t, std::string_view> reused; // the strings whose every use changes, with their new text
    std::map<std::string_view, std::size_t> added;  // the new strings, by their text
    for (const auto& [line, text] : texts)
    {
        uint16_t& part = TextPart(block.lines[line]);
        if (!kept[part])
        {
            if (reused.emplace(part, text).first->second == text)
            {
                continue;
            }
        }

        part = static_cast<uint16_t>(added.emplace(text, block.strings.size() + added.size()).first->second);
    }

    for (const auto& [string, text] : reused)
    {
        block.strings[string] = std::string(text);
    }

    block.strings.resize(block.strings.size() + added.size());
    for (const auto& [text, string] : added)
    {
        block.strings[string] = std::string(text);
    }
}

} // namespace

ScriptFile ReadScript(std::span<const uint8_t> dbin2)
{
    const xsflib::Reader file = PartReader(dbin2);
    const std::vector<uint8_t> header = PlainBytes(dbin2.first(std::min(dbin2.size(), kDirectoryHeaderBytes)), "DBN2");
    const std::size_t count = PartReader(header).U32(kPlainBytes);

    const std::size_t directory_bytes = kDirectoryHeaderBytes + kEntryBytes * count;
    const std::vector<uint8_t> plain = PlainBytes(file.Sub(0, directory_bytes), "DBN2");
    const xsflib::Reader directory = PartReader(plain);
    ScriptFile script = {.key = ArrayOf<4>(dbin2.subspan(4, 4))};
    for (std::size_t entry = kDirectoryHeaderBytes; entry < directory_bytes; entry += kEntryBytes)
    {
        const std::size_t offset = directory.U32(entry + 8);
        const std::size_t size = directory.U32(entry + 12);
        const std::span<const uint8_t> part = file.Sub(offset, size);
        const std::size_t end = offset + size;
        const std::size_t gap = std::min(Aligned(end, kBlockAlignment), dbin2.size()) - end;
        Block& block = script.blocks.emplace_back(ReadBlock(PlainBytes(part, "SDL2"), file.Sub(end, gap)));
        block.identifier = ArrayOf<8>(directory.Sub(entry, 8));
    }

    return script;
}

std::vector<uint8_t> WriteScript(const ScriptFile& file)
{
    const std::size_t directory_bytes = kDirectoryHeaderBytes + kEntryBytes * file.blocks.size();
    std::vector<uint8_t> directory = {'D', 'B', 'N', '2'};
    directory.insert(directory.end(), file.key.begin(), file.key.end());
    xsflib::AppendBe32(directory, static_cast<uint32_t>(file.blocks.size()));
    xsflib::AppendBe32(directory, static_cast<uint32_t>(file.blocks.size()));

    std::vector<uint8_t> bodies;
    std::size_t first_line = 0;
    for (const Block& block : file.blocks)
    {
        const std::vector<uint8_t> plain = PlainBlock(block);
        // A string uses at least 8 bytes of a block: its offset and a record of 4 bytes or more. A block within the
        // limit therefore has fewer strings than the 13 bits of a part's number can name.
        if (plain.size() > kMaxBlockBytes)
        {
            const std::string size = std::to_string(plain.size()) + " bytes, " +
                                     std::to_string(plain.size() - kMaxBlockBytes) + " over the game's limit of " +
                                     std::to_string(kMaxBlockBytes) + ".";
            if (block.lines.empty())
            {
                throw xsflib::FormatError("a block without lines has " + size);
            }

            if (block.lines.size() == 1)
            {
                throw xsflib::FormatError("line " + std::to_string(first_line) + " makes a block of " + size +
                                          " Shorten its text.");
            }

            throw xsflib::FormatError("lines " + std::to_string(first_line) + " to " +
                                      std::to_string(first_line + block.lines.size() - 1) + " make a block of " + size +
                                      " Shorten their texts.");
        }

        const std::size_t offset = directory_bytes + bodies.size();
        directory.insert(directory.end(), block.identifier.begin(), block.identifier.end());
        xsflib::AppendBe32(directory, static_cast<uint32_t>(offset));
        xsflib::AppendBe32(directory, static_cast<uint32_t>(plain.size()));

        const std::vector<uint8_t> stored = ApplyKey(plain);
        bodies.insert(bodies.end(), stored.begin(), stored.end());
        const std::size_t gap = Aligned(bodies.size(), kBlockAlignment) - bodies.size();
        if (block.padding.size() == gap)
        {
            bodies.insert(bodies.end(), block.padding.begin(), block.padding.end());
        }
        else
        {
            bodies.resize(bodies.size() + gap);
        }

        first_line += block.lines.size();
    }

    std::vector<uint8_t> dbin2 = ApplyKey(directory);
    dbin2.insert(dbin2.end(), bodies.begin(), bodies.end());

    return dbin2;
}

std::size_t LineCount(const ScriptFile& file)
{
    std::size_t count = 0;
    for (const Block& block : file.blocks)
    {
        count += block.lines.size();
    }

    return count;
}

void SetTexts(ScriptFile& file, const std::map<std::size_t, std::string>& texts)
{
    // Check every text first, and sort the changes by block.
    std::vector<std::map<std::size_t, std::string_view>> changes(file.blocks.size());
    auto text = texts.begin();
    std::size_t first_line = 0;
    for (std::size_t b = 0; b < file.blocks.size() && text != texts.end(); ++b)
    {
        const Block& block = file.blocks[b];
        for (; text != texts.end() && text->first < first_line + block.lines.size(); ++text)
        {
            const std::size_t line = text->first - first_line;
            const std::optional<std::size_t> string = TextString(block, block.lines[line]);
            if (!string)
            {
                throw xsflib::FormatError("line " + std::to_string(text->first) +
                                          ": its text isn't one string, and sppwav changes only such texts");
            }

            if (text->second.size() > kMaxTextBytes)
            {
                throw xsflib::FormatError("line " + std::to_string(text->first) + ": the text has " +
                                          std::to_string(text->second.size()) + " bytes, and the game shows at most " +
                                          std::to_string(kMaxTextBytes));
            }

            if (text->second != block.strings[*string])
            {
                changes[b].emplace(line, text->second);
            }
        }

        first_line += block.lines.size();
    }

    if (text != texts.end())
    {
        throw xsflib::FormatError("line " + std::to_string(text->first) + ": the script has " +
                                  std::to_string(LineCount(file)) + " lines");
    }

    for (std::size_t b = 0; b < file.blocks.size(); ++b)
    {
        if (!changes[b].empty())
        {
            SetBlockTexts(file.blocks[b], changes[b]);
        }
    }
}

} // namespace sppwav::script

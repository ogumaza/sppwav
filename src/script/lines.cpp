// SPDX-License-Identifier: MIT

#include "sppwav/script/lines.h"

#include <algorithm>
#include <utility>

#include "xsflib/binary.h"
#include "xsflib/utf8.h"

namespace sppwav::script
{

namespace
{

// The header of a directory and an entry of it.
constexpr std::size_t kDirectoryHeaderBytes = 16;
constexpr std::size_t kEntryBytes = 16;

// The bytes of the magic and the key. They're stored plain.
constexpr std::size_t kPlainBytes = 8;

constexpr xsflib::ReaderOptions kReaderOptions = {.bounds_message = xsflib::BoundsMessage::kFixed,
                                                  .fixed_message = "the script is cut short or damaged"};

xsflib::Reader PartReader(std::span<const uint8_t> bytes)
{
    return xsflib::Reader(bytes, true, kReaderOptions);
}

// The plain bytes of `part`, a directory or a block with `magic`. Throws xsflib::FormatError when the part starts with
// something else.
std::vector<uint8_t> PlainBytes(std::span<const uint8_t> part, const char* magic)
{
    const xsflib::Reader reader = PartReader(part);
    if (reader.Size() < kPlainBytes || !reader.Magic(0, magic))
    {
        throw xsflib::FormatError(std::string("not a script of New Love Plus+: ") + magic + " is missing");
    }

    std::vector<uint8_t> plain(part.begin(), part.end());
    const std::span<const uint8_t> key = part.subspan(4, 4);
    for (std::size_t o = kPlainBytes; o < plain.size(); ++o)
    {
        plain[o] ^= static_cast<uint8_t>(key[o % 3] + key[3] * (o / 3));
    }

    return plain;
}

// The blocks that the directory of `dbin2` lists, in its order.
std::vector<std::span<const uint8_t>> Blocks(std::span<const uint8_t> dbin2)
{
    const xsflib::Reader file = PartReader(dbin2);
    const std::vector<uint8_t> header = PlainBytes(dbin2.first(std::min(dbin2.size(), kDirectoryHeaderBytes)), "DBN2");
    const std::size_t count = PartReader(header).U32(kPlainBytes);

    const std::size_t directory_bytes = kDirectoryHeaderBytes + kEntryBytes * count;
    const std::vector<uint8_t> plain = PlainBytes(file.Sub(0, directory_bytes), "DBN2");
    const xsflib::Reader directory = PartReader(plain);
    std::vector<std::span<const uint8_t>> blocks;
    for (std::size_t entry = kDirectoryHeaderBytes; entry < directory_bytes; entry += kEntryBytes)
    {
        blocks.push_back(file.Sub(directory.U32(entry + 8), directory.U32(entry + 12)));
    }

    return blocks;
}

// A block of lines.
class Block
{
public:
    // Reads the header of the block of `plain` bytes. The bytes have to outlive the Block.
    explicit Block(std::span<const uint8_t> plain)
        : reader_(PartReader(plain)), line_count_(reader_.U16(8)), string_count_(reader_.U16(10))
    {
    }

    std::size_t LineCount() const
    {
        return line_count_;
    }

    // The numbers of the voices of line `line`.
    std::vector<uint32_t> Numbers(std::size_t line) const
    {
        const std::size_t record = reader_.U32(kLinesAt + 8 * line + 4);
        const std::size_t count = reader_.U32(record);
        std::vector<uint32_t> numbers;
        for (std::size_t voice = 0; voice < count; ++voice)
        {
            numbers.push_back(reader_.U32(record + 4 + 8 * voice));
        }

        return numbers;
    }

    // The text of line `line`, without the name of the speaker. The game adds nothing for a part whose string the block
    // doesn't have (0x6ee60c), and so does this.
    std::string Text(std::size_t line) const
    {
        const std::size_t record = reader_.U32(kLinesAt + 8 * line);
        const std::size_t count = reader_.U16(record);
        std::string text;
        for (std::size_t i = 0; i < count; ++i)
        {
            const uint16_t part = reader_.U16(record + 2 + 2 * i);
            if ((part & kPartOwner) != 0)
            {
                continue;
            }

            if ((part & kPartVariable) != 0)
            {
                throw xsflib::FormatError("a line's text contains a variable, which sppwav doesn't support");
            }

            AppendString(text, part);
        }

        if (!xsflib::IsUtf8(text))
        {
            throw xsflib::FormatError("a line's text isn't UTF-8");
        }

        return text;
    }

private:
    // The place of the lines' offsets in the block.
    static constexpr std::size_t kLinesAt = 12;

    // The bits of a part of a text record.
    static constexpr uint16_t kPartVariable = 0x8000;
    static constexpr uint16_t kPartOwner = 0x6000;

    void AppendString(std::string& text, std::size_t number) const
    {
        if (number < string_count_)
        {
            const std::size_t string = reader_.U32(kLinesAt + 8 * line_count_ + 4 * number);
            const std::span<const uint8_t> bytes = reader_.Sub(string + 2, reader_.U16(string));
            text.append(bytes.begin(), bytes.end());
        }
    }

    xsflib::Reader reader_;
    std::size_t line_count_;
    std::size_t string_count_;
};

} // namespace

std::vector<Line> ReadLines(std::span<const uint8_t> dbin2)
{
    std::vector<Line> lines;
    std::size_t place = 0;
    for (const std::span<const uint8_t> part : Blocks(dbin2))
    {
        const std::vector<uint8_t> plain = PlainBytes(part, "SDL2");
        const Block block(plain);
        for (std::size_t line = 0; line < block.LineCount(); ++line, ++place)
        {
            std::vector<uint32_t> numbers = block.Numbers(line);
            if (!numbers.empty())
            {
                lines.push_back({.place = place, .numbers = std::move(numbers), .text = block.Text(line)});
            }
        }
    }

    return lines;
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

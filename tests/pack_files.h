// SPDX-License-Identifier: MIT

// The files of a voice pack that the tests build by hand: an index or a settings file from its words, and the settings
// file, the form and the lip-sync file of a pack in the layouts that New Love Plus+ (CTR-P-BLPJ) reads.

#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <vector>

#include "xsflib/bytes.h"

#include "sppwav/spp/lip_sync.h"
#include "sppwav/spp/pack.h"

namespace sppwav::testing
{

// `words` as 32-bit little-endian bytes: an index or a settings file.
inline std::vector<uint8_t> Words(std::initializer_list<uint32_t> words)
{
    std::vector<uint8_t> bytes;
    for (uint32_t word : words)
    {
        xsflib::AppendLe32(bytes, word);
    }

    return bytes;
}

// The settings file of New Love Plus+: 18,400 bit/s, the 14 kHz mode and one channel.
inline std::vector<uint8_t> SettingsFile()
{
    return Words({23, 1, 1, 16});
}

// The form of a pack with those settings.
inline spp::Form Form3ds()
{
    return spp::FormOf(spp::ReadSettings(SettingsFile()));
}

// A lip-sync file of clips of `lengths` bytes: the header, an entry for each clip with the length of a clip of that
// size (LipSyncLengthOf), and two bytes of mouth shapes for each clip.
inline std::vector<uint8_t> LipSyncFile(std::span<const uint32_t> lengths)
{
    const std::size_t entries_end = 16 + 8 * lengths.size();
    std::vector<uint8_t> lip = {'L', 'I', 'P', 'S', 'Y', 'N', 'C', 0};
    xsflib::AppendBe32(lip, static_cast<uint32_t>(entries_end + 2 * lengths.size()));
    xsflib::AppendBe32(lip, static_cast<uint32_t>(lengths.size()));
    for (std::size_t i = 0; i < lengths.size(); ++i)
    {
        xsflib::AppendBe32(lip, static_cast<uint32_t>(entries_end + 2 * i));
        xsflib::AppendBe32(lip, spp::LipSyncLengthOf(lengths[i]));
    }

    for (std::size_t i = 0; i < lengths.size(); ++i)
    {
        lip.push_back(static_cast<uint8_t>(0x12 + i));
        lip.push_back(0x34);
    }

    return lip;
}

} // namespace sppwav::testing

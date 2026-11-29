// SPDX-License-Identifier: MIT

// A voice pack: the clips of a game's speech in one file (`.spp`), with an index (`.bin`) and the codec's settings
// (`.dpb`). New Love Plus+ (CTR-P-BLPJ) has one in `/Plus/Sound/`: `Siren14Voice.spp`, `Siren14voice.bin` and
// `Siren14Voice.dpb`. The layouts are as the game reads them, at the addresses in code.bin loaded at 0x100000 that each
// one names.
//
// - The pack has no header. Each clip is a run of frames of ITU-T G.722.1, one after another.
// - The index has a pair of 32-bit little-endian words for each clip: its offset in the pack and its length in bytes. A
//   clip's number is its place in the index (0x6d855c reads 8 bytes at number * 8). A last pair of the pack's size and
//   0 ends the index.
// - The settings are four 32-bit little-endian words (0x68b950). The game reads exactly 16 bytes (0x6d84ec).

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "xsflib/binary.h"

namespace sppwav::spp
{

// The codec's settings for every clip of a pack.
struct Settings
{
    // Word 0: the bit rate in steps of 800 bit/s (0x68b960). It is also the frame's size in 16-bit words: a frame is
    // 20 ms and has 16 bits for each step.
    uint32_t rate_steps = 0;

    // Word 1: the bandwidth is 7000 Hz shifted left by it (0x68b964). 0 is the 7 kHz mode and 1 the 14 kHz mode of
    // Annex C. The game stops at any other bandwidth (0x142568).
    uint32_t bandwidth_shift = 0;

    // Word 2: the channel count in the low byte (0x68b988). A stereo clip has a frame for each channel in turn. Bits 8
    // to 15 select an output routing (0x68b97c).
    uint32_t channels_and_routing = 0;

    // Word 3: 16 in New Love Plus+, stored beside the others (0x68b998). No routine of the voice manager reads it.
    uint32_t word3 = 0;

    uint32_t BitRate() const
    {
        return rate_steps * 800;
    }

    uint32_t Bandwidth() const
    {
        return bandwidth_shift < 2 ? 7000u << bandwidth_shift : 0;
    }

    uint32_t Channels() const
    {
        return channels_and_routing & 0xFF;
    }

    // The bytes of a frame of one channel.
    std::size_t FrameBytes() const
    {
        return 2 * std::size_t{rate_steps};
    }
};

// A clip's place in the pack.
struct Clip
{
    uint32_t offset = 0;
    uint32_t length = 0;
};

// The game loads a clip only while the clips in its 16 slots, the new one included, have fewer bytes than this
// (0x6d7fe8 to 0x6d8024). A clip of this length or more never plays.
inline constexpr std::size_t kClipBytesLimit = 0x60000;

// Reads the settings file. Throws xsflib::FormatError if it has fewer than 16 bytes.
Settings ReadSettings(std::span<const uint8_t> dpb);

// Throws xsflib::FormatError unless `settings` are of the mode of New Love Plus+: one channel in the 14 kHz mode, with
// frames of up to g7221::kMaxFrameBytes bytes. DecodeClip and EncodeClip support only that mode.
void CheckSupported(const Settings& settings);

// The index of `clips` in a pack of `pack_size` bytes: a pair for each clip, then the end mark.
std::vector<uint8_t> WriteIndex(std::span<const Clip> clips, uint64_t pack_size);

// The places of clips of `lengths` bytes, one after another from offset 0 in their order. Throws xsflib::FormatError if
// the end of the last clip doesn't fit in the 32-bit words of the index.
std::vector<Clip> LayOutClips(std::span<const uint32_t> lengths);

// Reads the index of a pack of `pack_size` bytes, without its end mark. Throws xsflib::FormatError if the index isn't a
// whole number of pairs, if its last pair isn't the pack's size and 0, or if a clip runs past the end of the pack.
std::vector<Clip> ReadIndex(std::span<const uint8_t> index, uint64_t pack_size);

// The bytes of `clip` in `pack`. Throws xsflib::FormatError if the clip runs past the end of the pack.
std::span<const uint8_t> ClipBytes(std::span<const uint8_t> pack, const Clip& clip);

// Decodes a clip to 32 kHz samples, 640 for each frame. Requires settings of the 14 kHz mode and one channel, the mode
// of New Love Plus+. Throws xsflib::FormatError for other settings, or if the clip isn't a whole number of frames. Each
// clip starts from a new decoder. The game uses one voice for all the clips (0x6d9b38). The random values of the noise
// fill carry over from one clip to the next.
std::vector<int16_t> DecodeClip(std::span<const uint8_t> clip, const Settings& settings);

// Codes 32 kHz `samples` into a clip in the mode of `settings` (g7221::Encode): sample t of the samples is sample t of
// the clip's decode, and zeros pad the samples to a whole frame. Throws xsflib::FormatError for settings that
// DecodeClip refuses, for no samples, and for samples that would make a clip of kClipBytesLimit bytes or more.
std::vector<uint8_t> EncodeClip(std::span<const int16_t> samples, const Settings& settings);

// A clip that an import writes into the pack, and whether it keeps the bytes of the clip that was there.
struct ImportedClip
{
    std::vector<uint8_t> bytes;
    bool kept = false;
};

// Imports `samples` in place of `clip`. Samples equal to the decode of `clip` keep its bytes. Other samples are coded
// with EncodeClip.
ImportedClip ImportClip(std::span<const uint8_t> clip, std::span<const int16_t> samples, const Settings& settings);

} // namespace sppwav::spp

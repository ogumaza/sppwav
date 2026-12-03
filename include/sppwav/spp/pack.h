// SPDX-License-Identifier: MIT

// A voice pack: the clips of a game's speech in one file (`.spp`), with an index. The pack has no header. Each clip is
// a run of frames of ITU-T G.722.1, one after another. The index has a pair of 32-bit little-endian words for each
// clip: its offset in the pack and its length. A clip's number is its place in the index. A pack has one of two forms.
// The layouts are as the games read them, at the addresses that each one names.
//
// The 3DS form: an index (`.bin`) and the codec's settings (`.dpb`). New Love Plus+ (CTR-P-BLPJ) has such a pack in
// `/Plus/Sound/`: `Siren14Voice.spp`, `Siren14voice.bin` and `Siren14Voice.dpb`. The addresses are in code.bin, loaded
// at 0x100000.
// - The index is in bytes (0x6d855c reads 8 bytes at number * 8). A last pair of the pack's size and 0 ends it.
// - The settings are four 32-bit little-endian words (0x68b950). The game reads exactly 16 bytes (0x6d84ec).
//
// The DS form: an index (`.vtb`) alone. Love Plus+ (NTR-BOXJ) has such a pack in `/sys/`: `Siren14Voice.spp` and
// `Siren14Voice.vtb`. The addresses are in the ARM9 binary, loaded at 0x2000000.
// - The index is in samples, 640 for a frame (0x2071204, and 0x2071b54 reads 8 bytes at number * 8). A pair of length 0
//   at the end is no clip. The index of the game has one. The last clip ends at the end of the pack.
// - The game's code sets the mode: 16,000 bit/s, the 14 kHz mode and one channel (0x2077d80).

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "xsflib/binary.h"

#include "sppwav/g7221/mode.h"

namespace sppwav::spp
{

// The codec's settings for every clip of a pack of the 3DS form.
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

// What a pack's form sets: the codec of its clips, the layout of its index, and what the game does with a clip.
struct Form
{
    // The bytes of a frame, and the arithmetic of the game's decoder.
    std::size_t frame_bytes = 0;
    const g7221::Arithmetic* arithmetic = nullptr;

    // The units of the index in a byte of the pack: 1 for bytes, and 16 for samples.
    uint32_t units_per_byte = 1;

    // Whether a pair of the pack's size and 0 ends the index. Otherwise the pairs of length 0 at its end are no clips.
    bool has_end_mark = false;

    // An import codes no clip of fewer frames.
    std::size_t least_frames = 1;

    // The game plays no clip of this many bytes or more.
    std::size_t clip_bytes_limit = 0;

    // The sample rate of the clips' WAV files: the rate at which the game plays the samples.
    uint32_t wav_rate = 0;

    // The sample rate of the WAV files that sppwav 0.1.0 exported, or 0 for a form that it didn't read.
    uint32_t old_wav_rate = 0;

    // Whether the game reads the clips' lengths from a lip-sync file.
    bool lip_sync_has_lengths = false;
};

// The DS form. A clip is at most 1,640 frames: the game refuses one of 0x10068 bytes or more (0x20712b0). The game
// plays the samples at 16,756,991 / 512 = 32,728.5 Hz (0x2077e30), and the codec's rate is 32,000 Hz. An import codes a
// clip of at least 2 frames. Before the game starts a clip, it decodes 4 frames into the stream's buffer (0x20778e8).
// With fewer frames in the clip, it decodes what an earlier clip left in memory. It stops a clip of 1 to 3 frames when
// the second block of the buffer starts, and that block is the clip's only from 2 frames on.
extern const Form kDsForm;

// The 3DS form with `settings`. Throws xsflib::FormatError unless they are of the mode of New Love Plus+: one channel
// in the 14 kHz mode, with frames of up to g7221::kMaxFrameBytes bytes.
Form FormOf(const Settings& settings);

// A clip's place in the pack, in bytes.
struct Clip
{
    uint32_t offset = 0;
    uint32_t length = 0;
};

// The index of a pack: the clips, and the bytes of the pairs of length 0 after them in a form without an end mark.
struct Index
{
    std::vector<Clip> clips;
    std::vector<uint8_t> trailing_pairs;
};

// Reads the settings file. Throws xsflib::FormatError if it has fewer than 16 bytes.
Settings ReadSettings(std::span<const uint8_t> dpb);

// The bytes of `index` in a pack of `pack_size` bytes: a pair for each clip, then the trailing pairs, then the end mark
// of a form that has one.
std::vector<uint8_t> WriteIndex(const Index& index, uint64_t pack_size, const Form& form);

// The places of clips of `lengths` bytes, one after another from offset 0 in their order. Throws xsflib::FormatError if
// the end of the last clip doesn't fit in the 32-bit words of the index.
std::vector<Clip> LayOutClips(std::span<const uint32_t> lengths, const Form& form);

// Reads the index of a pack of `pack_size` bytes, without its end mark. Throws xsflib::FormatError if the index isn't a
// whole number of pairs, if an offset or a length isn't a whole number of bytes, or if the index is of another pack. In
// a form with an end mark, the end mark must be the pack's size and 0, and no clip may run past the end of the pack. In
// a form without one, the highest end of the clips must be the pack's size.
Index ReadIndex(std::span<const uint8_t> index, uint64_t pack_size, const Form& form);

// The name of clip `clip` of a pack of `count` clips: its number, with the digits of the highest number.
std::string ClipName(std::size_t clip, std::size_t count);

// The bytes of `clip` in `pack`. Throws xsflib::FormatError if the clip runs past the end of the pack.
std::span<const uint8_t> ClipBytes(std::span<const uint8_t> pack, const Clip& clip);

// Decodes a clip to its samples, 640 for each frame. Throws xsflib::FormatError if the clip isn't a whole number of
// frames. Each clip starts from a new decoder. New Love Plus+ uses one voice for all the clips (0x6d9b38). The random
// values of the noise fill carry over from one clip to the next. Love Plus+ resets its decoder before each clip
// (0x20778a4).
std::vector<int16_t> DecodeClip(std::span<const uint8_t> clip, const Form& form);

// Codes `samples` into a clip of `form` (g7221::Encode): sample t of the samples is sample t of the clip's decode, and
// zeros pad the samples to a whole frame. Throws xsflib::FormatError for no samples, and for samples that would make a
// clip of fewer frames than the form's least_frames, or of its clip_bytes_limit or more.
std::vector<uint8_t> EncodeClip(std::span<const int16_t> samples, const Form& form);

// A clip that an import writes into the pack, and whether it keeps the bytes of the clip that was there.
struct ImportedClip
{
    std::vector<uint8_t> bytes;
    bool kept = false;
};

// Imports `samples` in place of `clip`. Samples equal to the decode of `clip` keep its bytes. Other samples are coded
// with EncodeClip, and so are all samples for a clip that isn't a whole number of frames.
ImportedClip ImportClip(std::span<const uint8_t> clip, std::span<const int16_t> samples, const Form& form);

} // namespace sppwav::spp

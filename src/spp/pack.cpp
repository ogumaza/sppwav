// SPDX-License-Identifier: MIT

#include "sppwav/spp/pack.h"

#include <algorithm>
#include <cstdio>
#include <string>

#include "xsflib/bytes.h"

#include "sppwav/g7221/decoder.h"
#include "sppwav/g7221/encoder.h"

namespace sppwav::spp
{

namespace
{

// The sample rate of the WAV files. Both games play the samples of a clip at 32,728.5 Hz: the DS at the rate of its
// timer, and the 3DS at the output rate of its DSP, one sample of the clip for each sample of the output.
constexpr uint32_t kWavRate = 32728;

// The length of New Love Plus+'s clips is limited by its 16 slots: the game loads a clip only while the clips in them,
// the new one included, have fewer bytes than this (0x6d7fe8 to 0x6d8024).
constexpr std::size_t k3dsClipBytesLimit = 0x60000;

// A time in hundredths of a second as text, such as "167.15 s".
std::string Seconds(std::size_t hundredths)
{
    char text[32];
    std::snprintf(text, sizeof(text), "%zu.%02zu s", hundredths / 100, hundredths % 100);

    return text;
}

// The error for an index that isn't of the pack beside it. `difference` says how the two differ.
xsflib::FormatError OtherPackError(const std::string& difference)
{
    return xsflib::FormatError("the index is of another pack: " + difference);
}

} // namespace

constinit const Form kDsForm = {
    .frame_bytes = 40,
    .arithmetic = &g7221::kLovePlusPlusDs,
    .units_per_byte = 16,
    .least_frames = 2,
    .clip_bytes_limit = 0x10068,
    .wav_rate = kWavRate,
};

Form FormOf(const Settings& settings)
{
    if (settings.Bandwidth() != 14000 || settings.Channels() != 1)
    {
        throw xsflib::FormatError("only one channel in the 14 kHz mode is supported");
    }

    if (settings.FrameBytes() < g7221::kMinFrameBytes || settings.FrameBytes() > g7221::kMaxFrameBytes)
    {
        throw xsflib::FormatError("the settings give frames of " + std::to_string(settings.FrameBytes()) +
                                  " bytes. sppwav reads frames of " + std::to_string(g7221::kMinFrameBytes) + " to " +
                                  std::to_string(g7221::kMaxFrameBytes) + " bytes.");
    }

    return {
        .frame_bytes = settings.FrameBytes(),
        .arithmetic = &g7221::kNewLovePlusPlus,
        .has_end_mark = true,
        .clip_bytes_limit = k3dsClipBytesLimit,
        .wav_rate = kWavRate,
        .old_wav_rate = g7221::kSampleRate,
        .lip_sync_has_lengths = true,
    };
}

Settings ReadSettings(std::span<const uint8_t> dpb)
{
    const xsflib::Reader reader(dpb);
    if (reader.Size() < 16)
    {
        throw xsflib::FormatError("the settings file has " + std::to_string(reader.Size()) + " bytes, not 16");
    }

    return {
        .rate_steps = reader.U32(0),
        .bandwidth_shift = reader.U32(4),
        .channels_and_routing = reader.U32(8),
        .word3 = reader.U32(12),
    };
}

std::vector<uint8_t> WriteIndex(const Index& index, uint64_t pack_size, const Form& form)
{
    std::vector<uint8_t> bytes;
    bytes.reserve(8 * (index.clips.size() + 1) + index.trailing_pairs.size());
    for (const Clip& clip : index.clips)
    {
        xsflib::AppendLe32(bytes, clip.offset * form.units_per_byte);
        xsflib::AppendLe32(bytes, clip.length * form.units_per_byte);
    }

    bytes.insert(bytes.end(), index.trailing_pairs.begin(), index.trailing_pairs.end());
    if (form.has_end_mark)
    {
        xsflib::AppendLe32(bytes, static_cast<uint32_t>(pack_size));
        xsflib::AppendLe32(bytes, 0);
    }

    return bytes;
}

std::vector<Clip> LayOutClips(std::span<const uint32_t> lengths, const Form& form)
{
    const uint64_t limit = (uint64_t{1} << 32) / form.units_per_byte;
    std::vector<Clip> clips;
    clips.reserve(lengths.size());
    uint64_t offset = 0;
    for (uint32_t length : lengths)
    {
        clips.push_back({.offset = static_cast<uint32_t>(offset), .length = length});
        offset += length;
        if (offset >= limit)
        {
            throw xsflib::FormatError("the clips together have " + std::to_string(limit) +
                                      " bytes or more, past the offsets of the index");
        }
    }

    return clips;
}

Index ReadIndex(std::span<const uint8_t> index, uint64_t pack_size, const Form& form)
{
    const xsflib::Reader reader(index);
    if (reader.Size() == 0 || reader.Size() % 8 != 0)
    {
        throw xsflib::FormatError("the index has " + std::to_string(reader.Size()) +
                                  " bytes, not a whole number of 8-byte entries");
    }

    // The count of clips: the pairs before the end mark, or before the pairs of length 0 at the end.
    Index result;
    std::size_t count = reader.Size() / 8;
    if (form.has_end_mark)
    {
        --count;
        if (reader.U32(8 * count) != pack_size || reader.U32(8 * count + 4) != 0)
        {
            throw OtherPackError("it doesn't end with this pack's size (" + std::to_string(pack_size) +
                                 " bytes) and 0");
        }
    }
    else
    {
        while (count > 0 && reader.U32(8 * count - 4) == 0)
        {
            --count;
        }

        result.trailing_pairs.assign(index.begin() + static_cast<std::ptrdiff_t>(8 * count), index.end());
    }

    result.clips.resize(count);
    uint64_t clips_end = 0;
    for (std::size_t i = 0; i < count; ++i)
    {
        const uint32_t offset = reader.U32(8 * i);
        const uint32_t length = reader.U32(8 * i + 4);
        if (offset % form.units_per_byte != 0 || length % form.units_per_byte != 0)
        {
            throw xsflib::FormatError("clip " + std::to_string(i) +
                                      " isn't a whole number of bytes: the index gives its offset and its length in "
                                      "samples, " +
                                      std::to_string(form.units_per_byte) + " to a byte");
        }

        result.clips[i] = {.offset = offset / form.units_per_byte, .length = length / form.units_per_byte};
        const uint64_t end = uint64_t{result.clips[i].offset} + result.clips[i].length;
        if (form.has_end_mark && end > pack_size)
        {
            throw xsflib::FormatError("clip " + std::to_string(i) + " runs past the end of the pack");
        }

        clips_end = std::max(clips_end, end);
    }

    if (!form.has_end_mark && clips_end != pack_size)
    {
        throw OtherPackError("its clips end at byte " + std::to_string(clips_end) + ", and this pack has " +
                             std::to_string(pack_size) + " bytes");
    }

    return result;
}

std::string ClipName(std::size_t clip, std::size_t count)
{
    const std::size_t digits = std::to_string(count > 0 ? count - 1 : 0).size();
    std::string name = std::to_string(clip);
    name.insert(0, digits - std::min(digits, name.size()), '0');

    return name;
}

std::span<const uint8_t> ClipBytes(std::span<const uint8_t> pack, const Clip& clip)
{
    if (uint64_t{clip.offset} + clip.length > pack.size())
    {
        throw xsflib::FormatError("the clip runs past the end of the pack");
    }

    return pack.subspan(clip.offset, clip.length);
}

std::vector<int16_t> DecodeClip(std::span<const uint8_t> clip, const Form& form)
{
    if (clip.size() % form.frame_bytes != 0)
    {
        throw xsflib::FormatError("the clip has " + std::to_string(clip.size()) + " bytes, not a whole number of " +
                                  std::to_string(form.frame_bytes) + "-byte frames");
    }

    return g7221::Decode(clip, form.frame_bytes, *form.arithmetic);
}

std::vector<uint8_t> EncodeClip(std::span<const int16_t> samples, const Form& form)
{
    if (samples.empty())
    {
        throw xsflib::FormatError("no samples");
    }

    const std::size_t frames = (samples.size() + g7221::kFrameSamples - 1) / g7221::kFrameSamples;
    if (frames < form.least_frames)
    {
        throw xsflib::FormatError("too short: the game can play part of another clip after it. Add silence up to " +
                                  std::to_string(form.least_frames * g7221::kFrameSamples) + " samples.");
    }

    if (frames * form.frame_bytes >= form.clip_bytes_limit)
    {
        const std::size_t most = (form.clip_bytes_limit - 1) / form.frame_bytes * g7221::kFrameSamples;
        throw xsflib::FormatError(Seconds((samples.size() * 100 + form.wav_rate - 1) / form.wav_rate) +
                                  " of samples, more than the " + Seconds(most * 100 / form.wav_rate) +
                                  " that the game plays in a clip");
    }

    return g7221::Encode(samples, form.frame_bytes, *form.arithmetic);
}

ImportedClip ImportClip(std::span<const uint8_t> clip, std::span<const int16_t> samples, const Form& form)
{
    // Only whole frames have a decode to compare. A clip of another size is coded again.
    if (clip.size() % form.frame_bytes == 0 && samples.size() * form.frame_bytes == clip.size() * g7221::kFrameSamples)
    {
        const std::vector<int16_t> decoded = DecodeClip(clip, form);
        if (std::equal(decoded.begin(), decoded.end(), samples.begin(), samples.end()))
        {
            return {.bytes = std::vector<uint8_t>(clip.begin(), clip.end()), .kept = true};
        }
    }

    return {.bytes = EncodeClip(samples, form)};
}

} // namespace sppwav::spp

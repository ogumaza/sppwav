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

// `samples` as a time in hundredths of a second, rounded up, such as "170.96 s".
std::string Seconds(std::size_t samples)
{
    const std::size_t hundredths = (samples * 100 + g7221::kSampleRate - 1) / g7221::kSampleRate;
    char text[32];
    std::snprintf(text, sizeof(text), "%zu.%02zu s", hundredths / 100, hundredths % 100);

    return text;
}

} // namespace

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

std::vector<uint8_t> WriteIndex(std::span<const Clip> clips, uint64_t pack_size)
{
    std::vector<uint8_t> index;
    index.reserve(8 * (clips.size() + 1));
    for (const Clip& clip : clips)
    {
        xsflib::AppendLe32(index, clip.offset);
        xsflib::AppendLe32(index, clip.length);
    }

    xsflib::AppendLe32(index, static_cast<uint32_t>(pack_size));
    xsflib::AppendLe32(index, 0);

    return index;
}

std::vector<Clip> LayOutClips(std::span<const uint32_t> lengths)
{
    std::vector<Clip> clips;
    clips.reserve(lengths.size());
    uint64_t offset = 0;
    for (uint32_t length : lengths)
    {
        clips.push_back({.offset = static_cast<uint32_t>(offset), .length = length});
        offset += length;
        if (offset > 0xFFFFFFFFu)
        {
            throw xsflib::FormatError("the clips together have 4 GiB or more, past the offsets of the index");
        }
    }

    return clips;
}

std::vector<Clip> ReadIndex(std::span<const uint8_t> index, uint64_t pack_size)
{
    const xsflib::Reader reader(index);
    if (reader.Size() == 0 || reader.Size() % 8 != 0)
    {
        throw xsflib::FormatError("the index has " + std::to_string(reader.Size()) +
                                  " bytes, not a whole number of 8-byte entries");
    }

    const std::size_t count = reader.Size() / 8 - 1;
    if (reader.U32(8 * count) != pack_size || reader.U32(8 * count + 4) != 0)
    {
        throw xsflib::FormatError("the index is of another pack: it doesn't end with this pack's size (" +
                                  std::to_string(pack_size) + " bytes) and 0");
    }

    std::vector<Clip> clips(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        clips[i] = {.offset = reader.U32(8 * i), .length = reader.U32(8 * i + 4)};
        if (uint64_t{clips[i].offset} + clips[i].length > pack_size)
        {
            throw xsflib::FormatError("clip " + std::to_string(i) + " runs past the end of the pack");
        }
    }

    return clips;
}

std::span<const uint8_t> ClipBytes(std::span<const uint8_t> pack, const Clip& clip)
{
    if (uint64_t{clip.offset} + clip.length > pack.size())
    {
        throw xsflib::FormatError("the clip runs past the end of the pack");
    }

    return pack.subspan(clip.offset, clip.length);
}

void CheckSupported(const Settings& settings)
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
}

std::vector<int16_t> DecodeClip(std::span<const uint8_t> clip, const Settings& settings)
{
    CheckSupported(settings);
    if (clip.size() % settings.FrameBytes() != 0)
    {
        throw xsflib::FormatError("the clip has " + std::to_string(clip.size()) + " bytes, not a whole number of " +
                                  std::to_string(settings.FrameBytes()) + "-byte frames");
    }

    return g7221::Decode(clip, settings.FrameBytes());
}

std::vector<uint8_t> EncodeClip(std::span<const int16_t> samples, const Settings& settings)
{
    CheckSupported(settings);
    if (samples.empty())
    {
        throw xsflib::FormatError("no samples");
    }

    const std::size_t frames = (samples.size() + g7221::kFrameSamples - 1) / g7221::kFrameSamples;
    if (frames * settings.FrameBytes() >= kClipBytesLimit)
    {
        const std::size_t most = (kClipBytesLimit - 1) / settings.FrameBytes() * g7221::kFrameSamples;
        throw xsflib::FormatError(Seconds(samples.size()) + " of samples, more than the " + Seconds(most) +
                                  " that the game plays in a clip");
    }

    return g7221::Encode(samples, settings.FrameBytes());
}

ImportedClip ImportClip(std::span<const uint8_t> clip, std::span<const int16_t> samples, const Settings& settings)
{
    if (samples.size() * settings.FrameBytes() == clip.size() * g7221::kFrameSamples)
    {
        const std::vector<int16_t> decoded = DecodeClip(clip, settings);
        if (std::equal(decoded.begin(), decoded.end(), samples.begin(), samples.end()))
        {
            return {.bytes = std::vector<uint8_t>(clip.begin(), clip.end()), .kept = true};
        }
    }

    return {.bytes = EncodeClip(samples, settings)};
}

} // namespace sppwav::spp

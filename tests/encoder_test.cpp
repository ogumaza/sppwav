// SPDX-License-Identifier: MIT

// The encoder on a test signal that the test builds, through the decoder: the transforms, the frames of the signal and
// their decode, the lag and the level of the decode, and the frames of an envelope too long for a frame.
//
//     sppwav_encoder_test                   runs the tests
//     sppwav_encoder_test --write <folder>  writes the frames of the tests into <folder>: signal.frames and
//                                           long_envelope.frames (46 bytes a frame), and long_envelope_small.frames
//                                           (10 bytes a frame)

#include "sppwav/g7221/encoder.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

#include "xsflib/sha256.h"
#include "xsflib/testing/check.h"
#include "xsflib/testing/write_mode.h"

#include "decoded_frames.h"
#include "sppwav/g7221/decoder.h"
#include "sppwav/g7221/transform.h"
#include "test_signals.h"

namespace
{

using sppwav::g7221::kFrameSamples;

constexpr std::size_t kFrameBytes = 46;

// The frames of the test signal: a record of the encoder's output. Every platform makes the same frames.
constexpr const char* kFramesSha256 = "b9e0bc290a8fe572991c6549407b5ec6e6710d4f59135691306ffec186a4594b";

// The decode of those frames.
constexpr const char* kDecodeSha256 = "cb1d64d714f3bea53c6e2fda49aeaf1eeeb3aded997f8c01f36ad3b7aefcbbdf";

double Energy(std::span<const int16_t> samples)
{
    double sum = 0.0;
    for (int16_t sample : samples)
    {
        sum += static_cast<double>(sample) * sample;
    }

    return sum;
}

// The forward transform, rounded to whole coefficients, and the game's inverse transform return the noise. Block k
// comes out of the coefficients of blocks k - 1 and k, and of blocks k and k + 1. The coefficients have about 1/39 of
// the level of the samples. Rounding them leaves an error about 46 dB under the signal.
void TestTransforms()
{
    constexpr int kBlocks = 12;
    sppwav::testing::XorShift random(7);
    std::vector<int16_t> noise((kBlocks + 1) * kFrameSamples);
    for (std::size_t t = 0; t < kBlocks * kFrameSamples; ++t)
    {
        noise[t] = static_cast<int16_t>(random.Noise(8000));
    }

    sppwav::g7221::InverseTransform inverse;
    std::vector<int16_t> out;
    for (int k = 0; k < kBlocks; ++k)
    {
        const std::array<double, kFrameSamples> coefficients = sppwav::g7221::ForwardTransform(
            std::span<const int16_t, 2 * kFrameSamples>(noise.data() + k * kFrameSamples, 2 * kFrameSamples));
        std::array<int16_t, kFrameSamples> whole;
        for (std::size_t m = 0; m < whole.size(); ++m)
        {
            whole[m] = static_cast<int16_t>(std::lround(coefficients[m]));
        }

        const std::array<int16_t, kFrameSamples> block = inverse.Run(whole);
        out.insert(out.end(), block.begin(), block.end());
    }

    // Blocks 1 on: the signal over the error, and the gain.
    std::vector<int16_t> error;
    for (std::size_t t = kFrameSamples; t < out.size(); ++t)
    {
        error.push_back(static_cast<int16_t>(out[t] - noise[t]));
    }

    const std::span<const int16_t> in = std::span<const int16_t>(noise).subspan(kFrameSamples, error.size());
    const std::span<const int16_t> back = std::span<const int16_t>(out).subspan(kFrameSamples);
    const double snr = 10 * std::log10(Energy(in) / Energy(error));
    const double gain = 10 * std::log10(Energy(back) / Energy(in));
    XSFLIB_CHECK(snr > 40.0);
    XSFLIB_CHECK(std::abs(gain) < 0.01);
}

// The best lag of `decoded` against `in` over samples `first` to `last`, from -640 to 640.
int BestLag(std::span<const int16_t> in, std::span<const int16_t> decoded, std::size_t first, std::size_t last)
{
    int best = 0;
    double best_sum = -1.0;
    for (int lag = -kFrameSamples; lag <= kFrameSamples; ++lag)
    {
        double sum = 0.0;
        for (std::size_t t = first; t < last; ++t)
        {
            sum += static_cast<double>(in[t]) * decoded[static_cast<std::size_t>(static_cast<int>(t) + lag)];
        }

        if (sum > best_sum)
        {
            best = lag;
            best_sum = sum;
        }
    }

    return best;
}

// The frames of the test signal.
std::vector<uint8_t> SignalFrames()
{
    return sppwav::g7221::Encode(sppwav::testing::TestSignal(), kFrameBytes);
}

void TestEncodeSignal()
{
    const std::vector<int16_t> signal = sppwav::testing::TestSignal();

    const std::vector<uint8_t> frames = SignalFrames();
    const std::vector<int16_t> decoded = sppwav::g7221::Decode(frames, kFrameBytes);

    // 16,100 samples are 26 blocks, the last one in part.
    XSFLIB_REQUIRE(frames.size() == 26 * kFrameBytes);
    XSFLIB_REQUIRE(decoded.size() == 26 * kFrameSamples);
    XSFLIB_CHECK(BestLag(signal, decoded, kFrameSamples, sppwav::testing::kVoiceEnd) == 0);

    // The level in each window of 50 ms of the voice after the first, and of the noise. The noise requires more bits
    // than a frame has. The regions that don't fit come out as noise fill.
    const auto level_difference = [&](std::size_t first)
    {
        const double in = Energy(std::span<const int16_t>(signal).subspan(first, 1600));
        const double out = Energy(std::span<const int16_t>(decoded).subspan(first, 1600));

        return std::abs(10 * std::log10(out / in));
    };

    for (std::size_t first = 1600; first < sppwav::testing::kVoiceEnd; first += 1600)
    {
        XSFLIB_CHECK(level_difference(first) < 1.0);
    }

    XSFLIB_CHECK(level_difference(sppwav::testing::kSilenceEnd) < 4.0);
    XSFLIB_CHECK(level_difference(sppwav::testing::kSilenceEnd + 1600) < 4.0);

    // The blocks of silence whose frames have only silence come out as zeros.
    const auto silent = std::span<const int16_t>(decoded).subspan(16 * kFrameSamples, 3 * kFrameSamples);
    XSFLIB_CHECK(std::all_of(silent.begin(), silent.end(), [](int16_t sample) { return sample == 0; }));
    XSFLIB_CHECK(xsflib::Sha256::Hex(xsflib::Sha256::Of(frames)) == kFramesSha256);
    XSFLIB_CHECK(sppwav::testing::Sha256Hex(decoded) == kDecodeSha256);
}

// The envelope with the longest codes that the text's range of rms_index allows: 385 bits, where a frame has 368.
// Coded as it is, its last bits and the categorization bits would be past the frame's end.
constexpr std::array<int, sppwav::g7221::kRegions> kLongEnvelope = {
    -4, 4, 14, 24, 12, 1, 11, 0, 10, 20, 8, 18, 6, 15, 24, 15, 24, 15, 24, 13, 22, 11, 20, 9, 18, 7, -4, -15};

// A frame of `frame_bytes` bytes of coefficients whose regions have the levels of kLongEnvelope, 2^(rms_index / 2),
// then a frame of ones. A decoder that reads past a frame's end into the frame after it, as the game's does, reads the
// ones there. This decoder reads zeros.
std::vector<uint8_t> LongEnvelopeFrames(std::size_t frame_bytes)
{
    constexpr double kSqrt2 = 1.4142135623730951;
    std::array<double, kFrameSamples> coefficients = {};
    for (int r = 0; r < sppwav::g7221::kRegions; ++r)
    {
        const int odd = kLongEnvelope[static_cast<std::size_t>(r)] & 1;
        const double level =
            std::ldexp(odd != 0 ? kSqrt2 : 1.0, (kLongEnvelope[static_cast<std::size_t>(r)] - odd) / 2);
        for (int i = 0; i < sppwav::g7221::kRegionSize; ++i)
        {
            coefficients[static_cast<std::size_t>(r * sppwav::g7221::kRegionSize + i)] = i % 2 == 0 ? level : -level;
        }
    }

    std::vector<uint8_t> frames(2 * frame_bytes, 0xff);
    sppwav::g7221::EncodeFrame(coefficients, std::span<uint8_t>(frames).first(frame_bytes));

    return frames;
}

// The smallest frame that the codec accepts.
constexpr std::size_t kSmallFrameBytes = sppwav::g7221::kMinFrameBytes;

// The frames of LongEnvelopeFrames at a frame size, with the hash of the frames (a record of the encoder's output) and
// of the decode of the first frame: its coefficients and its samples. The frame of ones only follows the first frame.
// At the smallest size, the envelope as the text codes it would pass the frame's end.
struct LongEnvelopeCase
{
    std::size_t frame_bytes;
    const char* frames_sha256;
    const char* coefficients_sha256;
    const char* samples_sha256;
};

constexpr LongEnvelopeCase kLongEnvelopeCases[] = {
    {kFrameBytes, "25f349613961dc3923d081b9bdd25eb320c97481965efa753bf223759e44c11d",
     "bba9f0397aededa4861ba33659a676b9af164785ff866b3298808053a3b385c9",
     "b345e90183905750168b0ec92ea062995e8a298102b8d023d1aa0c73566cc321"},
    {kSmallFrameBytes, "853dbf21c4a337409455ac1438621cd920417ccd79c48a2bb8e2195c833f7a12",
     "518d8d3874c4fc8c7a7063f7e6ec44b00e304aab36edbafb5a233b5473c56f38",
     "8b7cc939cf7805197e4077deba09493277d6eee52b3240d7b2db66605342ad9c"},
};

// The encoder fits the envelope and the categorization bits into the frame, at the game's frame size and at the
// smallest: the frames and the decode of the first frame have the recorded hashes.
void TestLongEnvelope()
{
    for (const LongEnvelopeCase& expected : kLongEnvelopeCases)
    {
        const std::vector<uint8_t> frames = LongEnvelopeFrames(expected.frame_bytes);
        XSFLIB_REQUIRE(xsflib::Sha256::Hex(xsflib::Sha256::Of(frames)) == expected.frames_sha256);

        const sppwav::testing::DecodedFrames decoded = sppwav::testing::DecodeFrames(
            std::span<const uint8_t>(frames).first(expected.frame_bytes), expected.frame_bytes);

        XSFLIB_CHECK(sppwav::testing::Sha256Hex(decoded.coefficients) == expected.coefficients_sha256);
        XSFLIB_CHECK(sppwav::testing::Sha256Hex(decoded.samples) == expected.samples_sha256);
    }
}

// At 80 bytes a frame (32,000 bit/s), the voice of the test signal comes back with no lag and at its level.
void TestOtherFrameSize()
{
    constexpr std::size_t kOtherFrameBytes = 80;
    const std::vector<int16_t> signal = sppwav::testing::TestSignal();

    const std::vector<uint8_t> frames = sppwav::g7221::Encode(signal, kOtherFrameBytes);
    const std::vector<int16_t> decoded = sppwav::g7221::Decode(frames, kOtherFrameBytes);

    XSFLIB_REQUIRE(frames.size() == 26 * kOtherFrameBytes);
    XSFLIB_REQUIRE(decoded.size() == 26 * kFrameSamples);
    XSFLIB_CHECK(BestLag(signal, decoded, kFrameSamples, sppwav::testing::kVoiceEnd) == 0);
    for (std::size_t first = 1600; first < sppwav::testing::kVoiceEnd; first += 1600)
    {
        const double in = Energy(std::span<const int16_t>(signal).subspan(first, 1600));
        const double out = Energy(std::span<const int16_t>(decoded).subspan(first, 1600));
        XSFLIB_CHECK(std::abs(10 * std::log10(out / in)) < 1.0);
    }
}

// N blocks of samples, the last one whole or not, make N frames.
void TestLengths()
{
    const std::vector<int16_t> samples(1281, 1000);

    XSFLIB_CHECK(sppwav::g7221::Encode({}, kFrameBytes).empty());
    XSFLIB_CHECK(sppwav::g7221::Encode(std::span(samples).first(1), kFrameBytes).size() == kFrameBytes);
    XSFLIB_CHECK(sppwav::g7221::Encode(std::span(samples).first(640), kFrameBytes).size() == kFrameBytes);
    XSFLIB_CHECK(sppwav::g7221::Encode(std::span(samples).first(641), kFrameBytes).size() == 2 * kFrameBytes);
    XSFLIB_CHECK(sppwav::g7221::Encode(samples, kFrameBytes).size() == 3 * kFrameBytes);
}

// A frame of silence decodes to silence.
void TestSilence()
{
    const std::array<double, kFrameSamples> silence = {};
    std::array<uint8_t, kFrameBytes> frame = {};

    sppwav::g7221::EncodeFrame(silence, frame);
    sppwav::g7221::Decoder decoder(kFrameBytes);
    const std::array<int16_t, kFrameSamples> samples = decoder.DecodeFrame(frame);

    XSFLIB_CHECK(std::all_of(samples.begin(), samples.end(), [](int16_t sample) { return sample == 0; }));
}

// A NaN coefficient counts as 0, and an infinity as the loudest value.
void TestNotANumber()
{
    std::array<double, kFrameSamples> coefficients = {};
    coefficients[5] = std::numeric_limits<double>::quiet_NaN();
    coefficients[25] = std::numeric_limits<double>::infinity();
    coefficients[45] = -std::numeric_limits<double>::infinity();
    std::array<uint8_t, kFrameBytes> frame = {};

    sppwav::g7221::EncodeFrame(coefficients, frame);
    sppwav::g7221::Decoder decoder(kFrameBytes);
    decoder.DecodeFrame(frame);

    XSFLIB_CHECK(decoder.Coefficients()[5] == 0);
    XSFLIB_CHECK(decoder.Coefficients()[25] > 1000);
    XSFLIB_CHECK(decoder.Coefficients()[45] < -1000);
}

void TestFrameSizes()
{
    const std::array<double, kFrameSamples> silence = {};
    std::array<uint8_t, 45> odd = {};
    std::array<uint8_t, 8> too_small = {};

    XSFLIB_CHECK(xsflib::testing::Throws<std::invalid_argument>([&] { sppwav::g7221::EncodeFrame(silence, odd); }));
    XSFLIB_CHECK(
        xsflib::testing::Throws<std::invalid_argument>([&] { sppwav::g7221::EncodeFrame(silence, too_small); }));
    XSFLIB_CHECK(xsflib::testing::Throws<std::invalid_argument>([] { sppwav::g7221::Encode({}, 8); }));
    XSFLIB_CHECK(sppwav::g7221::Encode(std::vector<int16_t>(640), 10).size() == 10);
    XSFLIB_CHECK(xsflib::testing::Throws<std::invalid_argument>([] { sppwav::g7221::Encode({}, 45); }));
    XSFLIB_CHECK(xsflib::testing::Throws<std::invalid_argument>(
        [] { sppwav::g7221::Encode({}, sppwav::g7221::kMaxFrameBytes + 2); }));
}

} // namespace

int main(int argc, char** argv)
{
    if (const std::optional<std::filesystem::path> folder = xsflib::testing::WriteFolder(argc, argv))
    {
        return xsflib::testing::WriteFiles("encoder --write", *folder,
                                           {{"signal.frames", SignalFrames()},
                                            {"long_envelope.frames", LongEnvelopeFrames(kFrameBytes)},
                                            {"long_envelope_small.frames", LongEnvelopeFrames(kSmallFrameBytes)}});
    }

    return xsflib::testing::RunTest("encoder",
                                    []
                                    {
                                        TestTransforms();
                                        TestEncodeSignal();
                                        TestLongEnvelope();
                                        TestOtherFrameSize();
                                        TestLengths();
                                        TestSilence();
                                        TestNotANumber();
                                        TestFrameSizes();
                                    });
}

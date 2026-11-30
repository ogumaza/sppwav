// SPDX-License-Identifier: MIT

// The encoder on a test signal that the test builds, through the decoder: the transforms, the frames of the signal and
// their decode, the lag and the level of the decode, the frames of a triangle wave, and the frames of an envelope too
// long for a frame. Each runs in the arithmetic of New Love Plus+ (CTR-P-BLPJ) and in that of Love Plus+ for the
// Nintendo DS (NTR-BOXJ). In the second, a loud signal and frames of random coefficients have bits that run out.
//
//     sppwav_encoder_test                   runs the tests
//     sppwav_encoder_test --write <folder>  writes the frames of the tests into <folder>: signal.frames,
//                                           triangle.frames and long_envelope.frames (46 bytes a frame),
//                                           long_envelope_small.frames (10 bytes a frame), and ds_signal.frames,
//                                           ds_triangle.frames, ds_long_envelope.frames, ds_bound_envelope.frames,
//                                           ds_loud.frames and ds_run_out.frames (40 bytes a frame)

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

using sppwav::g7221::Arithmetic;
using sppwav::g7221::kFrameSamples;
using sppwav::g7221::kLovePlusPlusDs;
using sppwav::g7221::kNewLovePlusPlus;
using sppwav::testing::DecodedFrames;
using sppwav::testing::DecodeFrames;

constexpr std::size_t kFrameBytes = 46;
constexpr std::size_t kDsFrameBytes = 40;

// Frames of a signal at a game's frame size: the hash of the frames, a record of the encoder's output that every
// platform makes, and of their decode.
struct SignalCase
{
    std::size_t frame_bytes;
    const Arithmetic& arithmetic;
    const char* frames_sha256;
    const char* decode_sha256;
};

// The test signal in each arithmetic.
constexpr SignalCase kSignalCases[] = {
    {kFrameBytes, kNewLovePlusPlus, "b9e0bc290a8fe572991c6549407b5ec6e6710d4f59135691306ffec186a4594b",
     "cb1d64d714f3bea53c6e2fda49aeaf1eeeb3aded997f8c01f36ad3b7aefcbbdf"},
    {kDsFrameBytes, kLovePlusPlusDs, "a829da18dadc541f09b69edb4c76640739bc5aa14f92c938ef2ff635a4206fbc",
     "43da7b46f8b3fd4d69700794b3158e445cbde96efcc3d21240cce25a6d4d325f"},
};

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
// the level of the samples. Rounding them leaves an error about 46 dB under the signal. In the arithmetic of Love
// Plus+, the coefficients are in the scale of a frame with a block scale. The angles of that game's DCT-IV leave an
// error about 39 dB under the signal.
void TestTransforms(const Arithmetic& arithmetic, int block_scale, double least_snr)
{
    constexpr int kBlocks = 12;
    sppwav::testing::XorShift random(7);
    std::vector<int16_t> noise((kBlocks + 1) * kFrameSamples);
    for (std::size_t t = 0; t < kBlocks * kFrameSamples; ++t)
    {
        noise[t] = static_cast<int16_t>(random.Noise(8000));
    }

    sppwav::g7221::InverseTransform inverse(arithmetic);
    std::vector<int16_t> out;
    for (int k = 0; k < kBlocks; ++k)
    {
        const std::array<double, kFrameSamples> coefficients = sppwav::g7221::ForwardTransform(
            std::span<const int16_t, 2 * kFrameSamples>(noise.data() + k * kFrameSamples, 2 * kFrameSamples),
            arithmetic);
        std::array<int16_t, kFrameSamples> whole;
        for (std::size_t m = 0; m < whole.size(); ++m)
        {
            whole[m] = static_cast<int16_t>(std::lround(std::ldexp(coefficients[m], block_scale)));
        }

        const std::array<int16_t, kFrameSamples> block = inverse.Run(whole, block_scale);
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
    XSFLIB_CHECK(snr > least_snr);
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
std::vector<uint8_t> SignalFrames(const SignalCase& expected)
{
    return sppwav::g7221::Encode(sppwav::testing::TestSignal(), expected.frame_bytes, expected.arithmetic);
}

// A triangle wave of 160 Hz in each arithmetic. Only its lowest regions are loud, and the bits of a frame code them in
// categories 0 and 1, the finest steps. The frames of the test signal don't reach category 0 at these frame sizes.
constexpr SignalCase kTriangleCases[] = {
    {kFrameBytes, kNewLovePlusPlus, "681c3d9cc42a6ecb6ea7d42ac986d59a18871c3d215f2c8911edd5b563251433",
     "d096cfc5669d8cecc8bb0493a59861a39f380c1ebc4828e59458cc616ab947d0"},
    {kDsFrameBytes, kLovePlusPlusDs, "a547553ef1722d74433a1d06090d48d26ef22bc75300178b22fe752c9128dded",
     "d5539837438656f4b3eb4e782fc91f260fdf90fb3946e7fbedb0f6b0642a6a2e"},
};

std::vector<uint8_t> TriangleFrames(const SignalCase& expected)
{
    constexpr int kPeriod = 200;
    constexpr int kPeak = 4000;
    std::vector<int16_t> signal(15 * kFrameSamples);
    for (std::size_t t = 0; t < signal.size(); ++t)
    {
        const int phase = static_cast<int>(t % kPeriod);
        const int rise = phase < kPeriod / 2 ? phase : kPeriod - phase;
        signal[t] = static_cast<int16_t>(rise * (4 * kPeak / kPeriod) - kPeak);
    }

    return sppwav::g7221::Encode(signal, expected.frame_bytes, expected.arithmetic);
}

// The frames of a case have the recorded hash and decode with no error, to samples of the recorded hash.
void CheckCase(const std::vector<uint8_t>& frames, const SignalCase& expected)
{
    XSFLIB_REQUIRE(xsflib::Sha256::Hex(xsflib::Sha256::Of(frames)) == expected.frames_sha256);

    const DecodedFrames decoded = DecodeFrames(frames, expected.frame_bytes, expected.arithmetic);

    XSFLIB_CHECK(decoded.errors.empty());
    XSFLIB_CHECK(sppwav::testing::Sha256Hex(decoded.samples) == expected.decode_sha256);
}

// The difference in dB between the levels of `in` and of `out` in the window of 50 ms from sample `first`.
double LevelDifference(std::span<const int16_t> in, std::span<const int16_t> out, std::size_t first)
{
    return std::abs(10 * std::log10(Energy(out.subspan(first, 1600)) / Energy(in.subspan(first, 1600))));
}

// The voice of the test signal comes back in `decoded` with no lag, and at its level in each window after the first.
void CheckVoice(std::span<const int16_t> signal, std::span<const int16_t> decoded)
{
    XSFLIB_CHECK(BestLag(signal, decoded, kFrameSamples, sppwav::testing::kVoiceEnd) == 0);
    for (std::size_t first = 1600; first < sppwav::testing::kVoiceEnd; first += 1600)
    {
        XSFLIB_CHECK(LevelDifference(signal, decoded, first) < 1.0);
    }
}

void TestEncodeSignal(const SignalCase& expected)
{
    const std::vector<int16_t> signal = sppwav::testing::TestSignal();

    const std::vector<uint8_t> frames = SignalFrames(expected);
    const std::vector<int16_t> decoded = sppwav::g7221::Decode(frames, expected.frame_bytes, expected.arithmetic);

    // 16,100 samples are 26 blocks, the last one in part.
    XSFLIB_REQUIRE(frames.size() == 26 * expected.frame_bytes);
    XSFLIB_REQUIRE(decoded.size() == 26 * kFrameSamples);
    CheckVoice(signal, decoded);

    // The level of the noise. The noise requires more bits than a frame has. The regions that don't fit come out as
    // noise fill.
    XSFLIB_CHECK(LevelDifference(signal, decoded, sppwav::testing::kSilenceEnd) < 4.0);
    XSFLIB_CHECK(LevelDifference(signal, decoded, sppwav::testing::kSilenceEnd + 1600) < 4.0);

    // The blocks of silence whose frames have only silence come out as zeros.
    const auto silent = std::span<const int16_t>(decoded).subspan(16 * kFrameSamples, 3 * kFrameSamples);
    XSFLIB_CHECK(std::all_of(silent.begin(), silent.end(), [](int16_t sample) { return sample == 0; }));
    CheckCase(frames, expected);
}

// The envelope with the longest codes that the text's range of rms_index allows: 385 bits, where a frame has 368.
// Coded as it is, its last bits and the categorization bits would be past the frame's end.
using Envelope = std::array<int, sppwav::g7221::kRegions>;
constexpr Envelope kLongEnvelope = {-4, 4,  14, 24, 12, 1,  11, 0,  10, 20, 8,  18, 6,  15,
                                    24, 15, 24, 15, 24, 13, 22, 11, 20, 9,  18, 7,  -4, -15};

// An envelope of 284 bits. In a frame of 320 bits it leaves 31 after the categorization bits, one fewer than the
// offset search of Love Plus+ requires to pass an offset.
constexpr Envelope kBoundEnvelope = {12, 23, 24, 24, 24, 24, 24, 24, 24, 24, 19, 7,  18, 9,
                                     20, 11, 22, 13, 24, 15, 24, 15, 24, 15, 24, 15, 24, 15};

// A frame of `frame_bytes` bytes of coefficients whose regions have the levels of `envelope`, 2^(rms_index / 2), then
// a frame of ones. A decoder that reads past a frame's end into the frame after it, as the game's does, reads the ones
// there. This decoder reads zeros.
std::vector<uint8_t> EnvelopeFrames(const Envelope& envelope, std::size_t frame_bytes, const Arithmetic& arithmetic)
{
    constexpr double kSqrt2 = 1.4142135623730951;
    std::array<double, kFrameSamples> coefficients = {};
    for (int r = 0; r < sppwav::g7221::kRegions; ++r)
    {
        const int odd = envelope[static_cast<std::size_t>(r)] & 1;
        const double level = std::ldexp(odd != 0 ? kSqrt2 : 1.0, (envelope[static_cast<std::size_t>(r)] - odd) / 2);
        for (int i = 0; i < sppwav::g7221::kRegionSize; ++i)
        {
            coefficients[static_cast<std::size_t>(r * sppwav::g7221::kRegionSize + i)] = i % 2 == 0 ? level : -level;
        }
    }

    std::vector<uint8_t> frames(2 * frame_bytes, 0xff);
    sppwav::g7221::EncodeFrame(coefficients, arithmetic, std::span<uint8_t>(frames).first(frame_bytes));

    return frames;
}

// The smallest frame that the codec accepts.
constexpr std::size_t kSmallFrameBytes = sppwav::g7221::kMinFrameBytes;

// The frames of EnvelopeFrames for an envelope at a frame size, with the hash of the frames (a record of the encoder's
// output) and of the decode of the first frame: its coefficients and its samples. The frame of ones only follows the
// first frame. At the smallest size, the envelope as the text codes it would pass the frame's end.
struct EnvelopeCase
{
    const Envelope& envelope;
    std::size_t frame_bytes;
    const Arithmetic& arithmetic;
    const char* frames_sha256;
    const char* coefficients_sha256;
    const char* samples_sha256;
};

constexpr EnvelopeCase kEnvelopeCases[] = {
    {kLongEnvelope, kFrameBytes, kNewLovePlusPlus, "25f349613961dc3923d081b9bdd25eb320c97481965efa753bf223759e44c11d",
     "bba9f0397aededa4861ba33659a676b9af164785ff866b3298808053a3b385c9",
     "b345e90183905750168b0ec92ea062995e8a298102b8d023d1aa0c73566cc321"},
    {kLongEnvelope, kSmallFrameBytes, kNewLovePlusPlus,
     "853dbf21c4a337409455ac1438621cd920417ccd79c48a2bb8e2195c833f7a12",
     "518d8d3874c4fc8c7a7063f7e6ec44b00e304aab36edbafb5a233b5473c56f38",
     "8b7cc939cf7805197e4077deba09493277d6eee52b3240d7b2db66605342ad9c"},
    {kLongEnvelope, kDsFrameBytes, kLovePlusPlusDs, "46df3afae139a1e606659493d70b31e4f54af8aa4c8fea67cff8aafa9c1081ed",
     "ec506f377f7a2e56a011b7b25f7230ec357029ccb2f9c05cc7d5be3c7a69ac82",
     "60f0fecd1ae0ccd5042ee888aa8af7c8de9c97d67dbfe5db3065e1ac99a570ea"},
    {kBoundEnvelope, kDsFrameBytes, kLovePlusPlusDs, "38d675e4202b9299748b606ce4ee7acf0802d0e47121139c9f9da36005c05f2b",
     "4c8bdd78ff2c830ed46e1d2701c81ff92326a1ee6a7c214ed12c9fccab471fe4",
     "1b9972188918b00c7ac2197c5369b5993bd1e03cab3c01e3a3819da1d121535b"},
};

// The encoder fits the envelope and the categorization bits into the frame, at the frame size of New Love Plus+, at the
// smallest and at that of Love Plus+: the frames and the decode of the first frame have the recorded hashes. The frame
// of Love Plus+ has at least 32 bits left after them, and no error. The encoder raises kBoundEnvelope too. It has one
// bit more than that.
void TestLongEnvelope()
{
    for (const EnvelopeCase& expected : kEnvelopeCases)
    {
        const std::vector<uint8_t> frames =
            EnvelopeFrames(expected.envelope, expected.frame_bytes, expected.arithmetic);
        XSFLIB_REQUIRE(xsflib::Sha256::Hex(xsflib::Sha256::Of(frames)) == expected.frames_sha256);

        const DecodedFrames decoded = DecodeFrames(std::span<const uint8_t>(frames).first(expected.frame_bytes),
                                                   expected.frame_bytes, expected.arithmetic);

        XSFLIB_CHECK(decoded.errors.empty());
        XSFLIB_CHECK(sppwav::testing::Sha256Hex(decoded.coefficients) == expected.coefficients_sha256);
        XSFLIB_CHECK(sppwav::testing::Sha256Hex(decoded.samples) == expected.samples_sha256);
    }
}

// A signal at the full scale of 16 bits, in the arithmetic of Love Plus+: noise, a square wave whose level falls by
// steps, impulses, and noise of two levels. Its frames reach the highest rms_index, 24, and the lowest block scale.
// Some frames of the last part fit in no categorization: their bits run out, at a codeword or at the sign bits of a
// vector. No frame has an error.
constexpr SignalCase kLoudCase = {kDsFrameBytes, kLovePlusPlusDs,
                                  "6c6d16892fd51065f210fe4db1ee25d5cb82ce4db2520456c2dda1d971ef5d46",
                                  "ccc6d1e792b8217e5fb0f3bd62b018ff1bdd59ecf9efe37e5aa85cf5bede7b78"};

std::vector<uint8_t> LoudFrames()
{
    constexpr int kPart = 20 * kFrameSamples;
    sppwav::testing::XorShift random(0x6c078965);
    std::vector<int16_t> signal(4 * kPart);
    for (int t = 0; t < kPart; ++t)
    {
        const int32_t level = 32767 >> (t / (2 * kFrameSamples));
        signal[static_cast<std::size_t>(t)] = static_cast<int16_t>(random.Noise(32768));
        signal[static_cast<std::size_t>(kPart + t)] = static_cast<int16_t>(t / 37 % 2 == 0 ? level : -level);
        signal[static_cast<std::size_t>(2 * kPart + t)] = static_cast<int16_t>(t % 400 == 0 ? 32767 : 0);
        signal[static_cast<std::size_t>(3 * kPart + t)] = static_cast<int16_t>(random.Noise(1) == 0 ? 32767 : -32767);
    }

    return sppwav::g7221::Encode(signal, kLoudCase.frame_bytes, kLoudCase.arithmetic);
}

// 100 frames of random coefficients in the arithmetic of Love Plus+, each region at a level of its own. The bits of
// most frames run out. In some of them, a categorization before the last requires fewer bits than the last does. The
// encoder selects the last all the same: the game plays bits that run out in any other categorization as an error.
constexpr SignalCase kRunOutCase = {kDsFrameBytes, kLovePlusPlusDs,
                                    "37e9b75454544dc470928f5cd9fc3221c4b75aef1dd739f4e22379ade4ea7fbf",
                                    "f3fdfb2ff7804fc31edcabc17dc34543deb5b023106a955c6f05c117ff3f508c"};

std::vector<uint8_t> RunOutFrames()
{
    constexpr std::size_t kFrames = 100;
    sppwav::testing::XorShift random(0x3c6ef372);
    std::vector<uint8_t> frames(kFrames * kRunOutCase.frame_bytes);
    for (std::size_t frame = 0; frame < kFrames; ++frame)
    {
        std::array<double, kFrameSamples> coefficients;
        for (int r = 0; r < sppwav::g7221::kRegions; ++r)
        {
            const int exponent = static_cast<int>(random.Next() % 14) - 4;
            for (int i = 0; i < sppwav::g7221::kRegionSize; ++i)
            {
                coefficients[static_cast<std::size_t>(r * sppwav::g7221::kRegionSize + i)] =
                    std::ldexp(random.Noise(64), exponent);
            }
        }

        sppwav::g7221::EncodeFrame(
            coefficients, kRunOutCase.arithmetic,
            std::span<uint8_t>(frames).subspan(frame * kRunOutCase.frame_bytes, kRunOutCase.frame_bytes));
    }

    return frames;
}

// At 80 bytes a frame (32,000 bit/s), the voice of the test signal comes back with no lag and at its level.
void TestOtherFrameSize()
{
    constexpr std::size_t kOtherFrameBytes = 80;
    const std::vector<int16_t> signal = sppwav::testing::TestSignal();

    const std::vector<uint8_t> frames = sppwav::g7221::Encode(signal, kOtherFrameBytes, kNewLovePlusPlus);
    const std::vector<int16_t> decoded = sppwav::g7221::Decode(frames, kOtherFrameBytes, kNewLovePlusPlus);

    XSFLIB_REQUIRE(frames.size() == 26 * kOtherFrameBytes);
    XSFLIB_REQUIRE(decoded.size() == 26 * kFrameSamples);
    CheckVoice(signal, decoded);
}

// N blocks of samples, the last one whole or not, make N frames.
void TestLengths()
{
    const std::vector<int16_t> samples(1281, 1000);

    XSFLIB_CHECK(sppwav::g7221::Encode({}, kFrameBytes, kNewLovePlusPlus).empty());
    XSFLIB_CHECK(sppwav::g7221::Encode(std::span(samples).first(1), kFrameBytes, kNewLovePlusPlus).size() ==
                 kFrameBytes);
    XSFLIB_CHECK(sppwav::g7221::Encode(std::span(samples).first(640), kFrameBytes, kNewLovePlusPlus).size() ==
                 kFrameBytes);
    XSFLIB_CHECK(sppwav::g7221::Encode(std::span(samples).first(641), kFrameBytes, kNewLovePlusPlus).size() ==
                 2 * kFrameBytes);
    XSFLIB_CHECK(sppwav::g7221::Encode(samples, kFrameBytes, kNewLovePlusPlus).size() == 3 * kFrameBytes);
}

// A frame of silence decodes to silence.
void TestSilence(std::size_t frame_bytes, const Arithmetic& arithmetic)
{
    const std::array<double, kFrameSamples> silence = {};
    std::vector<uint8_t> frame(frame_bytes);

    sppwav::g7221::EncodeFrame(silence, arithmetic, frame);
    sppwav::g7221::Decoder decoder(frame_bytes, arithmetic);
    const std::array<int16_t, kFrameSamples> samples = decoder.DecodeFrame(frame);

    XSFLIB_CHECK(!decoder.HadFrameError());
    XSFLIB_CHECK(std::all_of(samples.begin(), samples.end(), [](int16_t sample) { return sample == 0; }));
}

// A NaN coefficient counts as 0, and an infinity as the loudest value.
void TestNotANumber(std::size_t frame_bytes, const Arithmetic& arithmetic)
{
    std::array<double, kFrameSamples> coefficients = {};
    coefficients[5] = std::numeric_limits<double>::quiet_NaN();
    coefficients[25] = std::numeric_limits<double>::infinity();
    coefficients[45] = -std::numeric_limits<double>::infinity();
    std::vector<uint8_t> frame(frame_bytes);

    sppwav::g7221::EncodeFrame(coefficients, arithmetic, frame);
    sppwav::g7221::Decoder decoder(frame_bytes, arithmetic);
    decoder.DecodeFrame(frame);

    XSFLIB_CHECK(!decoder.HadFrameError());
    XSFLIB_CHECK(decoder.Coefficients()[5] == 0);
    XSFLIB_CHECK(decoder.Coefficients()[25] > 1000);
    XSFLIB_CHECK(decoder.Coefficients()[45] < -1000);
}

void TestFrameSizes()
{
    const std::array<double, kFrameSamples> silence = {};
    std::array<uint8_t, 45> odd = {};
    std::array<uint8_t, 8> too_small = {};

    XSFLIB_CHECK(xsflib::testing::Throws<std::invalid_argument>(
        [&] { sppwav::g7221::EncodeFrame(silence, kNewLovePlusPlus, odd); }));
    XSFLIB_CHECK(xsflib::testing::Throws<std::invalid_argument>(
        [&] { sppwav::g7221::EncodeFrame(silence, kNewLovePlusPlus, too_small); }));
    XSFLIB_CHECK(
        xsflib::testing::Throws<std::invalid_argument>([] { sppwav::g7221::Encode({}, 8, kNewLovePlusPlus); }));
    XSFLIB_CHECK(sppwav::g7221::Encode(std::vector<int16_t>(640), 10, kNewLovePlusPlus).size() == 10);
    XSFLIB_CHECK(
        xsflib::testing::Throws<std::invalid_argument>([] { sppwav::g7221::Encode({}, 45, kNewLovePlusPlus); }));
    XSFLIB_CHECK(xsflib::testing::Throws<std::invalid_argument>(
        [] { sppwav::g7221::Encode({}, sppwav::g7221::kMaxFrameBytes + 2, kNewLovePlusPlus); }));
}

} // namespace

int main(int argc, char** argv)
{
    if (const std::optional<std::filesystem::path> folder = xsflib::testing::WriteFolder(argc, argv))
    {
        return xsflib::testing::WriteFiles(
            "encoder --write", *folder,
            {{"signal.frames", SignalFrames(kSignalCases[0])},
             {"triangle.frames", TriangleFrames(kTriangleCases[0])},
             {"long_envelope.frames", EnvelopeFrames(kLongEnvelope, kFrameBytes, kNewLovePlusPlus)},
             {"long_envelope_small.frames", EnvelopeFrames(kLongEnvelope, kSmallFrameBytes, kNewLovePlusPlus)},
             {"ds_signal.frames", SignalFrames(kSignalCases[1])},
             {"ds_triangle.frames", TriangleFrames(kTriangleCases[1])},
             {"ds_long_envelope.frames", EnvelopeFrames(kLongEnvelope, kDsFrameBytes, kLovePlusPlusDs)},
             {"ds_bound_envelope.frames", EnvelopeFrames(kBoundEnvelope, kDsFrameBytes, kLovePlusPlusDs)},
             {"ds_loud.frames", LoudFrames()},
             {"ds_run_out.frames", RunOutFrames()}});
    }

    return xsflib::testing::RunTest("encoder",
                                    []
                                    {
                                        TestTransforms(kNewLovePlusPlus, 0, 40.0);
                                        TestTransforms(kLovePlusPlusDs, 2, 38.0);
                                        TestEncodeSignal(kSignalCases[0]);
                                        TestEncodeSignal(kSignalCases[1]);
                                        CheckCase(TriangleFrames(kTriangleCases[0]), kTriangleCases[0]);
                                        CheckCase(TriangleFrames(kTriangleCases[1]), kTriangleCases[1]);
                                        TestLongEnvelope();
                                        CheckCase(LoudFrames(), kLoudCase);
                                        CheckCase(RunOutFrames(), kRunOutCase);
                                        TestOtherFrameSize();
                                        TestLengths();
                                        TestSilence(kFrameBytes, kNewLovePlusPlus);
                                        TestSilence(kDsFrameBytes, kLovePlusPlusDs);
                                        TestNotANumber(kFrameBytes, kNewLovePlusPlus);
                                        TestNotANumber(kDsFrameBytes, kLovePlusPlusDs);
                                        TestFrameSizes();
                                    });
}

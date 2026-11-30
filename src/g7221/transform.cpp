// SPDX-License-Identifier: MIT

#include "sppwav/g7221/transform.h"

#include <algorithm>
#include <cstddef>
#include <utility>

#include "g7221/tables.h"

namespace sppwav::g7221
{

namespace
{

// The stages of sums and differences after the first, and the blocks of 10 that they leave.
constexpr int kSplitStages = 5;
constexpr int kCoreSize = 10;
constexpr int kCoreBlocks = kFrameSamples / kCoreSize;

// `value` shifted right by `shift`, saturated to 16 bits. The game tests whether the shifted value fits and returns
// 0x7fff or -0x8000 when it doesn't. The result is the same.
int16_t ShiftSaturate(int32_t value, int shift)
{
    return static_cast<int16_t>(std::clamp(value >> shift, -32768, 32767));
}

// The first stage (0x75dd68): the sum of each pair is written to the front half and the difference to the back half,
// from the end down. Both are halved, with a rounding bit from kDctRoundingBits for each. Only a pair that contains
// -32768 can saturate, and the decoder's coefficients are from -32767 to 32767.
void FirstStage(std::span<const int16_t, kFrameSamples> in, std::span<int16_t, kFrameSamples> out)
{
    std::size_t word = 0;
    int bit = 31;
    for (int i = 0; i < kFrameSamples / 2; ++i)
    {
        const int32_t a = in[2 * i];
        const int32_t b = in[2 * i + 1];
        const int32_t sum_bit = static_cast<int32_t>((kDctRoundingBits[word] >> bit) & 1);
        const int32_t difference_bit = static_cast<int32_t>((kDctRoundingBits[word] >> (bit - 1)) & 1);
        bit -= 2;
        if (bit < 0)
        {
            bit = 31;
            ++word;
        }

        out[i] = ShiftSaturate(a + b + sum_bit, 1);
        out[kFrameSamples - 1 - i] = ShiftSaturate(a - b + difference_bit, 1);
    }
}

// One of the stages of sums and differences that follow (0x75ddf8). The input is read as one run of pairs. Each set of
// the output gets the sums at its front and the differences at its back, from the end down.
void SplitStage(std::span<const int16_t, kFrameSamples> in, std::span<int16_t, kFrameSamples> out, int stage)
{
    const int sets = 1 << stage;
    const int size = kFrameSamples >> stage;
    int next = 0;
    for (int set = 0; set < sets; ++set)
    {
        const int front = set * size;
        for (int i = 0; i < size / 2; ++i)
        {
            const int32_t a = in[next++];
            const int32_t b = in[next++];
            out[front + i] = ShiftSaturate(a + b, 0);
            out[front + size - 1 - i] = ShiftSaturate(a - b, 0);
        }
    }
}

// The 10-point transform of each block of 10 (0x75deac, 0x2001e44), in Q15 with rounding. The sums wrap at 32 bits as
// the games' sums do.
void CoreStage(std::span<const int16_t, kFrameSamples> in, std::span<int16_t, kFrameSamples> out,
               const Arithmetic& arithmetic)
{
    for (int block = 0; block < kCoreBlocks; ++block)
    {
        const int first = block * kCoreSize;
        for (int k = 0; k < kCoreSize; ++k)
        {
            uint32_t sum = 0;
            for (int j = 0; j < kCoreSize; ++j)
            {
                sum += static_cast<uint32_t>(int32_t{in[first + j]} * (*arithmetic.dct_core)[k][j]);
            }

            out[first + k] = arithmetic.core_rounds_after_shift
                                 ? ShiftSaturate((static_cast<int32_t>(sum) >> 14) + 1, 1)
                                 : ShiftSaturate(static_cast<int32_t>(sum + 0x4000), 15);
        }
    }
}

// One stage of rotations (0x75df44, 0x2001c08), for sets of 640 >> `stage` points. Point i of a set's first half and
// point i of its second half turn by the pair i of the stage's table. The even points and the odd points turn in
// opposite senses. The results are written to point i from the front and point i from the back.
void RotationStage(std::span<const int16_t, kFrameSamples> in, std::span<int16_t, kFrameSamples> out, int stage,
                   const Arithmetic& arithmetic)
{
    const int sets = 1 << stage;
    const int size = kFrameSamples >> stage;
    const int half = size / 2;
    const std::span<const std::array<int16_t, 2>> table = (*arithmetic.cos_msin)[kSplitStages - stage];
    for (int set = 0; set < sets; ++set)
    {
        const int first = set * size;
        for (int i = 0; i < half; ++i)
        {
            const int32_t a = in[first + i];
            const int32_t b = in[first + half + i];
            const int32_t cos = table[i][0];
            const int32_t msin = table[i][1];
            if (i % 2 == 0)
            {
                out[first + i] = ShiftSaturate(cos * a - msin * b + 0x2000, 14);
                out[first + size - 1 - i] = ShiftSaturate(cos * b + msin * a + 0x2000, 14);
            }
            else
            {
                out[first + i] = ShiftSaturate(cos * a + msin * b + 0x2000, 14);
                out[first + size - 1 - i] = ShiftSaturate(msin * a - cos * b + 0x2000, 14);
            }
        }
    }
}

// The angles of the forward transform are whole multiples of pi / kHalfTurn. The angle of the DCT-IV,
// pi / 640 * (m + 0.5) * (n + 0.5), is pi / 2560 * (2m + 1) * (2n + 1). The angle of the window is
// pi / 2560 * (2n + phase).
constexpr int kHalfTurn = 4 * kFrameSamples;
constexpr int kTurn = 2 * kHalfTurn;
constexpr int kRightAngle = kHalfTurn / 2;
constexpr int kEighthTurn = kHalfTurn / 4;
constexpr double kPi = 3.141592653589793;

// sin(x) and cos(x) for x from 0 to pi / 4, by their Taylor series up to x^23 and x^22. Only additions, multiplications
// and divisions: every platform computes the same values.
double SineSeries(double x)
{
    const double x2 = x * x;
    double term = x;
    double sum = x;
    for (int n = 3; n <= 23; n += 2)
    {
        term = -term * x2 / (n * (n - 1));
        sum += term;
    }

    return sum;
}

double CosineSeries(double x)
{
    const double x2 = x * x;
    double term = 1.0;
    double sum = 1.0;
    for (int n = 2; n <= 22; n += 2)
    {
        term = -term * x2 / (n * (n - 1));
        sum += term;
    }

    return sum;
}

// cos(pi * q / kHalfTurn) for q from 0 to kTurn - 1. Within each quadrant, x is the angle from the start of the
// quadrant. The series compute cos(x) and sin(x): directly up to an eighth of a turn, and past it from the angle to the
// next quadrant.
std::array<double, kTurn> MakeCosines()
{
    std::array<double, kTurn> cosines;
    for (int q = 0; q < kTurn; ++q)
    {
        const int quadrant = q / kRightAngle;
        const int step = q % kRightAngle;
        const double x = kPi * step / kHalfTurn;
        const double rest = kPi * (kRightAngle - step) / kHalfTurn;
        const double cos_x = step <= kEighthTurn ? CosineSeries(x) : SineSeries(rest);
        const double sin_x = step <= kEighthTurn ? SineSeries(x) : CosineSeries(rest);
        const std::array<double, 4> values = {cos_x, -sin_x, -cos_x, sin_x};
        cosines[static_cast<std::size_t>(q)] = values[static_cast<std::size_t>(quadrant)];
    }

    return cosines;
}

// The DCT-IV of 640 points in 16-bit integers, as the games compute it: a first stage that halves each pair's sum and
// difference with rounding bits from a table, five more stages of sums and differences, a 10-point transform of each
// block of 10, and six stages of rotations.
std::array<int16_t, kFrameSamples> Dct4(std::span<const int16_t, kFrameSamples> in, const Arithmetic& arithmetic)
{
    std::array<int16_t, kFrameSamples> a;
    std::array<int16_t, kFrameSamples> b;
    FirstStage(in, a);
    for (int stage = 1; stage <= kSplitStages; ++stage)
    {
        SplitStage(a, b, stage);
        std::swap(a, b);
    }

    CoreStage(a, b, arithmetic);
    std::swap(a, b);

    for (int stage = kSplitStages; stage >= 0; --stage)
    {
        RotationStage(a, b, stage, arithmetic);
        std::swap(a, b);
    }

    return a;
}

} // namespace

std::array<int16_t, kFrameSamples> InverseTransform::Run(std::span<const int16_t, kFrameSamples> coefficients,
                                                         int block_scale)
{
    constexpr int kHalf = kFrameSamples / 2;
    std::array<int16_t, kFrameSamples> u = Dct4(coefficients, *arithmetic_);

    // The shift by the block scale (0x2001f2c), rounded down. A shift left wraps at 16 bits.
    for (int16_t& value : u)
    {
        value = static_cast<int16_t>(block_scale >= 0 ? value >> block_scale : value * (1 << -block_scale));
    }

    // The window, the overlap and the add (0x76b6f8, 0x2001f6c), in Q13 with rounding.
    const std::array<int16_t, kFrameSamples>& window = *arithmetic_->window;
    std::array<int16_t, kFrameSamples> samples;
    for (int i = 0; i < kHalf; ++i)
    {
        const int32_t first_half = window[i] * u[kHalf - 1 - i] + window[kFrameSamples - 1 - i] * old_[i];
        const int32_t second_half = window[kHalf + i] * u[i] - window[kHalf - 1 - i] * old_[kHalf - 1 - i];
        samples[i] = ShiftSaturate(first_half + 0x1000, 13);
        samples[kHalf + i] = ShiftSaturate(second_half + 0x1000, 13);
    }

    std::copy(u.begin() + kHalf, u.end(), old_.begin());

    return samples;
}

std::array<double, kFrameSamples> ForwardTransform(std::span<const int16_t, 2 * kFrameSamples> samples,
                                                   const Arithmetic& arithmetic)
{
    constexpr int kHalf = kFrameSamples / 2;
    static const std::array<double, kTurn> kCosines = MakeCosines();

    // The window, the same from both ends, computed as the cosine of the angle less a right angle. Then the overlap of
    // C.2: the first half of the result folds the first 640 samples, the second half the last 640.
    const auto windowed = [&samples, &arithmetic](int n)
    {
        const int place = std::min(n, 2 * kFrameSamples - 1 - n);
        const int angle = 2 * place + arithmetic.forward_window_phase;
        const std::size_t q = static_cast<std::size_t>((angle + kTurn - kRightAngle) % kTurn);
        return kCosines[q] * samples[static_cast<std::size_t>(n)];
    };

    std::array<double, kFrameSamples> folded;
    for (int n = 0; n < kHalf; ++n)
    {
        folded[static_cast<std::size_t>(n)] = windowed(kHalf - 1 - n) + windowed(kHalf + n);
        folded[static_cast<std::size_t>(kHalf + n)] = windowed(kFrameSamples + n) - windowed(2 * kFrameSamples - 1 - n);
    }

    // The DCT-IV: coefficient m is the sum of folded[n] * cos(pi / 640 * (m + 0.5) * (n + 0.5)), scaled so that the
    // game's inverse transform returns the samples.
    std::array<double, kFrameSamples> coefficients;
    for (int m = 0; m < kFrameSamples; ++m)
    {
        const int step = 2 * (2 * m + 1);
        int q = 2 * m + 1;
        double sum = 0.0;
        for (int n = 0; n < kFrameSamples; ++n)
        {
            sum += folded[static_cast<std::size_t>(n)] * kCosines[static_cast<std::size_t>(q)];
            q += step;
            if (q >= kTurn)
            {
                q -= kTurn;
            }
        }

        coefficients[static_cast<std::size_t>(m)] = sum * arithmetic.forward_scale;
    }

    return coefficients;
}

} // namespace sppwav::g7221

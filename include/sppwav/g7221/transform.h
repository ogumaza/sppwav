// SPDX-License-Identifier: MIT

// The transforms of ITU-T G.722.1 Annex C. The inverse transform (clause 4.7 and C.2) is a DCT-IV of 640 points, then
// the window, the overlap and the add. Its integer arithmetic is that of the game's code. In New Love Plus+
// (CTR-P-BLPJ), the DCT-IV is at 0x75dd2c and the window at 0x76b67c, in code.bin loaded at 0x100000. In Love Plus+ for
// the Nintendo DS (NTR-BOXJ), they are at 0x2000f7c and 0x2001f6c in the ARM9 binary. The encoder uses the forward
// transform (clause 3.1).

#pragma once

#include <array>
#include <cstdint>
#include <span>

#include "sppwav/g7221/mode.h"

namespace sppwav::g7221
{

// The MLT of clause 3.1 in the 14 kHz mode of C.2: the window, the overlap and the DCT-IV of 1280 samples, the older
// 640 first. The coefficients are in the scale of the decoder of `arithmetic`, for a block scale of 0: after the
// coefficients of blocks k - 1 and k, InverseTransform turns the coefficients of blocks k and k + 1 back into block k.
// The transform is in double precision, with cosines computed from basic operations only. Every platform then computes
// the same coefficients.
std::array<double, kFrameSamples> ForwardTransform(std::span<const int16_t, 2 * kFrameSamples> samples,
                                                   const Arithmetic& arithmetic);

// The inverse transform of each frame in turn. A new transform starts with an overlap of zeros.
class InverseTransform
{
public:
    // `arithmetic` has to outlive the transform.
    explicit InverseTransform(const Arithmetic& arithmetic) : arithmetic_(&arithmetic)
    {
    }

    // The 640 samples of the frame of `coefficients`, whose DCT-IV is shifted right by `block_scale`, or left when the
    // scale is negative. The second half of the frame's DCT-IV becomes the overlap of the next frame.
    std::array<int16_t, kFrameSamples> Run(std::span<const int16_t, kFrameSamples> coefficients, int block_scale);

private:
    const Arithmetic* arithmetic_;
    std::array<int16_t, kFrameSamples / 2> old_ = {};
};

} // namespace sppwav::g7221

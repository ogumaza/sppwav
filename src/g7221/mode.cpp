// SPDX-License-Identifier: MIT

#include "sppwav/g7221/mode.h"

#include "g7221/tables.h"

namespace sppwav::g7221
{

// The scale of the forward transform is the inverse of the product of three: half a frame, the game's integer DCT-IV
// against the DCT-IV of the text, and the windows of the two transforms.

// 0.97639 is a least-squares fit of the game's DCT-IV to the transform: 0.97637 to 0.97642 for each of the 640
// coefficients. kWindow is the sine window times 18317, in Q13.
constinit const Arithmetic kNewLovePlusPlus = {
    .dct_core = &kDctCore,
    .cos_msin = &kCosMsin,
    .window = &kWindow,
    .forward_scale = 1.0 / (kFrameSamples / 2 * 0.97639 * (18317.0 / 8192.0)),
    .forward_window_phase = 1,
    .core_rounds_after_shift = false, // 0x75dedc
    .has_block_scale = false,
    .coefficient_rounding = 0x800, // 0x75e378
    .noise_rounding = 0x4000,      // 0x75e50c
    .offset_search_is_unsigned = false,
    .skips_full_categories = true, // 0x75e6d8
    .checks_frames = false,
};

// Addresses in the ARM9 binary. 2.00844 is a least-squares fit of the game's inverse transform to the forward
// transform, windows included. The fit of the DCT-IV alone gives 0.91071 for each of the 640 coefficients. kDsWindow is
// the sine window times 18095, in Q13. The squares of the sine at n and at 639 - n sum to 0.9984 on average.
constinit const Arithmetic kLovePlusPlusDs = {
    .dct_core = &kDsDctCore,
    .cos_msin = &kDsCosMsin,
    .window = &kDsWindow,
    .forward_scale = 1.0 / (kFrameSamples / 2 * 2.00844),
    .forward_window_phase = 0,
    .core_rounds_after_shift = true,   // 0x2001ed8
    .has_block_scale = true,           // 0x2001354
    .coefficient_rounding = 0,         // 0x20015b8
    .noise_rounding = 0,               // 0x2001684
    .offset_search_is_unsigned = true, // 0x20020b4
    .skips_full_categories = false,    // 0x20013f8
    .checks_frames = true,             // 0x20017e0
};

} // namespace sppwav::g7221

// SPDX-License-Identifier: MIT

// The lip-sync file of a voice pack. New Love Plus+ (CTR-P-BLPJ) has `/SystemData/Lipsync/lipsync_jpn.lip` for the
// clips of `Siren14Voice.spp`. The layout is as the game's loader reads it (0x6f42f0), in code.bin loaded at 0x100000:
//
// - A header of 16 bytes: "LIPSYNC" and a zero byte, the file's size and the clip count, as 32-bit big-endian words.
// - For each clip, at 16 + 8 * clip: the offset of the clip's mouth shapes in the file and the clip's length, as 32-bit
//   big-endian words.
// - The mouth shapes: up to 256 bytes for each clip, from its offset to the next clip's.
//
// The game turns the length into the clip's time: length * 240 * 16 / 23 / 128 milliseconds (0x6f43d4 to 0x6f43e4).
// With frames of 46 bytes and 20 ms, a length of the clip's bytes / 3 gives the time of the clip, or 1 ms less when the
// count of frames isn't a multiple of 3.

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace sppwav::spp
{

// Checks the header of the lip-sync file `lip` and that its entries are within it. Returns the clip count. Throws
// xsflib::FormatError when the file isn't a lip-sync file.
std::size_t LipSyncClipCount(std::span<const uint8_t> lip);

// The length of clip `clip` in the lip-sync file `lip`. The caller has checked the file with LipSyncClipCount, and
// `clip` is below its count.
uint32_t LipSyncLength(std::span<const uint8_t> lip, std::size_t clip);

// Sets the length of clip `clip` in the lip-sync file `lip` to `length`, as LipSyncLength reads it.
void SetLipSyncLength(std::span<uint8_t> lip, std::size_t clip, uint32_t length);

// The length of a clip of `clip_bytes` bytes in frames of 46 bytes, by the game's rule of time: the bytes / 3, rounded
// down.
uint32_t LipSyncLengthOf(uint32_t clip_bytes);

} // namespace sppwav::spp

// SPDX-License-Identifier: MIT

#include "sppwav/spp/lip_sync.h"

#include <string>

#include "xsflib/binary.h"
#include "xsflib/bytes.h"

namespace sppwav::spp
{

namespace
{

constexpr std::size_t kHeaderBytes = 16;
constexpr std::size_t kEntryBytes = 8;

} // namespace

std::size_t LipSyncClipCount(std::span<const uint8_t> lip)
{
    const xsflib::Reader reader(lip, true);
    if (reader.Size() < kHeaderBytes || !reader.Magic(0, "LIPSYNC") || reader.U8(7) != 0)
    {
        throw xsflib::FormatError("not a lip-sync file: it doesn't start with LIPSYNC");
    }

    if (reader.U32(8) != reader.Size())
    {
        throw xsflib::FormatError("the lip-sync file has " + std::to_string(reader.Size()) + " bytes, not the " +
                                  std::to_string(reader.U32(8)) + " of its header");
    }

    const std::size_t count = reader.U32(12);
    if (count > (reader.Size() - kHeaderBytes) / kEntryBytes)
    {
        throw xsflib::FormatError("the lip-sync file is too short for its " + std::to_string(count) + " clips");
    }

    return count;
}

uint32_t LipSyncLength(std::span<const uint8_t> lip, std::size_t clip)
{
    return xsflib::LoadBe32(lip.data() + kHeaderBytes + kEntryBytes * clip + 4);
}

void SetLipSyncLength(std::span<uint8_t> lip, std::size_t clip, uint32_t length)
{
    xsflib::StoreBe32(lip.data() + kHeaderBytes + kEntryBytes * clip + 4, length);
}

uint32_t LipSyncLengthOf(uint32_t clip_bytes)
{
    return clip_bytes / 3;
}

} // namespace sppwav::spp

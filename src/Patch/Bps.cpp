/*
    Copyright 2016-2026 melonDS team

    This file is part of melonDS.

    melonDS is free software: you can redistribute it and/or modify it under
    the terms of the GNU General Public License as published by the Free
    Software Foundation, either version 3 of the License, or (at your option)
    any later version.

    melonDS is distributed in the hope that it will be useful, but WITHOUT ANY
    WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
    FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with melonDS. If not, see http://www.gnu.org/licenses/.
*/

// BPS patch format, as used by byuu's beat/Flips and by RetroArch's
// soft-patching code. Layout:
//
//   "BPS1"
//   source size, target size, metadata size (variable-length integers)
//   metadata (skipped)
//   action stream
//   source CRC32, target CRC32, patch CRC32 (little-endian)
//
// Each action is a variable-length integer holding the length in the upper
// bits and the mode in the lower two bits, followed by a seek delta for the
// copy modes.

#include <string.h>

#include "PatchEngine.h"
#include "../CRC32.h"

namespace melonDS::Patch
{

namespace
{

enum BpsMode
{
    BpsSourceRead = 0,
    BpsTargetRead = 1,
    BpsSourceCopy = 2,
    BpsTargetCopy = 3,
};

constexpr u32 kTrailerLength = 12;

/// @returns true if [offset, offset + length) lies inside [0, limit).
bool InRange(u64 offset, u64 length, u64 limit)
{
    return offset <= limit && length <= (limit - offset);
}

}

Result ApplyBps(const u8* source, u32 sourceLength, const u8* patch, u32 patchLength)
{
    Result result;

    if (patchLength < 19 || memcmp(patch, "BPS1", 4) != 0)
    {
        result.Error = "not a BPS patch";
        return result;
    }

    // The last four bytes hold the patch's own CRC32.
    if (CRC32(patch, (int)(patchLength - 4), 0) != Detail::Read32LE(&patch[patchLength - 4]))
    {
        result.Error = "patch checksum mismatch (corrupt patch file)";
        return result;
    }

    const u32 actionEnd = patchLength - kTrailerLength;

    u32 cursor = 4;
    u64 sourceSize = 0;
    u64 targetSize = 0;
    u64 metadataSize = 0;

    if (!Detail::DecodeVLV(patch, actionEnd, cursor, sourceSize) ||
        !Detail::DecodeVLV(patch, actionEnd, cursor, targetSize) ||
        !Detail::DecodeVLV(patch, actionEnd, cursor, metadataSize))
    {
        result.Error = "malformed BPS header";
        return result;
    }

    if (metadataSize > (u64)(actionEnd - cursor))
    {
        result.Error = "BPS metadata runs past the end of the patch";
        return result;
    }

    cursor += (u32)metadataSize;

    if (sourceSize > sourceLength)
    {
        result.Error = "patch expects a larger source ROM (wrong version, or trimmed dump)";
        return result;
    }

    if (targetSize > MaxOutputLength)
    {
        result.Error = "patched data would be larger than 512 MiB";
        return result;
    }

    if (targetSize == 0)
    {
        result.Error = "patch would produce empty output";
        return result;
    }

    // BPS carries a checksum of the source, so a patch meant for a different
    // (or trimmed) ROM is rejected before any of it is applied.
    const u32 expectedSourceCrc = Detail::Read32LE(&patch[actionEnd]);
    const u32 expectedTargetCrc = Detail::Read32LE(&patch[actionEnd + 4]);

    if (CRC32(source, (int)sourceLength, 0) != expectedSourceCrc)
    {
        result.Error = "source ROM checksum mismatch (wrong ROM version, or trimmed dump)";
        return result;
    }

    const u32 targetLength = (u32)targetSize;
    auto output = std::make_unique<u8[]>((size_t)targetLength);

    u64 outputOffset = 0;
    u64 sourceOffset = 0;
    u64 targetOffset = 0;

    while (cursor < actionEnd)
    {
        u64 decoded = 0;
        if (!Detail::DecodeVLV(patch, actionEnd, cursor, decoded))
        {
            result.Error = "malformed BPS action";
            return result;
        }

        const u32 mode = (u32)(decoded & 3);
        const u64 length = (decoded >> 2) + 1;

        if (!InRange(outputOffset, length, targetLength))
        {
            result.Error = "BPS action writes past the declared target size";
            return result;
        }

        switch (mode)
        {
        case BpsSourceRead:
            if (!InRange(outputOffset, length, sourceLength))
            {
                result.Error = "BPS source read is out of range";
                return result;
            }

            memcpy(&output[outputOffset], &source[outputOffset], (size_t)length);
            outputOffset += length;
            break;

        case BpsTargetRead:
            if (!InRange(cursor, length, actionEnd))
            {
                result.Error = "BPS literal data runs past the action stream";
                return result;
            }

            memcpy(&output[outputOffset], &patch[cursor], (size_t)length);
            outputOffset += length;
            cursor += (u32)length;
            break;

        case BpsSourceCopy:
        case BpsTargetCopy:
        {
            u64 seek = 0;
            if (!Detail::DecodeVLV(patch, actionEnd, cursor, seek))
            {
                result.Error = "malformed BPS copy action";
                return result;
            }

            const bool negative = (seek & 1) != 0;
            const u64 distance = seek >> 1;

            if (mode == BpsSourceCopy)
            {
                if (negative)
                {
                    if (distance > sourceOffset)
                    {
                        result.Error = "BPS source copy seeks before the start of the source";
                        return result;
                    }

                    sourceOffset -= distance;
                }
                else
                {
                    if (!InRange(sourceOffset, distance, sourceLength))
                    {
                        result.Error = "BPS source copy seeks past the end of the source";
                        return result;
                    }

                    sourceOffset += distance;
                }

                if (!InRange(sourceOffset, length, sourceLength))
                {
                    result.Error = "BPS source copy is out of range";
                    return result;
                }

                memcpy(&output[outputOffset], &source[sourceOffset], (size_t)length);
                outputOffset += length;
                sourceOffset += length;
            }
            else
            {
                if (negative)
                {
                    if (distance > targetOffset)
                    {
                        result.Error = "BPS target copy seeks before the start of the output";
                        return result;
                    }

                    targetOffset -= distance;
                }
                else
                {
                    if (!InRange(targetOffset, distance, targetLength))
                    {
                        result.Error = "BPS target copy seeks past the end of the output";
                        return result;
                    }

                    targetOffset += distance;
                }

                if (!InRange(targetOffset, length, targetLength))
                {
                    result.Error = "BPS target copy is out of range";
                    return result;
                }

                // Target copies may overlap their own output (LZ-style
                // runs), so only non-overlapping spans can use memcpy.
                if (outputOffset >= targetOffset && (outputOffset - targetOffset) >= length)
                {
                    memcpy(&output[outputOffset], &output[targetOffset], (size_t)length);
                }
                else
                {
                    for (u64 i = 0; i < length; i++)
                        output[outputOffset + i] = output[targetOffset + i];
                }

                outputOffset += length;
                targetOffset += length;
            }

            break;
        }

        default:
            result.Error = "BPS action has an invalid mode";
            return result;
        }
    }

    if (CRC32(output.get(), (int)targetLength, 0) != expectedTargetCrc)
    {
        result.Error = "patched data did not match the patch's target checksum";
        return result;
    }

    result.Data = std::move(output);
    result.Length = targetLength;

    return result;
}

}

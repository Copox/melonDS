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

// UPS patch format, as used by byuu's beat/Flips. Layout:
//
//   "UPS1"
//   source size, target size (variable-length integers)
//   runs of: skip count (variable-length integer)
//            XOR bytes, terminated by a zero byte
//   source CRC32, target CRC32, patch CRC32 (little-endian)
//
// Bytes are copied from the source while skipping, then XORed with the run.

#include <string.h>

#include "PatchEngine.h"
#include "../CRC32.h"

namespace melonDS::Patch
{

namespace
{

constexpr u32 kTrailerLength = 12;

}

Result ApplyUps(const u8* source, u32 sourceLength, const u8* patch, u32 patchLength)
{
    Result result;

    if (patchLength < 18 || memcmp(patch, "UPS1", 4) != 0)
    {
        result.Error = "not a UPS patch";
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
    u64 declaredSourceSize = 0;
    u64 declaredTargetSize = 0;

    if (!Detail::DecodeVLV(patch, actionEnd, cursor, declaredSourceSize) ||
        !Detail::DecodeVLV(patch, actionEnd, cursor, declaredTargetSize))
    {
        result.Error = "malformed UPS header";
        return result;
    }

    // UPS patches are usable in both directions; a source size that matches
    // either of the declared sizes tells us which way to run.
    if ((u64)sourceLength != declaredSourceSize && (u64)sourceLength != declaredTargetSize)
    {
        result.Error = "source size does not match the patch (wrong version, or trimmed dump)";
        return result;
    }

    const u64 targetLength = ((u64)sourceLength == declaredSourceSize)
                           ? declaredTargetSize : declaredSourceSize;

    if (targetLength > MaxOutputLength)
    {
        result.Error = "patched data would be larger than 512 MiB";
        return result;
    }

    if (targetLength == 0)
    {
        result.Error = "patch would produce empty output";
        return result;
    }

    u64 allocLength = (sourceLength > targetLength) ? (u64)sourceLength : targetLength;

    auto output = std::make_unique<u8[]>((size_t)allocLength);
    memcpy(output.get(), source, sourceLength);

    u64 sourceOffset = 0;
    u64 targetOffset = 0;

    while (cursor < actionEnd)
    {
        u64 skip = 0;
        if (!Detail::DecodeVLV(patch, actionEnd, cursor, skip))
        {
            result.Error = "malformed UPS skip run";
            return result;
        }

        if (skip > allocLength - targetOffset)
        {
            result.Error = "UPS skip run writes past the end of the output";
            return result;
        }

        u64 copyLength = skip;
        if (copyLength > (u64)sourceLength - sourceOffset)
        {
            // Bytes past the end of the source are treated as zeroes,
            // the same way RetroArch's UPS implementation does.
            copyLength = (u64)sourceLength - sourceOffset;
            memset(&output[targetOffset + copyLength], 0, (size_t)(skip - copyLength));
        }

        memcpy(&output[targetOffset], &source[sourceOffset], (size_t)copyLength);
        sourceOffset += copyLength;
        targetOffset += skip;

        for (;;)
        {
            if (cursor >= actionEnd)
            {
                result.Error = "UPS XOR run is not terminated";
                return result;
            }

            u8 xorByte = patch[cursor++];

            u8 sourceByte = (sourceOffset < sourceLength) ? source[sourceOffset] : 0;
            if (sourceOffset < sourceLength)
                sourceOffset++;

            if (targetOffset >= allocLength)
            {
                result.Error = "UPS XOR run writes past the end of the output";
                return result;
            }

            output[targetOffset++] = xorByte ^ sourceByte;

            if (xorByte == 0)
                break;
        }
    }

    // Drain whatever is left of the source, then pad the target.
    if (sourceOffset < sourceLength)
    {
        u64 remaining = (u64)sourceLength - sourceOffset;
        if (remaining > allocLength - targetOffset)
            remaining = allocLength - targetOffset;

        memcpy(&output[targetOffset], &source[sourceOffset], (size_t)remaining);
        sourceOffset += remaining;
        targetOffset += remaining;
    }

    if (targetOffset < targetLength)
    {
        memset(&output[targetOffset], 0, (size_t)(targetLength - targetOffset));
    }

    const u32 declaredSourceCrc = Detail::Read32LE(&patch[actionEnd]);
    const u32 declaredTargetCrc = Detail::Read32LE(&patch[actionEnd + 4]);

    const u32 sourceCrc = CRC32(source, (int)sourceLength, 0);
    const u32 targetCrc = CRC32(output.get(), (int)targetLength, 0);

    if (sourceCrc == declaredSourceCrc && (u64)sourceLength == declaredSourceSize)
    {
        if (targetCrc != declaredTargetCrc || targetLength != declaredTargetSize)
        {
            result.Error = "patched data did not match the patch's target checksum";
            return result;
        }
    }
    else if (sourceCrc == declaredTargetCrc && (u64)sourceLength == declaredTargetSize)
    {
        if (targetCrc != declaredSourceCrc || targetLength != declaredSourceSize)
        {
            result.Error = "patched data did not match the patch's target checksum";
            return result;
        }
    }
    else
    {
        result.Error = "source ROM checksum mismatch (wrong ROM version, or trimmed dump)";
        return result;
    }

    result.Data = std::move(output);
    result.Length = (u32)targetLength;

    return result;
}

}

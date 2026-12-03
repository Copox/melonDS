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

// IPS and IPS32 patch formats. Both are a sequence of records:
//
//   24-bit (IPS) or 32-bit (IPS32) offset, 16-bit length, then either
//   that many literal bytes, or - when the length is zero - a 16-bit run
//   count and one byte to repeat.
//
// The stream ends with the "EOF" marker. An "EOF" followed by exactly three
// more bytes also truncates the output to that 24-bit size.

#include <string.h>

#include "PatchEngine.h"

namespace melonDS::Patch
{

namespace
{

// "EOF", as read through a 24/32-bit offset field. The format reserves it,
// so no well-formed record can start here.
constexpr u32 kIpsEof = 0x454F46;

struct IpsRecord
{
    u64 Offset = 0;
    u32 Length = 0;
    const u8* Data = nullptr;
    u8 Value = 0;
    bool IsRle = false;
};

enum class IpsStep
{
    More,
    Finished,
    Failed,
};

/// Decodes the next IPS record.
/// @param wide true for IPS32 (32-bit offsets), false for IPS (24-bit offsets).
IpsStep IpsNextRecord(const u8* patch, u32 patchLength, bool wide, u32& cursor,
                      IpsRecord& record, bool& truncated, u32& truncatedLength,
                      std::string& error)
{
    const u32 addrSize = wide ? 4 : 3;

    if (cursor > patchLength || (patchLength - cursor) < addrSize)
    {
        error = "truncated record header";
        return IpsStep::Failed;
    }

    u32 address = wide ? Detail::Read32BE(&patch[cursor]) : Detail::Read24BE(&patch[cursor]);
    cursor += addrSize;

    if (address == kIpsEof)
    {
        if (cursor == patchLength)
            return IpsStep::Finished;

        // Truncation extension: "EOF" followed by a 3-byte target size.
        if ((patchLength - cursor) == 3)
        {
            truncated = true;
            truncatedLength = Detail::Read24BE(&patch[cursor]);
            cursor = patchLength;
            return IpsStep::Finished;
        }

        error = "unexpected data after the EOF marker";
        return IpsStep::Failed;
    }

    if ((patchLength - cursor) < 2)
    {
        error = "truncated record";
        return IpsStep::Failed;
    }

    u32 length = Detail::Read16BE(&patch[cursor]);
    cursor += 2;

    if (length != 0)
    {
        if ((patchLength - cursor) < length)
        {
            error = "record data runs past the end of the patch";
            return IpsStep::Failed;
        }

        record.Offset = address;
        record.Length = length;
        record.Data = &patch[cursor];
        record.Value = 0;
        record.IsRle = false;

        cursor += length;
        return IpsStep::More;
    }

    if ((patchLength - cursor) < 3)
    {
        error = "truncated RLE record";
        return IpsStep::Failed;
    }

    u32 count = Detail::Read16BE(&patch[cursor]);
    cursor += 2;

    u8 value = patch[cursor];
    cursor++;

    if (count == 0)
    {
        error = "RLE record has zero length";
        return IpsStep::Failed;
    }

    record.Offset = address;
    record.Length = count;
    record.Data = nullptr;
    record.Value = value;
    record.IsRle = true;

    return IpsStep::More;
}

}

Result ApplyIps(const u8* source, u32 sourceLength, const u8* patch, u32 patchLength)
{
    Result result;

    bool wide;
    if (patchLength >= 5 && memcmp(patch, "PATCH", 5) == 0)
        wide = false;
    else if (patchLength >= 5 && memcmp(patch, "IPS32", 5) == 0)
        wide = true;
    else
    {
        result.Error = "not an IPS or IPS32 patch";
        return result;
    }

    // First pass: work out how long the patched data will be.

    u64 maxEnd = sourceLength;
    bool truncated = false;
    u32 truncatedLength = 0;
    {
        u32 cursor = 5;
        IpsRecord record;

        for (;;)
        {
            bool truncatedHere = false;
            u32 truncatedLengthHere = 0;
            std::string error;

            IpsStep step = IpsNextRecord(patch, patchLength, wide, cursor, record,
                                         truncatedHere, truncatedLengthHere, error);
            if (step == IpsStep::Failed)
            {
                result.Error = error;
                return result;
            }

            if (step == IpsStep::Finished)
            {
                truncated = truncatedHere;
                truncatedLength = truncatedLengthHere;
                break;
            }

            u64 end = record.Offset + record.Length;
            if (end > maxEnd)
                maxEnd = end;
        }
    }

    u64 targetLength = truncated ? (u64)truncatedLength : maxEnd;
    u64 allocLength = (maxEnd > targetLength) ? maxEnd : targetLength;

    if (allocLength > MaxOutputLength)
    {
        result.Error = "patched data would be larger than 512 MiB";
        return result;
    }

    if (targetLength == 0)
    {
        result.Error = "patch would produce empty output";
        return result;
    }

    // Second pass: apply the records.

    auto output = std::make_unique<u8[]>((size_t)allocLength);
    memcpy(output.get(), source, sourceLength);

    {
        u32 cursor = 5;
        IpsRecord record;

        for (;;)
        {
            bool truncatedHere = false;
            u32 truncatedLengthHere = 0;
            std::string error;

            IpsStep step = IpsNextRecord(patch, patchLength, wide, cursor, record,
                                         truncatedHere, truncatedLengthHere, error);
            if (step == IpsStep::Failed)
            {
                // Unreachable: the first pass parsed the same bytes.
                result.Error = error;
                return result;
            }

            if (step == IpsStep::Finished)
                break;

            if (record.IsRle)
                memset(&output[record.Offset], record.Value, record.Length);
            else
                memcpy(&output[record.Offset], record.Data, record.Length);
        }
    }

    result.Data = std::move(output);
    result.Length = (u32)targetLength;

    return result;
}

}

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

#include <string.h>

#include "PatchEngine.h"

namespace melonDS::Patch
{

namespace Detail
{

u16 Read16BE(const u8* data) noexcept
{
    return (u16)(((u16)data[0] << 8) | (u16)data[1]);
}

u32 Read24BE(const u8* data) noexcept
{
    return ((u32)data[0] << 16) | ((u32)data[1] << 8) | (u32)data[2];
}

u32 Read32BE(const u8* data) noexcept
{
    return ((u32)data[0] << 24) | ((u32)data[1] << 16) |
           ((u32)data[2] << 8)  | (u32)data[3];
}

u32 Read32LE(const u8* data) noexcept
{
    return ((u32)data[3] << 24) | ((u32)data[2] << 16) |
           ((u32)data[1] << 8)  | (u32)data[0];
}

bool DecodeVLV(const u8* data, u32 dataLength, u32& cursor, u64& out) noexcept
{
    constexpr u64 maxValue = ~(u64)0;

    u64 value = 0;
    u64 shift = 1;

    for (;;)
    {
        if (cursor >= dataLength)
            return false;

        u8 x = data[cursor++];
        u64 lo = (u64)(x & 0x7F);

        if (lo != 0 && shift > (maxValue - value) / lo)
            return false;

        value += lo * shift;

        if (x & 0x80)
        {
            out = value;
            return true;
        }

        if (shift > (maxValue >> 7))
            return false;

        shift <<= 7;

        if (value > maxValue - shift)
            return false;

        value += shift;
    }
}

}

const char* FormatName(Format fmt) noexcept
{
    switch (fmt)
    {
    case Format::Ips:   return "IPS";
    case Format::Ips32: return "IPS32";
    case Format::Bps:   return "BPS";
    case Format::Ups:   return "UPS";
    default:            return "unknown";
    }
}

Format Detect(const u8* patch, u32 length) noexcept
{
    if (patch == nullptr)
        return Format::None;

    if (length >= 5 && memcmp(patch, "PATCH", 5) == 0)
        return Format::Ips;

    if (length >= 5 && memcmp(patch, "IPS32", 5) == 0)
        return Format::Ips32;

    if (length >= 4 && memcmp(patch, "BPS1", 4) == 0)
        return Format::Bps;

    if (length >= 4 && memcmp(patch, "UPS1", 4) == 0)
        return Format::Ups;

    return Format::None;
}

Result Apply(Format fmt, const u8* source, u32 sourceLength, const u8* patch, u32 patchLength)
{
    Result result;

    if (patch == nullptr || patchLength == 0)
    {
        result.Error = "patch data is empty";
        return result;
    }

    if (source == nullptr || sourceLength == 0)
    {
        result.Error = "source data is empty";
        return result;
    }

    switch (fmt)
    {
    case Format::Ips:
    case Format::Ips32:
        return ApplyIps(source, sourceLength, patch, patchLength);

    case Format::Bps:
        return ApplyBps(source, sourceLength, patch, patchLength);

    case Format::Ups:
        return ApplyUps(source, sourceLength, patch, patchLength);

    default:
        break;
    }

    result.Error = "unsupported patch format";
    return result;
}

}

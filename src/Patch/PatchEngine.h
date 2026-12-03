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

#ifndef PATCHENGINE_H
#define PATCHENGINE_H

#include <memory>
#include <string>

#include "../types.h"

#include "PatchFormat.h"

namespace melonDS::Patch
{

/// Outcome of applying a patch.
struct Result
{
    /// Patched data. Null when the patch failed.
    std::unique_ptr<u8[]> Data {};

    /// Length of \c Data in bytes.
    u32 Length = 0;

    /// Description of the failure. Empty on success.
    std::string Error;

    [[nodiscard]] bool IsOk() const noexcept { return Error.empty() && Data != nullptr; }
};

/// Applies \p patch to \p source and returns the patched data.
/// On failure, \c Result::Error describes the problem and \c Result::Data is null;
/// \p source is never modified.
Result Apply(Format fmt, const u8* source, u32 sourceLength, const u8* patch, u32 patchLength);

/// Format-specific entry points. Prefer Apply().
Result ApplyIps(const u8* source, u32 sourceLength, const u8* patch, u32 patchLength);
Result ApplyBps(const u8* source, u32 sourceLength, const u8* patch, u32 patchLength);
Result ApplyUps(const u8* source, u32 sourceLength, const u8* patch, u32 patchLength);

namespace Detail
{

u16 Read16BE(const u8* data) noexcept;
u32 Read24BE(const u8* data) noexcept;
u32 Read32BE(const u8* data) noexcept;
u32 Read32LE(const u8* data) noexcept;

/// Decodes a byuu-style variable-length integer, as used by BPS and UPS.
/// @param data Buffer to read from.
/// @param dataLength Number of readable bytes in \p data.
/// @param cursor Read position. Advanced past the decoded integer.
/// @param out Decoded value.
/// @returns \c false if the integer is truncated or would overflow.
bool DecodeVLV(const u8* data, u32 dataLength, u32& cursor, u64& out) noexcept;

}

}

#endif // PATCHENGINE_H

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

#ifndef PATCHFORMAT_H
#define PATCHFORMAT_H

#include "../types.h"

namespace melonDS::Patch
{

/// Patch file formats understood by the soft-patch engine.
enum class Format
{
    None,
    Ips,
    Ips32,
    Bps,
    Ups,
};

/// Guesses a patch's format from its magic bytes.
/// @param patch Patch file contents.
/// @param length Length of the patch data in bytes.
Format Detect(const u8* patch, u32 length) noexcept;

/// @returns A short name for the given format, for logging.
const char* FormatName(Format fmt) noexcept;

/// Largest output this engine will produce.
/// Kept in line with NDSCart::ParseROM's own limit.
inline constexpr u32 MaxOutputLength = 512 * 1024 * 1024;

/// Largest patch file this engine will read.
/// Whole-ROM patches (a BPS/UPS generated from a full target image) can be a
/// large fraction of the ROM itself, so this is sized well above any single
/// IPS/UPS/BPS file produced for a small hack, but still below the output limit
/// so a patch can never be bigger than the ROM it patches.
inline constexpr u32 MaxPatchLength = 256 * 1024 * 1024;

}

#endif // PATCHFORMAT_H

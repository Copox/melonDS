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

#ifndef ROMPATCHLIST_H
#define ROMPATCHLIST_H

#include <string>
#include <vector>

#include "types.h"
#include "Patch/PatchFormat.h"

namespace melonDS
{

/// One patch entry of a .mpl list.
struct RomPatchEntry
{
    bool Enabled = false;

    /// Path as written in the file: relative to the list, or absolute.
    std::string Path;

    /// Free-form note shown by the patch dialog.
    std::string Description;

    /// CRC32 values recorded when the entry was added. Informational only;
    /// BPS/UPS patches validate their own checksums.
    u32 InCrc = 0;
    u32 OutCrc = 0;
    bool HasInCrc = false;
    bool HasOutCrc = false;

    /// Size and CRC32 of the patch file itself, recorded when the entry was
    /// validated. Only used to notice that the file changed underneath us.
    u32 PatchSize = 0;
    u32 PatchCrc32 = 0;
    bool HasFileInfo = false;
};

/// A patch that was actually applied while loading a ROM.
struct AppliedRomPatch
{
    std::string Path;
    Patch::Format Format = Patch::Format::None;
    u32 SrcLength = 0;
    u32 DstLength = 0;
    u32 DstCrc32 = 0;
};

/// The patch list for one ROM, stored as "<rom name>.mpl".
///
/// The file is line-oriented UTF-8 text so it can be edited by hand:
///
///   # melonDS ROM patch list v1
///   ROM 0x414D5345 0x01000000 0x1183FA41
///   ROOT
///
///   PATCH 1 patches/translation.bps
///   DESC Translation v1.2
///   INCRC 0x1183FA41
///   OUTCRC 0x5C2B9E10
///
class RomPatchList
{
public:
    explicit RomPatchList(const std::string& filename);

    /// The file exists but could not be parsed.
    bool Error = false;

    /// The file exists on disk. An existing but empty list means "no patches",
    /// and suppresses automatic patch discovery for this ROM.
    bool Exists = false;

    bool Load();
    bool Save();

    [[nodiscard]] const std::string& Filename() const noexcept { return FileName; }
    [[nodiscard]] std::vector<RomPatchEntry>& Entries() noexcept { return EntryList; }
    [[nodiscard]] const std::vector<RomPatchEntry>& Entries() const noexcept { return EntryList; }
    [[nodiscard]] bool Empty() const noexcept { return EntryList.empty(); }

    /// Identity of the ROM this list was written for. Only used for a warning.
    u32 RomGameCode = 0;
    u32 RomSize = 0;
    u32 RomCrc32 = 0;
    bool HasRomInfo = false;

private:
    std::string FileName;
    std::vector<RomPatchEntry> EntryList;
};

}

#endif // ROMPATCHLIST_H

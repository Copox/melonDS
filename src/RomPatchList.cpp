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

#include <stdio.h>
#include <string.h>

#include "RomPatchList.h"
#include "Platform.h"

namespace melonDS
{

using namespace Platform;

namespace
{

bool IsSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

std::string TrimLeft(const std::string& str)
{
    size_t pos = 0;
    while (pos < str.size() && IsSpace(str[pos]))
        pos++;

    return str.substr(pos);
}

std::string Trim(const std::string& str)
{
    size_t end = str.size();
    while (end > 0 && IsSpace(str[end - 1]))
        end--;

    return TrimLeft(str.substr(0, end));
}

/// Strips a leading UTF-8 byte order mark, which some editors add.
void StripBOM(std::string& str)
{
    if (str.size() >= 3 && (unsigned char)str[0] == 0xEF && (unsigned char)str[1] == 0xBB && (unsigned char)str[2] == 0xBF)
        str.erase(0, 3);
}

/// @returns true if the line starts with the keyword, followed by a separator.
bool SplitKeyword(const std::string& line, const char* keyword, std::string& rest)
{
    const size_t len = strlen(keyword);

    if (line.size() < len || line.compare(0, len, keyword) != 0)
        return false;

    if (line.size() > len && !IsSpace(line[len]))
        return false;

    rest = Trim(line.substr(len));
    return true;
}

bool ParseHex(const std::string& text, u32& value)
{
    if (text.empty())
        return false;

    unsigned int parsed = 0;
    if (sscanf(text.c_str(), "%x", &parsed) != 1)
        return false;

    value = (u32)parsed;
    return true;
}

std::string Unquote(const std::string& text)
{
    if (text.size() >= 2 && text.front() == '"' && text.back() == '"')
        return text.substr(1, text.size() - 2);

    return text;
}

std::string Quote(const std::string& text)
{
    if (text.find(' ') != std::string::npos || text.find('\t') != std::string::npos)
        return "\"" + text + "\"";

    return text;
}

}

RomPatchList::RomPatchList(const std::string& filename)
{
    FileName = filename;
    Load();
}

bool RomPatchList::Load()
{
    EntryList.clear();
    Exists = false;
    HasRomInfo = false;
    Error = false;

    FileHandle* f = Platform::OpenFile(FileName, Platform::FileMode::ReadText);
    if (!f)
    {
        // No list for this ROM; nothing to do.
        return true;
    }

    Exists = true;

    char linebuf[1024];
    RomPatchEntry* current = nullptr;
    bool firstline = true;

    while (!Platform::IsEndOfFile(f))
    {
        if (!Platform::FileReadLine(linebuf, (int)sizeof(linebuf), f))
            break;

        linebuf[sizeof(linebuf) - 1] = '\0';

        std::string line = std::string(linebuf);

        if (firstline)
        {
            StripBOM(line);
            firstline = false;
        }

        line = Trim(line);

        if (line.empty() || line[0] == '#')
            continue;

        std::string rest;

        if (line == "ROOT")
            continue;

        if (SplitKeyword(line, "ROM", rest))
        {
            unsigned int gamecode = 0;
            unsigned int size = 0;
            unsigned int crc = 0;

            if (sscanf(rest.c_str(), "%x %x %x", &gamecode, &size, &crc) >= 1)
            {
                RomGameCode = (u32)gamecode;
                RomSize = (u32)size;
                RomCrc32 = (u32)crc;
                HasRomInfo = true;
            }

            continue;
        }

        if (SplitKeyword(line, "PATCH", rest))
        {
            current = nullptr;

            if (rest.size() < 2 || (rest[0] != '0' && rest[0] != '1') || !IsSpace(rest[1]))
            {
                Platform::Log(Platform::LogLevel::Warn,
                              "[Patch] %s: malformed PATCH line, ignored\n", FileName.c_str());
                continue;
            }

            RomPatchEntry entry;
            entry.Enabled = (rest[0] == '1');
            entry.Path = Unquote(Trim(rest.substr(1)));

            if (entry.Path.empty())
            {
                Platform::Log(Platform::LogLevel::Warn,
                              "[Patch] %s: PATCH line without a file name, ignored\n", FileName.c_str());
                continue;
            }

            EntryList.push_back(entry);
            current = &EntryList.back();
            continue;
        }

        if (SplitKeyword(line, "DESC", rest))
        {
            if (current)
                current->Description = rest;

            continue;
        }

        if (SplitKeyword(line, "INCRC", rest))
        {
            u32 crc = 0;
            if (current && ParseHex(rest, crc))
            {
                current->InCrc = crc;
                current->HasInCrc = true;
            }

            continue;
        }

        if (SplitKeyword(line, "OUTCRC", rest))
        {
            u32 crc = 0;
            if (current && ParseHex(rest, crc))
            {
                current->OutCrc = crc;
                current->HasOutCrc = true;
            }

            continue;
        }

        if (SplitKeyword(line, "FILE", rest))
        {
            unsigned int size = 0;
            unsigned int crc = 0;

            if (current && sscanf(rest.c_str(), "%x %x", &size, &crc) == 2)
            {
                current->PatchSize = (u32)size;
                current->PatchCrc32 = (u32)crc;
                current->HasFileInfo = true;
            }

            continue;
        }

        // Unknown keyword: ignore it, so newer files stay readable.
    }

    Platform::CloseFile(f);

    return true;
}

bool RomPatchList::Save()
{
    FileHandle* f = Platform::OpenFile(FileName, Platform::FileMode::WriteText);
    if (!f)
        return false;

    Platform::FileWriteFormatted(f, "# melonDS ROM patch list v1\n");

    if (HasRomInfo)
    {
        Platform::FileWriteFormatted(f, "ROM 0x%08X 0x%08X 0x%08X\n",
                                     RomGameCode, RomSize, RomCrc32);
    }

    Platform::FileWriteFormatted(f, "ROOT\n\n");

    for (auto& entry : EntryList)
    {
        Platform::FileWriteFormatted(f, "PATCH %d %s\n",
                                     entry.Enabled ? 1 : 0, Quote(entry.Path).c_str());

        if (!entry.Description.empty())
            Platform::FileWriteFormatted(f, "DESC %s\n", entry.Description.c_str());

        if (entry.HasInCrc)
            Platform::FileWriteFormatted(f, "INCRC 0x%08X\n", entry.InCrc);

        if (entry.HasOutCrc)
            Platform::FileWriteFormatted(f, "OUTCRC 0x%08X\n", entry.OutCrc);

        if (entry.HasFileInfo)
            Platform::FileWriteFormatted(f, "FILE 0x%08X 0x%08X\n", entry.PatchSize, entry.PatchCrc32);

        Platform::FileWriteFormatted(f, "\n");
    }

    Platform::CloseFile(f);

    Exists = true;
    return true;
}

}

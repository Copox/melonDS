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

#ifndef LOGFILE_H
#define LOGFILE_H

namespace melonDS::Platform
{

/// Enables or disables writing platform log output to a file.
/// The log file lives in "<emulator directory>/logs/melonds.log" and is
/// rotated once it grows past 4 MiB ("melonds.log.1" keeps the old file).
void LogFileSetEnabled(bool enabled);

/// @returns Whether log output is currently written to a file.
bool LogFileIsEnabled();

/// @returns The path of the active log file, or an empty string when logging
/// to file is disabled or could not be set up.
const char* LogFileGetPath();

/// Writes one formatted log line to the file, if enabled.
/// @param level \c melonDS::Platform::LogLevel value the line came from.
/// @param message Null-terminated text; may contain newlines.
void LogFileWrite(int level, const char* message);

}

#endif // LOGFILE_H

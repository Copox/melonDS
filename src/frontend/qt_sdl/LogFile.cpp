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

#include <string>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QStandardPaths>
#include <QString>

#include "LogFile.h"

// Defined in main.cpp. Declared here to keep this translation unit free of the
// frontend's header chain.
extern QString emuDirectory;

namespace melonDS::Platform
{

namespace
{

constexpr qint64 kMaxLogSize = 4 * 1024 * 1024;

QMutex g_mutex;
QFile* g_file = nullptr;
bool g_enabled = false;
bool g_failed = false;
std::string g_path;

std::string LogDirectory()
{
    QString dir = emuDirectory;
    if (!dir.isEmpty())
    {
        QString candidate = dir + "/logs";
        if (QDir().mkpath(candidate))
            return candidate.toStdString();
    }

    QString fallback = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    if (!fallback.isEmpty())
    {
        QString candidate = fallback + "/logs";
        if (QDir().mkpath(candidate))
            return candidate.toStdString();
    }

    return {};
}

void CloseLocked()
{
    if (g_file)
    {
        g_file->flush();
        g_file->close();
        delete g_file;
        g_file = nullptr;
    }
}

bool OpenLocked()
{
    if (g_file)
        return true;

    std::string dir = LogDirectory();
    if (dir.empty())
        return false;

    QString path = QString::fromStdString(dir) + "/melonds.log";

    // Rotate when the previous run left a large file behind.
    if (QFileInfo::exists(path) && QFileInfo(path).size() > kMaxLogSize)
    {
        QString backup = path + ".1";
        QFile::remove(backup);
        QFile::rename(path, backup);
    }

    auto* file = new QFile(path);
    if (!file->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
    {
        delete file;
        return false;
    }

    g_file = file;
    g_path = path.toStdString();
    return true;
}

}

void LogFileSetEnabled(bool enabled)
{
    QMutexLocker lock(&g_mutex);

    if (!enabled)
    {
        CloseLocked();
        g_enabled = false;
        return;
    }

    g_enabled = true;
    g_failed = false;

    if (!OpenLocked())
    {
        g_enabled = false;
        g_failed = true;
    }
}

bool LogFileIsEnabled()
{
    QMutexLocker lock(&g_mutex);
    return g_enabled && g_file != nullptr;
}

const char* LogFileGetPath()
{
    QMutexLocker lock(&g_mutex);
    return g_path.c_str();
}

void LogFileWrite(int level, const char* message)
{
    if (message == nullptr)
        return;

    QMutexLocker lock(&g_mutex);

    if (!g_enabled || g_failed)
        return;

    if (!OpenLocked())
    {
        // Do not retry on every line: one failed attempt disables file output.
        g_enabled = false;
        g_failed = true;
        return;
    }

    static const char* const levelNames[] = { "DEBUG", "INFO", "WARN", "ERROR" };
    const char* levelName = (level >= 0 && level <= 3) ? levelNames[level] : "LOG";

    const QString stamp = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    const QString text = QString("%1 [%2] %3").arg(stamp, QString::fromLatin1(levelName),
                                                   QString::fromUtf8(message));

    g_file->write(text.toUtf8());
    if (!text.endsWith('\n'))
        g_file->write("\n");
    g_file->flush();

    if (g_file->size() > kMaxLogSize)
    {
        QString path = QString::fromStdString(g_path);
        CloseLocked();

        QString backup = path + ".1";
        QFile::remove(backup);
        QFile::rename(path, backup);

        OpenLocked();
    }
}

}

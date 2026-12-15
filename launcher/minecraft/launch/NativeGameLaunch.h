// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
 *  Copyright (C) 2022 Jamie Mansfield <jmansfield@cadixdev.org>
 *  Copyright (C) 2023 TheKodeToad <TheKodeToad@proton.me>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

// The token substitution logic originates in MinecraftInstance.cpp.
// Pure validation immediately before the existing Prism Java helper handoff.
// Nothing in this layer downloads, probes Java, claims ownership or starts a process.
#pragma once

#include <QDir>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QStringView>
#include <optional>
#include <utility>
#include "minecraft/auth/AuthSession.h"

namespace NativeGameLaunch {

inline bool plain(QStringView value)
{
    for (QChar ch : value) {
        if (ch.category() == QChar::Other_Control || ch == QChar(0x2028) || ch == QChar(0x2029))
            return false;
    }
    return true;
}

// Shape, not entitlement: only the account flow can authorize an online
// session. Never reinterpret broken Normal sessions as offline or demo.
inline bool validSession(const AuthSession& session)
{
    if (session.launchMode != LaunchMode::Normal)
        return session.launchMode == LaunchMode::Offline || session.launchMode == LaunchMode::Demo;
    const static QRegularExpression username(QStringLiteral("^[A-Za-z0-9_]{1,16}\\z"));
    const static QRegularExpression uuid(QStringLiteral("^[0-9a-fA-F]{32}\\z"));
    const auto& token = session.access_token;
    if (session.user_type != QStringLiteral("msa") || !username.match(session.player_name).hasMatch()
        || !uuid.match(session.uuid).hasMatch() || session.uuid == QString(32, QLatin1Char('0'))
        || token.size() < 16 || token.size() > 16384 || !plain(token))
        return false;
    for (QChar ch : token) {
        if (ch.unicode() < 0x21 || ch.unicode() > 0x7e || ch == QLatin1Char(':'))
            return false;
    }
    return session.session == QStringLiteral("token:") + token + QLatin1Char(':') + session.uuid;
}

// Keep the upstream substitution semantics; the Prism component metadata
// supplies the arguments and does not request unimplemented Mojang fields.
inline QString replaceTokens(const QString& text, const QMap<QString, QString>& values)
{
    static const QRegularExpression token(QStringLiteral("\\$\\{(.+)\\}"), QRegularExpression::InvertedGreedinessOption);
    QString result;
    qsizetype end = 0;
    for (const auto& match : token.globalMatch(text)) {
        result += text.mid(end, match.capturedStart() - end);
        auto it = values.constFind(match.captured(1));
        if (it != values.constEnd())
            result += it.value();
        end = match.capturedEnd();
    }
    return result + text.mid(end);
}

inline void addSessionTokens(QMap<QString, QString>& values, const AuthSession& session, const QString& userProperties)
{
    values.insert(QStringLiteral("auth_session"), session.session);
    values.insert(QStringLiteral("auth_access_token"), session.access_token);
    values.insert(QStringLiteral("auth_player_name"), session.player_name);
    values.insert(QStringLiteral("auth_uuid"), session.uuid);
    values.insert(QStringLiteral("user_properties"), userProperties);
    values.insert(QStringLiteral("user_type"), session.user_type);
}

inline bool verifiedWindows26_4Java(QStringView version, const QList<int>& compatibleMajors, int actualMajor, QStringView architecture,
                                    QStringView machine)
{
    if (version != QStringLiteral("26.4"))
        return true;
    return compatibleMajors.contains(25) && actualMajor == 25 && architecture == QStringLiteral("64")
        && (machine == QStringLiteral("amd64") || machine == QStringLiteral("x86_64"));
}

inline bool mayUseCachedJavaInspection(QStringView minecraftVersion, bool completeMatchingCache)
{
    return minecraftVersion != QStringLiteral("26.4") && completeMatchingCache;
}

inline bool acceptsWindows26_4JavaInspection(bool parsed, int major, QStringView architecture, QStringView machine)
{
    return parsed && verifiedWindows26_4Java(QStringLiteral("26.4"), { 25 }, major, architecture, machine);
}

struct JavaExecutableProof {
    QString canonicalPath;
    QByteArray sha256;
};

// The selected entry binary only. This is not a trust claim about the full
// runtime tree or a guarantee against concurrent changes after process start.
inline std::optional<JavaExecutableProof> inspectJavaExecutable(const QString& path)
{
    constexpr qint64 MaxExecutableBytes = 32 * 1024 * 1024;
    QFileInfo info(path);
    const auto resolved = info.canonicalFilePath();
    if (!info.isAbsolute() || !info.isFile() || resolved.isEmpty() || !plain(resolved))
        return std::nullopt;
    QFile file(resolved);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > MaxExecutableBytes)
        return std::nullopt;
    const auto size = file.size();
    QCryptographicHash digest(QCryptographicHash::Sha256);
    for (qint64 left = size; left > 0;) {
        const auto want = qMin(left, qint64(64 * 1024));
        const auto chunk = file.read(want);
        if (chunk.size() != want)
            return std::nullopt;
        digest.addData(chunk);
        left -= want;
    }
    if (file.pos() != size || file.size() != size)
        return std::nullopt;
    return JavaExecutableProof{ resolved, digest.result() };
}

inline bool matchesJavaExecutableProof(const std::optional<JavaExecutableProof>& observed, QStringView checkedPath,
                                       const QByteArray& checkedDigest)
{
    return observed && !checkedPath.isEmpty() && checkedDigest.size() == 32
        && observed->canonicalPath == checkedPath && observed->sha256 == checkedDigest;
}

// EntryPoint.java uses line-based UTF-8 records and receives the launch or
// abort command separately. Validate untrusted values before inserting a line
// break, not merely after a complete protocol string has been assembled.
class Script {
   public:
    void add(const char* record, const QString& value)
    {
        const auto key = QString::fromLatin1(record);
        const bool repeat = key == QStringLiteral("param") || key == QStringLiteral("traits");
        if (!m_valid || !isRecord(key) || (!repeat && m_records.contains(key)) || !plain(value) || value.size() > 32768
            || m_text.size() > 1024 * 1024 - key.size() - value.size() - 2) {
            m_valid = false;
            return;
        }
        m_records.insert(key);
        if (key == QStringLiteral("mainClass"))
            m_main = !value.trimmed().isEmpty();
        if (key == QStringLiteral("appletClass"))
            m_applet = !value.trimmed().isEmpty();
        if (key == QStringLiteral("launcher"))
            m_type = value;
        m_text += key + QLatin1Char(' ') + value + QLatin1Char('\n');
    }

    QString finish() const
    {
        if (!m_valid || !m_records.contains(QStringLiteral("launcher")) || !m_records.contains(QStringLiteral("windowParams")))
            return {};
        if ((m_type == QStringLiteral("standard") && m_main) || (m_type == QStringLiteral("legacy") && (m_applet || m_main)))
            return m_text;
        return {};
    }

   private:
    static bool isRecord(QStringView key)
    {
        static constexpr QStringView allowed[] = { u"mainClass", u"appletClass", u"serverAddress", u"serverPort", u"worldName",
                                                   u"param", u"windowTitle", u"windowParams", u"launcherBrand", u"launcherVersion",
                                                   u"instanceName", u"instanceIconKey", u"instanceIconPath", u"userName",
                                                   u"sessionId", u"traits", u"onlineFixes", u"launcher" };
        for (auto directive : allowed) {
            if (key == directive)
                return true;
        }
        return false;
    }

    bool m_valid = true;
    bool m_main = false;
    bool m_applet = false;
    QSet<QString> m_records;
    QString m_type;
    QString m_text;
};

struct Command {
    QString program;
    QStringList args;
};

// Last pure boundary for production and the subprocess-free fixture. The
// platform-specific path representation is chosen by the calling code.
inline std::optional<Command> prepareCommand(QString java, QStringList vmArgs, const QStringList& classPath, const QString& natives,
                                              QChar separator, QStringView script)
{
    const auto validPath = [separator](const QString& path) {
        return !path.isEmpty() && QDir::isAbsolutePath(path) && plain(path) && !path.contains(separator);
    };
    if ((separator != QLatin1Char(';') && separator != QLatin1Char(':')) || !validPath(java) || !validPath(natives)
        || classPath.size() < 2 || script.isEmpty() || !script.endsWith(QLatin1Char('\n')))
        return std::nullopt;
    for (const auto& jar : classPath) {
        if (!validPath(jar))
            return std::nullopt;
    }
    for (const auto& vmArg : vmArgs) {
        if (!plain(vmArg))
            return std::nullopt;
    }
    for (const auto record : script.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        // The helper's control messages have no space and never belong in the plan.
        if (record.indexOf(QLatin1Char(' ')) < 1 || !plain(record))
            return std::nullopt;
    }

    vmArgs << QStringLiteral("-Djava.library.path=") + natives << QStringLiteral("-cp") << classPath.join(separator)
           << QStringLiteral("org.prismlauncher.EntryPoint");
    return Command{ std::move(java), std::move(vmArgs) };
}

}  // namespace NativeGameLaunch

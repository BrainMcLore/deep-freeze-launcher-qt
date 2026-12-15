// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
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

#include "CheckJava.h"
#include <FileSystem.h>
#include <launch/LaunchTask.h>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QStandardPaths>
#include "java/JavaUtils.h"
#include "minecraft/PackProfile.h"
#include "minecraft/launch/NativeGameLaunch.h"

void CheckJava::executeTask()
{
    auto instance = m_parent->instance();
    auto settings = instance->settings();
#ifdef Q_OS_WIN
    const auto components = instance->getPackProfile();
    const auto profile = components ? components->getProfile() : nullptr;
    m_requireFreshJava26_4 = profile && profile->getMinecraftVersion() == QStringLiteral("26.4");
    if (m_requireFreshJava26_4 && !profile->getCompatibleJavaMajors().contains(25)) {
        emitFailed(tr("Minecraft 26.4 has no compatible Java 25 component metadata."));
        return;
    }
#endif

    QString javaPathSetting = settings->get("JavaPath").toString();
    m_javaPath = FS::ResolveExecutable(javaPathSetting);

    bool perInstance = settings->get("OverrideJava").toBool() || settings->get("OverrideJavaLocation").toBool();

    auto realJavaPath = QStandardPaths::findExecutable(m_javaPath);
    if (realJavaPath.isEmpty()) {
        if (perInstance) {
            emit logLine(QString("The Java binary \"%1\" couldn't be found. Please fix the Java path "
                                 "override in the instance's settings or disable it.")
                             .arg(javaPathSetting),
                         MessageLevel::Warning);
        } else {
            emit logLine(QString("The Java binary \"%1\" couldn't be found. Please set up Java in "
                                 "the settings.")
                             .arg(javaPathSetting),
                         MessageLevel::Warning);
        }
        emitFailed(QString("Java path is not valid."));
        return;
    } else {
        emit logLine("Java path is:\n  " + m_javaPath, MessageLevel::Launcher);
    }

    if (JavaUtils::getJavaCheckPath().isEmpty()) {
        const char* reason = QT_TR_NOOP("Java checker library could not be found. Please check your installation.");
        emit logLine(tr(reason), MessageLevel::Fatal);
        emitFailed(tr(reason));
        return;
    }

    QFileInfo javaInfo(realJavaPath);
    qint64 javaUnixTime = javaInfo.lastModified().toMSecsSinceEpoch();
    auto storedSignature = settings->get("JavaSignature").toString();
    auto storedArchitecture = settings->get("JavaArchitecture").toString();
    auto storedRealArchitecture = settings->get("JavaRealArchitecture").toString();
    auto storedVersion = settings->get("JavaVersion").toString();
    auto storedVendor = settings->get("JavaVendor").toString();

    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(QByteArray::number(javaUnixTime));
    hash.addData(m_javaPath.toUtf8());
    m_javaSignature = hash.result().toHex();

    const bool completeMatchingCache = m_javaSignature == storedSignature && !storedVersion.isEmpty()
        && !storedArchitecture.isEmpty() && !storedRealArchitecture.isEmpty() && !storedVendor.isEmpty();
    const auto strictVersion = m_requireFreshJava26_4 ? QStringLiteral("26.4") : QString();
    if (!NativeGameLaunch::mayUseCachedJavaInspection(strictVersion, completeMatchingCache)) {
        auto inspectedPath = realJavaPath;
        if (m_requireFreshJava26_4) {
            const auto proof = NativeGameLaunch::inspectJavaExecutable(realJavaPath);
            if (!proof) {
                emitFailed(tr("Cannot verify the selected Java executable for Minecraft 26.4."));
                return;
            }
            m_checkedJavaPath = proof->canonicalPath;
            m_checkedJavaDigest = proof->sha256;
            inspectedPath = proof->canonicalPath;
        }
        m_JavaChecker.reset(new JavaChecker(inspectedPath, "", 0, 0, 0, 0));
        emit logLine(QString("Checking Java version..."), MessageLevel::Launcher);
        connect(m_JavaChecker.get(), &JavaChecker::checkFinished, this, &CheckJava::checkJavaFinished);
        m_JavaChecker->start();
        return;
    } else {
        auto verString = instance->settings()->get("JavaVersion").toString();
        auto archString = instance->settings()->get("JavaArchitecture").toString();
        auto realArchString = settings->get("JavaRealArchitecture").toString();
        auto vendorString = instance->settings()->get("JavaVendor").toString();
        printJavaInfo(verString, archString, realArchString, vendorString);
    }
    m_parent->instance()->updateRuntimeContext();
    emitSucceeded();
}

void CheckJava::checkJavaFinished(const JavaChecker::Result& result)
{
    if (m_requireFreshJava26_4) {
        const auto proof = NativeGameLaunch::inspectJavaExecutable(m_checkedJavaPath);
        if (result.validity != JavaChecker::Result::Validity::Valid
            || !NativeGameLaunch::acceptsWindows26_4JavaInspection(true, result.javaVersion.major(),
                                                                   result.mojangPlatform, result.realPlatform)
            || !NativeGameLaunch::matchesJavaExecutableProof(proof, m_checkedJavaPath, m_checkedJavaDigest)) {
            const auto reason = tr("Minecraft 26.4 requires a fresh check of an unchanged 64-bit x64 Java 25 executable.");
            emit logLine(reason, MessageLevel::Fatal);
            emitFailed(reason);
            return;
        }
        m_parent->recordVerifiedJava26_4(m_checkedJavaPath, m_checkedJavaDigest);
    }
    switch (result.validity) {
        case JavaChecker::Result::Validity::Errored: {
            // Error message displayed if java can't start
            emit logLine(QString("Could not start java:"), MessageLevel::Error);
            emit logLines(result.errorLog.split('\n'), MessageLevel::Error);
            emit logLine(QString("\nCheck your Java settings."), MessageLevel::Launcher);
            emitFailed(QString("Could not start java!"));
            return;
        }
        case JavaChecker::Result::Validity::ReturnedInvalidData: {
            emit logLine(QString("Java checker returned some invalid data we don't understand:"), MessageLevel::Error);
            emit logLines(result.outLog.split('\n'), MessageLevel::Warning);
            emit logLine("\nMinecraft might not start properly.", MessageLevel::Launcher);
            m_parent->instance()->updateRuntimeContext();
            emitSucceeded();
            return;
        }
        case JavaChecker::Result::Validity::Valid: {
            auto instance = m_parent->instance();
            printJavaInfo(result.javaVersion.toString(), result.mojangPlatform, result.realPlatform, result.javaVendor);
            instance->settings()->set("JavaVersion", result.javaVersion.toString());
            instance->settings()->set("JavaArchitecture", result.mojangPlatform);
            instance->settings()->set("JavaRealArchitecture", result.realPlatform);
            instance->settings()->set("JavaVendor", result.javaVendor);
            instance->settings()->set("JavaSignature", m_javaSignature);
            m_parent->instance()->updateRuntimeContext();
            emitSucceeded();
            return;
        }
    }
}

void CheckJava::printJavaInfo(const QString& version, const QString& architecture, const QString& realArchitecture, const QString& vendor)
{
    emit logLine(
        QString("Java is version %1, using %2 (%3) architecture, from %4").arg(version, architecture, realArchitecture, vendor),
        MessageLevel::Launcher);
}

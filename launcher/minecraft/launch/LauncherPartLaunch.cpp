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

#include "LauncherPartLaunch.h"
#include "NativeGameLaunch.h"

#include <QRegularExpression>
#include <QStandardPaths>

#include "Application.h"
#include "FileSystem.h"
#include "launch/LaunchTask.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"

#if defined(Q_OS_LINUX) && defined(ENABLE_GAMEMODE)
#include "gamemode_client.h"
#endif

LauncherPartLaunch::LauncherPartLaunch(LaunchTask* parent)
    : LaunchStep(parent)
    , m_process(parent->instance()->getJavaVersion().defaultsToUtf8() ? QStringConverter::Utf8 : QStringConverter::System)
{
    if (parent->instance()->settings()->get("CloseAfterLaunch").toBool()) {
        static const QRegularExpression s_settingUser(".*Setting user.+", QRegularExpression::CaseInsensitiveOption);
        std::shared_ptr<QMetaObject::Connection> connection{ new QMetaObject::Connection };
        *connection =
            connect(&m_process, &LoggedProcess::log, this, [connection](const QStringList& lines, [[maybe_unused]] MessageLevel level) {
                if (lines.filter(s_settingUser).length() != 0) {
                    APPLICATION->closeAllWindows();
                    disconnect(*connection);
                }
            });
    }

    connect(&m_process, &LoggedProcess::log, this, &LauncherPartLaunch::logLines);
    connect(&m_process, &LoggedProcess::stateChanged, this, &LauncherPartLaunch::on_state);
}

void LauncherPartLaunch::executeTask()
{
    auto* instance = m_parent->instance();
    const auto fail = [this](const QString& why) {
        emit logLine(why, MessageLevel::Fatal);
        emitFailed(why);
    };
    if (!m_session || !NativeGameLaunch::validSession(*m_session)) {
        fail(tr("A verified Minecraft session is required before starting Java."));
        return;
    }
#ifdef Q_OS_WIN
    const auto components = instance->getPackProfile();
    const auto profile = components ? components->getProfile() : nullptr;
    if (!profile) {
        fail(tr("The Minecraft component profile is unavailable."));
        return;
    }
    if (!NativeGameLaunch::verifiedWindows26_4Java(profile->getMinecraftVersion(), profile->getCompatibleJavaMajors(),
                                                  instance->getJavaVersion().major(), instance->settings()->get("JavaArchitecture").toString(),
                                                  instance->settings()->get("JavaRealArchitecture").toString())) {
        fail(tr("Minecraft 26.4 requires a verified 64-bit x64 Java 25 runtime."));
        return;
    }
#endif

    QString jarPath = APPLICATION->getJarPath("NewLaunch.jar");
    if (jarPath.isEmpty()) {
        const char* reason = QT_TR_NOOP("Launcher library could not be found. Please check your installation.");
        emit logLine(tr(reason), MessageLevel::Fatal);
        emitFailed(tr(reason));
        return;
    }

    QString legacyJarPath;
    if (instance->getLauncher() == "legacy" || instance->shouldApplyOnlineFixes()) {
        legacyJarPath = APPLICATION->getJarPath("NewLaunchLegacy.jar");
        if (legacyJarPath.isEmpty()) {
            const char* reason = QT_TR_NOOP("Legacy launcher library could not be found. Please check your installation.");
            emit logLine(tr(reason), MessageLevel::Fatal);
            emitFailed(tr(reason));
            return;
        }
    }

    auto script = instance->createLaunchScript(m_session, m_targetToJoin);
    auto vmArgs = instance->javaArguments();
    auto javaPath = FS::ResolveExecutable(instance->settings()->get("JavaPath").toString());
#ifdef Q_OS_WIN
    if (profile->getMinecraftVersion() == QStringLiteral("26.4")) {
        const auto proof = NativeGameLaunch::inspectJavaExecutable(javaPath);
        if (!NativeGameLaunch::matchesJavaExecutableProof(proof, m_parent->verifiedJava26_4Path(), m_parent->verifiedJava26_4Digest())) {
            fail(tr("The selected Java executable no longer matches this launch's Java 25 check."));
            return;
        }
        javaPath = proof->canonicalPath;
    }
#endif

    auto classPath = instance->getClassPath();
    if (classPath.isEmpty()) {
        fail(tr("The Minecraft classpath is incomplete. Check the installed components."));
        return;
    }
    classPath.prepend(jarPath);
    if (!legacyJarPath.isEmpty())
        classPath.prepend(legacyJarPath);

    auto natPath = instance->getNativePath();
#ifdef Q_OS_WIN
    natPath = FS::getPathNameInLocal8bit(natPath);
    for (auto& item : classPath)
        item = FS::getPathNameInLocal8bit(item);
    const auto separator = QLatin1Char(';');
#else
    const auto separator = QLatin1Char(':');
#endif

    auto command = NativeGameLaunch::prepareCommand(javaPath, vmArgs, classPath, natPath, separator, script);
    if (!command) {
        fail(tr("The Java command or Minecraft launch data is invalid."));
        return;
    }
    emit logLine("Java arguments:\n  " + m_parent->censorPrivateInfo(vmArgs.join(' ')) + "\n", MessageLevel::Launcher);
    m_launchScript = std::move(script);
    m_process.setProcessEnvironment(instance->createLaunchEnvironment());
    // make detachable - this will keep the process running even if the object is destroyed
    m_process.setDetachable(true);

    QString wrapperCommandStr = instance->getWrapperCommand().trimmed();
    if (!wrapperCommandStr.isEmpty()) {
        auto wrapperArgs = m_parent->substituteVariables(wrapperCommandStr);
        if (wrapperArgs.isEmpty()) {
            m_launchScript.clear();
            fail(tr("The configured wrapper is empty."));
            return;
        }
        auto wrapperCommand = wrapperArgs.takeFirst();
        auto realWrapperCommand = QStandardPaths::findExecutable(wrapperCommand);
        if (realWrapperCommand.isEmpty()) {
            m_launchScript.clear();
            fail(tr("The configured wrapper command could not be found."));
            return;
        }
        emit logLine(tr("Starting the configured wrapper."), MessageLevel::Launcher);
        command->args.prepend(command->program);
        m_process.start(realWrapperCommand, wrapperArgs + command->args);
    } else {
        m_process.start(command->program, command->args);
    }

#if defined(Q_OS_LINUX) && defined(ENABLE_GAMEMODE)
    if (instance->settings()->get("EnableFeralGamemode").toBool() && APPLICATION->capabilities() & Application::SupportsGameMode) {
        auto pid = m_process.processId();
        if (pid != 0) {
            gamemode_request_start_for(static_cast<pid_t>(pid));
        }
    }
#endif
}

void LauncherPartLaunch::on_state(LoggedProcess::State state)
{
    switch (state) {
        case LoggedProcess::FailedToStart: {
            m_launchScript.clear();
            //: Error message displayed if instace can't start
            const char* reason = QT_TR_NOOP("Could not launch Minecraft: %1");
            emit logLine(QString(reason).arg(m_process.errorString()), MessageLevel::Fatal);
            emitFailed(tr(reason).arg(m_process.errorString()));
            return;
        }
        case LoggedProcess::Aborted:
        case LoggedProcess::Crashed: {
            m_parent->setPid(-1);
            m_parent->instance()->setMinecraftRunning(false);
            emitFailed(tr("Game crashed."));
            return;
        }
        case LoggedProcess::Finished: {
            auto* instance = m_parent->instance();
            if (instance->settings()->get("CloseAfterLaunch").toBool()) {
                APPLICATION->showMainWindow();
            }

            m_parent->setPid(-1);
            m_parent->instance()->setMinecraftRunning(false);
            // if the exit code wasn't 0, report this as a crash
            auto exitCode = m_process.exitCode();
            if (exitCode != 0) {
                emitFailed(tr("Game crashed."));
                return;
            }
            // FIXME: make this work again
            //  m_postlaunchprocess.processEnvironment().insert("INST_EXITCODE", QString(exitCode));
            //  run post-exit
            emitSucceeded();
            break;
        }
        case LoggedProcess::Running: {
            emit logLine(QString("Minecraft process ID: %1\n\n").arg(m_process.processId()), MessageLevel::Launcher);
            m_parent->setPid(m_process.processId());
            // The helper may not proceed if its separate stdin handoff fails.
            const auto payload = m_launchScript.toUtf8();
            m_launchScript.clear();
            if (m_process.write(payload) != payload.size()) {
                emit logLine(tr("Cannot send the Minecraft data to the Java helper."), MessageLevel::Fatal);
                m_process.kill();
                return;
            }
            mayProceed = true;
            emit readyForLaunch();
            break;
        }
        default:
            break;
    }
}

void LauncherPartLaunch::setWorkingDirectory(const QString& wd)
{
    m_process.setWorkingDirectory(wd);
}

void LauncherPartLaunch::proceed()
{
    if (mayProceed) {
        mayProceed = false;
        const QByteArray launch("launch\n");
        if (m_process.write(launch) != launch.size()) {
            emit logLine(tr("Cannot start the game through the Java helper."), MessageLevel::Fatal);
            m_process.kill();
            return;
        }
        m_parent->instance()->setMinecraftRunning(true);
    }
}

bool LauncherPartLaunch::abort()
{
    m_launchScript.clear();
    if (mayProceed) {
        mayProceed = false;
        QString launchString("abort\n");
        m_process.write(launchString.toUtf8());
    } else {
        auto state = m_process.state();
        if (state == LoggedProcess::Running || state == LoggedProcess::Starting) {
            m_process.kill();
        }
    }
    return true;
}

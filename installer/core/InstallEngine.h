// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QString>

#include <functional>

namespace DeepFreezeInstaller {

enum class Operation { Install, Upgrade, Uninstall };
enum class Phase { Verify, Stage, Commit, Done };
enum class ResultCode { Success, Cancelled, AlreadyCurrent, Conflict, InvalidPayload, Busy, IoError, RecoveryRequired };
enum class InstalledState { Absent, Installed, Conflict, RecoveryRequired };

struct Inspection {
    InstalledState state = InstalledState::Conflict;
    QString version;
    QString destination;
};

struct Hooks {
    std::function<void(Phase, quint64, quint64, bool)> progress;
    std::function<bool()> cancelled;
};

// Uses the Windows per-user Known Folder API, not an environment path/CLI.
QString destination();
Inspection inspect();
ResultCode run(Operation operation, const QString& payloadRoot, const QByteArray& manifestSha256, const Hooks& hooks = {});
// Settle an existing confirmed transaction only; never stage another package.
ResultCode recoverPending(const Hooks& hooks = {});

#ifdef DEEP_FREEZE_INSTALLER_TEST
// Only built into the isolated synthetic test target, never the setup UI.
enum class InterruptionForTest { None, AfterBackup, AfterCommit };
Inspection inspectForTest(const QString& isolatedPrograms);
ResultCode recoverPendingForTest(const QString& isolatedPrograms, const Hooks& hooks = {});
ResultCode runForTest(Operation operation, const QString& isolatedPrograms, const QString& payloadRoot,
                      const QByteArray& manifestSha256, const Hooks& hooks = {}, bool failActivation = false,
                      InterruptionForTest interruption = InterruptionForTest::None);
#endif

} // namespace DeepFreezeInstaller

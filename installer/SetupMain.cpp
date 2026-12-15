// SPDX-License-Identifier: GPL-3.0-only
#include "SetupConfig.h"
#include "core/InstallEngine.h"
#include "ui/InstallerWindow.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QLocale>
#include <QMessageBox>
#include <QMetaObject>
#include <QPushButton>
#include <QThread>
#include <atomic>
#include <memory>

using namespace DeepFreezeInstaller;

namespace {
UiOperation uiOperation(Operation op)
{
    switch (op) {
        case Operation::Install: return UiOperation::Install;
        case Operation::Upgrade: return UiOperation::Upgrade;
        case Operation::Uninstall: return UiOperation::Uninstall;
    }
    return UiOperation::Install;
}
UiPhase uiPhase(Phase phase)
{
    switch (phase) {
        case Phase::Verify: return UiPhase::Verify;
        case Phase::Stage: return UiPhase::Stage;
        case Phase::Commit: return UiPhase::Commit;
        case Phase::Done: return UiPhase::Done;
    }
    return UiPhase::Verify;
}
UiResult uiResult(ResultCode code)
{
    switch (code) {
        case ResultCode::Success: return UiResult::Success;
        case ResultCode::Cancelled: return UiResult::Cancelled;
        case ResultCode::AlreadyCurrent: return UiResult::AlreadyCurrent;
        case ResultCode::Conflict: return UiResult::Conflict;
        case ResultCode::InvalidPayload: return UiResult::InvalidPayload;
        case ResultCode::Busy: return UiResult::Busy;
        case ResultCode::IoError: return UiResult::IoError;
        case ResultCode::RecoveryRequired: return UiResult::RecoveryRequired;
    }
    return UiResult::IoError;
}
}

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Deep Freeze Setup"));
    app.setOrganizationName(QStringLiteral("Deep Freeze"));
    const auto args = app.arguments().mid(1);
    if (!args.isEmpty() && args != QStringList{QStringLiteral("--uninstall")})
        return 2;
    const bool ru = QLocale().language() == QLocale::Russian;
    const auto current = inspect();
    const auto sha = QByteArrayLiteral(DEEP_FREEZE_SETUP_PIN);
    const auto version = QStringLiteral(DEEP_FREEZE_SETUP_VERSION);

    const bool recoveryOnly = current.state == InstalledState::RecoveryRequired;
    auto op = args.isEmpty() ? Operation::Install : Operation::Uninstall;
    if (!recoveryOnly && args.isEmpty() && current.state == InstalledState::Installed) {
        QMessageBox action(QMessageBox::Question,
                           ru ? QStringLiteral("Управление Deep Freeze") : QStringLiteral("Manage Deep Freeze"),
                           ru ? QStringLiteral("Эта копия уже установлена для вашей учётной записи Windows.")
                              : QStringLiteral("This copy is already installed for your Windows account."),
                           QMessageBox::Cancel);
        action.setTextFormat(Qt::PlainText);
        auto* apply = action.addButton(ru ? QStringLiteral("Обновить") : QStringLiteral("Update"), QMessageBox::ActionRole);
        auto* remove = action.addButton(ru ? QStringLiteral("Удалить") : QStringLiteral("Uninstall"), QMessageBox::DestructiveRole);
        apply->setEnabled(!sha.isEmpty());
        action.setDefaultButton(QMessageBox::Cancel);
        action.exec();
        if (action.clickedButton() == remove)
            op = Operation::Uninstall;
        else if (action.clickedButton() == apply)
            op = Operation::Upgrade;
        else
            return 0;
    }

    const auto state = current.state;
    const bool canStart = !current.destination.isEmpty()
        && (recoveryOnly || (op == Operation::Uninstall && state == InstalledState::Installed)
            || (op != Operation::Uninstall && !sha.isEmpty() && state == InstalledState::Absent)
            || (op == Operation::Upgrade && !sha.isEmpty() && state == InstalledState::Installed));
    const auto expectedAction = recoveryOnly ? UiOperation::Recover : uiOperation(op);
    InstallerWindow window(expectedAction, QDir::toNativeSeparators(current.destination), current.version,
                           recoveryOnly || op == Operation::Uninstall ? QString() : version, canStart);
    const auto payload = recoveryOnly ? QString()
                                      : QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("payload"));
    std::atomic_bool cancellation{false};
    std::unique_ptr<QThread> worker;
    QObject::connect(&window, &InstallerWindow::cancelRequested, &window, [&] {
        cancellation.store(true, std::memory_order_relaxed);
    });
    QObject::connect(&window, &InstallerWindow::operationRequested, &window, [&](UiOperation requested) {
        if (!canStart || requested != expectedAction || (worker && worker->isRunning()))
            return;
        cancellation.store(false, std::memory_order_relaxed);
        worker.reset(QThread::create([&, op, recoveryOnly] {
            Hooks hooks;
            hooks.cancelled = [&] { return cancellation.load(std::memory_order_relaxed); };
            hooks.progress = [&](Phase phase, quint64 done, quint64 total, bool cancelAllowed) {
                QMetaObject::invokeMethod(&window, [&window, phase, done, total, cancelAllowed] {
                    window.setProgress(uiPhase(phase), done, total, cancelAllowed);
                }, Qt::QueuedConnection);
            };
            const auto result = recoveryOnly ? recoverPending(hooks) : run(op, payload, sha, hooks);
            QMetaObject::invokeMethod(&window, [&window, result] {
                window.setResult(uiResult(result));
            }, Qt::QueuedConnection);
        }));
        worker->start();
    });
    window.show();
    const auto exit = app.exec();
    cancellation.store(true, std::memory_order_relaxed);
    if (worker)
        worker->wait();
    return exit;
}

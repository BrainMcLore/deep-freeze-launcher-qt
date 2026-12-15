// SPDX-License-Identifier: GPL-3.0-only
// Offscreen widget fixture; no engine, local data, files or launcher process.
#include "InstallerWindow.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>
#include <QTimer>

using namespace DeepFreezeInstaller;

namespace {

const auto fakeDestination = QStringLiteral("C:/Deep Freeze UI Fixture/Programs/DeepFreeze");

template <typename Widget>
Widget* find(QWidget& root, const char* name)
{
    return root.findChild<Widget*>(QString::fromLatin1(name));
}

bool onWindow(const QWidget& root, const QWidget& child)
{
    return child.isVisible() && root.rect().contains(QRect(child.mapTo(&root, QPoint()), child.size()));
}

class ConfirmationResponder final : public QObject {
public:
    ConfirmationResponder(QWidget& fixture, bool confirm, bool recovery = false)
        : m_fixture(fixture), m_confirm(confirm), m_recovery(recovery)
    {
        qApp->installEventFilter(this);
        m_deadline.setSingleShot(true);
        connect(&m_deadline, &QTimer::timeout, this, [this] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (dialog && dialog->parentWidget() == &m_fixture)
                dialog->reject();
        });
        m_deadline.start(1500);
    }
    ~ConfirmationResponder() override { qApp->removeEventFilter(this); }

    bool seen = false;
    bool defaultIsCancel = false;
    bool actionFound = false;

protected:
    bool eventFilter(QObject* object, QEvent* event) override
    {
        const auto name = m_recovery ? QStringLiteral("deepFreezeInstallerRecoveryConfirmation")
                                     : QStringLiteral("deepFreezeInstallerRemoveConfirmation");
        if (event->type() != QEvent::Show || object->objectName() != name)
            return false;
        auto* box = qobject_cast<QMessageBox*>(object);
        if (!box || seen)
            return false;

        seen = true;
        defaultIsCancel = box->defaultButton()
            && box->buttonRole(box->defaultButton()) == QMessageBox::RejectRole;
        QTimer::singleShot(0, box, [this, box] {
            for (auto* button : box->buttons()) {
                const auto role = box->buttonRole(button);
                const auto desired = !m_confirm ? QMessageBox::RejectRole
                    : m_recovery ? QMessageBox::ActionRole : QMessageBox::DestructiveRole;
                if (role == desired) {
                    actionFound = true;
                    button->click();
                    return;
                }
            }
            box->reject(); // A malformed fixture must not leave the modal loop hanging.
        });
        return false;
    }

private:
    QWidget& m_fixture;
    const bool m_confirm;
    const bool m_recovery;
    QTimer m_deadline;
};

}  // namespace

class InstallerWindowSmoke final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QCOMPARE(qApp->platformName(), QStringLiteral("offscreen"));
    }

    void readyLayoutAndLanguage_data()
    {
        QTest::addColumn<QSize>("requested");
        QTest::addColumn<int>("locale");
        QTest::newRow("compact-en") << QSize(800, 600) << 0;
        QTest::newRow("compact-ru") << QSize(800, 600) << 1;
        QTest::newRow("regular-en") << QSize(1200, 800) << 0;
        QTest::newRow("regular-ru") << QSize(1200, 800) << 1;
    }

    void readyLayoutAndLanguage()
    {
        QFETCH(QSize, requested);
        QFETCH(int, locale);
        InstallerWindow window(UiOperation::Install, fakeDestination, {}, QStringLiteral("12.0.0"), true);
        auto* language = find<QComboBox>(window, "deepFreezeInstallerLocale");
        auto* system = find<QCheckBox>(window, "deepFreezeInstallerSystemColors");
        auto* heading = find<QLabel>(window, "deepFreezeInstallerHeading");
        auto* target = find<QLineEdit>(window, "deepFreezeInstallerTarget");
        auto* primary = find<QPushButton>(window, "deepFreezeInstallerPrimary");
        auto* cancel = find<QPushButton>(window, "deepFreezeInstallerCancel");
        QVERIFY(language && system && heading && target && primary && cancel);
        language->setCurrentIndex(locale);
        window.show();
        window.resize(requested);
        QTRY_COMPARE(window.size(), requested);
        QTRY_VERIFY(onWindow(window, *heading));
        QTRY_VERIFY(onWindow(window, *target));
        QTRY_VERIFY(onWindow(window, *primary));
        QTRY_VERIFY(onWindow(window, *cancel));
        QCOMPARE(heading->text(), locale ? QStringLiteral("Установка · Deep Freeze") : QStringLiteral("Install · Deep Freeze"));
        QCOMPARE(heading->textFormat(), Qt::PlainText);
        QVERIFY(!language->accessibleName().isEmpty());
        QVERIFY(!target->accessibleName().isEmpty());
        QVERIFY(target->isReadOnly());
        QCOMPARE(target->text(), fakeDestination);
        target->setFocus();
        QTest::keyClick(target, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClicks(target, "unexpected");
        QCOMPARE(target->text(), fakeDestination);

        if (system->isEnabled()) { // OS-forced high contrast disables the optional switch.
            system->setChecked(true);
            QVERIFY(window.styleSheet().isEmpty());
            system->setChecked(false);
            QVERIFY(!window.styleSheet().isEmpty());
        } else {
            QVERIFY(system->isChecked());
            QVERIFY(window.styleSheet().isEmpty());
        }
        QVERIFY(window.close());
    }

    void runningCommitThenResult()
    {
        InstallerWindow window(UiOperation::Upgrade, fakeDestination,
                               QStringLiteral("12.0.0"), QStringLiteral("12.0.1"), true);
        QSignalSpy operations(&window, &InstallerWindow::operationRequested);
        QSignalSpy cancelled(&window, &InstallerWindow::cancelRequested);
        auto* language = find<QComboBox>(window, "deepFreezeInstallerLocale");
        auto* primary = find<QPushButton>(window, "deepFreezeInstallerPrimary");
        auto* cancel = find<QPushButton>(window, "deepFreezeInstallerCancel");
        auto* progress = find<QProgressBar>(window, "deepFreezeInstallerProgress");
        auto* stage = find<QLabel>(window, "deepFreezeInstallerStage");
        auto* result = find<QLabel>(window, "deepFreezeInstallerResultTitle");
        QVERIFY(language && primary && cancel && progress && stage && result);
        language->setCurrentIndex(0);
        window.show();
        QTRY_VERIFY(primary->isVisible());
        primary->setFocus();
        QTest::keyClick(primary, Qt::Key_Space);
        QCOMPARE(operations.size(), 1);
        QCOMPARE(operations.at(0).at(0).value<UiOperation>(), UiOperation::Upgrade);
        QVERIFY(progress->isVisible());
        QCOMPARE(progress->maximum(), 0);
        QVERIFY(!progress->isTextVisible());
        QVERIFY(!cancel->isEnabled());
        QVERIFY(!window.close());
        QVERIFY(window.isVisible());

        window.setProgress(UiPhase::Stage, 3, 8, true);
        QCOMPARE(progress->maximum(), 100);
        QCOMPARE(progress->value(), 37);
        QVERIFY(progress->isTextVisible());
        QVERIFY(cancel->isEnabled());
        window.setProgress(UiPhase::Commit, 5, 8, true); // Even a mistaken allow flag cannot cancel a commit.
        QVERIFY(!cancel->isEnabled());
        window.setProgress(UiPhase::Verify, 8, 8, true); // Late update must not re-enable Cancel.
        QVERIFY(!cancel->isEnabled());
        QCOMPARE(progress->value(), 62);
        QTest::keyClick(&window, Qt::Key_Escape);
        QVERIFY(!window.close());
        QVERIFY(window.isVisible());
        QCOMPARE(cancelled.size(), 0);
        QCOMPARE(operations.size(), 1);

        window.setProgress(UiPhase::Done, 8, 8, false);
        QVERIFY(stage->text().contains(QStringLiteral("final result")));
        QVERIFY(!result->isVisible());
        QVERIFY(!primary->isVisible());
        window.setResult(UiResult::Success);
        QTRY_VERIFY(result->isVisible());
        QCOMPARE(result->text(), QStringLiteral("Deep Freeze was updated"));
        window.setResult(UiResult::IoError); // Duplicate or out-of-order results cannot replace a receipt.
        QCOMPARE(result->text(), QStringLiteral("Deep Freeze was updated"));
        QTest::mouseClick(primary, Qt::LeftButton);
        QTRY_VERIFY(!window.isVisible());
        QCOMPARE(window.result(), int(QDialog::Accepted));
    }

    void cancelIsDeliberateAndOneShot()
    {
        InstallerWindow window(UiOperation::Install, fakeDestination, {}, {}, true);
        QSignalSpy cancelled(&window, &InstallerWindow::cancelRequested);
        auto* primary = find<QPushButton>(window, "deepFreezeInstallerPrimary");
        auto* cancel = find<QPushButton>(window, "deepFreezeInstallerCancel");
        QVERIFY(primary && cancel);
        window.show();
        QTRY_VERIFY(primary->isVisible());
        QTest::mouseClick(primary, Qt::LeftButton);
        window.setProgress(UiPhase::Stage, 1, 0, true);
        QVERIFY(cancel->isEnabled());
        QVERIFY(!window.close()); // Actual QWidget close route, not a direct private-slot call.
        QCOMPARE(cancelled.size(), 1);
        QVERIFY(window.isVisible());
        QVERIFY(!cancel->isEnabled());
        QTest::keyClick(&window, Qt::Key_Escape);
        QVERIFY(!window.close());
        QCOMPARE(cancelled.size(), 1);
        window.setResult(UiResult::Cancelled);
        QTRY_VERIFY(primary->isVisible());
        QTest::mouseClick(primary, Qt::LeftButton);
        QTRY_VERIFY(!window.isVisible());
        QCOMPARE(window.result(), int(QDialog::Rejected));
    }

    void blockedDoesNotInventSuccess()
    {
        InstallerWindow window(UiOperation::Install, fakeDestination, {}, {}, false);
        QSignalSpy operations(&window, &InstallerWindow::operationRequested);
        auto* language = find<QComboBox>(window, "deepFreezeInstallerLocale");
        auto* primary = find<QPushButton>(window, "deepFreezeInstallerPrimary");
        auto* title = find<QLabel>(window, "deepFreezeInstallerResultTitle");
        auto* detail = find<QLabel>(window, "deepFreezeInstallerResult");
        QVERIFY(language && primary && title && detail);
        language->setCurrentIndex(1);
        window.show();
        QTRY_VERIFY(primary->isVisible());
        window.setResult(UiResult::Success);
        QVERIFY(!title->isVisible());
        window.setResult(UiResult::InvalidPayload);
        QTRY_VERIFY(title->isVisible());
        QCOMPARE(title->text(), QStringLiteral("Не удалось проверить комплект"));
        QCOMPARE(detail->textFormat(), Qt::PlainText);
        QVERIFY(!detail->text().contains(fakeDestination));
        QTest::mouseClick(primary, Qt::LeftButton);
        QCOMPARE(operations.size(), 0);
        QTRY_VERIFY(!window.isVisible());
    }

    void recoveryIsStandalone_data()
    {
        QTest::addColumn<bool>("succeed");
        QTest::newRow("receipt") << true;
        QTest::newRow("ambiguous") << false;
    }

    void recoveryIsStandalone()
    {
        QFETCH(bool, succeed);
        InstallerWindow window(UiOperation::Recover, fakeDestination, QStringLiteral("12.0.0"), QStringLiteral("99.0.0"), true);
        QSignalSpy operations(&window, &InstallerWindow::operationRequested);
        QSignalSpy cancelled(&window, &InstallerWindow::cancelRequested);
        auto* language = find<QComboBox>(window, "deepFreezeInstallerLocale");
        auto* primary = find<QPushButton>(window, "deepFreezeInstallerPrimary");
        auto* cancel = find<QPushButton>(window, "deepFreezeInstallerCancel");
        auto* stage = find<QLabel>(window, "deepFreezeInstallerStage");
        auto* versions = find<QLabel>(window, "deepFreezeInstallerVersions");
        auto* title = find<QLabel>(window, "deepFreezeInstallerResultTitle");
        auto* detail = find<QLabel>(window, "deepFreezeInstallerResult");
        QVERIFY(language && primary && cancel && stage && versions && title && detail);
        language->setCurrentIndex(0);
        window.show();
        QTRY_VERIFY(primary->isVisible());
        QVERIFY(!versions->text().contains(QStringLiteral("99.0.0")));
        {
            ConfirmationResponder decline(window, false, true);
            QTest::mouseClick(primary, Qt::LeftButton);
            QVERIFY(decline.seen && decline.defaultIsCancel && decline.actionFound);
            QCOMPARE(operations.size(), 0);
        }
        {
            ConfirmationResponder recover(window, true, true);
            QTest::mouseClick(primary, Qt::LeftButton);
            QVERIFY(recover.seen && recover.defaultIsCancel && recover.actionFound);
        }
        QCOMPARE(operations.size(), 1);
        QCOMPARE(operations.at(0).at(0).value<UiOperation>(), UiOperation::Recover);
        QVERIFY(stage->text().contains(QStringLiteral("Recovering")));
        QVERIFY(!cancel->isEnabled());
        window.setProgress(UiPhase::Verify, 3, 5, true);
        window.setProgress(UiPhase::Stage, 4, 5, true);
        QVERIFY(stage->text().contains(QStringLiteral("Recovering")));
        QVERIFY(!cancel->isEnabled());
        QTest::keyClick(&window, Qt::Key_Escape);
        QVERIFY(!window.close());
        QCOMPARE(cancelled.size(), 0);
        window.setProgress(UiPhase::Done, 0, 0, false);
        QVERIFY(!title->isVisible());

        window.setResult(succeed ? UiResult::Success : UiResult::RecoveryRequired);
        QTRY_VERIFY(title->isVisible());
        if (succeed) {
            QCOMPARE(title->text(), QStringLiteral("Recovery complete"));
            QVERIFY(detail->text().contains(QStringLiteral("reopen Setup")));
        } else {
            QCOMPARE(title->text(), QStringLiteral("Setup needs attention"));
            QVERIFY(detail->text().contains(QStringLiteral("do not delete files by hand")));
            window.setResult(UiResult::Success);
            QCOMPARE(title->text(), QStringLiteral("Setup needs attention"));
        }
        QVERIFY(primary->text().contains(QStringLiteral("Close")));
        QTest::mouseClick(primary, Qt::LeftButton);
        QTRY_VERIFY(!window.isVisible());
        QCOMPARE(operations.size(), 1);
    }

    void uninstallNeedsExactConfirmation()
    {
        InstallerWindow window(UiOperation::Uninstall, fakeDestination, QStringLiteral("12.0.0"), {}, true);
        QSignalSpy operations(&window, &InstallerWindow::operationRequested);
        auto* primary = find<QPushButton>(window, "deepFreezeInstallerPrimary");
        QVERIFY(primary);
        window.show();
        QTRY_VERIFY(primary->isVisible());
        {
            ConfirmationResponder cancel(window, false);
            QTest::mouseClick(primary, Qt::LeftButton);
            QVERIFY(cancel.seen && cancel.defaultIsCancel && cancel.actionFound);
            QCOMPARE(operations.size(), 0);
            QVERIFY(primary->isVisible());
        }
        {
            ConfirmationResponder remove(window, true);
            QTest::mouseClick(primary, Qt::LeftButton);
            QVERIFY(remove.seen && remove.defaultIsCancel && remove.actionFound);
            QCOMPARE(operations.size(), 1);
            QCOMPARE(operations.at(0).at(0).value<UiOperation>(), UiOperation::Uninstall);
            QVERIFY(!primary->isVisible());
        }
        window.setResult(UiResult::Success);
        QTRY_VERIFY(primary->isVisible());
        QTest::mouseClick(primary, Qt::LeftButton);
        QTRY_VERIFY(!window.isVisible());
    }
};

QTEST_MAIN(InstallerWindowSmoke)
#include "InstallerWindowSmoke.moc"

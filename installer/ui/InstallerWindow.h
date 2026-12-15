// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDialog>
#include <QMetaType>
#include <QString>

class QCheckBox;
class QCloseEvent;
class QComboBox;
class QEvent;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QStackedWidget;

namespace DeepFreezeInstaller {

// The controller maps its own enum to this presentation-only contract.
enum class UiOperation { Install, Upgrade, Uninstall, Recover };
enum class UiPhase { Verify, Stage, Commit, Done };
enum class UiResult { Success, Cancelled, AlreadyCurrent, Conflict, InvalidPayload, Busy, IoError, RecoveryRequired };

class InstallerWindow final : public QDialog {
    Q_OBJECT

public:
    explicit InstallerWindow(UiOperation operation,
                             const QString& destination,
                             const QString& currentVersion,
                             const QString& packageVersion,
                             bool canStart,
                             QWidget* parent = nullptr);

    void setProgress(UiPhase phase, quint64 done, quint64 total, bool cancelAllowed);
    void setResult(UiResult result);
    void reject() override;

signals:
    void operationRequested(DeepFreezeInstaller::UiOperation operation);
    void cancelRequested();

protected:
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    enum class Page { Ready, Running, Result };

    QString text(const char* english, const char* russian) const;
    QString operationLabel() const;
    void updateTheme();
    void updateText();
    void activatePrimary();
    void requestCancellation();
    bool confirmRemoval();
    bool confirmRecovery();

    const UiOperation m_operation;
    const QString m_currentVersion;
    const QString m_packageVersion;
    const bool m_canStart;

    Page m_page = Page::Ready;
    UiPhase m_phase = UiPhase::Verify;
    UiResult m_result = UiResult::IoError;
    bool m_russian = false;
    bool m_preferSystemColors = false;
    bool m_canCancel = false;
    bool m_cancelRequested = false;

    QWidget* m_aurora = nullptr;
    QLabel* m_brand = nullptr;
    QLabel* m_heading = nullptr;
    QLabel* m_intro = nullptr;
    QLabel* m_targetLabel = nullptr;
    QLineEdit* m_target = nullptr;
    QLabel* m_versions = nullptr;
    QLabel* m_dataNote = nullptr;
    QLabel* m_stage = nullptr;
    QLabel* m_resultTitle = nullptr;
    QLabel* m_resultBody = nullptr;
    QProgressBar* m_progress = nullptr;
    QComboBox* m_locale = nullptr;
    QCheckBox* m_systemColors = nullptr;
    QStackedWidget* m_pages = nullptr;
    QPushButton* m_primary = nullptr;
    QPushButton* m_cancel = nullptr;
};

}  // namespace DeepFreezeInstaller

Q_DECLARE_METATYPE(DeepFreezeInstaller::UiOperation)

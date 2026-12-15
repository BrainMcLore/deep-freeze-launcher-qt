// SPDX-License-Identifier: GPL-3.0-only
#include "InstallerWindow.h"

#include <algorithm>
#include <utility>

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QSignalBlocker>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStringList>
#include <QVBoxLayout>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace DeepFreezeInstaller {
namespace {

class Aurora final : public QWidget {
public:
    explicit Aurora(QWidget* parent) : QWidget(parent) { setObjectName("deepFreezeInstallerAurora"); }
    void setDecorative(bool enabled)
    {
        m_decorative = enabled;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        if (!m_decorative) {
            p.fillRect(rect(), palette().window());
            return;
        }

        p.setRenderHint(QPainter::Antialiasing);
        const qreal w = width();
        const qreal h = height();
        QLinearGradient night(0, 0, w, h);
        night.setColorAt(0, QColor("#101820"));
        night.setColorAt(1, QColor("#1C344B"));
        p.fillRect(rect(), night);

        // Original procedural illustration; decorative only, with no asset or network dependency.
        for (int i = 0; i < 21; ++i) {
            const qreal x = w * (0.50 + ((i * 43) % 97) / 205.0);
            const qreal y = h * (0.08 + ((i * 29) % 67) / 112.0);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(192, 228, 245, 100 + (i % 3) * 32));
            const qreal radius = i % 4 == 0 ? 1.15 : 0.60;
            p.drawEllipse(QPointF(x, y), radius, radius);
        }

        QLinearGradient ribbon(w * 0.41, h, w, 0);
        ribbon.setColorAt(0.0, QColor(101, 214, 223, 0));
        ribbon.setColorAt(0.49, QColor(78, 196, 176, 138));
        ribbon.setColorAt(0.78, QColor(132, 218, 228, 175));
        ribbon.setColorAt(1.0, QColor(139, 158, 232, 24));
        for (int band = 0; band < 6; ++band) {
            const qreal offset = band * h * 0.036;
            QPainterPath arc;
            arc.moveTo(w * 0.43, h * 0.75 + offset);
            arc.cubicTo(w * 0.60, h * 0.37 + offset, w * 0.66, h * 0.17 + offset, w * 0.79, h * 0.26 + offset);
            arc.cubicTo(w * 0.87, h * 0.30 + offset, w * 0.94, h * 0.31 + offset, w * 1.01, h * 0.04 + offset);
            p.setPen(QPen(QBrush(ribbon), 1.8 + band * 0.55, Qt::SolidLine, Qt::RoundCap));
            p.drawPath(arc);
        }

        const QPolygonF distantRidge(QList<QPointF>{{0.40 * w, h}, {0.54 * w, 0.84 * h}, {0.64 * w, 0.76 * h},
                                          {0.69 * w, 0.53 * h}, {0.75 * w, 0.73 * h}, {0.80 * w, 0.62 * h},
                                          {0.84 * w, 0.72 * h}, {0.91 * w, 0.53 * h}, {w, 0.83 * h}, {w, h}});
        const QPolygonF foregroundRidge(QList<QPointF>{{0.37 * w, h}, {0.54 * w, 0.90 * h}, {0.63 * w, 0.82 * h},
                                           {0.75 * w, 0.94 * h}, {0.87 * w, 0.80 * h}, {0.94 * w, 0.76 * h},
                                           {w, 0.88 * h}, {w, h}});
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#21394B"));
        p.drawPolygon(distantRidge);
        p.setBrush(QColor("#101D2A"));
        p.drawPolygon(foregroundRidge);

        QLinearGradient scrim(0, 0, w, 0);
        scrim.setColorAt(0.0, QColor(16, 24, 32, 255));
        scrim.setColorAt(0.48, QColor(16, 24, 32, 240));
        scrim.setColorAt(0.72, QColor(16, 24, 32, 122));
        scrim.setColorAt(1.0, QColor(16, 24, 32, 20));
        p.fillRect(rect(), scrim);
    }

private:
    bool m_decorative = true;
};

bool windowsHighContrast()
{
#ifdef Q_OS_WIN
    HIGHCONTRASTW info{};
    info.cbSize = static_cast<UINT>(sizeof(info));
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, info.cbSize, &info, 0)
        && (info.dwFlags & HCF_HIGHCONTRASTON) != 0;
#else
    return false;
#endif
}

QLabel* label(QWidget* parent, const char* name, bool wrap = true)
{
    auto* out = new QLabel(parent);
    out->setObjectName(QString::fromLatin1(name));
    out->setTextFormat(Qt::PlainText);
    out->setWordWrap(wrap);
    out->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    return out;
}

void emphasize(QLabel* label, qreal scale)
{
    auto font = label->font();
    if (font.pointSizeF() > 0) {
        font.setPointSizeF(font.pointSizeF() * scale);
    } else {
        font.setPixelSize(std::max(1, qRound(QFontMetrics(font).height() * scale)));
    }
    font.setBold(true);
    label->setFont(font);
}

QString safeVersion(const QString& value)
{
    if (value.isEmpty() || value.size() > 40)
        return {};
    for (const auto c : value) {
        const auto n = c.unicode();
        if (!((n >= '0' && n <= '9') || (n >= 'a' && n <= 'z') || (n >= 'A' && n <= 'Z')
              || n == '.' || n == '-' || n == '+'))
            return {};
    }
    return value;
}

const QString darkStyle = QString::fromLatin1(R"QSS(
#deepFreezeInstaller { background: #101820; color: #EAF2F6; }
#deepFreezeInstaller QLabel, #deepFreezeInstaller QCheckBox { color: #EAF2F6; }
#deepFreezeInstaller QLabel#deepFreezeInstallerBrand { color: #65D6DF; }
#deepFreezeInstaller QLabel#deepFreezeInstallerVersions, #deepFreezeInstaller QLabel#deepFreezeInstallerDataNote { color: #AFC4D0; }
#deepFreezeInstaller QWidget#deepFreezeInstallerReadyPage,
#deepFreezeInstaller QWidget#deepFreezeInstallerRunningPage,
#deepFreezeInstaller QWidget#deepFreezeInstallerResultPage { background: #18242F; }
#deepFreezeInstaller QScrollArea { border: 1px solid #526A7A; border-radius: 8px; background: #18242F; }
#deepFreezeInstaller QLineEdit, #deepFreezeInstaller QComboBox, #deepFreezeInstaller QPushButton {
    color: #EAF2F6; background: #233443; border: 2px solid #526A7A; border-radius: 6px; padding: 5px 9px;
}
#deepFreezeInstaller QComboBox QAbstractItemView { color: #EAF2F6; background: #18242F; selection-color: #101820; selection-background-color: #65D6DF; }
#deepFreezeInstaller QPushButton:hover { background: #304757; }
#deepFreezeInstaller QPushButton#deepFreezeInstallerPrimary { color: #101820; background: #65D6DF; border-color: #65D6DF; font-weight: bold; }
#deepFreezeInstaller QPushButton#deepFreezeInstallerPrimary:hover { background: #9CEDF1; }
#deepFreezeInstaller QPushButton#deepFreezeInstallerPrimary:focus { border-color: #FFFFFF; }
#deepFreezeInstaller QLineEdit:focus, #deepFreezeInstaller QComboBox:focus,
#deepFreezeInstaller QPushButton:focus, #deepFreezeInstaller QCheckBox:focus { outline: none; border: 2px solid #65D6DF; }
#deepFreezeInstaller QPushButton:disabled { color: #AFC4D0; background: #18242F; border-color: #526A7A; }
#deepFreezeInstaller QProgressBar { color: #EAF2F6; background: #101820; border: 1px solid #526A7A; border-radius: 5px; text-align: center; }
#deepFreezeInstaller QProgressBar::chunk { background: #28707E; }
)QSS");
}  // namespace

InstallerWindow::InstallerWindow(UiOperation operation,
                                 const QString& destination,
                                 const QString& currentVersion,
                                 const QString& packageVersion,
                                 bool canStart,
                                 QWidget* parent)
    : QDialog(parent), m_operation(operation), m_currentVersion(safeVersion(currentVersion)),
      m_packageVersion(safeVersion(packageVersion)), m_canStart(canStart && !destination.trimmed().isEmpty()),
      m_russian(QLocale().language() == QLocale::Russian)
{
    setObjectName("deepFreezeInstaller");
    setSizeGripEnabled(true);
    auto* main = new QVBoxLayout(this);
    main->setContentsMargins(16, 16, 16, 14);
    main->setSpacing(10);

    auto* aurora = new Aurora(this);
    m_aurora = aurora;
    auto* header = new QVBoxLayout(aurora);
    header->setContentsMargins(14, 8, 14, 10);
    header->setSpacing(3);
    m_brand = label(aurora, "deepFreezeInstallerBrand");
    m_brand->setText(QStringLiteral("DEEP FREEZE"));
    emphasize(m_brand, 0.96);
    m_heading = label(aurora, "deepFreezeInstallerHeading");
    emphasize(m_heading, 1.48);
    header->addWidget(m_brand);
    header->addWidget(m_heading);
    main->addWidget(aurora);

    auto* preferences = new QHBoxLayout();
    m_locale = new QComboBox(this);
    m_locale->setObjectName("deepFreezeInstallerLocale");
    m_locale->addItem(QStringLiteral("English"));
    m_locale->addItem(QStringLiteral("Русский"));
    m_locale->setCurrentIndex(m_russian ? 1 : 0);
    m_systemColors = new QCheckBox(this);
    m_systemColors->setObjectName("deepFreezeInstallerSystemColors");
    preferences->addWidget(m_locale);
    preferences->addWidget(m_systemColors);
    preferences->addStretch();
    main->addLayout(preferences);

    auto* scroll = new QScrollArea(this);
    scroll->setObjectName("deepFreezeInstallerBody");
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_pages = new QStackedWidget(scroll);
    m_pages->setObjectName("deepFreezeInstallerPages");
    scroll->setWidget(m_pages);
    main->addWidget(scroll, 1);

    auto addPage = [this](const char* name) {
        auto* page = new QWidget(m_pages);
        page->setObjectName(QString::fromLatin1(name));
        auto* column = new QVBoxLayout(page);
        column->setContentsMargins(15, 13, 15, 13);
        column->setSpacing(8);
        m_pages->addWidget(page);
        return std::pair{page, column};
    };
    {
        const auto [page, column] = addPage("deepFreezeInstallerReadyPage");
        m_intro = label(page, "deepFreezeInstallerIntro");
        m_targetLabel = label(page, "deepFreezeInstallerTargetLabel");
        m_target = new QLineEdit(page);
        m_target->setObjectName("deepFreezeInstallerTarget");
        m_target->setReadOnly(true);
        m_target->setLayoutDirection(Qt::LeftToRight);
        m_target->setText(destination);
        m_target->setCursorPosition(0);
        m_targetLabel->setBuddy(m_target);
        m_versions = label(page, "deepFreezeInstallerVersions");
        m_dataNote = label(page, "deepFreezeInstallerDataNote");
        column->addWidget(m_intro);
        column->addWidget(m_targetLabel);
        column->addWidget(m_target);
        column->addWidget(m_versions);
        column->addWidget(m_dataNote);
        column->addStretch();
    }
    {
        const auto [page, column] = addPage("deepFreezeInstallerRunningPage");
        m_stage = label(page, "deepFreezeInstallerStage");
        emphasize(m_stage, 1.16);
        m_progress = new QProgressBar(page);
        m_progress->setObjectName("deepFreezeInstallerProgress");
        m_progress->setRange(0, 0);
        m_progress->setTextVisible(false);
        column->addWidget(m_stage);
        column->addWidget(m_progress);
        column->addStretch();
    }
    {
        const auto [page, column] = addPage("deepFreezeInstallerResultPage");
        m_resultTitle = label(page, "deepFreezeInstallerResultTitle");
        emphasize(m_resultTitle, 1.20);
        m_resultBody = label(page, "deepFreezeInstallerResult");
        column->addWidget(m_resultTitle);
        column->addWidget(m_resultBody);
        column->addStretch();
    }

    auto* footer = new QHBoxLayout();
    footer->addStretch();
    m_cancel = new QPushButton(this);
    m_cancel->setObjectName("deepFreezeInstallerCancel");
    m_cancel->setAutoDefault(false);
    m_primary = new QPushButton(this);
    m_primary->setObjectName("deepFreezeInstallerPrimary");
    m_primary->setAutoDefault(false);
    footer->addWidget(m_cancel);
    footer->addWidget(m_primary);
    main->addLayout(footer);

    connect(m_locale, &QComboBox::currentIndexChanged, this, [this](int index) {
        m_russian = index == 1;
        updateText();
        updateTheme();
    });
    connect(m_systemColors, &QCheckBox::toggled, this, [this](bool enabled) {
        m_preferSystemColors = enabled;
        updateTheme();
    });
    connect(m_primary, &QPushButton::clicked, this, &InstallerWindow::activatePrimary);
    connect(m_cancel, &QPushButton::clicked, this, &InstallerWindow::reject);

    setTabOrder(m_locale, m_systemColors);
    setTabOrder(m_systemColors, m_target);
    setTabOrder(m_target, m_cancel);
    setTabOrder(m_cancel, m_primary);
    m_locale->setFocus();

    updateText();
    updateTheme();
    const auto* screen = parent ? parent->screen() : QGuiApplication::primaryScreen();
    const auto room = screen ? screen->availableGeometry().size() - QSize(36, 36) : QSize(700, 500);
    resize(QSize(670, 452).boundedTo(room.expandedTo(QSize(280, 220))));
}

QString InstallerWindow::text(const char* english, const char* russian) const
{
    return QString::fromUtf8(m_russian ? russian : english);
}

QString InstallerWindow::operationLabel() const
{
    switch (m_operation) {
        case UiOperation::Recover: return text("Recovery", "Восстановление");
        case UiOperation::Upgrade: return text("Upgrade", "Обновление");
        case UiOperation::Uninstall: return text("Uninstall", "Удаление");
        case UiOperation::Install: return text("Install", "Установка");
    }
    return {};
}

void InstallerWindow::updateTheme()
{
    const bool forced = windowsHighContrast();
    const bool system = forced || m_preferSystemColors;
    if (m_systemColors) {
        const QSignalBlocker block(m_systemColors);
        m_systemColors->setEnabled(!forced);
        m_systemColors->setChecked(system);
        m_systemColors->setToolTip(forced
            ? text("Windows high contrast is active.", "В Windows включена высокая контрастность.")
            : QString());
    }
    const QString style = system ? QString() : darkStyle;
    if (styleSheet() != style)
        setStyleSheet(style);
    if (m_aurora)
        static_cast<Aurora*>(m_aurora)->setDecorative(!system);
}

void InstallerWindow::changeEvent(QEvent* event)
{
    QDialog::changeEvent(event);
    if (event->type() == QEvent::ApplicationPaletteChange)
        updateTheme();
}

void InstallerWindow::updateText()
{
    const auto heading = text("%1 · Deep Freeze", "%1 · Deep Freeze").arg(operationLabel());
    setWindowTitle(heading);
    setAccessibleName(heading);
    m_heading->setText(heading);
    m_locale->setAccessibleName(text("Installer language", "Язык установщика"));
    m_systemColors->setText(text("Use &system colors", "Использовать &системные цвета"));
    m_targetLabel->setText(text("Application &folder", "&Папка приложения"));
    m_target->setAccessibleName(m_targetLabel->text().remove(u'&'));
    m_target->setAccessibleDescription(text("Read-only location for the current Windows user.", "Путь установки для текущего пользователя Windows. Только чтение."));
    m_target->setPlaceholderText(text("Unavailable", "Недоступна"));
    QStringList versions;
    if (!m_currentVersion.isEmpty())
        versions << text("Installed: %1", "Установлена: %1").arg(m_currentVersion);
    const bool recovering = m_operation == UiOperation::Recover;
    if (!m_packageVersion.isEmpty() && m_operation != UiOperation::Uninstall && !recovering)
        versions << text("Package: %1", "В комплекте: %1").arg(m_packageVersion);
    m_versions->setText(versions.join(QStringLiteral("   ·   ")));
    m_versions->setVisible(!versions.isEmpty());

    m_dataNote->setText(recovering
        ? text("No new installation, update or removal will start.", "Новая установка, обновление или удаление не начнутся.")
        : m_operation == UiOperation::Uninstall
        ? text("Saved worlds, instances and launcher settings will be kept.", "Миры, сборки и настройки лаунчера останутся.")
        : text("Setup is for the current Windows user. It does not import data from Prism Launcher.",
               "Установка для текущего пользователя Windows. Данные из Prism Launcher не импортируются."));
    m_intro->setText(!m_canStart
        ? text("This operation cannot start safely.", "Нельзя безопасно начать эту операцию.")
        : recovering
            ? text("Setup found an interrupted operation. Recovery will finish or roll back only that operation.",
                   "Обнаружена прерванная операция. Восстановление завершит или отменит только её.")
        : m_operation == UiOperation::Uninstall
            ? text("Remove the Deep Freeze application and its local protected sign-in store.",
                   "Удалите приложение Deep Freeze и его локальное защищённое хранилище входа.")
            : m_operation == UiOperation::Upgrade
                ? text("Update the application from this installer. Existing launcher data stays in place.",
                       "Обновите приложение из этого комплекта. Данные лаунчера останутся на месте.")
                : text("Install Deep Freeze from this local package.", "Установите Deep Freeze из этого локального комплекта."));

    const bool waitingForCancellation = m_cancelRequested && m_page == Page::Running
        && (m_phase == UiPhase::Verify || m_phase == UiPhase::Stage);
    m_cancel->setText(waitingForCancellation ? text("Stopping…", "Отмена…") : text("&Cancel", "&Отмена"));
    m_cancel->setVisible(m_page == Page::Running || (m_page == Page::Ready && m_canStart));
    m_cancel->setEnabled(m_page == Page::Ready || (m_canCancel && !m_cancelRequested));
    m_primary->setVisible(m_page != Page::Running);
    if (m_page == Page::Ready) {
        if (!m_canStart)
            m_primary->setText(text("&Close", "&Закрыть"));
        else if (recovering)
            m_primary->setText(text("&Recover…", "&Восстановить…"));
        else if (m_operation == UiOperation::Uninstall)
            m_primary->setText(text("&Remove…", "&Удалить…"));
        else if (m_operation == UiOperation::Upgrade)
            m_primary->setText(text("&Update", "&Обновить"));
        else
            m_primary->setText(text("&Install", "&Установить"));
        return;
    }
    if (m_page == Page::Running) {
        QString stage;
        if (waitingForCancellation)
            stage = text("Cancellation requested. Wait for setup to finish cleanup.",
                         "Запрошена отмена. Дождитесь завершения очистки.");
        else switch (m_phase) {
            case UiPhase::Verify: stage = text("Checking the package and destination…", "Проверяем комплект и место установки…"); break;
            case UiPhase::Stage: stage = text("Preparing changes…", "Подготавливаем изменения…"); break;
            case UiPhase::Commit:
                stage = recovering
                    ? text("Recovering the interrupted operation. Do not close this window.",
                           "Восстанавливаем прерванную операцию. Не закрывайте окно.")
                    : text("Applying changes. Do not close this window.", "Применяем изменения. Не закрывайте окно.");
                break;
            case UiPhase::Done: stage = text("Waiting for the final result…", "Ожидаем окончательный результат…"); break;
        }
        m_stage->setText(stage);
        m_progress->setAccessibleName(stage);
        return;
    }

    m_primary->setText(text("&Close", "&Закрыть"));
    QString title;
    QString detail;
    switch (m_result) {
        case UiResult::Success:
            if (recovering) {
                title = text("Recovery complete", "Восстановление завершено");
                detail = text("Close and reopen Setup to check the installation and choose an action.",
                              "Закройте и снова откройте установщик, чтобы проверить установку и выбрать действие.");
            } else if (m_operation == UiOperation::Uninstall) {
                title = text("Deep Freeze was removed", "Deep Freeze удалён");
                detail = text("The application files and its local protected sign-in store (if present) were removed. Worlds, instances and settings were kept.",
                              "Файлы программы и её локальное защищённое хранилище входа (если оно было) удалены. Миры, сборки и настройки сохранены.");
            } else {
                title = m_operation == UiOperation::Upgrade
                    ? text("Deep Freeze was updated", "Deep Freeze обновлён")
                    : text("Deep Freeze was installed", "Deep Freeze установлен");
                detail = text("Setup is complete. The launcher was not opened.", "Установка завершена. Лаунчер не запускался.");
            }
            break;
        case UiResult::AlreadyCurrent:
            title = text("Already up to date", "Уже установлена эта версия");
            detail = text("No changes were needed.", "Изменения не потребовались.");
            break;
        case UiResult::Cancelled:
            title = text("Setup was cancelled", "Операция отменена");
            detail = text("You can close this window.", "Можно закрыть это окно.");
            break;
        case UiResult::Conflict:
            title = text("The destination is not safe to use", "Нельзя использовать эту папку");
            detail = text("Setup did not replace an unrecognized installation or unrelated files.",
                          "Установщик не заменил неизвестную установку или посторонние файлы.");
            break;
        case UiResult::InvalidPayload:
            title = text("The package could not be verified", "Не удалось проверить комплект");
            detail = text("Use a complete copy of the Deep Freeze installer.", "Используйте полную копию установщика Deep Freeze.");
            break;
        case UiResult::Busy:
            title = text("Deep Freeze or setup is busy", "Deep Freeze или установщик занят");
            detail = text("Close Deep Freeze and any other setup windows, then try again.",
                          "Закройте Deep Freeze и другие окна установки, затем попробуйте ещё раз.");
            break;
        case UiResult::RecoveryRequired:
            title = text("Setup needs attention", "Установка требует проверки");
            detail = text("Setup could not verify the final state. Close this window and do not delete files by hand.",
                          "Не удалось подтвердить итог операции. Закройте это окно и не удаляйте файлы вручную.");
            break;
        case UiResult::IoError:
            title = text("Setup could not finish", "Не удалось завершить операцию");
            detail = text("Check available disk space and that your Windows account can use the installation folder.",
                          "Проверьте свободное место и доступ к папке установки для своей учётной записи Windows.");
            break;
    }
    m_resultTitle->setText(title);
    m_resultBody->setText(detail);
}

bool InstallerWindow::confirmRemoval()
{
    QMessageBox confirm(this);
    confirm.setObjectName("deepFreezeInstallerRemoveConfirmation");
    confirm.setWindowTitle(text("Remove Deep Freeze?", "Удалить Deep Freeze?"));
    confirm.setTextFormat(Qt::PlainText);
    confirm.setIcon(QMessageBox::Question);
    confirm.setText(text("Remove the Deep Freeze application files and its local protected sign-in store?",
                         "Удалить файлы программы и локальное защищённое хранилище входа Deep Freeze?"));
    confirm.setInformativeText(text("Worlds, instances and launcher settings will be kept.",
                                    "Миры, сборки и настройки лаунчера останутся."));
    auto* remove = confirm.addButton(text("&Remove", "&Удалить"), QMessageBox::DestructiveRole);
    auto* cancel = confirm.addButton(text("&Cancel", "&Отмена"), QMessageBox::RejectRole);
    confirm.setDefaultButton(cancel);
    confirm.setEscapeButton(cancel);
    confirm.exec();
    return confirm.clickedButton() == remove;
}

bool InstallerWindow::confirmRecovery()
{
    QMessageBox confirm(this);
    confirm.setObjectName("deepFreezeInstallerRecoveryConfirmation");
    confirm.setWindowTitle(text("Recover the interrupted operation?", "Восстановить прерванную операцию?"));
    confirm.setTextFormat(Qt::PlainText);
    confirm.setIcon(QMessageBox::Question);
    confirm.setText(text("Recovery may finish or roll back the interrupted operation.",
                         "Восстановление может завершить или отменить прерванную операцию."));
    confirm.setInformativeText(text("No new installation, update or removal will start.",
                                    "Новая установка, обновление или удаление не начнутся."));
    auto* recover = confirm.addButton(text("&Recover", "&Восстановить"), QMessageBox::ActionRole);
    auto* cancel = confirm.addButton(text("&Cancel", "&Отмена"), QMessageBox::RejectRole);
    confirm.setDefaultButton(cancel);
    confirm.setEscapeButton(cancel);
    confirm.exec();
    return confirm.clickedButton() == recover;
}

void InstallerWindow::activatePrimary()
{
    if (m_page == Page::Result) {
        done(m_result == UiResult::Success || m_result == UiResult::AlreadyCurrent ? QDialog::Accepted : QDialog::Rejected);
        return;
    }
    if (m_page != Page::Ready)
        return;
    if (!m_canStart) {
        QDialog::reject();
        return;
    }
    if ((m_operation == UiOperation::Uninstall && !confirmRemoval())
        || (m_operation == UiOperation::Recover && !confirmRecovery()))
        return;

    m_page = Page::Running;
    m_pages->setCurrentIndex(1);
    setProgress(m_operation == UiOperation::Recover ? UiPhase::Commit : UiPhase::Verify, 0, 0, false);
    emit operationRequested(m_operation);
}

void InstallerWindow::setProgress(UiPhase phase, quint64 done, quint64 total, bool cancelAllowed)
{
    const bool recovering = m_operation == UiOperation::Recover;
    if (m_page != Page::Running || static_cast<int>(phase) < static_cast<int>(m_phase)
        || (recovering && phase != UiPhase::Commit && phase != UiPhase::Done))
        return;
    m_phase = phase;
    m_canCancel = !recovering && cancelAllowed && (phase == UiPhase::Verify || phase == UiPhase::Stage);
    if (total == 0 || done > total) {
        m_progress->setRange(0, 0);
        m_progress->setTextVisible(false);
    } else {
        m_progress->setRange(0, 100);
        m_progress->setValue(static_cast<int>((static_cast<long double>(done) / total) * 100));
        m_progress->setTextVisible(true);
    }
    updateText();
}

void InstallerWindow::setResult(UiResult result)
{
    if (m_page == Page::Result || (m_page == Page::Ready
        && (m_canStart || result == UiResult::Success || result == UiResult::Cancelled)))
        return;
    if (m_operation == UiOperation::Recover && (result == UiResult::Cancelled || result == UiResult::AlreadyCurrent))
        result = UiResult::RecoveryRequired;
    m_result = result;
    m_page = Page::Result;
    m_canCancel = false;
    m_pages->setCurrentIndex(2);
    updateText();
    m_primary->setFocus(Qt::OtherFocusReason);
}

void InstallerWindow::requestCancellation()
{
    if (m_page != Page::Running || !m_canCancel || m_cancelRequested)
        return;
    m_cancelRequested = true;
    updateText();
    emit cancelRequested();
}

void InstallerWindow::reject()
{
    if (m_page == Page::Running) {
        requestCancellation();
        return;
    }
    QDialog::reject();
}

void InstallerWindow::closeEvent(QCloseEvent* event)
{
    if (m_page == Page::Running) {
        requestCancellation();
        event->ignore();
        return;
    }
    QDialog::closeEvent(event);
}

}  // namespace DeepFreezeInstaller

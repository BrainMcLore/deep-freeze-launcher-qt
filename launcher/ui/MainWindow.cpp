// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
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
 *      Authors: Andrew Okin
 *               Peterix
 *               Orochimarufan <orochimarufan.x3@gmail.com>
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

#include "Application.h"
#include "BuildConfig.h"
#include "FileSystem.h"

#include "MainWindow.h"
#include "ui_MainWindow.h"
#include "ui/DeepFreezeArt.h"
#include "settings/Setting.h"
#include "minecraft/Component.h"

#include <QDir>
#include <QFileInfo>
#include <QUrl>
#include <QUrlQuery>
#include <QVariant>

#include <QAction>
#include <QActionGroup>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QPlainTextEdit>
#include <QTabWidget>
#include <QApplication>
#include <QButtonGroup>
#include <QComboBox>
#include <QGridLayout>
#include <QLineEdit>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <QScreen>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QStyle>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QProgressDialog>
#include <QShortcut>
#include <QStatusBar>
#include <QTextEdit>
#include <QToolBar>
#include <QToolButton>
#include <QWidget>
#include <QWidgetAction>
#include <algorithm>
#include <memory>
#include <utility>

#include <BaseInstance.h>
#include <BuildConfig.h>
#include <DesktopServices.h>
#include <InstanceList.h>
#include <MMCZip.h>
#include <icons/IconList.h>
#include <java/JavaInstallList.h>
#include <java/JavaUtils.h>
#include <launch/LaunchTask.h>
#include <minecraft/MinecraftInstance.h>
#include <minecraft/auth/AccountList.h>
#include <net/ApiRequest.h>
#include <net/NetJob.h>
#include <news/NewsChecker.h>
#include <tools/BaseProfiler.h>
#include <updater/ExternalUpdater.h>
#include "InstanceWindow.h"

#include "ui/dialogs/AboutDialog.h"
#include "ui/dialogs/CopyInstanceDialog.h"
#include "ui/dialogs/CreateShortcutDialog.h"
#include "ui/dialogs/CustomMessageBox.h"
#include "ui/dialogs/ExportInstanceDialog.h"
#include "ui/dialogs/ExportPackDialog.h"
#include "ui/dialogs/IconPickerDialog.h"
#include "ui/dialogs/ImportResourceDialog.h"
#include "ui/dialogs/NewInstanceDialog.h"
#include "ui/dialogs/MSALoginDialog.h"
#include "ui/dialogs/NewsDialog.h"
#include "ui/dialogs/ProgressDialog.h"
#include "ui/dialogs/skins/SkinManageDialog.h"
#include "ui/instanceview/InstanceDelegate.h"
#include "ui/instanceview/InstanceProxyModel.h"
#include "ui/instanceview/InstanceView.h"
#include "ui/themes/ITheme.h"
#include "ui/themes/ThemeManager.h"
#include "ui/widgets/EditableLabel.h"

#include "minecraft/PackProfile.h"
#include "minecraft/VersionFile.h"
#include "minecraft/WorldList.h"
#include "minecraft/mod/ModFolderModel.h"
#include "minecraft/mod/ResourcePackFolderModel.h"
#include "minecraft/mod/ShaderPackFolderModel.h"
#include "minecraft/mod/TexturePackFolderModel.h"
#include "minecraft/mod/tasks/LocalResourceParse.h"

#include "modplatform/ModIndex.h"
#include "modplatform/flame/FlameAPI.h"
#include "modplatform/flame/FlameModIndex.h"
#include "modplatform/modrinth/ModrinthAPI.h"

#include "KonamiCode.h"

#include "InstanceCopyTask.h"
#include "InstanceDirUpdate.h"

#include "Json.h"

#include "MMCTime.h"

namespace {
QString profileInUseFilter(const QString& profile, bool used)
{
    if (used) {
        return QObject::tr("%1 (in use)").arg(profile);
    } else {
        return profile;
    }
}
// Existing UI strings go through Qt translators; new strings retain a
// Russian fallback while upstream translation catalogs catch up.
QString libraryLabel(const char* english, const char* russian)
{
    const auto translated = QCoreApplication::translate("MainWindow", english);
    const auto language = APPLICATION->settings()->get("Language").toString();
    const auto locale = language.isEmpty() ? QLocale() : QLocale(language);
    if (translated == QString::fromUtf8(english) && locale.language() == QLocale::Russian)
        return QString::fromUtf8(russian);
    return translated;
}

class LibraryHero final : public QWidget {
   public:
    using QWidget::QWidget;

    void setInstance(const QString& id)
    {
        if (m_instanceId == id)
            return;
        m_instanceId = id;
        m_background = QPixmap();
        update();
    }

   protected:
    void paintEvent(QPaintEvent*) override
    {
        if (size().isEmpty())
            return;
        const auto dpr = devicePixelRatioF();
        if (m_background.isNull() || m_logicalSize != size() || m_background.devicePixelRatio() != dpr) {
            m_background = DeepFreezeArt::cover(m_instanceId, size(), dpr);
            m_logicalSize = size();
        }

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto outline = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath clip;
        clip.addRoundedRect(outline, 14, 14);
        painter.setClipPath(clip);
        painter.fillPath(clip, QColor("#101a30"));
        if (!m_background.isNull())
            painter.drawPixmap(QPoint(0, 0), m_background);

        QLinearGradient overlay(0, 0, qMax(1, width()), 0);
        overlay.setColorAt(0.0, QColor(9, 20, 38, 250));
        overlay.setColorAt(0.31, QColor(9, 20, 38, 226));
        overlay.setColorAt(0.58, QColor(9, 20, 38, 112));
        overlay.setColorAt(0.84, QColor(9, 20, 38, 12));
        overlay.setColorAt(1.0, QColor(9, 20, 38, 0));
        painter.fillPath(clip, overlay);
        painter.setClipping(false);
        painter.setPen(QColor("#435975"));
        painter.drawPath(clip);
    }

   private:
    QString m_instanceId;
    QSize m_logicalSize;
    QPixmap m_background;
};
}  // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent), ui(new Ui::MainWindow)
{
    ui->setupUi(this);

    setWindowIcon(APPLICATION->logo());
    setWindowTitle(APPLICATION->applicationDisplayName());
#ifndef QT_NO_ACCESSIBILITY
    setAccessibleName(BuildConfig.LAUNCHER_DISPLAYNAME);
#endif

    // instance toolbar stuff
    {
        connect(ui->instanceToolBar, &QToolBar::orientationChanged, this, &MainWindow::updateInstanceToolBarOrientation);

        // FIXME: why doesn't this work when done in the UI file?
        ui->instanceToolBar->setMinimumWidth(140);

        // if you try to add a widget to a toolbar in a .ui file
        // qt designer will delete it when you save the file >:(
        // HACK: the toolbar interferes with the sizing for some reason
        auto* infoWidget = new QWidget(this);
        auto* infoLayout = new QVBoxLayout(infoWidget);
        infoLayout->setContentsMargins(2, 0, 2, 0);

        m_changeIconButton = new QToolButton(infoWidget);
        m_changeIconButton->setObjectName(QStringLiteral("changeIconButton"));
        m_changeIconButton->setIconSize({ ui->instanceToolBar->minimumWidth(), 80 });
        m_changeIconButton->setAutoRaise(true);
        updateInstanceToolIcon("default");
        m_changeIconButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(m_changeIconButton, &QToolButton::clicked, this, &MainWindow::on_actionChangeInstIcon_triggered);
        infoLayout->addWidget(m_changeIconButton);

        m_nameLabel = new EditableLabel(infoWidget);
        m_nameLabel->setObjectName(QStringLiteral("nameLabel"));
        m_nameLabel->setText(tr("No Instance Selected"));
        connect(m_nameLabel, &EditableLabel::textChanged, this, [this](const QString& newName) {
            if (m_selectedInstance == nullptr) {
                return;
            }
            auto* instances = APPLICATION->instances();
            const auto oldName = m_selectedInstance->name();
            const bool ok = instances->setData(instances->index(instances->getInstIndex(m_selectedInstance)), newName, Qt::EditRole);
            if (!ok) {
                m_nameLabel->setText(m_selectedInstance->name());
                return;
            }

            handleInstanceRename(oldName, m_selectedInstance->name());
            m_nameLabel->setText(m_selectedInstance->name());
        });

        infoLayout->addWidget(m_nameLabel);

        m_instanceInfoWidget = ui->instanceToolBar->insertWidgetBefore(ui->actionLaunchInstance, infoWidget);
        Q_ASSERT(m_instanceInfoWidget != nullptr);

        m_instanceToolBarTopSeparator = ui->instanceToolBar->insertSeparator(ui->actionLaunchInstance);
    }

    // The published privacy notice is also available offline in the app.
    const bool legalRussian = QLocale().language() == QLocale::Russian;
    auto* serviceInfo = ui->helpMenu->addAction(legalRussian ? QStringLiteral("Конфиденциальность и условия сервисов")
                                                           : tr("Privacy and service terms"));
    serviceInfo->setObjectName("deepFreezeServiceDocuments");
    connect(serviceInfo, &QAction::triggered, this, [this, legalRussian] {
        QDialog dialog(this);
        dialog.setObjectName("deepFreezeServiceDocumentsDialog");
        dialog.setWindowTitle(legalRussian ? QStringLiteral("Конфиденциальность и условия сервисов")
                                            : tr("Privacy and service terms"));
        auto* layout = new QVBoxLayout(&dialog);
        auto* tabs = new QTabWidget(&dialog);
        layout->addWidget(tabs);
        const auto addDocument = [tabs](const QString& path, const QString& title) {
            auto* text = new QPlainTextEdit(tabs);
            text->setReadOnly(true);
            text->setAccessibleName(title);
            QFile file(path);
            if (file.open(QIODevice::ReadOnly) && file.size() <= 65536)
                text->setPlainText(QString::fromUtf8(file.readAll()));
            else
                text->setPlainText(MainWindow::tr("This document is unavailable in this package."));
            tabs->addTab(text, title);
        };
        addDocument(QStringLiteral(":/deep-freeze-legal/privacy.md"),
                    legalRussian ? QStringLiteral("Конфиденциальность") : tr("Privacy"));
        addDocument(QStringLiteral(":/deep-freeze-legal/service-terms.md"),
                    legalRussian ? QStringLiteral("Условия сервисов") : tr("Service terms"));
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        layout->addWidget(buttons);
        dialog.resize(680, 490);
        dialog.exec();
    });

    // set the menu for the folders help, accounts, and export tool buttons
    {
        auto foldersMenuButton = dynamic_cast<QToolButton*>(ui->mainToolBar->widgetForAction(ui->actionFoldersButton));
        ui->actionFoldersButton->setMenu(ui->foldersMenu);
        foldersMenuButton->setPopupMode(QToolButton::InstantPopup);

        helpMenuButton = dynamic_cast<QToolButton*>(ui->mainToolBar->widgetForAction(ui->actionHelpButton));
        ui->actionHelpButton->setMenu(new QMenu(this));
        ui->actionHelpButton->menu()->addActions(ui->helpMenu->actions());
        ui->actionHelpButton->menu()->removeAction(ui->actionCheckUpdate);
        helpMenuButton->setPopupMode(QToolButton::InstantPopup);

        auto accountMenuButton = dynamic_cast<QToolButton*>(ui->mainToolBar->widgetForAction(ui->actionAccountsButton));
        accountMenuButton->setPopupMode(QToolButton::InstantPopup);

        auto exportInstanceMenu = new QMenu(this);
        exportInstanceMenu->addAction(ui->actionExportInstanceZip);
        exportInstanceMenu->addAction(ui->actionExportInstanceMrPack);
        exportInstanceMenu->addAction(ui->actionExportInstanceFlamePack);
        ui->actionExportInstance->setMenu(exportInstanceMenu);
    }

    // hide, disable and show stuff
    {
        ui->actionReportBug->setVisible(!BuildConfig.BUG_TRACKER_URL.isEmpty());
        ui->actionMATRIX->setVisible(!BuildConfig.MATRIX_URL.isEmpty());
        ui->actionDISCORD->setVisible(!BuildConfig.DISCORD_URL.isEmpty());
        ui->actionREDDIT->setVisible(!BuildConfig.SUBREDDIT_URL.isEmpty());

        ui->actionCheckUpdate->setVisible(APPLICATION->updaterEnabled());

#ifndef Q_OS_MACOS
        ui->actionAddToPATH->setVisible(false);
#endif

        // disabled until we have an instance selected
        ui->instanceToolBar->setEnabled(false);
        setInstanceActionsEnabled(false);

        // add a close button at the end of the main toolbar when running on gamescope / steam deck
        // this is only needed on gamescope because it defaults to an X11/XWayland session and
        // does not implement decorations
        if (qgetenv("XDG_CURRENT_DESKTOP") == "gamescope") {
            ui->mainToolBar->addAction(ui->actionCloseWindow);
        }

        ui->actionViewJavaFolder->setEnabled(BuildConfig.JAVA_DOWNLOADER_ENABLED);
    }

    {  // logs viewing
        connect(ui->actionViewLog, &QAction::triggered, this, [] { APPLICATION->showLogWindow(); });
    }

    // add the toolbar toggles to the view menu
    ui->viewMenu->addAction(ui->instanceToolBar->toggleViewAction());
    ui->viewMenu->addAction(ui->newsToolBar->toggleViewAction());

    updateThemeMenu();
    updateMainToolBar();
    // OSX magic.
    setUnifiedTitleAndToolBarOnMac(true);

    // Global shortcuts
    {
        // you can't set QKeySequence::StandardKey shortcuts in qt designer >:(
        ui->actionAddInstance->setShortcut(QKeySequence::New);
        ui->actionSettings->setShortcut(QKeySequence::Preferences);
        ui->actionUndoTrashInstance->setShortcut(QKeySequence::Undo);
        ui->actionDeleteInstance->setShortcuts({ QKeySequence(tr("Backspace")), QKeySequence::Delete });
        ui->actionCloseWindow->setShortcut(QKeySequence::Close);
        connect(ui->actionCloseWindow, &QAction::triggered, APPLICATION, &Application::closeCurrentWindow);

        // FIXME: This is kinda weird. and bad. We need some kind of managed shutdown.
        auto q = new QShortcut(QKeySequence::Quit, this);
        connect(q, &QShortcut::activated, APPLICATION, &Application::quit);
    }

    // Konami Code
    {
        secretEventFilter = new KonamiCode(this);
        connect(secretEventFilter, &KonamiCode::triggered, this, &MainWindow::konamiTriggered);
    }

    // Add the news label to the news toolbar.
    {
        m_newsChecker.reset(new NewsChecker(APPLICATION->network(), BuildConfig.NEWS_RSS_URL));
        newsLabel = new QToolButton();
        newsLabel->setIcon(QIcon::fromTheme("news"));
        newsLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        newsLabel->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        newsLabel->setFocusPolicy(Qt::NoFocus);
        ui->newsToolBar->insertWidget(ui->actionMoreNews, newsLabel);

        connect(newsLabel, &QAbstractButton::clicked, this, &MainWindow::newsButtonClicked);
        connect(m_newsChecker.get(), &NewsChecker::newsLoaded, this, &MainWindow::updateNewsLabel);
        updateNewsLabel();
    }

    // Create the instance list widget
    {
        setupLibrary();
        view = new InstanceView(m_libraryContent);
        view->setObjectName("instanceView");

        view->setSelectionMode(QAbstractItemView::SingleSelection);
        // FIXME: leaks ListViewDelegate
        auto delegate = new ListViewDelegate(this);
        view->setItemDelegate(delegate);
        view->setFrameShape(QFrame::NoFrame);
        // do not show ugly blue border on the mac
        view->setAttribute(Qt::WA_MacShowFocusRect, false);
        connect(delegate, &ListViewDelegate::textChanged, this, &MainWindow::handleInstanceRename);

        view->installEventFilter(this);
        view->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(view, &QWidget::customContextMenuRequested, this, &MainWindow::showInstanceContextMenu);
        connect(view, &InstanceView::droppedURLs, this, &MainWindow::processURLs, Qt::QueuedConnection);
        connect(view, &InstanceView::editInstanceRequested, this, [this](const QModelIndex& index) {
            auto* instance = APPLICATION->instances()->getInstanceById(index.data(InstanceList::InstanceIDRole).toString());
            if (instance && instance->canEdit())
                APPLICATION->showInstanceWindow(instance);
        });

        proxymodel = new InstanceProxyModel(this);
        proxymodel->setSourceModel(APPLICATION->instances());
        proxymodel->sort(0);
        connect(proxymodel, &InstanceProxyModel::dataChanged, this, &MainWindow::instanceDataChanged);

        view->setModel(proxymodel);
        view->setSourceOfGroupCollapseStatus(
            [](const QString& groupName) -> bool { return APPLICATION->instances()->isGroupCollapsed(groupName); });
        connect(view, &InstanceView::groupStateChanged, APPLICATION->instances(), &InstanceList::on_GroupStateChanged);
        m_libraryLayout->addWidget(view, 1);
        connect(m_librarySearch, &QLineEdit::textChanged, this, [this](const QString& name) { proxymodel->setNameFilter(name); });
        connect(m_libraryGroup, &QComboBox::currentIndexChanged, this, [this] {
            proxymodel->setGroupFilter(m_libraryGroup->currentData().toString());
        });
        connect(m_libraryGrid, &QToolButton::clicked, this, [this] {
            view->setCompactList(false);
            APPLICATION->settings()->set("DeepFreezeCompactLibrary", false);
        });
        connect(m_libraryList, &QToolButton::clicked, this, [this] {
            view->setCompactList(true);
            APPLICATION->settings()->set("DeepFreezeCompactLibrary", true);
        });
        connect(APPLICATION->instances(), &InstanceList::groupsChanged, this, &MainWindow::refreshLibraryGroups);
        connect(APPLICATION->instances(), &InstanceList::instancesChanged, this, &MainWindow::refreshLibraryGroups);
        connect(proxymodel, &QAbstractItemModel::rowsInserted, this, &MainWindow::updateLibrary);
        connect(proxymodel, &QAbstractItemModel::rowsRemoved, this, &MainWindow::updateLibrary);
        connect(proxymodel, &QAbstractItemModel::modelReset, this, &MainWindow::updateLibrary);
        connect(APPLICATION->settings()->getSetting("ApplicationTheme").get(), &Setting::SettingChanged,
                this, &MainWindow::updateMainToolBar);
        connect(APPLICATION->settings()->getSetting("MenuBarInsteadOfToolBar").get(), &Setting::SettingChanged,
                this, &MainWindow::updateMainToolBar);
        connect(APPLICATION->settings()->getSetting("ApplicationTheme").get(), &Setting::settingReset,
                this, &MainWindow::updateMainToolBar);
        connect(APPLICATION->settings()->getSetting("MenuBarInsteadOfToolBar").get(), &Setting::settingReset,
                this, &MainWindow::updateMainToolBar);
    }
    // The cat background
    {
        // set the cat action priority here so you can still see the action in qt designer
        ui->actionCAT->setPriority(QAction::LowPriority);
        updateCatState();
        connect(ui->actionCAT, &QAction::toggled, this, &MainWindow::onCatToggled);
        connect(APPLICATION, &Application::currentCatChanged, this, &MainWindow::onCatChanged);
    }

    // Togglable status bar
    {
        bool statusBarVisible = APPLICATION->settings()->get("StatusBarVisible").toBool();
        ui->actionToggleStatusBar->setChecked(statusBarVisible);
        connect(ui->actionToggleStatusBar, &QAction::toggled, this, &MainWindow::setStatusBarVisibility);
        setStatusBarVisibility(statusBarVisible);
    }

    // Lock toolbars
    {
        bool toolbarsLocked = APPLICATION->settings()->get("ToolbarsLocked").toBool();
        ui->actionLockToolbars->setChecked(toolbarsLocked);
        connect(ui->actionLockToolbars, &QAction::toggled, this, &MainWindow::lockToolbars);
        lockToolbars(toolbarsLocked);
    }
    // start instance when double-clicked
    connect(view, &InstanceView::activated, this, &MainWindow::instanceActivated);

    // track the selection -- update the instance toolbar
    connect(view->selectionModel(), &QItemSelectionModel::currentChanged, this, &MainWindow::instanceChanged);

    // track icon changes and update the toolbar!
    connect(APPLICATION->icons(), &IconList::iconUpdated, this, &MainWindow::iconUpdated);

    // handle newly added instances
    connect(APPLICATION->instances(), &InstanceList::instanceSelectRequest, this, &MainWindow::instanceSelectRequest);

    // When the global settings page closes, we want to know about it and update our state
    connect(APPLICATION, &Application::globalSettingsApplied, this, &MainWindow::globalSettingsClosed);

    m_statusLeft = new QLabel(tr("No instance selected"), this);
    m_statusCenter = new QLabel(tr("Total playtime: 0s"), this);
    statusBar()->addPermanentWidget(m_statusLeft, 1);
    statusBar()->addPermanentWidget(m_statusCenter, 0);

    // Add "manage accounts" button, right align
    QWidget* spacer = new QWidget();
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    ui->mainToolBar->insertWidget(ui->actionAccountsButton, spacer);

    m_msaMenuNotice = new QAction(this);
    m_msaMenuNotice->setObjectName("deepFreezeMsaUnavailable");
    m_msaMenuNotice->setEnabled(false);
    m_storageMenuNotice = new QAction(this);
    m_storageMenuNotice->setObjectName("deepFreezeAccountStorageUnavailable");
    m_storageMenuNotice->setEnabled(false);
    if (const auto config = APPLICATION->settings()->getSetting("MSAClientIDOverride")) {
        connect(config.get(), &Setting::SettingChanged, this, &MainWindow::defaultAccountChanged);
        connect(config.get(), &Setting::settingReset, this, &MainWindow::defaultAccountChanged);
    }
    // Use undocumented property... https://stackoverflow.com/questions/7121718/create-a-scrollbar-in-a-submenu-qt
    ui->accountsMenu->setStyleSheet("QMenu { menu-scrollable: 1; }");

    repopulateAccountsMenu();

    // Update the menu when the active account changes.
    // Shouldn't have to use lambdas here like this, but if I don't, the compiler throws a fit.
    // Template hell sucks...
    connect(APPLICATION->accounts(), &AccountList::defaultAccountChanged, this, [this] { defaultAccountChanged(); });
    connect(APPLICATION->accounts(), &AccountList::listActivityChanged, this, [this] { defaultAccountChanged(); });
    connect(APPLICATION->accounts(), &AccountList::listChanged, this, [this] { defaultAccountChanged(); });
    connect(APPLICATION->accounts(), &AccountList::protectedStorageProblemChanged, this, &MainWindow::repopulateAccountsMenu);

    // Show initial account
    defaultAccountChanged();

    // TODO: refresh accounts here?
    // auto accounts = APPLICATION->accounts();

    // load the news
    {
        m_newsChecker->reloadNews();
        updateNewsLabel();
    }

    if (APPLICATION->updaterEnabled()) {
        bool updatesAllowed = APPLICATION->updatesAreAllowed();
        updatesAllowedChanged(updatesAllowed);

        connect(ui->actionCheckUpdate, &QAction::triggered, this, &MainWindow::checkForUpdates);

        // set up the updater object.
        auto updater = APPLICATION->updater();

        if (updater) {
            connect(updater, &ExternalUpdater::canCheckForUpdatesChanged, this, &MainWindow::updatesAllowedChanged);
        }
    }

    connect(ui->actionUndoTrashInstance, &QAction::triggered, this, &MainWindow::undoTrashInstance);

    setSelectedInstanceById(APPLICATION->settings()->get("SelectedInstance").toString());

    // removing this looks stupid
    view->setFocus();

    retranslateUi();
    updateLibrary();
}

// macOS always has a native menu bar, so these fixes are not applicable
// Other systems may or may not have a native menu bar (most do not - it seems like only Ubuntu Unity does)
#ifndef Q_OS_MACOS
void MainWindow::keyReleaseEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Alt && !APPLICATION->settings()->get("MenuBarInsteadOfToolBar").toBool())
        ui->menuBar->setVisible(!ui->menuBar->isVisible());
    else
        QMainWindow::keyReleaseEvent(event);
}
#endif

void MainWindow::retranslateUi()
{
    if (m_selectedInstance) {
        m_statusLeft->setText(m_selectedInstance->getStatusbarDescription());
    } else {
        m_statusLeft->setText(tr("No instance selected"));
        m_nameLabel->setText(tr("No Instance Selected"));
    }

    ui->retranslateUi(this);
    translateLibrary();
    updateAuthenticationActions();

    MinecraftAccountPtr defaultAccount = APPLICATION->accounts()->defaultAccount();
    if (defaultAccount) {
        auto profileLabel = profileInUseFilter(defaultAccount->displayName(), defaultAccount->isInUse());
        ui->actionAccountsButton->setText(profileLabel);
    }

    m_changeIconButton->setToolTip(ui->actionChangeInstIcon->toolTip());

    // replace the %1 with the launcher display name in some actions
    if (helpMenuButton->toolTip().contains("%1"))
        helpMenuButton->setToolTip(helpMenuButton->toolTip().arg(BuildConfig.LAUNCHER_DISPLAYNAME));

    for (auto action : ui->helpMenu->actions()) {
        if (action->text().contains("%1"))
            action->setText(action->text().arg(BuildConfig.LAUNCHER_DISPLAYNAME));
        if (action->toolTip().contains("%1"))
            action->setToolTip(action->toolTip().arg(BuildConfig.LAUNCHER_DISPLAYNAME));
    }
}

MainWindow::~MainWindow() {}

QMenu* MainWindow::createPopupMenu()
{
    QMenu* filteredMenu = QMainWindow::createPopupMenu();
    filteredMenu->removeAction(ui->mainToolBar->toggleViewAction());

    filteredMenu->addAction(ui->actionToggleStatusBar);
    filteredMenu->addAction(ui->actionLockToolbars);

    return filteredMenu;
}
void MainWindow::setStatusBarVisibility(bool state)
{
    statusBar()->setVisible(state);
    APPLICATION->settings()->set("StatusBarVisible", state);
}
void MainWindow::lockToolbars(bool state)
{
    ui->mainToolBar->setMovable(!state);
    ui->instanceToolBar->setMovable(!state);
    ui->newsToolBar->setMovable(!state);
    APPLICATION->settings()->set("ToolbarsLocked", state);
}

void MainWindow::konamiTriggered()
{
    QString gradient =
        " stop:0 rgba(125, 0, 0, 255), stop:0.166 rgba(125, 125, 0, 255), stop:0.333 rgba(0, 125, 0, 255), stop:0.5 rgba(0, 125, 125, "
        "255), stop:0.666 rgba(0, 0, 125, 255), stop:0.833 rgba(125, 0, 125, 255), stop:1 rgba(125, 0, 0, 255));";
    QString stylesheet = "background-color: qlineargradient(spread:pad, x1:0, y1:0, x2:1, y2:0," + gradient;
    if (ui->mainToolBar->styleSheet() == stylesheet) {
        ui->mainToolBar->setStyleSheet("");
        ui->instanceToolBar->setStyleSheet("");
        ui->centralWidget->setStyleSheet("");
        ui->newsToolBar->setStyleSheet("");
        ui->statusBar->setStyleSheet("");
        qDebug() << "Super Secret Mode DEACTIVATED!";
    } else {
        ui->mainToolBar->setStyleSheet(stylesheet);
        ui->instanceToolBar->setStyleSheet("background-color: qlineargradient(spread:pad, x1:0, y1:0, x2:0, y2:1," + gradient);
        ui->centralWidget->setStyleSheet("background-color: qlineargradient(spread:pad, x1:0, y1:0, x2:1, y2:1," + gradient);
        ui->newsToolBar->setStyleSheet(stylesheet);
        ui->statusBar->setStyleSheet(stylesheet);
        qDebug() << "Super Secret Mode ACTIVATED!";
    }
}

void MainWindow::showInstanceContextMenu(const QPoint& pos)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    QList<QAction*> actions;

    auto* actionSep = new QAction("", menu);
    actionSep->setSeparator(true);

    bool onInstance = view->indexAt(pos).isValid();
    if (onInstance) {
        // reuse the file menu actions
        actions = ui->fileMenu->actions();

        // remove the add instance action, launcher settings action and close action
        actions.removeFirst();
        actions.removeLast();
        actions.removeLast();

        actions.prepend(ui->actionChangeInstIcon);
        actions.prepend(ui->actionRenameInstance);

        // add header
        actions.prepend(actionSep);
        auto* actionVoid = new QAction(m_selectedInstance->name(), menu);
        actionVoid->setEnabled(false);
        actions.prepend(actionVoid);
    } else {
        auto group = view->groupNameAt(pos);

        auto* actionVoid = new QAction(group.isNull() ? BuildConfig.LAUNCHER_DISPLAYNAME : group, menu);
        actionVoid->setEnabled(false);

        auto* actionCreateInstance = new QAction(tr("&Create instance"), menu);
        actionCreateInstance->setToolTip(ui->actionAddInstance->toolTip());
        if (!group.isNull()) {
            QVariantMap instanceActionData;
            instanceActionData["group"] = group;
            actionCreateInstance->setData(instanceActionData);
        }

        connect(actionCreateInstance, &QAction::triggered, this, &MainWindow::on_actionAddInstance_triggered);

        actions.prepend(actionSep);
        actions.prepend(actionVoid);
        actions.append(actionCreateInstance);
        if (!group.isNull()) {
            auto* actionDeleteGroup = new QAction(tr("&Delete group"), menu);
            connect(actionDeleteGroup, &QAction::triggered, this, [this, group] { deleteGroup(group); });
            actions.append(actionDeleteGroup);

            auto* actionRenameGroup = new QAction(tr("&Rename group"), menu);
            connect(actionRenameGroup, &QAction::triggered, this, [this, group] { renameGroup(group); });
            actions.append(actionRenameGroup);

            QAction* actionChangeGroupIcon = new QAction(tr("Change group &icon"), this);
            connect(actionChangeGroupIcon, &QAction::triggered, this, [this, group] { setGroupIcon(group); });
            actions.append(actionChangeGroupIcon);

            if (!APPLICATION->instances()->getGroupIconKey(group).isEmpty()) {
                QAction* actionRemoveGroupIcon = new QAction(tr("Delete &group icon"), this);
                connect(actionRemoveGroupIcon, &QAction::triggered, this, [this, group] { removeGroupIcon(group); });
                actions.append(actionRemoveGroupIcon);
            }
        }
    }
    menu->addActions(actions);
    menu->popup(view->mapToGlobal(pos));
}

void MainWindow::setupLibrary()
{
    auto* settings = APPLICATION->settings();
    if (!settings->getSetting("DeepFreezeCompactLibrary"))
        settings->registerSetting("DeepFreezeCompactLibrary", false);

    auto* frame = new QWidget(ui->centralWidget);
    auto* stack = new QVBoxLayout(frame);
    stack->setContentsMargins(0, 0, 0, 0);
    stack->setSpacing(0);
    ui->horizontalLayout->addWidget(frame);

    auto button = [](QWidget* parent, const char* name, QAction* action = nullptr) {
        auto* result = new QToolButton(parent);
        result->setObjectName(QString::fromLatin1(name));
        result->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        result->setFocusPolicy(Qt::StrongFocus);
        result->setAutoRaise(false);
        result->setMinimumHeight(36);
        if (action)
            result->setDefaultAction(action);
        return result;
    };
    auto label = [](QWidget* parent, const char* name) {
        auto* result = new QLabel(parent);
        result->setObjectName(QString::fromLatin1(name));
        result->setTextFormat(Qt::PlainText);
        return result;
    };

    m_libraryHeader = new QWidget(frame);
    m_libraryHeader->setObjectName("deepFreezeHeader");
    // A row that adapts AFTER resize must not establish the window's
    // minimum width BEFORE that resize is delivered.
    m_libraryHeader->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_libraryHeader->setMinimumHeight(64);
    auto* header = new QHBoxLayout(m_libraryHeader);
    header->setContentsMargins(28, 8, 28, 8);
    header->setSpacing(9);
    m_libraryLogo = label(m_libraryHeader, "deepFreezeLogo");
    m_libraryLogo->setFixedSize(34, 34);
    m_libraryLogo->setAlignment(Qt::AlignCenter);
    header->addWidget(m_libraryLogo);
    auto* brand = label(m_libraryHeader, "deepFreezeBrand");
    brand->setText("Deep Freeze");
    header->addWidget(brand);
    header->addStretch(1);
    m_libraryNav = button(m_libraryHeader, "deepFreezeNavInstances");
    m_libraryNav->setCheckable(true);
    m_libraryNav->setChecked(true);
    connect(m_libraryNav, &QToolButton::clicked, this, [this] {
        m_libraryNav->setChecked(true);
        view->setFocus(Qt::ShortcutFocusReason);
    });
    header->addWidget(m_libraryNav);
    m_libraryLog = button(m_libraryHeader, "deepFreezeNavLog", ui->actionViewLog);
    header->addWidget(m_libraryLog);
    m_librarySettings = button(m_libraryHeader, "deepFreezeNavSettings", ui->actionSettings);
    header->addWidget(m_librarySettings);
    header->addStretch(1);
    auto* account = button(m_libraryHeader, "deepFreezeAccount", ui->actionAccountsButton);
    account->setPopupMode(QToolButton::InstantPopup);
    header->addWidget(account);

    auto* more = button(m_libraryHeader, "deepFreezeMore");
    more->setText(QStringLiteral("…"));
    auto* topMenu = new QMenu(more);
    topMenu->addMenu(ui->fileMenu);
    topMenu->addMenu(ui->editMenu);
    // App-owned native menus are shared, not reimplemented.
    topMenu->addMenu(ui->viewMenu);
    topMenu->addMenu(ui->foldersMenu);
    topMenu->addMenu(ui->helpMenu);
    more->setMenu(topMenu);
    more->setPopupMode(QToolButton::InstantPopup);
    header->addWidget(more);
    stack->addWidget(m_libraryHeader);
    m_libraryHeader->hide();

    m_libraryContent = new QWidget(frame);
    m_libraryContent->setObjectName("deepFreezeContent");
    m_libraryLayout = new QVBoxLayout(m_libraryContent);
    m_libraryLayout->setSpacing(0);
    m_libraryLayout->setContentsMargins(0, 0, 0, 0);
    stack->addWidget(m_libraryContent, 1);

    m_libraryHero = new LibraryHero(m_libraryContent);
    m_libraryHero->setObjectName("deepFreezeHero");
    m_libraryHero->setMinimumHeight(216);
    m_libraryHero->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    auto* hero = new QVBoxLayout(m_libraryHero);
    hero->setContentsMargins(28, 22, 28, 22);
    hero->setSpacing(7);
    hero->addStretch(1);
    m_libraryTitle = label(m_libraryHero, "deepFreezeHeroTitle");
    m_libraryTitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    hero->addWidget(m_libraryTitle);
    m_libraryMeta = label(m_libraryHero, "deepFreezeHeroMeta");
    m_libraryMeta->setWordWrap(true);
    hero->addWidget(m_libraryMeta);
    hero->addStretch(1);

    auto* heroActions = new QWidget(m_libraryHero);
    heroActions->setObjectName("deepFreezeHeroActions");
    auto* actions = new QHBoxLayout(heroActions);
    actions->setContentsMargins(0, 0, 0, 0);
    actions->setSpacing(9);
    auto* launch = button(heroActions, "deepFreezeLaunch", ui->actionLaunchInstance);
    launch->setMinimumHeight(40);
    launch->setMinimumWidth(132);
    launch->setPopupMode(QToolButton::MenuButtonPopup);
    actions->addWidget(launch);
    actions->addWidget(button(heroActions, "deepFreezeEdit", ui->actionEditInstance));
    actions->addWidget(button(heroActions, "deepFreezeFolder", ui->actionViewSelectedInstFolder));
    m_libraryMods = new QAction(QIcon::fromTheme("loadermods"), QString(), this);
    connect(m_libraryMods, &QAction::triggered, this, [this] {
        if (m_selectedInstance && m_selectedInstance->canEdit())
            APPLICATION->showInstanceWindow(m_selectedInstance, QStringLiteral("mods"));
    });
    actions->addWidget(button(heroActions, "deepFreezeMods", m_libraryMods));
    m_libraryOverflow = button(heroActions, "deepFreezeOverflow");
    m_libraryOverflow->setText(QStringLiteral("…"));
    auto* selectedMenu = new QMenu(m_libraryOverflow);
    selectedMenu->addAction(ui->actionKillInstance);
    selectedMenu->addAction(ui->actionRenameInstance);
    selectedMenu->addAction(ui->actionChangeInstIcon);
    selectedMenu->addAction(ui->actionChangeInstGroup);
    selectedMenu->addAction(ui->actionExportInstance);
    selectedMenu->addAction(ui->actionCopyInstance);
    selectedMenu->addAction(ui->actionCreateInstanceShortcut);
    selectedMenu->addSeparator();
    selectedMenu->addAction(ui->actionDeleteInstance);
    m_libraryOverflow->setMenu(selectedMenu);
    m_libraryOverflow->setPopupMode(QToolButton::InstantPopup);
    actions->addWidget(m_libraryOverflow);
    actions->addStretch(1);
    hero->addWidget(heroActions);
    m_libraryLayout->addWidget(m_libraryHero);
    m_libraryHero->hide();

    m_libraryCollections = new QWidget(m_libraryContent);
    m_libraryCollections->setObjectName("deepFreezeCollections");
    m_libraryCollections->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_libraryCollectionLayout = new QGridLayout(m_libraryCollections);
    m_libraryCollectionLayout->setContentsMargins(0, 0, 0, 0);
    m_libraryCollectionLayout->setVerticalSpacing(7);
    m_libraryCollectionLayout->setHorizontalSpacing(14);
    m_libraryCollectionLayout->setColumnStretch(1, 1);
    m_libraryCollectionTitle = label(m_libraryCollections, "deepFreezeCollectionTitle");
    m_libraryCollectionLayout->addWidget(m_libraryCollectionTitle, 0, 0);
    m_libraryControls = new QWidget(m_libraryCollections);
    auto* controls = new QHBoxLayout(m_libraryControls);
    controls->setContentsMargins(0, 0, 0, 0);
    controls->setSpacing(9);
    m_librarySearch = new QLineEdit(m_libraryControls);
    m_librarySearch->setObjectName("deepFreezeSearch");
    m_librarySearch->setClearButtonEnabled(true);
    m_librarySearch->setMaxLength(128);
    m_librarySearch->setMinimumWidth(125);
    m_librarySearch->setMinimumHeight(36);
    auto* searchGlyph = m_librarySearch->addAction(QIcon(), QLineEdit::LeadingPosition);
    searchGlyph->setObjectName("deepFreezeSearchGlyph");
    searchGlyph->setEnabled(false);
    controls->addWidget(m_librarySearch, 1);
    m_libraryGroup = new QComboBox(m_libraryControls);
    m_libraryGroup->setObjectName("deepFreezeGroup");
    m_libraryGroup->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_libraryGroup->setMinimumContentsLength(12);
    m_libraryGroup->setMaximumWidth(195);
    m_libraryGroup->setMinimumHeight(36);
    controls->addWidget(m_libraryGroup);

    auto* modes = new QButtonGroup(m_libraryControls);
    modes->setExclusive(true);
    m_libraryGrid = button(m_libraryControls, "deepFreezeGrid");
    m_libraryList = button(m_libraryControls, "deepFreezeList");
    for (auto* mode : { m_libraryGrid, m_libraryList }) {
        mode->setCheckable(true);
        modes->addButton(mode);
        controls->addWidget(mode);
    }
    connect(modes, &QButtonGroup::buttonToggled, this, &MainWindow::updateLibraryIcons);
    m_libraryGrid->setChecked(true);

    m_libraryImport = button(m_libraryControls, "deepFreezeImport");
    connect(m_libraryImport, &QToolButton::clicked, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, libraryLabel("Import instance", "Импорт сборки"), QString(),
                                                      libraryLabel("Instance archives (*.zip *.mrpack)", "Архивы сборок (*.zip *.mrpack)"));
        if (!path.isEmpty())
            addInstance(QUrl::fromLocalFile(path).toString());
    });
    controls->addWidget(m_libraryImport);
    m_libraryCreate = button(m_libraryControls, "deepFreezeCreate", ui->actionAddInstance);
    controls->addWidget(m_libraryCreate);
    // Keep the original QAction, including its enabled state and menu.
    // Replace only the mirrored presentation on Deep Freeze tool buttons.
    for (auto* action : { ui->actionLaunchInstance, ui->actionEditInstance, ui->actionViewSelectedInstFolder,
                          ui->actionAddInstance, ui->actionViewLog, ui->actionSettings, ui->actionAccountsButton,
                          m_libraryMods }) {
        connect(action, &QAction::changed, this, &MainWindow::updateLibraryIcons);
    }
    // Start in the safe narrow arrangement; widen after the real size is known.
    m_libraryCollectionLayout->addWidget(m_libraryControls, 1, 0, 1, 2);
    m_libraryLayout->addWidget(m_libraryCollections);
    m_libraryCollections->hide();

    m_libraryEmpty = label(m_libraryContent, "deepFreezeEmpty");
    m_libraryEmpty->setWordWrap(true);
    m_libraryLayout->addWidget(m_libraryEmpty);
    m_libraryEmpty->hide();

    m_libraryFind = new QShortcut(QKeySequence::Find, this);
    m_libraryFind->setEnabled(false);
    connect(m_libraryFind, &QShortcut::activated, this, [this] {
        m_librarySearch->setFocus(Qt::ShortcutFocusReason);
        m_librarySearch->selectAll();
    });
    auto* leaveSearch = new QShortcut(QKeySequence(Qt::Key_Escape), m_librarySearch);
    leaveSearch->setContext(Qt::WidgetShortcut);
    connect(leaveSearch, &QShortcut::activated, this, [this] {
        if (!m_librarySearch->text().isEmpty())
            m_librarySearch->clear();
        else
            view->setFocus(Qt::ShortcutFocusReason);
    });
}

void MainWindow::translateLibrary()
{
    if (!m_libraryHeader)
        return;
    m_libraryNav->setText(libraryLabel("Instances", "Сборки"));
    m_libraryLog->setText(libraryLabel("Log", "Журнал"));
    m_librarySettings->setText(libraryLabel("Settings", "Настройки"));
    m_libraryCollectionTitle->setText(libraryLabel("My instances", "Мои сборки"));
    const auto findShortcut = QKeySequence(QKeySequence::Find).toString(QKeySequence::NativeText);
    m_librarySearch->setPlaceholderText(QStringLiteral("%1    %2").arg(libraryLabel("Search", "Поиск"), findShortcut));
    m_libraryGrid->setToolTip(libraryLabel("Grid view", "Плитки"));
    m_libraryGrid->setAccessibleName(m_libraryGrid->toolTip());
    m_libraryList->setToolTip(libraryLabel("List view", "Список"));
    m_libraryList->setAccessibleName(m_libraryList->toolTip());
    m_libraryGroup->setAccessibleName(libraryLabel("Instance group", "Группа сборок"));
    m_librarySearch->setAccessibleName(libraryLabel("Search instances", "Поиск сборок"));
    const auto more = m_libraryHeader->findChild<QToolButton*>(QStringLiteral("deepFreezeMore"));
    more->setToolTip(libraryLabel("Launcher menu", "Меню лаунчера"));
    more->setAccessibleName(more->toolTip());
    m_libraryCreate->setText(libraryLabel("Create", "Создать"));
    m_libraryImport->setText(libraryLabel("Import", "Импорт"));
    m_libraryOverflow->setToolTip(libraryLabel("More instance actions", "Другие действия сборки"));
    m_libraryOverflow->setAccessibleName(m_libraryOverflow->toolTip());
    m_libraryMods->setText(libraryLabel("Mods", "Моды"));
    refreshLibraryGroups();
}

void MainWindow::refreshLibraryGroups()
{
    const auto current = m_libraryGroup->currentData().toString();
    auto groups = APPLICATION->instances()->getGroups();
    std::ranges::sort(groups, [](const QString& left, const QString& right) { return left.localeAwareCompare(right) < 0; });
    const QSignalBlocker blocked(m_libraryGroup);
    m_libraryGroup->clear();
    m_libraryGroup->addItem(libraryLabel("All instances", "Все сборки"), QString());
    for (const auto& group : groups) {
        if (!group.isEmpty())
            m_libraryGroup->addItem(group, group);
    }
    const auto index = m_libraryGroup->findData(current);
    m_libraryGroup->setCurrentIndex(qMax(0, index));
    proxymodel->setGroupFilter(m_libraryGroup->currentData().toString());
    updateLibrary();
}

void MainWindow::resizeLibrary()
{
    if (!m_libraryHeader || !m_deepFreezeMode)
        return;
    m_libraryLogo->setPixmap(APPLICATION->logo().pixmap(QSize(34, 34), m_libraryLogo->devicePixelRatioF()));
    updateLibraryIcons();
    const auto compact = width() < 900;
    const auto outer = compact ? 15 : 28;
    m_libraryHeader->layout()->setContentsMargins(outer, 8, outer, 8);
    m_libraryHeader->layout()->setSpacing(compact ? 6 : 9);
    m_libraryLayout->setContentsMargins(outer, compact ? 10 : 17, outer, compact ? 8 : 12);
    m_libraryLayout->setSpacing(compact ? 8 : 12);
    m_libraryHero->setMinimumHeight(compact ? 174 : 216);
    m_libraryHero->layout()->setContentsMargins(compact ? 19 : 28, compact ? 14 : 22,
                                                 compact ? 19 : 28, compact ? 14 : 22);
    m_libraryGroup->setMinimumContentsLength(compact ? 9 : 12);
    m_libraryGroup->setMaximumWidth(compact ? 160 : 195);
    m_librarySearch->setMinimumWidth(compact ? 98 : 125);
    for (const auto& name : { QStringLiteral("deepFreezeEdit"), QStringLiteral("deepFreezeFolder"),
                              QStringLiteral("deepFreezeAccount") }) {
        auto* button = findChild<QToolButton*>(name);
        const auto useIcon = compact && !button->icon().isNull();
        button->setToolButtonStyle(useIcon ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
        if (auto* action = button->defaultAction()) {
            auto text = action->text();
            text.remove(QLatin1Char('&'));
            button->setAccessibleName(text);
            if (useIcon)
                button->setToolTip(text);
        }
    }

    const auto desired = m_libraryCollectionTitle->sizeHint().width() + m_libraryControls->sizeHint().width() + 2 * outer + 14;
    const auto shouldWrap = compact || width() < qMax(945, desired);
    int row = 0, column = 0, rowSpan = 0, columnSpan = 0;
    const auto index = m_libraryCollectionLayout->indexOf(m_libraryControls);
    if (index >= 0)
        m_libraryCollectionLayout->getItemPosition(index, &row, &column, &rowSpan, &columnSpan);
    if (row != int(shouldWrap)) {
        m_libraryCollectionLayout->removeWidget(m_libraryControls);
        if (shouldWrap)
            m_libraryCollectionLayout->addWidget(m_libraryControls, 1, 0, 1, 2);
        else
            m_libraryCollectionLayout->addWidget(m_libraryControls, 0, 1);
    }
    updateLibrary();
}

void MainWindow::updateLibraryIcons()
{
    if (!m_deepFreezeMode || !m_libraryHeader)
        return;

    using DeepFreezeArt::Glyph;
    constexpr std::pair<const char*, Glyph> toolbarGlyphs[] = {
        { "deepFreezeGrid", Glyph::Grid }, { "deepFreezeList", Glyph::List }, { "deepFreezeImport", Glyph::Import },
        { "deepFreezeLaunch", Glyph::Play }, { "deepFreezeCreate", Glyph::Create }, { "deepFreezeNavLog", Glyph::Log },
        { "deepFreezeNavSettings", Glyph::Settings }, { "deepFreezeMods", Glyph::Mods },
        { "deepFreezeEdit", Glyph::Edit }, { "deepFreezeFolder", Glyph::Folder },
        { "deepFreezeAccount", Glyph::Account }, { "deepFreezeNavInstances", Glyph::Instances },
    };
    for (const auto& [object, glyph] : toolbarGlyphs) {
        auto* button = findChild<QToolButton*>(QString::fromLatin1(object));
        if (glyph == Glyph::Account) {
            const auto account = APPLICATION->accounts()->defaultAccount();
            if (account && !account->profileName().isEmpty())
                continue;
        }
        const auto color = !button->isEnabled() ? QColor("#8296AC")
                           : glyph == Glyph::Play || glyph == Glyph::Create ? QColor("#092029")
                           : button->isChecked()                            ? QColor("#68E5EA")
                                                                            : QColor("#E1EDF9");
        button->setIcon(DeepFreezeArt::glyph(glyph, color, button->devicePixelRatioF()));
        button->setIconSize(QSize(18, 18));
    }
    auto* search = m_librarySearch->findChild<QAction*>(QStringLiteral("deepFreezeSearchGlyph"));
    search->setIcon(DeepFreezeArt::glyph(Glyph::Search, QColor("#A7B9CF"), m_librarySearch->devicePixelRatioF()));
}

void MainWindow::updateLibrary()
{
    if (!m_libraryHero || !proxymodel)
        return;
    const auto current = view->currentIndex();
    auto* instance = current.isValid()
                         ? APPLICATION->instances()->getInstanceById(current.data(InstanceList::InstanceIDRole).toString())
                         : nullptr;
    const bool present = m_deepFreezeMode && instance && instance == m_selectedInstance;
    const auto emptyLibrary = APPLICATION->instances()->rowCount() == 0;
    const auto welcome = m_deepFreezeMode && emptyLibrary;
    m_libraryHero->setVisible(present || welcome);
    m_libraryEmpty->setVisible(m_deepFreezeMode && !emptyLibrary && proxymodel->rowCount() == 0);
    m_libraryEmpty->setText(libraryLabel("No instances match these filters.", "Нет сборок, подходящих под фильтры."));
    m_libraryMods->setEnabled(present && instance->canEdit());
    m_libraryHero->findChild<QWidget*>(QStringLiteral("deepFreezeHeroActions"))->setVisible(present);
    if (welcome) {
        static_cast<LibraryHero*>(m_libraryHero)->setInstance(QString());
        m_libraryTitle->setText(QStringLiteral("Deep Freeze"));
        m_libraryTitle->setAccessibleName(m_libraryTitle->text());
        m_libraryTitle->setToolTip(QString());
        m_libraryMeta->setText(libraryLabel("Create an instance or import an archive.", "Создайте сборку или импортируйте архив."));
    }
    if (!present)
        return;

    static_cast<LibraryHero*>(m_libraryHero)->setInstance(instance->id());
    m_libraryTitle->setText(m_libraryTitle->fontMetrics().elidedText(instance->name(), Qt::ElideRight,
                                                                   qMax(100, m_libraryHero->width() - m_libraryHero->layout()->contentsMargins().left()
                                                                                 - m_libraryHero->layout()->contentsMargins().right())));
    m_libraryTitle->setToolTip(instance->name());
    m_libraryTitle->setAccessibleName(instance->name());
    QStringList values;
    if (auto* profile = instance->getPackProfile()) {
        // A standard component can have a local pin before its metadata
        // cache fills. Display that pin without resolving or changing it.
        const auto displayedVersion = [](const ComponentPtr& component) -> QString {
            if (!component || !component->isEnabled())
                return {};
            const auto cached = component->getVersion();
            return cached.isEmpty() && !component->isCustom() ? component->m_version : cached;
        };
        const auto minecraft = profile->getComponent("net.minecraft");
        const auto game = displayedVersion(minecraft);
        if (!game.isEmpty())
            values.append(libraryLabel("Minecraft %1", "Minecraft %1").arg(game));
        QStringList loaders;
        const std::pair<const char*, const char*> known[] = {
            { "net.fabricmc.fabric-loader", "Fabric" }, { "org.quiltmc.quilt-loader", "Quilt" }, { "net.minecraftforge", "Forge" },
            { "net.neoforged", "NeoForge" }, { "com.mumfrey.liteloader", "LiteLoader" },
        };
        for (const auto& [uid, name] : known) {
            if (const auto item = profile->getComponent(QString::fromLatin1(uid)); item && item->isEnabled()) {
                const auto version = displayedVersion(item);
                loaders.append(version.isEmpty() ? QString::fromLatin1(name) : QStringLiteral("%1 %2").arg(QString::fromLatin1(name), version));
            }
        }
        if (!loaders.isEmpty())
            values.append(loaders.join(QStringLiteral(" / ")));
        else if (!game.isEmpty() && minecraft && !minecraft->isCustom() && !instance->hasVersionBroken())
            values.append(QStringLiteral("Vanilla"));
    }
    const auto memory = instance->settings()->get("MaxMemAlloc").toInt();
    if (memory > 0) {
        values.append(libraryLabel("%1 MiB", "%1 МиБ").arg(memory));
    }
    m_libraryMeta->setText(values.join(QStringLiteral("    ·    ")));
}

void MainWindow::updateMainToolBar()
{
    auto* settings = APPLICATION->settings();
    const bool nativeMenu = settings->get("MenuBarInsteadOfToolBar").toBool();
    const bool modern = m_libraryShown && !nativeMenu && settings->get("ApplicationTheme").toString() == QStringLiteral("deep-freeze");
    if (modern != m_deepFreezeMode) {
        m_deepFreezeMode = modern;
        if (modern) {
            m_classicToolbarsState = saveState();
            ui->instanceToolBar->hide();
            ui->newsToolBar->hide();
        } else {
            restoreState(m_classicToolbarsState);
            m_classicToolbarsState.clear();
            m_librarySearch->clear();
            m_libraryGroup->setCurrentIndex(0);
        }
        m_libraryHeader->setVisible(modern);
        m_libraryCollections->setVisible(modern);
        m_libraryFind->setEnabled(modern);
        m_libraryContent->setSizePolicy(modern ? QSizePolicy::Ignored : QSizePolicy::Preferred, QSizePolicy::Preferred);
        if (m_statusLeft) {
            m_statusLeft->setSizePolicy(modern ? QSizePolicy::Ignored : QSizePolicy::Preferred, QSizePolicy::Preferred);
            m_statusLeft->setContentsMargins(modern ? 12 : 0, modern ? 2 : 0, 0, modern ? 2 : 0);
            m_statusCenter->setContentsMargins(0, modern ? 2 : 0, modern ? 12 : 0, modern ? 2 : 0);
        }
        if (!modern) {
            m_libraryLayout->setContentsMargins(0, 0, 0, 0);
            m_libraryLayout->setSpacing(0);
        }
        view->setDeepFreezePresentation(modern);
        if (modern) {
            const bool compact = settings->get("DeepFreezeCompactLibrary").toBool();
            m_libraryGrid->setChecked(!compact);
            m_libraryList->setChecked(compact);
            view->setCompactList(compact);
        }
        updateLibrary();
        resizeLibrary();
    }
    ui->menuBar->setVisible(nativeMenu);
    ui->mainToolBar->setVisible(!modern && (ui->menuBar->isNativeMenuBar() || !nativeMenu));
}

void MainWindow::updateLaunchButton()
{
    QMenu* launchMenu = ui->actionLaunchInstance->menu();
    if (launchMenu)
        launchMenu->clear();
    else
        launchMenu = new QMenu(this);
    if (m_selectedInstance)
        m_selectedInstance->populateLaunchMenu(launchMenu);
    ui->actionLaunchInstance->setMenu(launchMenu);
}

void MainWindow::updateThemeMenu()
{
    QMenu* themeMenu = ui->actionChangeTheme->menu();

    if (themeMenu) {
        themeMenu->clear();
    } else {
        themeMenu = new QMenu(this);
    }

    auto themes = APPLICATION->themeManager()->getValidApplicationThemes();

    QActionGroup* themesGroup = new QActionGroup(this);

    for (auto* theme : themes) {
        QAction* themeAction = themeMenu->addAction(theme->name());

        themeAction->setCheckable(true);
        if (APPLICATION->settings()->get("ApplicationTheme").toString() == theme->id()) {
            themeAction->setChecked(true);
        }
        themeAction->setActionGroup(themesGroup);

        connect(themeAction, &QAction::triggered, APPLICATION, [id = theme->id()]() {
            APPLICATION->themeManager()->setApplicationTheme(id);
            APPLICATION->settings()->set("ApplicationTheme", id);
        });
    }

    ui->actionChangeTheme->setMenu(themeMenu);
}

void MainWindow::updateAuthenticationActions()
{
    const bool configured = MSALoginDialog::hasConfiguration();
    const bool storageUsable = APPLICATION->accounts()->protectedStorageUsable();
    const auto configDetail = configured ? QString() : MSALoginDialog::configurationRequiredText();
    const auto storageDetail = storageUsable ? QString() : MSALoginDialog::protectedStorageRequiredText();
    // Report the same first blocker as the native launch controller.
    const auto detail = storageUsable ? configDetail : storageDetail;
    ui->actionLaunchInstance->setToolTip(detail.isEmpty() ? tr("Launch the selected instance.") : detail);
    ui->actionLaunchInstance->setStatusTip(detail);
    ui->actionAccountsButton->setStatusTip(detail);
    ui->actionAccountsButton->setToolTip(detail);
    if (m_msaMenuNotice) {
        m_msaMenuNotice->setText(libraryLabel("Microsoft sign-in not configured", "Вход Microsoft не настроен"));
        m_msaMenuNotice->setToolTip(configDetail);
        m_msaMenuNotice->setVisible(!configured);
    }
    if (m_storageMenuNotice) {
        m_storageMenuNotice->setText(libraryLabel("Protected account storage unavailable", "Защищённое хранилище аккаунтов недоступно"));
        m_storageMenuNotice->setToolTip(storageDetail);
        m_storageMenuNotice->setVisible(!storageUsable);
    }
}

void MainWindow::repopulateAccountsMenu()
{
    updateAuthenticationActions();
    ui->accountsMenu->clear();

    // NOTE: this is done so the accounts button text is not set to the accounts menu title
    QMenu* accountsButtonMenu = ui->actionAccountsButton->menu();
    if (accountsButtonMenu) {
        accountsButtonMenu->clear();
    } else {
        accountsButtonMenu = new QMenu(this);
        ui->actionAccountsButton->setMenu(accountsButtonMenu);
    }

    auto accounts = APPLICATION->accounts();
    MinecraftAccountPtr defaultAccount = accounts->defaultAccount();

    const bool configured = MSALoginDialog::hasConfiguration();
    const bool storageUsable = accounts->protectedStorageUsable();
    if (!storageUsable)
        ui->accountsMenu->addAction(m_storageMenuNotice);
    if (!configured)
        ui->accountsMenu->addAction(m_msaMenuNotice);
    if (!storageUsable || !configured)
        ui->accountsMenu->addSeparator();
    bool canChangeSkin = configured && defaultAccount && (defaultAccount->accountType() == AccountType::MSA) && !defaultAccount->isActive();
    ui->actionManageSkins->setEnabled(canChangeSkin);

    QString active_profileId = "";
    if (defaultAccount) {
        // this can be called before accountMenuButton exists
        if (ui->actionAccountsButton) {
            auto profileLabel = profileInUseFilter(defaultAccount->displayName(), defaultAccount->isInUse());
            ui->actionAccountsButton->setText(profileLabel);
        }
    }

    QActionGroup* accountsGroup = new QActionGroup(this);

    if (accounts->count() <= 0) {
        ui->actionNoAccountsAdded->setEnabled(false);
        ui->accountsMenu->addAction(ui->actionNoAccountsAdded);
    } else {
        // TODO: Nicer way to iterate?
        for (int i = 0; i < accounts->count(); i++) {
            MinecraftAccountPtr account = accounts->at(i);
            auto profileLabel = profileInUseFilter(account->displayName(), account->isInUse());
            QAction* action = new QAction(profileLabel, this);
            action->setData(i);
            action->setCheckable(true);
            action->setActionGroup(accountsGroup);
            if (defaultAccount == account) {
                action->setChecked(true);
            }

            auto face = account->getFace();
            if (!face.isNull()) {
                action->setIcon(face);
            } else {
                action->setIcon(QIcon::fromTheme("noaccount"));
            }

            const int highestNumberKey = 9;
            if (i < highestNumberKey) {
                action->setShortcut(QKeySequence(tr("Ctrl+%1").arg(i + 1)));
            }

            ui->accountsMenu->addAction(action);
            connect(action, &QAction::triggered, this, &MainWindow::changeActiveAccount);
        }
    }

    ui->accountsMenu->addSeparator();

    ui->actionNoDefaultAccount->setData(-1);
    ui->actionNoDefaultAccount->setChecked(!defaultAccount);
    ui->actionNoDefaultAccount->setActionGroup(accountsGroup);

    ui->accountsMenu->addAction(ui->actionNoDefaultAccount);

    connect(ui->actionNoDefaultAccount, &QAction::triggered, this, &MainWindow::changeActiveAccount);

    ui->accountsMenu->addSeparator();
    ui->accountsMenu->addAction(ui->actionManageSkins);
    ui->accountsMenu->addAction(ui->actionManageAccounts);

    ui->accountsMenu->setToolTipsVisible(true);
    accountsButtonMenu->setToolTipsVisible(true);
    accountsButtonMenu->addActions(ui->accountsMenu->actions());
}

void MainWindow::updatesAllowedChanged(bool allowed)
{
    if (!APPLICATION->updaterEnabled()) {
        return;
    }
    ui->actionCheckUpdate->setEnabled(allowed);
}

/*
 * Assumes the sender is a QAction
 */
void MainWindow::changeActiveAccount()
{
    QAction* sAction = (QAction*)sender();

    // Profile's associated Mojang username
    if (sAction->data().typeId() != QMetaType::Int)
        return;

    QVariant action_data = sAction->data();
    bool valid = false;
    int index = action_data.toInt(&valid);
    if (!valid) {
        index = -1;
    }
    auto accounts = APPLICATION->accounts();
    accounts->setDefaultAccount(index == -1 ? nullptr : accounts->at(index));
    defaultAccountChanged();
}

void MainWindow::defaultAccountChanged()
{
    repopulateAccountsMenu();

    MinecraftAccountPtr account = APPLICATION->accounts()->defaultAccount();

    // FIXME: this needs adjustment for MSA
    if (account && account->profileName() != "") {
        auto profileLabel = profileInUseFilter(account->displayName(), account->isInUse());
        ui->actionAccountsButton->setText(profileLabel);
        auto face = account->getFace();
        if (face.isNull()) {
            ui->actionAccountsButton->setIcon(QIcon::fromTheme("noaccount"));
        } else {
            ui->actionAccountsButton->setIcon(face);
        }
        return;
    }

    // Set the icon to the "no account" icon.
    ui->actionAccountsButton->setIcon(QIcon::fromTheme("noaccount"));
    ui->actionAccountsButton->setText(tr("Accounts"));
}

bool MainWindow::eventFilter(QObject* obj, QEvent* ev)
{
    if (obj == view) {
        if (ev->type() == QEvent::KeyPress) {
            secretEventFilter->input(ev);
            QKeyEvent* keyEvent = static_cast<QKeyEvent*>(ev);
            switch (keyEvent->key()) {
                    /*
                case Qt::Key_Enter:
                case Qt::Key_Return:
                    activateInstance(m_selectedInstance);
                    return true;
                    */
                case Qt::Key_Delete:
                    on_actionDeleteInstance_triggered();
                    return true;
                case Qt::Key_F5:
                    refreshInstances();
                    return true;
                case Qt::Key_F2:
                    on_actionRenameInstance_triggered();
                    return true;
                default:
                    break;
            }
        }
    }
    return QMainWindow::eventFilter(obj, ev);
}

void MainWindow::updateNewsLabel()
{
    if (m_newsChecker->isLoadingNews()) {
        newsLabel->setText(tr("Loading news..."));
        newsLabel->setEnabled(false);
        ui->actionMoreNews->setVisible(false);
    } else {
        QList<NewsEntryPtr> entries = m_newsChecker->getNewsEntries();
        if (entries.length() > 0) {
            newsLabel->setText(entries[0]->title);
            newsLabel->setEnabled(true);
            ui->actionMoreNews->setVisible(true);
        } else {
            newsLabel->setText(tr("No news available."));
            newsLabel->setEnabled(false);
            ui->actionMoreNews->setVisible(false);
        }
    }
}

void MainWindow::onCatToggled(bool state)
{
    setCatBackground(state);
    APPLICATION->settings()->set("TheCat", state);
}

void MainWindow::setCatBackground(bool enabled)
{
    view->setPaintCat(enabled);
    view->viewport()->repaint();
}

void MainWindow::updateCatState()
{
    SettingsObject* settings = APPLICATION->settings();
    const bool catEnabled = settings->get("EnableCat").toBool();
    bool catVisible = settings->get("TheCat").toBool();
    if (!catEnabled && catVisible) {
        settings->set("TheCat", false);
        catVisible = false;
    }

    ui->actionCAT->setVisible(catEnabled);
    ui->actionCAT->setChecked(catVisible);
    setCatBackground(catVisible);
}

void MainWindow::runModalTask(Task* task)
{
    connect(task, &Task::failed, this,
            [this](QString reason) { CustomMessageBox::selectable(this, tr("Error"), reason, QMessageBox::Critical)->show(); });
    connect(task, &Task::succeeded, this, [this, task]() {
        QStringList warnings = task->warnings();
        if (warnings.count()) {
            CustomMessageBox::selectable(this, tr("Warnings"), warnings.join('\n'), QMessageBox::Warning)->show();
        }
    });
    ProgressDialog loadDialog(this);
    loadDialog.showSkipButton();
    loadDialog.execWithTask(task);
}

void MainWindow::instanceFromInstanceTask(InstanceTask* rawTask)
{
    unique_qobject_ptr<Task> task(APPLICATION->instances()->wrapInstanceTask(rawTask));
    runModalTask(task.get());
}

void MainWindow::on_actionCopyInstance_triggered()
{
    if (!m_selectedInstance)
        return;

    CopyInstanceDialog copyInstDlg(m_selectedInstance, this);
    if (!copyInstDlg.exec())
        return;

    auto copyTask = new InstanceCopyTask(m_selectedInstance, copyInstDlg.getChosenOptions());
    copyTask->setName(copyInstDlg.instName());
    copyTask->setGroup(copyInstDlg.instGroup());
    copyTask->setIcon(copyInstDlg.iconKey());
    unique_qobject_ptr<Task> task(APPLICATION->instances()->wrapInstanceTask(copyTask));
    runModalTask(task.get());
}

void MainWindow::addInstance(const QString& url, const QMap<QString, QString>& extra_info)
{
    QString groupName;
    do {
        QObject* obj = sender();
        if (!obj)
            break;
        QAction* action = qobject_cast<QAction*>(obj);
        if (!action)
            break;
        auto map = action->data().toMap();
        if (!map.contains("group"))
            break;
        groupName = map["group"].toString();
    } while (0);

    if (groupName.isEmpty()) {
        groupName = APPLICATION->settings()->get("LastUsedGroupForNewInstance").toString();
    }

    NewInstanceDialog newInstDlg(groupName, url, extra_info, this);
    if (!newInstDlg.exec())
        return;

    APPLICATION->settings()->set("LastUsedGroupForNewInstance", newInstDlg.instGroup());
    APPLICATION->settings()->set("LastUsedInstDirForNewInstance", newInstDlg.instDir());

    InstanceTask* creationTask = newInstDlg.extractTask();
    if (creationTask) {
        instanceFromInstanceTask(creationTask);
    }
}

void MainWindow::on_actionAddInstance_triggered()
{
    addInstance();
}

void MainWindow::processURLs(QList<QUrl> urls)
{
    // NOTE: This loop only processes one dropped file!
    for (auto& url : urls) {
        if (url.isEmpty() || url.toString().trimmed().isEmpty())
            continue;

        qDebug() << "Processing" << url;

        // The isLocalFile() check below doesn't work as intended without an explicit scheme.
        if (url.scheme().isEmpty())
            url.setScheme("file");

        ModPlatform::IndexedVersion version;
        QMap<QString, QString> extra_info;
        QUrl local_url;
        if (!url.isLocalFile()) {  // download the remote resource and identify
            if (url.scheme().compare("modrinth", Qt::CaseInsensitive) == 0) {
                const auto packId = ModrinthAPI::getModpackIdFromUrl(url);
                if (!packId.isEmpty()) {
                    extra_info.insert("pack_id", packId);
                    addInstance(url.toString(), extra_info);
                } else {
                    CustomMessageBox::selectable(
                        this, tr("Error"),
                        tr("Unsupported Modrinth link.\n\nPrism Launcher currently only supports modpack links such as "
                           "modrinth://modpack/fabulously-optimized."),
                        QMessageBox::Critical)
                        ->show();
                }
                continue;
            }

            const bool isExternalURLImport = (url.host().toLower() == "import") || (url.path().startsWith("/import", Qt::CaseInsensitive));

            QUrl dl_url;
            if (url.scheme() == "curseforge" || (url.scheme() == BuildConfig.LAUNCHER_APP_BINARY_NAME && url.host() == "install")) {
                // need to find the download link for the modpack / resource
                // format of url curseforge://install?addonId=IDHERE&fileId=IDHERE
                // format of url binaryname://install?platform=curseforge&addonId=IDHERE&fileId=IDHERE
                QUrlQuery query(url);

                // check if this is a binaryname:// url
                if (url.scheme() == BuildConfig.LAUNCHER_APP_BINARY_NAME) {
                    // check this is an curseforge platform request
                    if (query.queryItemValue("platform").toLower() != "curseforge") {
                        qDebug() << "Invalid mod distribution platform:" << query.queryItemValue("platform");
                        continue;
                    }
                }

                if (query.allQueryItemValues("addonId").isEmpty() || query.allQueryItemValues("fileId").isEmpty()) {
                    qDebug() << "Invalid curseforge link:" << url;
                    continue;
                }

                auto addonId = query.allQueryItemValues("addonId")[0];
                auto fileId = query.allQueryItemValues("fileId")[0];

                extra_info.insert("pack_id", addonId);
                extra_info.insert("pack_version_id", fileId);

                auto [job, array] = FlameAPI::getFile(addonId, fileId);

                connect(job.get(), &Task::failed, this, [this](const QString& reason) {
                    CustomMessageBox::selectable(this, tr("Error"), reason, QMessageBox::Critical)->show();
                });
                connect(job.get(), &Task::succeeded, this, [this, array, addonId, fileId, &dl_url, &version] {
                    qDebug() << "Returned CFURL Json:\n" << array->toStdString().c_str();
                    auto doc = Json::requireDocument(*array);
                    if (!doc) {
                        CustomMessageBox::selectable(this, tr("Error"), doc.error(), QMessageBox::Critical)->show();
                        return;
                    }
                    auto data = doc->object()["data"].toObject();
                    // No way to find out if it's a mod or a modpack before here
                    // And also we need to check if it ends with .zip, instead of any better way
                    auto versionRes = FlameMod::loadIndexedPackVersion(data);
                    if (!versionRes) {
                        CustomMessageBox::selectable(this, tr("Error"), versionRes.error(), QMessageBox::Critical)->show();
                        return;
                    }
                    version = versionRes.value();
                    auto fileName = version.fileName;

                    // Have to use ensureString then use QUrl to get proper url encoding
                    dl_url = QUrl(version.downloadUrl);
                    if (!dl_url.isValid()) {
                        CustomMessageBox::selectable(
                            this, tr("Error"),
                            tr("The modpack, mod, or resource %1 is blocked for third-parties! Please download it manually.").arg(fileName),
                            QMessageBox::Critical)
                            ->show();
                        return;
                    }
                });

                {  // drop stack
                    ProgressDialog dlUrlDialod(this);
                    dlUrlDialod.showSkipButton();
                    dlUrlDialod.execWithTask(job.get());
                }

            } else if (url.scheme() == BuildConfig.LAUNCHER_APP_BINARY_NAME && !isExternalURLImport) {
                QVariantMap receivedData;
                const QUrlQuery query(url.query());
                const auto items = query.queryItems();
                for (auto it = items.begin(), end = items.end(); it != end; ++it)
                    receivedData.insert(it->first, it->second);
                emit APPLICATION->oauthReplyRecieved(receivedData);
                continue;
            } else if ((url.scheme() == "prismlauncher" || url.scheme() == BuildConfig.LAUNCHER_APP_BINARY_NAME) && isExternalURLImport) {
                // PrismLauncher URL protocol modpack import
                // works for any prism fork
                // preferred import format: prismlauncher://import?url=ENCODED
                const auto host = url.host().toLower();
                const auto path = url.path();

                QString encodedTarget;

                {
                    QUrlQuery query(url);
                    const auto values = query.allQueryItemValues("url");
                    if (!values.isEmpty()) {
                        encodedTarget = values.first();
                    }
                }

                // alternative import format: prismlauncher://import/ENCODED
                if (encodedTarget.isEmpty()) {
                    QString p = path;

                    if (p.startsWith("/import/", Qt::CaseInsensitive)) {
                        p = p.mid(QString("/import/").size());
                    } else if (host == "import" && p.startsWith("/")) {
                        p = p.mid(1);
                    }

                    if (!p.isEmpty() && p != "/import") {
                        encodedTarget = p;
                    }
                }

                if (encodedTarget.isEmpty()) {
                    CustomMessageBox::selectable(this, tr("Error"), tr("Invalid import link: missing 'url' parameter."),
                                                 QMessageBox::Critical)
                        ->show();
                    continue;
                }

                const QString decodedStr = QUrl::fromPercentEncoding(encodedTarget.toUtf8()).trimmed();

                QUrl target = QUrl::fromUserInput(decodedStr);

                // Validate: only allow http(s)
                if (!target.isValid() || (target.scheme() != "https" && target.scheme() != "http")) {
                    CustomMessageBox::selectable(this, tr("Error"), tr("Invalid import link: URL must be http(s)."), QMessageBox::Critical)
                        ->show();
                    continue;
                }

                const auto res = QMessageBox::question(
                    this, tr("Install modpack"),
                    tr("Do you want to download and import a modpack from:\n%1\n\nURL:\n%2").arg(target.host(), target.toString()),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
                if (res != QMessageBox::Yes) {
                    continue;
                }

                dl_url = target;
            } else {
                dl_url = url;
            }

            if (!dl_url.isValid()) {
                continue;  // no valid url to download this resource
            }

            const QString path = dl_url.host() + '/' + dl_url.path();
            auto entry = APPLICATION->metacache()->resolveEntry("general", path);
            entry->setStale(true);
            auto dl_job = unique_qobject_ptr<NetJob>(new NetJob(tr("Modpack download"), APPLICATION->network()));
            dl_job->addNetAction(Net::ApiRequest::makeCached(dl_url, entry));
            auto archivePath = entry->getFullPath();

            bool dl_success = false;
            connect(dl_job.get(), &Task::failed, this,
                    [this](QString reason) { CustomMessageBox::selectable(this, tr("Error"), reason, QMessageBox::Critical)->show(); });
            connect(dl_job.get(), &Task::succeeded, this, [&dl_success] { dl_success = true; });

            {  // drop stack
                ProgressDialog dlUrlDialod(this);
                dlUrlDialod.showSkipButton();
                dlUrlDialod.execWithTask(dl_job.get());
            }

            if (!dl_success) {
                continue;  // no local file to identify
            }
            local_url = QUrl::fromLocalFile(archivePath);

        } else {
            local_url = url;
        }

        auto localFileName = QDir::toNativeSeparators(local_url.toLocalFile());
        QFileInfo localFileInfo(localFileName);

        if (localFileName.isEmpty() || !localFileInfo.exists()) {
            qDebug() << "Ignoring invalid path" << localFileName;
            continue;
        }

        auto type = ResourceUtils::identify(localFileInfo);

        if (ModPlatform::ResourceTypeUtils::g_VALID_RESOURCES.count(type) == 0) {  // probably instance/modpack
            addInstance(localFileName, extra_info);
            continue;
        }

        if (APPLICATION->instances()->count() <= 0) {
            CustomMessageBox::selectable(this, tr("No instance!"),
                                         tr("No instance available to add the resource to.\nPlease create a new instance before "
                                            "attempting to install this resource again."),
                                         QMessageBox::Critical)
                ->show();
            continue;
        }
        ImportResourceDialog dlg(localFileName, type, this);

        if (dlg.exec() != QDialog::Accepted)
            continue;

        qDebug() << "Adding resource" << localFileName << "to" << dlg.selectedInstanceKey;

        auto inst = APPLICATION->instances()->getInstanceById(dlg.selectedInstanceKey);
        auto minecraftInst = inst;

        switch (type) {
            case ModPlatform::ResourceType::ResourcePack:
                minecraftInst->resourcePackList()->installResourceWithFlameMetadata(localFileName, version);
                break;
            case ModPlatform::ResourceType::TexturePack:
                minecraftInst->texturePackList()->installResourceWithFlameMetadata(localFileName, version);
                break;
            case ModPlatform::ResourceType::DataPack:
                qWarning() << "Importing of Data Packs not supported at this time. Ignoring" << localFileName;
                break;
            case ModPlatform::ResourceType::Mod:
                minecraftInst->loaderModList()->installResourceWithFlameMetadata(localFileName, version);
                break;
            case ModPlatform::ResourceType::ShaderPack:
                minecraftInst->shaderPackList()->installResourceWithFlameMetadata(localFileName, version);
                break;
            case ModPlatform::ResourceType::World:
                minecraftInst->worldList()->installWorld(localFileInfo);
                break;
            case ModPlatform::ResourceType::Unknown:
            default:
                qDebug() << "Can't Identify" << localFileName << "Ignoring it.";
                break;
        }
    }
}

void MainWindow::on_actionREDDIT_triggered()
{
    DesktopServices::openUrl(QUrl(BuildConfig.SUBREDDIT_URL));
}

void MainWindow::on_actionDISCORD_triggered()
{
    DesktopServices::openUrl(QUrl(BuildConfig.DISCORD_URL));
}

void MainWindow::on_actionMATRIX_triggered()
{
    DesktopServices::openUrl(QUrl(BuildConfig.MATRIX_URL));
}

void MainWindow::on_actionChangeInstIcon_triggered()
{
    if (!m_selectedInstance)
        return;

    IconPickerDialog dlg(this);
    dlg.execWithSelection(m_selectedInstance->iconKey());
    if (dlg.result() == QDialog::Accepted) {
        m_selectedInstance->setIconKey(dlg.selectedIconKey);
        auto icon = APPLICATION->icons()->getIcon(dlg.selectedIconKey);
        ui->actionChangeInstIcon->setIcon(icon);
        m_changeIconButton->setIcon(icon);
    }
}

void MainWindow::iconUpdated(QString icon)
{
    if (icon == m_currentInstIcon) {
        updateInstanceToolIcon(icon);
    }
}

void MainWindow::updateInstanceToolIcon(QString new_icon)
{
    m_currentInstIcon = new_icon;
    auto icon = APPLICATION->icons()->getIcon(m_currentInstIcon);
    ui->actionChangeInstIcon->setIcon(icon);
    m_changeIconButton->setIcon(icon);
}

void MainWindow::setSelectedInstanceById(const QString& id)
{
    if (id.isNull())
        return;
    const QModelIndex index = APPLICATION->instances()->getInstanceIndexById(id);
    if (index.isValid()) {
        QModelIndex selectionIndex = proxymodel->mapFromSource(index);
        view->selectionModel()->setCurrentIndex(selectionIndex, QItemSelectionModel::ClearAndSelect);
        updateStatusCenter();
    }
}

void MainWindow::on_actionChangeInstGroup_triggered()
{
    if (!m_selectedInstance)
        return;

    InstanceId instId = m_selectedInstance->id();
    QString src(APPLICATION->instances()->getInstanceGroup(instId));

    QStringList groups = APPLICATION->instances()->getGroups();
    groups.prepend("");
    int index = groups.indexOf(src);
    bool ok = false;
    QString dst = QInputDialog::getItem(this, tr("Group name"), tr("Enter a new group name."), groups, index, true, &ok);
    dst = dst.simplified();

    if (ok) {
        APPLICATION->instances()->setInstanceGroup(instId, dst);
    }
}

void MainWindow::deleteGroup(QString group)
{
    Q_ASSERT(!group.isEmpty());

    const int reply = QMessageBox::question(this, tr("Delete group"), tr("Are you sure you want to delete the group '%1'?").arg(group),
                                            QMessageBox::Yes | QMessageBox::No);
    if (reply == QMessageBox::Yes)
        APPLICATION->instances()->deleteGroup(group);
}

void MainWindow::setGroupIcon(QString group)
{
    Q_ASSERT(!group.isEmpty());

    InstanceList* instances = APPLICATION->instances();

    IconPickerDialog dlg(this);
    dlg.execWithSelection(instances->getGroupIconKey(group));

    if (dlg.result() == QDialog::Accepted) {
        instances->setGroupIconKey(group, dlg.selectedIconKey);
        view->updateGeometries();
        view->viewport()->update();
    }
}

void MainWindow::removeGroupIcon(QString group)
{
    Q_ASSERT(!group.isEmpty());

    InstanceList* instances = APPLICATION->instances();
    instances->setGroupIconKey(group, "");
    view->updateGeometries();
    view->viewport()->update();
}

void MainWindow::renameGroup(QString group)
{
    Q_ASSERT(!group.isEmpty());

    QString name = QInputDialog::getText(this, tr("Rename group"), tr("Enter a new group name."), QLineEdit::Normal, group);
    name = name.simplified();
    if (name.isNull() || name == group)
        return;

    const bool empty = name.isEmpty();
    const bool duplicate = APPLICATION->instances()->getGroups().contains(name, Qt::CaseInsensitive) && group.toLower() != name.toLower();

    if (empty || duplicate) {
        QMessageBox::warning(this, tr("Cannot rename group"), empty ? tr("Cannot set empty name.") : tr("Group already exists. :/"));
        return;
    }

    APPLICATION->instances()->renameGroup(group, name);
}

void MainWindow::undoTrashInstance()
{
    if (!APPLICATION->instances()->undoTrashInstance())
        QMessageBox::warning(
            this, tr("Failed to undo trashing instance"),
            tr("Some instances and shortcuts could not be restored.\nPlease check your trashbin to manually restore them."));
    ui->actionUndoTrashInstance->setEnabled(APPLICATION->instances()->trashedSomething());
}

void MainWindow::on_actionViewLauncherRootFolder_triggered()
{
    DesktopServices::openPath(".");
}

void MainWindow::on_actionViewInstanceFolder_triggered()
{
    QString str = APPLICATION->settings()->get("InstanceDir").toString();
    DesktopServices::openPath(str);
}

void MainWindow::on_actionViewCentralModsFolder_triggered()
{
    DesktopServices::openPath(APPLICATION->settings()->get("CentralModsDir").toString(), true);
}

void MainWindow::on_actionViewSkinsFolder_triggered()
{
    DesktopServices::openPath(APPLICATION->settings()->get("SkinsDir").toString(), true);
}

void MainWindow::on_actionViewIconThemeFolder_triggered()
{
    DesktopServices::openPath(APPLICATION->themeManager()->getIconThemesFolder().path(), true);
}

void MainWindow::on_actionViewWidgetThemeFolder_triggered()
{
    DesktopServices::openPath(APPLICATION->themeManager()->getApplicationThemesFolder().path(), true);
}

void MainWindow::on_actionViewCatPackFolder_triggered()
{
    DesktopServices::openPath(APPLICATION->themeManager()->getCatPacksFolder().path(), true);
}

void MainWindow::on_actionViewIconsFolder_triggered()
{
    DesktopServices::openPath(APPLICATION->icons()->getDirectory(), true);
}

void MainWindow::on_actionViewLogsFolder_triggered()
{
    DesktopServices::openPath("logs", true);
}

void MainWindow::on_actionViewJavaFolder_triggered()
{
    DesktopServices::openPath(APPLICATION->javaPath(), true);
}

void MainWindow::on_actionViewTemplateFolder_triggered()
{
    DesktopServices::openPath(APPLICATION->settings()->get("TemplateDir").toString(), true);
}

void MainWindow::refreshInstances()
{
    APPLICATION->instances()->loadList();
}

void MainWindow::checkForUpdates()
{
    if (APPLICATION->updaterEnabled()) {
        APPLICATION->triggerUpdateCheck();
    } else {
        qWarning() << "Updater not set up. Cannot check for updates.";
    }
}

void MainWindow::on_actionSettings_triggered()
{
    APPLICATION->ShowGlobalSettings(this, "global-settings");
}

void MainWindow::globalSettingsClosed()
{
    proxymodel->invalidate();
    proxymodel->sort(0);
    updateMainToolBar();
    updateLaunchButton();
    updateThemeMenu();
    updateStatusCenter();
    updateCatState();
    updateLibrary();
    // This needs to be done to prevent UI elements disappearing in the event the config is changed
    // but Prism Launcher exits abnormally, causing the window state to never be saved:
    APPLICATION->settings()->set("MainWindowState", toolbarState());
    update();
}

void MainWindow::on_actionEditInstance_triggered()
{
    if (!m_selectedInstance)
        return;

    if (m_selectedInstance->canEdit()) {
        APPLICATION->showInstanceWindow(m_selectedInstance);
    } else {
        CustomMessageBox::selectable(this, tr("Instance not editable"),
                                     tr("This instance is not editable. It may be broken, invalid, or too old. Check logs for details."),
                                     QMessageBox::Critical)
            ->show();
    }
}

void MainWindow::on_actionManageSkins_triggered()
{
    if (!MSALoginDialog::hasConfiguration())
        return;
    auto account = APPLICATION->accounts()->defaultAccount();

    if (account && (account->accountType() == AccountType::MSA) && !account->isActive()) {
        SkinManageDialog dialog(this, account);
        dialog.exec();
    }
}

void MainWindow::on_actionManageAccounts_triggered()
{
    APPLICATION->ShowGlobalSettings(this, "accounts");
}

void MainWindow::on_actionReportBug_triggered()
{
    DesktopServices::openUrl(QUrl(BuildConfig.BUG_TRACKER_URL));
}

void MainWindow::on_actionClearMetadata_triggered()
{
    // This if contains side effects!
    if (!APPLICATION->metacache()->evictAll()) {
        CustomMessageBox::selectable(this, tr("Error"),
                                     tr("Metadata cache clear Failed!\nTo clear the metadata cache manually, press Folders -> Launcher "
                                        "Data, and after closing the launcher delete the folder named \"meta\"\n"),
                                     QMessageBox::Warning)
            ->show();
    }

    APPLICATION->metacache()->SaveNow();
}

#ifdef Q_OS_MACOS
void MainWindow::on_actionAddToPATH_triggered()
{
    auto binaryPath = APPLICATION->applicationFilePath();
    auto targetPath = QString("/usr/local/bin/%1").arg(BuildConfig.LAUNCHER_APP_BINARY_NAME);
    qDebug() << "Symlinking" << binaryPath << "to" << targetPath;

    QStringList args;
    args << "-e";
    args << QString("do shell script \"mkdir -p /usr/local/bin && ln -sf '%1' '%2'\" with administrator privileges")
                .arg(binaryPath, targetPath);
    auto outcome = QProcess::execute("/usr/bin/osascript", args);
    if (!outcome) {
        QMessageBox::information(this, tr("Successfully added %1 to PATH").arg(BuildConfig.LAUNCHER_DISPLAYNAME),
                                 tr("%1 was successfully added to your PATH. You can now start it by running `%2`.")
                                     .arg(BuildConfig.LAUNCHER_DISPLAYNAME, BuildConfig.LAUNCHER_APP_BINARY_NAME));
    } else {
        QMessageBox::critical(this, tr("Failed to add %1 to PATH").arg(BuildConfig.LAUNCHER_DISPLAYNAME),
                              tr("An error occurred while trying to add %1 to PATH").arg(BuildConfig.LAUNCHER_DISPLAYNAME));
    }
}
#endif

void MainWindow::on_actionOpenWiki_triggered()
{
    DesktopServices::openUrl(QUrl(BuildConfig.WIKI_URL));
}

void MainWindow::on_actionMoreNews_triggered()
{
    auto entries = m_newsChecker->getNewsEntries();
    NewsDialog news_dialog(entries, this);
    news_dialog.exec();
}

void MainWindow::newsButtonClicked()
{
    auto entries = m_newsChecker->getNewsEntries();
    NewsDialog news_dialog(entries, this);
    news_dialog.toggleArticleList();
    news_dialog.exec();
}

void MainWindow::onCatChanged(int)
{
    setCatBackground(APPLICATION->settings()->get("TheCat").toBool());
}

void MainWindow::on_actionAbout_triggered()
{
    AboutDialog dialog(this);
    dialog.exec();
}

void MainWindow::on_actionDeleteInstance_triggered()
{
    if (!m_selectedInstance) {
        return;
    }

    if (m_selectedInstance->isRunning()) {
        CustomMessageBox::selectable(this, tr("Cannot Delete Running Instance"),
                                     tr("The selected instance is currently running and cannot be deleted. Please stop the instance before "
                                        "attempting to delete it."),
                                     QMessageBox::Warning, QMessageBox::Ok)
            ->exec();
        return;
    }
    auto id = m_selectedInstance->id();

    QString shortcutStr;
    auto shortcuts = m_selectedInstance->shortcuts();
    if (!shortcuts.isEmpty())
        shortcutStr = tr(" and its %n registered shortcut(s)", "", shortcuts.size());
    auto response = CustomMessageBox::selectable(this, tr("Confirm Deletion"),
                                                 tr("You are about to delete \"%1\"%2.\n"
                                                    "This may be permanent and will completely delete the instance.\n\n"
                                                    "Are you sure?")
                                                     .arg(m_selectedInstance->name(), shortcutStr),
                                                 QMessageBox::Warning, QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                        ->exec();

    if (response != QMessageBox::Yes)
        return;

    if (!checkLinkedInstances(id, this, tr("Deleting")))
        return;

    if (APPLICATION->instances()->trashInstance(id)) {
        ui->actionUndoTrashInstance->setEnabled(APPLICATION->instances()->trashedSomething());
    } else {
        APPLICATION->instances()->deleteInstance(id);
    }
    APPLICATION->settings()->set("SelectedInstance", QString());
    selectionBad();
}

void MainWindow::on_actionExportInstanceZip_triggered()
{
    if (m_selectedInstance) {
        ExportInstanceDialog dlg(m_selectedInstance, this);
        dlg.exec();
    }
}

void MainWindow::on_actionExportInstanceMrPack_triggered()
{
    if (m_selectedInstance) {
        ExportPackDialog dlg(m_selectedInstance, this);
        dlg.exec();
    }
}

void MainWindow::on_actionExportInstanceFlamePack_triggered()
{
    if (m_selectedInstance) {
        if (auto cmp = m_selectedInstance->getPackProfile()->getComponent("net.minecraft");
            cmp && cmp->getVersionFile() && cmp->getVersionFile()->type == "snapshot") {
            QMessageBox msgBox(this);
            msgBox.setText("Snapshots are currently not supported by CurseForge modpacks.");
            msgBox.exec();
            return;
        }
        ExportPackDialog dlg(m_selectedInstance, this, ModPlatform::ResourceProvider::FLAME);
        dlg.exec();
    }
}

void MainWindow::on_actionRenameInstance_triggered()
{
    if (m_selectedInstance) {
        view->edit(view->currentIndex());
    }
}

void MainWindow::on_actionViewSelectedInstFolder_triggered()
{
    if (m_selectedInstance) {
        QString str = m_selectedInstance->instanceRoot();
        DesktopServices::openPath(QFileInfo(str));
    }
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    // Save the window state and geometry.
    APPLICATION->settings()->set("MainWindowState", toolbarState());
    APPLICATION->settings()->set("MainWindowGeometry", QString::fromUtf8(saveGeometry().toBase64()));
    event->accept();
    emit isClosing();
}

void MainWindow::showEvent(QShowEvent* event)
{
    QMainWindow::showEvent(event);
    if (!m_libraryShown) {
        m_libraryShown = true;
        updateMainToolBar();
        const auto existingGeometry = APPLICATION->settings()->get("MainWindowGeometry").toString();
        if (m_deepFreezeMode && existingGeometry.isEmpty())
            resize(screen() ? QSize(1160, 796).boundedTo(screen()->availableGeometry().size()) : QSize(1160, 796));
        view->setFocus();
    }
    resizeLibrary();
}

void MainWindow::resizeEvent(QResizeEvent* event)
{
    QMainWindow::resizeEvent(event);
    resizeLibrary();
}

QString MainWindow::toolbarState() const
{
    // Do not store the temporary toolbar visibility of the custom home.
    const auto state = m_deepFreezeMode ? m_classicToolbarsState : saveState();
    return QString::fromUtf8(state.toBase64());
}

void MainWindow::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::LanguageChange) {
        retranslateUi();
    }
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::DevicePixelRatioChange)
        resizeLibrary();
}

void MainWindow::instanceActivated(QModelIndex index)
{
    if (!index.isValid())
        return;
    QString id = index.data(InstanceList::InstanceIDRole).toString();
    MinecraftInstance* inst = APPLICATION->instances()->getInstanceById(id);
    if (!inst)
        return;

    if (APPLICATION->settings()->get("EditInstanceOnDoubleClick").toBool()) {
        if (inst->canEdit()) {
            APPLICATION->showInstanceWindow(inst);
        } else {
            CustomMessageBox::selectable(
                this, tr("Instance not editable"),
                tr("This instance is not editable. It may be broken, invalid, or too old. Check logs for details."), QMessageBox::Critical)
                ->show();
        }
        return;
    }
    APPLICATION->launch(inst);
}

void MainWindow::on_actionLaunchInstance_triggered()
{
    if (m_selectedInstance && !m_selectedInstance->isRunning()) {
        APPLICATION->launch(m_selectedInstance);
    }
}

void MainWindow::on_actionKillInstance_triggered()
{
    if (m_selectedInstance && m_selectedInstance->isRunning()) {
        APPLICATION->kill(m_selectedInstance);
    }
}

void MainWindow::on_actionCreateInstanceShortcut_triggered()
{
    if (!m_selectedInstance)
        return;

    CreateShortcutDialog shortcutDlg(m_selectedInstance, this);
    if (!shortcutDlg.exec())
        return;
    shortcutDlg.createShortcut();
}

void MainWindow::taskEnd()
{
    QObject* sender = QObject::sender();
    if (sender == m_versionLoadTask)
        m_versionLoadTask = NULL;

    sender->deleteLater();
}

void MainWindow::startTask(Task* task)
{
    connect(task, &Task::succeeded, this, &MainWindow::taskEnd);
    connect(task, &Task::failed, this, &MainWindow::taskEnd);
    task->start();
}

void MainWindow::instanceChanged(const QModelIndex& current, [[maybe_unused]] const QModelIndex& previous)
{
    if (!current.isValid()) {
        APPLICATION->settings()->set("SelectedInstance", QString());
        selectionBad();
        return;
    }
    if (m_selectedInstance) {
        disconnect(m_selectedInstance, &BaseInstance::runningStatusChanged, this, &MainWindow::refreshCurrentInstance);
        disconnect(m_selectedInstance, &BaseInstance::profilerChanged, this, &MainWindow::refreshCurrentInstance);
    }
    QString id = current.data(InstanceList::InstanceIDRole).toString();
    m_selectedInstance = APPLICATION->instances()->getInstanceById(id);
    if (m_selectedInstance) {
        ui->instanceToolBar->setEnabled(true);
        setInstanceActionsEnabled(true);
        ui->actionLaunchInstance->setEnabled(m_selectedInstance->canLaunch());

        ui->actionKillInstance->setEnabled(m_selectedInstance->isRunning());
        ui->actionExportInstance->setEnabled(m_selectedInstance->canExport());
        m_nameLabel->setText(m_selectedInstance->name());
        m_statusLeft->setText(m_selectedInstance->getStatusbarDescription());
        updateStatusCenter();
        updateInstanceToolIcon(m_selectedInstance->iconKey());

        updateLaunchButton();
        updateLibrary();

        APPLICATION->settings()->set("SelectedInstance", m_selectedInstance->id());

        connect(m_selectedInstance, &BaseInstance::runningStatusChanged, this, &MainWindow::refreshCurrentInstance);
        connect(m_selectedInstance, &BaseInstance::profilerChanged, this, &MainWindow::refreshCurrentInstance);
    } else {
        APPLICATION->settings()->set("SelectedInstance", QString());
        selectionBad();
        return;
    }
}

void MainWindow::instanceSelectRequest(QString id)
{
    setSelectedInstanceById(id);
}

void MainWindow::instanceDataChanged(const QModelIndex& topLeft, const QModelIndex& bottomRight)
{
    auto current = view->selectionModel()->currentIndex();
    QItemSelection test(topLeft, bottomRight);
    if (test.contains(current)) {
        instanceChanged(current, current);
    }
}

void MainWindow::selectionBad()
{
    // start by reseting everything...
    m_selectedInstance = nullptr;
    m_statusLeft->setText(tr("No instance selected"));

    statusBar()->clearMessage();
    ui->instanceToolBar->setEnabled(false);
    setInstanceActionsEnabled(false);
    updateLaunchButton();
    m_nameLabel->setText(tr("No Instance Selected"));
    updateInstanceToolIcon("default");
    updateLibrary();

    // ...and then see if we can enable the previously selected instance
    setSelectedInstanceById(APPLICATION->settings()->get("SelectedInstance").toString());
}

void MainWindow::checkInstancePathForProblems()
{
    QString instanceFolder = APPLICATION->settings()->get("InstanceDir").toString();
    if (FS::checkProblemticPathJava(QDir(instanceFolder))) {
        QMessageBox warning(this);
        warning.setText(tr("Your instance folder contains \'!\' and this is known to cause Java problems!"));
        warning.setInformativeText(tr("You have now two options: <br/>"
                                      " - change the instance folder in the settings <br/>"
                                      " - move this installation of %1 to a different folder")
                                       .arg(BuildConfig.LAUNCHER_DISPLAYNAME));
        warning.setDefaultButton(QMessageBox::Ok);
        warning.exec();
    }
    auto tempFolderText =
        tr("This is a problem: <br/>"
           " - The launcher will likely be deleted without warning by the operating system <br/>"
           " - close the launcher now and extract it to a real location, not a temporary folder");
    QString pathfoldername = QDir(instanceFolder).absolutePath();
    if (pathfoldername.contains("Rar$", Qt::CaseInsensitive)) {
        QMessageBox warning(this);
        warning.setText(tr("Your instance folder contains \'Rar$\' - that means you haven't extracted the launcher archive!"));
        warning.setInformativeText(tempFolderText);
        warning.setDefaultButton(QMessageBox::Ok);
        warning.exec();
    } else if (pathfoldername.startsWith(QDir::tempPath()) || pathfoldername.contains("/TempState/")) {
        QMessageBox warning(this);
        warning.setText(tr("Your instance folder is in a temporary folder: \'%1\'!").arg(QDir::tempPath()));
        warning.setInformativeText(tempFolderText);
        warning.setDefaultButton(QMessageBox::Ok);
        warning.exec();
    }
}

void MainWindow::updateStatusCenter()
{
    m_statusCenter->setVisible(APPLICATION->settings()->get("ShowGlobalGameTime").toBool());

    int64_t timePlayed = APPLICATION->instances()->getTotalPlayTime();
    if (timePlayed > 0) {
        m_statusCenter->setText(
            tr("Total playtime: %1")
                .arg(Time::prettifyDuration(timePlayed, APPLICATION->settings()->get("ShowGameTimeWithoutDays").toBool())));
    }
}
// "Instance actions" are actions that require an instance to be selected (i.e. "new instance" is not here)
// Actions that also require other conditions (e.g. a running instance) won't be changed.
void MainWindow::setInstanceActionsEnabled(bool enabled)
{
    ui->actionEditInstance->setEnabled(enabled);
    ui->actionChangeInstGroup->setEnabled(enabled);
    ui->actionViewSelectedInstFolder->setEnabled(enabled);
    ui->actionExportInstance->setEnabled(enabled);
    ui->actionDeleteInstance->setEnabled(enabled);
    ui->actionCopyInstance->setEnabled(enabled);
    ui->actionCreateInstanceShortcut->setEnabled(enabled);
}

void MainWindow::refreshCurrentInstance()
{
    auto current = view->selectionModel()->currentIndex();
    instanceChanged(current, current);
}

void MainWindow::updateInstanceToolBarOrientation(Qt::Orientation orientation)
{
    ui->instanceToolBar->removeAction(ui->actionRenameInstance);
    ui->instanceToolBar->removeAction(ui->actionChangeInstIcon);

    if (orientation == Qt::Vertical) {
        m_instanceInfoWidget->setVisible(true);
    } else {
        m_instanceInfoWidget->setVisible(false);
        ui->instanceToolBar->insertActionBefore(m_instanceToolBarTopSeparator, ui->actionRenameInstance);
        ui->instanceToolBar->insertActionBefore(m_instanceToolBarTopSeparator, ui->actionChangeInstIcon);
    }
    // HACK: sync size (no, I don't know why this works)
    ui->instanceToolBar->resize(0, 0);
}

void MainWindow::handleInstanceRename(const QString& before, const QString& after)
{
    const auto newRoot = askToUpdateInstanceDirName(m_selectedInstance, before, after, this);
    if (newRoot.isEmpty()) {
        return;
    }

    auto oldID = m_selectedInstance->id();
    auto newID = QFileInfo(newRoot).fileName();
    QString origGroup(APPLICATION->instances()->getInstanceGroup(oldID));
    bool syncGroup = origGroup != GroupId() && oldID != newID;
    if (syncGroup) {
        APPLICATION->instances()->setInstanceGroup(oldID, GroupId());
    }

    refreshInstances();
    setSelectedInstanceById(newID);

    if (syncGroup) {
        APPLICATION->instances()->setInstanceGroup(newID, origGroup);
    }
}

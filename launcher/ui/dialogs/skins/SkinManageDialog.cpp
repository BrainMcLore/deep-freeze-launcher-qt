// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2023-2024 Trial97 <alexandru.tripon97@gmail.com>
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
 */

#include "SkinManageDialog.h"
#include "SkinChangeSequence.h"
#include "ui/dialogs/skins/draw/SkinOpenGLWindow.h"
#include "ui_SkinManageDialog.h"

#include <FileSystem.h>
#include <QAction>
#include <QDateTime>
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeyEvent>
#include <QListView>
#include <QMenu>
#include <QMimeDatabase>
#include <QPainter>
#include <QPointer>
#include <QSignalBlocker>
#include <QTemporaryFile>
#include <QTimer>
#include <utility>
#include <QUrl>

#include "Application.h"
#include "DesktopServices.h"
#include "QObjectPtr.h"
#include "settings/SettingsObject.h"

#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/AuthFlow.h"
#include "minecraft/auth/AuthPolicy.h"
#include "minecraft/auth/Parsers.h"
#include "minecraft/skins/SkinList.h"
#include "minecraft/skins/SkinModel.h"
#include "minecraft/skins/SkinPreviewPolicy.h"
#include "minecraft/skins/SkinRequests.h"

#include "net/Request.h"
#include "tasks/Task.h"

#include "ui/dialogs/CustomMessageBox.h"
#include "ui/dialogs/ProgressDialog.h"

SkinManageDialog::SkinManageDialog(QWidget* parent, MinecraftAccountPtr acct)
    : QDialog(parent), m_acct(acct), m_ui(new Ui::SkinManageDialog), m_list(this, APPLICATION->settings()->get("SkinsDir").toString())
{
    m_ui->setupUi(this);

    if (SkinOpenGLWindow::hasOpenGL()) {
        m_skinPreview = new SkinOpenGLWindow(this, palette().color(QPalette::Normal, QPalette::Base));
    } else {
        m_skinPreviewLabel = new QLabel(this);
        m_skinPreviewLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    setWindowModality(Qt::WindowModal);

    auto* contentsWidget = m_ui->listView;
    contentsWidget->installEventFilter(this);

    contentsWidget->setAcceptDrops(true);
    contentsWidget->setDropIndicatorShown(true);
    contentsWidget->viewport()->setAcceptDrops(true);
    contentsWidget->setDragDropMode(QAbstractItemView::DropOnly);
    contentsWidget->setDefaultDropAction(Qt::CopyAction);

    contentsWidget->installEventFilter(this);
    contentsWidget->setModel(&m_list);

    connect(contentsWidget, &QAbstractItemView::doubleClicked, this, &SkinManageDialog::activated);

    connect(contentsWidget->selectionModel(), &QItemSelectionModel::selectionChanged, this, &SkinManageDialog::selectionChanged);
    connect(m_ui->listView, &QListView::customContextMenuRequested, this, &SkinManageDialog::show_context_menu);
    connect(m_ui->elytraCB, &QCheckBox::checkStateChanged, this, [this]() {
        if (m_skinPreview) {
            m_skinPreview->setElytraVisible(m_ui->elytraCB->isChecked());
        }
        on_capeCombo_currentIndexChanged(0);
    });

    setupCapes();

    m_ui->buttonBox->button(QDialogButtonBox::Cancel)->setText(tr("Cancel"));
    m_ui->buttonBox->button(QDialogButtonBox::Ok)->setText(tr("OK"));

    if (m_skinPreview) {
        m_ui->skinLayout->insertWidget(0, QWidget::createWindowContainer(m_skinPreview, this));
    } else {
        m_ui->skinLayout->insertWidget(0, m_skinPreviewLabel);
    }
    const auto& skin = m_acct->accountData()->minecraftProfile.skin;
    setMemoryPreview(SkinPreviewPolicy::decodePng(skin.data, SkinPreviewPolicy::Kind::Skin),
                     skin.variant.compare(u"slim", Qt::CaseInsensitive) == 0 ? SkinModel::SLIM : SkinModel::CLASSIC,
                     false);
}

SkinManageDialog::~SkinManageDialog()
{
    delete m_ui;

    delete m_skinPreview;
}

namespace {
QPixmap previewCape(const QImage& capeImage, bool elytra);
}

void SkinManageDialog::activated(QModelIndex index)
{
    if (!index.isValid())
        return;
    selectLibrarySkin(index.data(Qt::UserRole).toString());
    if (m_selection == SkinSelection::Library && m_activeModel)
        accept();
}

void SkinManageDialog::selectionChanged(const QItemSelection& selected, const QItemSelection&)
{
    if (!selected.isEmpty() && !selected.first().indexes().isEmpty())
        selectLibrarySkin(selected.first().indexes().first().data(Qt::UserRole).toString());
}

void SkinManageDialog::selectLibrarySkin(const QString& key)
{
    const auto* skin = m_list.skin(key);
    if (!skin || !skin->isValid())
        return;
    m_selection = SkinSelection::Library;
    m_selectedSkinKey = key;
    m_exportPixels = QImage();
    m_activeModel = *skin;
    updatePreview();
}

void SkinManageDialog::setMemoryPreview(QImage image, SkinModel::Model model, bool remote)
{
    m_selection = remote ? SkinSelection::Remote : SkinSelection::Current;
    m_selectedSkinKey.clear();
    m_ui->listView->clearSelection();
    m_ui->listView->setCurrentIndex(QModelIndex());
    m_activeModel.reset();
    m_exportPixels = std::move(image);
    if (!m_exportPixels.isNull())
        m_activeModel.emplace(m_exportPixels, model);
    updatePreview();
}

void SkinManageDialog::updatePreview()
{
    const auto capeId = m_ui->capeCombo->currentData().toString();
    const auto cape = m_capes.value(capeId);
    if (cape.isNull()) {
        m_ui->capeImage->clear();
    } else {
        const auto icon = previewCape(cape, m_ui->elytraCB->isChecked());
        m_ui->capeImage->setPixmap(icon.scaled(size() * (1. / 3), Qt::KeepAspectRatio, Qt::FastTransformation));
    }
    if (m_activeModel) {
        const QSignalBlocker classic(m_ui->steveBtn);
        const QSignalBlocker slim(m_ui->alexBtn);
        m_ui->steveBtn->setChecked(m_activeModel->getModel() == SkinModel::CLASSIC);
        m_ui->alexBtn->setChecked(m_activeModel->getModel() == SkinModel::SLIM);
        // This is a dialog-owned render copy, not a row in the local library.
        m_activeModel->setCapeId(capeId);
    }
    if (m_skinPreview) {
        m_skinPreview->updateScene(getSelectedSkin());
        m_skinPreview->updateCape(cape);
    } else if (m_skinPreviewLabel) {
        if (m_activeModel) {
            m_skinPreviewLabel->setPixmap(QPixmap::fromImage(m_activeModel->getPreview())
                .scaled(m_skinPreviewLabel->size(), Qt::KeepAspectRatio, Qt::FastTransformation));
        } else {
            m_skinPreviewLabel->clear();
        }
    }

    m_ui->savePreviewBtn->setEnabled(m_selection != SkinSelection::Library && !m_exportPixels.isNull());
    m_ui->buttonBox->button(QDialogButtonBox::Ok)->setEnabled(m_selection == SkinSelection::Current ||
        (m_selection == SkinSelection::Library && m_activeModel.has_value()));
}

void SkinManageDialog::delayed_scroll(QModelIndex modelIndex)
{
    auto* contentsWidget = m_ui->listView;
    contentsWidget->scrollTo(modelIndex);
}

void SkinManageDialog::on_openDirBtn_clicked()
{
    DesktopServices::openPath(m_list.getDir(), true);
}

void SkinManageDialog::on_fileBtn_clicked()
{
    auto filter = QMimeDatabase().mimeTypeForName("image/png").filterString();
    QString rawPath = QFileDialog::getOpenFileName(this, tr("Select Skin Texture"), QString(), filter);
    if (rawPath.isNull()) {
        return;
    }
    auto message = m_list.installSkin(rawPath, {});
    if (!message.isEmpty()) {
        CustomMessageBox::selectable(this, tr("Selected file is not a valid skin"), message, QMessageBox::Critical)->show();
        return;
    }
}
namespace {
QPixmap previewCape(const QImage& capeImage, bool elytra)
{
    if (elytra) {
        auto wing = capeImage.copy(34, 2, 12, 20);
        QImage mirrored = wing.mirrored(true, false);

        QImage combined((wing.width() * 2) + 1, wing.height() + 14, capeImage.format());
        combined.fill(Qt::transparent);

        QPainter painter(&combined);
        painter.drawImage(0, 7, wing);
        painter.drawImage(wing.width() + 1, 7, mirrored);
        painter.end();
        return QPixmap::fromImage(combined.scaled(84, 128, Qt::KeepAspectRatio, Qt::FastTransformation));
    }
    return QPixmap::fromImage(capeImage.copy(1, 1, 10, 16).scaled(80, 128, Qt::IgnoreAspectRatio, Qt::FastTransformation));
}
}  // namespace

void SkinManageDialog::setupCapes()
{
    const auto& profile = m_acct->accountData()->minecraftProfile;
    const QSignalBlocker blockers(m_ui->capeCombo);
    m_ui->capeCombo->clear();
    m_ui->capeCombo->addItem(tr("No Cape"), QString());
    int index = 0;
    for (auto it = profile.capes.cbegin(); it != profile.capes.cend(); ++it) {
        if (it.key().isEmpty() || it.value().id != it.key() || index >= 128)
            continue;
        m_ui->capeCombo->addItem(it.value().alias.left(128), it.key());
        ++index;
    }
    const auto selected = m_ui->capeCombo->findData(profile.currentCape);
    m_ui->capeCombo->setCurrentIndex(selected >= 0 ? selected : 0);
}

void SkinManageDialog::on_capeCombo_currentIndexChanged(int)
{
    updatePreview();
}

void SkinManageDialog::on_steveBtn_toggled(bool checked)
{
    if (m_activeModel) {
        m_activeModel->setModel(checked ? SkinModel::CLASSIC : SkinModel::SLIM);
        updatePreview();
    }
}

namespace {
using SkinChangeSequence::Outcome;
using SkinChangeSequence::Phase;

bool isCurrentSkinAccount(const MinecraftAccountPtr& account, const QString& profile)
{
    auto* const accounts = APPLICATION->accounts();
    if (!account || !accounts || !accounts->protectedStorageUsable() || profile.isEmpty() ||
        account->accountType() != AccountType::MSA || account->profileId() != profile || account->isInUse() ||
        APPLICATION->getMSAClientID().isEmpty()) {
        return false;
    }
    const int row = accounts->findAccountByProfileId(profile);
    return row >= 0 && accounts->at(row) == account;
}

bool canMutateSkin(const MinecraftAccountPtr& account, const QString& profile)
{
    if (!isCurrentSkinAccount(account, profile) || account->isActive() || account->accountState() != AccountState::Online ||
        !account->ownsMinecraft() || !AuthPolicy::printableToken(account->accessToken(), 16, 32768)) {
        return false;
    }
    const auto expires = account->accountData()->yggdrasilToken.notAfter;
    return expires.isValid() && expires > QDateTime::currentDateTimeUtc();
}

Outcome runSkinTaskOnce(Task& task, const QString& title, int timeoutMilliseconds = 0)
{
    if (task.getState() != Task::State::Inactive) {
        return Outcome::Failed;
    }
    ProgressDialog progress;
    progress.setWindowTitle(title);
    progress.showSkipButton(QObject::tr("Cancel"));
    QObject::connect(&task, &Task::aborted, &progress, &QDialog::reject);
    // Start exactly once now. ProgressDialog queues a start for inactive tasks;
    // a cancelled window must not leave such an invocation pending.
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &progress, [&task] {
        if (task.isRunning())
            task.abort();
    });
    task.start();
    if (timeoutMilliseconds > 0 && task.isRunning())
        timeout.start(timeoutMilliseconds);
    const auto result = progress.execWithTask(&task);
    const bool cancelled = task.getState() == Task::State::AbortedByUser || task.isRunning();
    if (task.isRunning()) {
        task.abort();
    }
    if (cancelled) {
        return Outcome::Cancelled;
    }
    return result == QDialog::Accepted && task.wasSuccessful() ? Outcome::Succeeded : Outcome::Failed;
}

Outcome refreshSkinAccount(const MinecraftAccountPtr& account, const QString& profile, const QString& title)
{
    // Do not attach this dialog to or cancel another operation's refresh.
    if (!isCurrentSkinAccount(account, profile) || account->isActive()) {
        return Outcome::Failed;
    }
    const auto refresh = account->refresh();
    return refresh ? runSkinTaskOnce(*refresh, title) : Outcome::Failed;
}

Outcome mutateSkinOnce(const Net::Request::Ptr& request, const QString& title)
{
    if (!request) {
        return Outcome::Failed;
    }
    request->setNetwork(APPLICATION->network());
    // Direct task: no NetJob retry loop, redirect or replay of a mutation.
    return runSkinTaskOnce(*request, title);
}

QByteArray readSkinPreviewBytes(const QUrl& endpoint, const QString& title)
{
    auto [request, body] = Net::Request::makeByteArray(endpoint, Net::Request::Option::Sensitive);
    request->setNetwork(APPLICATION->network());
    if (runSkinTaskOnce(*request, title, 15000) != Outcome::Succeeded ||
        request->error() != QNetworkReply::NoError || request->replyStatusCode() != 200 || body->size() > SkinPreviewPolicy::maxBytes) {
        return {};
    }
    return *body;
}

QImage readSkinTexture(const QUrl& endpoint, SkinPreviewPolicy::Kind kind, bool manual, const QString& title)
{
    const bool allowed = manual ? SkinPreviewPolicy::validManualUrl(endpoint) : SkinPreviewPolicy::validTextureUrl(endpoint);
    return allowed ? SkinPreviewPolicy::decodePng(readSkinPreviewBytes(endpoint, title), kind) : QImage();
}

bool savePreviewCopy(const QImage& pixels, const QString& selected, const QDir& sharedLibrary)
{
    namespace Preview = SkinPreviewPolicy;
    if (!Preview::validDimensions(pixels.size(), Preview::Kind::Skin) || selected.isEmpty())
        return false;
    const auto path = QDir::fromNativeSeparators(selected);
    if (!QDir::isAbsolutePath(path) || QDir::cleanPath(path) != path)
        return false;
#ifdef Q_OS_WIN
    if (path.size() < 4 || path.at(0).toUpper() < u'A' || path.at(0).toUpper() > u'Z' || path.sliced(1, 2) != u":/")
        return false;  // no UNC, device, relative or extended-length names
    constexpr auto compare = Qt::CaseInsensitive;
#else
    constexpr auto compare = Qt::CaseSensitive;
#endif
    const QFileInfo target(path);
    if (!Preview::validPngLeaf(target.fileName()) || target.exists() || target.isSymLink() || target.isJunction())
        return false;
    auto library = sharedLibrary.canonicalPath();
    if (library.isEmpty())
        library = sharedLibrary.absolutePath();
    library = QDir::cleanPath(library);
    const auto libraryPrefix = library.endsWith(u'/') ? library : library + u'/';
    if (path.startsWith(libraryPrefix, compare))
        return false;
    const auto parent = target.dir();
    QDir ancestor(parent);
    for (;;) {
        const QFileInfo dir(ancestor.absolutePath());
        if (!dir.isDir() || dir.isSymLink() || dir.isJunction() ||
            dir.canonicalFilePath().compare(ancestor.absolutePath(), compare) != 0) {
            return false;
        }
        if (ancestor.isRoot())
            break;
        if (!ancestor.cdUp())
            return false;
    }
    QTemporaryFile exportFile(parent.filePath(QStringLiteral(".deep-freeze-preview-XXXXXX")));
    if (!exportFile.open() || !pixels.save(&exportFile, "PNG") || !exportFile.flush())
        return false;
    exportFile.close();
    if (!exportFile.rename(path))
        return false;  // QTemporaryFile never replaces an existing leaf
    exportFile.setAutoRemove(false);
    return true;
}

void reportSkinChange(QWidget* owner, SkinChangeSequence::Result result, bool capeOnly = false)
{
    if (result.phase == Phase::Refresh && result.outcome == Outcome::Cancelled) {
        return;
    }
    QString message;
    switch (result.phase) {
        case Phase::Refresh:
            message = QObject::tr("Could not verify the Minecraft account. No skin or cape request was sent.");
            break;
        case Phase::Primary:
            message = capeOnly ? QObject::tr("Could not confirm the cape change.") :
                QObject::tr("Could not confirm the skin change. The cape was not changed by this operation.");
            break;
        case Phase::Cape:
            message = QObject::tr("The skin was changed, but the cape change was not confirmed.");
            break;
        case Phase::Reload:
            message = QObject::tr("The change completed, but the updated Minecraft profile could not be loaded.");
            break;
        case Phase::Complete:
            return;
    }
    CustomMessageBox::selectable(owner, QObject::tr("Minecraft appearance"), message, QMessageBox::Warning)->exec();
}
}  // namespace

void SkinManageDialog::accept()
{
    if (m_selection == SkinSelection::Remote)
        return;  // Viewing arbitrary/provider data never mutates the account.
    const auto account = m_acct;
    const auto profile = account->profileId();
    const auto cape = m_ui->capeCombo->currentData().toString();
    const QPointer<SkinManageDialog> alive(this);
    const auto refresh = [&] {
        const auto outcome = refreshSkinAccount(account, profile, tr("Verifying Minecraft account"));
        if (outcome != Outcome::Succeeded)
            return outcome;
        return alive && canMutateSkin(account, profile) ? Outcome::Succeeded : Outcome::Failed;
    };
    const auto reload = [&] {
        return alive ? refreshSkinAccount(account, profile, tr("Reloading Minecraft profile")) : Outcome::Cancelled;
    };
    const auto capeRequest = [&] {
        if (!alive || !canMutateSkin(account, profile))
            return Outcome::Failed;
        const auto& current = account->accountData()->minecraftProfile;
        if (cape == current.currentCape)
            return Outcome::Succeeded;
        if (!cape.isEmpty() && !current.capes.contains(cape))
            return Outcome::Failed;
        return mutateSkinOnce(makeCapeChangeRequest(account->accessToken(), cape), tr("Changing cape"));
    };

    if (m_selection == SkinSelection::Current) {
        if (cape == account->accountData()->minecraftProfile.currentCape) {
            QDialog::accept();
            return;
        }
        // A cape-only change never reuploads the current profile skin.
        const auto result = SkinChangeSequence::run(refresh, capeRequest, [] { return Outcome::Succeeded; }, reload);
        if (!alive)
            return;
        if (result.phase != Phase::Complete) {
            reportSkinChange(this, result, true);
            if (alive && result.phase != Phase::Refresh)
                reject();
            return;
        }
        QDialog::accept();
        return;
    }

    const auto selection = m_selectedSkinKey;
    const auto* skin = m_list.skin(selection);
    if (!m_activeModel || !skin || !QFileInfo(skin->getPath()).isFile()) {
        CustomMessageBox::selectable(this, tr("Skin Upload"), tr("The selected skin file is unavailable."), QMessageBox::Warning)->exec();
        return;
    }
    // A folder watcher can rebuild the skin model during a modal refresh.
    const auto path = skin->getPath();
    const auto variant = m_activeModel->getModelString();
    const auto model = m_activeModel->getModel();
    const auto result = SkinChangeSequence::run(
        refresh,
        [&] {
            const auto* current = alive ? m_list.skin(selection) : nullptr;
            if (!current || current->getPath() != path || !canMutateSkin(account, profile))
                return Outcome::Failed;
            if (!cape.isEmpty() && !account->accountData()->minecraftProfile.capes.contains(cape))
                return Outcome::Failed;  // reject the frozen choice before the first mutation
            return mutateSkinOnce(makeSkinUploadRequest(account->accessToken(), path, variant), tr("Uploading skin"));
        },
        capeRequest,
        reload);
    if (!alive)
        return;
    if (result.phase != Phase::Complete) {
        reportSkinChange(this, result);
        if (alive && result.phase != Phase::Refresh)
            reject();
        return;
    }
    if (auto* current = m_list.skin(selection); current && current->getPath() == path && current->getModel() != model) {
        current->setModel(model);
        m_list.save();  // an explicit local edit, with no provider URL or cape ID copied into the row
    }
    QDialog::accept();
}

void SkinManageDialog::on_resetBtn_clicked()
{
    const auto account = m_acct;
    const auto profile = account->profileId();
    const QPointer<SkinManageDialog> alive(this);
    const auto result = SkinChangeSequence::run(
        [&] {
            const auto outcome = refreshSkinAccount(account, profile, tr("Verifying Minecraft account"));
            if (outcome != Outcome::Succeeded) {
                return outcome;
            }
            return alive && canMutateSkin(account, profile) ? Outcome::Succeeded : Outcome::Failed;
        },
        [&] {
            return alive && canMutateSkin(account, profile) ?
                mutateSkinOnce(makeSkinDeleteRequest(account->accessToken()), tr("Resetting skin")) : Outcome::Failed;
        },
        [] { return Outcome::Succeeded; },  // Resetting the skin never changes the cape.
        [&] {
            return alive ? refreshSkinAccount(account, profile, tr("Reloading Minecraft profile")) : Outcome::Cancelled;
        });
    if (!alive) {
        return;
    }
    if (result.phase != Phase::Complete) {
        reportSkinChange(this, result);
        if (alive && result.phase != Phase::Refresh) {
            reject();
        }
        return;
    }
    QDialog::accept();
}

void SkinManageDialog::show_context_menu(const QPoint& pos)
{
    QMenu myMenu(tr("Context menu"), this);
    myMenu.addAction(m_ui->action_Rename_Skin);
    myMenu.addAction(m_ui->action_Delete_Skin);

    myMenu.exec(m_ui->listView->mapToGlobal(pos));
}

bool SkinManageDialog::eventFilter(QObject* obj, QEvent* ev)
{
    if (obj == m_ui->listView) {
        if (ev->type() == QEvent::KeyPress) {
            auto* keyEvent = static_cast<QKeyEvent*>(ev);
            switch (keyEvent->key()) {
                case Qt::Key_Delete:
                    on_action_Delete_Skin_triggered(false);
                    return true;
                case Qt::Key_F2:
                    on_action_Rename_Skin_triggered(false);
                    return true;
                default:
                    break;
            }
        }
    }
    return QDialog::eventFilter(obj, ev);
}

void SkinManageDialog::on_action_Rename_Skin_triggered(bool /*unused*/)
{
    if (!m_selectedSkinKey.isEmpty()) {
        m_ui->listView->edit(m_ui->listView->currentIndex());
    }
}

void SkinManageDialog::on_action_Delete_Skin_triggered(bool /*unused*/)
{
    if (m_selectedSkinKey.isEmpty()) {
        return;
    }

    auto* skin = m_list.skin(m_selectedSkinKey);
    if (!skin) {
        return;
    }

    auto response = CustomMessageBox::selectable(this, tr("Confirm Deletion"),
                                                 tr("You are about to delete \"%1\".\n"
                                                    "Are you sure?")
                                                     .arg(skin->name()),
                                                 QMessageBox::Warning, QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                        ->exec();

    if (response == QMessageBox::Yes) {
        if (!m_list.deleteSkin(m_selectedSkinKey, true)) {
            m_list.deleteSkin(m_selectedSkinKey, false);
        }
    }
}

void SkinManageDialog::on_urlBtn_clicked()
{
    const QUrl endpoint(m_ui->urlLine->text().trimmed(), QUrl::StrictMode);
    const QPointer<SkinManageDialog> alive(this);
    auto pixels = readSkinTexture(endpoint, SkinPreviewPolicy::Kind::Skin, true, tr("Loading skin preview"));
    if (!alive)
        return;
    if (pixels.isNull()) {
        CustomMessageBox::selectable(this, tr("Skin preview"),
            tr("Enter a direct HTTPS image URL. The preview requires a 64×32 or 64×64 PNG and cannot follow redirects."),
            QMessageBox::Warning)->exec();
        return;
    }
    m_ui->urlLine->clear();
    setMemoryPreview(std::move(pixels), SkinModel::CLASSIC, true);
}

void SkinManageDialog::on_userBtn_clicked()
{
    const auto username = m_ui->urlLine->text().trimmed();
    if (!SkinPreviewPolicy::validUsername(username)) {
        CustomMessageBox::selectable(this, tr("Skin preview"),
            tr("Enter a valid Minecraft Java profile name."), QMessageBox::Warning)->exec();
        return;
    }
    const QPointer<SkinManageDialog> alive(this);
    const auto lookup = AuthPolicy::object(readSkinPreviewBytes(
        QUrl(QStringLiteral("https://api.minecraftservices.com/minecraft/profile/lookup/name/") + username),
        tr("Looking up Minecraft skin")));
    if (!alive)
        return;
    const auto id = lookup ? lookup->value(u"id").toString() : QString();
    MinecraftProfile profile;
    QImage pixels;
    if (SkinPreviewPolicy::validProfileId(id)) {
        const auto response = readSkinPreviewBytes(
            QUrl(QStringLiteral("https://sessionserver.mojang.com/session/minecraft/profile/") + id),
            tr("Loading public skin metadata"));
        if (!alive)
            return;
        if (!response.isEmpty() && Parsers::parseMinecraftProfileMojang(response, profile) &&
            profile.id.compare(id, Qt::CaseInsensitive) == 0 &&
            profile.name.compare(username, Qt::CaseInsensitive) == 0) {
            pixels = readSkinTexture(QUrl(profile.skin.url, QUrl::StrictMode), SkinPreviewPolicy::Kind::Skin, false,
                                     tr("Loading skin preview"));
        }
    }
    if (!alive)
        return;
    if (pixels.isNull()) {
        CustomMessageBox::selectable(this, tr("Skin preview"),
            tr("A verified skin preview was not available."), QMessageBox::Warning)->exec();
        return;
    }
    m_ui->urlLine->clear();
    const auto model = profile.skin.variant.compare(u"slim", Qt::CaseInsensitive) == 0 ? SkinModel::SLIM : SkinModel::CLASSIC;
    setMemoryPreview(std::move(pixels), model, true);
}

void SkinManageDialog::on_currentPreviewBtn_clicked()
{
    const auto account = m_acct;
    const auto profile = account->profileId();
    if (!isCurrentSkinAccount(account, profile))
        return;
    const auto skin = account->accountData()->minecraftProfile.skin;
    const QPointer<SkinManageDialog> alive(this);
    auto pixels = SkinPreviewPolicy::decodePng(skin.data, SkinPreviewPolicy::Kind::Skin);
    if (pixels.isNull())
        pixels = readSkinTexture(QUrl(skin.url, QUrl::StrictMode), SkinPreviewPolicy::Kind::Skin, false, tr("Loading current skin"));
    if (alive && isCurrentSkinAccount(account, profile))
        setMemoryPreview(std::move(pixels), skin.variant.compare(u"slim", Qt::CaseInsensitive) == 0 ?
            SkinModel::SLIM : SkinModel::CLASSIC, false);
}

void SkinManageDialog::on_capePreviewBtn_clicked()
{
    const auto account = m_acct;
    const auto profile = account->profileId();
    const auto id = m_ui->capeCombo->currentData().toString();
    if (id.isEmpty() || !isCurrentSkinAccount(account, profile))
        return;
    if (m_capes.contains(id)) {
        updatePreview();
        return;
    }
    const auto capes = account->accountData()->minecraftProfile.capes;
    const auto item = capes.constFind(id);
    if (item == capes.cend() || item->id != id)
        return;
    const QPointer<SkinManageDialog> alive(this);
    auto pixels = SkinPreviewPolicy::decodePng(item->data, SkinPreviewPolicy::Kind::Cape);
    if (pixels.isNull())
        pixels = readSkinTexture(QUrl(item->url, QUrl::StrictMode), SkinPreviewPolicy::Kind::Cape, false, tr("Loading cape preview"));
    if (!alive || !isCurrentSkinAccount(account, profile) || m_ui->capeCombo->currentData().toString() != id)
        return;
    if (pixels.isNull()) {
        CustomMessageBox::selectable(this, tr("Cape preview"), tr("A verified cape preview was not available."),
                                     QMessageBox::Warning)->exec();
        return;
    }
    if (m_capes.size() >= SkinPreviewPolicy::maxCapePreviews)
        m_capes.erase(m_capes.begin());
    m_capes.insert(id, std::move(pixels));
    updatePreview();
}

void SkinManageDialog::on_savePreviewBtn_clicked()
{
    if (m_selection == SkinSelection::Library || m_exportPixels.isNull())
        return;
    const QImage snapshot = m_exportPixels;
    const auto library = QDir(m_list.getDir());
    const QPointer<SkinManageDialog> alive(this);
    const auto path = QFileDialog::getSaveFileName(this, tr("Save a copy of the skin"), QStringLiteral("skin.png"),
                                                  tr("PNG images (*.png)"), nullptr, QFileDialog::DontConfirmOverwrite);
    if (!alive || path.isEmpty())
        return;
    if (!savePreviewCopy(snapshot, path, library)) {
        CustomMessageBox::selectable(this, tr("Save skin copy"),
            tr("Choose a new PNG file outside the skin library in an existing local folder. Existing files are not changed."),
            QMessageBox::Warning)->exec();
    }
}

void SkinManageDialog::resizeEvent(QResizeEvent* event)
{
    QDialog::resizeEvent(event);
    if (m_skinPreview || m_skinPreviewLabel)
        updatePreview();
}

SkinModel* SkinManageDialog::getSelectedSkin()
{
    return m_activeModel ? &*m_activeModel : nullptr;
}

QHash<QString, QImage> SkinManageDialog::capes()
{
    return m_capes;
}

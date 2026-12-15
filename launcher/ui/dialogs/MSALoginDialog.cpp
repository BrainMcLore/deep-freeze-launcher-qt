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

#include "MSALoginDialog.h"
#include "Application.h"
#include "Handle.h"
#include "settings/SettingsObject.h"

#include "ui_MSALoginDialog.h"

#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/AuthFlow.h"
#include "minecraft/auth/AuthPolicy.h"

#include <QApplication>
#include <QClipboard>
#include <QColor>
#include <QLocale>
#include <QPainter>
#include <QPixmap>
#include <QSize>
#include <QUrl>
#include <QtWidgets/QPushButton>

#include "qrencode.h"

MSALoginDialog::MSALoginDialog(QWidget* parent) : QDialog(parent), ui(new Ui::MSALoginDialog)
{
    ui->setupUi(this);
    ui->code->setTextFormat(Qt::PlainText);
    ui->status->setTextFormat(Qt::PlainText);
    ui->status->setText(tr("Requesting a Microsoft device code…"));
    m_codeExpiry.setSingleShot(true);
    connect(&m_codeExpiry, &QTimer::timeout, this, [this] {
        onTaskFailed(tr("The Microsoft device code expired. Close this window and start a new sign-in."));
    });

    // make font monospace
    QFont font;
    font.setPixelSize(ui->code->fontInfo().pixelSize());
    font.setFamily(APPLICATION->settings()->get("ConsoleFont").toString());
    font.setStyleHint(QFont::Monospace);
    font.setFixedPitch(true);
    ui->code->setFont(font);

    connect(ui->copyCode, &QPushButton::clicked, this, [this] {
        if (!m_finished && m_codeExpiry.isActive() && !ui->code->text().isEmpty())
            QApplication::clipboard()->setText(ui->code->text());
    });
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(APPLICATION->accounts(), &AccountList::protectedStorageProblemChanged, this, [this] {
        if (m_task && !m_finished && !m_stopped && !APPLICATION->accounts()->protectedStorageUsable())
            onTaskFailed(protectedStorageRequiredText());
    });

    ui->buttonBox->button(QDialogButtonBox::Cancel)->setText(tr("Cancel"));
}

int MSALoginDialog::exec()
{
    m_clientId = APPLICATION->getMSAClientID();
    if (m_clientId.isEmpty() || m_task || !APPLICATION->accounts()->protectedStorageUsable())
        return QDialog::Rejected;

    // The user's Add Microsoft action starts exactly one device-code flow.
    m_account = MinecraftAccount::createBlankMSA();
    m_task.reset(new AuthFlow(m_account->accountData(), AuthFlow::Action::DeviceCode, m_account.get()));
    connect(m_task.get(), &Task::failed, this, &MSALoginDialog::onTaskFailed);
    connect(m_task.get(), &Task::succeeded, this, &QDialog::accept);
    connect(m_task.get(), &Task::aborted, this, &QDialog::reject);
    connect(m_task.get(), &Task::status, this, &MSALoginDialog::onTaskStatus);
    connect(m_task.get(), &AuthFlow::authorizeWithBrowserWithExtra, this, &MSALoginDialog::authorizeWithBrowserWithExtra);

    QMetaObject::invokeMethod(this, [this] {
        if (m_finished || m_stopped || !m_task)
            return;
        if (!APPLICATION->accounts()->protectedStorageUsable()) {
            onTaskFailed(protectedStorageRequiredText());
            return;
        }
        if (APPLICATION->getMSAClientID() != m_clientId) {
            onTaskFailed(tr("The Microsoft client configuration changed. Close this window and start a new sign-in."));
            return;
        }
        m_task->start();
    }, Qt::QueuedConnection);
    return QDialog::exec();
}

void MSALoginDialog::done(int result)
{
    if (m_finished)
        return;
    if (result == QDialog::Accepted &&
        (!m_task || !m_task->wasSuccessful() || APPLICATION->getMSAClientID() != m_clientId ||
         !APPLICATION->accounts()->protectedStorageUsable())) {
        result = QDialog::Rejected;
    }
    m_finished = true;
    clearPresentedChallenge();
    if (result != QDialog::Accepted)
        stopTask();
    QDialog::done(result);
}

void MSALoginDialog::stopTask()
{
    m_stopped = true;
    if (!m_task)
        return;
    disconnect(m_task.get(), nullptr, this, nullptr);
    if (m_task->isRunning())
        m_task->abort();
}

void MSALoginDialog::clearPresentedChallenge()
{
    m_codeExpiry.stop();
    ui->code->clear();
    ui->qr->clear();
    ui->qrMessage->clear();
    ui->copyCode->setEnabled(false);
}

MSALoginDialog::~MSALoginDialog()
{
    delete ui;
}

void MSALoginDialog::onTaskFailed(QString reason)
{
    if (m_finished)
        return;
    stopTask();
    onTaskStatus(reason.isEmpty() ? tr("Could not complete Microsoft sign-in.") : reason.left(1024));
    ui->loadingLabel->setText(tr("Sign-in could not be completed."));
}

void paintQR(QPainter& painter, const QSize canvasSize, const QString& data, QColor fg)
{
    Handle<QRcode, QRcode_free> qr{ QRcode_encodeString(data.toUtf8().constData(), 0, QRecLevel::QR_ECLEVEL_M, QRencodeMode::QR_MODE_8,
                                                        1) };
    if (!qr) {
        qWarning() << "Could not render the device verification page as a QR code.";
        return;
    }

    painter.setPen(Qt::NoPen);
    painter.setBrush(fg);

    // Make sure the QR code fits in the canvas with some padding
    const auto qrSize = qr->width;
    const auto canvasWidth = canvasSize.width();
    const auto canvasHeight = canvasSize.height();
    const auto scale = 0.8 * std::min(canvasWidth / qrSize, canvasHeight / qrSize);

    // Find an offset to center it in the canvas
    const auto offsetX = (canvasWidth - qrSize * scale) / 2;
    const auto offsetY = (canvasHeight - qrSize * scale) / 2;

    for (int y = 0; y < qrSize; y++) {
        for (int x = 0; x < qrSize; x++) {
            auto shouldFillIn = qr->data[y * qrSize + x] & 1;
            if (shouldFillIn) {
                QRectF r(offsetX + x * scale, offsetY + y * scale, scale, scale);
                painter.drawRects(&r, 1);
            }
        }
    }
}

void MSALoginDialog::authorizeWithBrowserWithExtra(QString url, QString code, int expiresIn)
{
    if (m_finished)
        return;
    const QUrl verification(url, QUrl::StrictMode);
    if (!AuthPolicy::isMicrosoftDevicePage(verification) || code.isEmpty() ||
        expiresIn <= 0 || expiresIn > AuthPolicy::maxDeviceLifetime) {
        onTaskFailed(tr("Microsoft did not return a usable device-code page."));
        return;
    }

    // Only the allowlisted verification page goes into the QR or anchor.
    // The device code stays separate and copying it always needs a click.
    const auto safeUrl = verification.toString(QUrl::FullyEncoded);
    const auto linkString = QStringLiteral("<a href=\"%1\">%1</a>").arg(safeUrl.toHtmlEscaped());
    ui->code->setText(code);
    ui->copyCode->setEnabled(true);
    const QSize size(150, 150);
    QPixmap pixmap(size);
    pixmap.fill(Qt::white);
    {
        QPainter painter(&pixmap);
        paintQR(painter, size, safeUrl, Qt::black);
    }
    ui->qr->setPixmap(pixmap);
    ui->qrMessage->setText(tr("Open %1 or scan the QR code, then enter the code shown above.").arg(linkString));
    m_codeExpiry.start(expiresIn * 1000);

    ui->stackedWidget->setCurrentIndex(1);
    ui->stackedWidget->updateGeometry();
    adjustSize();
}

void MSALoginDialog::onTaskStatus(QString status)
{
    if (m_finished)
        return;
    clearPresentedChallenge();
    ui->status->setText(status);
    ui->stackedWidget->setCurrentIndex(0);
    ui->stackedWidget->updateGeometry();
    adjustSize();
}

// Public interface
bool MSALoginDialog::hasConfiguration()
{
    return !APPLICATION->getMSAClientID().isEmpty();
}

QString MSALoginDialog::configurationRequiredText()
{
    constexpr auto text = QT_TRANSLATE_NOOP(
        "MSALoginDialog",
        "Microsoft sign-in is not configured in this build. Check Settings → Services. "
        "No client ID or secret needs to be entered.");
    const auto translated = QCoreApplication::translate("MSALoginDialog", text);
    const auto language = APPLICATION->settings()->get("Language").toString();
    const auto locale = language.isEmpty() ? QLocale() : QLocale(language);
    if (translated == QString::fromUtf8(text) && locale.language() == QLocale::Russian) {
        return QStringLiteral("В этой сборке не настроен вход Microsoft. Статус можно проверить в «Настройки → Службы». "
                              "Вводить идентификатор клиента или секрет не нужно.");
    }
    return translated;
}

QString MSALoginDialog::protectedStorageRequiredText()
{
    constexpr auto text = QT_TRANSLATE_NOOP(
        "MSALoginDialog",
        "Protected account storage is unavailable. Check that the launcher can read and save its local account data, then try again.");
    const auto translated = QCoreApplication::translate("MSALoginDialog", text);
    const auto language = APPLICATION->settings()->get("Language").toString();
    const auto locale = language.isEmpty() ? QLocale() : QLocale(language);
    if (translated == QString::fromUtf8(text) && locale.language() == QLocale::Russian) {
        return QStringLiteral("Защищённое хранилище аккаунтов недоступно. Проверь, что лаунчер может читать и сохранять "
                              "локальные данные аккаунтов, затем повтори попытку.");
    }
    return translated;
}

MinecraftAccountPtr MSALoginDialog::newAccount(QWidget* parent)
{
    if (!hasConfiguration() || !APPLICATION->accounts()->protectedStorageUsable())
        return nullptr;
    MSALoginDialog dlg(parent);
    if (dlg.exec() == QDialog::Accepted) {
        return dlg.m_account;
    }
    return nullptr;
}

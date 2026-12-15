// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2024 Trial97 <alexandru.tripon97@gmail.com>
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

#include "MSADeviceCodeStep.h"

#include <QDateTime>
#include <QUrl>
#include <utility>

#include "Application.h"
#include "minecraft/auth/AuthPolicy.h"
#include "net/RawHeaderProxy.h"

namespace {
void prepareForm(const Net::Request::Ptr& request)
{
    request->addHeaderProxy(std::make_unique<Net::RawHeaderProxy>(QList<Net::HeaderPair>{
        { "Content-Type", "application/x-www-form-urlencoded" }, { "Accept", "application/json" },
    }));
    request->setSensitiveErrorClassifier([](int, QByteArrayView response) {
        return static_cast<int>(AuthPolicy::microsoftReplyError(response));
    });
}
}  // namespace

// https://learn.microsoft.com/en-us/entra/identity-platform/v2-oauth2-device-code
MSADeviceCodeStep::MSADeviceCodeStep(AccountData* data, QString clientId)
    : AuthStep(data), m_clientId(AuthPolicy::clientId(clientId))
{
    for (auto* timer : { &m_expirationTimer, &m_pollTimer }) {
        timer->setSingleShot(true);
        timer->setTimerType(Qt::PreciseTimer);
    }
    connect(&m_expirationTimer, &QTimer::timeout, this, [this] {
        finish(AccountTaskState::STATE_FAILED_SOFT, AuthPolicy::microsoftMessage(AuthPolicy::Error::Expired));
    });
    connect(&m_pollTimer, &QTimer::timeout, this, &MSADeviceCodeStep::authenticateUser);
}

QString MSADeviceCodeStep::describe()
{
    return tr("Logging in with Microsoft account (device code).");
}

void MSADeviceCodeStep::perform()
{
    if (m_stopped) {
        return;
    }
    if (AuthPolicy::clientGate(m_clientId) != AuthPolicy::ClientGate::Ready) {
        finish(AccountTaskState::STATE_DISABLED, AuthPolicy::notConfigured());
        return;
    }
    auto payload = QByteArrayLiteral("client_id=") + QUrl::toPercentEncoding(m_clientId) +
                   QByteArrayLiteral("&scope=XboxLive.SignIn%20XboxLive.offline_access");
    const QUrl endpoint(QStringLiteral("https://login.microsoftonline.com/consumers/oauth2/v2.0/devicecode"));
    auto [request, response] = Net::Request::makeByteArray(endpoint, std::move(payload), Net::Request::Option::Sensitive);
    m_request = request;
    prepareForm(m_request);
    m_task.reset(new NetJob("MSADeviceCodeStep", APPLICATION->network()));
    m_task->setAskRetry(false);
    m_task->addNetAction(m_request);
    connect(m_task.get(), &Task::finished, this, [this, response] { deviceAuthorizationFinished(response); });
    m_task->start();
}

void MSADeviceCodeStep::deviceAuthorizationFinished(QByteArray* response)
{
    if (m_stopped) {
        return;
    }
    if (!m_request->wasSuccessful() || m_request->error() != QNetworkReply::NoError) {
        finish(AccountTaskState::STATE_FAILED_SOFT, AuthPolicy::microsoftMessage(static_cast<AuthPolicy::Error>(m_request->sensitiveErrorCode())));
        return;
    }
    const auto challenge = AuthPolicy::deviceChallenge(*response);
    response->fill('\0');
    response->clear();
    if (!challenge) {
        finish(AccountTaskState::STATE_FAILED_SOFT, tr("Microsoft returned an invalid device sign-in response."));
        return;
    }
    m_interval = challenge->interval;
    m_device_code = challenge->deviceCode;
    m_deadline = QDeadlineTimer(challenge->lifetime * 1000, Qt::PreciseTimer);
    m_expirationTimer.start(challenge->lifetime * 1000);
    startPollTimer();
    emit authorizeWithBrowser(challenge->verificationPage.toString(QUrl::FullyEncoded), challenge->userCode, challenge->lifetime);
}

void MSADeviceCodeStep::abort()
{
    m_stopped = true;
    m_expirationTimer.stop();
    m_pollTimer.stop();
    m_device_code.fill(QChar());
    m_device_code.clear();
    if (m_task && m_task->isRunning()) {
        m_task->abort();
    } else if (m_request && m_request->isRunning()) {
        m_request->abort();
    }
}

void MSADeviceCodeStep::finish(AccountTaskState state, QString message)
{
    if (m_stopped) {
        return;
    }
    abort();
    emit finished(state, std::move(message));
}

void MSADeviceCodeStep::startPollTimer()
{
    if (!m_stopped && AuthPolicy::canPoll(m_deadline.remainingTime(), m_interval)) {
        m_pollTimer.start(m_interval * 1000);
    }
}

void MSADeviceCodeStep::authenticateUser()
{
    if (m_stopped || m_deadline.hasExpired()) {
        return;
    }
    const QUrl endpoint(QStringLiteral("https://login.microsoftonline.com/consumers/oauth2/v2.0/token"));
    auto payload = QByteArrayLiteral("grant_type=urn%3Aietf%3Aparams%3Aoauth%3Agrant-type%3Adevice_code&client_id=") +
                   QUrl::toPercentEncoding(m_clientId) + QByteArrayLiteral("&device_code=") + QUrl::toPercentEncoding(m_device_code);
    auto [request, response] = Net::Request::makeByteArray(endpoint, std::move(payload), Net::Request::Option::Sensitive);
    m_request = request;
    prepareForm(m_request);
    connect(m_request.get(), &Task::finished, this, [this, response] { authenticationFinished(response); });
    m_request->setNetwork(APPLICATION->network());
    m_request->start();
}

void MSADeviceCodeStep::authenticationFinished(QByteArray* response)
{
    using AuthPolicy::Error;
    if (m_stopped || m_deadline.hasExpired()) {
        return;
    }
    const int http = m_request->replyStatusCode();
    const auto requestError = m_request->error();
    // RFC 8628: delay after timeouts; expiration cannot silently renew a code.
    if (requestError == QNetworkReply::TimeoutError) {
        m_interval = qMin(AuthPolicy::maxDeviceLifetime, m_interval * 2);
        startPollTimer();
        return;
    }
    if (!m_request->wasSuccessful() || requestError != QNetworkReply::NoError) {
        const auto error = static_cast<Error>(m_request->sensitiveErrorCode());
        if (error == Error::Pending && http == 400) {
            startPollTimer();
        } else if (error == Error::SlowDown && (http == 400 || http == 429)) {
            m_interval = qMin(AuthPolicy::maxDeviceLifetime, m_interval + 5);
            startPollTimer();
        } else {
            finish(AccountTaskState::STATE_FAILED_SOFT,
                   AuthPolicy::microsoftMessage(http == 429 || http >= 500 ? Error::Temporary : error));
        }
        return;
    }

    const auto token = AuthPolicy::msaToken(*response);
    response->fill('\0');
    response->clear();
    if (!token) {
        finish(AccountTaskState::STATE_FAILED_SOFT, tr("Microsoft returned an invalid token response."));
        return;
    }
    m_data->msaClientID = m_clientId;
    m_data->msaToken.issueInstant = QDateTime::currentDateTimeUtc();
    m_data->msaToken.notAfter = m_data->msaToken.issueInstant.addSecs(token->lifetime);
    m_data->msaToken.extra.clear();
    m_data->msaToken.refresh_token = token->refreshToken;
    m_data->msaToken.token = token->accessToken;
    finish(AccountTaskState::STATE_WORKING, tr("Got MSA token"));
}

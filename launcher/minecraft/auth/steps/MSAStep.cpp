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

#include "MSAStep.h"

#include <QDateTime>
#include <utility>

#include "Application.h"
#include "minecraft/auth/AuthPolicy.h"
#include "net/RawHeaderProxy.h"

MSAStep::MSAStep(AccountData* data, QString clientId) : AuthStep(data), m_clientId(AuthPolicy::clientId(clientId))
{}

QString MSAStep::describe()
{
    return tr("Refreshing the Microsoft account session.");
}

void MSAStep::perform()
{
    if (m_finished || m_request) {
        return;
    }
    const auto gate = AuthPolicy::clientGate(m_clientId, m_data->msaClientID, true);
    if (gate != AuthPolicy::ClientGate::Ready) {
        finish(AccountTaskState::STATE_DISABLED, gate == AuthPolicy::ClientGate::NotConfigured
                   ? AuthPolicy::notConfigured() : tr("The Microsoft client ID changed. Sign in again."));
        return;
    }
    auto payload = AuthPolicy::refreshForm(m_clientId, m_data->msaClientID, m_data->msaToken.refresh_token);
    if (!payload) {
        finish(AccountTaskState::STATE_DISABLED, tr("No valid Microsoft refresh grant is available. Sign in again."));
        return;
    }
    auto [request, response] = Net::Request::makeByteArray(AuthPolicy::microsoftTokenEndpoint(), std::move(*payload),
                                                           Net::Request::Option::Sensitive);
    m_request = request;
    m_request->addHeaderProxy(std::make_unique<Net::RawHeaderProxy>(QList<Net::HeaderPair>{
        { "Content-Type", "application/x-www-form-urlencoded" }, { "Accept", "application/json" },
    }));
    m_request->setSensitiveErrorClassifier([](int, QByteArrayView body) {
        return static_cast<int>(AuthPolicy::microsoftReplyError(body));
    });
    m_request->setNetwork(APPLICATION->network());
    connect(m_request.get(), &Task::finished, this, [this, response] { onRequestDone(response); });
    m_request->start();
}

void MSAStep::onRequestDone(QByteArray* response)
{
    using AuthPolicy::Error;
    if (m_finished) {
        return;
    }
    const int http = m_request->replyStatusCode();
    const auto network = m_request->error();
    if (!m_request->wasSuccessful() || network != QNetworkReply::NoError) {
        const auto error = static_cast<Error>(m_request->sensitiveErrorCode());
        // Only a definitive provider rejection of this grant can clear it.
        if (error == Error::InvalidGrant && http == 400) {
            finish(AccountTaskState::STATE_FAILED_HARD, AuthPolicy::microsoftMessage(error));
        } else if (error == Error::ClientRejected && (http == 400 || http == 401)) {
            finish(AccountTaskState::STATE_DISABLED, AuthPolicy::microsoftMessage(error));
        } else if (error == Error::Temporary || http == 429 || http >= 500 || (http == 0 && network != QNetworkReply::NoError)) {
            m_data->networkError = network;
            finish(AccountTaskState::STATE_OFFLINE, AuthPolicy::microsoftMessage(Error::Temporary));
        } else {
            finish(AccountTaskState::STATE_FAILED_SOFT, AuthPolicy::microsoftMessage(Error::Unexpected));
        }
        return;
    }
    const auto token = AuthPolicy::msaToken(*response, m_data->msaToken.refresh_token);
    response->fill(char(0));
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

void MSAStep::abort()
{
    m_finished = true;
    if (m_request && m_request->isRunning()) {
        m_request->abort();
    }
}

void MSAStep::finish(AccountTaskState state, QString message)
{
    if (m_finished) {
        return;
    }
    abort();
    emit finished(state, std::move(message));
}

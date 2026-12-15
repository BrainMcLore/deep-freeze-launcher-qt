#include "XboxAuthorizationStep.h"

#include <QJsonDocument>
#include <QJsonParseError>
#include <utility>
#include "Json.h"

#include "Application.h"
#include "minecraft/auth/AuthPolicy.h"
#include "minecraft/auth/Parsers.h"
#include "net/NetUtils.h"
#include "net/RawHeaderProxy.h"
#include "net/Request.h"

XboxAuthorizationStep::XboxAuthorizationStep(AccountData* data, Token* token, QString relyingParty, QString authorizationKind)
    : AuthStep(data), m_token(token), m_relyingParty(std::move(relyingParty)), m_authorizationKind(std::move(authorizationKind))
{}

QString XboxAuthorizationStep::describe()
{
    return tr("Getting authorization to access %1 services.").arg(m_authorizationKind);
}

void XboxAuthorizationStep::perform()
{
    const QString xboxAuthTemplate = R"XXX(
{
    "Properties": {
        "SandboxId": "RETAIL",
        "UserTokens": [
            "%1"
        ]
    },
    "RelyingParty": "%2",
    "TokenType": "JWT"
}
)XXX";
    const auto xboxAuthData = xboxAuthTemplate.arg(m_data->userToken.token, m_relyingParty);
    // http://xboxlive.com
    const QUrl url("https://xsts.auth.xboxlive.com/xsts/authorize");
    auto headers = QList<Net::HeaderPair>{ { .headerName = "Content-Type", .headerValue = "application/json" },
                                           { .headerName = "Accept", .headerValue = "application/json" },
                                           { .headerName = "x-xbl-contract-version", .headerValue = "1" } };
    auto [request, response] = Net::Request::makeByteArray(url, xboxAuthData.toUtf8(), Net::Request::Option::Sensitive);
    m_request = request;
    m_request->setSensitiveErrorClassifier([](int, QByteArrayView body) {
        const auto object = AuthPolicy::object(body);
        if (!object) {
            return 0;
        }
        const auto xerr = object->value(u"XErr").toDouble(-1);
        for (const int code : { 27, 29, 33, 34, 35, 36, 37, 38 }) {
            if (xerr == static_cast<double>(2148916200LL + code)) {
                return code;
            }
        }
        return 0;
    });
    m_request->addHeaderProxy(std::make_unique<Net::RawHeaderProxy>(headers));
    // Credential requests never automatically replay a grant.

    m_task.reset(new NetJob("XboxAuthorizationStep", APPLICATION->network()));
    m_task->setAskRetry(false);
    m_task->addNetAction(m_request);

    connect(m_task.get(), &Task::finished, this, [this, response] { onRequestDone(response); });

    m_task->start();
    qDebug() << "Getting authorization token for" << m_relyingParty;
}

void XboxAuthorizationStep::onRequestDone(QByteArray* response)
{
    if (!m_request->wasSuccessful() || m_request->error() != QNetworkReply::NoError) {
        qWarning() << "Reply error:" << m_request->error();
        if (Net::isApplicationError(m_request->error()) && !Net::isServerError(m_request->error())) {
            if (processSTSError(m_request->sensitiveErrorCode())) {
                return;
            }
            emit finished(AccountTaskState::STATE_FAILED_SOFT,
                          tr("Unknown STS error for %1 services: %2").arg(m_authorizationKind, m_request->errorString()));
        } else {
            m_data->networkError = m_request->error();
            emit finished(AccountTaskState::STATE_OFFLINE,
                          tr("Failed to get authorization for %1 services: %2").arg(m_authorizationKind, m_request->errorString()));
        }
        return;
    }

    Token temp;
    if (!Parsers::parseXTokenResponse(*response, temp, m_authorizationKind)) {
        emit finished(AccountTaskState::STATE_FAILED_SOFT,
                      tr("Could not parse authorization response for access to %1 services.").arg(m_authorizationKind));
        return;
    }

    if (temp.extra["uhs"] != m_data->userToken.extra["uhs"]) {
        emit finished(AccountTaskState::STATE_FAILED_SOFT,
                      tr("Server has changed %1 authorization user hash in the reply. Something is wrong.").arg(m_authorizationKind));
        return;
    }
    auto& token = *m_token;
    token = temp;

    emit finished(AccountTaskState::STATE_WORKING, tr("Got authorization to access %1").arg(m_relyingParty));
}

bool XboxAuthorizationStep::processSTSError(int code)
{
    if (m_request->replyStatusCode() != 401 && m_request->replyStatusCode() != 403) {
        return false;
    }
    QString detail;
    // Only the recognized provider codes captured by the transport classifier
    // are used. A raw provider Message/Redirect never reaches logs or UI.
    switch (code) {
        case 27: detail = tr("Xbox has suspended or restricted this account."); break;
        case 29: detail = tr("Xbox family settings do not allow this account to play online."); break;
        case 33: detail = tr("This Microsoft account does not have an Xbox profile."); break;
        case 34: detail = tr("Accept the Xbox Terms of Service before signing in."); break;
        case 35: detail = tr("Xbox services are not available for this account's region."); break;
        case 36: detail = tr("Xbox requires this account to verify its age."); break;
        case 37: detail = tr("Xbox says this account has reached its permitted play time."); break;
        case 38: detail = tr("This Xbox child account needs to be added to a Microsoft family."); break;
        default: detail = tr("Xbox denied account authorization."); break;
    }
    emit finished(AccountTaskState::STATE_FAILED_SOFT, detail);
    return true;
}

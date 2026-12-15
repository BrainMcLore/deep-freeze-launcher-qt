#include "LauncherLoginStep.h"

#include <QNetworkRequest>
#include <QUrl>

#include "Application.h"
#include "minecraft/auth/AuthPolicy.h"
#include "minecraft/auth/Parsers.h"
#include "net/NetUtils.h"
#include "net/RawHeaderProxy.h"
#include "net/Request.h"

LauncherLoginStep::LauncherLoginStep(AccountData* data) : AuthStep(data) {}

QString LauncherLoginStep::describe()
{
    return tr("Fetching Minecraft access token");
}

void LauncherLoginStep::perform()
{
    QUrl url("https://api.minecraftservices.com/launcher/login");
    auto uhs = m_data->mojangservicesToken.extra["uhs"].toString();
    auto xToken = m_data->mojangservicesToken.token;

    QString mc_auth_template = R"XXX(
{
    "xtoken": "XBL3.0 x=%1;%2",
    "platform": "PC_LAUNCHER"
}
)XXX";
    auto requestBody = mc_auth_template.arg(uhs, xToken);

    auto headers = QList<Net::HeaderPair>{
        { "Content-Type", "application/json" },
        { "Accept", "application/json" },
    };

    auto [request, response] = Net::Request::makeByteArray(url, requestBody.toUtf8(), Net::Request::Option::Sensitive);
    m_request = request;
    m_request->setSensitiveErrorClassifier([](int status, QByteArrayView body) {
        return static_cast<int>(AuthPolicy::launcherReplyError(status, body));
    });
    m_request->addHeaderProxy(std::make_unique<Net::RawHeaderProxy>(headers));
    // Credential requests never automatically replay a grant.

    m_task.reset(new NetJob("LauncherLoginStep", APPLICATION->network()));
    m_task->setAskRetry(false);
    m_task->addNetAction(m_request);

    connect(m_task.get(), &Task::finished, this, [this, response] { onRequestDone(response); });

    m_task->start();
    qDebug() << "Getting Minecraft access token...";
}

void LauncherLoginStep::onRequestDone(QByteArray* response)
{
    if (!m_request->wasSuccessful() || m_request->error() != QNetworkReply::NoError) {
        using AuthPolicy::Error;
        auto code = static_cast<Error>(m_request->sensitiveErrorCode());
        if (code == Error::None) {
            code = AuthPolicy::launcherReplyError(m_request->replyStatusCode(), {});
        }
        if (code == Error::MinecraftAppRejected) {
            emit finished(AccountTaskState::STATE_DISABLED, tr("Minecraft services rejected this app registration. Verify Java Game Service API approval for this client ID."));
        } else if (code == Error::AccessDenied) {
            emit finished(AccountTaskState::STATE_FAILED_SOFT, tr("Minecraft services denied launcher access. This does not establish whether the account owns Java Edition."));
        } else if (code == Error::Temporary || !Net::isApplicationError(m_request->error())) {
            m_data->networkError = m_request->error();
            emit finished(AccountTaskState::STATE_OFFLINE, tr("Minecraft services are temporarily unavailable."));
        } else {
            emit finished(AccountTaskState::STATE_FAILED_SOFT, tr("Minecraft services could not issue a launcher access token."));
        }
        return;
    }

    if (!Parsers::parseMojangResponse(*response, m_data->yggdrasilToken)) {
        qWarning() << "Could not parse login_with_xbox response...";
        emit finished(AccountTaskState::STATE_FAILED_SOFT, tr("Failed to parse the Minecraft access token response."));
        return;
    }
    emit finished(AccountTaskState::STATE_WORKING, tr("Got Minecraft access token"));
}

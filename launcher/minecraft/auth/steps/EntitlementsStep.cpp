#include "EntitlementsStep.h"

#include <QList>
#include <QNetworkRequest>
#include <QUrl>
#include <QUuid>
#include <memory>

#include "Application.h"
#include "net/NetUtils.h"
#include "minecraft/auth/Parsers.h"
#include "net/Request.h"
#include "net/NetJob.h"
#include "net/RawHeaderProxy.h"
#include "tasks/Task.h"

EntitlementsStep::EntitlementsStep(AccountData* data) : AuthStep(data) {}

QString EntitlementsStep::describe()
{
    return tr("Determining game ownership.");
}

void EntitlementsStep::perform()
{
    m_entitlements_request_id = QUuid::createUuid().toString(QUuid::WithoutBraces);

    QUrl url("https://api.minecraftservices.com/entitlements/license?requestId=" + m_entitlements_request_id);
    auto headers = QList<Net::HeaderPair>{ { "Content-Type", "application/json" },
                                           { "Accept", "application/json" },
                                           { "Authorization", QString("Bearer %1").arg(m_data->yggdrasilToken.token).toUtf8() } };

    auto [request, response] = Net::Request::makeByteArray(url, Net::Request::Option::Sensitive);
    m_request = request;
    // Do not share or log any credential-bearing reply.
    m_request->addHeaderProxy(std::make_unique<Net::RawHeaderProxy>(headers));
    // Credential requests never automatically replay a grant.

    m_task.reset(new NetJob("EntitlementsStep", APPLICATION->network()));
    m_task->setAskRetry(false);
    m_task->addNetAction(m_request);

    connect(m_task.get(), &Task::finished, this, [this, response] { onRequestDone(response); });

    m_task->start();
    qDebug() << "Getting entitlements...";
}

void EntitlementsStep::onRequestDone(QByteArray* response)
{

    m_data->minecraftEntitlement = {};
    if (!m_request->wasSuccessful() || m_request->error() != QNetworkReply::NoError) {
        const int status = m_request->replyStatusCode();
        if (status == 401 || status == 403) {
            emit finished(AccountTaskState::STATE_FAILED_SOFT, tr("Minecraft services denied the entitlement check. Game ownership is not verified."));
        } else {
            m_data->networkError = m_request->error();
            emit finished(AccountTaskState::STATE_OFFLINE, tr("Could not verify Minecraft game ownership."));
        }
        return;
    }
    if (!Parsers::parseMinecraftEntitlements(*response, m_data->minecraftEntitlement)) {
        emit finished(AccountTaskState::STATE_FAILED_SOFT, tr("Minecraft game ownership response was malformed."));
        return;
    }
    emit finished(AccountTaskState::STATE_WORKING, tr("Checked Minecraft game access."));
}

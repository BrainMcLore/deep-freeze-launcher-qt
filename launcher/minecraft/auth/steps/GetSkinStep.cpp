
#include "GetSkinStep.h"

#include <QNetworkRequest>
#include <QRegularExpression>

#include "Application.h"

GetSkinStep::GetSkinStep(AccountData* data) : AuthStep(data) {}

QString GetSkinStep::describe()
{
    return tr("Getting skin.");
}

void GetSkinStep::perform()
{
    const QUrl url(m_data->minecraftProfile.skin.url, QUrl::StrictMode);
    static const QRegularExpression texturePath(QStringLiteral("^/texture/[a-fA-F0-9]{32,64}$"));
    if (!url.isValid() || url.scheme() != u"https" || url.host() != u"textures.minecraft.net" ||
        url.port() != -1 || !url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment() ||
        !texturePath.match(url.path(QUrl::FullyEncoded)).hasMatch()) {
        emit finished(AccountTaskState::STATE_WORKING, tr("No eligible profile skin to load."));
        return;
    }

    auto [request, response] = Net::Request::makeByteArray(url, Net::Request::Option::Sensitive);
    m_request = request;
    // This optional fetch is never replayed and sends no account credential.

    m_task.reset(new NetJob("GetSkinStep", APPLICATION->network()));
    m_task->setAskRetry(false);
    m_task->addNetAction(m_request);

    connect(m_task.get(), &Task::finished, this, [this, response] { onRequestDone(response); });

    m_task->start();
}

void GetSkinStep::onRequestDone(QByteArray* response)
{
    if (m_request->wasSuccessful() && m_request->error() == QNetworkReply::NoError) {
        m_data->minecraftProfile.skin.data = *response;
    }
    emit finished(AccountTaskState::STATE_WORKING, tr("Finished optional profile skin lookup."));
}

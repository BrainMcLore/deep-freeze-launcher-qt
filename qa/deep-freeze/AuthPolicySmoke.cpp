// SPDX-License-Identifier: GPL-3.0-only
#include "AuthPolicySmoke.h"
#include "QaBootstrap.h"

#include <QColor>
#include <QCoreApplication>
#include <QDebug>
#include <QEvent>
#include <QNetworkRequest>
#include <QUuid>

#include "Application.h"
#include "minecraft/auth/AuthPolicy.h"
#include "minecraft/auth/steps/MSADeviceCodeStep.h"
#include "minecraft/auth/steps/MSAStep.h"
#include "minecraft/auth/AuthFlow.h"
#include "net/Request.h"
#include "ui/dialogs/skins/SkinChangeSequence.h"
#include "minecraft/skins/SkinPreviewPolicy.h"

namespace {
bool checkSkinPreviewPolicy()
{
    using namespace SkinPreviewPolicy;
    const auto png = [](const QSize dimensions) {
        QImage image(dimensions, QImage::Format_RGBA8888);
        image.fill(QColor(31, 94, 151, 127));
        image.setText(QStringLiteral("Comment"), QStringLiteral("Synthetic discardable input metadata"));
        QByteArray bytes;
        QBuffer stream(&bytes);
        if (!stream.open(QIODevice::WriteOnly) || !image.save(&stream, "PNG"))
            bytes.clear();
        return bytes;
    };
    const auto square = png({64, 64});
    const auto narrow = png({64, 32});
    const auto skin = decodePng(square, Kind::Skin);
    const auto cape = decodePng(narrow, Kind::Cape);
    if (skin.size() != QSize(64, 64) || cape.size() != QSize(64, 32) || !skin.textKeys().isEmpty() ||
        !cape.textKeys().isEmpty() || pixelChunks(square, Kind::Skin).contains("Synthetic discardable") || cape.pixelColor(4, 17) != QColor(31, 94, 151, 127) ||
        !decodePng(square, Kind::Cape).isNull() ||
        !decodePng(png({64, 65}), Kind::Skin).isNull() ||
        !decodePng(square.first(18), Kind::Skin).isNull() ||
        !decodePng(square + QByteArray(maxBytes, 'x'), Kind::Skin).isNull()) {
        return false;
    }

    const QString texture = QStringLiteral("https://textures.minecraft.net/texture/") + QString(64, u'a');
    const auto url = [](const QString& input) { return QUrl(input, QUrl::StrictMode); };
    if (!validTextureUrl(url(texture)) ||
        validTextureUrl(url(QString(texture).replace(QStringLiteral("https"), QStringLiteral("http")))) ||
        validTextureUrl(url(QString(texture).replace(QStringLiteral(".net"), QStringLiteral(".net.example")))) ||
        validTextureUrl(url(texture + QStringLiteral("?hint=x"))) ||
        validTextureUrl(url(QString(texture).replace(QStringLiteral(".net"), QStringLiteral(".net:443")))) ||
        validTextureUrl(url(QString(texture).replace(QStringLiteral("/texture/"), QStringLiteral("/texture/%2E%2E/")))) ||
        !validManualUrl(url(QStringLiteral("https://assets.example.net/path/image.png"))) ||
        !validManualUrl(url(QStringLiteral("https://assets.example.net:443/image.png"))) ||
        validManualUrl(url(QStringLiteral("https://127.0.0.1/image.png"))) ||
        validManualUrl(url(QStringLiteral("https://machine.local/image.png"))) ||
        validManualUrl(url(QStringLiteral("https://[::1]/image.png"))) ||
        validManualUrl(url(QStringLiteral("https://assets.example.net/image.png?token=synthetic"))) ||
        validManualUrl(url(QStringLiteral("https://name@assets.example.net/image.png"))) ||
        validManualUrl(url(QStringLiteral("https://assets.example.net:8443/image.png")))) {
        return false;
    }

    return validUsername(u"Test_Skin_4") && !validUsername(u"test/other") && !validUsername(u"") &&
           !validUsername(u"abcdefghijklmnopq") && !validUsername(u"some+name") &&
           validProfileId(QString(32, u'a')) && !validProfileId(QString(32, u'0')) &&
           !validProfileId(QString(33, u'a')) &&
           validPngLeaf(u"Deep Freeze skin.png") && validPngLeaf(u"Лёд.png") &&
           !validPngLeaf(u"../other.png") && !validPngLeaf(u"COM1.png") &&
           !validPngLeaf(u"w.png:stream") && !validPngLeaf(u".png") && !validPngLeaf(u"skin.jpg");
}
}  // namespace

namespace {
constexpr bool skinSequenceFixture(SkinChangeSequence::Phase stop, SkinChangeSequence::Outcome requested)
{
    using namespace SkinChangeSequence;
    int seen = 0;
    bool ordered = true;
    const auto attempt = [&](Phase phase, int expected) {
        ordered = ordered && seen == expected;
        ++seen;
        return phase == stop ? requested : Outcome::Succeeded;
    };
    const auto result = run([&] { return attempt(Phase::Refresh, 0); },
                            [&] { return attempt(Phase::Primary, 1); },
                            [&] { return attempt(Phase::Cape, 2); },
                            [&] { return attempt(Phase::Reload, 3); });
    return ordered && result.phase == stop && result.outcome == requested &&
           seen == (stop == Phase::Complete ? 4 : static_cast<int>(stop) + 1);
}
using SkinChangeSequence::Outcome;
using SkinChangeSequence::Phase;
static_assert(skinSequenceFixture(Phase::Refresh, Outcome::Failed));     // zero mutations
static_assert(skinSequenceFixture(Phase::Refresh, Outcome::Cancelled));  // zero mutations
static_assert(skinSequenceFixture(Phase::Primary, Outcome::Failed));     // no cape or reload
static_assert(skinSequenceFixture(Phase::Primary, Outcome::Cancelled));
static_assert(skinSequenceFixture(Phase::Cape, Outcome::Failed));        // no replay or reload
static_assert(skinSequenceFixture(Phase::Cape, Outcome::Cancelled));
static_assert(skinSequenceFixture(Phase::Reload, Outcome::Failed));      // no replay
static_assert(skinSequenceFixture(Phase::Reload, Outcome::Cancelled));
static_assert(skinSequenceFixture(Phase::Complete, Outcome::Succeeded)); // one of each

bool deviceOnlyFlow()
{
    auto* guard = dynamic_cast<deep_freeze_qa::DenyNetwork*>(APPLICATION->network());
    if (!guard) {
        return false;
    }
    const int before = guard->attempts;
    for (const int retiredOrUnknown : { 1, 255 }) {
        QObject owner;
        AccountData candidate;
        // The rejected action used to select browser OAuth. This test never
        // launches a browser, starts a callback listener or issues a request.
        AuthFlow flow(&candidate, static_cast<AuthFlow::Action>(retiredOrUnknown), &owner);
        int challenges = 0;
        QObject::connect(&flow, &AuthFlow::authorizeWithBrowserWithExtra, &flow, [&challenges] { ++challenges; });
        flow.start();
        if (flow.getState() != Task::State::Failed || flow.taskState() != AccountTaskState::STATE_DISABLED ||
            candidate.accountState != AccountState::Disabled || challenges != 0 || guard->attempts != before) {
            return false;
        }
    }

    AccountData candidate;
    MSADeviceCodeStep unconfigured(&candidate, {});
    MSAStep noRefreshGrant(&candidate, QUuid::createUuid().toString(QUuid::WithoutBraces));
    int blocked = 0;
    for (AuthStep* step : { static_cast<AuthStep*>(&unconfigured), static_cast<AuthStep*>(&noRefreshGrant) }) {
        QObject::connect(step, &AuthStep::finished, step, [&blocked](AccountTaskState state) {
            if (state == AccountTaskState::STATE_DISABLED) {
                ++blocked;
            }
        });
        step->perform();
    }
    return blocked == 2 && guard->attempts == before && candidate.msaToken.token.isEmpty();
}

bool refreshPolicy(const QString& client, const QString& alternate)
{
    const QString grant = QStringLiteral("synthetic+grant&state=never%raw#x");
    const auto form = AuthPolicy::refreshForm(client, client.toUpper(), grant);
    const auto endpoint = AuthPolicy::microsoftTokenEndpoint();
    if (!form || endpoint.toEncoded() != "https://login.microsoftonline.com/consumers/oauth2/v2.0/token" ||
        *form != QByteArrayLiteral("grant_type=refresh_token&client_id=") + client.toLatin1() +
                  QByteArrayLiteral("&refresh_token=synthetic%2Bgrant%26state%3Dnever%25raw%23x") ||
        AuthPolicy::refreshForm(client, alternate, grant) || AuthPolicy::refreshForm({}, client, grant) ||
        AuthPolicy::refreshForm(client, client, u"tiny") ||
        AuthPolicy::refreshForm(client, client, grant + QStringLiteral("\n"))) {
        return false;
    }

    const QByteArray noRotation = R"({"token_type":"Bearer","expires_in":3600,"access_token":"synthetic-access-placeholder"})";
    const auto unchanged = AuthPolicy::msaToken(noRotation, grant);
    const auto rotation = noRotation.chopped(1) + R"(,"refresh_token":"synthetic-rotated-placeholder"})";
    const auto changed = AuthPolicy::msaToken(rotation, grant);
    return unchanged && unchanged->refreshToken == grant && changed && changed->refreshToken == u"synthetic-rotated-placeholder" &&
           !AuthPolicy::msaToken(noRotation) &&
           !AuthPolicy::msaToken(noRotation.chopped(1) + R"(,"refresh_token":null})", grant) &&
           !AuthPolicy::msaToken(noRotation.chopped(1) + R"(,"refresh_token":""})", grant);
}

bool credentialTransportPolicy()
{
    QNetworkRequest req;
    Net::Request::setCredentialRequestAttributes(req);
    return req.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt() == QNetworkRequest::ManualRedirectPolicy &&
           req.attribute(QNetworkRequest::CookieLoadControlAttribute).toInt() == QNetworkRequest::Manual &&
           req.attribute(QNetworkRequest::CookieSaveControlAttribute).toInt() == QNetworkRequest::Manual &&
           req.attribute(QNetworkRequest::AuthenticationReuseAttribute).toInt() == QNetworkRequest::Manual &&
           !req.attribute(QNetworkRequest::CacheSaveControlAttribute).toBool() &&
           Net::Request::rejectsCredentialRedirect(302, true) &&
           Net::Request::rejectsCredentialRedirect(307, false) &&
           Net::Request::rejectsCredentialRedirect(200, true) &&
           !Net::Request::rejectsCredentialRedirect(200, false);
}
class CandidateProbe final : public AuthStep {
  public:
    using AuthStep::AuthStep;
    void perform() override {}
    QString describe() override { return {}; }
};

bool authLifetimes()
{
    auto candidate = std::make_shared<AccountData>();
    std::weak_ptr<AccountData> weak = candidate;
    auto step = makeShared<CandidateProbe>(candidate.get());
    step->retainAccountData(candidate);
    auto* deferred = step.get();
    candidate.reset();
    step.reset();
    if (weak.expired()) {
        return false;
    }
    QCoreApplication::sendPostedEvents(deferred, QEvent::DeferredDelete);
    if (!weak.expired()) {
        return false;
    }

    struct Owner final : QObject {
        AccountData data;
    };
    auto owner = std::make_unique<Owner>();
    AuthFlow flow(&owner->data, AuthFlow::Action::Refresh, owner.get());
    bool aborted = false;
    QObject::connect(&flow, &Task::aborted, &flow, [&aborted] { aborted = true; });
    owner.reset();
    flow.start();
    return aborted && flow.getState() == Task::State::AbortedByUser;
}
}  // namespace

bool runAuthPolicySmoke()
{
    using AuthPolicy::ClientGate;
    using AuthPolicy::Error;
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto alternate = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto zero = QUuid().toString(QUuid::WithoutBraces);
    const auto matches = AuthPolicy::clientGate(id, id.toUpper(), true) == ClientGate::Ready;
    const auto mismatches = AuthPolicy::clientGate(id, alternate, true) == ClientGate::DifferentClient;
    if (!matches || !mismatches || AuthPolicy::clientGate(QStringView()) != ClientGate::NotConfigured ||
        !AuthPolicy::clientId(zero).isEmpty() || !AuthPolicy::clientId(u"{not a client}").isEmpty() ||
        !AuthPolicy::clientId(id + QStringLiteral("\u200b")).isEmpty() ||
        AuthPolicy::clientId(QStringLiteral("  ") + id.toUpper() + QStringLiteral(" ")) != id) {
        qCritical("Synthetic Microsoft client ID policy failed");
        return false;
    }

    const QByteArray challenge = R"({"device_code":"synthetic-code-placeholder","user_code":"ZXCV-1234","verification_uri":"https://www.microsoft.com/link","expires_in":900})";
    const auto challengeResult = AuthPolicy::deviceChallenge(challenge);
    if (!challengeResult || challengeResult->interval != 5 || challengeResult->lifetime != 900 ||
        AuthPolicy::deviceChallenge(QByteArray(challenge).replace("www.microsoft.com", "example.invalid")) ||
        AuthPolicy::deviceChallenge(QByteArray(challenge).replace("900", "-5")) ||
        AuthPolicy::deviceChallenge(QByteArray(challenge).replace("900", "8.5")) ||
        AuthPolicy::isMicrosoftDevicePage(QUrl(QStringLiteral("https://microsoft.com:443/link"))) ||
        AuthPolicy::isMicrosoftDevicePage(QUrl(QStringLiteral("https://microsoft.com/link?hint=x"))) ||
        AuthPolicy::isMicrosoftDevicePage(QUrl(QStringLiteral("https://microsoft.com/link#x"))) ||
        AuthPolicy::isMicrosoftDevicePage(QUrl(QStringLiteral("https://name@microsoft.com/link"))) ||
        !AuthPolicy::isMicrosoftDevicePage(QUrl(QStringLiteral("https://microsoft.com/devicelogin"))) ||
        !AuthPolicy::canPoll(5001, 5) || AuthPolicy::canPoll(5000, 5) || AuthPolicy::canPoll(-1, 5)) {
        qCritical("Synthetic Microsoft device response policy failed");
        return false;
    }

    const QByteArray token = QByteArray(R"({"token_type":"Bearer","expires_in":3600,"access_token":")") +
                             QByteArray(20, 'a') + R"(","refresh_token":")" + QByteArray(20, 'r') + R"("})";
    if (!AuthPolicy::msaToken(token) || AuthPolicy::msaToken(QByteArray(token).replace("Bearer", "Other")) ||
        AuthPolicy::msaToken(QByteArray(token).replace("3600", "0")) ||
        AuthPolicy::msaToken(QByteArray(token).replace("refresh_token", "irrelevant")) ||
        AuthPolicy::msaToken(QByteArray(AuthPolicy::maxOAuthResponse + 1, 'a')) ||
        AuthPolicy::microsoftReplyError(R"({"error":"authorization_pending","error_description":"do not display this"})") != Error::Pending ||
        AuthPolicy::microsoftReplyError(R"({"error":"slow_down"})") != Error::SlowDown ||
        AuthPolicy::microsoftReplyError(R"({"error":"authorization_declined"})") != Error::Declined ||
        AuthPolicy::microsoftReplyError(R"({"error":"expired_token"})") != Error::Expired ||
        AuthPolicy::microsoftReplyError(R"({"error":"invalid_client"})") != Error::ClientRejected ||
        AuthPolicy::microsoftReplyError(R"({"error":"invalid_request","error_description":"private example"})") != Error::Unexpected ||
        AuthPolicy::launcherReplyError(403, R"({"error":"FORBIDDEN","errorMessage":"Invalid app registration"})") != Error::MinecraftAppRejected ||
        AuthPolicy::launcherReplyError(403, R"({"error":"FORBIDDEN","errorMessage":"arbitrary remote text"})") != Error::AccessDenied ||
        AuthPolicy::launcherReplyError(503, "{}") != Error::Temporary) {
        qCritical("Synthetic Microsoft/Minecraft response classification failed");
        return false;
    }

    if (!checkSkinPreviewPolicy() || !authLifetimes() || !deviceOnlyFlow() || !refreshPolicy(id, alternate) || !credentialTransportPolicy()) {
        qCritical("Synthetic credential transport policy failed");
        return false;
    }
    return true;
}

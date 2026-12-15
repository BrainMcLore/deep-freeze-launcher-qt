// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArrayView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringView>
#include <QUrl>

#include <cmath>
#include <optional>

namespace AuthPolicy {

inline QString clientId(QStringView value)
{
    value = value.trimmed();
    if (value.size() != 36) {
        return {};
    }
    bool nonzero = false;
    for (qsizetype i = 0; i < value.size(); ++i) {
        const auto c = value.at(i).unicode();
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (c != '-') {
                return {};
            }
        } else {
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
                return {};
            }
            nonzero = nonzero || c != '0';
        }
    }
    return nonzero ? value.toString().toLower() : QString();
}

enum class ClientGate { Ready, NotConfigured, DifferentClient };

inline ClientGate clientGate(QStringView configured, QStringView stored = {}, bool refresh = false)
{
    const auto id = clientId(configured);
    if (id.isEmpty()) {
        return ClientGate::NotConfigured;
    }
    return refresh && clientId(stored) != id ? ClientGate::DifferentClient : ClientGate::Ready;
}

inline constexpr qsizetype maxOAuthResponse = 64 * 1024;
inline constexpr int maxDeviceLifetime = 3600;
inline constexpr int maxPollSeconds = 120;

inline std::optional<QJsonObject> object(QByteArrayView bytes)
{
    if (bytes.isEmpty() || bytes.size() > maxOAuthResponse) {
        return {};
    }
    const auto document = QJsonDocument::fromJson(bytes.toByteArray());
    if (!document.isObject()) {
        return {};
    }
    return document.object();
}

inline bool printableToken(QStringView value, qsizetype min, qsizetype max)
{
    if (value.size() < min || value.size() > max) {
        return false;
    }
    for (const auto c : value) {
        if (c.unicode() < 33 || c.unicode() > 126) {
            return false;
        }
    }
    return true;
}

inline std::optional<int> seconds(const QJsonValue& value, int max)
{
    if (!value.isDouble()) {
        return {};
    }
    const auto n = value.toDouble();
    if (!std::isfinite(n) || n < 1 || n > max || std::floor(n) != n) {
        return {};
    }
    return static_cast<int>(n);
}

enum class Error {
    None, Pending, SlowDown, Declined, Expired, InvalidCode, InvalidGrant,
    ClientRejected, AccessDenied, MinecraftAppRejected, Temporary, Unexpected,
};

inline Error microsoftError(QStringView code, QStringView description = {})
{
    // Match only the fixed provider protocol values. Never expose a raw body, URI,
    // error description, correlation ID, client ID or grant in status/diagnostics.
    if (code == u"authorization_pending") {
        return Error::Pending;
    }
    if (code == u"slow_down") {
        return Error::SlowDown;
    }
    if (code == u"authorization_declined" || code == u"access_denied") {
        return Error::Declined;
    }
    if (code == u"expired_token") {
        return Error::Expired;
    }
    if (code == u"bad_verification_code") {
        return Error::InvalidCode;
    }
    if (code == u"invalid_grant") {
        return Error::InvalidGrant;
    }
    if (code == u"invalid_client" || code == u"unauthorized_client" || code == u"unsupported_grant_type") {
        return Error::ClientRejected;
    }
    if (code == u"temporarily_unavailable" || code == u"server_error") {
        return Error::Temporary;
    }
    return code.isEmpty() && description.isEmpty() ? Error::None : Error::Unexpected;
}

inline Error microsoftReplyError(QByteArrayView bytes)
{
    const auto reply = object(bytes);
    if (!reply) {
        return Error::Unexpected;
    }
    if ((reply->contains(u"error") && !reply->value(u"error").isString()) ||
        (reply->contains(u"error_description") && !reply->value(u"error_description").isString())) {
        return Error::Unexpected;
    }
    return microsoftError(reply->value(u"error").toString(), reply->value(u"error_description").toString());
}

inline Error launcherReplyError(int http, QByteArrayView bytes)
{
    if (http == 429 || http >= 500) {
        return Error::Temporary;
    }
    if (http == 403) {
        if (const auto reply = object(bytes)) {
            const auto code = reply->value(u"error").toString();
            const auto reason = reply->value(u"errorMessage").toString();
            if ((code.isEmpty() || code.compare(u"FORBIDDEN", Qt::CaseInsensitive) == 0) &&
                (reason.compare(u"Invalid app registration", Qt::CaseInsensitive) == 0 ||
                 reason.startsWith(u"Invalid app registration,", Qt::CaseInsensitive) ||
                 reason.startsWith(u"Invalid app registration.", Qt::CaseInsensitive))) {
                return Error::MinecraftAppRejected;
            }
        }
        // A generic 403 on the launcher exchange proves neither an app registration
        // reject nor lack of a Minecraft entitlement.
        return Error::AccessDenied;
    }
    return http == 401 ? Error::AccessDenied : Error::Unexpected;
}

inline bool isMicrosoftDevicePage(const QUrl& url)
{
    if (!url.isValid() || url.scheme() != u"https" || !url.userInfo().isEmpty() ||
        url.port() != -1 || url.hasQuery() || url.hasFragment()) {
        return false;
    }
    const auto host = url.host();
    const auto path = url.path(QUrl::FullyEncoded);
    return (host == u"microsoft.com" || host == u"www.microsoft.com") &&
           url.authority(QUrl::FullyEncoded) == host &&
           (path == u"/devicelogin" || path == u"/link");
}

inline QUrl microsoftTokenEndpoint()
{
    return QUrl(QStringLiteral("https://login.microsoftonline.com/consumers/oauth2/v2.0/token"));
}

inline std::optional<QByteArray> refreshForm(QStringView configured, QStringView stored, QStringView refresh)
{
    if (clientGate(configured, stored, true) != ClientGate::Ready || !printableToken(refresh, 16, 32768)) {
        return {};
    }
    // Existing grant determines scopes. There is no redirect, client secret
    // or interactive fallback (OAuth 2.0 section 6).
    return QByteArrayLiteral("grant_type=refresh_token&client_id=") + QUrl::toPercentEncoding(clientId(configured)) +
           QByteArrayLiteral("&refresh_token=") + QUrl::toPercentEncoding(refresh.toString());
}

struct DeviceChallenge {
    QUrl verificationPage;
    QString userCode;
    QString deviceCode;
    int lifetime;
    int interval;
};

inline std::optional<DeviceChallenge> deviceChallenge(QByteArrayView bytes)
{
    const auto reply = object(bytes);
    if (!reply || microsoftReplyError(bytes) != Error::None) {
        return {};
    }
    const auto code = reply->value(u"user_code").toString();
    const auto device = reply->value(u"device_code").toString();
    const QUrl page(reply->value(u"verification_uri").toString(), QUrl::StrictMode);
    const auto lifetime = seconds(reply->value(u"expires_in"), maxDeviceLifetime);
    const auto interval = reply->contains(u"interval") ? seconds(reply->value(u"interval"), maxPollSeconds) : std::optional<int>(5);
    if (!lifetime || !interval || !isMicrosoftDevicePage(page) ||
        !printableToken(device, 16, 8192) || code.size() < 4 || code.size() > 32) {
        return {};
    }
    for (const auto c : code) {
        const auto n = c.unicode();
        if (!((n >= 'A' && n <= 'Z') || (n >= '0' && n <= '9') || n == '-')) {
            return {};
        }
    }
    return DeviceChallenge{ page, code, device, *lifetime, *interval };
}

struct MsaToken {
    QString accessToken;
    QString refreshToken;
    int lifetime;
};

inline std::optional<MsaToken> msaToken(QByteArrayView bytes, QStringView existingRefresh = {})
{
    const auto reply = object(bytes);
    if (!reply || microsoftReplyError(bytes) != Error::None) {
        return {};
    }
    const auto access = reply->value(u"access_token").toString();
    // Refresh servers may omit rotation. An explicit empty or malformed field
    // is not omission. Initial device sign-in has no grant to fall back to.
    const auto refresh = reply->contains(u"refresh_token") ? reply->value(u"refresh_token").toString() : existingRefresh.toString();
    const auto type = reply->value(u"token_type").toString();
    const auto lifetime = seconds(reply->value(u"expires_in"), 86400);
    if (!lifetime || type.compare(u"Bearer", Qt::CaseInsensitive) != 0 ||
        !printableToken(access, 16, 32768) || !printableToken(refresh, 16, 32768)) {
        return {};
    }
    return MsaToken{ access, refresh, *lifetime };
}

inline QString notConfigured()
{
    return QObject::tr("Microsoft sign-in is unavailable: an approved Deep Freeze client ID is not configured.", nullptr);
}

inline QString microsoftMessage(Error error)
{
    switch (error) {
        case Error::Declined: return QObject::tr("Microsoft sign-in was declined.");
        case Error::Expired: return QObject::tr("The Microsoft sign-in code expired. Start a new sign-in.");
        case Error::InvalidCode: return QObject::tr("Microsoft could not recognize the device code. Start a new sign-in.");
        case Error::InvalidGrant: return QObject::tr("Microsoft rejected the authorization grant. Sign in again.");
        case Error::ClientRejected: return QObject::tr("Microsoft did not authorize this application or sign-in method. Verify the app registration.");
        case Error::Temporary: return QObject::tr("Microsoft sign-in is temporarily unavailable. Try again later.");
        default: return QObject::tr("Microsoft could not complete sign-in.");
    }
}

// No expiry-triggered generation of a new code. A user must explicitly retry.
inline bool canPoll(qint64 remainingMs, int intervalSeconds)
{
    return intervalSeconds >= 1 && intervalSeconds <= maxDeviceLifetime &&
           remainingMs > static_cast<qint64>(intervalSeconds) * 1000;
}

}  // namespace AuthPolicy

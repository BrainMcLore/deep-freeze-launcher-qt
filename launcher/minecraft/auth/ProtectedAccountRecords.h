// SPDX-License-Identifier: GPL-3.0-only
// Strict boundary for authenticated decrypted account documents. Legacy plaintext
// loading is separate. All warnings at the caller are generic, without row data.
#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringView>
#include <QtEndian>
#include <initializer_list>
#include <optional>
#include "minecraft/auth/AuthPolicy.h"
#include "minecraft/auth/LocalAccountReference.h"

namespace AccountStorage {
inline constexpr int protectedAccountVersion = 3;
inline constexpr int localReferenceAccountVersion = 4;
inline constexpr qsizetype maxProtectedAccounts = LocalAccountReference::maxAccounts;

// Upper endpoint 9999-12-31 UTC is safely representable in milliseconds,
// exactly representable in JSON, and not a requirement that a token is current.
inline std::optional<qint64> accountEpochSeconds(const QJsonValue& value)
{
    const qint64 n = value.toInteger(-1);
    if (!value.isDouble() || n < 0 || n > 253402300799LL)
        return {};
    return n;
}

namespace RecordDetail {
inline bool keys(const QJsonObject& object, std::initializer_list<QStringView> allowed)
{
    for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
        bool permitted = false;
        for (const auto expected : allowed)
            permitted = permitted || it.key() == expected;
        if (!permitted)
            return false;
    }
    return true;
}

inline bool text(const QJsonValue& value, qsizetype max)
{
    if (!value.isString())
        return false;
    const auto string = value.toString();
    if (string.size() > max)
        return false;
    for (const auto c : string) {
        if (c.unicode() < 0x20 || c.unicode() == 0x7f || c.category() == QChar::Other_Control)
            return false;
    }
    return true;
}

inline bool token(const QJsonValue& value, bool msa, bool offline)
{
    if (value.isUndefined())
        return !msa && !offline;
    if (!value.isObject())
        return false;
    const auto object = value.toObject();
    if (object.isEmpty() || !keys(object, {u"iat", u"exp", u"token", u"refresh_token", u"extra"}))
        return false;
    const auto iat = object.value(u"iat");
    const auto exp = object.value(u"exp");
    const auto issued = accountEpochSeconds(iat);
    const auto expiry = accountEpochSeconds(exp);
    if ((!iat.isUndefined() && !issued) || (!exp.isUndefined() && !expiry)
        || (issued && expiry && *issued >= *expiry))
        return false;
    const auto access = object.value(u"token");
    const auto refresh = object.value(u"refresh_token");
    if (!access.isUndefined()) {
        if (!access.isString() || (offline ? access.toString() != u"0"
                                           : !AuthPolicy::printableToken(access.toString(), 16, 32768)))
            return false;
    } else if (!msa) {
        return false;
    }
    if (msa) {
        if (!refresh.isString() || !AuthPolicy::printableToken(refresh.toString(), 16, 32768))
            return false;
    } else if (!refresh.isUndefined()) {
        return false;
    }
    const auto extra = object.value(u"extra");
    if (!extra.isUndefined()) {
        if (!extra.isObject())
            return false;
        const auto claims = extra.toObject();
        if (claims.size() > 32)
            return false;
        for (auto it = claims.constBegin(); it != claims.constEnd(); ++it) {
            if (!text(QJsonValue(it.key()), 64) || !text(it.value(), 1024))
                return false;
        }
    }
    return true;
}

inline bool picture(const QJsonValue& value)
{
    if (value.isUndefined())
        return true;
    if (!text(value, 176 * 1024))
        return false;
    const auto encoded = value.toString().toLatin1();
    const auto decoded = QByteArray::fromBase64Encoding(encoded, QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded || decoded.decoded.size() < 33 || decoded.decoded.size() > 128 * 1024
        || !decoded.decoded.startsWith("\x89PNG\r\n\x1a\n") || decoded.decoded.mid(12, 4) != "IHDR"
        || qFromBigEndian<quint32>(decoded.decoded.constData() + 8) != 13)
        return false;
    const auto width = qFromBigEndian<quint32>(decoded.decoded.constData() + 16);
    const auto height = qFromBigEndian<quint32>(decoded.decoded.constData() + 20);
    return width > 0 && height > 0 && width <= 1024 && height <= 1024;
}

inline bool artwork(const QJsonValue& value, bool cape)
{
    if (!value.isObject())
        return false;
    const auto obj = value.toObject();
    const auto name = cape ? u"alias" : u"variant";
    return keys(obj, {u"id", u"url", name, u"data"}) && text(obj.value(u"id"), 128)
        && text(obj.value(u"url"), 2048) && text(obj.value(name), 128) && picture(obj.value(u"data"));
}

inline bool profile(const QJsonValue& value, bool offline, QString& id)
{
    if (value.isUndefined())
        return !offline;
    if (!value.isObject())
        return false;
    const auto obj = value.toObject();
    if (!keys(obj, {u"id", u"name", u"skin", u"capes", u"cape"})
        || !text(obj.value(u"id"), 32) || !text(obj.value(u"name"), 16)
        || !artwork(obj.value(u"skin"), false) || !obj.value(u"capes").isArray())
        return false;
    static const QRegularExpression uuid(QStringLiteral("\\A(?!0{32}\\z)[A-Fa-f0-9]{32}\\z"));
    static const QRegularExpression name(QStringLiteral("\\A[A-Za-z0-9_]{1,16}\\z"));
    id = obj.value(u"id").toString().toLower();
    if (!uuid.match(id).hasMatch() || !name.match(obj.value(u"name").toString()).hasMatch())
        return false;
    const auto capes = obj.value(u"capes").toArray();
    if (capes.size() > 128)
        return false;
    QSet<QString> capeIds;
    for (const auto& cape : capes) {
        if (!artwork(cape, true))
            return false;
        const auto capeId = cape.toObject().value(u"id").toString();
        if (capeId.isEmpty() || capeIds.contains(capeId))
            return false;
        capeIds.insert(capeId);
    }
    const auto activeCape = obj.value(u"cape");
    return activeCape.isUndefined()
        || (text(activeCape, 128) && (activeCape.toString().isEmpty() || capeIds.contains(activeCape.toString())));
}
}  // namespace RecordDetail

// A malformed record invalidates the entire protected document. The returned
// records are not published until the actual model has parsed every one.
inline std::optional<QJsonArray> validatedRecords(const QJsonObject& root)
{
    using namespace RecordDetail;
    const auto version = root.value(u"formatVersion").toInt(-1);
    const bool localReferences = version == localReferenceAccountVersion;
    if (!keys(root, {u"formatVersion", u"accounts"}) ||
        (!localReferences && version != protectedAccountVersion) || !root.value(u"accounts").isArray())
        return {};
    const auto accounts = root.value(u"accounts").toArray();
    if (accounts.size() > maxProtectedAccounts)
        return {};

    QJsonArray result;
    QSet<QString> profiles;
    QSet<QString> references;
    bool activeSeen = false;
    for (const auto& entry : accounts) {
        if (!entry.isObject())
            return {};
        auto row = entry.toObject();
        if (!keys(row, {u"type", u"active", u"msa-client-id", u"msa", u"utoken", u"xrp-mc", u"ygg",
                        u"profile", u"entitlement", u"local-account-id"}))
            return {};
        const auto reference = row.value(u"local-account-id");
        if (localReferences) {
            if (!reference.isString() || !LocalAccountReference::valid(reference.toString()) ||
                references.contains(reference.toString()))
                return {};
            references.insert(reference.toString());
        } else if (!reference.isUndefined()) {
            return {};
        }
        const auto type = row.value(u"type").toString();
        const bool offline = type == u"Offline";
        if (!offline && type != u"MSA")
            return {};
        const auto active = row.value(u"active");
        if (!active.isUndefined()) {
            if (!active.isBool() || (active.toBool() && activeSeen))
                return {};
            activeSeen = activeSeen || active.toBool();
        }

        const auto client = row.value(u"msa-client-id");
        if (offline) {
            if (!client.isUndefined() || !row.value(u"msa").isUndefined() || !row.value(u"utoken").isUndefined()
                || !row.value(u"xrp-mc").isUndefined())
                return {};
        } else {
            const auto canonical = AuthPolicy::clientId(client.toString());
            if (!client.isString() || canonical.isEmpty() || canonical != client.toString()
                || !token(row.value(u"msa"), true, false) || !token(row.value(u"utoken"), false, false)
                || !token(row.value(u"xrp-mc"), false, false))
                return {};
        }
        if (!token(row.value(u"ygg"), false, offline))
            return {};
        QString profileId;
        if (!profile(row.value(u"profile"), offline, profileId) || (!profileId.isEmpty() && profiles.contains(profileId)))
            return {};
        if (!profileId.isEmpty())
            profiles.insert(profileId);

        const auto entitlement = row.value(u"entitlement");
        if (!entitlement.isUndefined()) {
            const auto object = entitlement.toObject();
            if (!entitlement.isObject() || !keys(object, {u"ownsMinecraft", u"canPlayMinecraft"})
                || !object.value(u"ownsMinecraft").isBool() || !object.value(u"canPlayMinecraft").isBool())
                return {};
        }
        // Prevent upstream's legacy fallback from inferring authorization
        // from profile presence. Offline identities never establish ownership.
        if (offline || entitlement.isUndefined())
            row.insert(QStringLiteral("entitlement"), QJsonObject{{"ownsMinecraft", false}, {"canPlayMinecraft", false}});
        result.append(row);
    }
    return result;
}
}  // namespace AccountStorage

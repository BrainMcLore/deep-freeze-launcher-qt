// SPDX-License-Identifier: GPL-3.0-only
// Synthetic shape-only cases. No file, real crypto, or network operations.
#include "minecraft/auth/ProtectedAccountRecords.h"
#include <QUuid>

namespace {
bool checkLocalReferenceRows(const QJsonObject& a, const QJsonObject& b)
{
    using namespace LocalAccountReference;
    const auto fixture = [](quint32 tail) {
        return QStringLiteral("df-") + QUuid(1, 2, 0x4003, 0x80, 5, 6, 7, 8, 9,
                                            10, static_cast<uchar>(tail)).toString(QUuid::Id128);
    };
    const auto one = fixture(1);
    const auto two = fixture(2);
    const auto doc = [](int version, QJsonArray rows) {
        return QJsonObject{{"formatVersion", version}, {"accounts", rows}};
    };
    int generatorCalls = 0;
    const auto generated = plan(QList<QString>{one, QString()}, [&] {
        return ++generatorCalls == 1 ? one : two; // deliberate generator collision
    });
    if (!generated || generatorCalls != 2 || *generated != QList<QString>{one, two} ||
        plan(QList<QString>{one, one}, [&] { return two; }) ||
        plan(QList<QString>{one, QString()}, [&] { return one; }) ||
        plan(QList<QString>{QString()}, [] { return QStringLiteral("bad"); }) ||
        !valid(one) || valid(one.sliced(3)) || valid(one.toUpper()) || valid(QStringLiteral(" ") + one))
        return false;
    const auto current = select(QStringView(one), {});
    const auto legacy = select({}, QStringView(u"LegacyName"));
    if (!current || current->kind != SelectorKind::LocalReference || current->value != one ||
        !legacy || legacy->kind != SelectorKind::LegacyName || select(QStringView(one), QStringView(u"LegacyName")) ||
        select({}, QStringView()) || select(QStringView(), {}) || !select({}, {}))
        return false;

    const auto l = AccountStorage::protectedAccountVersion;
    const auto c = AccountStorage::localReferenceAccountVersion;
    auto first = a;
    auto second = b;
    first.insert("local-account-id", one);
    second.insert("local-account-id", two);
    auto duplicate = second;
    duplicate.insert("local-account-id", one);
    auto rawProviderId = second;
    rawProviderId.insert("local-account-id", one.sliced(3));
    return AccountStorage::validatedRecords(doc(l, {a, b})).has_value() &&
           !AccountStorage::validatedRecords(doc(l, {first, b})) &&
           AccountStorage::validatedRecords(doc(c, {first, second})).has_value() &&
           !AccountStorage::validatedRecords(doc(c, {first, b})) &&
           !AccountStorage::validatedRecords(doc(c, {first, duplicate})) &&
           !AccountStorage::validatedRecords(doc(c, {first, rawProviderId})) &&
           !AccountStorage::validatedRecords(doc(c + 1, {first, second}));
}

bool checkValidatedRecords()
{
    auto document = [](QJsonArray rows) {
        return QJsonObject{{"formatVersion", AccountStorage::protectedAccountVersion}, {"accounts", rows}};
    };
    auto profile = [] {
        return QJsonObject{{"id", QUuid::createUuid().toString(QUuid::Id128)}, {"name", QStringLiteral("FixtureUser")},
                           {"skin", QJsonObject{{"id", ""}, {"url", ""}, {"variant", ""}}}, {"capes", QJsonArray{}}};
    };
    const QJsonObject token{{"token", QStringLiteral("fixture-access-bytes")},
                            {"refresh_token", QStringLiteral("fixture-refresh-bytes")},
                            {"iat", 1000}, {"exp", 1100}};
    const auto client = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QJsonObject profileless{{"type", "MSA"}, {"msa-client-id", client}, {"msa", token}};
    auto playable = profileless;
    playable.insert("profile", profile());
    playable.insert("active", true);
    playable.insert("entitlement", QJsonObject{{"ownsMinecraft", true}, {"canPlayMinecraft", true}});
    auto unlicensed = profileless;
    unlicensed.insert("profile", profile());
    const QJsonObject offline{{"type", "Offline"}, {"profile", profile()},
                              {"ygg", QJsonObject{{"token", "0"}, {"iat", 1000}}}};
    const auto accepted = AccountStorage::validatedRecords(document({playable, profileless, unlicensed, offline}));
    if (!accepted || accepted->size() != 4 || !AccountStorage::validatedRecords(document({})))
        return false;
    auto entitled = [](const QJsonValue& row) {
        const auto entitlement = row.toObject().value(u"entitlement").toObject();
        return entitlement.value(u"ownsMinecraft").toBool() || entitlement.value(u"canPlayMinecraft").toBool();
    };
    if (!entitled(accepted->at(0)) || entitled(accepted->at(1)) || entitled(accepted->at(2))
        || entitled(accepted->at(3)) || !accepted->at(0).toObject().value(u"active").toBool())
        return false;

    auto duplicate = playable;
    auto sameProfile = duplicate.value(QStringLiteral("profile")).toObject();
    sameProfile.insert("id", sameProfile.value(u"id").toString().toUpper());
    duplicate.insert("profile", sameProfile);
    duplicate.remove("active");
    auto duplicateDefault = unlicensed;
    duplicateDefault.insert("active", true);
    auto malformedEntitlement = unlicensed;
    malformedEntitlement.insert("entitlement", QJsonObject{{"ownsMinecraft", "true"}, {"canPlayMinecraft", false}});
    auto unsafeTimestamp = playable;
    auto unsafeToken = token;
    unsafeToken.insert("iat", 9.0e30);
    unsafeTimestamp.insert("msa", unsafeToken);
    auto fractionalTimestamp = playable;
    unsafeToken = token;
    unsafeToken.insert("iat", 1000.25);
    fractionalTimestamp.insert("msa", unsafeToken);
    auto wrongClient = profileless;
    wrongClient.insert("msa-client-id", QStringLiteral("not-an-id"));
    auto bogusToken = profileless;
    unsafeToken = token;
    unsafeToken.insert("refresh_token", QStringLiteral("fixture\nnewline-token"));
    bogusToken.insert("msa", unsafeToken);
    auto offlineBearer = offline;
    offlineBearer.insert("ygg", QJsonObject{{"token", QStringLiteral("fixture-must-not-be-online")}});
    auto malformedPicture = unlicensed;
    auto badProfile = malformedPicture.value(u"profile").toObject();
    auto badSkin = badProfile.value(u"skin").toObject();
    badSkin.insert("data", "%%%");
    badProfile.insert("skin", badSkin);
    malformedPicture.insert("profile", badProfile);

    const QList<QJsonObject> singleFailures{malformedEntitlement, unsafeTimestamp, fractionalTimestamp,
                                            wrongClient, bogusToken, offlineBearer, malformedPicture};
    for (const auto& bad : singleFailures) {
        if (AccountStorage::validatedRecords(document({profileless, bad})))
            return false;
    }
    auto wrongVersion = document({playable});
    wrongVersion.insert("formatVersion", QStringLiteral("3"));
    return checkLocalReferenceRows(playable, profileless)
        && !AccountStorage::validatedRecords(wrongVersion)
        && !AccountStorage::validatedRecords(document({playable, duplicate}))
        && !AccountStorage::validatedRecords(document({playable, duplicateDefault}))
        && !AccountStorage::validatedRecords(document({playable, 7}));
}
}  // namespace

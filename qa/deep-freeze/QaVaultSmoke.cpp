// SPDX-License-Identifier: GPL-3.0-only
// Fake format and file-safety tests. Neither native DPAPI function is called.
#include "QaVaultSmoke.h"
#include "QaBootstrap.h"
#include "minecraft/auth/AccountFileProtection.h"
#include "minecraft/auth/AccountStorage.h"
#ifdef DEEP_FREEZE_QA_NATIVE_DPAPI
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/MinecraftAccount.h"
#include <QJsonArray>
#include <QJsonDocument>
#endif

#include <QFile>
#include <QString>
#include <windows.h>

#include "QaProtectedRecords.inc"

namespace {
using deep_freeze_qa::writeNew;
namespace Envelope = AccountFileProtection;
using File = AccountStorage::ProtectedFile;
using State = File::State;

const auto plainA = QByteArrayLiteral("QA in-memory document A; never a credential");
const auto plainB = QByteArrayLiteral("QA in-memory document B; never a credential");
const auto opaqueA = QByteArrayLiteral("\x05\x01\x9a\x11\x0f\x06\x55\x18");
const auto opaqueB = QByteArrayLiteral("\x06\x02\x9b\x22\x0e\x07\x66\x29");
thread_local int fakeSealCalls = 0;
thread_local int fakeOpenCalls = 0;

std::optional<QByteArray> fakeSeal(QByteArrayView plaintext)
{
    return Envelope::Detail::seal(plaintext, [](QByteArrayView bytes) -> std::optional<QByteArray> {
        ++fakeSealCalls;
        if (bytes == plainA)
            return opaqueA;
        if (bytes == plainB)
            return opaqueB;
        return {};
    });
}
std::optional<QByteArray> fakeOpen(QByteArrayView wire)
{
    return Envelope::Detail::open(wire, [](QByteArrayView opaque) -> std::optional<QByteArray> {
        ++fakeOpenCalls;
        if (opaque == opaqueA)
            return plainA;
        if (opaque == opaqueB)
            return plainB;
        return {};
    });
}

QByteArray readSmall(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    auto bytes = f.read(4096);
    return f.atEnd() ? bytes : QByteArray();
}

bool onlyKnown(const QDir& dir, const QStringList& paths)
{
    auto found = dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    auto want = paths;
    found.sort();
    want.sort();
    return found == want;
}

struct LockedDestination {
    HANDLE value;
    explicit LockedDestination(const QString& file)
        : value(CreateFileW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(file).utf16()),
                            GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT, nullptr))
    {
    }
    ~LockedDestination()
    {
        if (value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
    }
    bool ready() const
    {
        BY_HANDLE_FILE_INFORMATION info{};
        return value != INVALID_HANDLE_VALUE && GetFileInformationByHandle(value, &info)
            && (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == 0
            && info.nNumberOfLinks == 1;
    }
};

#ifdef DEEP_FREEZE_QA_NATIVE_DPAPI
bool nativeVault(const QDir& base, QString& error)
{
    auto fail = [&](QStringView text) {
        error = text.toString();
        return false;
    };
    if (QDir::current().canonicalPath() != base.absolutePath()
        || !base.mkdir(QStringLiteral("native-dpapi-cases"))) {
        return fail(u"native DPAPI private scratch not available");
    }
    const QDir box(base.filePath(QStringLiteral("native-dpapi-cases")));
    const auto legacy = box.filePath(QStringLiteral("accounts.json"));
    const auto oldBytes = QByteArrayLiteral("native QA legacy sentinel: never open or migrate");
    if (!writeNew(legacy, oldBytes))
        return fail(u"native DPAPI legacy fixture creation failed");

    const auto path = box.filePath(QStringLiteral("accounts.dpapi"));
    {
        File current(path, Envelope::protect, Envelope::unprotect);
        if (current.read().state != State::Missing || !current.write(plainA))
            return fail(u"native same-user DPAPI first commit failed");
    }
    const auto original = readSmall(path);
    if (!original.startsWith("DFACCT") || original.contains(plainA) || original.contains(plainB))
        return fail(u"native envelope shape or plaintext confinement failed");
    {
        File reopened(path, Envelope::protect, Envelope::unprotect);
        const auto read = reopened.read();
        if (read.state != State::Ready || read.contents != plainA)
            return fail(u"native ciphertext did not reopen with the same Windows user");
    }

    auto tampered = original;
    const auto offset = tampered.size() - 1;
    tampered[offset] = static_cast<char>(tampered.at(offset) ^ 0x40);
    auto future = original;
    future[6] = char(2);
    for (const auto& test : {
        std::pair{QStringLiteral("tampered.dpapi"), tampered},
        std::pair{QStringLiteral("future.dpapi"), future},
    }) {
        const auto local = box.filePath(test.first);
        if (!writeNew(local, test.second))
            return fail(u"native rejected-envelope fixture creation failed");
        File blocked(local, Envelope::protect, Envelope::unprotect);
        if (blocked.read().state != State::Blocked || blocked.write(plainB)
            || readSmall(local) != test.second) {
            return fail(u"native rejected envelope was opened or rewritten");
        }
    }

    // These are literal local JSON shapes, not real accounts or token-shaped
    // data. Run the production AccountList without autosave or refresh.
    const auto currentRoot = box.filePath(QStringLiteral("empty-schema.dpapi"));
    const auto empty = Envelope::protect(QByteArrayLiteral("{\"formatVersion\":3,\"accounts\":[]}"));
    if (!empty || !writeNew(currentRoot, *empty))
        return fail(u"native empty account-schema fixture creation failed");
    {
        AccountList accounts;
        accounts.setProtectedListFilePath(currentRoot, false);
        if (!accounts.loadList() || !accounts.protectedStorageUsable() || accounts.count() != 0
            || accounts.defaultAccount() || readSmall(currentRoot) != *empty) {
            return fail(u"native authenticated empty account schema did not open safely");
        }
    }
    const auto qaRow = MinecraftAccount::createOffline(QStringLiteral("QaVaultRow"))->saveToJson();
    const auto regularPayload = QJsonDocument(QJsonObject{
        {"formatVersion", 3}, {"accounts", QJsonArray{qaRow}}
    }).toJson(QJsonDocument::Compact);
    const auto mixedPayload = QJsonDocument(QJsonObject{
        {"formatVersion", 3}, {"accounts", QJsonArray{qaRow, QJsonValue(QJsonValue::Null)}}
    }).toJson(QJsonDocument::Compact);
    const auto regularRoot = box.filePath(QStringLiteral("canonical-row.dpapi"));
    const auto regular = Envelope::protect(regularPayload);
    if (!regular || !writeNew(regularRoot, *regular))
        return fail(u"native canonical account-row fixture creation failed");
    {
        AccountList accounts;
        accounts.setProtectedListFilePath(regularRoot, false);
        if (!accounts.loadList() || !accounts.protectedStorageUsable() || accounts.count() != 1
            || accounts.defaultAccount() || accounts.anyAccountIsValid()
            || accounts.at(0)->profileName() != QStringLiteral("QaVaultRow") || readSmall(regularRoot) != *regular) {
            return fail(u"native canonical synthetic row did not reopen without ownership");
        }
    }
    // Distinct in-memory account lists over a single isolated synthetic file:
    // dormant V3 is not rewritten just by reading, explicit reference opt-in
    // writes V4 once, a stale writer can neither reveal a new ID nor overwrite it.
    {
        AccountList first;
        AccountList stale;
        first.setProtectedListFilePath(regularRoot, false);
        stale.setProtectedListFilePath(regularRoot, false);
        if (!first.loadList() || !stale.loadList() || readSmall(regularRoot) != *regular)
            return fail(u"synthetic V3 alias baseline changed merely by loading");
        const auto reference = first.persistLocalAccountReference(first.at(0));
        if (!LocalAccountReference::valid(reference) || first.accountByLocalReference(reference) != first.at(0))
            return fail(u"protected alias not durably assigned to exact synthetic account");
        const auto upgraded = readSmall(regularRoot);
        if (upgraded == *regular || !stale.persistLocalAccountReference(stale.at(0)).isEmpty() ||
            stale.protectedStorageUsable() || readSmall(regularRoot) != upgraded)
            return fail(u"stale V3 writer published an alias or overwrote the new ciphertext");
        AccountList reopened;
        reopened.setProtectedListFilePath(regularRoot, false);
        if (!reopened.loadList() || reopened.count() != 1 || reopened.accountByLocalReference(reference) != reopened.at(0) ||
            reopened.at(0)->ownsMinecraft() || readSmall(regularRoot) != upgraded)
            return fail(u"protected alias did not reopen unchanged without creating entitlement");
        reopened.removeAccount(reopened.index(0, 0));
        if (!reopened.saveList() || reopened.accountByLocalReference(reference))
            return fail(u"removed synthetic account retained an active alias");
    }

    for (const auto& test : {
        std::pair{QStringLiteral("invalid-row.dpapi"), mixedPayload},
        std::pair{QStringLiteral("future-schema.dpapi"), QByteArrayLiteral("{\"formatVersion\":5,\"accounts\":[]}")},
    }) {
        const auto local = box.filePath(test.first);
        const auto sealed = Envelope::protect(test.second);
        if (!sealed || !writeNew(local, *sealed))
            return fail(u"native protected-schema negative fixture creation failed");
        AccountList accounts;
        accounts.setProtectedListFilePath(local, false);
        if (accounts.loadList() || accounts.protectedStorageUsable() || accounts.count() != 0
            || accounts.defaultAccount() || accounts.saveList() || readSmall(local) != *sealed) {
            return fail(u"native authenticated invalid account schema did not fail closed");
        }
    }

    if (!onlyKnown(box, {"accounts.dpapi", "accounts.json", "canonical-row.dpapi", "empty-schema.dpapi", "future-schema.dpapi",
                         "future.dpapi", "invalid-row.dpapi", "tampered.dpapi"})
        || readSmall(legacy) != oldBytes || readSmall(path) != original
        || !writeNew(base.filePath(QStringLiteral("native-dpapi.ok")),
                     QByteArrayLiteral("native-dpapi-same-user; synthetic-only; roundtrip; tamper-rejected; future-rejected; account-schema-fail-closed; legacy-unchanged\n"))) {
        return fail(u"native fixture confinement or final marker failed");
    }
    return true;
}
#endif
}

bool deep_freeze_qa::runVaultSmoke(const QDir& base, QString& error)
{
    auto fail = [&](QStringView text) {
        error = text.toString();
        return false;
    };
    if (QDir::current().canonicalPath() != base.absolutePath() || !base.mkdir(QStringLiteral("protected-store-cases")))
        return fail(u"invalid scratch root");
    const QDir box(base.filePath(QStringLiteral("protected-store-cases")));
    if (!checkValidatedRecords())
        return fail(u"protected JSON record validation failed");
    fakeSealCalls = fakeOpenCalls = 0;
    const auto a = fakeSeal(plainA);
    const auto b = fakeSeal(plainB);
    if (!a || !b || a->size() != Envelope::Detail::headerBytes + opaqueA.size()
        || !a->startsWith("DFACCT") || a->contains(plainA) || a->contains(plainB) || *a == *b)
        return fail(u"synthetic envelope shape is invalid");

    auto badMagic = *a;
    badMagic[0] = 'X';
    auto badVersion = *a;
    badVersion[6] = char(2);
    auto badLength = *a;
    badLength[8] = char(0);
    const auto callsBefore = fakeOpenCalls;
    for (const auto& malformed : {QByteArray(), a->left(Envelope::Detail::headerBytes - 1),
                                  a->left(Envelope::Detail::headerBytes), badMagic, badVersion,
                                  badLength, *a + QByteArrayLiteral("tail")}) {
        if (fakeOpen(malformed))
            return fail(u"malformed envelope reached acceptance");
    }
    const bool decoderWasNotCalled = fakeOpenCalls == callsBefore;
    const auto decodedA = fakeOpen(*a);
    if (!decoderWasNotCalled || !decodedA || *decodedA != plainA)
        return fail(u"envelope checks did not precede the fake codec");
    const auto unrecognized = Envelope::Detail::seal(plainA, [](QByteArrayView) {
        return std::optional<QByteArray>(QByteArrayLiteral("\x01\x0c\x55"));
    });
    if (!unrecognized || fakeOpen(*unrecognized))
        return fail(u"fake codec rejection did not propagate");
    if (Envelope::Detail::open(*a, [](QByteArrayView) {
            return std::optional<QByteArray>(QByteArray(Envelope::maxPlaintextBytes + 1, '\x01'));
        }))
        return fail(u"oversized decoded payload accepted");

    const auto legacy = box.filePath(QStringLiteral("accounts.json"));
    const auto oldBytes = QByteArrayLiteral("legacy synthetic sentinel; never migrate or replace");
    if (!writeNew(legacy, oldBytes))
        return fail(u"could not create isolated sentinel");
    const auto path = box.filePath(QStringLiteral("accounts.dpapi"));
    File active(path, fakeSeal, fakeOpen);
    const int opening = fakeOpenCalls;
    const int protecting = fakeSealCalls;
    if (active.write(plainA) || fakeSealCalls != protecting || QFileInfo::exists(path)
        || active.read().state != State::Missing || fakeOpenCalls != opening
        || !active.write(plainA) || readSmall(path) != *a || readSmall(legacy) != oldBytes
        || !onlyKnown(box, {"accounts.dpapi", "accounts.json"}))
        return fail(u"missing-store opt-in or encrypted-only first commit failed");
    File wrongSuffix(legacy, fakeSeal, fakeOpen);
    const int oldOpen = fakeOpenCalls;
    if (wrongSuffix.read().state != State::Blocked || wrongSuffix.write(plainB)
        || readSmall(legacy) != oldBytes || fakeOpenCalls != oldOpen)
        return fail(u"plaintext legacy format was accepted or opened");

    File stale(path, fakeSeal, fakeOpen);
    if (stale.read().contents != plainA || !active.write(plainB)
        || stale.write(plainA) || stale.read().state != State::Blocked || readSmall(path) != *b)
        return fail(u"stale revision overwritten or allowed to reset");
    File explicitBlock(path, fakeSeal, fakeOpen);
    if (explicitBlock.read().contents != plainB)
        return fail(u"fresh protected writer did not read its synthetic data");
    explicitBlock.block();
    if (explicitBlock.write(plainA) || readSmall(path) != *b)
        return fail(u"blocked protected store could still write");
    if (active.write(QByteArrayLiteral("unrecognized synthetic plaintext")) || readSmall(path) != *b)
        return fail(u"codec failure touched existing store");
    {
        // Exact owned synthetic object, with no delete/rename share.
        LockedDestination holds(path);
        if (!holds.ready() || active.write(plainA) || readSmall(path) != *b
            || !onlyKnown(box, {"accounts.dpapi", "accounts.json"}))
            return fail(u"QSaveFile failure lost existing encrypted bytes or left a temp record");
    }

    if (!box.mkdir("occupied.dpapi"))
        return fail(u"could not prepare directory collision");
    const auto occupied = box.filePath("occupied.dpapi");
    const auto marker = QDir(occupied).filePath("sentinel.txt");
    if (!writeNew(marker, oldBytes))
        return fail(u"directory sentinel unavailable");
    File collision(occupied, fakeSeal, fakeOpen);
    if (collision.read().state != State::Blocked || collision.write(plainA)
        || readSmall(marker) != oldBytes || !QFileInfo(occupied).isDir())
        return fail(u"nonregular protected path lost unrelated marker");

    const auto corrupt = box.filePath("corrupt.dpapi");
    if (!writeNew(corrupt, *unrecognized))
        return fail(u"could not prepare corrupt protected copy");
    File quarantine(corrupt, fakeSeal, fakeOpen);
    if (quarantine.read().state != State::Blocked || quarantine.write(plainA)
        || readSmall(corrupt) != *unrecognized)
        return fail(u"corrupt protected bytes were changed");
    const auto tooBig = box.filePath("oversized.dpapi");
    {
        QFile f(tooBig);
        if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly) || !f.resize(Envelope::maxFileBytes + 1))
            return fail(u"could not create oversized synthetic record");
    }
    const int limitCalls = fakeOpenCalls;
    File limited(tooBig, fakeSeal, fakeOpen);
    if (limited.read().state != State::Blocked || limited.write(plainA)
        || fakeOpenCalls != limitCalls || QFileInfo(tooBig).size() != Envelope::maxFileBytes + 1)
        return fail(u"oversized store entered codec or was replaced");

#ifdef DEEP_FREEZE_QA_NATIVE_DPAPI
    if (!nativeVault(base, error))
        return false;
#endif

    if (!writeNew(base.filePath("protected-store.ok"),
                  QByteArrayLiteral("fake-codec-only; exact-header; no-native-DPAPI; no-legacy; nonregular; corrupt; size; revoked-revision; QSaveFile-rollback\n")))
        return fail(u"could not record storage results");
    return true;
}

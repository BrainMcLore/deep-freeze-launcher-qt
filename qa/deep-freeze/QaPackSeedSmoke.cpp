// SPDX-License-Identifier: GPL-3.0-only
// A deny-network shadow test using only newly created files under its own run.
#include "QaPackSeedSmoke.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <iterator>
#include <utility>

#include "Application.h"
#include "InstanceList.h"
#include "PreinstalledPack.h"
#include "QaBootstrap.h"
#include "minecraft/MinecraftInstance.h"

#ifdef Q_OS_WIN
#include <windows.h>
#include <winioctl.h>
#endif

namespace {
using DeepFreezePreinstall::Result;
using deep_freeze_qa::writeNew;

const auto fixtureBytes = QByteArrayLiteral("Deep Freeze QA synthetic inert bytes; not executable\n");
const auto pinMinecraft = QStringLiteral("26.4");
const auto pinFabric = QStringLiteral("0.20.1");
const auto instanceId = QStringLiteral("deep-freeze-26-4mods");
const auto markerLeaf = QStringLiteral(".deep-freeze-pack6-once");

QByteArray digest(const QByteArray& bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
}

QByteArray readSmall(const QString& path)
{
    const QFileInfo meta(path);
    QFile file(path);
    return meta.isFile() && !meta.isSymLink() && !meta.isJunction() && meta.size() <= 16384
            && file.open(QIODevice::ReadOnly)
        ? file.read(16385)
        : QByteArray{};
}

QJsonObject fixtureRow()
{
    return {
        {QStringLiteral("sha256"), QString::fromLatin1(digest(fixtureBytes))},
        {QStringLiteral("size"), static_cast<int>(fixtureBytes.size())},
    };
}

QByteArray recipe(const QJsonArray& rows)
{
    const QJsonObject pack {
        {QStringLiteral("format"), 1},
        {QStringLiteral("minecraft"), pinMinecraft},
        {QStringLiteral("fabricLoader"), pinFabric},
        {QStringLiteral("mods"), rows},
    };
    return QJsonDocument(pack).toJson(QJsonDocument::Compact);
}

struct Fixture {
    explicit Fixture(const QDir& output)
        : temp(output.filePath(QStringLiteral("pack6-case-XXXXXX")))
        , app(temp.path())
        , data(app.filePath(QStringLiteral("UserData")))
        , instances(data.filePath(QStringLiteral("instances")))
        , target(instances.filePath(instanceId))
        , bundle(app.filePath(QStringLiteral("pack6")))
    {
    }

    bool prepare(const QByteArray& manifest, const QByteArray& actualPayload = {})
    {
        return temp.isValid() && QDir().mkpath(instances.absolutePath())
            && QDir().mkpath(bundle.absolutePath())
            && writeNew(bundle.filePath(QStringLiteral("manifest.json")), manifest)
            && (actualPayload.isNull()
                || (QDir().mkpath(bundle.filePath(QStringLiteral("files"))) && writeNew(sourceJar(), actualPayload)));
    }

    QString sourceJar() const
    {
        return bundle.filePath(QStringLiteral("files/") + QString::fromLatin1(digest(fixtureBytes)) + QStringLiteral(".jar"));
    }

    Result install(const QByteArray& sha) const
    {
        return DeepFreezePreinstall::install(app.absolutePath(), data.absolutePath(), sha);
    }

    bool untouched() const
    {
        return instances.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System).isEmpty()
            && !QFileInfo::exists(data.filePath(markerLeaf));
    }

    QTemporaryDir temp;
    QDir app;
    QDir data;
    QDir instances;
    QDir target;
    QDir bundle;
};

#ifdef Q_OS_WIN
// A directory junction uses no installed-profile path and needs no Developer
// Mode / symlink privilege. Both endpoints are named in our own test scratch.
struct Junction {
    explicit Junction(QString path)
        : path(std::move(path))
    {
    }

    bool create(const QString& destination)
    {
        if (!QDir().mkdir(path))
            return false;
        created = true;
        const QString print = QDir::toNativeSeparators(destination);
        const QString substitute = QStringLiteral("\\??\\") + print;
        struct MountData {
            DWORD tag;
            WORD length;
            WORD reserved;
            WORD substituteOffset;
            WORD substituteLength;
            WORD printOffset;
            WORD printLength;
            WCHAR buffer[2048];
        } value{};
        const size_t chars = static_cast<size_t>(substitute.size() + 1 + print.size() + 1);
        if (chars > std::size(value.buffer))
            return false;
        value.tag = IO_REPARSE_TAG_MOUNT_POINT;
        value.length = static_cast<WORD>(8 + chars * sizeof(WCHAR));
        value.substituteLength = static_cast<WORD>(substitute.size() * sizeof(WCHAR));
        value.printOffset = static_cast<WORD>((substitute.size() + 1) * sizeof(WCHAR));
        value.printLength = static_cast<WORD>(print.size() * sizeof(WCHAR));
        substitute.toWCharArray(value.buffer);
        print.toWCharArray(value.buffer + substitute.size() + 1);
        const auto native = QDir::toNativeSeparators(path);
        const HANDLE handle = CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                          FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
            return false;
        DWORD count = 0;
        const bool success = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, &value, 8 + value.length,
                                             nullptr, 0, &count, nullptr) != FALSE;
        CloseHandle(handle);
        const DWORD attributes = GetFileAttributesW(reinterpret_cast<LPCWSTR>(native.utf16()));
        return success && attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    }

    ~Junction()
    {
        if (created) {
            const auto native = QDir::toNativeSeparators(path);
            RemoveDirectoryW(reinterpret_cast<LPCWSTR>(native.utf16()));
        }
    }

    QString path;
    bool created = false;
};
#endif
}

bool deep_freeze_qa::runPackSeedSmoke(Application& app, const QDir& output, QString& reason)
{
    const auto fail = [&](const char* error) {
        reason = QString::fromLatin1(error);
        return false;
    };
    const auto empty = recipe({});
    const auto good = recipe({fixtureRow()});
    const auto emptySha = digest(empty);
    const auto goodSha = digest(good);

    {
        Fixture f(output);
        if (!f.temp.isValid() || f.install({}) != Result::Disabled)
            return fail("pack seed: unconfigured build was not disabled");
        if (!QDir().mkpath(f.data.absolutePath()) || f.install(emptySha) != Result::Missing
            || f.install(QByteArrayLiteral("bad-digest")) != Result::Rejected)
            return fail("pack seed: missing or unsealed fixture did not fail safely");
    }
    {
        Fixture f(output);
        if (!f.prepare(empty))
            return fail("pack seed: could not prepare empty synthetic seed");
        const auto outside = f.app.filePath(QStringLiteral("QA-separate-data"));
        if (!QDir().mkpath(outside) || DeepFreezePreinstall::install(f.app.absolutePath(), outside, emptySha) != Result::Rejected
            || !f.untouched() || QDir(outside).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size() != 0)
            return fail("pack seed: non-adjacent data root was touched");
        if (f.install(goodSha) != Result::Rejected || !f.untouched())
            return fail("pack seed: wrong manifest hash produced output");
        if (f.install(emptySha) != Result::Installed || !QFileInfo::exists(f.data.filePath(markerLeaf)))
            return fail("pack seed: verified empty skeleton did not publish once");
        if (readSmall(f.target.filePath(QStringLiteral("instance.cfg")))
                != QByteArrayLiteral("InstanceType=OneSix\niconKey=default\nname=26.4mods (clean base)\n")
            || QFileInfo::exists(f.target.filePath(QStringLiteral("minecraft/options.txt")))
            || QFileInfo::exists(f.target.filePath(QStringLiteral(".minecraft/options.txt")))
            || QFileInfo::exists(f.target.filePath(QStringLiteral("minecraft/servers.dat")))
            || QFileInfo::exists(f.target.filePath(QStringLiteral(".minecraft/servers.dat")))
            || QFileInfo::exists(f.target.filePath(QStringLiteral("accounts.dpapi")))
            || QFileInfo::exists(f.target.filePath(QStringLiteral("accounts.json"))))
            return fail("pack seed: generated instance unexpectedly contains private/default-regen inputs");

        const auto profile = QJsonDocument::fromJson(readSmall(f.target.filePath(QStringLiteral("mmc-pack.json"))));
        const QJsonArray expectedPins{
            QJsonObject{{QStringLiteral("uid"), QStringLiteral("net.minecraft")}, {QStringLiteral("version"), pinMinecraft},
                        {QStringLiteral("important"), true}},
            QJsonObject{{QStringLiteral("uid"), QStringLiteral("net.fabricmc.fabric-loader")}, {QStringLiteral("version"), pinFabric}},
        };
        if (profile.object() != QJsonObject{{QStringLiteral("formatVersion"), 1}, {QStringLiteral("components"), expectedPins}})
            return fail("pack seed: constructed profile does not contain only the approved settings and pins");

        // Actual launcher model; no component resolver/download task started.
        {
            InstanceList instances(app.settings(), {f.instances.absolutePath()});
            instances.loadList();
            const auto local = instances.getInstanceById(instanceId);
            if (instances.rowCount() != 1 || !local || local->name() != QStringLiteral("26.4mods (clean base)"))
                return fail("pack seed: native first enumeration did not discover the approved instance");
        }
        const auto userOptions = f.target.filePath(QStringLiteral("minecraft/options.txt"));
        if (!f.target.mkpath(QStringLiteral("minecraft")) || !writeNew(userOptions, QByteArrayLiteral("synthetic-user-edit"))
            || f.install(emptySha) != Result::AlreadyHandled || readSmall(userOptions) != QByteArrayLiteral("synthetic-user-edit"))
            return fail("pack seed: later run rewrote the installed instance");
        // A move into the same disposable fixture models a removed active
        // instance without deleting mutable user state or any outside path.
        if (!f.instances.rename(instanceId, QStringLiteral("QA-removed-instance"))
            || f.install(emptySha) != Result::AlreadyHandled || QFileInfo::exists(f.target.absolutePath())
            || readSmall(f.instances.filePath(QStringLiteral("QA-removed-instance/minecraft/options.txt")))
                   != QByteArrayLiteral("synthetic-user-edit"))
            return fail("pack seed: removal of the installed instance caused an unsolicited reinstall");
    }
    {
        Fixture f(output);
        if (!f.prepare(empty) || !QDir().mkdir(f.target.absolutePath()))
            return fail("pack seed: could not prepare an existing empty instance");
        if (f.install(emptySha) != Result::AlreadyHandled
            || !f.target.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System).isEmpty()
            || !f.instances.rmdir(instanceId) || f.install(emptySha) != Result::AlreadyHandled
            || QFileInfo::exists(f.target.absolutePath()))
            return fail("pack seed: existing or deliberately removed instance changed");
    }
    {
        Fixture f(output);
        if (!f.prepare(good, fixtureBytes) || f.install(goodSha) != Result::Installed)
            return fail("pack seed: verified inert fixture was not installed");
        const QDir mods(f.target.filePath(QStringLiteral("minecraft/mods")));
        const auto files = mods.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
        const auto approvedLeaf = QString::fromLatin1(digest(fixtureBytes)) + QStringLiteral(".jar");
        if (files != QStringList{approvedLeaf} || readSmall(mods.filePath(approvedLeaf)) != fixtureBytes)
            return fail("pack seed: verified payload did not retain exact bytes");
    }
    {
        Fixture f(output);
        if (!f.prepare(good, QByteArray(fixtureBytes.size(), 'X'))
            || f.install(goodSha) != Result::Rejected || !f.untouched())
            return fail("pack seed: same-sized wrong payload hash published or left writes");
    }
    {
        Fixture f(output);
        if (!f.prepare(good) || !f.bundle.mkdir(QStringLiteral("files"))
            || f.install(goodSha) != Result::Rejected || !f.untouched())
            return fail("pack seed: absent manifest member published or left writes");
    }
    {
        QJsonObject unsafe = fixtureRow();
        unsafe[QStringLiteral("sha256")] = QStringLiteral("fixture:stream");
        QJsonObject path = fixtureRow();
        path[QStringLiteral("path")] = QStringLiteral("unexpected");
        QJsonObject lexicalParent = fixtureRow();
        lexicalParent[QStringLiteral("sha256")] = QStringLiteral("fixed/../fixture");
        QJsonObject longPayload = fixtureRow();
        longPayload[QStringLiteral("size")] = 2147483647;
        QJsonObject invalidSize = fixtureRow();
        invalidSize[QStringLiteral("size")] = 1.5;
        QJsonObject capAlias = fixtureRow();
        capAlias[QStringLiteral("sha256")] = QString::fromLatin1(digest(fixtureBytes).toUpper());
        auto duplicateKey = empty;
        duplicateKey.replace("\"format\":1", "\"format\":1,\"format\":1");
        if (duplicateKey == empty)
            return fail("pack seed: could not generate duplicate-key fixture");
        for (const auto& bad : {
                 recipe({unsafe}), recipe({path}), recipe({lexicalParent}), recipe({longPayload}), recipe({invalidSize}), duplicateKey,
                 recipe({fixtureRow(), fixtureRow()}), recipe({fixtureRow(), capAlias}),
             }) {
            Fixture f(output);
            if (!f.prepare(bad, fixtureBytes) || f.install(digest(bad)) != Result::Rejected || !f.untouched())
                return fail("pack seed: unsafe or oversized manifest row was not rejected");
        }
    }
#ifdef Q_OS_WIN
    {
        Fixture f(output);
        if (!f.prepare(empty))
            return fail("pack seed: could not prepare reparse fixture");
        const auto sibling = f.app.filePath(QStringLiteral("QA-private-empty-target"));
        Junction dangling(f.target.absolutePath());
        if (!QDir().mkdir(sibling) || !dangling.create(sibling) || !QDir().rmdir(sibling))
            return fail("pack seed: could not create dangling Windows directory junction");
        const auto native = QDir::toNativeSeparators(f.target.absolutePath());
        const auto before = GetFileAttributesW(reinterpret_cast<LPCWSTR>(native.utf16()));
        const auto installed = f.install(emptySha);
        const auto after = GetFileAttributesW(reinterpret_cast<LPCWSTR>(native.utf16()));
        if (before == INVALID_FILE_ATTRIBUTES || (before & FILE_ATTRIBUTE_REPARSE_POINT) == 0
            || installed != Result::AlreadyHandled || before != after || QFileInfo::exists(sibling))
            return fail("pack seed: dangling destination junction was followed or changed");
    }
    {
        Fixture f(output);
        if (!f.temp.isValid() || !QDir().mkpath(f.bundle.absolutePath())
            || !writeNew(f.bundle.filePath(QStringLiteral("manifest.json")), empty))
            return fail("pack seed: could not prepare aliased parent fixture");
        const auto sibling = f.app.filePath(QStringLiteral("QA-private-real-root"));
        Junction alias(f.data.absolutePath());
        if (!QDir().mkdir(sibling) || !alias.create(sibling)
            || f.install(emptySha) != Result::Rejected
            || !QDir(sibling).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System).isEmpty())
            return fail("pack seed: aliased UserData was followed or changed");
    }
    {
        Fixture f(output);
        if (!f.prepare(good) || !f.bundle.mkdir(QStringLiteral("files")))
            return fail("pack seed: could not prepare hard-link fixture");
        const auto sibling = f.app.filePath(QStringLiteral("synthetic-original"));
        const auto linked = QDir::toNativeSeparators(f.sourceJar());
        const auto native = QDir::toNativeSeparators(sibling);
        if (!writeNew(sibling, fixtureBytes)
            || !CreateHardLinkW(reinterpret_cast<LPCWSTR>(linked.utf16()), reinterpret_cast<LPCWSTR>(native.utf16()), nullptr)
            || f.install(goodSha) != Result::Rejected || !f.untouched() || readSmall(sibling) != fixtureBytes)
            return fail("pack seed: multiply linked payload was consumed or changed");
    }
#endif
    return writeNew(output.filePath(QStringLiteral("pack-seed.ok")),
                    QByteArrayLiteral("pack-seed-synthetic-v1: activation; native-discovery; no-overwrite; no-reinstall; hashes; strict-budget; windows-reparse\n"))
        || fail("pack seed: could not create exact result marker");
}

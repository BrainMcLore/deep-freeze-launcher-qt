// SPDX-License-Identifier: GPL-3.0-only
// Independent installer-engine test: the EXE paths below contain inert bytes.
// Do not pass a real known folder, installation, or account store to this test.
#include "installer/core/InstallEngine.h"
#include "launcher/InstalledLayout.h"

#include <QCoreApplication>
#include <QDebug>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QRegularExpression>
#include <QTemporaryDir>

#include <stdexcept>
#include <utility>

#ifndef Q_OS_WIN
#error This synthetic installer target is restricted to Windows.
#endif
#ifndef DEEP_FREEZE_INSTALLER_TEST
#error Enable only the reviewed synthetic installer seam.
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winioctl.h>
#include <iterator>

namespace {
using namespace DeepFreezeInstaller;

const auto mark = QStringLiteral(".deep-freeze-install-v1");
const auto transaction = QStringLiteral(".deep-freeze-transaction");
const auto receipt = QStringLiteral(".deep-freeze-app-manifest.json");
const auto mainExe = QStringLiteral("deepfreeze.exe");
const auto first = QByteArrayLiteral("QA inert release-A program fixture, never executable\n");
const auto second = QByteArrayLiteral("QA inert release-B fixture, not executable\n");

void expect(bool verdict, const char* explanation)
{
    if (!verdict)
        throw std::runtime_error(explanation);
}

bool writeNew(const QString& path, const QByteArray& bytes)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::NewOnly)
        && f.write(bytes) == bytes.size() && f.flush();
}

QByteArray readTiny(const QString& path)
{
    const QFileInfo info(path);
    QFile f(path);
    if (info.isFile() && !info.isSymLink() && !info.isJunction() && info.size() <= 16384
        && f.open(QIODevice::ReadOnly))
        return f.read(16385);
    return {};
}

QByteArray hash(const QByteArray& bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
}

QJsonObject row(const QString& path, const QByteArray& bytes)
{
    return QJsonObject{{QStringLiteral("path"), path}, {QStringLiteral("size"), int(bytes.size())},
                       {QStringLiteral("sha256"), QString::fromLatin1(hash(bytes))}};
}

QByteArray manifest(const QString& version, const QJsonArray& files)
{
    return QJsonDocument(QJsonObject{{QStringLiteral("format"), 1}, {QStringLiteral("version"), version},
                                     {QStringLiteral("files"), files}}).toJson(QJsonDocument::Compact);
}

struct Synthetic {
    explicit Synthetic(const QDir& run)
        : scratch(run.filePath(QStringLiteral("case-XXXXXX")))
        , root(scratch.path())
        , programs(root.filePath(QStringLiteral("Programs")))
        , owned(programs.filePath(QStringLiteral("Deep Freeze Launcher")))
        , app(owned.filePath(QStringLiteral("app")))
        , data(owned.filePath(QStringLiteral("UserData")))
    {
        expect(scratch.isValid(), "cannot make new installer scratch fixture");
    }

    bool prepare(const QDir& source, const QByteArray& raw, const QByteArray& bytes)
    {
        return QDir().mkdir(source.absolutePath())
            && writeNew(source.filePath(QStringLiteral("manifest.json")), raw)
            && writeNew(source.filePath(mainExe), bytes);
    }

    ResultCode run(Operation mode, const QDir& source, const QByteArray& raw, const Hooks& hooks = {}, bool failActivation = false)
    {
        return runForTest(mode, programs.absolutePath(), source.absolutePath(), hash(raw), hooks, failActivation);
    }

    QDir source(const QString& name) const { return QDir(root.filePath(name)); }

    QTemporaryDir scratch;
    QDir root;
    QDir programs;
    QDir owned;
    QDir app;
    QDir data;
};

void checkLifecycle(const QDir& output)
{
    Synthetic d(output);
    const auto p1 = d.source(QStringLiteral("A"));
    const auto p2 = d.source(QStringLiteral("B"));
    const auto v1 = QStringLiteral("1.0.0");
    const auto v2 = QStringLiteral("1.1.0");
    const auto raw1 = manifest(v1, {row(mainExe, first)});
    const auto raw2 = manifest(v2, {row(mainExe, second)});
    expect(d.prepare(p1, raw1, first) && d.prepare(p2, raw2, second), "cannot prepare both inert package versions");
    expect(QDir().mkdir(d.programs.absolutePath()), "cannot make isolated Programs fixture");
    const auto neighbor = d.programs.filePath(QStringLiteral("Unrelated synthetic product"));
    expect(QDir().mkdir(neighbor) && writeNew(QDir(neighbor).filePath(QStringLiteral("leave.txt")), first),
           "cannot make isolated unrelated fixture");
    expect(inspectForTest(d.programs.absolutePath()).state == InstalledState::Absent, "clean install preflight is not absent");

    QList<Phase> seen;
    Hooks hooks{[&](Phase phase, quint64 bytes, quint64 total, bool canCancel) {
        expect(total == 0 || bytes <= total, "installer progress exceeds actual payload");
        expect((phase != Phase::Commit && phase != Phase::Done) || !canCancel, "cancel surfaced during commit");
        if (seen.isEmpty() || seen.last() != phase)
            seen.append(phase);
    }, [] { return false; }};
    expect(d.run(Operation::Install, p1, raw1, hooks) == ResultCode::Success
           && seen == QList<Phase>{Phase::Verify, Phase::Stage, Phase::Commit, Phase::Done},
           "exact native fixture install did not complete in the expected phases");
    const auto afterInstall = inspectForTest(d.programs.absolutePath());
    expect(afterInstall.state == InstalledState::Installed && afterInstall.version == v1
           && afterInstall.destination == d.owned.absolutePath()
           && readTiny(d.owned.filePath(mark)) == QByteArrayLiteral("deep-freeze-install-v1\n")
           && readTiny(d.app.filePath(receipt)) == raw1 && readTiny(d.app.filePath(mainExe)) == first,
           "installed ownership/manifest or inert application bytes differ");
    expect(d.data.exists() && !QFileInfo(d.data.absolutePath()).isJunction()
           && d.data.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System).isEmpty(),
           "fresh installed data directory must already exist, ordinary and empty");
    const auto recognized = DeepFreezeInstalledLayout::resolveForTest(d.app.absolutePath(), d.root.absolutePath());
    expect(recognized.state == DeepFreezeInstalledLayout::State::Ready && recognized.dataDirectory == d.data.absolutePath()
           && recognized.setupLockPath == d.owned.filePath(QStringLiteral(".deep-freeze-setup.lock")),
           "launcher does not recognize the installer-created sibling data layout");
    expect(DeepFreezeInstalledLayout::resolveForTest(p1.absolutePath(), d.root.absolutePath()).state
               == DeepFreezeInstalledLayout::State::NotInstalled, "portable fixture was treated as installed");
    {
        const auto lease = DeepFreezeInstalledLayout::takeRunLease(recognized);
        expect(bool(lease), "launcher must be able to hold the known setup lock as a shared reader");
        expect(d.run(Operation::Upgrade, p2, raw2) == ResultCode::Busy
               && runForTest(Operation::Uninstall, d.programs.absolutePath(), {}, {}) == ResultCode::Busy
               && readTiny(d.app.filePath(mainExe)) == first,
               "shared live-layout lease did not block setup changes");
    }
    expect(d.run(Operation::Install, p1, raw1) == ResultCode::AlreadyCurrent, "same payload was not recognized as current");

    // This is a fake account marker, not DPAPI or a serialized account.
    const auto vault = d.data.filePath(QStringLiteral("accounts.dpapi"));
    const auto oldPlain = d.data.filePath(QStringLiteral("unmanaged-not-an-account.txt"));
    const auto user = d.data.filePath(QStringLiteral("instances/synthetic-world/options.txt"));
    const auto unknown = d.owned.filePath(QStringLiteral("unrelated-owner-note.txt"));
    expect(d.data.mkpath(QStringLiteral("instances/synthetic-world"))
           && writeNew(vault, QByteArrayLiteral("inert protected-file marker"))
           && writeNew(user, QByteArrayLiteral("synthetic non-identity options"))
           && writeNew(oldPlain, first) && writeNew(unknown, second), "cannot create synthetic preserved data");

    expect(d.run(Operation::Upgrade, p2, raw2, {}, true) == ResultCode::IoError,
           "injected activation fault did not reach successful rollback");
    expect(readTiny(d.app.filePath(mainExe)) == first && readTiny(d.app.filePath(receipt)) == raw1
           && readTiny(vault) == QByteArrayLiteral("inert protected-file marker")
           && !QFileInfo::exists(d.owned.filePath(transaction)),
           "failed upgrade left a partial payload or altered identity");
    expect(d.run(Operation::Upgrade, p2, raw2) == ResultCode::Success
           && inspectForTest(d.programs.absolutePath()).version == v2
           && readTiny(d.app.filePath(mainExe)) == second && readTiny(d.app.filePath(receipt)) == raw2
           && readTiny(vault) == QByteArrayLiteral("inert protected-file marker")
           && readTiny(user) == QByteArrayLiteral("synthetic non-identity options"),
           "native upgrade changed non-payload data or failed its byte seal");
    expect(d.run(Operation::Upgrade, p1, raw1) == ResultCode::Conflict
           && d.run(Operation::Upgrade, p2, raw2) == ResultCode::AlreadyCurrent
           && readTiny(d.app.filePath(mainExe)) == second && readTiny(d.app.filePath(receipt)) == raw2
           && readTiny(vault) == QByteArrayLiteral("inert protected-file marker")
           && readTiny(user) == QByteArrayLiteral("synthetic non-identity options"),
           "older or duplicate payload changed the installed active state");

    expect(runForTest(Operation::Uninstall, d.programs.absolutePath(), {}, {}) == ResultCode::Success,
           "deliberate exact synthetic uninstall failed");
    expect(!QFileInfo::exists(d.app.absolutePath()) && !QFileInfo::exists(vault)
           && !QFileInfo::exists(d.owned.filePath(transaction))
           && readTiny(user) == QByteArrayLiteral("synthetic non-identity options")
           && readTiny(oldPlain) == first && readTiny(unknown) == second
           && readTiny(QDir(neighbor).filePath(QStringLiteral("leave.txt"))) == first,
           "uninstall removed unknown non-identity data or kept the synthetic vault");
    expect(inspectForTest(d.programs.absolutePath()).state == InstalledState::Absent,
           "retained non-payload data was misrepresented as an installed app");
}


void checkRecoveryOnly(const QDir& output)
{
    // Manufacture both interrupted states solely through the production
    // transaction path and its own test-only interruption seam. No fabricated
    // intent, copied account data, or replacement payload is used to recover.
    for (const auto at : {InterruptionForTest::AfterBackup, InterruptionForTest::AfterCommit}) {
        Synthetic d(output);
        const bool committed = at == InterruptionForTest::AfterCommit;
        const auto p1 = d.source(QStringLiteral("A"));
        const auto p2 = d.source(QStringLiteral("B"));
        const auto v1 = QStringLiteral("1.0.0");
        const auto v2 = QStringLiteral("1.1.0");
        const auto a = manifest(v1, {row(mainExe, first)});
        const auto b = manifest(v2, {row(mainExe, second)});
        expect(d.prepare(p1, a, first) && d.prepare(p2, b, second)
               && d.run(Operation::Install, p1, a) == ResultCode::Success,
               "cannot prepare both versions of the synthetic recovery case");

        const auto identity = d.data.filePath(QStringLiteral("accounts.dpapi"));
        const auto world = d.data.filePath(QStringLiteral("instances/fixture/world.txt"));
        const auto ownerNote = d.owned.filePath(QStringLiteral("user-note.txt"));
        const auto identitySentinel = QByteArrayLiteral("inert recovery identity sentinel");
        const auto worldSentinel = QByteArrayLiteral("synthetic non-identity recovery world");
        expect(d.data.mkpath(QStringLiteral("instances/fixture"))
               && writeNew(identity, identitySentinel) && writeNew(world, worldSentinel)
               && writeNew(ownerNote, first), "cannot prepare synthetic preserved recovery data");

        expect(runForTest(Operation::Upgrade, d.programs.absolutePath(), p2.absolutePath(), hash(b), {}, false, at)
                   == ResultCode::RecoveryRequired
               && inspectForTest(d.programs.absolutePath()).state == InstalledState::RecoveryRequired
               && QFileInfo(d.owned.filePath(transaction)).isDir(), "native seam did not leave a pending transaction");
        const QDir tx(d.owned.filePath(transaction));
        expect(readTiny(tx.filePath(QStringLiteral("previous/deepfreeze.exe"))) == first,
               "pending native transaction lost old application bytes");
        if (committed) {
            expect(readTiny(tx.filePath(QStringLiteral("committed"))) == QByteArrayLiteral("committed\n")
                   && readTiny(d.app.filePath(mainExe)) == second,
                   "post-commit fixture did not leave the already committed B visible");
        } else {
            expect(!QFileInfo::exists(tx.filePath(QStringLiteral("committed")))
                   && !d.app.exists()
                   && readTiny(tx.filePath(QStringLiteral("staged/deepfreeze.exe"))) == second,
                   "after-backup fixture did not leave staged B with active A suspended");
        }

        // An ordinary request cannot implicitly recover a pending transaction.
        // Uninstall has no package input; it must not touch these data markers.
        expect(runForTest(Operation::Uninstall, d.programs.absolutePath(), {}, {}) == ResultCode::RecoveryRequired
               && inspectForTest(d.programs.absolutePath()).state == InstalledState::RecoveryRequired
               && readTiny(identity) == identitySentinel && readTiny(world) == worldSentinel,
               "ordinary operation altered a pending transaction or existing data");
        expect(d.root.rename(QStringLiteral("A"), QStringLiteral("disconnected-A"))
               && d.root.rename(QStringLiteral("B"), QStringLiteral("disconnected-B"))
               && !p1.exists() && !p2.exists(), "could not detach both original fixture payloads");

        QList<Phase> phases;
        const Hooks recoverOnly{[&](Phase phase, quint64, quint64, bool canCancel) {
            expect(!canCancel, "recovery-only advertised cancellation while resolving owned changes");
            if (phases.isEmpty() || phases.last() != phase)
                phases.append(phase);
        }, [] { return false; }};
        expect(recoverPendingForTest(d.programs.absolutePath(), recoverOnly) == ResultCode::Success
               && phases == QList<Phase>{Phase::Commit, Phase::Done},
               "recovery-only did not finish from its journal with no staged package source");
        const auto after = inspectForTest(d.programs.absolutePath());
        expect(after.state == InstalledState::Installed && after.version == (committed ? v2 : v1)
               && readTiny(d.app.filePath(mainExe)) == (committed ? second : first)
               && readTiny(d.app.filePath(receipt)) == (committed ? b : a)
               && !QFileInfo::exists(d.owned.filePath(transaction))
               && readTiny(identity) == identitySentinel && readTiny(world) == worldSentinel
               && readTiny(ownerNote) == first, "recovery selected the wrong version or changed unrelated bytes");
        expect(recoverPendingForTest(d.programs.absolutePath()) == ResultCode::AlreadyCurrent
               && readTiny(d.app.filePath(mainExe)) == (committed ? second : first)
               && !QFileInfo::exists(d.owned.filePath(transaction)), "recovery-only was not idempotent after settlement");
    }
}

void checkConflicts(const QDir& output)
{
    const auto raw = manifest(QStringLiteral("1.0.0"), {row(mainExe, first)});
    {
        Synthetic d(output);
        const auto src = d.source(QStringLiteral("src"));
        expect(d.prepare(src, raw, first), "cannot create cancellation input");
        const Hooks cancelled{{}, [] { return true; }};
        expect(d.run(Operation::Install, src, raw, cancelled) == ResultCode::Cancelled
               && !QFileInfo::exists(d.owned.absolutePath()), "preflight cancellation touched an install root");
    }
    {
        Synthetic d(output);
        const auto src = d.source(QStringLiteral("src"));
        expect(d.prepare(src, raw, first)
               && d.programs.mkpath(QStringLiteral("Deep Freeze Launcher"))
               && writeNew(d.owned.filePath(QStringLiteral("nonowner")), second), "cannot create non-owner input");
        expect(d.run(Operation::Install, src, raw) == ResultCode::Conflict
               && readTiny(d.owned.filePath(QStringLiteral("nonowner"))) == second
               && !QFileInfo::exists(d.owned.filePath(mark)), "an unrelated existing folder was adopted");
    }
    {
        Synthetic d(output);
        const auto src = d.source(QStringLiteral("src"));
        expect(d.prepare(src, raw, first) && d.run(Operation::Install, src, raw) == ResultCode::Success
               && writeNew(d.app.filePath(QStringLiteral("unexpected.txt")), second),
               "cannot create post-install unowned-file input");
        expect(runForTest(Operation::Uninstall, d.programs.absolutePath(), {}, {}) == ResultCode::Conflict
               && readTiny(d.app.filePath(QStringLiteral("unexpected.txt"))) == second
               && readTiny(d.app.filePath(mainExe)) == first, "uninstall tried to remove a modified owned payload");
    }
    {
        Synthetic d(output);
        const auto src = d.source(QStringLiteral("src"));
        expect(d.prepare(src, raw, first) && d.run(Operation::Install, src, raw) == ResultCode::Success
               && d.data.mkpath(QStringLiteral("accounts.dpapi")), "cannot create nonregular identity fixture");
        expect(runForTest(Operation::Uninstall, d.programs.absolutePath(), {}, {}) == ResultCode::Conflict
               && QFileInfo(d.data.filePath(QStringLiteral("accounts.dpapi"))).isDir()
               && readTiny(d.app.filePath(mainExe)) == first, "uninstall did not fail closed on a nonregular identity path");
    }
    {
        Synthetic d(output);
        const auto src = d.source(QStringLiteral("src"));
        const auto other = d.root.filePath(QStringLiteral("synthetic-other-file"));
        const auto vault = d.data.filePath(QStringLiteral("accounts.dpapi"));
        expect(d.prepare(src, raw, first) && d.run(Operation::Install, src, raw) == ResultCode::Success
               && d.data.exists() && writeNew(other, second),
               "cannot create isolated multiply-linked identity fixture");
        const auto link = QDir::toNativeSeparators(vault);
        const auto original = QDir::toNativeSeparators(other);
        expect(CreateHardLinkW(reinterpret_cast<LPCWSTR>(link.utf16()),
                               reinterpret_cast<LPCWSTR>(original.utf16()), nullptr),
               "cannot make isolated native hard-link");
        expect(runForTest(Operation::Uninstall, d.programs.absolutePath(), {}, {}) == ResultCode::Conflict
               && readTiny(vault) == second && readTiny(other) == second
               && readTiny(d.app.filePath(mainExe)) == first,
               "uninstall accepted multiply linked identity storage");
    }
    {
        Synthetic d(output);
        const auto src = d.source(QStringLiteral("src"));
        expect(d.prepare(src, raw, first) && d.run(Operation::Install, src, raw) == ResultCode::Success,
               "cannot create busy-lock input");
        const auto name = QDir::toNativeSeparators(d.owned.filePath(QStringLiteral(".deep-freeze-setup.lock")));
        const auto handle = CreateFileW(reinterpret_cast<LPCWSTR>(name.utf16()), GENERIC_READ, 0,
                                        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        expect(handle != INVALID_HANDLE_VALUE, "cannot acquire the isolated Busy sentinel");
        const auto got = runForTest(Operation::Uninstall, d.programs.absolutePath(), {}, {});
        CloseHandle(handle);
        expect(got == ResultCode::Busy && readTiny(d.app.filePath(mainExe)) == first,
               "shared installation lock did not protect an active fixture");
    }
}

class ScopedJunction {
public:
    explicit ScopedJunction(const QString& dir)
        : path(QDir::toNativeSeparators(dir))
    {
    }

    bool create(const QString& target)
    {
        if (!CreateDirectoryW(reinterpret_cast<LPCWSTR>(path.utf16()), nullptr))
            return false;
        madePlainDirectory = true;
        const auto visible = QDir::toNativeSeparators(target);
        const auto substitute = QStringLiteral("\\??\\") + visible;
        struct MountPoint {
            DWORD tag;
            WORD length;
            WORD reserved;
            WORD subOffset;
            WORD subLength;
            WORD visibleOffset;
            WORD visibleLength;
            WCHAR names[2048];
        } field{};
        const auto units = static_cast<size_t>(substitute.size() + visible.size() + 2);
        if (units > std::size(field.names))
            return false;
        field.tag = IO_REPARSE_TAG_MOUNT_POINT;
        field.length = static_cast<WORD>(8 + units * sizeof(WCHAR));
        field.subLength = static_cast<WORD>(substitute.size() * sizeof(WCHAR));
        field.visibleOffset = static_cast<WORD>((substitute.size() + 1) * sizeof(WCHAR));
        field.visibleLength = static_cast<WORD>(visible.size() * sizeof(WCHAR));
        substitute.toWCharArray(field.names);
        visible.toWCharArray(field.names + substitute.size() + 1);
        const auto handle = CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()), GENERIC_WRITE, 0, nullptr,
                                        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
            return false;
        DWORD written = 0;
        const auto ok = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, &field, 8 + field.length,
                                        nullptr, 0, &written, nullptr);
        CloseHandle(handle);
        return ok != FALSE;
    }

    ~ScopedJunction()
    {
        if (madePlainDirectory)
            RemoveDirectoryW(reinterpret_cast<LPCWSTR>(path.utf16()));
    }

private:
    QString path;
    bool madePlainDirectory = false;
};

void checkLayoutNegatives(const QDir& output)
{
    using namespace DeepFreezeInstalledLayout;
    {
        Synthetic d(output);
        expect(QDir().mkpath(d.app.absolutePath()) && QDir().mkdir(d.data.absolutePath())
               && writeNew(d.owned.filePath(mark), QByteArrayLiteral("other product marker")),
               "could not prepare a synthetic incorrect owner marker");
        const auto got = resolveForTest(d.app.absolutePath(), d.root.absolutePath());
        expect(got.state == State::Unsafe && got.dataDirectory.isEmpty() && !takeRunLease(got),
               "incorrect owner marker authorized native installed layout");
    }
    {
        Synthetic d(output);
        expect(QDir().mkpath(d.app.absolutePath())
               && writeNew(d.owned.filePath(mark), QByteArrayLiteral("deep-freeze-install-v1\n")),
               "could not prepare a synthetic valid owner marker");
        const QDir outside(d.root.filePath(QStringLiteral("inert-sibling")));
        expect(QDir().mkdir(outside.absolutePath()) && writeNew(outside.filePath(QStringLiteral("preserved")), first),
               "could not prepare the test junction's own safe target");
        ScopedJunction alias(d.data.absolutePath());
        expect(alias.create(outside.absolutePath()), "could not construct a synthetic junction inside the fixture");
        const auto got = resolveForTest(d.app.absolutePath(), d.root.absolutePath());
        expect(got.state == State::Unsafe && got.dataDirectory.isEmpty() && !takeRunLease(got)
               && readTiny(outside.filePath(QStringLiteral("preserved"))) == first,
               "native installed layout followed a linked UserData route");
    }
}

void checkPayload(const QDir& output)
{
    const auto normal = manifest(QStringLiteral("1.0.0"), {row(mainExe, first)});
    auto duplicateKey = normal;
    duplicateKey.replace("\"format\":1", "\"format\":1,\"format\":1");
    expect(duplicateKey != normal, "cannot synthesize duplicate-key fixture");
    auto huge = row(QStringLiteral("Qt6Core.dll"), second);
    huge[QStringLiteral("size")] = 2147483647;
    for (const auto& invalid : {
             duplicateKey,
             manifest(QStringLiteral("1.0.0"), {row(mainExe, first), row(QStringLiteral("DeepFreeze.exe"), second)}),
             manifest(QStringLiteral("1.0.0"), {row(mainExe, first), row(QStringLiteral("UserData/unrelated"), second)}),
             manifest(QStringLiteral("1.0.0"), {row(mainExe, first), row(QStringLiteral("platforms/../fixture"), second)}),
             manifest(QStringLiteral("1.0.0"), {row(mainExe, first), row(QStringLiteral("platforms/test.dll:stream"), second)}),
             manifest(QStringLiteral("1.0.0"), {row(mainExe, first), huge}),
         }) {
        Synthetic d(output);
        const auto src = d.source(QStringLiteral("src"));
        expect(d.prepare(src, invalid, first), "cannot create inert rejected-manifest fixture");
        expect(d.run(Operation::Install, src, invalid) == ResultCode::InvalidPayload
               && !QFileInfo::exists(d.owned.absolutePath()), "bad manifest touched the synthetic install root");
    }
    {
        Synthetic d(output);
        const auto src = d.source(QStringLiteral("src"));
        expect(d.prepare(src, normal, QByteArray(first.size(), 'x')), "cannot create same-size altered-byte fixture");
        expect(d.run(Operation::Install, src, normal) == ResultCode::InvalidPayload
               && !QFileInfo::exists(d.app.absolutePath()) && !QFileInfo::exists(d.owned.filePath(transaction)),
               "changed payload exposed a partial app");
    }
    {
        Synthetic d(output);
        const auto src = d.source(QStringLiteral("src"));
        expect(d.prepare(src, normal, first) && writeNew(src.filePath(QStringLiteral("extra.txt")), second),
               "cannot create out-of-manifest contents fixture");
        expect(d.run(Operation::Install, src, normal) == ResultCode::InvalidPayload
               && !QFileInfo::exists(d.owned.absolutePath()), "unlisted payload was allowed into installer processing");
    }
}

bool safeNamedPrivateRun(const QString& path)
{
    const QDir run(path);
    const QFileInfo f(run.absolutePath());
    const QFileInfo parent(f.absolutePath());
    const QFileInfo grandparent(parent.absolutePath());
    static const QRegularExpression name(QStringLiteral(R"(\Asetup-run-[a-f0-9]{32}\z)"));
    return run.isAbsolute() && f.isDir() && !f.isJunction() && !f.isSymLink()
        && !parent.isJunction() && !parent.isSymLink()
        && !grandparent.isJunction() && !grandparent.isSymLink()
        && run.canonicalPath().compare(run.absolutePath(), Qt::CaseInsensitive) == 0
        && name.match(f.fileName()).hasMatch() && parent.fileName() == QStringLiteral("qa")
        && grandparent.fileName() == QStringLiteral("build-private")
        && run.entryList(QDir::NoDotAndDotDot | QDir::AllEntries | QDir::Hidden | QDir::System).isEmpty();
}
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try {
        const auto args = app.arguments();
        expect(args.size() == 2 && safeNamedPrivateRun(args.at(1)), "must use a new exact isolated setup-run directory");
        const QDir output(args.at(1));
        checkLifecycle(output);
        checkRecoveryOnly(output);
        checkConflicts(output);
        checkLayoutNegatives(output);
        checkPayload(output);
        expect(writeNew(output.filePath(QStringLiteral("installer-core.ok")),
            QByteArrayLiteral("deep-freeze-installer-synthetic-v1; clean; layout; lease; upgrade; rollback; recover-only; uninstall; conflicts; bounds\n")),
            "cannot seal the synthetic installer result");
        qInfo("PASS isolated native installer engine lifecycle (synthetic files only)");
        return 0;
    } catch (const std::exception& err) {
        qCritical("Installer QA failed: %s", err.what());
        return 1;
    }
}

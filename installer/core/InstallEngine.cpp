// SPDX-License-Identifier: GPL-3.0-only
#include "InstallEngine.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QVersionNumber>

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#endif

namespace DeepFreezeInstaller {
#ifdef Q_OS_WIN
namespace {

constexpr qint64 ManifestLimit = 128 * 1024;
constexpr qint64 FileLimit = 256LL * 1024 * 1024;
constexpr qint64 TotalLimit = 1024LL * 1024 * 1024;
constexpr int FileCount = 512;
const auto appLeaf = QStringLiteral("app");
const auto ownerLeaf = QStringLiteral(".deep-freeze-install-v1");
const auto lockLeaf = QStringLiteral(".deep-freeze-setup.lock");
const auto txnLeaf = QStringLiteral(".deep-freeze-transaction");
const auto receiptLeaf = QStringLiteral(".deep-freeze-app-manifest.json");
const auto ownerBytes = QByteArrayLiteral("deep-freeze-install-v1\n");

struct Close { void operator()(void* h) const { CloseHandle(h); } };
using Handle = std::unique_ptr<void, Close>;
using Pins = std::vector<Handle>;

struct Artifact { QString path; qint64 size; QByteArray sha; };
struct Manifest {
    QString version;
    QList<Artifact> files;
    QSet<QString> directories;
    QByteArray bytes;
    QByteArray sha;
    qint64 total = 0;
};

auto wide(const QString& path) { return reinterpret_cast<LPCWSTR>(path.utf16()); }
auto native(const QString& path) { return QStringLiteral("\\\\?\\") + QDir::toNativeSeparators(path); }
auto child(const QString& parent, const QString& leaf) { return parent + u'/' + leaf; }
auto own(HANDLE h) { return Handle(h == INVALID_HANDLE_VALUE ? nullptr : h); }

enum class Exists { No, Yes, Error };
Exists exists(const QString& path, DWORD* out = nullptr)
{
    const auto attributes = GetFileAttributesW(wide(native(path)));
    if (attributes != INVALID_FILE_ATTRIBUTES) {
        if (out)
            *out = attributes;
        return Exists::Yes;
    }
    const auto error = GetLastError();
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? Exists::No : Exists::Error;
}

QString absoluteLocal(const QString& path)
{
    const auto result = QDir::fromNativeSeparators(path);
    if (result.size() < 4 || result.size() > 175 || result.at(1) != u':' || result.at(2) != u'/'
        || !((result.at(0) >= u'A' && result.at(0) <= u'Z') || (result.at(0) >= u'a' && result.at(0) <= u'z')))
        return {};
    for (const auto& segment : result.mid(3).split(u'/')) {
        if (segment.isEmpty() || segment.endsWith(u'.') || segment.endsWith(u' '))
            return {};
        for (auto c : segment)
            if (c.unicode() < 32 || QStringLiteral(":*?<>|\"").contains(c))
                return {};
    }
    return GetDriveTypeW(wide(QDir::toNativeSeparators(result.left(3)))) == DRIVE_FIXED ? result : QString();
}

bool pinDir(const QString& path, Pins& pins)
{
    auto h = own(CreateFileW(wide(native(path)), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                            OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    BY_HANDLE_FILE_INFORMATION info{};
    if (!h || !GetFileInformationByHandle(h.get(), &info) || !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
        return false;
    pins.push_back(std::move(h));
    return true;
}

bool pinAbsolute(const QString& path, Pins& pins)
{
    auto cur = path.left(3);
    if (!pinDir(cur, pins))
        return false;
    for (const auto& part : path.mid(3).split(u'/')) {
        cur = cur.endsWith(u'/') ? cur + part : child(cur, part);
        if (!pinDir(cur, pins))
            return false;
    }
    const auto canonical = QFileInfo(path).canonicalFilePath();
    return !canonical.isEmpty() && canonical.compare(path, Qt::CaseInsensitive) == 0;
}

Handle fileRead(const QString& path, qint64 limit, qint64& n)
{
    auto h = own(CreateFileW(wide(native(path)), GENERIC_READ, FILE_SHARE_READ, nullptr,
                            OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    BY_HANDLE_FILE_INFORMATION i{};
    LARGE_INTEGER size{};
    if (!h || GetFileType(h.get()) != FILE_TYPE_DISK || !GetFileInformationByHandle(h.get(), &i)
        || (i.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) || i.nNumberOfLinks != 1
        || !GetFileSizeEx(h.get(), &size) || size.QuadPart < 0 || size.QuadPart > limit)
        return {};
    n = size.QuadPart;
    return h;
}

bool read(HANDLE h, char* buffer, DWORD n)
{
    DWORD got{};
    return ReadFile(h, buffer, n, &got, nullptr) && got == n;
}

QByteArray readBoundedFile(const QString& path, qint64 limit)
{
    qint64 n = 0;
    auto h = fileRead(path, limit, n);
    if (!h || !n)
        return {};
    QByteArray answer(n, Qt::Uninitialized);
    return read(h.get(), answer.data(), static_cast<DWORD>(n)) ? answer : QByteArray();
}

Handle create(const QString& path)
{
    return own(CreateFileW(wide(native(path)), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_WRITE_THROUGH, nullptr));
}

bool write(HANDLE h, const char* data, DWORD n)
{
    DWORD wrote{};
    return WriteFile(h, data, n, &wrote, nullptr) && wrote == n;
}

bool durableNew(const QString& path, const QByteArray& bytes)
{
    auto h = create(path);
    return h && write(h.get(), bytes.constData(), static_cast<DWORD>(bytes.size())) && FlushFileBuffers(h.get());
}

bool mk(const QString& path) { return CreateDirectoryW(wide(native(path)), nullptr) != 0; }
bool del(const QString& path) { return DeleteFileW(wide(native(path))) != 0; }
bool rm(const QString& path) { return RemoveDirectoryW(wide(native(path))) != 0; }
bool move(const QString& from, const QString& to)
{
    // One same-volume rename; no replacement, copy fallback or reboot queue.
    return MoveFileExW(wide(native(from)), wide(native(to)), MOVEFILE_WRITE_THROUGH) != 0;
}

bool isSha(const QByteArray& sha)
{
    return sha.size() == 64 && std::all_of(sha.begin(), sha.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

QByteArray digest(const QByteArray& bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
}

bool uniqueKeys(const QByteArray& bytes)
{
    if (bytes.contains('\\'))
        return false; // all admitted manifests and journals use literal ASCII
    QList<QSet<QByteArray>> scopes;
    for (qsizetype i = 0; i < bytes.size(); ++i) {
        switch (bytes.at(i)) {
            case '{':
            case '[':
                if (scopes.size() >= 4)
                    return false;
                scopes.append(QSet<QByteArray>());
                break;
            case '}':
            case ']':
                if (scopes.isEmpty())
                    return false;
                scopes.removeLast();
                break;
            case '"': {
                const auto end = bytes.indexOf('"', i + 1);
                if (end < 0 || scopes.isEmpty())
                    return false;
                auto next = end + 1;
                while (next < bytes.size() && (bytes.at(next) == ' ' || bytes.at(next) == '\t' || bytes.at(next) == '\r' || bytes.at(next) == '\n'))
                    ++next;
                if (next < bytes.size() && bytes.at(next) == ':') {
                    const auto key = bytes.mid(i + 1, end - i - 1);
                    if (scopes.last().contains(key))
                        return false;
                    scopes.last().insert(key);
                }
                i = end;
                break;
            }
        }
    }
    return scopes.isEmpty();
}

QJsonObject object(const QByteArray& bytes)
{
    const auto doc = QJsonDocument::fromJson(bytes);
    return doc.isObject() && uniqueKeys(bytes) ? doc.object() : QJsonObject();
}

bool admissible(const QString& path)
{
    static const QRegularExpression safe(QStringLiteral(R"(\A[A-Za-z0-9][A-Za-z0-9_.-]*(?:/[A-Za-z0-9][A-Za-z0-9_.-]*){0,3}\z)"));
    static const QRegularExpression reserved(QStringLiteral(R"(\A(?:con|prn|aux|nul|com[0-9]|lpt[0-9])(?:\.|\z))"),
                                             QRegularExpression::CaseInsensitiveOption);
    if (path.size() > 110 || !safe.match(path).hasMatch())
        return false;
    for (const auto& part : path.split(u'/'))
        if (part.endsWith(u'.') || reserved.match(part).hasMatch())
            return false;
    const auto parent = path.section(u'/', 0, 0);
    const auto leaf = path.section(u'/', -1);
    const auto ext = leaf.section(u'.', -1).toLower();
    if (path == QStringLiteral("jars/JavaCheck.jar") || path == QStringLiteral("jars/NewLaunch.jar")
        || path == QStringLiteral("jars/NewLaunchLegacy.jar"))
        return true;
    if (parent == QStringLiteral("LICENSES"))
        return ext != QStringLiteral("dll") && ext != QStringLiteral("exe") && ext != QStringLiteral("jar");
    if (!path.contains(u'/')) {
        static const QSet<QString> rootFiles{ QStringLiteral("deepfreeze.exe"), QStringLiteral("deepfreeze_filelink.exe"),
            QStringLiteral("LICENSE"), QStringLiteral("COPYING.md"), QStringLiteral("NOTICES.md"),
            QStringLiteral("NOTICE-FILES.sha256"), QStringLiteral("qt.conf"), QStringLiteral("qtlogging.ini") };
        return rootFiles.contains(path) || (path.startsWith(QStringLiteral("Qt6")) && ext == QStringLiteral("dll"));
    }
    static const QSet<QString> pluginDirs{ QStringLiteral("platforms"), QStringLiteral("styles"), QStringLiteral("tls"),
        QStringLiteral("imageformats"), QStringLiteral("iconengines"), QStringLiteral("plugins"),
        QStringLiteral("networkinformation") };
    return pluginDirs.contains(parent) && ext == QStringLiteral("dll");
}

bool parseManifest(const QByteArray& bytes, const QByteArray& expected, Manifest& manifest)
{
    static const QRegularExpression version(QStringLiteral(R"(\A(0|[1-9][0-9]{0,5})(?:\.(0|[1-9][0-9]{0,5})){2,3}\z)"));
    if (bytes.isEmpty() || bytes.size() > ManifestLimit || (!expected.isEmpty() && (!isSha(expected) || digest(bytes) != expected)))
        return false;
    const auto root = object(bytes);
    const auto v = root.value(QStringLiteral("version")).toString();
    const auto files = root.value(QStringLiteral("files"));
    if (root.size() != 3 || root.value(QStringLiteral("format")).toInteger(-1) != 1 || !version.match(v).hasMatch() || !files.isArray())
        return false;
    const auto rows = files.toArray();
    if (rows.isEmpty() || rows.size() > FileCount)
        return false;
    QSet<QString> paths;
    QMap<QString, QString> dirs;
    bool main = false;
    for (const auto& row : rows) {
        const auto obj = row.toObject();
        const auto path = obj.value(QStringLiteral("path")).toString();
        const auto lower = path.toLower();
        const auto size = obj.value(QStringLiteral("size")).toInteger(-1);
        const auto hash = obj.value(QStringLiteral("sha256")).toString().toLatin1();
        if (obj.size() != 3 || !admissible(path) || paths.contains(lower) || size < 0 || size > FileLimit
            || !isSha(hash) || size > TotalLimit - manifest.total)
            return false;
        paths.insert(lower);
        main |= path == QStringLiteral("deepfreeze.exe") && size > 0;
        auto at = path.lastIndexOf(u'/');
        while (at >= 0) {
            const auto leaf = path.left(at);
            const auto folded = leaf.toLower();
            if (dirs.contains(folded) && dirs.value(folded) != leaf)
                return false;
            dirs.insert(folded, leaf);
            at = leaf.lastIndexOf(u'/');
        }
        manifest.total += size;
        manifest.files.append({ path, size, hash });
    }
    for (auto it = dirs.cbegin(); it != dirs.cend(); ++it) {
        if (paths.contains(it.key()))
            return false;
        manifest.directories.insert(it.value());
    }
    manifest.bytes = bytes;
    manifest.sha = digest(bytes);
    manifest.version = v;
    return main;
}

bool stream(const QString& path, const Artifact& item, const QString& copyTo, const Hooks* hooks, quint64& progress, quint64 total)
{
    qint64 n = 0;
    auto input = fileRead(path, FileLimit, n);
    if (!input || n != item.size)
        return false;
    auto output = copyTo.isEmpty() ? Handle() : create(copyTo);
    if (!copyTo.isEmpty() && !output)
        return false;
    QByteArray buffer(128 * 1024, Qt::Uninitialized);
    QCryptographicHash sha(QCryptographicHash::Sha256);
    for (qint64 left = n; left > 0;) {
        if (hooks && hooks->cancelled && hooks->cancelled())
            return false;
        const auto count = static_cast<DWORD>(qMin(left, qint64(buffer.size())));
        if (!read(input.get(), buffer.data(), count) || (output && !write(output.get(), buffer.constData(), count)))
            return false;
        sha.addData(QByteArrayView(buffer.constData(), count));
        left -= count;
        progress += count;
        if (hooks && hooks->progress)
            hooks->progress(Phase::Stage, progress, total, true);
    }
    return sha.result().toHex() == item.sha && (!output || FlushFileBuffers(output.get()));
}

bool shape(const QString& root, const Manifest& manifest, const QString& manifestLeaf, Pins& pins)
{
    if (!pinDir(root, pins))
        return false;
    auto pending = QList<QString>{ QString() };
    QSet<QString> seenFiles;
    QSet<QString> seenDirs;
    QSet<QString> fileNames{ manifestLeaf };
    for (const auto& file : manifest.files)
        fileNames.insert(file.path);
    while (!pending.isEmpty()) {
        const auto dir = pending.takeLast();
        const auto here = dir.isEmpty() ? root : child(root, dir);
        if (!dir.isEmpty() && !pinDir(here, pins))
            return false;
        const auto entries = QDir(here).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        for (const auto& leaf : entries) {
            const auto part = dir.isEmpty() ? leaf : child(dir, leaf);
            DWORD attributes = 0;
            if (exists(child(root, part), &attributes) != Exists::Yes || (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
                return false;
            if (attributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (!manifest.directories.contains(part) || seenDirs.contains(part))
                    return false;
                seenDirs.insert(part);
                pending.append(part);
            } else {
                if (!fileNames.contains(part) || seenFiles.contains(part))
                    return false;
                seenFiles.insert(part);
            }
        }
    }
    return seenFiles == fileNames && seenDirs == manifest.directories;
}

bool verifiedTree(const QString& tree, const QByteArray& expected, Manifest& manifest, Pins* retained = nullptr)
{
    Pins pins;
    if (!pinDir(tree, pins) || !parseManifest(readBoundedFile(child(tree, receiptLeaf), ManifestLimit), expected, manifest)
        || !shape(tree, manifest, receiptLeaf, pins))
        return false;
    quint64 ignored = 0;
    for (const auto& file : manifest.files)
        if (!stream(child(tree, file.path), file, {}, nullptr, ignored, 0))
            return false;
    if (retained)
        *retained = std::move(pins);
    return true;
}

QList<QString> orderedDirectories(const Manifest& manifest)
{
    auto dirs = manifest.directories.values();
    std::sort(dirs.begin(), dirs.end(), [](const QString& a, const QString& b) { return a.size() < b.size(); });
    return dirs;
}

bool safeRemoveEmpty(const QString& tree, const QString& relative)
{
    Pins parents;
    if (!pinDir(tree, parents))
        return false;
    auto here = tree;
    const auto parts = relative.split(u'/');
    for (qsizetype i = 0; i + 1 < parts.size(); ++i) {
        here = child(here, parts[i]);
        if (!pinDir(here, parents))
            return false;
    }
    const auto leaf = child(here, parts.constLast());
    DWORD attrs{};
    return exists(leaf, &attrs) == Exists::Yes && (attrs & FILE_ATTRIBUTE_DIRECTORY)
        && !(attrs & FILE_ATTRIBUTE_REPARSE_POINT) && rm(leaf);
}

bool removeKnownTree(const QString& tree, const QByteArray& hash)
{
    Manifest manifest;
    Pins held;
    if (!isSha(hash) || !verifiedTree(tree, hash, manifest, &held))
        return false;
    for (const auto& file : manifest.files)
        if (!del(child(tree, file.path)))
            return false;
    if (!del(child(tree, receiptLeaf)))
        return false;
    held.clear();
    const auto dirs = orderedDirectories(manifest);
    for (auto it = dirs.crbegin(); it != dirs.crend(); ++it)
        if (!safeRemoveEmpty(tree, *it))
            return false;
    return rm(tree);
}

// Used only for a stage freshly made and held by this invocation, before
// publication. No recursive deletion, and no removal of non-manifest names.
void discardOwnStage(const QString& tree, const Manifest& manifest)
{
    if (exists(tree) != Exists::Yes)
        return;
    Pins held;
    if (!pinDir(tree, held))
        return;
    for (const auto& dir : orderedDirectories(manifest))
        if (exists(child(tree, dir)) == Exists::Yes && !pinDir(child(tree, dir), held))
            return;
    for (const auto& file : manifest.files)
        if (exists(child(tree, file.path)) == Exists::Yes)
            del(child(tree, file.path));
    if (exists(child(tree, receiptLeaf)) == Exists::Yes)
        del(child(tree, receiptLeaf));
    held.clear();
    const auto dirs = orderedDirectories(manifest);
    for (auto it = dirs.crbegin(); it != dirs.crend(); ++it)
        if (exists(child(tree, *it)) == Exists::Yes)
            safeRemoveEmpty(tree, *it);
    rm(tree);
}

bool stagePayload(const QString& src, const QString& dst, const Manifest& manifest, const Hooks& hooks)
{
    Pins pins;
    if (!mk(dst) || !pinDir(dst, pins))
        return false;
    for (const auto& dir : orderedDirectories(manifest))
        if (!mk(child(dst, dir)) || !pinDir(child(dst, dir), pins))
            return false;
    quint64 progress = 0;
    for (const auto& file : manifest.files)
        if (!stream(child(src, file.path), file, child(dst, file.path), &hooks, progress, manifest.total))
            return false;
    return durableNew(child(dst, receiptLeaf), manifest.bytes);
}

QString knownPrograms()
{
    PWSTR path = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DONT_VERIFY, nullptr, &path)) || !path)
        return {};
    const auto local = absoluteLocal(QString::fromWCharArray(path));
    CoTaskMemFree(path);
    return local.isEmpty() ? QString() : child(local, QStringLiteral("Programs"));
}

QString installRoot(const QString& programs)
{
    const auto clean = absoluteLocal(programs);
    return clean.isEmpty() ? QString() : child(clean, QStringLiteral("Deep Freeze Launcher"));
}

bool ownRoot(const QString& programs, const QString& root, Pins& pins, bool createMissing)
{
    const auto state = exists(programs);
    if (state == Exists::No && createMissing) {
        const auto parent = programs.left(programs.lastIndexOf(u'/'));
        if (!pinAbsolute(parent, pins) || !mk(programs) || !pinDir(programs, pins))
            return false;
    } else if (state != Exists::Yes || !pinAbsolute(programs, pins)) {
        return false;
    }
    const auto present = exists(root);
    if (present == Exists::No) {
        if (!createMissing || !mk(root) || !pinDir(root, pins))
            return false;
        return durableNew(child(root, ownerLeaf), ownerBytes);
    }
    return present == Exists::Yes && pinDir(root, pins) && readBoundedFile(child(root, ownerLeaf), 64) == ownerBytes;
}

Handle lock(const QString& root, bool createMissing = true)
{
    auto h = own(CreateFileW(wide(native(child(root, lockLeaf))), GENERIC_READ, 0, nullptr,
                            createMissing ? OPEN_ALWAYS : OPEN_EXISTING,
                            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    BY_HANDLE_FILE_INFORMATION info{};
    if (!h || GetFileType(h.get()) != FILE_TYPE_DISK || !GetFileInformationByHandle(h.get(), &info) || info.nNumberOfLinks != 1
        || (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
        return {};
    return h;
}

struct Journal {
    QByteArray before;
    QByteArray after;
    bool eraseIdentity = false;
};

const auto journalLeaf = QStringLiteral("intent.json");
const auto doneLeaf = QStringLiteral("committed");
const auto stagedLeaf = QStringLiteral("staged");
const auto previousLeaf = QStringLiteral("previous");
const auto vaultLeaf = QStringLiteral("accounts.dpapi");

QByteArray journalBytes(const Journal& j)
{
    return QJsonDocument(QJsonObject{ { QStringLiteral("before"), QString::fromLatin1(j.before) },
        { QStringLiteral("after"), QString::fromLatin1(j.after) }, { QStringLiteral("eraseIdentity"), j.eraseIdentity } })
        .toJson(QJsonDocument::Compact);
}

bool readJournal(const QString& txn, Journal& j)
{
    const auto doc = object(readBoundedFile(child(txn, journalLeaf), 1024));
    const auto a = doc.value(QStringLiteral("after"));
    const auto b = doc.value(QStringLiteral("before"));
    const auto e = doc.value(QStringLiteral("eraseIdentity"));
    if (doc.size() != 3 || !a.isString() || !b.isString() || !e.isBool())
        return false;
    j = { b.toString().toLatin1(), a.toString().toLatin1(), e.toBool() };
    return (!j.before.isEmpty() || !j.after.isEmpty()) && (j.before.isEmpty() || isSha(j.before))
        && (j.after.isEmpty() || isSha(j.after)) && (j.after != j.before)
        && (!j.eraseIdentity || j.after.isEmpty());
}

QString dataRoot(const QString& root) { return child(root, QStringLiteral("UserData")); }

// Metadata/lock check only. No account bytes are ever decoded or read.
bool identityFile(const QString& path)
{
    auto h = own(CreateFileW(wide(native(path)), FILE_READ_ATTRIBUTES | DELETE, 0, nullptr,
                            OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    BY_HANDLE_FILE_INFORMATION info{};
    return h && GetFileType(h.get()) == FILE_TYPE_DISK && GetFileInformationByHandle(h.get(), &info)
        && info.nNumberOfLinks == 1 && !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
}

bool eligibleIdentity(const QString& root, Pins& pins, bool& hasIdentity)
{
    hasIdentity = false;
    const auto dir = dataRoot(root);
    const auto found = exists(dir);
    if (found == Exists::No)
        return true;
    if (found != Exists::Yes || !pinDir(dir, pins))
        return false;
    const auto path = child(dir, vaultLeaf);
    const auto state = exists(path);
    if (state == Exists::No)
        return true;
    hasIdentity = state == Exists::Yes && identityFile(path);
    return hasIdentity;
}

bool recovery(const QString& root, const QString& txn)
{
    Pins pins;
    if (!pinDir(txn, pins))
        return false;
    static const QSet<QString> names{ journalLeaf, doneLeaf, stagedLeaf, previousLeaf, vaultLeaf };
    for (const auto& leaf : QDir(txn).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot))
        if (!names.contains(leaf))
            return false;
    Journal j;
    if (!readJournal(txn, j))
        return false;
    const auto done = child(txn, doneLeaf);
    const auto committed = exists(done);
    if (committed == Exists::Error || (committed == Exists::Yes && readBoundedFile(done, 64) != QByteArrayLiteral("committed\n")))
        return false;
    const auto app = child(root, appLeaf);
    const auto prev = child(txn, previousLeaf);
    const auto staged = child(txn, stagedLeaf);
    const auto account = child(txn, vaultLeaf);
    const auto hasPrevious = exists(prev);
    const auto hasStaged = exists(staged);
    const auto hasAccount = exists(account);
    const auto hasApp = exists(app);
    if (hasPrevious == Exists::Error || hasStaged == Exists::Error || hasAccount == Exists::Error || hasApp == Exists::Error
        || (hasPrevious == Exists::Yes && j.before.isEmpty()) || (hasStaged == Exists::Yes && j.after.isEmpty())
        || (hasAccount == Exists::Yes && (!j.eraseIdentity || !identityFile(account))))
        return false;
    if (committed == Exists::Yes) {
        Manifest m;
        if ((j.after.isEmpty() && hasApp != Exists::No) || (!j.after.isEmpty() && !verifiedTree(app, j.after, m))
            || hasStaged == Exists::Yes)
            return false;
        if (hasAccount == Exists::Yes && !del(account))
            return false;
        if (hasPrevious == Exists::Yes && !removeKnownTree(prev, j.before))
            return false;
    } else {
        // Recovery never adopts a partially committed install. Move the
        // new tree out first, then restore the verified previous tree.
        if (hasApp == Exists::Yes) {
            Manifest current;
            if (!verifiedTree(app, {}, current))
                return false;
            if (current.sha == j.after) {
                if (hasStaged != Exists::No || !move(app, staged))
                    return false;
            } else if (current.sha != j.before || hasPrevious == Exists::Yes) {
                return false;
            }
        }
        if (hasPrevious == Exists::Yes) {
            Manifest m;
            if (exists(app) != Exists::No || !verifiedTree(prev, j.before, m) || !move(prev, app))
                return false;
        }
        if ((!j.before.isEmpty() && exists(app) != Exists::Yes) || (j.before.isEmpty() && exists(app) != Exists::No))
            return false;
        if (hasAccount == Exists::Yes) {
            const auto target = child(dataRoot(root), vaultLeaf);
            if (!pinDir(dataRoot(root), pins) || exists(target) != Exists::No || !move(account, target))
                return false;
        }
        if (exists(staged) == Exists::Yes && !removeKnownTree(staged, j.after))
            return false;
    }
    if (!del(child(txn, journalLeaf)) || (committed == Exists::Yes && !del(done)))
        return false;
    pins.clear();
    return rm(txn);
}

bool cancelled(const Hooks& hooks) { return hooks.cancelled && hooks.cancelled(); }
void update(const Hooks& hooks, Phase phase, bool cancelAllowed)
{
    if (hooks.progress)
        hooks.progress(phase, 0, 0, cancelAllowed);
}

Inspection inspectAt(const QString& programs)
{
    const auto root = installRoot(programs);
    Inspection result{ InstalledState::Conflict, {}, root };
    if (root.isEmpty())
        return result;
    if (exists(root) == Exists::No) {
        result.state = InstalledState::Absent;
        return result;
    }
    Pins pins;
    if (!ownRoot(programs, root, pins, false))
        return result;
    if (exists(child(root, txnLeaf)) != Exists::No) {
        result.state = InstalledState::RecoveryRequired;
        return result;
    }
    const auto app = child(root, appLeaf);
    if (exists(app) == Exists::No) {
        result.state = InstalledState::Absent;
        return result;
    }
    Manifest current;
    if (pinDir(app, pins) && parseManifest(readBoundedFile(child(app, receiptLeaf), ManifestLimit), {}, current)) {
        result.state = InstalledState::Installed;
        result.version = current.version;
    }
    return result;
}

ResultCode recoverAt(const QString& programs, const Hooks& hooks)
{
    const auto root = installRoot(programs);
    Pins pins;
    if (root.isEmpty() || !ownRoot(programs, root, pins, false))
        return ResultCode::Conflict;
    const auto txn = child(root, txnLeaf);
    const auto present = exists(txn);
    if (present == Exists::No)
        return ResultCode::AlreadyCurrent;
    if (present == Exists::Error || exists(child(root, lockLeaf)) != Exists::Yes)
        return ResultCode::RecoveryRequired;
    if (cancelled(hooks))
        return ResultCode::Cancelled;
    // A genuine prior transaction already owns this lock file. No recovery
    // path creates directories, locks, receipts, or a new operation.
    auto exclusive = lock(root, false);
    if (!exclusive)
        return ResultCode::Busy;
    const auto now = exists(txn);
    if (now == Exists::No)
        return ResultCode::AlreadyCurrent;
    if (now == Exists::Error)
        return ResultCode::RecoveryRequired;
    update(hooks, Phase::Commit, false);
    if (!recovery(root, txn))
        return ResultCode::RecoveryRequired;
    update(hooks, Phase::Done, false);
    return ResultCode::Success;
}

ResultCode runAt(Operation op, const QString& programs, const QString& payloadRoot, const QByteArray& expected, const Hooks& hooks,
                 bool failActivation
#ifdef DEEP_FREEZE_INSTALLER_TEST
                 , InterruptionForTest interruption = InterruptionForTest::None
#endif
)
{
    const auto root = installRoot(programs);
    if (root.isEmpty() || (op != Operation::Install && op != Operation::Upgrade && op != Operation::Uninstall))
        return ResultCode::Conflict;
    update(hooks, Phase::Verify, true);
    if (cancelled(hooks))
        return ResultCode::Cancelled;
    Manifest payload;
    Pins sourcePins;
    const auto src = absoluteLocal(payloadRoot);
    if (op != Operation::Uninstall) {
        const auto candidate = src + u'/';
        const auto managed = root + u'/';
        if (!isSha(expected) || src.isEmpty() || candidate.startsWith(managed, Qt::CaseInsensitive)
            || managed.startsWith(candidate, Qt::CaseInsensitive) || !pinAbsolute(src, sourcePins)
            || !parseManifest(readBoundedFile(child(src, QStringLiteral("manifest.json")), ManifestLimit), expected, payload)
            || !shape(src, payload, QStringLiteral("manifest.json"), sourcePins))
            return ResultCode::InvalidPayload;
    }

    Pins rootPins;
    if (!ownRoot(programs, root, rootPins, op == Operation::Install))
        return ResultCode::Conflict;
    auto exclusive = lock(root);
    if (!exclusive)
        return ResultCode::Busy;

    const auto app = child(root, appLeaf);
    const auto txn = child(root, txnLeaf);
    const auto stateTxn = exists(txn);
    if (stateTxn == Exists::Error)
        return ResultCode::Conflict;
    if (stateTxn == Exists::Yes)
        return ResultCode::RecoveryRequired;
    const auto state = exists(app);
    Manifest before;
    if (state == Exists::Error || (state == Exists::Yes && !verifiedTree(app, {}, before)))
        return ResultCode::Conflict;
    if (state == Exists::Yes && op != Operation::Uninstall && before.sha == payload.sha)
        return ResultCode::AlreadyCurrent;
    if (op == Operation::Upgrade && QVersionNumber::fromString(payload.version).normalized() < QVersionNumber::fromString(before.version).normalized())
        return ResultCode::Conflict;
    if ((op == Operation::Install && state != Exists::No) || (op != Operation::Install && state != Exists::Yes))
        return ResultCode::Conflict;

    bool hasIdentity = false;
    Pins identityPins;
    if (op == Operation::Uninstall && !eligibleIdentity(root, identityPins, hasIdentity))
        return ResultCode::Conflict;
    if (cancelled(hooks))
        return ResultCode::Cancelled;
    if (!mk(txn))
        return ResultCode::Conflict;
    Pins txnPins;
    if (!pinDir(txn, txnPins))
        return ResultCode::RecoveryRequired;

    const auto staged = child(txn, stagedLeaf);
    const auto prev = child(txn, previousLeaf);
    const auto savedIdentity = child(txn, vaultLeaf);
    const auto userIdentity = child(dataRoot(root), vaultLeaf);
    const auto journal = child(txn, journalLeaf);
    const auto done = child(txn, doneLeaf);

    if (op != Operation::Uninstall) {
        update(hooks, Phase::Stage, true);
        if (!stagePayload(src, staged, payload, hooks) || cancelled(hooks)) {
            const bool wasCancelled = cancelled(hooks);
            discardOwnStage(staged, payload);
            txnPins.clear();
            if (!rm(txn))
                return ResultCode::RecoveryRequired;
            return wasCancelled ? ResultCode::Cancelled : ResultCode::InvalidPayload;
        }
    }

    update(hooks, Phase::Commit, false);
    if (!durableNew(journal, journalBytes({ before.sha, payload.sha, hasIdentity })))
        return ResultCode::RecoveryRequired;
    const auto rollback = [&] {
        txnPins.clear();
        return recovery(root, txn) ? ResultCode::IoError : ResultCode::RecoveryRequired;
    };
    if (hasIdentity && (!identityFile(userIdentity) || !move(userIdentity, savedIdentity)))
        return rollback();

    if (op != Operation::Uninstall) {
        const auto data = dataRoot(root);
        const auto seen = exists(data);
        if (seen == Exists::Error || (seen == Exists::No && !mk(data)) || !pinDir(data, identityPins))
            return rollback();
    }
    if (state == Exists::Yes && !move(app, prev))
        return rollback();
#ifdef DEEP_FREEZE_INSTALLER_TEST
    if (interruption == InterruptionForTest::AfterBackup && state == Exists::Yes)
        return ResultCode::RecoveryRequired;
#endif
    if (op != Operation::Uninstall && (failActivation || !move(staged, app)))
        return rollback();
    if (op == Operation::Uninstall && exists(userIdentity) != Exists::No)
        return rollback();
    if (!durableNew(done, QByteArrayLiteral("committed\n")))
        return ResultCode::RecoveryRequired;
#ifdef DEEP_FREEZE_INSTALLER_TEST
    if (interruption == InterruptionForTest::AfterCommit)
        return ResultCode::RecoveryRequired;
#endif
    txnPins.clear();
    if (!recovery(root, txn))
        return ResultCode::RecoveryRequired;
    update(hooks, Phase::Done, false);
    return ResultCode::Success;
}

} // namespace
#endif

QString destination()
{
#ifdef Q_OS_WIN
    return installRoot(knownPrograms());
#else
    return {};
#endif
}

Inspection inspect()
{
#ifdef Q_OS_WIN
    return inspectAt(knownPrograms());
#else
    return {};
#endif
}

ResultCode run(Operation op, const QString& payloadRoot, const QByteArray& sha, const Hooks& hooks)
{
#ifdef Q_OS_WIN
    return runAt(op, knownPrograms(), payloadRoot, sha, hooks, false);
#else
    Q_UNUSED(op)
    Q_UNUSED(payloadRoot)
    Q_UNUSED(sha)
    Q_UNUSED(hooks)
    return ResultCode::Conflict;
#endif
}

ResultCode recoverPending(const Hooks& hooks)
{
#ifdef Q_OS_WIN
    return recoverAt(knownPrograms(), hooks);
#else
    Q_UNUSED(hooks)
    return ResultCode::Conflict;
#endif
}

#ifdef DEEP_FREEZE_INSTALLER_TEST
ResultCode recoverPendingForTest(const QString& isolatedPrograms, const Hooks& hooks)
{
#ifdef Q_OS_WIN
    return recoverAt(absoluteLocal(isolatedPrograms), hooks);
#else
    Q_UNUSED(isolatedPrograms)
    Q_UNUSED(hooks)
    return ResultCode::Conflict;
#endif
}

Inspection inspectForTest(const QString& isolatedPrograms)
{
#ifdef Q_OS_WIN
    return inspectAt(absoluteLocal(isolatedPrograms));
#else
    Q_UNUSED(isolatedPrograms)
    return {};
#endif
}

ResultCode runForTest(Operation op, const QString& isolatedPrograms, const QString& payload, const QByteArray& sha,
                      const Hooks& hooks, bool failActivation, InterruptionForTest interruption)
{
#ifdef Q_OS_WIN
    return runAt(op, absoluteLocal(isolatedPrograms), payload, sha, hooks, failActivation, interruption);
#else
    Q_UNUSED(op)
    Q_UNUSED(isolatedPrograms)
    Q_UNUSED(payload)
    Q_UNUSED(sha)
    Q_UNUSED(hooks)
    Q_UNUSED(failActivation)
    Q_UNUSED(interruption)
    return ResultCode::Conflict;
#endif
}
#endif

} // namespace DeepFreezeInstaller

// SPDX-License-Identifier: GPL-3.0-only
#include "PreinstalledPack.h"

#ifdef Q_OS_WIN
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>

#include <memory>
#include <utility>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace DeepFreezePreinstall {
#ifdef Q_OS_WIN
namespace {

constexpr qint64 MaxManifest = 64 * 1024;
constexpr qint64 MaxMod = 256 * 1024 * 1024;
constexpr qint64 MaxModsTotal = 1024LL * 1024 * 1024;
constexpr int MaxMods = 128;

struct HandleCloser {
    void operator()(void* handle) const { CloseHandle(handle); }
};
using Handle = std::unique_ptr<void, HandleCloser>;
using DirectoryPins = std::vector<Handle>;

struct Mod {
    QByteArray sha;
    qint64 size;
};
struct Manifest {
    QString fabric;
    QList<Mod> mods;
};

const wchar_t* wide(const QString& path)
{
    return reinterpret_cast<const wchar_t*>(path.utf16());
}

Handle own(HANDLE handle)
{
    return Handle(handle == INVALID_HANDLE_VALUE ? nullptr : handle);
}

// Only normal absolute drive paths on fixed local volumes. Reject aliases
// and extended/device/UNC paths from the caller instead of normalizing "..".
QString localPath(const QString& path)
{
    const auto normal = QDir::fromNativeSeparators(path);
    if (normal.size() < 4 || normal.size() > 160 || normal[1] != u':' || normal[2] != u'/'
        || !((normal[0] >= u'A' && normal[0] <= u'Z') || (normal[0] >= u'a' && normal[0] <= u'z')))
        return {};
    for (const auto& part : normal.mid(3).split(u'/')) {
        if (part.isEmpty() || part.endsWith(u'.') || part.endsWith(u' '))
            return {};
        for (const auto ch : part) {
            if (ch.unicode() < 32 || QStringLiteral(":*?<>|\"").contains(ch))
                return {};
        }
    }
    const auto drive = QDir::toNativeSeparators(normal.left(3));
    if (GetDriveTypeW(wide(drive)) != DRIVE_FIXED)
        return {};
    return normal;
}

bool pinDirectory(const QString& path, DirectoryPins& pins)
{
    const auto native = QDir::toNativeSeparators(path);
    // No delete sharing: directories used for path resolution cannot be
    // replaced normally while the transaction holds its pins.
    auto handle = own(CreateFileW(wide(native), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                  OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    BY_HANDLE_FILE_INFORMATION info{};
    if (!handle || !GetFileInformationByHandle(handle.get(), &info) || !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
        return false;
    pins.push_back(std::move(handle));
    return true;
}

bool pinAncestors(const QString& path, DirectoryPins& pins)
{
    auto prefix = path.left(3);
    if (!pinDirectory(prefix, pins))
        return false;
    for (const auto& part : path.mid(3).split(u'/')) {
        if (!prefix.endsWith(u'/'))
            prefix += u'/';
        prefix += part;
        if (!pinDirectory(prefix, pins))
            return false;
    }
    // Also reject Win32 normalization of short names and other aliases.
    const auto canonical = QFileInfo(path).canonicalFilePath();
    return !canonical.isEmpty() && canonical.compare(path, Qt::CaseInsensitive) == 0;
}

enum class Presence { Missing, Present, Error };

Presence presence(const QString& path, DWORD* observed = nullptr)
{
    const auto native = QDir::toNativeSeparators(path);
    const auto attrs = GetFileAttributesW(wide(native)); // Attributes of a final link, not its target.
    if (attrs != INVALID_FILE_ATTRIBUTES) {
        if (observed)
            *observed = attrs;
        return Presence::Present;
    }
    return GetLastError() == ERROR_FILE_NOT_FOUND ? Presence::Missing : Presence::Error;
}

Handle regularFile(const QString& name, qint64 maximum, qint64& size)
{
    const auto native = QDir::toNativeSeparators(name);
    auto handle = own(CreateFileW(wide(native), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                  FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    BY_HANDLE_FILE_INFORMATION info{};
    LARGE_INTEGER length{};
    if (!handle || GetFileType(handle.get()) != FILE_TYPE_DISK || !GetFileInformationByHandle(handle.get(), &info)
        || (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
        || info.nNumberOfLinks != 1 || !GetFileSizeEx(handle.get(), &length)
        || length.QuadPart <= 0 || length.QuadPart > maximum)
        return {};
    size = length.QuadPart;
    return handle;
}

bool readChunk(HANDLE handle, char* buffer, DWORD count)
{
    DWORD read = 0;
    return ReadFile(handle, buffer, count, &read, nullptr) && read == count;
}

bool sha256(const QByteArray& value)
{
    if (value.size() != 64)
        return false;
    for (const char c : value) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            return false;
    }
    return true;
}

// QJsonDocument accepts repeated object keys. This format needs only literal
// ASCII words/hashes and integers; prohibit escape spellings, and separately
// reject duplicate keys within each valid object's lexical scope.
bool uniqueKeys(const QByteArray& bytes)
{
    if (bytes.contains('\\'))
        return false;
    QList<QSet<QByteArray>> scopes;
    for (qsizetype i = 0; i < bytes.size(); ++i) {
        switch (bytes[i]) {
            case '{':
            case '[':
                if (scopes.size() >= 4)
                    return false;
                scopes.append(QSet<QByteArray>{});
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
                while (next < bytes.size() && (bytes[next] == ' ' || bytes[next] == '\t' || bytes[next] == '\n' || bytes[next] == '\r'))
                    ++next;
                if (next < bytes.size() && bytes[next] == ':') {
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

bool readManifest(const QString& path, const QByteArray& expected, Manifest& manifest)
{
    qint64 length = 0;
    auto file = regularFile(path, MaxManifest, length);
    if (!file)
        return false;
    QByteArray bytes(length, Qt::Uninitialized);
    if (!readChunk(file.get(), bytes.data(), static_cast<DWORD>(length))
        || QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() != expected)
        return false;
    QJsonParseError error{};
    const auto document = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject() || !uniqueKeys(bytes))
        return false;
    const auto root = document.object();
    const auto fabric = root.value(QStringLiteral("fabricLoader")).toString();
    const auto modsValue = root.value(QStringLiteral("mods"));
    if (root.size() != 4 || root.value(QStringLiteral("format")).toInteger(-1) != 1
        || root.value(QStringLiteral("minecraft")).toString() != QStringLiteral("26.4")
        || fabric != QStringLiteral("0.20.1") || !modsValue.isArray())
        return false;
    const auto mods = modsValue.toArray();
    if (mods.size() > MaxMods)
        return false;

    manifest.fabric = fabric;
    QSet<QByteArray> seen;
    qint64 total = 0;
    for (const auto& row : mods) {
        if (!row.isObject())
            return false;
        const auto mod = row.toObject();
        const auto digest = mod.value(QStringLiteral("sha256")).toString().toLatin1();
        const auto size = mod.value(QStringLiteral("size")).toInteger(-1);
        if (mod.size() != 2 || !sha256(digest) || seen.contains(digest) || size <= 0 || size > MaxMod || size > MaxModsTotal - total)
            return false;
        seen.insert(digest);
        total += size;
        manifest.mods.append(Mod{ digest, size });
    }
    return true;
}

bool stageMod(const QString& source, const QString& target, const Mod& mod)
{
    qint64 length = 0;
    auto input = regularFile(source, MaxMod, length);
    if (!input || length != mod.size)
        return false;

    QFile output(target);
    if (!output.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return false;
    QByteArray buffer(64 * 1024, Qt::Uninitialized);
    QCryptographicHash digest(QCryptographicHash::Sha256);
    for (qint64 left = length; left > 0;) {
        const auto count = static_cast<DWORD>(qMin(left, qint64(buffer.size())));
        if (!readChunk(input.get(), buffer.data(), count) || output.write(buffer.constData(), count) != count)
            return false;
        digest.addData(QByteArrayView(buffer.constData(), count));
        left -= count;
    }
    return output.flush() && digest.result().toHex() == mod.sha;
}

bool writeNew(const QString& name, const QByteArray& bytes)
{
    QFile file(name);
    return file.open(QIODevice::WriteOnly | QIODevice::NewOnly) && file.write(bytes) == bytes.size() && file.flush();
}

bool stageProfile(const QString& path, const QString& fabric, bool cleanBase)
{
    const auto cfg = cleanBase ? QByteArrayLiteral("InstanceType=OneSix\niconKey=default\nname=26.4mods (clean base)\n")
                               : QByteArrayLiteral("InstanceType=OneSix\niconKey=default\nname=26.4mods\n");
    const auto components = QJsonArray{
        QJsonObject{ { QStringLiteral("uid"), QStringLiteral("net.minecraft") }, { QStringLiteral("version"), QStringLiteral("26.4") },
                     { QStringLiteral("important"), true } },
        QJsonObject{ { QStringLiteral("uid"), QStringLiteral("net.fabricmc.fabric-loader") }, { QStringLiteral("version"), fabric } }
    };
    const auto profile = QJsonDocument(QJsonObject{ { QStringLiteral("formatVersion"), 1 }, { QStringLiteral("components"), components } });
    return writeNew(path + QStringLiteral("/instance.cfg"), cfg)
        && writeNew(path + QStringLiteral("/mmc-pack.json"), profile.toJson(QJsonDocument::Indented));
}

enum class Marker { Missing, Present, Unsafe };

Marker markerState(const QString& path)
{
    DWORD attrs{};
    switch (presence(path, &attrs)) {
        case Presence::Missing: return Marker::Missing;
        case Presence::Present:
            return (attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ? Marker::Unsafe : Marker::Present;
        case Presence::Error: return Marker::Unsafe;
    }
    return Marker::Unsafe;
}

bool reserve(const QString& path)
{
    const auto native = QDir::toNativeSeparators(path);
    // CREATE_NEW is the once-only reservation, deliberately before exposing
    // the instance. Even an empty marker is consumed after an interruption.
    auto handle = own(CreateFileW(wide(native), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW,
                                  FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_WRITE_THROUGH, nullptr));
    const auto payload = QByteArrayLiteral("deep-freeze-pack6-v1\n");
    DWORD written = 0;
    return handle && WriteFile(handle.get(), payload.constData(), static_cast<DWORD>(payload.size()), &written, nullptr)
        && written == static_cast<DWORD>(payload.size()) && FlushFileBuffers(handle.get());
}

bool oneDirectory(const QString& path, bool allowExisting = false)
{
    const auto native = QDir::toNativeSeparators(path);
    return CreateDirectoryW(wide(native), nullptr) || (allowExisting && GetLastError() == ERROR_ALREADY_EXISTS);
}

}  // namespace
#endif

Result install(const QString& appRoot, const QString& dataRoot, const QByteArray& expectedManifestSha256)
{
    if (expectedManifestSha256.isEmpty())
        return Result::Disabled;
#ifndef Q_OS_WIN
    Q_UNUSED(appRoot)
    Q_UNUSED(dataRoot)
    return Result::Rejected;
#else
    if (!sha256(expectedManifestSha256))
        return Result::Rejected;
    const auto app = localPath(appRoot);
    const auto submittedData = localPath(dataRoot);
    const auto data = app + QStringLiteral("/UserData");
    if (app.isEmpty() || submittedData.compare(data, Qt::CaseInsensitive) != 0)
        return Result::Rejected;

    DirectoryPins pins;
    if (!pinAncestors(app, pins) || !pinDirectory(data, pins))
        return Result::Rejected;
    const auto marker = data + QStringLiteral("/.deep-freeze-pack6-once");
    switch (markerState(marker)) {
        case Marker::Present: return Result::AlreadyHandled;
        case Marker::Unsafe: return Result::Rejected;
        case Marker::Missing: break;
    }

    const auto pack = app + QStringLiteral("/pack6");
    const auto packPresence = presence(pack);
    if (packPresence == Presence::Missing)
        return Result::Missing;
    if (packPresence != Presence::Present || !pinDirectory(pack, pins))
        return Result::Rejected;
    const auto manifestPath = pack + QStringLiteral("/manifest.json");
    if (presence(manifestPath) == Presence::Missing)
        return Result::Missing;
    Manifest manifest;
    if (!readManifest(manifestPath, expectedManifestSha256, manifest))
        return Result::Rejected;

    const auto instances = data + QStringLiteral("/instances");
    const auto destination = instances + QStringLiteral("/deep-freeze-26-4mods");
    const auto instancesPresence = presence(instances);
    if (instancesPresence == Presence::Error)
        return Result::Rejected;
    if (instancesPresence == Presence::Present) {
        if (!pinDirectory(instances, pins))
            return Result::Rejected;
        switch (presence(destination)) {
            case Presence::Present:
                // Do not open the existing instance (including a link).
                return reserve(marker) ? Result::AlreadyHandled : Result::Rejected;
            case Presence::Error: return Result::Rejected;
            case Presence::Missing: break;
        }
    }

    const auto files = pack + QStringLiteral("/files");
    if (!manifest.mods.isEmpty() && !pinDirectory(files, pins))
        return Result::Rejected;
    QTemporaryDir stage(data + QStringLiteral("/.deep-freeze-pack6-stage-XXXXXX"));
    if (!stage.isValid())
        return Result::Rejected;
    DirectoryPins stagePins;
    if (!pinDirectory(stage.path(), stagePins))
        return Result::Rejected;
    const auto staged = stage.filePath(QStringLiteral("instance"));
    const auto stagedGame = staged + QStringLiteral("/minecraft");
    const auto stagedMods = stagedGame + QStringLiteral("/mods");
    if (!oneDirectory(staged) || !pinDirectory(staged, stagePins)
        || !oneDirectory(stagedGame) || !pinDirectory(stagedGame, stagePins)
        || !oneDirectory(stagedMods) || !pinDirectory(stagedMods, stagePins)
        || !stageProfile(staged, manifest.fabric, manifest.mods.isEmpty()))
        return Result::Rejected;
    for (const auto& mod : manifest.mods) {
        const auto leaf = QString::fromLatin1(mod.sha) + QStringLiteral(".jar");
        if (!stageMod(files + u'/' + leaf, stagedMods + u'/' + leaf, mod))
            return Result::Rejected;
    }

    if (instancesPresence == Presence::Missing && (!oneDirectory(instances, true) || !pinDirectory(instances, pins)))
        return Result::Rejected;
    if (!reserve(marker))
        return Result::Rejected;

    // Release only staging subtree handles; the app, source, data and
    // destination parents stay pinned. No REPLACE_EXISTING or COPY_ALLOWED.
    stagePins.resize(1);
    const auto sourceNative = QDir::toNativeSeparators(staged);
    const auto targetNative = QDir::toNativeSeparators(destination);
    return MoveFileExW(wide(sourceNative), wide(targetNative), 0) ? Result::Installed : Result::Rejected;
#endif
}

}  // namespace DeepFreezePreinstall

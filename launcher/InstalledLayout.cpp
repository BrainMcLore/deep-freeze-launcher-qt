// SPDX-License-Identifier: GPL-3.0-only
#include "InstalledLayout.h"

#ifdef Q_OS_WIN
#include <QDir>
#include <QStandardPaths>
#include <QByteArray>
#include <cstring>
#include <windows.h>

namespace {
constexpr char markerText[] = "deep-freeze-install-v1\n";

const wchar_t* wide(const QString& s)
{
    return reinterpret_cast<const wchar_t*>(s.utf16());
}

bool plainDirectories(const QString& path)
{
    if (path.size() < 4 || path[1] != u':' || path[2] != u'/'
        || !((path[0] >= u'A' && path[0] <= u'Z') || (path[0] >= u'a' && path[0] <= u'z')))
        return false;
    auto prefix = path.left(3);
    if (GetDriveTypeW(wide(QDir::toNativeSeparators(prefix))) != DRIVE_FIXED)
        return false;
    for (const auto& component : path.mid(3).split(u'/')) {
        if (component.isEmpty() || component.endsWith(u'.') || component.endsWith(u' ') || component.contains(u':'))
            return false;
        if (!prefix.endsWith(u'/'))
            prefix += u'/';
        prefix += component;
        const auto native = QDir::toNativeSeparators(prefix);
        const auto flags = GetFileAttributesW(wide(native));
        if (flags == INVALID_FILE_ATTRIBUTES || !(flags & FILE_ATTRIBUTE_DIRECTORY) || (flags & FILE_ATTRIBUTE_REPARSE_POINT))
            return false;
    }
    return true;
}

bool ownInstallMarker(const QString& path)
{
    const auto native = QDir::toNativeSeparators(path);
    const auto file = CreateFileW(wide(native), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    BY_HANDLE_FILE_INFORMATION info{};
    LARGE_INTEGER size{};
    DWORD read = 0;
    char bytes[sizeof(markerText) - 1]{};
    const auto ok = GetFileInformationByHandle(file, &info) && GetFileType(file) == FILE_TYPE_DISK
        && info.nNumberOfLinks == 1 && !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
        && GetFileSizeEx(file, &size) && size.QuadPart == sizeof(bytes)
        && ReadFile(file, bytes, sizeof(bytes), &read, nullptr) && read == sizeof(bytes)
        && std::memcmp(bytes, markerText, sizeof(bytes)) == 0;
    CloseHandle(file);
    return ok;
}
DeepFreezeInstalledLayout::Result resolveAt(const QString& executableDirectory, const QString& local)
{
    using namespace DeepFreezeInstalledLayout;
    if (local.isEmpty())
        return { State::NotInstalled, {}, {} };
    const auto root = QDir(local).filePath(QStringLiteral("Programs/Deep Freeze Launcher"));
    const auto app = root + QStringLiteral("/app");
    if (QDir::cleanPath(QDir::fromNativeSeparators(executableDirectory)).compare(app, Qt::CaseInsensitive) != 0)
        return { State::NotInstalled, {}, {} };
    const auto data = root + QStringLiteral("/UserData");
    if (!plainDirectories(app) || !plainDirectories(data) || !ownInstallMarker(root + QStringLiteral("/.deep-freeze-install-v1")))
        return { State::Unsafe, {}, {} };
    return { State::Ready, data, root + QStringLiteral("/.deep-freeze-setup.lock") };
}
} // namespace
#endif

DeepFreezeInstalledLayout::Result DeepFreezeInstalledLayout::resolve(const QString& executableDirectory)
{
#ifdef Q_OS_WIN
    const auto local = QDir::fromNativeSeparators(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
    return resolveAt(executableDirectory, local);
#else
    Q_UNUSED(executableDirectory);
    return { State::NotInstalled, {}, {} };
#endif
}

DeepFreezeInstalledLayout::Lease::~Lease()
{
#ifdef Q_OS_WIN
    CloseHandle(m_handle);
#endif
}

std::unique_ptr<DeepFreezeInstalledLayout::Lease> DeepFreezeInstalledLayout::takeRunLease(const Result& layout)
{
#ifdef Q_OS_WIN
    if (layout.state != State::Ready || layout.setupLockPath.isEmpty())
        return nullptr;
    const auto lockPath = QDir::toNativeSeparators(layout.setupLockPath);
    const auto lock = CreateFileW(wide(lockPath), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (lock == INVALID_HANDLE_VALUE)
        return nullptr;
    BY_HANDLE_FILE_INFORMATION info{};
    if (GetFileType(lock) != FILE_TYPE_DISK || !GetFileInformationByHandle(lock, &info) || info.nNumberOfLinks != 1
        || (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) {
        CloseHandle(lock);
        return nullptr;
    }
    return std::unique_ptr<Lease>(new Lease(lock));
#else
    Q_UNUSED(layout);
    return nullptr;
#endif
}

#ifdef DEEP_FREEZE_INSTALLER_TEST
DeepFreezeInstalledLayout::Result DeepFreezeInstalledLayout::resolveForTest(const QString& executableDirectory, const QString& isolatedLocal)
{
#ifdef Q_OS_WIN
    return resolveAt(executableDirectory, QDir::fromNativeSeparators(isolatedLocal));
#else
    Q_UNUSED(executableDirectory);
    Q_UNUSED(isolatedLocal);
    return { State::NotInstalled, {}, {} };
#endif
}
#endif

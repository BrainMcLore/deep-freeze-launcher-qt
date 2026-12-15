// SPDX-License-Identifier: GPL-3.0-only
// Only linked into the extended QA executable; never shipped.
#include "QaFtbFixture.h"
#include "QaBootstrap.h"

#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <array>
#include <memory>
#include <utility>
#include <windows.h>

namespace {
struct OwnHandle {
    HANDLE value = INVALID_HANDLE_VALUE;
    OwnHandle() = default;
    OwnHandle(const OwnHandle&) = delete;
    OwnHandle& operator=(const OwnHandle&) = delete;
    ~OwnHandle() { reset(); }
    void reset() {
        if (value != INVALID_HANDLE_VALUE) {
            CloseHandle(value);
            value = INVALID_HANDLE_VALUE;
        }
    }
};
struct Fixture {
    QDir run;
    QDir home;
    QString current;
    std::array<OwnHandle, 7> handles;
};
std::unique_ptr<Fixture> fixture;

QString pathTo(const QDir& base, const QString& local)
{
    return QDir::toNativeSeparators(base.filePath(local));
}

bool pin(OwnHandle& hold, const QString& path, bool directory)
{
    hold.reset();
    const auto flags = FILE_FLAG_OPEN_REPARSE_POINT | (directory ? FILE_FLAG_BACKUP_SEMANTICS : FILE_ATTRIBUTE_NORMAL);
    const auto access = directory ? (FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES) : GENERIC_READ;
    const auto share = directory ? (FILE_SHARE_READ | FILE_SHARE_WRITE) : FILE_SHARE_READ;
    hold.value = CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()), access, share, nullptr, OPEN_EXISTING, flags, nullptr);
    BY_HANDLE_FILE_INFORMATION info{};
    return hold.value != INVALID_HANDLE_VALUE && GetFileInformationByHandle(hold.value, &info)
        && (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0
        && bool(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == directory
        && (directory || info.nNumberOfLinks == 1);
}

QByteArray expected(const QString& path)
{
    return QJsonDocument(QJsonObject{{QStringLiteral("instanceLocation"), path}}).toJson(QJsonDocument::Compact);
}

bool matchesExpected(const QByteArray& payload, const QString& candidate)
{
    return !candidate.isEmpty() && payload == expected(candidate);
}

bool occupied(const QDir& dir)
{
    return !dir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System).isEmpty();
}
}

QString qaFtbPath(const char* leaf)
{
    const auto name = QString::fromLatin1(leaf);
    if (!fixture || (name != QStringLiteral("A") && name != QStringLiteral("B") && name != QStringLiteral("C")))
        return {};
    return fixture->run.filePath(QStringLiteral("ftb-candidate-") + name);
}

bool qaPrepareFtb(const QString& root, const char* leaf)
{
    QDir run(root);
    if (QDir::current().canonicalPath() != run.absolutePath())
        return false;
    if (!fixture) {
        fixture = std::make_unique<Fixture>();
        fixture->run = run;
        fixture->home = QDir(run.filePath(QStringLiteral("qa-empty-home")));
        if (fixture->home.exists() || !run.mkpath(QStringLiteral("qa-empty-home/.ftba/storage")))
            return false;
    }
    const auto candidate = qaFtbPath(leaf);
    if (candidate.isEmpty() || fixture->run.absolutePath() != run.absolutePath())
        return false;
    for (auto& handle : fixture->handles)
        handle.reset();
    const QString dir = QStringLiteral("ftb-candidate-") + QString::fromLatin1(leaf);
    if (QFileInfo::exists(candidate) || !run.mkdir(dir))
        return false;
    const auto target = fixture->home.filePath(QStringLiteral(".ftba/storage/settings.json"));
    if (!fixture->current.isEmpty()) {
        // Own scratch file only, before supplying it to the checked source.
        auto validation = fixture->home.filePath(QStringLiteral(".ftba/storage/old.json"));
        if (!QFile::rename(target, validation))
            return false;
    }
    fixture->current = candidate;
    return deep_freeze_qa::writeNew(target, expected(candidate));
}

QString qaMakeManualFtbPath()
{
    const auto path = qaFtbPath("C");
    if (path.isEmpty() || QFileInfo::exists(path) || !fixture->run.mkdir(QStringLiteral("ftb-candidate-C"))
        || !pin(fixture->handles[6], QDir::toNativeSeparators(path), true) || occupied(QDir(path)))
        return {};
    return path;
}

// The single changed expression in the shadow ListModel.cpp calls this prior
// to any FTBA metadata lookup. A malformed fixture stops the private test,
// instead of allowing an empty/current or real home fallback.
QString qaFtbHome()
{
    if (!fixture)
        qFatal("FTB QA fixture was not explicitly prepared");
    auto& f = *fixture;
    auto& holds = f.handles;
    const auto where = pathTo(f.home, QStringLiteral(".ftba/storage/settings.json"));
    if (!pin(holds[0], QDir::toNativeSeparators(f.run.absolutePath()), true)
        || !pin(holds[1], QDir::toNativeSeparators(f.home.absolutePath()), true)
        || !pin(holds[2], pathTo(f.home, QStringLiteral(".ftba")), true)
        || !pin(holds[3], pathTo(f.home, QStringLiteral(".ftba/storage")), true)
        || !pin(holds[4], where, false))
        qFatal("FTB QA fixture lost its private regular paths");
    const auto forbiddenBin = QFileInfo(f.home.filePath(QStringLiteral(".ftba/bin")));
    if (forbiddenBin.exists() || forbiddenBin.isSymLink() || forbiddenBin.isJunction())
        qFatal("FTB QA only permits one exact settings file");
    if (!pin(holds[5], QDir::toNativeSeparators(f.current), true) || occupied(QDir(f.current)))
        qFatal("FTB QA candidate directory is not the expected empty synthetic folder");
    std::array<char, 4096> actual{};
    DWORD count = 0;
    if (!ReadFile(holds[4].value, actual.data(), DWORD(actual.size()), &count, nullptr)
        || !matchesExpected(QByteArray(actual.data(), qsizetype(count)), f.current))
        qFatal("FTB QA settings bytes were substituted");
    return f.home.absolutePath();
}

bool qaFtbRejectsEscape()
{
    if (!fixture || fixture->current.isEmpty())
        return false;
    // In-memory substitutions only: the production parser never sees these
    // payloads, and no function checks/open/stats a proposed foreign path.
    const auto outside = fixture->run.filePath(QStringLiteral("../../must-not-be-opened"));
    const auto alternate = fixture->run.filePath(QStringLiteral("ftb-candidate-D"));
    return matchesExpected(expected(fixture->current), fixture->current)
        && !matchesExpected(expected(outside), fixture->current)
        && !matchesExpected(expected(alternate), fixture->current)
        && !matchesExpected(expected(QStringLiteral("../A")), fixture->current)
        && qaFtbPath("../A").isEmpty() && qaFtbPath("D").isEmpty();
}

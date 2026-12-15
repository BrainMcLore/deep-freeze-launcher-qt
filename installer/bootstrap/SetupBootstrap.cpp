// SPDX-License-Identifier: GPL-3.0-only
// Static-CRT Win32 wrapper for the audited, app-local Qt setup executable.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <shlobj.h>

#include "BootstrapPin.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>
#include <utility>

namespace {
constexpr unsigned ResourceId = 401;
constexpr std::size_t MaximumBytes = 384 * 1024 * 1024;
constexpr std::size_t MaximumFile = 256 * 1024 * 1024;
constexpr std::size_t MaximumRecords = 512;
using Digest = std::array<unsigned char, 32>;

struct CloseHandleOnce { void operator()(void* h) const { CloseHandle(h); } };
using Handle = std::unique_ptr<void, CloseHandleOnce>;
using Pins = std::vector<Handle>;

Handle owned(HANDLE h) { return Handle(h == INVALID_HANDLE_VALUE ? nullptr : h); }
std::wstring full(const std::wstring& path) { return L"\\\\?\\" + path; }
std::wstring join(const std::wstring& parent, const std::wstring& leaf)
{
    return parent.ends_with(L'\\') ? parent + leaf : parent + L'\\' + leaf;
}

struct Channel {
    BCRYPT_ALG_HANDLE handle = nullptr;
    Channel() { BCryptOpenAlgorithmProvider(&handle, BCRYPT_SHA256_ALGORITHM, nullptr, 0); }
    ~Channel() { if (handle) BCryptCloseAlgorithmProvider(handle, 0); }
    Channel(const Channel&) = delete;
    Channel& operator=(const Channel&) = delete;
};

struct Job {
    BCRYPT_HASH_HANDLE handle = nullptr;
    std::vector<unsigned char> work;
    explicit Job(const Channel& channel)
    {
        ULONG size = 0, field = 0;
        if (!channel.handle || BCryptGetProperty(channel.handle, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&size),
                                                  sizeof(size), &field, 0) < 0
            || field != sizeof(size) || size > 65536)
            return;
        work.resize(size);
        BCryptCreateHash(channel.handle, &handle, work.data(), size, nullptr, 0, 0);
    }
    ~Job() { if (handle) BCryptDestroyHash(handle); }
    Job(const Job&) = delete;
    Job& operator=(const Job&) = delete;
    bool add(const unsigned char* bytes, ULONG size) const
    {
        return handle && BCryptHashData(handle, const_cast<PUCHAR>(bytes), size, 0) >= 0;
    }
    bool done(const Digest& expected) const
    {
        Digest result{};
        return handle && BCryptFinishHash(handle, result.data(), static_cast<ULONG>(result.size()), 0) >= 0 && result == expected;
    }
};

int hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool checkedResource(const unsigned char* bytes, DWORD size, const Channel& channel)
{
    constexpr std::string_view pin = DF_BOOTSTRAP_SHA256_HEX;
    if (pin.size() != 64 || size < 12 || size > MaximumBytes)
        return false;
    Digest digest{};
    for (std::size_t i = 0; i < digest.size(); ++i) {
        const auto hi = hex(pin[i * 2]), lo = hex(pin[i * 2 + 1]);
        if (hi < 0 || lo < 0)
            return false;
        digest[i] = static_cast<unsigned char>(hi * 16 + lo);
    }
    Job hash(channel);
    return hash.add(bytes, size) && hash.done(digest);
}

struct Item {
    std::string name;
    const unsigned char* data = nullptr;
    DWORD size = 0;
    Digest sha{};
};

bool alnum(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }
std::string fold(std::string name)
{
    for (auto& ch : name)
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + ('a' - 'A'));
    return name;
}
std::wstring relative(const std::string& name)
{
    std::wstring path(name.begin(), name.end()); // Protocol paths are ASCII.
    std::replace(path.begin(), path.end(), L'/', L'\\');
    return path;
}

bool payloadAllowed(std::string_view path)
{
    if (path == "manifest.json" || path == "deepfreeze.exe" || path == "deepfreeze_filelink.exe"
        || path == "LICENSE" || path == "COPYING.md" || path == "NOTICES.md" || path == "NOTICE-FILES.sha256"
        || path == "qt.conf" || path == "qtlogging.ini" || path == "jars/JavaCheck.jar" || path == "jars/NewLaunch.jar"
        || path == "jars/NewLaunchLegacy.jar")
        return true;
    const auto dot = path.rfind('.');
    const auto ext = dot == std::string_view::npos ? std::string() : fold(std::string(path.substr(dot + 1)));
    const auto slash = path.find('/');
    if (slash == std::string_view::npos)
        return path.starts_with("Qt6") && ext == "dll";
    const auto base = path.substr(0, slash);
    if (base == "LICENSES")
        return ext != "exe" && ext != "dll" && ext != "jar";
    return ext == "dll" && (base == "platforms" || base == "styles" || base == "tls" || base == "imageformats"
        || base == "iconengines" || base == "plugins" || base == "networkinformation");
}

bool valid(const std::string& name)
{
    if (name.empty() || name.size() > 120 || name.back() == '/')
        return false;
    unsigned parts = 0;
    for (std::size_t i = 0; i < name.size();) {
        auto end = name.find('/', i);
        if (end == std::string::npos) end = name.size();
        if (end == i || !alnum(name[i]) || name[end - 1] == '.' || ++parts > 5)
            return false;
        for (auto it = i; it < end; ++it)
            if (!alnum(name[it]) && name[it] != '_' && name[it] != '-' && name[it] != '.')
                return false;
        auto stem = fold(name.substr(i, std::min(end, name.find('.', i)) - i));
        if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul"
            || (stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt")) && stem[3] >= '0' && stem[3] <= '9'))
            return false;
        i = end + 1;
    }
    if (name.starts_with("payload/"))
        return payloadAllowed(std::string_view(name).substr(8));
    static const std::set<std::string> files{
        "DeepFreezeSetup.exe", "qt.conf", "platforms/qwindows.dll", "plugins/platforms/qwindows.dll",
        "Qt6Core.dll", "Qt6Gui.dll", "Qt6Widgets.dll", "Qt6Network.dll", "Qt6OpenGL.dll", "Qt6Svg.dll", "Qt6Xml.dll",
        "vcruntime140.dll", "vcruntime140_1.dll", "vcruntime140_threads.dll", "msvcp140.dll", "msvcp140_1.dll",
        "msvcp140_2.dll", "msvcp140_atomic_wait.dll", "msvcp140_codecvt_ids.dll", "concrt140.dll"
    };
    return files.contains(name);
}

class Blob {
    const unsigned char* bytes;
    const std::size_t count;
    std::size_t at = 0;
public:
    Blob(const unsigned char* data, std::size_t size) : bytes(data), count(size) {}
    const unsigned char* take(std::size_t n)
    {
        if (n > count - at)
            return nullptr;
        const auto* p = bytes + at;
        at += n;
        return p;
    }
    bool read(unsigned width, DWORD& number)
    {
        const auto* p = take(width);
        number = 0;
        if (!p)
            return false;
        for (unsigned i = 0; i < width; ++i)
            number |= static_cast<DWORD>(p[i]) << (8 * i);
        return true;
    }
    bool ended() const { return at == count; }
};

bool parse(const unsigned char* bytes, DWORD size, std::vector<Item>& items)
{
    Blob in(bytes, size);
    const auto* tag = in.take(8);
    DWORD quantity = 0;
    if (!tag || std::memcmp(tag, "DFSETUP1", 8) != 0 || !in.read(4, quantity) || !quantity || quantity > MaximumRecords)
        return false;
    std::set<std::string> names;
    std::set<std::string> dirs;
    std::string prev;
    for (DWORD i = 0; i < quantity; ++i) {
        Item out;
        DWORD pathlen = 0;
        if (!in.read(2, pathlen) || !in.read(4, out.size) || !pathlen || pathlen > 120 || out.size > MaximumFile)
            return false;
        const auto* sha = in.take(out.sha.size());
        const auto* path = in.take(pathlen);
        out.data = in.take(out.size);
        if (!sha || !path || !out.data)
            return false;
        std::copy_n(sha, out.sha.size(), out.sha.begin());
        out.name.assign(reinterpret_cast<const char*>(path), pathlen);
        if (!valid(out.name) || out.name <= prev || !names.insert(fold(out.name)).second)
            return false;
        prev = out.name;
        for (std::size_t split = 0; (split = out.name.find('/', split)) != std::string::npos; ++split)
            dirs.insert(fold(out.name.substr(0, split)));
        items.push_back(std::move(out));
    }
    for (const auto& dir : dirs)
        if (names.contains(dir))
            return false;
    for (const auto required : {"deepfreezesetup.exe", "qt6core.dll", "qt6gui.dll", "qt6widgets.dll", "qt.conf",
                                "payload/manifest.json", "payload/deepfreeze.exe"})
        if (!names.contains(required))
            return false;
    const auto config = std::find_if(items.begin(), items.end(), [](const Item& i) { return i.name == "qt.conf"; });
    if (config == items.end() || config->size > 128)
        return false;
    std::string conf(reinterpret_cast<const char*>(config->data), config->size);
    conf.erase(std::remove(conf.begin(), conf.end(), '\r'), conf.end());
    const bool plain = conf == "[Paths]\nPrefix=.\nPlugins=.\n";
    const bool prefixed = conf == "[Paths]\nPrefix=.\nPlugins=plugins\n";
    return in.ended() && ((plain && names.contains("platforms/qwindows.dll") && !names.contains("plugins/platforms/qwindows.dll"))
                         || (prefixed && !names.contains("platforms/qwindows.dll") && names.contains("plugins/platforms/qwindows.dll")));
}

bool known(PWSTR& out)
{
    return SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DONT_VERIFY, nullptr, &out)) && out != nullptr;
}
bool directory(const std::wstring& path, Pins& handles)
{
    auto h = owned(CreateFileW(full(path).c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                               OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    BY_HANDLE_FILE_INFORMATION attributes{};
    if (!h || !GetFileInformationByHandle(h.get(), &attributes) || !(attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        || (attributes.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
        return false;
    handles.push_back(std::move(h));
    return true;
}

bool pinParents(const std::wstring& path, Pins& handles)
{
    if (path.size() < 4 || path.size() > 170 || path[1] != L':' || path[2] != L'\\'
        || !((path[0] >= L'A' && path[0] <= L'Z') || (path[0] >= L'a' && path[0] <= L'z'))
        || GetDriveTypeW(path.substr(0, 3).c_str()) != DRIVE_FIXED)
        return false;
    if (!directory(path.substr(0, 3), handles))
        return false;
    for (std::size_t i = 3; i < path.size();) {
        auto j = path.find(L'\\', i);
        if (j == std::wstring::npos) j = path.size();
        if (j == i || path[j - 1] == L'.' || path[j - 1] == L' '
            || path.substr(i, j - i).find_first_of(L":*?<>|\"/") != std::wstring::npos
            || !directory(path.substr(0, j), handles))
            return false;
        i = j + 1;
    }
    return true;
}

struct Scratch {
    std::wstring root;
    Pins directories;
    Pins files;
    std::vector<std::wstring> createdDirectories;
    std::vector<std::wstring> createdFiles;
    bool clean = true;

    ~Scratch()
    {
        if (root.empty() || !clean)
            return;
        files.clear();
        // Keep all directory handles while deleting files. Only names this
        // process actually created can enter either list.
        for (auto it = createdFiles.rbegin(); it != createdFiles.rend(); ++it)
            DeleteFileW(full(*it).c_str());
        directories.clear();
        for (auto it = createdDirectories.rbegin(); it != createdDirectories.rend(); ++it) {
            const auto attributes = GetFileAttributesW(full(*it).c_str());
            if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)
                && !(attributes & FILE_ATTRIBUTE_REPARSE_POINT))
                RemoveDirectoryW(full(*it).c_str());
        }
        RemoveDirectoryW(full(root).c_str());
    }
};

bool makeScratch(const std::wstring& local, Scratch& scratch)
{
    GUID guid{};
    wchar_t buffer[40]{};
    if (FAILED(CoCreateGuid(&guid)) || StringFromGUID2(guid, buffer, 40) <= 0)
        return false;
    const auto path = join(local, std::wstring(L"DeepFreezeSetup-") + buffer);
    if (!CreateDirectoryW(full(path).c_str(), nullptr))
        return false;
    scratch.root = path;
    return directory(path, scratch.directories);
}

bool checkedFile(const std::wstring& path, const Item& file, const Channel& channel, Pins& handles)
{
    auto h = owned(CreateFileW(full(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                               FILE_FLAG_SEQUENTIAL_SCAN | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    BY_HANDLE_FILE_INFORMATION info{};
    LARGE_INTEGER size{};
    if (!h || GetFileType(h.get()) != FILE_TYPE_DISK || !GetFileInformationByHandle(h.get(), &info) || info.nNumberOfLinks != 1
        || (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
        || !GetFileSizeEx(h.get(), &size) || size.QuadPart != file.size)
        return false;
    Job hash(channel);
    std::vector<unsigned char> chunk(128 * 1024);
    for (DWORD remaining = file.size; remaining;) {
        const auto n = std::min(remaining, static_cast<DWORD>(chunk.size()));
        DWORD got = 0;
        if (!ReadFile(h.get(), chunk.data(), n, &got, nullptr) || got != n || !hash.add(chunk.data(), n))
            return false;
        remaining -= n;
    }
    if (!hash.done(file.sha))
        return false;
    handles.push_back(std::move(h));
    return true;
}

bool extract(const std::vector<Item>& items, Scratch& scratch, const Channel& channel)
{
    const auto localRoot = scratch.root;
    std::set<std::wstring> created;
    for (const auto& file : items) {
        const auto target = join(localRoot, relative(file.name));
        for (auto i = localRoot.size() + 1; (i = target.find(L'\\', i)) != std::wstring::npos; ++i) {
            const auto path = target.substr(0, i);
            if (!created.insert(path).second)
                continue;
            if (!CreateDirectoryW(full(path).c_str(), nullptr))
                return false; // defeat an unexpectedly pre-existing alias
            scratch.createdDirectories.push_back(path);
            if (!directory(path, scratch.directories))
                return false;
        }
        auto h = owned(CreateFileW(full(target).c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW,
                                   FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_WRITE_THROUGH, nullptr));
        if (!h)
            return false;
        scratch.createdFiles.push_back(target);
        for (DWORD written = 0; written < file.size;) {
            constexpr DWORD chunk = 256 * 1024;
            const auto n = std::min(chunk, file.size - written);
            DWORD done = 0;
            if (!WriteFile(h.get(), file.data + written, n, &done, nullptr) || done != n)
                return false;
            written += n;
        }
        if (!FlushFileBuffers(h.get()))
            return false;
        h.reset();
        if (!checkedFile(target, file, channel, scratch.files))
            return false;
    }
    return true;
}

std::wstring systemDirectory(bool system32)
{
    wchar_t dst[1024]{};
    const auto n = system32 ? GetSystemDirectoryW(dst, 1024) : GetWindowsDirectoryW(dst, 1024);
    return n && n < 1024 ? std::wstring(dst, n) : std::wstring();
}

// Externally installed Microsoft VC++ x64 Redistributable only. This is a
// load/provenance check, not a component version or signature verification.
enum class VcPreflight { Ready, WrongArchitecture, MissingOrUnsafe };
constexpr int MissingVcRuntime = -2;
constexpr int WrongArchitecture = -3;

std::wstring finalName(HANDLE h)
{
    wchar_t result[1024]{};
    const DWORD n = GetFinalPathNameByHandleW(h, result, 1024, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    return n && n < 1024 ? std::wstring(result, n) : std::wstring();
}

bool sameName(const std::wstring& left, const std::wstring& right)
{
    return !left.empty() && !right.empty()
        && CompareStringOrdinal(left.c_str(), static_cast<int>(left.size()), right.c_str(),
                                static_cast<int>(right.size()), TRUE) == CSTR_EQUAL;
}

Handle runtimeFile(const std::wstring& absolute)
{
    auto h = owned(CreateFileW(absolute.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ, nullptr,
                               OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    BY_HANDLE_FILE_INFORMATION info{};
    if (!h || GetFileType(h.get()) != FILE_TYPE_DISK || !GetFileInformationByHandle(h.get(), &info)
        || (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
        return {};
    return h;
}

VcPreflight checkVcRuntime()
{
#if !defined(_M_X64)
    return VcPreflight::WrongArchitecture;
#else
    USHORT processMachine = IMAGE_FILE_MACHINE_UNKNOWN, hostMachine = IMAGE_FILE_MACHINE_UNKNOWN;
    if (!IsWow64Process2(GetCurrentProcess(), &processMachine, &hostMachine)
        || processMachine != IMAGE_FILE_MACHINE_UNKNOWN || hostMachine != IMAGE_FILE_MACHINE_AMD64)
        return VcPreflight::WrongArchitecture;

    const auto system = systemDirectory(true);
    Pins pins;
    if (system.empty() || !pinParents(system, pins))
        return VcPreflight::MissingOrUnsafe;
    const auto canonicalSystem = finalName(pins.back().get());
    if (canonicalSystem.empty())
        return VcPreflight::MissingOrUnsafe;

    static constexpr std::array<const wchar_t*, 5> names{
        L"vcruntime140.dll", L"vcruntime140_1.dll", L"msvcp140.dll", L"msvcp140_1.dll", L"msvcp140_2.dll"
    };
    struct Loaded {
        std::array<HMODULE, names.size()> modules{};
        ~Loaded()
        {
            for (auto it = modules.rbegin(); it != modules.rend(); ++it)
                if (*it)
                    FreeLibrary(*it);
        }
    } loaded;

    for (std::size_t i = 0; i < names.size(); ++i) {
        const auto absolute = join(system, names[i]);
        const auto canonical = join(canonicalSystem, names[i]);
        const auto before = runtimeFile(absolute);
        if (!before || !sameName(finalName(before.get()), canonical))
            return VcPreflight::MissingOrUnsafe;
        // An absolute path and restricted dependency search; never probe
        // the launcher directory, the current directory or inherited PATH.
        auto& module = loaded.modules[i];
        module = LoadLibraryExW(absolute.c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module)
            return VcPreflight::MissingOrUnsafe;
        wchar_t loadedPath[1024]{};
        const DWORD n = GetModuleFileNameW(module, loadedPath, 1024);
        if (!n || n >= 1024)
            return VcPreflight::MissingOrUnsafe;
        const auto resolved = runtimeFile(std::wstring(loadedPath, n));
        if (!resolved || !sameName(finalName(resolved.get()), canonical))
            return VcPreflight::MissingOrUnsafe;
    }
    return VcPreflight::Ready;
#endif
}

std::wstring environment(const std::wstring& local, const std::wstring& scratch)
{
    const auto sys = systemDirectory(true), windows = systemDirectory(false);
    if (sys.empty() || windows.empty())
        return {};
    std::wstring env;
    const auto set = [&](std::wstring_view key, const std::wstring& value) {
        env += key; env += L'='; env += value; env += L'\0';
    };
    // Fixed clean environment, sorted case-insensitively. No inherited Qt
    // plugin options, HOME override, Java options, proxies, or secrets.
    set(L"LOCALAPPDATA", local);
    set(L"PATH", sys);
    set(L"SystemRoot", windows);
    set(L"TEMP", scratch);
    set(L"TMP", scratch);
    set(L"windir", windows);
    env += L'\0';
    return env;
}

int launch(Scratch& scratch, const std::wstring& local, bool uninstall)
{
    const auto app = join(scratch.root, L"DeepFreezeSetup.exe");
    std::wstring cmd = L"\"" + app + L"\"";
    if (uninstall)
        cmd += L" --uninstall";
    auto env = environment(local, scratch.root);
    if (env.empty())
        return -1;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(app.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_UNICODE_ENVIRONMENT,
                        env.data(), scratch.root.c_str(), &startup, &process))
        return -1;
    const auto handle = owned(process.hProcess);
    const auto thread = owned(process.hThread);
    scratch.clean = false; // Never clean a directory a surviving child may use.
    if (!handle || WaitForSingleObject(handle.get(), INFINITE) != WAIT_OBJECT_0)
        return -1;
    scratch.clean = true;
    DWORD result = 0;
    return GetExitCodeProcess(handle.get(), &result) && result <= 255 ? static_cast<int>(result) : -1;
}

int unpackAndRun(HINSTANCE instance, bool uninstall)
{
    const auto entry = FindResourceW(instance, MAKEINTRESOURCEW(ResourceId), RT_RCDATA);
    const auto size = entry ? SizeofResource(instance, entry) : 0;
    const auto data = entry ? LoadResource(instance, entry) : nullptr;
    const auto* bytes = data ? static_cast<const unsigned char*>(LockResource(data)) : nullptr;
    Channel hash;
    std::vector<Item> items;
    if (!bytes || !checkedResource(bytes, size, hash) || !parse(bytes, size, items))
        return -1;

    switch (checkVcRuntime()) {
        case VcPreflight::WrongArchitecture: return WrongArchitecture;
        case VcPreflight::MissingOrUnsafe: return MissingVcRuntime;
        case VcPreflight::Ready: break;
    }

    PWSTR knownPath = nullptr;
    if (!known(knownPath)) {
        CoTaskMemFree(knownPath);
        return -1;
    }
    const std::wstring local(knownPath);
    CoTaskMemFree(knownPath);
    Pins pins;
    Scratch scratch;
    if (!pinParents(local, pins) || !makeScratch(local, scratch) || !extract(items, scratch, hash))
        return -1;
    return launch(scratch, local, uninstall);
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int)
{
    bool valid = false, uninstall = false;
    int count = 0;
    auto* argv = CommandLineToArgvW(GetCommandLineW(), &count);
    if (argv) {
        uninstall = count == 2 && std::wstring_view(argv[1]) == L"--uninstall";
        valid = count == 1 || uninstall;
        LocalFree(argv);
    }
    int result = -1;
    if (valid) {
        try {
            result = unpackAndRun(instance, uninstall);
            if (result >= 0)
                return result;
        } catch (...) {
            // Fixed error only: no files, command line or identity in output.
        }
    }
    const bool ru = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_RUSSIAN;
    if (result == MissingVcRuntime) {
        MessageBoxW(nullptr,
                    ru ? L"Не удалось загрузить Microsoft Visual C++ Redistributable (x64) из System32.\n"
                         L"Установите или обновите его с официальной страницы Microsoft и снова откройте установщик.\n\n"
                         L"https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist"
                       : L"Microsoft Visual C++ Redistributable (x64) could not be loaded from System32.\n"
                         L"Install or update it from Microsoft, then reopen Setup.\n\n"
                         L"https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist",
                    L"Deep Freeze", MB_OK | MB_ICONERROR);
        return 3;
    }
    if (result == WrongArchitecture) {
        MessageBoxW(nullptr, ru ? L"Для этого установщика нужна Windows x64 на компьютере x64."
                                : L"This installer requires Windows x64 on an x64 computer.",
                    L"Deep Freeze", MB_OK | MB_ICONERROR);
        return 4;
    }
    MessageBoxW(nullptr, ru ? L"Не удалось проверить или открыть установщик Deep Freeze."
                            : L"Deep Freeze Setup could not be verified or opened.",
                L"Deep Freeze", MB_OK | MB_ICONERROR);
    return 2;
}

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Read-only source topology check. Do not start Setup or an installed app."""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]


def read(relative):
    # Fixed product-source member names only, no installed profile.
    p = ROOT / relative
    if not p.is_file() or p.is_symlink() or p.stat().st_size > 600_000:
        raise ValueError("Missing, aliased or unbounded reviewed source")
    return p.read_text(encoding="utf-8-sig")


def require(expect, message):
    if not expect:
        raise ValueError(message)


def ordered(text, *need):
    last = -1
    for token in need:
        index = text.find(token, last + 1)
        if index < 0:
            return False
        last = index
    return True


def main():
    cm = read("installer/CMakeLists.txt")
    ui = read("installer/SetupMain.cpp")
    engine = read("installer/core/InstallEngine.cpp")
    app = read("launcher/Application.cpp")
    layout = read("launcher/InstalledLayout.cpp")
    require(ordered(cm, "add_executable(DeepFreezeSetup WIN32", "option(DEEP_FREEZE_INSTALLER_BUILD_ENGINE_TESTS",
                    "add_executable(DeepFreezeInstallerSmoke", "DEEP_FREEZE_INSTALLER_TEST"),
            "Production setup and synthetic test targets must not share the test-only API")
    require(cm.count("DEEP_FREEZE_INSTALLER_TEST") == 1, "Unexpected setup compile definitions")
    require('set(DEEP_FREEZE_INSTALLER_PAYLOAD_SHA256 "" CACHE STRING' in cm,
            "Generic setup must not take an unreviewed payload by default")
    require(ordered(ui, 'QStringLiteral("--uninstall")', "const auto current = inspect()",
                    "const auto sha = QByteArrayLiteral(DEEP_FREEZE_SETUP_PIN)", "InstallerWindow window",
                    'filePath(QStringLiteral("payload"))', "operationRequested", "run(op, payload, sha, hooks)",
                    "window.setResult(uiResult(result))"),
            "Native Setup entry lost the restricted arguments, approved payload, or actual result binding")
    require(not any(token in ui for token in ("QProcess", "ShellExecute", "QNetworkAccess", "runForTest",
                                             "QSettings", "CreateProcess", "system(")),
            "Setup UI must not gain process/network/user-state side effects")
    require("SHGetKnownFolderPath(FOLDERID_LocalAppData" in engine
            and 'QStringLiteral("Programs")' in engine and 'QStringLiteral("Deep Freeze Launcher")' in engine
            and 'QStringLiteral(".deep-freeze-install-v1")' in engine
            and 'QStringLiteral("UserData")' in engine and "FILE_FLAG_OPEN_REPARSE_POINT" in engine
            and "info.nNumberOfLinks" in engine and "removeRecursively" not in engine
            and "MOVEFILE_REPLACE_EXISTING" not in engine,
            "Install engine lost the private fixed root, ordinary-path guard, or bounded ownership")
    require(ordered(app, "DeepFreezeInstalledLayout::resolve(m_rootPath)", "State::Unsafe", "return;",
                    "State::Ready", 'parser.isSet("dir") || !dataDirEnv.isEmpty()', "return;",
                    "dataPath = installedLayout.dataDirectory", "FS::ensureFolderPathExists(dataPath)",
                    "QDir::setCurrent(dataPath)", 'QStringLiteral("accounts.dpapi")'),
            "Installed launcher no longer selects the same data root before settings/identity access")
    require('QStringLiteral("Programs/Deep Freeze Launcher")' in layout
            and 'QStringLiteral("/app")' in layout and 'QStringLiteral("/UserData")' in layout
            and 'QStringLiteral("/.deep-freeze-install-v1")' in layout
            and "FILE_FLAG_OPEN_REPARSE_POINT" in layout and "info.nNumberOfLinks" in layout,
            "Launcher installed data resolver lost an exact topology or ownership check")
    print("PASS source only: restricted Setup -> native engine; adjacent owned launcher data root; no setup launch/network hook.")
    print("Cold installed startup, full API-data erasure, real uninstall and credentials are separate runtime/release gates.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError):
        print("BLOCKED source topology: one or more reviewed fixed contracts did not match", file=sys.stderr)
        raise SystemExit(1)

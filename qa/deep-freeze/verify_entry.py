#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Negative parser smoke for the real, unmodified staged Windows PE.

Requires an independently reviewed candidate SHA-256. A fresh copy of the
exact executable and its Qt imports is run with one fixed *invalid* request.
This does not test the setup wizard, main GUI, login, network, JVM or game.
"""
import argparse
import hashlib
from pathlib import Path
import re
import secrets
import subprocess
import sys

from run_offscreen import QA, ROOT, checked, clean_environment, pe_x64

BUILD = ROOT / "build-private"
SDK = BUILD / "qt-6112-msvc2022_64"
STAGE = BUILD / "stage"
APP = "deepfreeze.exe"
EXPECTED = b"--server, --profile and --offline can only be used in combination with --launch!"
QT = ("Core", "Gui", "Widgets", "Network", "NetworkAuth", "OpenGL", "Xml", "Svg")

def digest(path):
    if not 0 < checked(path).st_size <= 120_000_000:
        raise ValueError("Unexpected binary size")
    pe_x64(path)
    return hashlib.sha256(path.read_bytes()).hexdigest()

def check_data_root():
    # A shipped catalog is optional. No pre-seeded preferences, credentials,
    # account identifiers, saved sessions or instances are accepted here.
    root = STAGE / "UserData"
    if not any(root.iterdir()):
        return
    if {entry.name for entry in root.iterdir()} != {"translations"}:
        raise RuntimeError("Unexpected portable data")
    folder = root / "translations"
    checked(folder, directory=True)
    evidence = ROOT / "qa/deep-freeze/PrepLanguage.inc"
    checked(evidence)
    pins = dict(re.findall(r'copyCatalogFile\(QStringLiteral\("([a-z0-9._]+)"\), QByteArrayLiteral\("([a-f0-9]{64})"\)\)',
                           evidence.read_text(encoding="utf-8-sig")))
    if set(pins) != {"mmc_ru.qm", "index_v2.json"} or {f.name for f in folder.iterdir()} != set(pins):
        raise RuntimeError("Expected the two pinned offline catalog files")
    for name, sha in pins.items():
        path = folder / name
        if not 0 < checked(path).st_size <= 2 * 1024 * 1024 or hashlib.sha256(path.read_bytes()).hexdigest() != sha:
            raise RuntimeError("Unreviewed translation")

def verify(expected):
    for directory in (BUILD, QA, STAGE, STAGE / "UserData", SDK):
        checked(directory, directory=True)
    check_data_root()
    app = (ROOT / "launcher/Application.cpp").read_text(encoding="utf-8-sig")
    ctor = app.split("Application::Application(int& argc, char** argv)", 1)[1]
    guard = ctor.index("if ((!m_serverToJoin.isEmpty() || !m_worldToJoin.isEmpty()")
    if not (ctor.index('m_worldToJoin = parser.value("world");') < guard
            < ctor.index("m_instanceIdToLaunch.isEmpty()", guard)
            < ctor.index(EXPECTED.decode("ascii"))
            < ctor.index("m_status = Application::Failed;", guard)
            < ctor.index("return;", guard)
            < ctor.index("QString origcwdPath = QDir::currentPath();")):
        raise RuntimeError("Unexpected command-line parser behavior")
    if digest(STAGE / APP) != expected or digest(BUILD / "msvc-x64" / APP) != expected:
        raise RuntimeError("Executable does not match approved build")
    payload = {APP: (STAGE / APP, expected)}
    for module in QT:
        name = f"Qt6{module}.dll"
        stage_hash = digest(STAGE / name)
        if stage_hash != digest(SDK / "bin" / name):
            raise RuntimeError(f"Unverified Qt module: {module}")
        payload[name] = (STAGE / name, stage_hash)
    plugin = SDK / "plugins/platforms/qoffscreen.dll"
    payload["plugins/platforms/qoffscreen.dll"] = (plugin, digest(plugin))
    return payload

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sha256", required=True, help="Reviewed candidate PE SHA-256")
    parser.add_argument("--run", action="store_true", help="Run the sole fixed negative test after approval")
    args = parser.parse_args()
    if sys.platform != "win32" or not re.fullmatch(r"[a-f0-9]{64}", args.sha256):
        parser.error("Windows x64 and a lowercase approved PE digest required")
    files = verify(args.sha256)
    if not args.run:
        print("PASS preflight: approved PE, SDK Qt imports, parser ordering and isolated data policy; no invocation")
        return
    work = QA / ("negative-" + secrets.token_hex(16))
    work.mkdir()
    for folder in ("plugins", "plugins/platforms", "UserData", "cwd"):
        (work / folder).mkdir()
    for name, (source, sha) in files.items():
        dest = work / name
        with dest.open("xb") as out:
            out.write(source.read_bytes())
        if digest(dest) != sha:
            raise RuntimeError("Copy verification failed")
    with (work / "qt.conf").open("xb") as config:
        config.write(b"[Paths]\nPrefix=.\nPlugins=plugins\n")
    env = clean_environment(work, work / "plugins", "deep-freeze")
    env.pop("DEEP_FREEZE_QA_THEME", None)
    if env.get("QT_QPA_PLATFORM") != "offscreen":
        raise RuntimeError("Expected offscreen plugin")
    before = {p.relative_to(work).as_posix() for p in work.rglob("*")}
    result = subprocess.run([work / APP, "--world", "SyntheticQA"], cwd=work / "cwd", env=env,
                            input=b"", stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                            timeout=12, creationflags=subprocess.CREATE_NO_WINDOW)
    if result.returncode != 1 or EXPECTED not in result.stderr.splitlines():
        raise RuntimeError(f"Expected parser rejection not observed; code {result.returncode}")
    after = {p.relative_to(work).as_posix() for p in work.rglob("*")}
    if before != after or any((work / "UserData").iterdir()):
        raise RuntimeError("Unexpected writes in test directory")
    if any(digest(work / name) != sha for name, (_, sha) in files.items()):
        raise RuntimeError("Unexpected executable or dependency change")
    print("PASS: staged binary refused --world SyntheticQA without --launch (exit 1, exact stderr); UserData empty")
    print(f"PE SHA-256 {args.sha256}")

if __name__ == "__main__":
    main()

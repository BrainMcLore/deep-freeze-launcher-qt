#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Read-only independent PE/import/manifest audit. Never starts an executable."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import struct

from run_offscreen import (EXE, QA, ROOT, audited, checked, relative_to_qa,
                           verify_native_dpapi_mode, verify_device_stage, verify_pack_seed_stage)

KNOWN_QT = {
    "qt6core.dll", "qt6widgets.dll", "qt6gui.dll", "qt6test.dll", "qt6xml.dll",
    "qt6svg.dll", "qt6opengl.dll", "qt6network.dll", "qt6networkauth.dll",
    "qt6concurrent.dll", "qt6dbus.dll",
}
CANDIDATE_DATA = ROOT / "build-private"
SDK = CANDIDATE_DATA / "qt-6112-msvc2022_64"
DEPS = CANDIDATE_DATA / "deps" / "x64-windows" / "bin"
BUILD = CANDIDATE_DATA / "msvc-x64"
QA_MARKERS = [
    b"Refusing to run Qt QA outside a new private offscreen run directory",
    "QA: external requests disabled".encode("utf-16-le"),
    b"Qt QA failed:",
    b"main-select; status; lock;",
]
WINDOWS_SYSTEM = re.compile(r"[a-z0-9._-]{1,85}\.dll")


def sha(path):
    checked(path)
    dig = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 512), b""):
            dig.update(chunk)
    return dig.hexdigest()


def imports(path):
    raw = path.read_bytes()
    pe, = struct.unpack_from("<I", raw, 60)
    count, = struct.unpack_from("<H", raw, pe + 6)
    opt_size, = struct.unpack_from("<H", raw, pe + 20)
    opt = pe + 24
    if not 1 <= count <= 96 or opt_size < 112 or opt + opt_size + count * 40 > len(raw):
        raise ValueError(f"Invalid PE table: {path.name}")
    section = opt + opt_size
    sections = [struct.unpack_from("<4I", raw, section + 40 * i + 8) for i in range(count)]

    def file_offset(rva, size):
        if not rva or not size:
            raise ValueError("Null PE RVA")
        for virtual, address, actual, pointer in sections:
            if address <= rva and rva - address + size <= min(actual, max(actual, virtual)):
                off = pointer + (rva - address)
                if off + size <= len(raw):
                    return off
        raise ValueError("Out-of-range PE RVA")

    def cstring(rva):
        start = file_offset(rva, 1)
        end = raw.find(b"\0", start, start + 90)
        if end < 0:
            raise ValueError("Unterminated DLL import")
        value = raw[start:end].decode("ascii").lower()
        if not WINDOWS_SYSTEM.fullmatch(value):
            raise ValueError("Non-bare DLL import")
        return value

    def lookup(directory, span, name_slot, delay=False):
        if opt + 112 + 8 * directory + 8 > section:
            return set()
        rva, real_size = struct.unpack_from("<II", raw, opt + 112 + 8 * directory)
        if not rva and not real_size:
            return set()
        if not (span <= real_size <= span * 256):
            raise ValueError("Unexpected PE import table size")
        result = set()
        for row in range(min(256, real_size // span + 1)):
            off = file_offset(rva + row * span, span)
            fields = struct.unpack_from(f"<{span // 4}I", raw, off)
            if not any(fields):
                return result
            if delay and fields[0] != 1:
                raise ValueError("Unexpected legacy delay import descriptor")
            result.add(cstring(fields[name_slot]))
        raise ValueError("No PE import terminator")

    return (lookup(1, 20, 3) | lookup(13, 32, 1, True), raw if path.name == EXE else b"")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage")
    parser.add_argument("manifest")
    parser.add_argument("--extended", action="store_true")
    parser.add_argument("--accounts", action="store_true")
    parser.add_argument("--protected-storage", action="store_true")
    parser.add_argument("--native-dpapi", action="store_true", help="Opt in to real same-user DPAPI on synthetic scratch data")
    parser.add_argument("--pack-seed", action="store_true", help="Require the synthetic first-run seed PE, without shipped pack data")
    parser.add_argument("--device-only", action="store_true", help="Require the independently reviewed device-only QA target")
    parser.add_argument("--forbid-public-client-id-sha256", help="Approved production ID digest, which must be absent from QA")
    args = parser.parse_args()
    if args.device_only and not (args.accounts and args.forbid_public_client_id_sha256):
        parser.error("--device-only requires --accounts and --forbid-public-client-id-sha256")
    if args.forbid_public_client_id_sha256 and not args.device_only:
        parser.error("--forbid-public-client-id-sha256 requires --device-only")
    if args.protected_storage and not args.accounts:
        parser.error("--protected-storage requires --accounts")
    if args.native_dpapi and not (args.protected_storage and args.accounts):
        parser.error("--native-dpapi requires --protected-storage and --accounts")
    checked(CANDIDATE_DATA, directory=True)
    checked(QA, directory=True)
    stage, manifest = (relative_to_qa(x) for x in (args.stage, args.manifest))
    plugins = audited(stage, manifest)
    verify_device_stage(stage, args.device_only, args.forbid_public_client_id_sha256)
    verify_pack_seed_stage(stage, args.pack_seed)
    values = json.loads(manifest.read_text(encoding="utf-8-sig"))
    config = stage / "qt.conf"
    if config.read_text(encoding="utf-8").splitlines() != ["[Paths]", "Prefix = .", "Plugins = plugins"]:
        raise ValueError("Unapproved Qt loader configuration")
    provided = {p.lower() for p in values if "/" not in p and p.lower().endswith(".dll")}
    all_imports = set()
    binaries = 0
    systems = set()
    origin = {}
    closure = {}
    sysdir = Path(os.environ["SystemRoot"]).resolve(strict=True) / "System32"
    for rel, wanted in values.items():
        path = stage / rel
        if rel == EXE:
            source = BUILD / EXE
        elif rel == "plugins/platforms/qoffscreen.dll" and path.parent.parent == plugins:
            source = SDK / rel
        elif "/" not in rel and rel.lower() in KNOWN_QT:
            source = SDK / "bin" / rel
        elif "/" not in rel and path.suffix == ".dll":
            source = DEPS / rel
        elif rel == "qt.conf":
            continue
        else:
            raise ValueError(f"Not an approved QA runtime file: {rel}")
        if sha(source) != wanted:
            raise ValueError(f"Stage differs from approved local binary source: {rel}")
        origin[rel] = ("QA target" if rel == EXE else "pinned Qt SDK" if SDK in source.parents else "locked vcpkg")
        names, exe = imports(path)
        closure[rel] = names
        if rel == EXE and not all(s in exe for s in QA_MARKERS):
            raise ValueError("QA executable does not contain its separate startup, deny manager and assertions")
        if rel == EXE:
            verify_native_dpapi_mode(exe, args.native_dpapi)
            if args.native_dpapi and ("crypt32.dll" not in names
                    or not all(symbol in exe for symbol in (b"CryptProtectData", b"CryptUnprotectData"))):
                raise ValueError("Native DPAPI QA executable lacks its expected Windows imports")
        if rel == EXE and args.accounts:
            description = "Microsoft sign-in is unavailable:"
            markers = (b"entry; no-client; no-flow; ownership-negative;",
                       b"--profile missing value did not fail", b"no-client launch did not fail before mutating runtime",
                       b"declining sign-in did not abort instead of demo", b"account-storage")
            if not (description.encode("ascii") in exe or description.encode("utf-16-le") in exe) \
                    or not all(mark in exe for mark in markers):
                raise ValueError("This executable does not contain the approved Accounts/no-client QA paths")
        if rel == EXE and args.protected_storage:
            markers = ("Protected account storage is unavailable.", "blank-namespace-rejected;",
                       "fake-codec-only;", "QSaveFile-rollback")
            if not all(mark.encode("ascii") in exe or mark.encode("utf-16-le") in exe for mark in markers):
                raise ValueError("This executable does not contain synthetic protected-store and UI QA paths")
        if rel == EXE and args.extended:
            markers = (b"FTB QA settings bytes were substituted", b"Qt QA failed: language ",
                       b"empty; no-autoselect; wizard-ru;", b"grid-list; group; mods; themes;",
                       b"FTBA confinement did not reject synthetic outside path",
                       "../../must-not-be-opened".encode("utf-16-le"))
            if not all(mark in exe for mark in markers):
                raise ValueError("This executable does not contain both approved extended QA paths")
        for name in names - provided:
            if name.startswith(("api-ms-win-", "ext-ms-win-")):
                systems.add(name)
            elif name.startswith("qt6") or not (sysdir / name).is_file():
                raise ValueError(f"Dependency is missing from approved local stage: {name}")
            else:
                systems.add(name)
        all_imports.update(names)
        binaries += 1
    if args.device_only and ("qt6networkauth.dll" in all_imports or "qt6networkauth.dll" in provided):
        raise ValueError("Device-only QA retained the legacy Qt NetworkAuth runtime")
    reachable = {"deep-freeze-qt-qa.exe", "plugins/platforms/qoffscreen.dll"}
    while True:
        follow = {dll for entry in reachable for dll in closure[entry] if dll in provided}
        next_paths = reachable | {path for path in closure if path.lower() in follow}
        if next_paths == reachable:
            break
        reachable = next_paths
    if reachable != set(closure):
        raise ValueError("Unneeded staged executable library")
    official = {}
    if args.extended:
        catalog = CANDIDATE_DATA / "ru-local"
        checked(catalog, directory=True)
        for name, wanted in {
            "index_v2.json": "8cc83b6917e6f156bb18408087e7dddef69a7f5c9728d2719633467665dc3a8d",
            "mmc_ru.qm": "c04a22abcb677c17167c9e57ad8e4e76796b8f293693a6d055d437da8512c252",
        }.items():
            f = catalog / name
            if checked(f).st_size > 2_000_000 or sha(f) != wanted:
                raise ValueError("Pinned official RU test input differs")
            official[name] = wanted
    print(json.dumps({"qa_exe_sha256": values[EXE], "manifest_sha256": sha(manifest),
                      "binaries_x64": binaries, "imports": len(all_imports), "system_imports": len(systems),
                      "provenance": origin, "pinned_locale_test_inputs": official,
                      "native_dpapi_opt_in_pe": args.native_dpapi, "runtime_verified": False}, indent=2))


if __name__ == "__main__":
    main()

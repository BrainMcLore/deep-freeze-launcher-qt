#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""After approval, verify a private QA stage and run exactly one offscreen candidate."""
import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import stat
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
QA = ROOT / "build-private" / "qa"
EXE = "deep-freeze-qt-qa.exe"
NATIVE_DPAPI_EVIDENCE = (b"native-dpapi-same-user; synthetic-only; roundtrip; tamper-rejected; "
                         b"future-rejected; account-schema-fail-closed; legacy-unchanged\n")
NATIVE_DPAPI_MARKER_TEXT = ("native-dpapi-same-user;", "native-dpapi.ok")
PACK_SEED_NAME = "pack-seed.ok"
PACK_SEED_PREFIX = b"pack-seed-synthetic-v1:"
PACK_SEED_EVIDENCE = (PACK_SEED_PREFIX + b" activation; native-discovery; no-overwrite; no-reinstall; hashes; "
                       b"strict-budget; windows-reparse\n")


def native_dpapi_markers(raw):
    return tuple(any(mark.encode(encoding) in raw for encoding in ("ascii", "utf-16-le"))
                 for mark in NATIVE_DPAPI_MARKER_TEXT)


def verify_native_dpapi_mode(raw, enabled):
    if native_dpapi_markers(raw) != (enabled,) * len(NATIVE_DPAPI_MARKER_TEXT):
        raise ValueError("Native DPAPI QA mode must match the explicit opt-in and both PE markers")

def checked(path, directory=False):
    st = path.lstat()
    if (getattr(st, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT
            or path.resolve(strict=True) != path
            or not (stat.S_ISDIR(st.st_mode) if directory else stat.S_ISREG(st.st_mode) and st.st_nlink == 1)):
        raise ValueError("Unexpected link/reparse point/type in QA path")
    return st

def pe_x64(path):
    with path.open("rb") as f:
        dos = f.read(64)
        if len(dos) != 64 or dos[:2] != b"MZ":
            raise ValueError("Not a PE")
        offset, = struct.unpack_from("<I", dos, 60)
        if offset < 64 or offset > 1024 * 1024:
            raise ValueError("Invalid PE header location")
        f.seek(offset)
        pe = f.read(26)
    if len(pe) != 26 or pe[:6] != b"PE\0\0\x64\x86" or pe[24:] != b"\x0b\x02":
        raise ValueError("Not Windows x64 PE32+")

def audited(stage, manifest):
    if checked(manifest).st_size > 1_000_000:
        raise ValueError("Manifest byte limit")
    expected = json.loads(manifest.read_text(encoding="utf-8-sig"))
    if not isinstance(expected, dict) or not 1 <= len(expected) <= 300:
        raise ValueError("Expected relative path -> SHA-256 manifest")
    files = {}
    seen = set()
    dirs = [stage]
    total = 0
    while dirs:
        current = dirs.pop()
        checked(current, directory=True)
        for file in current.iterdir():
            st = file.lstat()
            # Before descending, reject every Windows reparse flag (incl. junctions).
            if getattr(st, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
                raise ValueError("Reparse point in QA stage")
            name = file.relative_to(stage).as_posix()
            if (not re.fullmatch(r"[a-zA-Z0-9._/-]{1,160}", name) or name.lower() in seen
                    or any(p.startswith(".") or p.endswith(".") for p in name.split("/"))):
                raise ValueError("Ambiguous QA stage name")
            seen.add(name.lower())
            if len(seen) > 400:
                raise ValueError("QA stage item limit")
            if stat.S_ISDIR(st.st_mode):
                dirs.append(file)
                continue
            checked(file)
            if name != EXE and name != "qt.conf" and file.suffix.lower() not in {".dll", ".qm"}:
                raise ValueError("Unexpected QA stage file")
            total += st.st_size
            if st.st_size > 120_000_000 or total > 600_000_000:
                raise ValueError("QA stage bytes limit")
            if file.suffix.lower() in (".dll", ".exe"):
                pe_x64(file)
            digest = hashlib.sha256()
            with file.open("rb") as data:
                for chunk in iter(lambda: data.read(256 * 1024), b""):
                    digest.update(chunk)
            files[name] = digest.hexdigest()
    if files != expected:
        raise ValueError("QA stage manifest mismatch")
    plugins = [key for key in files if key.endswith("/platforms/qoffscreen.dll")]
    if EXE not in files or "Qt6Test.dll" not in files or len(plugins) != 1:
        raise ValueError("Missing distinct QA x64 executable/test DLL/offscreen plugin")
    return (stage / plugins[0]).parent.parent


PROVIDER_INPUTS = frozenset({
    "Launcher_MSA_CLIENT_ID", "Launcher_CURSEFORGE_API_KEY", "Launcher_IMGUR_CLIENT_ID",
    "Launcher_BUILD_ARTIFACT", "Launcher_UPDATER_GITHUB_REPO", "Launcher_NEWS_RSS_URL",
    "Launcher_NEWS_OPEN_URL", "Launcher_TRANSLATION_FILES_URL", "Launcher_LOGIN_CALLBACK_URL",
})
PUBLIC_INPUT = "Launcher_MSA_CLIENT_ID"
PUBLIC_OPT_IN = "DEEP_FREEZE_SHIP_PUBLIC_MSA_ID"
DEVICE_ONLY_MARKER = b"device-modal-cancel-before-auth;"
PUBLIC_UUID = re.compile(r"[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}")
ASCII_UUID = re.compile(rb"[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}")
WIDE_UUID = re.compile(b"-\x00".join(rb"(?:[0-9a-fA-F]\x00){" + str(n).encode("ascii") + b"}"
                                      for n in (8, 4, 4, 4, 12)))


def provider_cache_state(cache_text, expected_sha=None, require_explicit_off=False):
    """Fail closed, never expose any configured provider string in the result/error."""
    recognized = {}
    for match in re.finditer(r"^([A-Za-z0-9_]+):([A-Za-z]+)=([^\r\n]*)$", cache_text, re.M):
        key, kind, value = match.groups()
        if key not in PROVIDER_INPUTS and key != PUBLIC_OPT_IN:
            continue
        if key in recognized or kind != ("BOOL" if key == PUBLIC_OPT_IN else "STRING"):
            raise ValueError("Invalid or duplicate provider configuration field")
        recognized[key] = value
    if PROVIDER_INPUTS - recognized.keys():
        raise ValueError("Explicit provider/feed field missing from configuration proof")
    if any(recognized[key] for key in PROVIDER_INPUTS - {PUBLIC_INPUT}):
        raise ValueError("An unrelated or credential-bearing provider field is nonempty")
    supplied = recognized[PUBLIC_INPUT]
    if not expected_sha:
        if supplied or recognized.get(PUBLIC_OPT_IN, "OFF") != "OFF" \
                or (require_explicit_off and PUBLIC_OPT_IN not in recognized):
            raise ValueError("A no-public-ID build must explicitly disable the public ID option")
        return len(PROVIDER_INPUTS)
    if not re.fullmatch(r"[a-f0-9]{64}", expected_sha) or not PUBLIC_UUID.fullmatch(supplied) \
            or not supplied.strip("0-") or recognized.get(PUBLIC_OPT_IN) != "ON":
        raise ValueError("Invalid or absent approved canonical public ID opt-in")
    if hashlib.sha256(supplied.encode("ascii")).hexdigest() != expected_sha:
        raise ValueError("Approved public ID digest does not match the build configuration")
    return len(PROVIDER_INPUTS) - 1


def verify_cache_file(cache, expected_sha=None, require_explicit_off=False):
    checked(cache.parent, directory=True)
    if not 0 < checked(cache).st_size <= 2_000_000:
        raise ValueError("Invalid provider configuration proof length")
    return provider_cache_state(cache.read_text(encoding="utf-8-sig"), expected_sha, require_explicit_off)


def binary_has_public_id(raw, digest):
    if not isinstance(digest, str) or not re.fullmatch(r"[a-f0-9]{64}", digest):
        raise ValueError("Expect a digest, never the raw public ID")
    for pattern, encoding in ((ASCII_UUID, "ascii"), (WIDE_UUID, "utf-16-le")):
        for match in pattern.finditer(raw):
            shape = match[0].decode(encoding).lower()
            if hashlib.sha256(shape.encode("ascii")).hexdigest() == digest:
                return True
    return False


def verify_device_stage(stage, enabled, forbid_digest):
    raw = (stage / EXE).read_bytes()  # audited() already bounded and hashed the stage.
    if (DEVICE_ONLY_MARKER in raw) != bool(enabled):
        raise ValueError("Device-only QA requires its explicit stage opt-in and matching PE marker")
    if not enabled:
        if forbid_digest is not None:
            raise ValueError("A forbidden ID digest is scoped only to device-only QA")
        return
    if binary_has_public_id(raw, forbid_digest):
        raise ValueError("Production public ID must never enter the QA PE")
    verify_cache_file(QA / (stage.name + "-config") / "CMakeCache.txt", require_explicit_off=True)


def verify_pack_seed_stage(stage, enabled):
    # Stage member names, sizes and hashes have already been verified.
    raw = (stage / EXE).read_bytes()
    proof_presence = (PACK_SEED_PREFIX in raw, PACK_SEED_NAME.encode("utf-16-le") in raw)
    if proof_presence != (enabled,) * 2:
        raise ValueError("Pack-seed QA requires explicit scope and both PE markers")
    if not enabled:
        return
    if (stage / "pack6").exists() or (stage / "UserData").exists():
        raise ValueError("Live pack content must never be present in a QA stage")
    cache = QA / (stage.name + "-config") / "CMakeCache.txt"
    verify_cache_file(cache, require_explicit_off=True)
    contents = cache.read_text(encoding="utf-8-sig")
    if (re.findall(r"^Launcher_DEEP_FREEZE_PACK_SHA256:([^=\r\n]*)=([^\r\n]*)$", contents, re.M) != [("STRING", "")]
            or re.findall(r"^DEEP_FREEZE_QA_PACK_SEED:([^=\r\n]*)=([^\r\n]*)$", contents, re.M) != [("BOOL", "ON")]):
        raise ValueError("Pack-seed QA requires an empty production digest and explicit QA enablement")


def relative_to_qa(arg):
    if (not re.fullmatch(r"[a-zA-Z0-9._-]{1,80}", arg)
            or arg.startswith(".") or arg.endswith(".")):
        raise ValueError("Use simple QA stage and manifest directory entries")
    return QA / arg

def clean_environment(stage, plugin_dir, theme):
    homes = QA / ("env-" + secrets.token_hex(16))
    homes.mkdir()
    temp = homes / "Temp"
    roaming = homes / "Roaming"
    local = homes / "Local"
    for folder in (temp, roaming, local):
        folder.mkdir()
    sysroot = Path(os.environ["SystemRoot"]).resolve(strict=True)
    env = {
        "SystemRoot": str(sysroot), "WINDIR": str(sysroot),
        "SystemDrive": sysroot.drive,
        "PATH": os.pathsep.join(map(str, (stage, sysroot / "System32"))),
        "TEMP": str(temp), "TMP": str(temp), "HOME": str(homes),
        "USERPROFILE": str(homes), "APPDATA": str(roaming), "LOCALAPPDATA": str(local),
        "HOMEDRIVE": homes.drive, "HOMEPATH": str(homes)[len(homes.drive):],
        "QT_PLUGIN_PATH": str(plugin_dir),
        "QT_QPA_PLATFORM_PLUGIN_PATH": str(plugin_dir / "platforms"),
        "QT_QPA_PLATFORM": "offscreen", "QT_SCALE_FACTOR": "1",
        "QT_LOGGING_RULES": "*.debug=false;*.info=false",
        "QT_FORCE_STDERR_LOGGING": "1",
        "DEEP_FREEZE_QA_THEME": theme,
    }
    # This is environment hygiene, not a Windows sandbox. The QA alternative
    # startup additionally skips QStandardPaths/migration/IPC and denies QNAM.
    return env

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage", help="QA stage folder name within build-private/qa")
    parser.add_argument("manifest", help="Reviewed JSON SHA-256 manifest filename in build-private/qa")
    parser.add_argument("--theme", choices=("deep-freeze",), default="deep-freeze")
    parser.add_argument("--extended", action="store_true", help="Require the separately approved FTB/action checks")
    parser.add_argument("--accounts", action="store_true", help="Require the separately approved Accounts/entry checks")
    parser.add_argument("--protected-storage", action="store_true", help="Require synthetic protected-file and blocked UI checks")
    parser.add_argument("--native-dpapi", action="store_true", help="Opt in to real same-user DPAPI on synthetic scratch data")
    parser.add_argument("--pack-seed", action="store_true", help="Require exact synthetic first-run installation evidence")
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
    if sys.platform != "win32" or sys.version_info < (3, 10):
        parser.error("Windows and Python 3.10+ required")
    checked(ROOT / "build-private", directory=True)
    checked(QA, directory=True)
    stage, manifest = (relative_to_qa(x) for x in (args.stage, args.manifest))
    if not stage.name.startswith("stage-") or not manifest.name.endswith(".json"):
        parser.error("Expected stage-* and a separately stored reviewed *.json")
    plugin_dir = audited(stage, manifest)
    # A native-DPAPI shadow binary cannot run silently through the fake-codec path.
    verify_native_dpapi_mode((stage / EXE).read_bytes(), args.native_dpapi)
    verify_device_stage(stage, args.device_only, args.forbid_public_client_id_sha256)
    verify_pack_seed_stage(stage, args.pack_seed)
    run = QA / ("run-" + secrets.token_hex(16))
    run.mkdir()
    env = clean_environment(stage, plugin_dir, args.theme)
    # No shell, optional CLI, portable marker, user path, debugger, launcher
    # alias, standard input, package download or inherited environment.
    # Restrict the child to inherited no-pop-up error mode even on an
    # unexpected abort. This only changes this private runner process and
    # its child, never the user's Windows settings or other applications.
    kernel32 = ctypes.WinDLL("kernel32.dll", use_last_error=True)
    get_mode = kernel32.GetErrorMode
    get_mode.restype = ctypes.c_uint
    set_mode = kernel32.SetErrorMode
    set_mode.argtypes = [ctypes.c_uint]
    set_mode.restype = ctypes.c_uint
    previous = get_mode()
    set_mode(previous | 0x0001 | 0x0002 | 0x8000)
    try:
        proc = subprocess.run([stage / EXE], cwd=run, env=env, input=b"",
                              creationflags=subprocess.CREATE_NO_WINDOW,
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=45)
    finally:
        set_mode(previous)
    for line in proc.stderr.splitlines():
        if match := re.search(rb"Qt QA (?:viewport: want=[0-9]+x[0-9]+ actual=[0-9]+x[0-9]+ minimum=-?[0-9]+x-?[0-9]+|availableScreen: [0-9]+x[0-9]+|hint: deepFreeze[A-Za-z]+ -?[0-9]+x-?[0-9]+)$", line):
            print(match[0].decode("ascii"))
    if proc.returncode:
        reason = "no QA assertion recorded"
        reasons = {
            b"Refusing to run Qt QA outside a new private offscreen run directory": "startup/cwd guard",
            b"Refusing to run Qt QA without isolated home and temp": "private home/temp guard",
            b"Invalid QA theme or synthetic fixture root": "missing theme or generated fixtures",
            b'Could not find the Qt platform plugin "offscreen"': "missing offscreen plugin",
            b'Could not load the Qt platform plugin "offscreen"': "offscreen plugin load failed",
        }
        for line in proc.stderr.splitlines():
            for clue, label in reasons.items():
                if clue in line:
                    reason = label
            if match := re.search(rb"Qt QA failed: ([A-Za-z0-9 ._:;,+/-]{1,140})$", line):
                reason = match[1].decode("ascii")
        raise RuntimeError(f"Native QA returned {proc.returncode}: {reason} ({run.relative_to(ROOT).as_posix()})")

    evidence = ["smoke.ok", "compact.txt", "main-compact.png", "main-1200x800.png", "mods-1200x800.png"]
    if args.extended:
        evidence.extend(("extended.ok", "language.ok"))
    if args.accounts:
        evidence.extend(("accounts.ok", "accounts-no-client.png"))
    if args.protected_storage:
        evidence.extend(("protected-store.ok", "protected-ui.ok", "accounts-storage-blocked.png"))
    for name in evidence:
        artifact = run / name
        if not 0 < checked(artifact).st_size <= 8_000_000:
            raise RuntimeError("Missing or oversized local smoke evidence")
    if args.device_only:
        proof = run / "accounts.ok"
        if DEVICE_ONLY_MARKER not in proof.read_bytes():
            raise RuntimeError("The synthetic pre-auth device dialog did not produce its fixed evidence marker")
        print("PASS direct device dialog, canceled before authentication; no production public ID in QA")
    if args.native_dpapi:
        proof = run / "native-dpapi.ok"
        if checked(proof).st_size != len(NATIVE_DPAPI_EVIDENCE) or proof.read_bytes() != NATIVE_DPAPI_EVIDENCE:
            raise RuntimeError("Native DPAPI QA result marker did not exactly match its fixed synthetic scope")
        print("PASS native Windows DPAPI: synthetic same-user only; never an account sign-in")
    if args.pack_seed:
        proof = run / PACK_SEED_NAME
        if checked(proof).st_size != len(PACK_SEED_EVIDENCE) or proof.read_bytes() != PACK_SEED_EVIDENCE:
            raise RuntimeError("Pack-seed QA proof did not exactly match the synthetic scope")
        print("PASS synthetic first-run preinstall: native instance discovery, no overwrite or reinstall, file-bounds and reparse")
    print(f"PASS offscreen synthetic interactions: {run.relative_to(ROOT).as_posix()}")
    match = re.fullmatch(r"(yes|no) [0-9]+x[0-9]+ minimum -?[0-9]+x-?[0-9]+\n", (run / "compact.txt").read_text(encoding="ascii"))
    if not match or match[1] != "yes":
        print("RED compact 800x600; do not mark the visual gate complete")
        sys.exit(2)

if __name__ == "__main__":
    main()

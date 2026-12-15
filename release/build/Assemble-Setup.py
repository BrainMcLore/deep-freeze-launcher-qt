#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Assemble the private Windows Qt setup layout; never start an executable."""

import argparse
import hashlib
import json
import mmap
import os
from pathlib import Path
import re
import stat
import struct
import sys
import tempfile

HEX = re.compile(r"[0-9a-f]{64}\Z")
VERSION = re.compile(r"(?:0|[1-9][0-9]{0,5})(?:\.(?:0|[1-9][0-9]{0,5})){2,3}\Z")
PATH = re.compile(r"[A-Za-z0-9][A-Za-z0-9_.-]*(?:/[A-Za-z0-9][A-Za-z0-9_.-]*){0,3}\Z")
DEVICE = re.compile(r"(?:con|prn|aux|nul|com[0-9]|lpt[0-9])(?:\.|$)", re.I)
MAX_FILES = 512
MAX_FILE = 256 * 1024**2
MAX_TOTAL = 384 * 1024**2
MAX_MANIFEST = 128 * 1024
REPARSE = 0x400
QT_SETUP = {"bin/Qt6Core.dll": "Qt6Core.dll", "bin/Qt6Gui.dll": "Qt6Gui.dll",
            "bin/Qt6Widgets.dll": "Qt6Widgets.dll", "plugins/platforms/qwindows.dll": "platforms/qwindows.dll"}
QT_APP = frozenset({"Qt6Core.dll", "Qt6Gui.dll", "Qt6Widgets.dll", "Qt6Network.dll",
                    "Qt6OpenGL.dll", "Qt6Svg.dll", "Qt6Xml.dll"})
QT_MIN = frozenset(QT_SETUP.values()) - {"platforms/qwindows.dll"}
APP_EXE = {"deepfreeze.exe", "deepfreeze_filelink.exe"}
JARS = {"jars/JavaCheck.jar", "jars/NewLaunch.jar", "jars/NewLaunchLegacy.jar"}
PLUGINS = {
    "platforms/qwindows.dll", "iconengines/qsvgicon.dll", "styles/qmodernwindowsstyle.dll",
    "imageformats/qgif.dll", "imageformats/qicns.dll", "imageformats/qico.dll", "imageformats/qjpeg.dll",
    "imageformats/qsvg.dll", "imageformats/qtga.dll", "imageformats/qtiff.dll", "imageformats/qwbmp.dll",
    "imageformats/qwebp.dll", "tls/qcertonlybackend.dll", "tls/qschannelbackend.dll",
}
LEGAL_REQUIRED = {"LICENSE", "COPYING.md", "NOTICES.md"}
LEGAL_ROOT = LEGAL_REQUIRED | {"NOTICE-FILES.sha256"}
CONFIG = b"[Paths]\nPrefix=.\nPlugins=.\n"
KNOWN_RUNTIME = {
    "advapi32.dll", "authz.dll", "bcrypt.dll", "cabinet.dll", "combase.dll", "comctl32.dll", "comdlg32.dll", "coremessaging.dll",
    "crypt32.dll", "cryptbase.dll", "cryptsp.dll", "cryptui.dll", "d2d1.dll", "d3d9.dll", "d3d11.dll", "d3d12.dll",
    "d3dcompiler_47.dll", "dbghelp.dll", "dcomp.dll", "dnsapi.dll", "dwrite.dll", "dwmapi.dll", "dxcore.dll", "dxgi.dll",
    "gdi32.dll", "gdi32full.dll", "icuuc.dll", "imagehlp.dll", "imm32.dll", "iphlpapi.dll", "kernel32.dll", "kernelbase.dll",
    "mpr.dll", "msimg32.dll", "msvcrt.dll", "mswsock.dll", "ncrypt.dll", "netapi32.dll", "normaliz.dll", "ntdll.dll",
    "ole32.dll", "oleacc.dll", "oleaut32.dll", "opengl32.dll", "powrprof.dll", "propsys.dll", "psapi.dll",
    "rpcrt4.dll", "secur32.dll", "setupapi.dll", "shcore.dll", "shell32.dll", "shlwapi.dll", "sspicli.dll", "synchronization.dll",
    "ucrtbase.dll", "uiautomationcore.dll", "user32.dll", "userenv.dll", "usp10.dll", "uxtheme.dll", "version.dll", "winhttp.dll",
    "wininet.dll", "winmm.dll", "winnsi.dll", "winspool.drv", "wintrust.dll", "ws2_32.dll", "wtsapi32.dll",
}
CRT = re.compile(r"(?:msvcp|vcruntime|concrt)140(?:_[a-z0-9_]+)?\.dll\Z")
APISET = re.compile(r"(?:api|ext)-ms-win-[a-z0-9-]+\.dll\Z")


class Rejected(ValueError):
    pass


def fail(message):
    raise Rejected(message)


def lowercase_sha(value):
    return isinstance(value, str) and HEX.fullmatch(value) is not None


def canonical(obj):
    return (json.dumps(obj, ensure_ascii=True, sort_keys=True, separators=(",", ":"), allow_nan=False) + "\n").encode("ascii")


def unique(pairs):
    out = {}
    for key, value in pairs:
        if key in out:
            fail("duplicate receipt key")
        out[key] = value
    return out


def path_ok(value):
    return (isinstance(value, str) and len(value) <= 110 and PATH.fullmatch(value)
            and all(not p.endswith(".") and not DEVICE.match(p) for p in value.split("/")))


def legal_path(path):
    if path in LEGAL_ROOT:
        return True
    if not path.startswith("LICENSES/"):
        return False
    return Path(path).suffix.lower() not in {".exe", ".dll", ".jar", ".pdb", ".zip", ".7z", ".msi", ".bat", ".cmd", ".ps1", ".py"}


def payload_path(path):
    return path in APP_EXE or path in QT_APP or path in JARS or path in PLUGINS or path in {
        "qt.conf", "qtlogging.ini"
    } or legal_path(path)


def rows(obj, required, path_policy):
    if (not isinstance(obj, dict) or set(obj) != required or type(obj.get("format")) is not int
            or obj["format"] != 1 or not isinstance(obj.get("files"), list)):
        fail("bad manifest envelope")
    items = obj["files"]
    if not 1 <= len(items) <= MAX_FILES:
        fail("manifest row count out of bounds")
    result = {}
    lower = set()
    for item in items:
        if not isinstance(item, dict) or set(item) != {"path", "size", "sha256"}:
            fail("bad manifest file row")
        path, size, sha = item["path"], item["size"], item["sha256"]
        if (not path_ok(path) or not path_policy(path) or path.lower() in lower or type(size) is not int
                or not 0 <= size <= MAX_FILE or not lowercase_sha(sha)):
            fail("manifest file path, size or digest rejected")
        lower.add(path.lower())
        result[path] = (size, sha)
    if sum(size for size, _ in result.values()) > MAX_TOTAL:
        fail("manifest payload size out of bounds")
    dirs = {}
    for path in result:
        for i in range(1, len(path.split("/"))):
            spelling = "/".join(path.split("/")[:i])
            name = spelling.lower()
            if name in lower or name in dirs and dirs[name] != spelling:
                fail("ambiguous directory spelling")
            dirs[name] = spelling
    return result


def blob_manifest(entries, version=None):
    obj = {"format": 1, "files": [{"path": p, "size": n, "sha256": sha} for p, (n, sha) in sorted(entries.items())]}
    if version is not None:
        obj["version"] = version
    data = canonical(obj)
    if len(data) > MAX_MANIFEST:
        fail("generated manifest too large")
    return data


def file_info(path):
    info = path.lstat()
    if stat.S_ISLNK(info.st_mode) or getattr(info, "st_file_attributes", 0) & REPARSE:
        fail("reparse point or symbolic link refused")
    return info


def normal_path(path):
    if not path.is_absolute():
        fail("all roots and filenames must be absolute")
    if any(p in {"..", "."} or p.endswith((" ", ".")) or ":" in p for p in path.parts[1:]):
        fail("noncanonical local path")
    if os.name == "nt" and (path.drive.startswith("\\") or not re.fullmatch(r"[A-Za-z]:", path.drive)):
        fail("use an ordinary Windows drive path")
    return path


def directory(path):
    path = normal_path(path)
    for check in reversed([path, *path.parents]):
        if not stat.S_ISDIR(file_info(check).st_mode):
            fail("source/destination parent is not an ordinary directory")
    return path


def regular(path, ceiling=MAX_FILE):
    info = file_info(path)
    if not stat.S_ISREG(info.st_mode) or info.st_nlink != 1 or not 0 <= info.st_size <= ceiling:
        fail("not an ordinary single-link bounded file")
    return info


def bounded_json(path, expected):
    if not lowercase_sha(expected):
        fail("expected lowercase SHA-256 pin")
    directory(path.parent)
    observed = regular(path, MAX_MANIFEST)
    with path.open("rb") as stream:
        raw = stream.read(MAX_MANIFEST + 1)
    if not raw or len(raw) != observed.st_size or hashlib.sha256(raw).hexdigest() != expected:
        fail("manifest SHA-256 does not match the reviewed pin")
    return json.loads(raw, object_pairs_hook=unique), raw


def named(root, relative, required=True):
    path = root
    for component in relative.split("/")[:-1]:
        path = path / component
        try:
            if not stat.S_ISDIR(file_info(path).st_mode):
                fail("non-directory at an approved source path")
        except FileNotFoundError:
            if required:
                raise
            return None
    path = path / relative.split("/")[-1]
    try:
        regular(path)
    except FileNotFoundError:
        if required:
            raise
        return None
    return path


def tree(root):
    pending = [root]
    files = set()
    dirs = set()
    while pending:
        for p in pending.pop().iterdir():
            name = p.relative_to(root).as_posix()
            observed = file_info(p)
            if stat.S_ISDIR(observed.st_mode):
                dirs.add(name)
                pending.append(p)
            elif stat.S_ISREG(observed.st_mode) and observed.st_nlink == 1:
                files.add(name)
            else:
                fail("tree contains an unapproved file type")
            if len(files) + len(dirs) > MAX_FILES * 4:
                fail("too many tree entries")
    return files, dirs


def exact_tree(root, files):
    allowed_dirs = {"/".join(p.split("/")[:i]) for p in files for i in range(1, len(p.split("/")))}
    actual_files, actual_dirs = tree(root)
    if set(files) != actual_files or actual_dirs != allowed_dirs:
        fail("tree has undeclared entries or missing files")


def separate(out, inputs):
    normal_path(out)
    directory(out.parent)
    for src in inputs:
        if src in {out, *out.parents} or out in src.parents:
            fail("output and input trees overlap")
    if os.path.lexists(out):
        fail("never replace an existing output")


class NewTree:
    def __init__(self, path):
        if os.name != "nt":
            fail("this assembler publishes only on Windows")
        directory(path.parent)
        if os.path.lexists(path):
            fail("never replace an existing output")
        self.final = path
        self.temp = Path(tempfile.mkdtemp(prefix=".deep-freeze-stage-", dir=path.parent))
        self.files = []
        self.dirs = []
        self.published = False

    def __enter__(self):
        return self

    def destination(self, relative):
        checked = relative[len("payload/"):] if relative.startswith("payload/") else relative
        if not path_ok(checked):
            fail("unsafe output filename")
        pieces = relative.split("/")
        parent = self.temp
        for name in pieces[:-1]:
            parent = parent / name
            if parent not in self.dirs:
                parent.mkdir()
                self.dirs.append(parent)
            elif not stat.S_ISDIR(file_info(parent).st_mode):
                fail("output parent changed")
        return parent / pieces[-1]

    def write(self, name, data):
        out = self.destination(name)
        with out.open("xb") as target:
            self.files.append(out)
            target.write(data)
        return len(data), hashlib.sha256(data).hexdigest()

    def copy(self, source, name, expected=None):
        out = self.destination(name)
        info = regular(source)
        if expected and expected[0] != info.st_size:
            fail("source size differs from receipt")
        h = hashlib.sha256()
        with source.open("rb") as src, out.open("xb") as target:
            self.files.append(out)
            left = info.st_size
            while left:
                chunk = src.read(min(left, 128 * 1024))
                if not chunk:
                    fail("source changed while copying")
                h.update(chunk)
                target.write(chunk)
                left -= len(chunk)
            if src.read(1):
                fail("source grew while copying")
        result = (info.st_size, h.hexdigest())
        if expected is not None and expected != result:
            fail("source SHA-256 differs from receipt")
        return result

    def commit(self):
        # Windows os.rename does not replace an existing destination.
        os.rename(self.temp, self.final)
        self.published = True

    def __exit__(self, *_):
        if not self.published:
            for path in reversed(self.files):
                try:
                    directory(path.parent)
                    path.unlink()
                except (OSError, Rejected):
                    pass
            for path in reversed([self.temp] + self.dirs):
                try:
                    file_info(path)
                    path.rmdir()
                except (OSError, Rejected):
                    pass

def pe_imports(path):
    if regular(path).st_size < 4096:
        fail("native release file is not a bounded AMD64 PE")
    with path.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
        if data[:2] != b"MZ":
            fail("native file does not have a DOS header")
        pe, = struct.unpack_from("<I", data, 60)
        if not 64 <= pe <= len(data) - 24 or data[pe:pe + 4] != b"PE\0\0":
            fail("invalid PE signature")
        machine, count = struct.unpack_from("<HH", data, pe + 4)
        width, = struct.unpack_from("<H", data, pe + 20)
        opt = pe + 24
        section = opt + width
        if machine != 0x8664 or width < 112 or not 1 <= count <= 96 or section + 40 * count > len(data):
            fail("native release is not an ordinary AMD64 PE")
        magic, = struct.unpack_from("<H", data, opt)
        if magic != 0x20B:
            fail("invalid PE32+ optional header")
        sections = [struct.unpack_from("<4I", data, section + 40*i + 8) for i in range(count)]
        declared, = struct.unpack_from("<I", data, opt + 108)

        def offset(rva, size):
            choices = []
            for _, address, length, pointer in sections:
                if rva >= address and rva - address + size <= length and pointer + (rva - address) + size <= len(data):
                    choices.append(pointer + (rva - address))
            if not rva or len(choices) != 1:
                fail("ambiguous PE import offset")
            return choices[0]

        def dll(rva):
            start = offset(rva, 1)
            end = data.find(b"\0", start, min(start + 96, len(data)))
            if end < 0:
                fail("unterminated native dependency name")
            name = bytes(data[start:end]).decode("ascii").lower()
            if offset(rva, end + 1 - start) != start or not re.fullmatch(r"[a-z0-9._-]{1,85}\.(?:dll|drv)", name):
                fail("non-bare native dependency name")
            return name

        result = set()
        for which, cell, name_index in ((1, 20, 3), (13, 32, 1)):
            if which >= declared:
                continue
            at = opt + 112 + which * 8
            if at + 8 > section:
                fail("invalid PE directory table")
            addr, size = struct.unpack_from("<II", data, at)
            if not addr and not size:
                continue
            if not addr or not cell <= size <= cell * 256:
                fail("invalid import table size")
            for number in range(min(256, size // cell + 1)):
                start = offset(addr + cell * number, cell)
                fields = struct.unpack_from("<" + "I" * (cell // 4), data, start)
                if not any(fields):
                    break
                if which == 13 and fields[0] != 1:
                    fail("legacy delay import not supported")
                result.add(dll(fields[name_index]))
            else:
                fail("native imports have no terminator")
        return result


def import_closure(staged, native_paths):
    local = set()
    for path in native_paths:
        leaf = path.rsplit("/", 1)[-1].lower()
        if leaf in local:
            fail("duplicate native basename")
        local.add(leaf)
    crt = set()
    for name in sorted(native_paths):
        for imports in sorted(pe_imports(staged / name)):
            if imports in local or imports in KNOWN_RUNTIME or APISET.fullmatch(imports):
                continue
            if CRT.fullmatch(imports):
                crt.add(imports)
            else:
                fail("unexpected native import: " + imports)
    return sorted(crt)


def approved_source(raw):
    """Choose exact named entries without walking any unrelated raw directory."""
    allows = set(QT_APP) | APP_EXE | JARS | PLUGINS | {"qt.conf", "qtlogging.ini"}
    root_allowed = {n for n in allows if "/" not in n}
    plugin_dirs = {n.split("/", 1)[0] for n in PLUGINS}
    for path in raw.iterdir():
        leaf = path.name
        # Intentionally do not probe unrelated subdirectories or debug files.
        if path.suffix.lower() not in {".exe", ".dll", ".jar"}:
            continue
        if leaf not in root_allowed and leaf.lower() != "uninstall.exe":
            fail("raw stage contains an unknown native file")
    scanned = [("jars", JARS)]
    for base in sorted(plugin_dirs):
        scanned.append((base, PLUGINS))
        scanned.append(("plugins/" + base, {"plugins/" + n for n in PLUGINS}))
    for subtree, approved in scanned:
        parent = raw / subtree
        try:
            directory(parent)
        except FileNotFoundError:
            continue
        for path in parent.iterdir():
            if path.suffix.lower() in {".exe", ".dll", ".jar"} and path.relative_to(raw).as_posix() not in approved:
                fail("raw stage contains an unknown plugin or helper")
    result = {}
    for allowed in sorted(allows - {"qt.conf"}):
        direct = named(raw, allowed, False)
        nested = named(raw, "plugins/" + allowed, False) if allowed in PLUGINS else None
        if direct is not None and nested is not None:
            fail("both Qt plugin layouts are present")
        chosen = direct if direct is not None else nested
        if chosen is not None:
            result[allowed] = chosen
    needed = QT_MIN | JARS | {"platforms/qwindows.dll", "deepfreeze.exe", "qtlogging.ini"}
    if not needed.issubset(result):
        fail("required raw stage files missing")
    return result


def prepare_payload(args):
    if not VERSION.fullmatch(args.version):
        fail("invalid release version")
    raw, legal = directory(args.raw), directory(args.legal)
    if raw in {legal, *legal.parents} or legal in raw.parents:
        fail("raw and legal trees overlap")
    separate(args.out, [raw, legal, args.legal_receipt])
    if legal == args.legal_receipt.parent or legal in args.legal_receipt.parents:
        fail("legal receipt must be outside its input tree")
    obj, _ = bounded_json(args.legal_receipt, args.legal_receipt_sha256)
    approved_legal = rows(obj, {"format", "files"}, legal_path)
    if not LEGAL_REQUIRED.issubset(approved_legal):
        fail("core legal notices missing")
    exact_tree(legal, approved_legal)
    selected = approved_source(raw)
    with NewTree(args.out) as output:
        files = {path: output.copy(src, path) for path, src in sorted(selected.items())}
        files["qt.conf"] = output.write("qt.conf", CONFIG)
        files.update({p: output.copy(named(legal, p), p, expected) for p, expected in sorted(approved_legal.items())})
        images = [p for p in selected if Path(p).suffix.lower() in {".exe", ".dll"}]
        crt = import_closure(output.temp, images)
        manifest = blob_manifest(files, args.version)
        rows(json.loads(manifest), {"format", "version", "files"}, payload_path)
        output.write("manifest.json", manifest)
        exact_tree(output.temp, {*files, "manifest.json"})
        output.commit()
    print(json.dumps({"payload_manifest_sha256": hashlib.sha256(manifest).hexdigest(),
                      "payload_files": len(files), "required_msvc_runtime": crt}, sort_keys=True))


def app_local(args):
    payload, sdk = directory(args.payload), directory(args.qt_sdk)
    setup = normal_path(args.setup_qt_exe)
    directory(setup.parent)
    if setup.name != "DeepFreezeSetup.exe":
        fail("use the exact Qt Widgets setup target, not a wrapper or renamed binary")
    if not lowercase_sha(args.setup_qt_exe_sha256):
        fail("setup executable SHA-256 missing")
    separate(args.out, [payload, sdk, setup, args.qt_receipt, args.outer_receipt])
    separate(args.outer_receipt, [payload, sdk, setup, args.qt_receipt, args.out])
    obj, payload_bytes = bounded_json(payload / "manifest.json", args.payload_sha256)
    release_files = rows(obj, {"format", "version", "files"}, payload_path)
    if not isinstance(obj["version"], str) or not VERSION.fullmatch(obj["version"]):
        fail("invalid reviewed payload version")
    if not (QT_MIN | JARS | LEGAL_REQUIRED | {"qt.conf", "qtlogging.ini", "platforms/qwindows.dll", "deepfreeze.exe"}).issubset(release_files):
        fail("reviewed private payload is incomplete")
    exact_tree(payload, {*release_files, "manifest.json"})
    qt_obj, _ = bounded_json(args.qt_receipt, args.qt_receipt_sha256)
    qt = rows(qt_obj, {"format", "files"}, QT_SETUP.__contains__)
    if set(qt) != set(QT_SETUP):
        fail("incorrect approved setup Qt closure")
    outer_receipt_created = False
    try:
        with NewTree(args.out) as output:
            files = {}
            size = regular(setup).st_size
            files["DeepFreezeSetup.exe"] = output.copy(setup, "DeepFreezeSetup.exe", (size, args.setup_qt_exe_sha256))
            for source, dest in sorted(QT_SETUP.items()):
                files[dest] = output.copy(named(sdk, source), dest, qt[source])
            crt = import_closure(output.temp, files)
            files["qt.conf"] = output.write("qt.conf", CONFIG)
            for name, expected in sorted(release_files.items()):
                dest = "payload/" + name
                files[dest] = output.copy(named(payload, name), dest, expected)
            files["payload/manifest.json"] = output.write("payload/manifest.json", payload_bytes)
            exact_tree(output.temp, files)
            outer = blob_manifest(files)
            with args.outer_receipt.open("xb") as receipt:
                outer_receipt_created = True
                receipt.write(outer)
            output.commit()
    except (OSError, ValueError, UnicodeError, KeyError, TypeError, RecursionError, struct.error):
        if outer_receipt_created:
            args.outer_receipt.unlink(missing_ok=True)
        raise
    print(json.dumps({"outer_receipt_sha256": hashlib.sha256(outer).hexdigest(),
                      "app_local_files": len(files), "required_msvc_runtime": crt}, sort_keys=True))


def self_test():
    sample = hashlib.sha256(b"inert synthetic object").hexdigest()
    valid = {"format": 1, "files": [{"path": "jars/JavaCheck.jar", "size": 21, "sha256": sample}]}
    assert rows(valid, {"format", "files"}, payload_path) == {"jars/JavaCheck.jar": (21, sample)}
    assert canonical(json.loads(canonical(valid), object_pairs_hook=unique)) == canonical(valid)
    assert legal_path("LICENSES/Prism-Translations/NOTICE.md")
    assert payload_path("tls/qschannelbackend.dll")
    assert not payload_path("Qt6NetworkAuth.dll")
    assert not payload_path("pack6/manifest.json")
    assert not legal_path("LICENSES/unverified.dll")
    for path in ("../escape.txt", "LICENSES/CON", "LICENSES/one.", "LICENSES//two",
                 "payload/UserData/accounts.dpapi", "jars/Other.jar", "pack6/files/inert.jar",
                 "C:/fake.dll", "Qt6Gui.dll:ads", "LICENSES/ＮＯＴＩＣＥ"):
        try:
            rows({"format": 1, "files": [{"path": path, "size": 1, "sha256": sample}]},
                 {"format", "files"}, payload_path)
        except Rejected:
            continue
        raise AssertionError("accepted malformed synthetic path")
    for obj in (dict(valid, extra=True),
                {"format": True, "files": valid["files"]},
                {"format": 1, "files": valid["files"] * 2},
                {"format": 1, "files": [dict(valid["files"][0], size=True)]},
                {"format": 1, "files": [dict(valid["files"][0], sha256=sample.upper())]},
                {"format": 1, "files": [dict(valid["files"][0], size=MAX_FILE + 1)]},
                {"format": 1, "files": [{"path": "LICENSES/a", "size": 0, "sha256": sample},
                                        {"path": "LICENSES/a/b", "size": 0, "sha256": sample}]}):
        try:
            rows(obj, {"format", "files"}, payload_path)
        except Rejected:
            continue
        raise AssertionError("accepted malformed synthetic manifest")
    try:
        json.loads(b'{"format":1,"format":1}', object_pairs_hook=unique)
    except Rejected:
        pass
    else:
        raise AssertionError("accepted duplicate JSON key")
    print("Assembler in-memory policy vectors: PASS (no files written).")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_subparsers(dest="mode", required=True)
    test = modes.add_parser("self-test")
    test.set_defaults(handler=lambda _: self_test())
    payload = modes.add_parser("payload")
    payload.set_defaults(handler=prepare_payload)
    app = modes.add_parser("app-local")
    app.set_defaults(handler=app_local)
    for name in ("raw", "legal", "legal-receipt", "out"):
        payload.add_argument("--" + name, type=Path, required=True)
    for name in ("legal-receipt-sha256", "version"):
        payload.add_argument("--" + name, required=True)
    for name in ("payload", "setup-qt-exe", "qt-sdk", "qt-receipt", "out", "outer-receipt"):
        app.add_argument("--" + name, type=Path, required=True)
    for name in ("payload-sha256", "setup-qt-exe-sha256", "qt-receipt-sha256"):
        app.add_argument("--" + name, required=True)
    args = parser.parse_args()
    try:
        args.handler(args)
    except Rejected as err:
        print("Setup assembly refused: " + str(err) + ".", file=sys.stderr)
        return 2
    except (OSError, ValueError, UnicodeError, KeyError, TypeError, RecursionError, struct.error):
        print("Setup assembly refused: missing, unreadable or malformed approved input.", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())

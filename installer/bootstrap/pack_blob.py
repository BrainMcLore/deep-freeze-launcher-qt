#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Build a deterministic one-file setup resource from an independently audited layout."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import struct
import sys

MAGIC = b"DFSETUP1"
COUNT = 512
TOTAL = 384 * 1024**2
EACH = 256 * 1024**2
SHA = re.compile(r"[0-9a-f]{64}\Z")
SAFE = re.compile(r"[A-Za-z0-9][A-Za-z0-9_.-]*(?:/[A-Za-z0-9][A-Za-z0-9_.-]*){0,4}\Z")
RESERVED = re.compile(r"(?:con|prn|aux|nul|com[0-9]|lpt[0-9])(?:\.|$)", re.I)
QT_DLLS = {"Qt6Core.dll", "Qt6Gui.dll", "Qt6Widgets.dll", "Qt6Network.dll", "Qt6OpenGL.dll",
           "Qt6Svg.dll", "Qt6Xml.dll"}
CRT_DLLS = {"vcruntime140.dll", "vcruntime140_1.dll", "vcruntime140_threads.dll", "msvcp140.dll",
            "msvcp140_1.dll", "msvcp140_2.dll", "msvcp140_atomic_wait.dll",
            "msvcp140_codecvt_ids.dll", "concrt140.dll"}
JARS = {"jars/JavaCheck.jar", "jars/NewLaunch.jar", "jars/NewLaunchLegacy.jar"}
ROOT_FILES = {"deepfreeze.exe", "deepfreeze_filelink.exe", "LICENSE", "COPYING.md", "NOTICES.md",
              "NOTICE-FILES.sha256", "qt.conf", "qtlogging.ini"}
PLUGIN_DIRS = {"platforms", "styles", "tls", "imageformats", "iconengines", "plugins", "networkinformation"}


def unique(pairs):
    out = {}
    for key, value in pairs:
        if key in out:
            raise ValueError("duplicate key")
        out[key] = value
    return out


def info(path):
    item = path.lstat()
    if stat.S_ISLNK(item.st_mode) or getattr(item, "st_file_attributes", 0) & 0x400:
        raise ValueError("link or reparse point")
    return item


def bounded_json(path, limit, expected=None):
    item = info(path)
    if not stat.S_ISREG(item.st_mode) or item.st_nlink != 1 or not 1 <= item.st_size <= limit:
        raise ValueError("invalid manifest")
    with path.open("rb") as stream:
        raw = stream.read(limit + 1)
    if len(raw) != item.st_size or (expected and hashlib.sha256(raw).hexdigest() != expected):
        raise ValueError("manifest digest changed")
    return json.loads(raw, object_pairs_hook=unique)


def payload_file(path):
    if path == "manifest.json":
        return True
    if path in ROOT_FILES or path in JARS:
        return True
    first = path.split("/", 1)[0]
    ext = path.rsplit(".", 1)[-1].lower()
    if first == "LICENSES":
        return "/" in path and ext not in {"exe", "dll", "jar"}
    if "/" not in path:
        return path.startswith("Qt6") and ext == "dll"
    return first in PLUGIN_DIRS and ext == "dll"


def permitted(path):
    return (path in {"DeepFreezeSetup.exe", "qt.conf", "platforms/qwindows.dll",
                     "plugins/platforms/qwindows.dll"} | QT_DLLS | CRT_DLLS
            or path.startswith("payload/") and payload_file(path[len("payload/"):]))


def validate_paths(rows):
    if not isinstance(rows, list) or not 1 <= len(rows) <= COUNT:
        raise ValueError("invalid file count")
    result = {}
    used_lower = set()
    total = 0
    for row in rows:
        if not isinstance(row, dict) or set(row) != {"path", "size", "sha256"}:
            raise ValueError("invalid file row")
        path, size, digest = row["path"], row["size"], row["sha256"]
        if (not isinstance(path, str) or not 1 <= len(path) <= 120 or not SAFE.fullmatch(path)
                or any(piece.endswith(".") or RESERVED.match(piece) for piece in path.split("/"))
                or not permitted(path) or path.lower() in used_lower or type(size) is not int
                or not 0 <= size <= EACH or not isinstance(digest, str) or not SHA.fullmatch(digest)):
            raise ValueError("invalid file path, size or digest")
        used_lower.add(path.lower())
        result[path] = (size, digest)
        total += size
    if 12 + total + sum(38 + len(path) for path in result) > TOTAL or any(any("/".join(p.split("/")[:i]).lower() in used_lower
                               for i in range(1, len(p.split("/")))) for p in result):
        raise ValueError("invalid bundle size or layout")
    return result


def checked_tree(root):
    if not stat.S_ISDIR(info(root).st_mode):
        raise ValueError("invalid package root")
    pending = [root]
    leaves = set()
    folders = set()
    while pending:
        parent = pending.pop()
        for path in parent.iterdir():
            item = info(path)
            name = path.relative_to(root).as_posix()
            if stat.S_ISDIR(item.st_mode):
                pending.append(path)
                folders.add(name)
            elif stat.S_ISREG(item.st_mode) and item.st_nlink == 1:
                leaves.add(name)
            else:
                raise ValueError("unsupported payload file type")
            if len(folders) + len(leaves) > COUNT * 4:
                raise ValueError("layout too large")
    return folders, leaves


def build(args):
    stage, reviewed = args.root.absolute(), args.reviewed.absolute()
    out, header = args.blob.absolute(), args.header.absolute()
    if not SHA.fullmatch(args.layout_sha256) or not SHA.fullmatch(args.payload_sha256):
        raise ValueError("invalid approval pin")
    if len({stage, reviewed, out, header}) != 4 or any(stage in p.parents for p in (reviewed, out, header)):
        raise ValueError("build paths overlap package")
    for p in (stage, reviewed.parent, out.parent, header.parent):
        for ancestor in reversed([p, *p.parents]):
            if not stat.S_ISDIR(info(ancestor).st_mode):
                raise ValueError("unsafe parent")
    layout = bounded_json(reviewed, 128 * 1024, args.layout_sha256)
    if not isinstance(layout, dict) or set(layout) != {"format", "files"} or type(layout["format"]) is not int or layout["format"] != 1:
        raise ValueError("invalid reviewed layout")
    rows = validate_paths(layout["files"])
    folders = {"/".join(p.split("/")[:i]) for p in rows for i in range(1, len(p.split("/")))}
    actual_folders, actual_leaves = checked_tree(stage)
    if actual_leaves != set(rows) or actual_folders != folders:
        raise ValueError("unexpected setup tree content")
    required = {"DeepFreezeSetup.exe", "Qt6Core.dll", "Qt6Gui.dll", "Qt6Widgets.dll", "qt.conf",
                "payload/manifest.json", "payload/deepfreeze.exe", "payload/qtlogging.ini"}
    if not required.issubset(rows) or any(rows[p][0] <= 0 for p in required):
        raise ValueError("missing setup closure")
    if rows["qt.conf"][0] > 128:
        raise ValueError("setup plugin config too large")
    with (stage / "qt.conf").open("rb") as stream:
        qtconf = stream.read(129)
    expected_plugins = {b"[Paths]\nPrefix=.\nPlugins=.\n": "platforms/qwindows.dll",
                        b"[Paths]\nPrefix=.\nPlugins=plugins\n": "plugins/platforms/qwindows.dll"}
    qwindows = expected_plugins.get(qtconf.replace(b"\r\n", b"\n"))
    if qwindows is None or qwindows not in rows or sum(p in rows for p in expected_plugins.values()) != 1:
        raise ValueError("setup plugin policy mismatch")
    payload = bounded_json(stage / "payload/manifest.json", 128 * 1024, args.payload_sha256)
    if (not isinstance(payload, dict) or set(payload) != {"format", "version", "files"}
            or type(payload["format"]) is not int or payload["format"] != 1
            or not isinstance(payload["version"], str) or not isinstance(payload["files"], list)):
        raise ValueError("invalid nested release manifest")
    manifest_rows = [{"path": "payload/" + r["path"], "size": r["size"], "sha256": r["sha256"]}
                     for r in payload["files"] if isinstance(r, dict) and set(r) == {"path", "size", "sha256"}
                     and isinstance(r["path"], str)]
    if not manifest_rows or len(manifest_rows) != len(payload["files"]):
        raise ValueError("invalid nested release file rows")
    payload_rows = validate_paths(manifest_rows)
    if payload_rows != {p: v for p, v in rows.items() if p.startswith("payload/") and p != "payload/manifest.json"}:
        raise ValueError("nested release does not match outer layout")
    if out.exists() or header.exists():
        raise ValueError("refusing to overwrite previous setup resource")
    blob_hash = hashlib.sha256()
    created = []
    try:
        with out.open("xb") as target:
            created.append(out)
            def append(chunk):
                target.write(chunk)
                blob_hash.update(chunk)
            append(MAGIC + struct.pack("<I", len(rows)))
            for path, (size, digest) in sorted(rows.items()):
                encoded = path.encode("ascii")
                append(struct.pack("<HI", len(encoded), size) + bytes.fromhex(digest) + encoded)
                src = stage / path
                observed = info(src)
                if not stat.S_ISREG(observed.st_mode) or observed.st_nlink != 1 or observed.st_size != size:
                    raise ValueError("payload file size changed")
                h = hashlib.sha256()
                with src.open("rb") as stream:
                    remaining = size
                    while remaining:
                        chunk = stream.read(min(128 * 1024, remaining))
                        if not chunk:
                            raise ValueError("short payload")
                        append(chunk)
                        h.update(chunk)
                        remaining -= len(chunk)
                    if stream.read(1) or h.hexdigest() != digest:
                        raise ValueError("payload digest changed")
            target.flush()
            os.fsync(target.fileno())
        with header.open("x", encoding="ascii", newline="\n") as f:
            created.append(header)
            f.write("#pragma once\n#define DF_BOOTSTRAP_SHA256_HEX \"" + blob_hash.hexdigest() + "\"\n")
    except (OSError, ValueError):
        for path in created:
            path.unlink(missing_ok=True)
        raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--reviewed", type=Path, required=True)
    parser.add_argument("--layout-sha256", required=True)
    parser.add_argument("--payload-sha256", required=True)
    parser.add_argument("--blob", type=Path, required=True)
    parser.add_argument("--header", type=Path, required=True)
    try:
        build(parser.parse_args())
    except (OSError, ValueError, UnicodeError, KeyError, TypeError, RecursionError):
        print("Setup resource rejected; check the reviewed layout and payload pins.", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())

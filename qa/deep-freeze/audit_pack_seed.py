#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Read only a named, reviewed #6 pack root; never open the original ZIP.

A portable distribution may carry only a zero-mod skeleton. The separately
authorized same-PC tier is accepted only from the exact reviewed staging
location with a pinned manifest; this checks bytes and bounds, not licenses.
Paths and digest rows are deliberately not emitted (including on errors).
"""
import argparse
import hashlib
import json
from itertools import islice
import os
from pathlib import Path
import re
import stat
import sys

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "build-private"
MAX_MANIFEST = 64 * 1024
MAX_MOD = 256 * 1024 * 1024
MAX_MODS = 128
MAX_TOTAL = 1024 * 1024 * 1024
PIN = re.compile(r"[a-f0-9]{64}\Z", re.ASCII)
NAMED_INPUTS = {"zero": "pack6-reviewed", "same-pc": "pack6-local-reviewed"}


def checked(path, *, directory=False):
    st = path.lstat()
    if (getattr(st, "st_file_attributes", 0) & getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0x400)
            or (not stat.S_ISDIR(st.st_mode) if directory else not stat.S_ISREG(st.st_mode) or st.st_nlink != 1)):
        raise ValueError("A reviewed seed path is not an ordinary local file/directory")
    return st


def one_record(path, maximum, expected_size=None, *, keep=False):
    inspected = checked(path)
    if not 0 < inspected.st_size <= maximum or (expected_size is not None and inspected.st_size != expected_size):
        raise ValueError("A reviewed seed record fails its fixed size gate")
    sha = hashlib.sha256()
    parts = []
    remaining = inspected.st_size
    with path.open("rb") as stream:
        opened = os.fstat(stream.fileno())
        if not os.path.samestat(inspected, opened) or opened.st_nlink != 1 or opened.st_size != inspected.st_size:
            raise ValueError("A reviewed seed record changed before reading")
        while remaining:
            raw = stream.read(min(remaining, 64 * 1024))
            if not raw:
                raise ValueError("A reviewed seed record ended before its approved bound")
            sha.update(raw)
            remaining -= len(raw)
            if keep:
                parts.append(raw)
        end = os.fstat(stream.fileno())
        if (stream.read(1) or opened.st_mtime_ns != end.st_mtime_ns or opened.st_size != end.st_size
                or not os.path.samestat(opened, checked(path))):
            raise ValueError("A reviewed seed record changed during verification")
    return sha.hexdigest(), b"".join(parts)


def safe_object(items):
    obj = {}
    for key, value in items:
        if key in obj:
            raise ValueError("A reviewed seed index repeats a JSON key")
        obj[key] = value
    return obj


def parse_manifest(raw, mode):
    if b"\\" in raw:
        raise ValueError("The fixed seed index does not admit escaped words")
    data = json.loads(raw.decode("ascii", "strict"), object_pairs_hook=safe_object)
    if (not isinstance(data, dict) or set(data) != {"format", "minecraft", "fabricLoader", "mods"}
            or type(data["format"]) is not int or data["format"] != 1
            or data["minecraft"] != "26.4" or data["fabricLoader"] != "0.20.1"
            or not isinstance(data["mods"], list) or len(data["mods"]) > MAX_MODS):
        raise ValueError("The reviewed seed index is not the exact supported format")
    if bool(data["mods"]) != (mode == "same-pc"):
        raise ValueError("Zero-mod distribution and same-PC payload must not overlap")
    rows = {}
    total = 0
    for row in data["mods"]:
        if (not isinstance(row, dict) or set(row) != {"sha256", "size"}
                or not isinstance(row["sha256"], str) or not PIN.fullmatch(row["sha256"])
                or type(row["size"]) is not int or not 0 < row["size"] <= MAX_MOD):
            raise ValueError("A reviewed seed member is not a bounded, hashed JAR")
        name = row["sha256"] + ".jar"
        total += row["size"]
        if name in rows or total > MAX_TOTAL:
            raise ValueError("The reviewed seed has a collision or exceeded the total budget")
        rows[name] = row["size"]
    return rows, total


def audit_seed(parent, pinned_manifest, mode):
    if mode not in NAMED_INPUTS or not PIN.fullmatch(pinned_manifest):
        raise ValueError("Select a named review scope and exact sealed manifest digest")
    # Only the entry point below may select an input. Internal reuse for final
    # stages additionally requires an explicit already authorized directory.
    rel = parent.relative_to(BUILD)
    if not rel.parts or any(not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]{0,90}", part) for part in rel.parts):
        raise ValueError("The review input is not a bounded private-build path")
    current = Path(parent.anchor)
    for part in parent.parts[1:]:
        current /= part
        checked(current, directory=True)
    pack = parent / "pack6"
    checked(pack, directory=True)
    digest, raw = one_record(pack / "manifest.json", MAX_MANIFEST, keep=True)
    if digest != pinned_manifest:
        raise ValueError("The reviewed manifest does not match its approved digest")
    rows, total = parse_manifest(raw, mode)
    pack_entries = {p.name for p in islice(pack.iterdir(), 3)}
    if not pack_entries <= {"manifest.json", "files"} or "manifest.json" not in pack_entries:
        raise ValueError("The seed includes an unrelated directory or file")
    if "files" in pack_entries:
        files = pack / "files"
        checked(files, directory=True)
        inventory = {p.name: p for p in islice(files.iterdir(), len(rows) + 1)}
        if inventory.keys() != rows.keys():
            raise ValueError("On-disk inventory includes unexpected, missing, or case-changed content")
        for expected, size in rows.items():
            actual, _ = one_record(inventory[expected], MAX_MOD, size)
            if actual != expected[:-4]:
                raise ValueError("A reviewed JAR failed its exact digest gate")
    elif rows:
        raise ValueError("A same-PC seed must contain every reviewed JAR")
    return len(rows), total


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mode", choices=tuple(NAMED_INPUTS), required=True)
    parser.add_argument("manifest_sha256", help="Exact approved digest, not an archive or filesystem path")
    args = parser.parse_args()
    try:
        count, size = audit_seed(BUILD / NAMED_INPUTS[args.mode], args.manifest_sha256, args.mode)
    except (OSError, ValueError, TypeError):
        print("BLOCKED reviewed #6 seed: confinement, shape, manifest, inventory or file integrity failed", file=sys.stderr)
        return 1
    print(f"PASS #6 {args.mode} seed: {count} JARs; {size} bytes; no unrelated files")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

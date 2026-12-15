#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Package *only* a fully reviewed, hash-pinned local Windows test stage.

No launch, installation, signing, upload or claim of redistribution clearance.
The expanded copy is compared with the source stage, its receipt and the SDK.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import sys
import zipfile

from audit_deployment import ROOT, scan_stage
from run_offscreen import checked

PRIVATE = ROOT / "build-private"
STAGE = PRIVATE / "stage"
RECEIPT = PRIVATE / "stage-private-receipt.json"
NAME = "Deep-Freeze-Windows-x64-private"
STAMP = (2026, 12, 15, 0, 0, 0)
PE = "deepfreeze.exe"

def sha(contents):
    return hashlib.sha256(contents).hexdigest()

def validate_member(name):
    if not re.fullmatch(r"[a-zA-Z0-9._/-]{1,140}", name):
        raise ValueError("Invalid archive member")
    for item in name.split("/"):
        if (item in ("", ".", "..") or item[0] == "." or item[-1] == "."
                or re.fullmatch(r"(?i)(?:aux|con|prn|nul|com\d|lpt\d)(?:\..*)?", item)):
            raise ValueError("Invalid archive component")

def ensure_directory(path):
    if not path.exists():
        path.mkdir()
    checked(path, directory=True)

def unpack_checked(archive, target, files, sizes):
    directory = target / NAME
    if target.exists():
        raise FileExistsError("Fresh destination required")
    with zipfile.ZipFile(archive) as packed:
        members = packed.infolist()
        if packed.comment or [m.filename for m in members] != [NAME + "/" + key for key in sorted(files)]:
            raise ValueError("Unexpected ZIP listing")
        target.mkdir()
        ensure_directory(directory)
        for key, info in zip(sorted(files), members):
            validate_member(key)
            if (info.filename != info.orig_filename or info.flag_bits != 0
                    or info.compress_type != zipfile.ZIP_DEFLATED or info.file_size != sizes[key]
                    or info.external_attr != 0o100644 << 16 or info.comment or info.extra):
                raise ValueError("Unexpected ZIP metadata")
            # Derive all local paths from the verified stage, never from ZIP input.
            path = directory
            parts = key.split("/")
            for component in parts[:-1]:
                path /= component
                ensure_directory(path)
            data = packed.read(info)
            if sha(data) != files[key]:
                raise ValueError("Archive content digest mismatch")
            path = path / parts[-1]
            with path.open("xb") as output:
                output.write(data)
            if checked(path).st_size != len(data) or sha(path.read_bytes()) != files[key]:
                raise ValueError("Expanded file mismatch")
    if scan_stage(directory, notices=True, ru=True)["sha256"] != files:
        raise ValueError("Expanded stage failed independent dependency audit")
    return directory

def package(receipt_hash, exe_hash):
    checked(PRIVATE, directory=True)
    if not 0 < checked(RECEIPT).st_size < 200_000 or sha(RECEIPT.read_bytes()) != receipt_hash:
        raise ValueError("Unapproved stage receipt")
    receipt = json.loads(RECEIPT.read_bytes())
    audit = scan_stage(STAGE, notices=True, ru=True)
    files = audit["sha256"]
    if not (len(files) == len(set(key.casefold() for key in files)) == 56 and files == receipt["files"]
            and files[PE] == exe_hash and audit["x64_pe"] == 24 and audit["approved_notice_or_locale_files"] == 27):
        raise RuntimeError("Stage contents differ from independently approved receipt")
    sizes = {}
    for key in files:
        validate_member(key)
        sizes[key] = checked(STAGE / key).st_size
    if sum(sizes.values()) != receipt["bytes"] or receipt["bytes"] > 160_000_000:
        raise ValueError("Stage expanded length mismatch")
    dest = PRIVATE / ("candidate-" + receipt_hash[:12])
    dest.mkdir()
    checked(dest, directory=True)
    archive = dest / (NAME + ".zip")
    with zipfile.ZipFile(archive, "x", allowZip64=False) as packed:
        for key in sorted(files):
            src = STAGE / key
            if checked(src).st_size != sizes[key]:
                raise ValueError("Input changed size during packaging")
            data = src.read_bytes()
            if sha(data) != files[key]:
                raise ValueError("Input changed during packaging")
            info = zipfile.ZipInfo(NAME + "/" + key, date_time=STAMP)
            info.create_system = 3
            info.external_attr = 0o100644 << 16
            packed.writestr(info, data, compress_type=zipfile.ZIP_DEFLATED, compresslevel=7)
    checksum = sha(archive.read_bytes())
    expanded = unpack_checked(archive, dest / "extracted", files, sizes)
    if sha(archive.read_bytes()) != checksum or sha((expanded / PE).read_bytes()) != exe_hash:
        raise RuntimeError("Archive changed during validation")
    with (dest / (archive.name + ".sha256")).open("x", encoding="ascii", newline="\n") as out:
        out.write(checksum + "  " + archive.name + "\n")
    with (dest / "archive-proof.json").open("x", encoding="utf-8", newline="\n") as out:
        json.dump({"purpose": "private local QA; no distribution approval",
                   "name": archive.name, "archive_sha256": checksum, "bytes": checked(archive).st_size,
                   "application_sha256": exe_hash, "receipt_sha256": receipt_hash,
                   "extracted_files": len(files), "extracted_bytes": sum(sizes.values()),
                   "dependency_recheck": "passed", "launched": False}, out, indent=2)
        out.write("\n")
    print("PASS:", archive.name, "zip sha256", checksum, checked(archive).st_size, "bytes")
    print("Verified", len(files), "extracted files;", audit["x64_pe"], "x64 PE; no execution")

if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--receipt-sha256", required=True)
    cli.add_argument("--exe-sha256", required=True)
    options = cli.parse_args()
    if sys.platform != "win32" or not all(re.fullmatch(r"[0-9a-f]{64}", digest)
                                            for digest in (options.receipt_sha256, options.exe_sha256)):
        cli.error("Windows x64 and two reviewed lowercase SHA-256 values required")
    package(options.receipt_sha256, options.exe_sha256)

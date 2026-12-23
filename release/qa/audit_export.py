#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Audit a frozen Deep Freeze public Git tree without checking out or sending data.

Only commit blobs are scanned. No Git remotes, package providers, Windows
profiles, account vaults, raw archives or mods are opened. Do not interpret
a pass as an installer run, license clearance, or approval of an API client.
"""
from __future__ import annotations

import argparse
import hashlib
from pathlib import Path, PurePosixPath
import re
import stat
import subprocess
import sys
import unicodedata
import zipfile

PIN = "9e44e925e7c8b16e2935de3e6878483afef8b032"
APP_KIT = "9e0787fc2510a85b01cdac7923dcb01a151efd3fd4e9de4b69bcd97f3a57405f"
APP_PREFIX = "Deep-Freeze-App-Sources/app/"
ROOT = Path(__file__).resolve().parents[2]
EXACT_COMMIT = re.compile(r"[0-9a-f]{40}\Z")
HEX_SHA256 = re.compile(r"[0-9a-f]{64}\Z")
GIT_MAX = 2400
MEMBER_MAX = 20_000_000
TOTAL_MAX = 140_000_000
WINDOWS_NAMES = re.compile(r"(?i)(?:CON|PRN|AUX|NUL|COM[1-9\u00b9\u00b2\u00b3]|LPT[1-9\u00b9\u00b2\u00b3])(?:\..*)?\Z")
PRIVATE_COMPONENTS = frozenset({
    ".git", ".ssh", ".aws", ".idea", ".vscode", "build-private", "pack6-local-reviewed", "userdata",
    "accounts.dpapi", "accounts.json", "deepfreeze.cfg", "user-settings.json", "servers.dat", ".env",
})
SENSITIVE_CONTENT = tuple(re.compile(expr) for expr in (
    rb"-----BEGIN (?:RSA |EC |DSA |OPENSSH |ENCRYPTED )?PRIVATE KEY-----",
    rb"(?<![A-Za-z0-9_])(?:gh[pousr]_[A-Za-z0-9]{34,}|github_pat_[A-Za-z0-9_]{70,})(?![A-Za-z0-9_])",
    rb"(?<![A-Z0-9])(?:AKIA|ASIA)[A-Z0-9]{16}(?![A-Z0-9])",
    rb"(?<![A-Za-z0-9-])xox[baprs]-[A-Za-z0-9-]{20,}(?![A-Za-z0-9-])",
))
SOURCE_LOG_PREFIX = "tests/testdata/TestLogs/"
PACKAGED_SUFFIXES = (".dll", ".exe", ".pdb", ".msi", ".dpapi", ".pfx", ".pem", ".key", ".jks")
UPSTREAM_NAMES = ("Prism Launcher Contributors", "PolyMC Contributors", "MultiMC Contributors")


class AuditError(Exception):
    pass


def must(condition, description):
    if not condition:
        raise AuditError(description)


def git(*args, payload=None):
    # Only constant read-only git commands and previously checked commit/OIDs.
    p = subprocess.run(["git", *args], cwd=ROOT, input=payload, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=False)
    must(p.returncode == 0, "Read-only Git proof did not resolve in the staged checkout")
    return p.stdout


def path_key(raw):
    p = PurePosixPath(raw)
    must(p.as_posix() == raw and not p.is_absolute() and 1 <= len(raw) <= 512, "A source member path is not canonical")
    for part in p.parts:
        must(part not in {".", ".."} and 1 <= len(part) <= 120
             and not part.endswith((".", " ")) and not any(ord(c) < 32 or ord(c) == 127 or c in r':<>"|\?*' for c in part)
             and not WINDOWS_NAMES.fullmatch(part), "A source member has an unsafe Windows-visible path")
        must(part.casefold() not in PRIVATE_COMPONENTS, "A source member has a prohibited private or generated name")
    must(not raw.lower().endswith(PACKAGED_SUFFIXES), "Packaged binary, debug data, or private-key filename in source")
    if raw.lower().endswith(".log"):
        must(raw.startswith(SOURCE_LOG_PREFIX), "An operator log would enter exported source")
    return unicodedata.normalize("NFKC", raw).casefold()


def tree(commit):
    seen = set()
    rows = {}
    for record in git("ls-tree", "-rz", commit).split(b"\0"):
        if not record:
            continue
        lhs, path = record.split(b"\t", 1)
        mode, shape, oid = lhs.decode("ascii").split()
        name = path.decode("utf-8", "strict")
        normalized = path_key(name)
        must(normalized not in seen, "Source has an exact/case/Unicode path collision")
        must(shape == "blob" and mode in ("100644", "100755") and EXACT_COMMIT.fullmatch(oid),
             "Unreviewed symlink, gitlink or non-regular source member")
        seen.add(normalized)
        rows[name] = oid
        must(len(rows) <= GIT_MAX, "Source inspection exceeds its named bounds")
    must(bool(rows), "Empty source export")
    return rows


def raw_blobs(records):
    """Batch raw Git blob reads, bounded by object size and total bytes."""
    inp = b"".join(oid.encode("ascii") + b"\n" for oid in records.values())
    sizes = git("cat-file", "--batch-check", payload=inp).splitlines()
    must(len(sizes) == len(records), "Git blob inventory count changed")
    for row, oid in zip(sizes, records.values()):
        shape = row.split()
        must(len(shape) == 3 and shape[:2] == [oid.encode("ascii"), b"blob"]
             and shape[2].isdigit() and int(shape[2]) <= MEMBER_MAX,
             "Unexpected Git source object size, type or identifier")
    must(sum(int(row.split()[-1]) for row in sizes) <= TOTAL_MAX, "Git source size exceeds validation budget")
    raw = git("cat-file", "--batch", payload=inp)
    pos = 0
    for meta, key in zip(sizes, records):
        must(raw[pos:pos+len(meta)+1] == meta+b"\n", "Git read did not match blob inventory")
        pos += len(meta)+1
        n = int(meta.split()[-1])
        yield key, raw[pos:pos+n]
        pos += n
        must(raw[pos:pos+1] == b"\n", "Git read returned a short blob")
        pos += 1
    must(pos == len(raw), "Git read left unknown payload bytes")


def local_patterns():
    # Current user's literal home or workspace may not be embedded. Generic
    # documented examples such as %LOCALAPPDATA% and setup variables are fine.
    forms = set()
    for path in (Path.home(), ROOT):
        if len(str(path)) >= 10:
            value = str(path)
            forms.update((value, value.replace("\\","/"), value.replace("\\","\\\\")))
    return {v.lower().encode(enc) for v in forms for enc in ("utf-8","utf-16-le")}


def inspect(records, *, baseline_only):
    sensitive = set()
    workstation = set()
    seen = {}
    patterns = local_patterns()
    for name, raw in raw_blobs(records):
        lowered = raw.lower()
        if any(rx.search(raw) for rx in SENSITIVE_CONTENT):
            sensitive.add(name)
        if any(n in lowered for n in patterns):
            workstation.add(name)
        if name in {"LICENSE","COPYING.md","release/BASELINE.json","README.md","CMakeLists.txt",
                    "program_info/deepfreeze.ico","program_info/io.github.BrainMcLore.DeepFreeze.svg",
                    "qa/deep-freeze/generate_icon.py"} or name.startswith(".github/workflows/"):
            seen[name] = raw
    must(not sensitive, f"Possible credential pattern in {len(sensitive)} export member(s); no raw value reported")
    must(not workstation, f"Local workstation path in {len(workstation)} export member(s); no path reported")
    must(b"GNU GENERAL PUBLIC LICENSE" in seen.get("LICENSE", b"") and
         b"Version 3" in seen.get("LICENSE", b""), "Launcher GPLv3 license text is missing")
    copyright = seen.get("COPYING.md", b"").decode("utf-8-sig")
    must(all(credit in copyright for credit in UPSTREAM_NAMES), "An original author's notice is missing")
    joined = " ".join(copyright.lower().split())
    must("as a special exception, the copyright holders of this library" in joined
         and "permission to link this library with independent modules" in joined,
         "The Java launcher exception text is missing")
    must(PIN.encode("ascii") in seen.get("release/BASELINE.json", b""), "The official source pin/release baseline is missing")
    branding = {
        "program_info/deepfreeze.ico": "5115ab74bf97ba26b68bb11a6327b7f0f5c3962256a9ef5b2fe1f8b80d6e24d0",
        "program_info/io.github.BrainMcLore.DeepFreeze.svg": "b67fa4bd0b1041959421544a1f0b6412ba3cf45e10311597a2dd75ccad0ae234",
    }
    must(all(hashlib.sha256(seen.get(path, b"")).hexdigest() == sha for path, sha in branding.items())
         and b"deepfreeze.ico" in seen.get("qa/deep-freeze/generate_icon.py", b""),
         "Branding bytes or preferred editable source differ from the reviewed fork assets")
    workflows = {x:v for x,v in seen.items() if x.startswith(".github/workflows/")}
    if baseline_only:
        must(not workflows, "Public-stage baseline unexpectedly enables GitHub workflows")
    else:
        # Do not silently ship an inherited auto-release route or let an
        # untrusted PR execute with privileged repository secrets.
        for code in workflows.values():
            must(not re.search(rb"(?i)\bpull_request_target\b|(?:gh\s+release\s+(?:create|upload))|(?:(?:softprops|actions)/action-gh-release)",
                               code), "Workflow contains unreviewed privileged trigger or publishing command")
    return len(workflows)


def fp(path):
    s = path.lstat()
    a = getattr(s, "st_file_attributes", 0)
    must(stat.S_ISREG(s.st_mode) and s.st_nlink == 1 and not a & getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0x400)
         and 0 < s.st_size <= MEMBER_MAX, "App source comparison input is not the expected bounded ZIP")
    digest = hashlib.sha256()
    with path.open("rb") as f:
        while block := f.read(1 << 20):
            digest.update(block)
    return digest.hexdigest()


def app_kit(path):
    must(fp(path) == APP_KIT, "App source comparison is only for the approved checkpoint-6 source ZIP")
    result = {}
    with zipfile.ZipFile(path) as z:
        for e in z.infolist():
            if not e.filename.startswith(APP_PREFIX):
                continue
            k = e.filename.removeprefix(APP_PREFIX)
            must(k not in result and not e.is_dir() and 0 <= e.file_size <= MEMBER_MAX,
                 "Invalid bounded checkpoint-6 app-source member")
            raw = z.read(e)
            # Byte equality, or only LF normalization in vendored libnbt++,
            # is checked by the caller. Nothing is extracted.
            def oid(data):
                return hashlib.sha1(f"blob {len(data)}\0".encode("ascii")+data).hexdigest()
            result[k] = (oid(raw), oid(raw.replace(b"\r\n", b"\n")))
    must(len(result) == 1986, "The approved archive app count does not match checkpoint 6")
    return result


def compare(records, approved):
    added, removed = records.keys() - approved.keys(), approved.keys() - records.keys()
    same = normalized = unexpected = 0
    for k in records.keys() & approved.keys():
        actual = records[k]
        if actual == approved[k][0]:
            same += 1
        elif actual == approved[k][1] and k.startswith("libraries/libnbtplusplus/"):
            normalized += 1
        else:
            unexpected += 1
    must(added == {"release/BASELINE.json"} and not removed and not unexpected,
         f"Baseline source comparison: {same} exact, {normalized} LF-only, {len(removed)} missing, "
         f"{len(added)} extra, {unexpected} other changes; final baseline not yet green")
    print(f"PASS approved source parity: {same} exact, {normalized} known vendored LF-only, 1 provenance file")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("commit", help="Exact pre-reviewed Git commit SHA")
    parser.add_argument("--checkpoint-6-app-kit", type=Path, help="Local immutable baseline source companion, not a raw pack")
    args = parser.parse_args()
    try:
        must(EXACT_COMMIT.fullmatch(args.commit), "Provide a complete audited Git commit SHA")
        must(git("rev-parse", "HEAD").decode("ascii").strip() == args.commit, "The staged HEAD is not the approved commit")
        root = git("rev-parse", "--show-toplevel").decode("utf-8").strip()
        must(Path(root).resolve() == ROOT, "The staged repository root was not the audited source location")
        records = tree(args.commit)
        workflows = inspect(records, baseline_only=bool(args.checkpoint_6_app_kit))
        if args.checkpoint_6_app_kit:
            compare(records, app_kit(args.checkpoint_6_app_kit))
        print(f"PASS bounded public Git source tree: {len(records)} files, {workflows} workflow files, native provenance retained.")
        print("Scope: immutable source and configured leak heuristics only, not an installer or authorization proof.")
    except (AuditError, OSError, ValueError, zipfile.BadZipFile) as err:
        print(f"BLOCKED export: {err if isinstance(err, AuditError) else 'source proof could not be safely parsed'}",
              file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

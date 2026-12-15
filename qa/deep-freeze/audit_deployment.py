#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Read-only inventory of an approved branded Windows stage. Does not launch anything."""
import argparse
import json
import os
from pathlib import Path
import re
import struct
import zipfile

from audit_stage import BUILD, KNOWN_QT, ROOT, SDK, QA_MARKERS, imports, sha
from run_offscreen import (DEVICE_ONLY_MARKER, PACK_SEED_NAME, PACK_SEED_PREFIX, binary_has_public_id, checked,
                           native_dpapi_markers, pe_x64, verify_cache_file)

BINARIES = {
    "deepfreeze.exe", "deepfreeze_filelink.exe",
}
SUPPORT = {"qt.conf", "qtlogging.ini"}
JARS = {"jars/JavaCheck.jar", "jars/NewLaunch.jar", "jars/NewLaunchLegacy.jar"}
ALLOW_PLUGIN = re.compile(
    r"^(?:platforms/qwindows|iconengines/qsvgicon|styles/qmodernwindowsstyle|"
    r"imageformats/q(?:gif|icns|ico|jpeg|svg|tga|tiff|wbmp|webp)|"
    r"tls/q(?:certonlybackend|schannelbackend))\.dll$"
)

def reject_debug(path):
    raw = path.read_bytes()
    pe, = struct.unpack_from("<I", raw, 60)
    opt = pe + 24
    debug_address, debug_bytes = struct.unpack_from("<II", raw, opt + 112 + 6 * 8)
    if debug_address or debug_bytes:
        # MSVC release executables can carry a POGO optimization record with
        # only section names. Reject CodeView/PDB and unrecognized records.
        if not (debug_address and 0 < debug_bytes <= 28 * 32 and debug_bytes % 28 == 0):
            raise ValueError(f"Unexpected PE debug directory: {path.name}")
        count, = struct.unpack_from("<H", raw, pe + 6)
        opt_size, = struct.unpack_from("<H", raw, pe + 20)
        off = None
        for i in range(count):
            _, va, size, ptr = struct.unpack_from("<4I", raw, opt + opt_size + 40 * i + 8)
            if va <= debug_address and debug_address - va + debug_bytes <= size:
                off = ptr + debug_address - va
                break
        if off is None or off + debug_bytes > len(raw):
            raise ValueError(f"Invalid PE optimization records: {path.name}")
        for i in range(debug_bytes // 28):
            _, _, _, _, dtype, size, _, offset = struct.unpack_from("<IIHHIIII", raw, off + i * 28)
            if dtype not in (12, 13, 16) or size > 100_000 or offset + size > len(raw):
                raise ValueError(f"Unapproved debug/symbol data: {path.name}")
            if dtype == 13 and raw[offset:offset+4] not in (b"PGO\0", b"LTCG", b"GCTL"):
                raise ValueError(f"Unrecognized POGO format: {path.name}")
    if (DEVICE_ONLY_MARKER in raw or PACK_SEED_PREFIX in raw or PACK_SEED_NAME.encode("utf-16-le") in raw
            or any(mark in raw for mark in QA_MARKERS) or any(native_dpapi_markers(raw))):
        raise ValueError(f"QA branch linked into deployment: {path.name}")
    home = str(Path.home())
    path_forms = {home, home.replace("\\", "/")}
    if any(form.encode(encoding).lower() in raw.lower() for form in path_forms
           for encoding in ("utf-8", "utf-16-le")):
        raise ValueError(f"Local home path in branded executable: {path.name}")

def expected_addons(notices=False, ru=False, notices_manifest_sha256=None):
    if notices_manifest_sha256 is not None and (not notices or not re.fullmatch(r"[a-f0-9]{64}", notices_manifest_sha256)):
        raise ValueError("An opt-in legal manifest must be a pinned SHA-256 for a notices-bearing stage")
    if ru and not notices:
        raise ValueError("Verified RU builds must also carry legal notices")
    def table(path, prefix, digest):
        if sha(path) != digest:
            raise ValueError("A local legal notice manifest differs from its pinned digest")
        seen = {}
        for line in path.read_text(encoding="utf-8-sig").splitlines():
            match = re.fullmatch(r"([0-9a-f]{64})  ([a-zA-Z0-9._/-]{1,140})", line)
            if not match or any(p in {".", "..", ""} or p.startswith(".") for p in match[2].split("/")):
                raise ValueError("Invalid local legal manifest path")
            full = prefix + match[2]
            if full in seen:
                raise ValueError("Duplicate legal file path")
            seen[full] = match[1]
        seen[prefix + "NOTICE-FILES.sha256"] = digest
        return seen
    allowed = {}
    if notices:
        if notices_manifest_sha256 is None:
            local = ROOT / "build-private/notices-20261215-b/NOTICE-FILES.sha256"
            expected = "25265adb7553dbecc725153c96e03a1a0a08c9edc25282b97f41e769e6ea8252"
        else:
            local = ROOT / "build-private/notices-qt5-device/NOTICE-FILES.sha256"
            expected = notices_manifest_sha256
        checked(local.parent, directory=True)
        allowed.update(table(local, "", expected))
    if ru:
        allowed.update(table(ROOT / "build-private/ru-local/notices/NOTICE-FILES.sha256", "LICENSES/Prism-Translations/",
                             "a67d65a99fb87cf3d20f1e1e4048d32110be4a8325e39babbb0cf0f6084c9f17"))
        allowed.update({
            "UserData/translations/index_v2.json": "8cc83b6917e6f156bb18408087e7dddef69a7f5c9728d2719633467665dc3a8d",
            "UserData/translations/mmc_ru.qm": "c04a22abcb677c17167c9e57ad8e4e76796b8f293693a6d055d437da8512c252",
        })
    return allowed

PUBLIC_ID_STAGES = frozenset(("stage-qt5-private", "stage-qt6-clean-base", "stage-qt6-local-pack"))


def sensitive_flags(expected_public_client_id_sha256=None, build_dir=BUILD):
    return verify_cache_file(build_dir / "CMakeCache.txt", expected_public_client_id_sha256)


def scan_stage(stage, notices=False, ru=False, expected_public_client_id_sha256=None,
               build_dir=BUILD, notices_manifest_sha256=None):
    checked(stage, directory=True)
    if (notices and expected_public_client_id_sha256 is not None) != (notices_manifest_sha256 is not None):
        raise ValueError("Private device-only stage requires its own pinned legal manifest")
    extras = expected_addons(notices, ru, notices_manifest_sha256)
    extra_dirs = {str(Path(parent).as_posix()) for extra in extras for parent in Path(extra).parents}
    for parent in ("build-private",):
        checked(ROOT / parent, directory=True)
    names = {}
    local = set()
    binaries = {}
    jars = {}
    config = {}
    expected_install = set(BINARIES | SUPPORT | JARS | {"platforms/qwindows.dll"}) | extras.keys()
    files = []
    directories = [stage]
    while directories:
        directory = directories.pop()
        for f in directory.iterdir():
            st = f.lstat()
            if getattr(st, "st_file_attributes", 0) & 0x400:
                raise ValueError("Unexpected reparse point in deployment")
            rel = f.relative_to(stage).as_posix()
            if f.is_dir():
                checked(f, directory=True)
                if rel == "UserData" and not ru:
                    # Windows portable marker. Nothing from an existing profile may enter.
                    if next(f.iterdir(), None) is not None:
                        raise ValueError("Portable UserData must be empty")
                elif rel in {"iconengines", "imageformats", "jars", "platforms", "styles", "tls"} or rel in extra_dirs:
                    directories.append(f)
                else:
                    raise ValueError(f"Unexpected stage folder: {rel}")
            else:
                files.append(f)
            if len(files) > 70:
                raise ValueError("Exceeded audit bounds")
    for f in sorted(files):
        rel = f.relative_to(stage).as_posix()
        st = checked(f)
        if st.st_size > 120_000_000 or len(names) >= 70:
            raise ValueError("Exceeded audit bounds")
        if rel in BINARIES:
            pe_x64(f)
            reject_debug(f)
            if sha(build_dir / f.name) != sha(f):
                raise ValueError("Stale deployment EXE")
            binaries[rel] = imports(f)[0]
        elif ALLOW_PLUGIN.fullmatch(rel) or rel.lower() in KNOWN_QT:
            pe_x64(f)
            source = (SDK / "plugins" / rel) if "/" in rel else (SDK / "bin" / rel)
            if sha(source) != sha(f):
                raise ValueError(f"Unverified Qt dependency: {rel}")
            binaries[rel] = imports(f)[0]
            if "/" not in rel:
                local.add(rel.lower())
        elif rel in JARS:
            if sha(build_dir / rel) != sha(f):
                raise ValueError(f"Helper did not come from this source build: {rel}")
            with zipfile.ZipFile(f) as jar:
                entries = jar.infolist()
                if not 1 <= len(entries) <= 150 or sum(e.file_size for e in entries) > 4_000_000:
                    raise ValueError(f"Unexpected local launcher helper: {rel}")
                files = []
                for item in entries:
                    path = item.filename
                    if (path.startswith("/") or "\\" in path or ".." in path.split("/")
                            or not re.fullmatch(r"[a-zA-Z0-9._$/-]{1,140}", path)
                            or path.lower().endswith((".exe", ".dll", ".ps1", ".py", ".sh", ".bat", ".jar"))):
                        raise ValueError("Disallowed helper JAR entry")
                    if path.endswith(".class"):
                        files.append(path)
                if not files or jar.testzip() is not None:
                    raise ValueError("Invalid launcher helper archive")
                jars[rel] = len(files)
        elif rel in SUPPORT:
            if st.st_size > 16384:
                raise ValueError(f"Unexpected configuration file size: {rel}")
            data = f.read_text(encoding="utf-8-sig")
            if re.search(r"(?i)https?://|[a-z]:[\\/]|@|password|token", data):
                raise ValueError(f"Unexpected parameter in config: {rel}")
            config[rel] = True
        elif rel in extras:
            if sha(f) != extras[rel]:
                raise ValueError(f"Approved legal/locale data differs by SHA-256: {rel}")
        else:
            raise ValueError(f"Unexpected delivery file: {rel}")
        names[rel] = sha(f)
    if expected_install - names.keys():
        raise ValueError("Incomplete native fallback stage")
    sysdir = Path(os.environ["SystemRoot"]).resolve(strict=True) / "System32"
    all_names = set.union(*binaries.values())
    for name in all_names - local:
        if not name.startswith(("api-ms-win-", "ext-ms-win-")) and (
                name.startswith("qt6") or not (sysdir / name).is_file()):
            raise ValueError(f"Unresolved staged DLL: {name}")
    if expected_public_client_id_sha256 is not None:
        if stage.name not in PUBLIC_ID_STAGES:
            raise ValueError("Public-ID opt-in is only for explicitly named reviewed build stages")
        if "qt6networkauth.dll" in all_names or "qt6networkauth.dll" in local:
            raise ValueError("Device-only deployment includes legacy Qt NetworkAuth runtime")
        if not binary_has_public_id((stage / "deepfreeze.exe").read_bytes(), expected_public_client_id_sha256):
            raise ValueError("Approved public ID was not found in the exact branded PE")
    redistributable = sorted(dll for dll in all_names if re.fullmatch(r"(?:msvcp|vcruntime|concrt)140(?:_[0-9]+)?\.dll", dll))
    packaged_plugins = sorted(rel for rel in binaries if ALLOW_PLUGIN.fullmatch(rel))
    return {"files": len(names), "stage": stage.name, "x64_pe": len(binaries),
            "unique_imports": len(all_names), "embedded_owned_helpers": jars,
            "empty_production_provider_values": sensitive_flags(expected_public_client_id_sha256, build_dir),
            "public_msa_id_sha256": expected_public_client_id_sha256,
            "vc_redistributable_dependency_must_be_installed_on_target": redistributable,
            "verified_qt_runtime_dlls": sorted(local), "verified_qt_plugins": packaged_plugins,
            "configuration_files": len(config), "approved_notice_or_locale_files": len(extras), "sha256": names, "runtime_verified": False}

if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--stage", choices=("stage", *sorted(PUBLIC_ID_STAGES)), required=True)
    cli.add_argument("--expect-notices", action="store_true")
    cli.add_argument("--expect-ru", action="store_true")
    cli.add_argument("--expect-public-client-id-sha256", help="Approved public ID digest; never pass a credential")
    cli.add_argument("--notices-manifest-sha256", help="Pinned Qt5 stage-specific legal manifest digest")
    args = cli.parse_args()
    if (args.stage in PUBLIC_ID_STAGES) != bool(args.expect_public_client_id_sha256):
        cli.error("The named reviewed stage requires the explicit approved public ID digest")
    print(json.dumps(scan_stage(ROOT / "build-private" / args.stage, args.expect_notices, args.expect_ru,
                               args.expect_public_client_id_sha256,
                               notices_manifest_sha256=args.notices_manifest_sha256), indent=2))

#!/usr/bin/env python3
"""Build a source-only notice packet for the private Windows Qt smoke stage.

No network, package/archive generation, checkout changes or launcher process.
Run from any directory. The fresh output is never inside the stage.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import stat
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
QT = "6.11.2"
PIN = "9e44e925e7c8b16e2935de3e6878483afef8b032"
BUILD = Path("build-private")
ASSET_FILES = (
    "program_info/io.github.BrainMcLore.DeepFreeze.svg",
    "program_info/deepfreeze.ico",
)
VCPKG_PORTS = ("bzip2", "cmark", "libarchive", "liblzma", "libqrencode",
               "lz4", "lzo", "tomlplusplus", "zlib", "zstd")
QT_RUNTIME = {
    "Qt6Core.dll": ("qtbase", "Core"),
    "Qt6Gui.dll": ("qtbase", "Gui"),
    "Qt6Network.dll": ("qtbase", "Network"),
    "Qt6NetworkAuth.dll": ("qtnetworkauth", "NetworkAuth"),
    "Qt6OpenGL.dll": ("qtbase", "OpenGL"),
    "Qt6Svg.dll": ("qtsvg", "Svg"),
    "Qt6Widgets.dll": ("qtbase", "Widgets"),
    "Qt6Xml.dll": ("qtbase", "Xml"),
    "iconengines/qsvgicon.dll": ("qtsvg", "QSvgIconPlugin"),
    "imageformats/qgif.dll": ("qtbase", "QGifPlugin"),
    "imageformats/qicns.dll": ("qtimageformats", "QICNSPlugin"),
    "imageformats/qico.dll": ("qtbase", "QICOPlugin"),
    "imageformats/qjpeg.dll": ("qtbase", "QJpegPlugin"),
    "imageformats/qsvg.dll": ("qtsvg", "QSvgPlugin"),
    "imageformats/qtga.dll": ("qtimageformats", "QTgaPlugin"),
    "imageformats/qtiff.dll": ("qtimageformats", "QTiffPlugin"),
    "imageformats/qwbmp.dll": ("qtimageformats", "QWbmpPlugin"),
    "imageformats/qwebp.dll": ("qtimageformats", "QWebpPlugin"),
    "platforms/qwindows.dll": ("qtbase", "QWindowsIntegrationPlugin"),
    "styles/qmodernwindowsstyle.dll": ("qtbase", "QModernWindowsStylePlugin"),
    "tls/qcertonlybackend.dll": ("qtbase", "QTlsBackendCertOnlyPlugin"),
    "tls/qschannelbackend.dll": ("qtbase", "QSchannelBackendPlugin"),
}
LAUNCHER_FILES = {
    "deepfreeze.exe", "deepfreeze_filelink.exe", "jars/JavaCheck.jar",
    "jars/NewLaunch.jar", "jars/NewLaunchLegacy.jar",
}
KNOWN_CONFIG = {"qt.conf", "qtlogging.ini", "portable.txt"}
COPIED_LICENSES = {
    "LICENSE": "LICENSE",
    "COPYING.md": "COPYING.md",
    "LICENSES/LGPL-3.0.txt": "libraries/libnbtplusplus/COPYING.LESSER",
    "LICENSES/qdcss-LGPL-3.0.txt": "libraries/qdcss/LICENSE",
    "LICENSES/Prism-branding-CC-BY-SA-4.0.txt": "program_info/LICENSE",
}
SOURCE_LICENSE_SHA256 = {
    "LICENSE": "3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986",
    "COPYING.md": "9729ddd9ab5896561e181ef8e1d4271f938e4f9716df0053aa6ccc41381fd40e",
    "LICENSES/LGPL-3.0.txt": "da7eabb7bafdf7d3ae5e9f223aa5bdc1eece45ac569dc21b3b037520b4464768",
    "LICENSES/qdcss-LGPL-3.0.txt": "edb0a7b1f2bb8395fe2d6b0b2fc331f0a18e7ce81bf8bddaa5e4625f4ad6323e",
    "LICENSES/Prism-branding-CC-BY-SA-4.0.txt": "a3fc252f1ffc03ad4fd52b767debdbe91207be6c91e9d183a7c9b81002ac6776",
}


def safe_path(relative: str | Path, *, directory: bool = False) -> Path:
    relative = Path(relative)
    if relative.is_absolute() or relative.drive or any(
        p in ("", ".", "..") or ":" in p for p in relative.parts
    ):
        raise ValueError("path must be inside the checkout")
    full = ROOT
    for part in relative.parts:
        full /= part
        attr = full.lstat()
        if stat.S_ISLNK(attr.st_mode) or (
            getattr(attr, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT
        ):
            raise ValueError("symlink/reparse point in input")
    if (directory and not full.is_dir()) or (not directory and not full.is_file()):
        raise ValueError("unexpected input file type")
    return full


def read_input(relative: str | Path, maximum: int = 4_000_000) -> bytes:
    full = safe_path(relative)
    with full.open("rb") as file:
        data = file.read(maximum + 1)
    if not data or len(data) > maximum:
        raise ValueError("empty or oversized input")
    return data


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def stage_inventory(relative: Path) -> set[str]:
    path = safe_path(relative, directory=True)
    expected = set(QT_RUNTIME) | LAUNCHER_FILES
    subdirs = {p.split("/")[0] for p in expected if "/" in p}
    names = set()
    for entry in path.iterdir():
        # Never inspect an application's data or another packet in the stage.
        if entry.name == "UserData":
            continue
        if entry.name in subdirs:
            child_dir = safe_path(relative / entry.name, directory=True)
            for child in child_dir.iterdir():
                name = f"{entry.name}/{child.name}"
                if name not in expected:
                    raise ValueError("unknown runtime item; review stage closure")
                safe_path(relative / name)
                names.add(name)
        elif entry.name in expected | KNOWN_CONFIG:
            safe_path(relative / entry.name)
            names.add(entry.name)
        else:
            raise ValueError("unknown stage item; review stage closure")
    if expected - names:
        raise ValueError("runtime items missing; inspect the target stage")
    return names - KNOWN_CONFIG


def sbom_packages(data: bytes) -> dict[str, set[str]]:
    records: dict[str, set[str]] = {}
    current = ""
    for line in data.decode("utf-8-sig").splitlines():
        if line.startswith("PackageName: "):
            current = line.removeprefix("PackageName: ")
        elif line.startswith("PackageLicenseDeclared: ") and current:
            expression = line.removeprefix("PackageLicenseDeclared: ")
            if re.fullmatch(r"[a-zA-Z0-9 .()+-]{1,140}", expression):
                records.setdefault(current, set()).add(expression)
        elif line.startswith("FileName: "):
            current = ""
    return records


def qt_notice(names: set[str]) -> bytes:
    metadata = {}
    runtime = {}
    for component in sorted({QT_RUNTIME[n][0] for n in names if n in QT_RUNTIME}):
        base = f"{component}-{QT}.spdx"
        source = BUILD / "qt-6112-msvc2022_64" / "sbom" / base
        data = read_input(source)
        metadata[base] = {"sha256": sha256(data)}
        declarations = sbom_packages(data)
        for name in sorted(names):
            module, package = QT_RUNTIME.get(name, ("", ""))
            if module != component:
                continue
            terms = declarations.get(package, set())
            if len(terms) != 1 or terms == {"NOASSERTION"}:
                raise ValueError("missing/ambiguous Qt component declaration")
            if name == "Qt6NetworkAuth.dll" and terms != {"LicenseRef-Qt-Commercial OR GPL-3.0-only"}:
                raise ValueError("unexpected QtNetworkAuth license declaration")
            runtime[name] = {"module": component, "package": package,
                             "declared": next(iter(terms))}
    # Write only the evaluated fields. Raw SDK SBOMs can contain path,
    # identity, and build data and are intentionally not redistributed.
    return (json.dumps({
        "qt_version": QT,
        "purpose": "Component declarations, not complete third-party terms",
        "source_sbom_sha256": metadata,
        "runtime": runtime,
    }, indent=2, sort_keys=True) + "\n").encode()


def notice(assets: dict[str, str], with_apache: bool) -> bytes:
    asset_lines = "\n".join(f"- {name} (SHA-256: {digest})"
                            for name, digest in sorted(assets.items()))
    apache_note = (
        "The full Apache-2.0 text is in LICENSES/Apache-2.0.txt. Preserve the "
        "original attribution and NOTICE terms for each applicable component."
        if with_apache else
        "A verified complete Apache-2.0 text is not in this offline packet. "
        "Supply it alongside applicable attribution and NOTICE material."
    )
    return f"""# Deep Freeze Launcher — private test build notices

Independent Windows Qt fork of Prism Launcher 12.0.0. Upstream source:
https://github.com/PrismLauncher/PrismLauncher/tree/{PIN}.
Not endorsed by the upstream projects. See LICENSE and COPYING.md for
Prism, PolyMC, MultiMC and other notices. No upstream notices were replaced.

Deep Freeze changes dated 2026-12-15 include new launcher branding,
the Deep Freeze UI/theme, Windows startup isolation and private QA.
Fork attribution is separate from original authorship. The new synthetic
Deep Freeze icons are GPL-3.0-only under the fork's license decision:
{asset_lines}

Prism branding retained in the source is governed by its own CC BY-SA
4.0 notice. Qt runtime pieces have differing terms, listed by component
in LICENSES/Qt-runtime-declarations.json. QtNetworkAuth is provided under
GPL-3.0-only for this open-source build; not under LGPL. The GPL text is
LICENSE. For rainbow choose the LGPL v3 option permitted by the original
GNU Library GPL v2-or-later headers. Keep the copyright notices found in
COPYING.md and in those sources; the upstream empty COPYING.LIB is not a
license text. LGPL-3.0.txt supplies the applicable v3 text. The Java
launcher classpath exception remains as described in COPYING.md.

## Incomplete — not a distribution clearance

- Supply the exact corresponding source and build/install scripts for
  the final revision of this launcher, Java helpers, Qt dependencies,
  plugins and applicable linked libraries; include preferred editable
  assets and generation steps. Preserve license and attribution notices.
- For Qt, retain matching module/plugin and bundled third-party license
  texts and applicable LGPL replacement/source information. The selected
  SDK declarations and their hashes are evidence, not the complete Qt
  notices. Review embedded libraries (including image codecs) separately.
- {apache_note}
- Preserve the exact vcpkg dependency sources (including transitive
  static components). Audit any later runtime change; Windows CRT
  redistribution, if needed, is separate.
- No Qt or Prism Russian translation is included here. No keys, accounts,
  private paths, server files, SDK archives or raw environment are included.
""".encode()


def check_text(data: bytes) -> None:
    text = data.decode("utf-8-sig")
    if not text.strip() or "\0" in text:
        raise ValueError("invalid or empty notice")
    if re.search(r"(?im)(?:[a-z]:[\\/](?:Users|Documents|Program Files|Windows)[\\/]|"
                 r"(?:^|[\s\x22\x27])/(?:home|Users|mnt|workspace)/)", text):
        raise ValueError("private path in notice input")


def build(stage: Path, output: Path, with_apache: bool = False) -> list[str]:
    names = stage_inventory(stage)
    files = {dest: read_input(src) for dest, src in COPIED_LICENSES.items()}
    for name in files:
        files[name] = files[name].replace(b"\r\n", b"\n")
        if sha256(files[name]) != SOURCE_LICENSE_SHA256[name]:
            raise ValueError("pinned source license changed")
    for port in VCPKG_PORTS:
        files[f"LICENSES/vcpkg/{port}.txt"] = read_input(
            BUILD / "deps/x64-windows/share" / port / "copyright"
        )
    for source in ("libraries/rainbow/include/rainbow.h", "libraries/rainbow/src/rainbow.cpp"):
        if b"version 2 of the License, or (at your option) any later version." not in read_input(source):
            raise ValueError("rainbow license notice changed")
    if b"GNU LESSER GENERAL PUBLIC LICENSE" not in files["LICENSES/LGPL-3.0.txt"]:
        raise ValueError("expected full LGPLv3 text")
    assets = {name: sha256(read_input(name)) for name in ASSET_FILES}
    if with_apache:
        apache = read_input(BUILD / "ru-local/LICENSE", maximum=32_768)
        if sha256(apache) != "a8ad31b1c3f40dca5a84119351b8fa8ddc868edd77fad8a8ebf6d8f2d16fa4ae":
            raise ValueError("pinned Apache-2.0 text changed")
        files["LICENSES/Apache-2.0.txt"] = apache
    files["NOTICES.md"] = notice(assets, with_apache)
    files["LICENSES/Qt-runtime-declarations.json"] = qt_notice(names)
    files["LICENSES/runtime-inventory.txt"] = ("\n".join(sorted(names)) + "\n").encode()
    for data in files.values():
        check_text(data)
    files["NOTICE-FILES.sha256"] = "".join(
        f"{sha256(data)}  {name}\n" for name, data in sorted(files.items())
    ).encode()

    parent = safe_path(BUILD, directory=True)
    dest = parent / output.name
    dest.mkdir()  # do not mix packets or overwrite files
    for name, data in sorted(files.items()):
        path = dest / name
        path.parent.mkdir(parents=True, exist_ok=True)
        with path.open("xb") as file:
            file.write(data)
    return sorted(files)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", default="stage", help="stage directory basename")
    parser.add_argument("--output", required=True, help="fresh notices-* basename")
    parser.add_argument("--with-apache", action="store_true",
                        help="include the pinned local Apache-2.0 text, not the catalog")
    args = parser.parse_args()
    if not re.fullmatch(r"stage(?:-[a-z0-9-]{1,36})?", args.stage):
        parser.error("invalid stage basename")
    if not re.fullmatch(r"notices-[a-z0-9-]{1,48}", args.output):
        parser.error("invalid output basename")
    try:
        files = build(BUILD / args.stage, Path(args.output), args.with_apache)
    except (OSError, ValueError, UnicodeError) as error:
        # Filesystem exceptions may contain absolute paths; print class only.
        if isinstance(error, (OSError, UnicodeError)):
            parser.exit(1, f"Notice packet stopped: {type(error).__name__}\n")
        parser.exit(1, f"Notice packet stopped: {error}\n")
    print(f"Private notice packet: build-private/{args.output}")
    print(f"Included {len(files)} files including the SHA-256 manifest.")
    print("INCOMPLETE: see NOTICES.md; not a redistribution clearance.")


if __name__ == "__main__":
    main()

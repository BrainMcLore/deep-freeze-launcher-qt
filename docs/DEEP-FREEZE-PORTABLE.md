# Deep Freeze Launcher — portable license and locale checks

Source audit, 2026-12-15. Prism Launcher 12.0.0 pin
`9e44e925e7c8b16e2935de3e6878483afef8b032`; Qt SDK 6.11.2 MSVC x64.
This is a private build gate, not permission to publish a package or share
source, account data, or third-party assets.

## What exists locally

- The source has the upstream [GPLv3 text](../LICENSE) and
  [attribution notices](../COPYING.md), plus the launcher Java classpath
  notice (the `libraries/launcher/LICENSE` Git symlink points at the
  root license), `libraries/qdcss/LICENSE` (LGPLv3),
  `libraries/libnbtplusplus/COPYING` and `COPYING.LESSER` in the checked
  out dependency, and [upstream branding terms](../program_info/LICENSE).
  Keep file-level notices as well. `libraries/rainbow/COPYING.LIB` is an
  **empty upstream file**. The two rainbow source headers and `COPYING.md`
  specify GNU Library GPL v2 or later; supply the matching full text for
  the chosen license route, not the empty placeholder. See
  [the attribution inventory](DEEP-FREEZE-NOTICES.md).
- Qt SDK ships `sbom/<module>-6.11.2.spdx` and selected
  `*.source.spdx`, but no verified complete GPL/LGPL text bundle under
  its runtime/share/doc paths. Some license files under
  `share/qt6/wayland` cover individual protocols instead and don't
  satisfy a Qt Windows runtime package. Use the actual linked and deployed
  module/plugin records. The SDK's module-level entries are not uniform:
  the packaged **QtNetworkAuth** is listed GPL-3.0-only or commercial,
  not LGPL; Qt Base/GUI/Widgets, SVG and image-format runtime entries
  include LGPL-3.0-only or GPL alternatives. Record the elected terms
  separately from build tools, Qt source subcomponents, and bundled
  Qt plugins. A system DLL or build-only tool is not an app DLL.
- vcpkg's installed `share/<port>/copyright` files are present for
  cmark, libarchive, libqrencode, bzip2, liblzma, lz4, lzo, zlib, zstd,
  tomlplusplus and build-only ports. Copy the full text only for the
  ports actually linked or shipped and any transitive companion code.
  Include statically linked components in the audit, even without a
  separate DLL.
- At inspection no completed `build-private/stage` existed, and no
  `LICENSES` directory was found alongside the private build executables.
  The linked `deepfreeze.exe` PE imports Qt6 Core, Gui, Widgets, Network,
  NetworkAuth, OpenGL and Xml, plus Windows/CRT libraries. That is a
  lower bound: runtime Qt plugins and static code must be inventoried in
  the actual stage. The launcher CMake deployment step
  copies runtime dependencies; it does not install a complete notice
  packet and explicitly sets `NO_TRANSLATIONS`. A later stage must be
  audited, regardless of tests passing.

A subsequent check of the internal Windows `stage-pre-hardening` directory
found eight Qt DLLs (including QtSvg loaded by a plugin), 14 plugins across
platforms, styles, TLS, image formats and icon engines, and three Java
JARs (JavaCheck, NewLaunch and NewLaunchLegacy). No LICENSE, COPYING, NOTICE,
SPDX, or portable marker was present. Do not copy this temporary stage as a
portable artifact. Re-audit a newly staged post-hardening build.

## Minimal proposed portable packet

Place these alongside the **staged executable** and audit the rebuilt
staging directory before any distribution:

```text
LICENSE                       upstream GPLv3, exact text
COPYING.md                    upstream composite notices, exact text
NOTICES.md                    independent-fork notice; author/date and delta
LICENSES/
    Apache-2.0.txt            retained Apache code, and RU upstream if included
    LGPL-3.0.txt              Qt modules under LGPLv3, libnbt++, qdcss as applicable
    LGPL-2.0.txt              rainbow v2 option if elected, with holder notices
    <other-license-texts>     e.g. LGPL-2.1 for libqrencode; asset licenses as used
    Qt-6.11.2/                actual runtime/component/3rd-party texts and notices
    vcpkg/                    actual linked/redistributed port copyright files
    ATTRIBUTION.md            map the contents to exact versions and vendored files
SOURCE.md                     corresponding-source access/delivery instructions
```

Include the Java exception for the helper JAR; don't treat it as a new
license for other code. Include Qt GPLv3 text and corresponding source
for GPL Qt modules, and comply separately with the applicable LGPL
conditions for LGPL Qt runtime pieces, including corresponding library
source and lawful replacement of the dynamic libraries. A link to Qt SDK
downloads alone does not establish access to the matching sources and
third-party configuration. Technical inventory: hash final DLLs/plugins
and binaries, inspect imported DLL names and configure options, match the
deployed Qt SDK hashes and source IDs, audit retained asset/compiled
resources (icon themes, shaders, logos), and check matching dependency
sources/notices. If bundling CRT files, check the exact redistributable's
terms and include applicable notices. Do not copy Qt developer tools or
other unused dependencies into the portable package to fill missing text.

For the Deep Freeze kitten icon use GPL-3.0-only per the fork's
licensing decision. In `NOTICES.md` name
`program_info/io.github.BrainMcLore.DeepFreeze.svg` and
`program_info/deepfreeze.ico` as fork assets separate from Prism artwork.
Both are generated from `program_info/deepfreeze-kitten.png` by
`qa/deep-freeze/generate_icon.py`. Include their preferred editable sources and reproducible generation
steps in the corresponding source. Do not represent a source SVG as
proof that a separately generated ICO is derived byte-for-byte from it:
record the actual generation recipe, dependencies and asset hashes.
[program_info/LICENSE](../program_info/LICENSE) remains the upstream
CC BY-SA 4.0 notice for upstream branding, not a basis for reassigning
that work to the fork. Do not remove authorship or upstream modification
notices from retained assets.

Corresponding source must track the actual private binary revision and
build/install configuration, including patches and required third-party
source; exclude keys, tokens and real user data. Publish nothing without
separate approval. Only mark stage compliance after comparing the final
file inventory and contents against this checklist.

## Russian localization: current runtime contract

Applications use the relative data-root directory `translations/`;
Qt widget translations use `QLibraryInfo::TranslationsPath` instead.
English `en_US` is built in. There is no tracked official launcher
`ru.po`, `mmc_ru.qm` or translation index in the pinned launcher source.
The local Qt SDK contains the Russian Qt catalogs; these cover
Qt widgets, **not** Prism/Deep Freeze strings. CMake does not stage them
automatically here. To deploy Qt Russian, verify the installed
`QLibraryInfo::TranslationsPath` and ship the actual Qt catalog files
and their licenses. The 102-byte `qt_ru.qm` umbrella in this SDK
names `qtbase_ru.qm` and `qtmultimedia_ru.qm` as dependencies.
Do not copy the SDK translation folder wholesale.

In [TranslationsModel.cpp](../launcher/translations/TranslationsModel.cpp),
the launcher requires local `translations/index_v2.json` before scanning
for catalog files. The index has `file_type: "MMC-TRANSLATION-INDEX"`,
integer `version: 2` and `languages` object. The exact locale key's
entry supplies `file`, integer byte `size`, and `sha1`; translated,
untranslated and fuzzy counts are metadata. An unknown
`mmc_<key>.qm` is ignored, even when present; a local `<key>.po` adds
its own locale after the index exists, and wins when both formats exist.
Only official assets should be called upstream translations. The URL
component in the official index is a remote blob name, not the local
filename. Upstream's loader checks SHA-1 against the fetched index; that
is not a publisher signature. Retain an additional SHA-256 for the
private evidence record.

`Language=ru` is a setting, not proof the catalog installed. The model
constructor reads it and scans files but does not call `selectLanguage`.
The actual translators are installed on manual selection, on a watched
directory change, or after successful retrieval/selection. Under current
code, an offline clean start may remain English when the index request
fails, even if a cached selector says Russian. For a future offline QA,
use the genuine official index and `mmc_ru.qm` as an isolated pair,
trigger the supported explicit language selection, and assert known
translated Prism strings. For a cold-start guarantee, separately review
local translator application at initialization and test startup plus a
second offline start. New fork strings won't exist in an upstream
catalog unless deliberately mapped to existing translation keys or
translated in fork-specific catalog sources. Mixed-language UI is not
complete Russian localization.

[PrismLauncher's official translation repository](https://github.com/PrismLauncher/Translations)
identifies its catalogs as Apache-2.0 and includes Russian `ru.ts`.
If a verified artifact is later selected for redistribution, retain the
[official license](https://github.com/PrismLauncher/Translations/blob/5d03ff2a1032fdd2b5754d85d16fa7056a498277/LICENSE),
translation contributors' attribution and catalog provenance, note any
fork changes, and verify compatibility with the pinned launcher plus
the exact locale used by the fork.

### Verified local QA sample (not bundled)

The official i18n host served the v2 index and its referenced Russian
blob on 2026-12-15. Both requests were read-only HTTPS without redirects.
The opaque filename `5d2904ac82c7365262113fea75a5ce18aed2a9b0.class`
matched the index's SHA-1; it is **not** a Java executable class. The
content was validated as 376,601 bytes with Qt QM magic and the exact
index SHA-1, then named `mmc_ru.qm` only in `build-private/ru-verified/`.
The paired 22,989-byte index has SHA-256
`0c7e1a1870c6ca3d81f178fd51b5255c97446165962d8dafbb461b11ab1f731e`;
the catalog has SHA-256
`d7fafc284f93098c85be78bbc279ef4b915776d3e275a523f4ac855fe3e1db0b`.
No installer or launcher loaded these bytes during this audit. They
validate the official input format and integrity against the downloaded
index, not runtime coverage or compatibility with all strings at the
Prism 12.0.0 pin. The moving CDN does not expose a source revision in
the checked record; the official translation repository's Apache-2.0
license is known, but don't treat a current repository commit as proof
that this exact build was produced from it.

## Reproducing the private notice packet

Use `python -B qa/deep-freeze/prepare_notices.py --stage stage --output notices-local --with-apache`
from this checkout once the baseline stage inventory is present. The tool
only reads allowlisted inputs. It never opens `UserData`; it rejects changed
runtime closure, links/reparse points, empty license files and a preexisting
output. `--with-apache` uses only the validated pinned local translation
repository's Apache-2.0 license text, not the translation itself. Without
that flag the generated notice reports the missing complete Apache text.
Copy only the listed files and manifest after validating their SHA-256
against the fresh stage and obtaining the applicable approval. Never mix
two notice packets.

`build-private/notices-20261215-b` contains 20 files including
`NOTICE-FILES.sha256`, whose SHA-256 is
`25265adb7553dbecc725153c96e03a1a0a08c9edc25282b97f41e769e6ea8252`.
The earlier `-a` packet is unchanged, with the original Apache-text gap.
The generated Qt runtime JSON includes only allowlisted package declarations
and source SBOM fingerprints; it is not the full collection of Qt
third-party notices. The packet still excludes exact corresponding sources
and unresolved full third-party terms. For rainbow it elects the LGPLv3
option permitted by the GNU Library GPL v2-or-later headers and supplies
the verified full LGPLv3 text; it does not ship the empty COPYING.LIB.

## Pinned Russian candidate for offline QA

Unlike the moving-CDN QA sample above, the candidate in
`build-private/ru-local` comes from
[PrismLauncher/Translations at a fixed commit](https://github.com/PrismLauncher/Translations/tree/5d03ff2a1032fdd2b5754d85d16fa7056a498277).
The immutable source `ru.ts` and complete Apache-2.0 `LICENSE` from the
official repository matched their Git blob IDs and sizes listed by the
official root tree endpoint. The original XML header identifies Qt TS
2.1 / ru_RU without a conflicting licensing header. The input XML was
bounded and rejected unexpected declarations/entities. The unchanged
source was built with the verified local Qt 6.11.2 `lrelease -nounfinished`
(no launcher execution). The generated local index has only `ru`, with
the exact byte size and SHA-1 of the compiled catalog, and names the local
`mmc_ru.qm` file rather than a CDN object.

| File relative to `build-private/ru-local` | Bytes | SHA-256 |
| --- | ---: | --- |
| `index_v2.json` | 274 | `8cc83b6917e6f156bb18408087e7dddef69a7f5c9728d2719633467665dc3a8d` |
| `mmc_ru.qm` | 376,474 | `c04a22abcb677c17167c9e57ad8e4e76796b8f293693a6d055d437da8512c252` |

The TS has 2,452 finished, four nonempty unfinished and seven untranslated
active messages; obsolete/vanished messages were excluded from counts.
A stable native QA check is context `LanguageWizardPage`, source
`Language`, expected `Язык` after selecting Russian. These input counts
do not assert complete translation of fork-only text or a successful
runtime selection. The `notices/` directory has the Apache license text,
attribution and source/compiled proofs, with manifest SHA-256
`a67d65a99fb87cf3d20f1e1e4048d32110be4a8325e39babbb0cf0f6084c9f17`.
Only after successful separate native QA and explicit approval should the
pair be staged in isolated `UserData/translations`, alongside its notice
packet in the approved launcher license tree, not in an existing profile.

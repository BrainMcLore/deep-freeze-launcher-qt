# Independent Windows release acceptance

These checks are separate gates. A green Git/source, manifest, installer-core
or wizard check is not a passing launcher startup, Microsoft-account sign-in,
Minecraft launch, compatibility test, redistribution permission, or release
authorization. Do not run a normal launcher or touch a real profile to fill a
test gap.

## Exact baseline and corresponding source

The independent starting comparison uses the reviewed checkpoint-6 app ZIP only
(the complete archive digest is built into the auditor). The two original
DataPackParse test fixtures must remain tracked despite Git ignore rules. The
corrected baseline was 1,939 exact app blobs and 47 vendored libnbt++ files with
only CRLF-to-LF normalization; one provenance file was new. There were no
workflows in that baseline. To repeat on the frozen baseline HEAD:

```powershell
python -I -B release/qa/audit_export.py <exact-head> --checkpoint-6-app-kit <verified-app-source-zip>
```

At release, rerun without the legacy-comparison switch against the exact
public candidate commit, and separately review intended changes relative to
the corrected baseline. Audit commit/archive omissions, directory aliases,
untracked materials not copied, author metadata, workflows, upstream notices,
icons and generation sources. Secret/path scanning has bounded heuristics; it
is not a blanket proof of absence. Never print detected credential values.
No checkout, code execution from data, provider request, remote change or
publication follows from this audit.

The old private build kit is not automatically the source kit for the public
installer. The [GNU GPLv3 license](https://www.gnu.org/licenses/gpl-3.0.html)
describes Corresponding Source in section 1 and network distribution conditions
in section 6. The release must pair the exact object code with its matching
preferred source, build/install scripts and instructions. Prefer source
downloads alongside the binary at equivalent access with no extra charge.
Record the exact launcher, installer, Java helper and dependency source parts,
editable original artwork and generation steps, pinned toolchain inputs
and Qt DLL/plugin module and embedded-library notices. Include existing Prism,
PolyMC, MultiMC, individual authors, Java linking exception, and affected
Apache, LGPL, icon and Russian catalog notices. Keep fork credit distinct from
upstream authorship. Do not treat a private checksum offer, local build folder,
unavailable dependency, or the old app-only recipe as the new release offer.

## Reference catalog versus redistribution

The reference-only catalog pins 26.4 / Loader 0.20.1 / Java 25 and exactly two
publisher assets. Independent checks of the [Fabric API published assets](https://github.com/FabricMC/fabric-api/releases/expanded_assets/0.169.3%2B26.4)
and [Ping Wheel published assets](https://github.com/LukenSkyne/Minecraft-Ping-Wheel/releases/expanded_assets/v1.12.1-fabric-26.4)
matched their publisher SHA-256 records. Their respective pinned
[Apache-2.0](https://raw.githubusercontent.com/FabricMC/fabric-api/f3bf805d92ce681953c7971e15c9105eef7692cd/LICENSE)
and [MIT](https://raw.githubusercontent.com/LukenSkyne/Minecraft-Ping-Wheel/e68198f0ff5d8e72865f6d25952d0b01141af780/LICENSE)
license sources were checked, as were the source metadata and tag commit links.
The offline reference checker passed 15 negatives. Neither asset was downloaded
or opened. No JAR, game content, packs, private fingerprints, settings or actual
owner profile is in the catalog. Launcher and installer must not consume it.
The clean binary distribution contains **zero game mods**. Owned technical Java
launcher helpers are a separate matter. Temporary pings/sound are source-level
evidence only; radial wheel, multiplayer and exact private-pack parity remain
unverified. No rights in audio, other assets, or later contents are inferred.

## Installer policy and independent exact runtime gate

The shadow engine entry `runForTest` is compiled only into
`DeepFreezeInstallerSmoke`, with `DEEP_FREEZE_INSTALLER_TEST`. It must never be
present in a shipped Setup EXE. Give it one newly created, empty ordinary
`build-private/qa/setup-run-<32 lowercase hex>` directory. Its "EXE", vault,
options and other data are inert synthetic text. Reparse/application scope and
the exact integrity/dependency seal must be reviewed before any invocation.
Capture the process result and exact `installer-core.ok` bytes. Do not claim a
run from a compile, static audit, or source snapshot.

| Case | Required observable result |
| --- | --- |
| Clean fixed owner-only install | Exact approved inert payload and manifest in the owned app namespace, native state/version correct, separate empty ordinary data root ready for actual launch. No automatic provider access, auth, Java, game, file association, shortcut or other system integration unless independently authorized. |
| Native application data-root agreement | The production executable layout and installer agree on the per-user canonical program/data roots. Invalid owner marker, reparse, explicit override in installed mode and conflicting root fail without choosing a backup profile. Portable paths remain separate. Distinguish native resolver/engine instrumentation from a real compiled launcher smoke. |
| Upgrade and fault/rollback | Inert version A to B via actual engine; keep exact user options/world/data and identity sentinel. Inject activation failure before B becomes active: the full A tree and receipt return unchanged and no temporary active app is exposed. Duplicate package reports Already Current; unknown/downgrade policy must be explicit. |
| Deliberate uninstall | Remove only proven owned program files and exactly approved product-owned API-derived identity artifacts, not arbitrary data. Preserve synthetic unrelated siblings, ordinary options/configuration and user-created world/files. A nonregular/reparse/linked/ambiguous identity target must stop without broad deletion. |
| Boundaries | Cancel during Verify/Stage only; installed tree and nonidentity data unchanged; no fake progress or cancel in Commit. Reject a locked install, unowned target, modified app, duplicate JSON keys, case/path/ADS aliases, oversize, hash mismatch or extra payload. Keep ordinary Windows user installation and profiles untouched during QA. |

Uninstall acceptance is **red for complete API-data deletion** until storage
ownership and disposition are verified for the protected vault, derived
skin/cape/index/cache data, optional UUID selections and shortcuts or other
logs/metadata. A passing vault-only fixture is intentionally narrower. Do
not delete a whole skin directory, options file, log tree, instance or profile
as a substitute for proving ownership of exact API-derived records. Do not
assume Microsoft revocation merely from local deletion.

The native Qt wizard must separately pass keyboard/cancel/default confirmation,
RU/EN, high contrast, 100/150/200% DPI and truthful terminal-result checks in an
isolated test build. To validate the distributed entry point, review the exact
frozen GUI/package separately, with a dedicated temporary current-user target
and no other profiles/processes. Record what could not be exercised.

## Final artifact admission

Recheck SHA-256, bounded member inventory/CRC, no links or aliases, source
manifest, actual notice coverage, runtime/import closure, app bytes across
installers/portable files, no QA bootstrap or debug paths, and no bundled
personal configuration, API identity records, or local-only assets. In
particular no gaming account claim comes from displaying a device-code dialog.
Blank generic/CI provider values and deliberate public AppID opt-in are distinct
build modes. An owner-approved public identifier is not a client secret, but it
does not prove vendor/Minecraft Java Game Services permission or licensed
ownership. Authentication/game checks and any external action remain outside
this QA harness.

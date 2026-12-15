# Deep Freeze Launcher — build and data-isolation audit

Scope: Windows Qt fork, Prism Launcher 12.0.0 pin
`9e44e925e7c8b16e2935de3e6878483afef8b032`; 2026-12-15 source review. No
launcher, account, registry, server, or real instance was opened or tested
for this audit. Preserve installed launchers and the separate Rust project.

## Clean build identity and disabled provider credentials

Start with a **new out-of-source CMake build directory** never used for Prism or
another fork; keep pinned dependencies, compiled files, and launcher data
separate. Pass these exact empty cache values on the Windows configure command
in addition to the selected toolchain/generator options:

```text
-DLauncher_MSA_CLIENT_ID:STRING=
-DLauncher_CURSEFORGE_API_KEY:STRING=
-DLauncher_IMGUR_CLIENT_ID:STRING=
-DLauncher_UPDATER_GITHUB_REPO:STRING=
-DLauncher_BUILD_ARTIFACT:STRING=
-DLauncher_NEWS_RSS_URL:STRING=
-DLauncher_NEWS_OPEN_URL:STRING=
-DLauncher_TRANSLATION_FILES_URL:STRING=
-DLauncher_LOGIN_CALLBACK_URL:STRING=
```

[Config defaults](../CMakeLists.txt) are not neutral, and
[BuildConfig.cpp.in](../buildconfig/BuildConfig.cpp.in) embeds the resolved
client values in the binary. Verify the new `CMakeCache.txt` and generated
`buildconfig/BuildConfig.cpp`: required entries must exist and be empty.
Check pass/fail without printing nonempty values, regardless of origin.
Don't stage/copy the build cache, credentials, or generated files to a
release bundle. A `-DLauncher_ENABLE_UPDATER=OFF` flag is **not** the
Windows gate at this pin: updater availability is derived from the repo
and artifact settings. No updater, latest-release probe, or Prism install
migration should be used in the test. Review other platforms separately
(e.g. macOS Sparkle).

Do not change only the executable filename and assume app isolation.
[program_info/CMakeLists.txt](../program_info/CMakeLists.txt) and
[Application.cpp](../launcher/Application.cpp) connect common name, display
name, app ID, config name, binary name, URL schemes, install artifacts and
User-Agent. The program-info identity values are ordinary `set()` values,
not standalone cache overrides. Branding templates and resources also
depend on the binary name. For a test/release candidate check its distinct
config directory and .cfg name, installer product/registry/protocol IDs,
homepage/support URLs and User-Agent. Existing wrapper/updater/migration
behavior must not accidentally reuse Prism. Original source attribution
links in documentation are fine.

`Launcher_TRANSLATIONS_URL` is a link to the translation platform;
`Launcher_TRANSLATION_FILES_URL` controls the download base.
`Launcher_META_URL` and the legacy FML base are infrastructure, not secrets.
Decide explicitly which metadata hosts are approved before runtime; an
empty build key does not turn a client, download path or updater off
universally. With no owned news or callback endpoint leave the corresponding
values empty. In particular an empty translation base may still form a
relative request; it is **not** an offline mode.

## Startup boundary: `--dir` alone is not isolation

1. For a future authorized offline smoke test, use a disposable Windows VM
   or fresh throwaway Windows user/profile with inaccessible real user data
   and outbound networking denied for the sandbox, GUI and subprocesses.
   Don't test an installed executable, run an installer or register an
   account/URL handler under the real user. Give the app an explicit fresh,
   nonempty **absolute** test directory via `--dir <sandbox-data>`; do not
   use `.` or a path reachable through a junction or symlink. Start from
   an isolated working directory, with no imported settings, profiles,
   references to the original instance directories, or external credentials.
2. `Application.cpp` resolves the root in this order: explicit `--dir`,
   the uppercased app name's `_DATA_DIR` environment variable, then the
   platform data location with the non-macOS portable `UserData` /
   `portable.txt` checks. It changes cwd, initializes logs and settings,
   and scopes launcher peer IPC by data path and version. This does not
   constrain filesystem access.
3. At the upstream pin, startup probes PolyMC and MultiMC data locations
   derived from `QStandardPaths` **even with `--dir`**, before reading
   the cfg. `handleDataMigration` checks the old cfg paths before the
   `PolyMC_nomigrate.txt` / `MultiMC_nomigrate.txt` markers. The studied
   Windows fork change in `Application.cpp` excludes this automatic
   startup block before any sibling-path construction or probing. Windows
   also opens only the fork's cfg, not the `polymc.cfg`/`multimc.cfg`
   fallbacks inside the selected data root. Explicit instance import is
   still available. Non-Windows keeps upstream behavior. The Windows
   guard is not a filesystem sandbox: `DownloadsDir` can still refer to
   the OS Downloads location, and `InstanceDir` /
   `AdditionalInstanceDirs` can refer outside the root. Review synthetic
   cfg paths and keep them inside the sandbox. Never import or approve a
   migration from a real profile in a smoke test.
4. Startup loads `accounts.json` and invokes `AccountList::fillQueue()`;
   an imported account can cause background refresh. Never copy a real
   cfg, logs, launcher account data, or caches. An empty compile-time ID
   does not disarm `MSAClientIDOverride` or `FlameKeyOverride` in the
   loaded cfg. The cfg can also supply `ModrinthToken` or
   `UserAgentOverride`. This is a reason to require a fresh data root and
   no inherited identity values.
5. The app attempts the translation index on startup via
   `TranslationsModel::downloadIndex()`. The main window wires news and
   cache-backed browsing, and other metadata can be requested on demand.
   A future test must verify no external connection or traffic; don't
   infer network isolation from the absence of an account or from empty
   news/updater URLs. If a throwaway profile and verified outbound block
   aren't available, do not claim a GUI smoke under the live account was
   safe. Build/test source-only instead.

## Service prerequisites for future authorized live validation

| Capability | Required before enabling |
| --- | --- |
| Microsoft login / Minecraft Java entitlement | An operator-controlled Microsoft Entra **Application (client) ID** whose app supports personal Microsoft accounts. Configure the [device authorization grant](https://learn.microsoft.com/en-us/entra/identity-platform/v2-oauth2-device-code) as a public client with public-client flows enabled; device flow itself needs no redirect URI or client secret. Separately obtain Minecraft Java Game Service API approval for **that same** client ID; an Entra registration by itself does not validate game access. [Minecraft API review entry](https://aka.ms/mce-reviewappid), for the operator only and when authorized. Don't borrow Prism, Microsoft Launcher, or any other app's identity. |
| Browser-based Microsoft authorization | The pinned code also has a browser authorization-code flow: Qt loopback or a registered `<binary>://oauth/microsoft` callback. For a future allowed deployment verify the actual redirect and public-client setup, including callback security, and register **only the fork's own** URI when needed. `Launcher_LOGIN_CALLBACK_URL` is the browser landing page after a successful loopback callback, **not** the OAuth redirect URI. Device flow can be reviewed and verified independently. |
| CurseForge | Keep disabled pending the operator's own nontransferable key and authorization for the actual client, handling and distribution design. A key placed in CMake is compiled into the application; it isn't made confidential by a private cache or binary. Don't ship a key or reuse a provider credential from an installed product. [Provider terms](https://support.curseforge.com/support/solutions/articles/9000207405-curse-forge-3rd-party-api-terms-and-conditions) and [key application guidance](https://support.curseforge.com/support/solutions/articles/9000208346-about-the-curseforge-api-and-how-to-apply-for-a-key). |
| Imgur screenshot uploads | Keep disabled for the smoke test. Require a separately approved fork-owned integration and explicit screenshot selection before any upload. No borrowed client ID. |
| Modrinth | No personal token or copied config for public metadata. Use a uniquely identifying **fork** User-Agent and the applicable [Modrinth API requirements](https://docs.modrinth.com/api/). Content downloads, token-based access and publishing are distinct scopes, not part of this audit. |

No app registration, provider request, email, live login or game run is
authorized by this checklist. If live validation is later approved, use a
separate consenting licensed test account in the isolated environment:
prove cancel/expiration and incorrect registration fail, then verify the
Microsoft → Xbox user/XSTS → Minecraft launcher login → entitlement →
profile chain. Verify the selected account and actual license before game
launch. A generic HTTP 403 is not proof of missing entitlement. A successful
sign-in, a mock, or an offline UI launch does not prove a licensed game run.
No supplied tokens, saved accounts, custom entitlement responses or
offline identities can stand in for these validations.

## Sensitive data and source-delta checks

- The pinned `AccountData.cpp` serializes access/refresh tokens to JSON.
  `AccountList.cpp` uses `QSaveFile` with owner/user permissions; it
  does not encrypt the JSON or place it in an OS credential vault. The
  OAuth handlers in `MSAStep.cpp` log raw error response bodies. Treat
  account files and runtime logs as sensitive, never publish or attach them,
  and review credential protection/log redaction separately before claiming
  production-ready sign-in. Test with synthetic accounts only until a
  separate live check is authorized.
- Run a path-scoped **read-only** check against the pinned commit (exit 0
  and no output means no tracked path changes in this scope):
  ```text
  git diff --exit-code 9e44e925e7c8b16e2935de3e6878483afef8b032 -- launcher/minecraft/auth launcher/launch launcher/net launcher/meta launcher/modplatform launcher/minecraft/PackProfile.cpp libraries/launcher LICENSE COPYING.md program_info/LICENSE
  ```
  Also inspect `git status --short` for new files and review the complete
  diff deliberately; this command alone does not establish an unchanged
  binary or check untracked additions. Audit branding, startup, CMake,
  generated flags, and CI separately; don't run inherited workflows, give
  them fork credentials, or invoke an upstream publish/release job.
- At the initial review the selected critical paths showed no tracked
  changes from the pin. The later Windows-only startup guard is in
  `Application.cpp`, outside the path-scoped check above; review that diff
  explicitly. This document does not modify any code. See
  [portable and locale checks](DEEP-FREEZE-PORTABLE.md) for private build
  evidence and remaining distribution gates.

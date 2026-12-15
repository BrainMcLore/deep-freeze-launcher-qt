# Private Windows Qt Widgets QA

Reference: Prism Launcher 12.0.0, local pinned Git object
9e44e925e7c8b16e2935de3e6878483afef8b032. This is native Widgets QA.
It is not a release artifact or permission to launch the installed application.

## Source gate (read-only)

Run from this checkout: `python -B qa/deep-freeze/audit_native.py`.

- 51 upstream QActions, 6 menus and the menu bar, 3 toolbars, 74 ordered
  action/separator mounts and 5 Designer shortcut definitions remain. The
  script also verifies the native QMainWindow class, 39 action slot references
  plus the close signal, 47 explicit connect and 2 disconnect call sites,
  111 protected calls total, and seven selection methods.
- Existing object IDs, class names and action behavior flags are required.
  The original ordered menu entries may coexist with additional presentation
  mounts. A real user action must still use the original QAction, slot,
  selection model and keyboard sequence. No alternate no-op stubs.
- All changed tracked paths are compared against the pinned source. Keep
  theme/design/branding/QA exceptions reviewable, especially Application and
  CMake. The allowlist does not prove that edits inside exceptions are benign;
  check all such diffs separately. This audit is a narrow static regression
  check, not a C++ parser or proof of behavior, and does not compile or run Qt.

## Optional test target: build-only until separately approved

In the existing Windows x64 MSVC/Qt build under build-private, opt into
BUILD_TESTING and DEEP_FREEZE_BUILD_QA. Explicit target deep-freeze-qt-qa,
excluded from ordinary builds and installs. App startup is compiled from a
shadow copy with **only the Application constructor** replaced; regular
Launcher_logic uses the original source. Both use the same main.cpp,
MainWindow, data models and compiled Qt resources. The generated constructor
copies safe literal settings registration, not migration/bootstrap code.

- Require private offscreen configuration, exactly one argv entry, and an
  empty, checked, regular run directory. Refuse all user paths or flags.
- No production bootstrap: no migration probes (including legacy launchers),
  application-data path discovery, account loading/refresh, registries or
  URI/IPC setup, Java detection, updater, translation download, or wizard.
  Accounts stay an unpopulated model without an account filename. No injected
  credentials or auth code changes. A QA-only QNetworkAccessManager returns
  a local deny reply to **every** operation, including the native news refresh.
- Only launch this distinct executable by run_offscreen.py after manifest
  review. The verified stage must contain the test EXE, x64 runtime DLLs
  including Qt6Test, pinned Qt offscreen plugin and optional qt.conf;
  no installer, JNI/JAR, profile, launcher EXE or updater. The runner
  uses a fresh directory, timeout and fresh environment without inherited
  credentials. The separate Qt Core probe showed Windows QDir::homePath()
  does not follow the scrubbed environment. Scenario 1 therefore does not
  read or use Qt's home function at all; explicit icon/fallback paths point
  to built-in resources and scratch only. AddInstance, FTBA discovery and
  any file dialog are not within this scenario and remain unverified. The app produces four fixtures and three ZIPs containing
  only fabric.mod.json, never loads Java. No real files are imported.
- QT_QPA_PLATFORM=offscreen only controls rendering. It does **not** make a
  normal EXE safe and is not OS-enforced network/filesystem isolation.
  The execution scope is the alternative audited startup and these known
  test actions. No unsafe action, shell, browser or file picker is invoked.
  A later full production smoke needs an independently isolated Windows host.

The separately reviewed JSON manifest is a flat mapping of relative POSIX
paths to SHA-256, stored alongside (not within) the stage. When explicitly
permitted run `python -B qa/deep-freeze/run_offscreen.py stage-candidate stage-candidate-sha256.json`.
The three PNGs, compact.txt and smoke.ok remain in a newly-created private run directory;
do not include any QA executable, result PNG or scratch files in a delivery.

## Runtime acceptance

1. 800×600 logical is the compact QA target (original .ui starts there);
   1200×800 the comparison target. Confirm actual sizing; minimumSizeHint
   and DPI can differ. The app checks exact dimensions, single selection,
   mouse hit target and selected instance's stable ID, not only painted pixels.
2. Trigger real status visibility and toolbar lock actions. Assert visual and
   settings changes and reversibility. Check menu/settings widgets share the
   original QAction objects. Use Ctrl+F on the real main window and type a
   synthetic query; verify filtering the original instance model, then clear.
3. Ctrl+I must open the native editor; select the real Mods page, inspect
   13 columns and filter three inert entries. Use real Disable/Enable
   QActions on one synthetic JAR. Verify exactly one filename changes to
   .disabled and back with identical bytes. Render main and mods pages.
4. Production EXE is never started by this runner. Check physical DPI,
   real Windows accessibility/focus, graphics, setup wizard, update,
   game, credentials and licensed sign-in separately. Do not equate this
   smoke with an accepted live launch or a complete release.

The Qt Core probe showed home=0, temp=1 under the clean environment on
Windows. No result from a refused bootstrap is UI test evidence.

## Verified extended check

An independently audited Windows x64 stage of the optional
DEEP_FREEZE_QA_EXTENDED target passed all markers, including three PNGs,
compact geometry, core synthetic interactions, extended interactions and
the local Russian language selection. The compact library was 800×600;
the full library and native Mods editor were both 1200×800. The locked
artifacts and exact test output are recorded locally in the build QA evidence
report, not in the shipping stage.

The additional target uses one test-only source substitution in the FTB
path getter. It proves lazy initialization, confirms the correct generated
directory for the selected FTB page and the manual override, and rejects
out-of-scope settings payloads without opening the candidate path. The
ordinary Import page is opened and closed without any picker or imported
archive. This does not claim that Windows home was rewritten or that the
production launcher accessed local FTB safely without explicit use.

Only two regular built-in system Segoe UI font files are loaded in memory
for the offscreen QT raster; no fonts are copied or installed. A raw metrics
probe did not distinguish missing-glyph squares, so the QA target additionally
checks distinct Latin and Cyrillic raster results. The extended locale path
checks exact hashes of the verified public Russian QM/catalog pair, opens
the real Language Wizard without an account, and restores the explicit
choice with zero Qt network requests. Neither inference applies to untested
native plugin behavior on a fresh Windows host.
 The first
approved MainWindow/Mods-only binary reached the artificial library
but failed the exact 800×600 viewport. Its original strict test did
not produce PNGs. The next diagnostic records actual compact geometry and
its PNG separately; a compact mismatch still fails the visual gate even if
the later Qt interactions succeed. Only a valid smoke.ok, the measured
viewport and three matching reviewed images can close this scoped check.
AddInstance and live setup/identity/Java/game/install still have no runtime
evidence from this runner.

## Accounts / launch entry

DEEP_FREEZE_QA_ACCOUNTS is a separate opt-in mode. Keep the approved
previous Windows ZIP and immutable stage untouched. Use an empty configured
Microsoft client ID at build time. The ordinary distributed launcher is not
run. The test-specific global settings provider builds only the two actual
Accounts and Services pages, not unrelated source or path discovery pages.

* The Accounts affordance reaches the original native Action and dialog.
  With no client, there is no stored/default identity; the reason remains
  visible, sign-in is disabled, and even a direct stale slot invocation
  cannot start an authorization flow. Offline account creation does not
  grant ownership. A pair of deliberately incomplete in-memory rows (only
  display names, no Minecraft profile IDs, tokens, grants or sessions) covers
  default/clear/removal confirmation and cancellation.
* A random, valid-format test-only UUID is accepted/normalized in Services
  and restored from scratch settings, not used as authorization. Malformed,
  zero and Unicode-obscured values are rejected. The method chooser is
  cancelled without selecting browser or device code. Missing-account
  normal launch is refused with No, and must abort rather than offer a
  demo automatically. The missing-client entry and controller reject before
  queueing launch work. No game, Java, external dialog, identity or real
  service access occurs.
* Commandline registration and combination rules come from the production
  parser, stopping before file system, IPC or an application startup
  decision. This checks missing launch/profile values, profile without
  launch and the valid shape of the option pair only. It is not proof of
  runtime launch or of resolving a real profile.
* Header-level auth policies are driven using synthetic responses and a
  deny-only Qt network manager; OAuth PKCE/redirect shape is checked without
  a listening socket, browser, token exchange or account. The separate
  in-memory loader model compares exact Minecraft/loader pins and conflicts,
  without installing, downloading or launching anything.

For an approved immutable Windows x64 stage, run the source audit with
--accounts, then audit_stage.py and run_offscreen.py with that same mode.
The test records accounts.ok and the native signed-out accounts-no-client.png
in the scratch QA run. A real Microsoft sign-in still requires a public-client
registration approved for Minecraft services and a separately authorized
licensed account; a syntactically valid client ID alone proves neither.

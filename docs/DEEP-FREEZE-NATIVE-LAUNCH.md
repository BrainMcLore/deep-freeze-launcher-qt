# Windows native launch acceptance: Minecraft 26.4

Scope: the private Deep Freeze Qt branch based on Prism Launcher
[12.0.0, commit 9e44e925e7c8b16e2935de3e6878483afef8b032](https://github.com/PrismLauncher/PrismLauncher/tree/9e44e925e7c8b16e2935de3e6878483afef8b032).
This checklist is not an approval to sign in, fetch game files, install a
runtime, execute a launcher, or reuse another launcher's profile or OAuth
identity. A passing fixture is not successful gameplay.

## Native path to the process boundary

1. After an explicitly selected account and a successful ownership check,
   the controller snapshots the approved session and handles sign-out,
   cancellation and refresh failure before creating the game task.
   Session shape validation alone proves neither authentication nor
   entitlement. This work does not introduce another login or offline mode.
2. The instance factory refuses a malformed normal online session before
   writing the icon or scheduling pre-load hooks, metadata, or Java.
   The upstream scheduler creates game folders, resolves the component
   profile, selects/checks Java, claims the account, updates libraries and
   assets, scans mods, and prepares native libraries and assets.
3. At the final handoff, the native launcher checks the session again and,
   on Windows for exact Minecraft 26.4, requires the resolved profile to
   allow Java 25 plus probe-confirmed 64-bit x64 Java 25. It constructs an
   ordered, tokenized Java command, puts the shipped NewLaunch.jar ahead
   of the resolved classpath, and calls org.prismlauncher.EntryPoint. The
   helper's UTF-8 parameter records are checked before serialization. The
   real game entrypoint is sent over child stdin, not as the JVM main class.
   The "launch" control record is sent separately only after the helper
   accepts the parameter handoff; Qt receiving bytes into its write queue
   is not proof that the helper consumed them.
4. Production still supports the upstream launch hooks and optional
   wrapper. They are **not** part of the fixture and must be absent in an
   isolated acceptance instance. Do not load imported pre/post hooks,
   wrappers, custom JVM environment, agents, or mod files during a first
   test. No raw duplicate Java argv or helper payload is printed by this
   layer.

Relevant native files: launcher/LaunchController.cpp (controller),
launcher/minecraft/MinecraftInstance.cpp, launcher/launch/LaunchTask.cpp,
launcher/minecraft/ComponentUpdateTask.cpp, launcher/minecraft/Library.cpp,
launcher/minecraft/launch/{AutoInstallJava,VerifyJavaInstall,LauncherPartLaunch}.cpp,
and libraries/launcher's EntryPoint.java. Tests use the real
OneSixVersionFormat/VersionFile/LaunchProfile routines and the same pure
pre-spawn preparation helpers.

## Bounded public metadata observation

Exactly one HTTPS GET per line below was performed with no credentials,
redirects, retries, or artifact requests. These are SHA-256 snapshots of
the **metadata bytes**, not signatures and not hashes of any JAR.

| Official Prism profile | Bytes | SHA-256 | Observed shape |
| --- | ---: | --- | --- |
| [Minecraft 26.4](https://meta.prismlauncher.org/v1/net.minecraft/26.4.json) | 25,102 | f3453c080a04a2df9820e5664dea864f4172154547d367b9e0ea4a01cec370ee | Java 25 / java-runtime-epsilon, asset index 36, 52 listed libraries, main net.minecraft.client.main.Main, suggests org.lwjgl3 3.4.3-mojang |
| [Fabric Loader 0.20.1](https://meta.prismlauncher.org/v1/net.fabricmc.fabric-loader/0.20.1.json) | 1,539 | 9de3fb32c885dbeeacac01a81377a410d0774f615b761e48887fba23c8ff144b | Seven listed libraries, main net.fabricmc.loader.impl.launch.knot.KnotClient, requires net.fabricmc.intermediary |
| [Intermediary 26.4](https://meta.prismlauncher.org/v1/net.fabricmc.intermediary/26.4.json) | 494 | cc3dcd4cdb9cfcd4f445ceaf125988021afdf48a35984fb08dee9026ba88e8ed | Requires exact net.minecraft 26.4; one official net.fabricmc:intermediary:26.4 coordinate, no artifact checksum in this profile |

Minecraft's normalized arguments have account username, UUID and token
placeholders. No client ID or XUID placeholder occurs in this snapshot.
The Prism component graph has a real, matching intermediary registration
for 26.4. Do not substitute a fallback loader, fake component/JAR or an
alternate Maven source. The upstream Library URL-only fallback does not
require an artifact digest. The listing of the intermediary coordinate is
not evidence that its artifact was retrieved, hashed or executed. The full
LWJGL graph, vendor Java archives, game JAR, Fabric/Intermediary Maven
artifacts and assets were not read in this check.

## Reproduce the safe fixture

Use the repository's existing isolated Windows MSVC build process with
BUILD_TESTING=ON and all account-client/feed options still disabled. From
an isolated test process, with HOME, USERPROFILE, APPDATA, LOCALAPPDATA, and
TEMP pointing to a fresh fixture, run only the existing CTest suite named
NativeGameLaunch. Never run the launcher or call Java as part of this fixture.

The suite covers Vanilla and Fabric through synthetic profile layers,
Win64 path/classpath and Java-version checks, multiple rejected session
shapes, and parameter-record/formatted argv handling. It also checks the
exact observed public profiles if the separately authorized JSON snapshots
are present at build-private/launch-metadata-26_4-audit. The optional
snapshot case validates their exact digests before parsing; it does not
fetch anything if they are missing.

## Gates for a future real test

- Explicitly approve a particular isolated test run. Use a fresh,
  separate data root and game directory with no existing profiles,
  accounts, game caches, modpacks, or launch overrides. Do not migrate
  or inspect another launcher's data. Use a supported x64 Windows host
  and compatible official VC++ runtime.
- Configure an owned OAuth public-client registration that is explicitly
  approved to access the Minecraft Java game service; confirm provider
  requirements before distributing or using it. Sign in interactively as
  the test-account owner and confirm the Java entitlement and selected
  profile. Never borrow Prism's ID, print credentials, or change account mode
  to bypass a rejection.
- Choose one already-installed, trusted Windows x64 Java 25 and explicitly
  verify the publisher/install path and Java 25 probe result. Keep automatic
  Java installation off for this first controlled test. A recorded major
  version in instance settings is not proof of the executable's publisher.
- Recheck the exact profile pins and official origins, including the
  LWJGL component and Windows-native classifiers. Independently validate
  app helper JARs and all selected game, loader, intermediary, dependency,
  and asset hashes before use. Do not use any digest-free fallback to claim
  verified artifact identity. No bulk download is approved by this checklist.
- First test a plain owned Minecraft 26.4 Vanilla profile, then a separate
  Minecraft 26.4/Fabric 0.20.1 profile with the exact intermediary and no
  user mods. Require the genuine window to reach the title screen, correct
  profile and Java selection, then clean stop. Record only version,
  footprint, dependency and exit evidence; redact all account values.
  No server connection or personal 26.4mods profile is included by default.

## Recorded acceptance evidence (2026-12-15 14:56 UTC)

- MSVC 14.44 / Qt 6.11.2 Windows x64 Release integrated compile passed.
  The nine production identity/feed CMake values were empty. The ordinary
  staged product was not updated. Accounts QA was compiled separately
  (Accounts enabled, Extended disabled), with no launcher invocation by
  the build worker. Its private stage is build-private/qa/stage-accounts,
  containing 11 receipt-listed files and QA executable SHA-256
  894cd099c6d9bdbc06d2c649aece51ce2af8f5a812106546f7707b129946131c.
- CTest allowlist: **11/11 passed** (0.56 s): GradleSpecifier,
  MojangVersionFormat, NativeGameLaunch, ParseUtils, JavaVersion, Index,
  Version, ModrinthUrl, MetaComponentParse, CatPack, Commandline.
- Separate text report from the same authorized parser fixture:
  **7 passed, 0 failed, 0 skipped** (includes initialization and cleanup).
  It confirmed rejected malformed online handoffs, protocol and exact
  Win64 Java 25 checks, synthetic Vanilla and Fabric layers, and actual
  offline parsing of **all three** hash-matched public Prism JSON
  snapshots listed above. The test stops at the validated Qt command
  object: no Java process, JAR, live account, Minecraft or live GUI
  participates in it. Build tooling and product execution are separate.
- Log locations in the private checkout: build-private/build-native-accounts-retry.log,
  build-private/build-qa-accounts-retry.log,
  build-private/ctest-native-accounts-retry.log and
  build-private/native-parser-proof/native-rows.txt.

This is evidence for account/session and launch-plan barriers, not live
authentication, resolved artifact provenance, Java execution, rendering,
server connection, or 26.4 play. Verify those in the separately approved
real test; do not activate them from this fixture.

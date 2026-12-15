# Reproduce the Windows setup and launcher

This is a local candidate recipe. Public release approval, licence review,
credential erasure and a real sign-in/game test are separate gates. Do not
treat a successfully compiled source tree as a ready public release.

## Inputs

Use PowerShell 7, x64 MSVC Build Tools 2022, its Windows SDK, CMake and Ninja. The matching
candidate toolchain uses Qt 6.11.2 MSVC x64 (Core, Widgets and the launcher
modules), local x64-windows dependencies prepared from this source's vcpkg
triplets and manifest, and an x64 Temurin JDK 17 to compile our Java launcher
helpers. The build JDK is not the Java 25 runtime required for Minecraft
26.4. The compiler does not install or run Minecraft. Install or provision
trusted build dependencies before starting; the recipe leaves dependency
downloads disconnected.

Keep the exact matching source set for the application/installer, the
configured dependency ports, Qt Base/Image Formats/SVG, and applicable
embedded or static dependencies. The final release must include signed or
otherwise verified hashes and license/copyright and source references for
the actual shipped dependencies, plus the exact build and install scripts.
An older private ZIP/notice is not a release license clearance.

## Desktop launcher

In a fresh Windows checkout, with those trusted source/build inputs available:

~~~powershell
.\release\build\Build-Launcher.ps1 -Step Configure -QtSdk <QtSDK> -VcpkgInstalled <vcpkg-installed> -JavaHome <JDK17> -BuildTests
.\release\build\Build-Launcher.ps1 -Step Build     -QtSdk <QtSDK> -VcpkgInstalled <vcpkg-installed> -JavaHome <JDK17>
.\release\build\Build-Launcher.ps1 -Step Stage     -QtSdk <QtSDK> -VcpkgInstalled <vcpkg-installed> -JavaHome <JDK17>
~~~

The configure step applies the generic blank/default provider profile.
The prepared static vcpkg libraries are linked directly; dependency auto-copy
is disabled, and staging audits the exact local runtime closure. Run the
bounded Windows parser suite with release/build/Check-Parsers.ps1. The
optional -RequireReviewedPublicPins gate requires all three separately
verified public metadata fixtures, never an existing game data folder.
A separately approved public identity build uses -Profile Official for each
step and an out-of-repository
ReleaseConfig file, explicitly passed only for Configure, with format
deep-freeze-public-identity-v1, the approved public Application (client) ID,
and confirmed public scope. Do not put private provider credentials or app
secrets in that file or the source. The exact approved public configuration
for a final binary must be documented with the release receipts. Approval
does not make a disabled generic build an official release.

Keep the standalone installer payload separate from mutable UserData. An
installed app uses a native setup ownership marker and the fixed per-user
UserData sibling of the app tree. Portable behavior is not a migration
from Prism. Do not move a legacy account vault, game cache, personal mods,
or existing project data into the setup payload.

## Native Windows setup

Configure installer/CMakeLists.txt in a separate build directory with the
matching Qt SDK and MSVC. The setup target requires verified app-local Qt
dependencies (not the user's global Qt installation). Its setup manifest
requests the current Windows token, without elevation. A standalone
initializer assembled as a multi-file app-local package should be called a
native setup kit, not a single self-contained installer executable.

After staging, use `release/build/Build-Setup-Candidate.ps1` in the selected
profile. Supply the x64 Qt SDK, Python interpreter, approved legal directory
and its SHA-256-pinned receipt, and the separately reviewed Qt runtime
receipt and SHA-256. The recipe validates the launcher stage, generates a
strict payload manifest, links the Qt setup to that exact SHA-256, and
builds the one-file /MT Win32 wrapper. Both manifests and the outer resource
must match the reviewed physical files. It does not run the installer
or include a modpack, QA tooling, private data, or redistributable DLLs.

The one-file installer supports native x64 Windows 10 (1809+) and Windows
11. Before starting Qt, it checks for the Microsoft Visual C++
Redistributable x64 in System32. Where absent, follow the [official
Microsoft guidance](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist)
and open Setup again. Setup never downloads or installs it. Keep the finished
setup and exact corresponding source/third-party offer together; this is
not automatic license or live-use clearance.

Engine and UI fixtures are separate build targets controlled by
DEEP_FREEZE_INSTALLER_BUILD_ENGINE_TESTS and
DEEP_FREEZE_INSTALLER_BUILD_UI_TESTS. Run them only in freshly allocated
synthetic roots; they must not install into the normal Windows location,
read a real account store, or launch the game. Real application startup,
Microsoft device-code consent and Minecraft functionality have separate
evidence requirements. Neither an offline test nor a digest proves an
Authenticode signature: report unsigned if no valid signature was verified.

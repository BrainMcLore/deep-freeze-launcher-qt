# Deep Freeze Launcher — upstream notices

Audit baseline: **Prism Launcher 12.0.0**, commit
[`9e44e925e7c8b16e2935de3e6878483afef8b032`](https://github.com/PrismLauncher/PrismLauncher/tree/9e44e925e7c8b16e2935de3e6878483afef8b032).
Reviewed 2026-12-15. Deep Freeze Launcher is an independent Qt fork, not an
official Prism Launcher build or endorsed by Prism Launcher, PolyMC, MultiMC,
Mojang Studios, Microsoft, or any of the service providers named here. Keep new
fork contributor credit separate from upstream authorship.

## Retain upstream authorship and terms

- **Prism Launcher Contributors** © 2022–2026 and **PolyMC Contributors**
  © 2021–2022, as stated in [COPYING.md](../COPYING.md).
- **MultiMC Contributors** © 2013–2021 for the incorporated Apache-licensed
  code, as stated in `COPYING.md`. The user-facing About credit in
  [program_info/CMakeLists.txt](../program_info/CMakeLists.txt) starts at 2012;
  retain both source notices and the existing About range rather than replacing
  either. Preserve individual file-level authors and SPDX expressions.
- [LICENSE](../LICENSE) contains GPLv3. The launcher is **GPL-3.0-only**, not
  GPL-3.0-or-later. Individual files such as `launcher/Application.cpp` and
  `launcher/minecraft/PackProfile.cpp` also carry incorporated Apache-2.0
  material, marked `GPL-3.0-only AND Apache-2.0`. Keep both sets of notices.
  Do not turn `AND` into a choice of licenses.
- The Java launcher in [libraries/launcher](../libraries/launcher) carries
  the GPL-3.0-only classpath exception described in `COPYING.md`, with Apache
  2.0 ancestry. This exception is not a blanket exception for the Qt launcher.
- Prism logo and branding assets in [program_info](../program_info) are
  **CC BY-SA 4.0** per [program_info/LICENSE](../program_info/LICENSE). This
  is not a license to represent the fork as Prism. Prefer original Deep
  Freeze branding. For retained or adapted assets, keep creator attribution,
  license and applicable change notices. The branding license does not
  replace source-code licenses or grant rights in third-party marks.

### Other components named in the pinned source

The original texts and exact notices, not this summary, control. “If bundled”
includes linked code, runtime files, plugins, and redistributed assets.

| Component | Upstream attribution / terms to preserve |
| --- | --- |
| Qt 6 | The Qt Company Ltd and other contributors; LGPLv3 in the upstream notice. Verify the licenses of the actual modules and Qt plugins packaged. |
| Qt Solutions LocalPeer | Digia Plc and/or its subsidiaries; BSD notices in `libraries/LocalPeer/src`. |
| libnbt++ | ljfa-ag; LGPL-3.0-or-later per `COPYING.md` and `libraries/README.md`. Keep the dependency's own license. |
| rainbow / KGuiAddons | Matthew Woehlke, Olaf Schmidt, Thomas Zander, Zack Rusin and Petr Mrazek. `COPYING.md` says GNU Library GPL v2 or later; `libraries/README.md` summarizes LGPL v2.1 or later. Upstream `libraries/rainbow/COPYING.LIB` is empty at this pin: retain original headers and resolve the exact applicable license text before redistribution. |
| qdcss | kumquat-ir and the originating NilLoader code/credits; `LGPL-3.0-only` for the port. See `libraries/qdcss/LICENSE` and source headers. |
| MurmurHash2 | Austin Appleby; public-domain disclaimer including modifications in `libraries/murmur2/src/MurmurHash2.cpp`. Retain the disclaimer. |
| cmark | John MacFarlane; BSD-style terms in `COPYING.md`. |
| lionshead; tomlplusplus | Nate Coraor; Mark Gillard, respectively. MIT notices in `COPYING.md`. |
| libqrencode | libqrencode Authors; LGPL-2.1-or-later in `COPYING.md`. |
| GameMode (if bundled) | Feral Interactive; BSD-style terms in `COPYING.md`. |
| MinGW-w64 runtime (if bundled) | MinGW-w64 project; runtime terms in `COPYING.md`, plus license materials from the selected toolchain. |
| vcpkg port overlays | Microsoft Corporation; MIT notice in `COPYING.md`. The vcpkg tool's license is not the license of its ports. |
| Batch icons | Adam Whitcroft; terms and standalone redistribution restrictions in `COPYING.md`. |
| Material Design assets | Austin Andrews and Google as listed in `COPYING.md`. Verify category-specific upstream terms: that notice points to Google's icon license and records OFL-1.1 for font software. |
| Breeze and Oxygen icons | Uri Herrera and others (Breeze); Nuno Pinheiro, David Vignoni, David Miller, Johann Ollivier Lapeyre, Kenneth Wimer, Riccardo Iaconelli and others (Oxygen); LGPL-3.0-or-later in `COPYING.md`. |
| File-specific inclusions | Boost-licensed CMake scripts (`BSL-1.0`); Qt shader excerpts carrying `LicenseRef-Qt-Commercial OR BSD-3-Clause`; OpenJ9 logo's `Apache-2.0` notice; public-domain archive code included under a combined notice. See the pinned file's SPDX header or adjacent `.license` file. |

## Delta and distribution gate

This audit adds documentation, not a change to any license, account handling,
game downloads, Java launch, or provider integration. For every release
candidate record the actual `git diff` against the pinned commit, date and
describe modifications, and verify that branding, application identity and
network configuration reflect Deep Freeze. The upstream
[README fork policy](../README.md#forkingredistributingcustom-builds-policy)
asks forks to distinguish themselves from Prism and replace bundled API keys
with their own or empty values. A source license is not permission to reuse a
service key, distribute game files, or use Prism's release infrastructure.

Before providing binaries to anyone, retain `LICENSE`, `COPYING.md`, the
applicable asset and dependency license texts, and all applicable attribution
or NOTICE material. Confirm the exact contents of the distributable,
including Qt modules, and supply or make available its corresponding source
and build/install scripts under the applicable license terms. Include the
prominent modification notice and date (GPLv3 §5) and use a GPLv3 §6-compliant
source delivery method. Keep the Java classpath exception and third-party
conditions intact. Follow [GPLv3](https://www.gnu.org/licenses/gpl-3.0.html),
[Apache-2.0 §4](https://www.apache.org/licenses/LICENSE-2.0#redistribution)
and [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/) as
applicable; this file is an inventory, not a distribution clearance.
Private development and source inspection do not authorize any public
release, build promotion, provider enrollment, or use of user data.

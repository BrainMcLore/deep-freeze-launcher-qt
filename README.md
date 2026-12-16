<p align="center"><img src=".github/media/deep-freeze-banner.svg" width="100%" alt="Deep Freeze Launcher · Native Qt on Windows x64, with a turquoise aurora over mountains"></p>

<h1 align="center">Deep Freeze Launcher</h1>

<p align="center"><strong>Separate Minecraft Java instances. One native Windows launcher.</strong></p>
<p align="center">
  <a href="https://github.com/BrainMcLore/deep-freeze-launcher-qt/releases/download/v0.7.0/DeepFreezeSetup.exe"><strong>↓ Download v0.7.0</strong></a> &nbsp;·&nbsp;
  <a href="https://brainmclore.github.io/deep-freeze-launcher-qt/">Website</a> &nbsp;·&nbsp;
  <a href="https://github.com/BrainMcLore/deep-freeze-launcher-qt/releases/tag/v0.7.0">Release notes</a> &nbsp;·&nbsp;
  <a href="README.ru.md">Русский</a>
</p>

---

Deep Freeze is an independent Qt fork of [Prism Launcher 12.0.0](https://github.com/PrismLauncher/PrismLauncher/tree/9e44e925e7c8b16e2935de3e6878483afef8b032) for licensed Minecraft: Java Edition. The interface uses a dark, aurora-themed design without replacing Prism’s instance workflow.

## What’s inside

| | |
| --- | --- |
| **Instances** | Create separate Vanilla and Fabric instances, or import a pack you already have. |
| **Microsoft sign-in** | Add your account in the launcher, then enter your device code on Microsoft’s official page. |
| **Windows setup** | Native, per-user installation. No administrator prompt or automatic launch. Existing Prism installations are left alone. |

No modpack, third-party mod JARs, or Minecraft game binaries are bundled.

## Get started

1. Download [`DeepFreezeSetup.exe`](https://github.com/BrainMcLore/deep-freeze-launcher-qt/releases/download/v0.7.0/DeepFreezeSetup.exe) on Windows 10 1809 or later, or Windows 11 (x64).
2. Open **Deep Freeze Launcher**, then choose **Accounts → Add Microsoft**. Enter the code yourself on Microsoft’s site. You need a Minecraft Java Edition licence.
3. Choose **Add Instance** to create a Vanilla or Fabric instance or import your own pack. Use a Java runtime compatible with the game version you choose.

> [!NOTE]
> The installer is **unsigned**. If Windows blocks it, don’t disable protection. If Setup reports a missing runtime, use Microsoft’s [Visual C++ Redistributable x64](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist).

<details>
<summary>Verify the v0.7.0 installer (SHA-256)</summary>

`417294078d58f64911e88a9115b2d7054794f4b0c3820e552f42abd3a8aa5e8d`

</details>

## Source and credits

The [release](https://github.com/BrainMcLore/deep-freeze-launcher-qt/releases/tag/v0.7.0) includes corresponding source, dependency source archives, checksums and the official build configuration. The default developer build does not embed a Microsoft application ID or third-party provider key. See the [Windows build instructions](release/REPRODUCE-WINDOWS.md).

Deep Freeze changes are maintained by **BrainMcLore**. Original Prism Launcher, PolyMC, MultiMC and third-party authors retain their respective credits and licences. See [COPYING](COPYING.md), [GPL-3.0-only](LICENSE) and [upstream attribution](release/PRISM-UPSTREAM-README.md). Deep Freeze is not an official Minecraft product and is not affiliated with Mojang, Microsoft or the Prism Launcher project.

<p align="center">
  <a href="https://brainmclore.github.io/deep-freeze-launcher-qt/privacy.html">Privacy</a> &nbsp;·&nbsp;
  <a href="https://brainmclore.github.io/deep-freeze-launcher-qt/terms.html">Terms</a> &nbsp;·&nbsp;
  <a href="mailto:vovayltra123@gmail.com">Private support</a>
</p>

Please don’t post passwords, device codes, account files, or unredacted logs in public issues.

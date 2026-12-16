# Deep Freeze Launcher

Deep Freeze is an independent native Qt launcher for licensed Minecraft: Java Edition, built on [Prism Launcher 12.0.0](https://github.com/PrismLauncher/PrismLauncher/tree/9e44e925e7c8b16e2935de3e6878483afef8b032). It is not official Minecraft, Microsoft, Mojang or Prism software.

[Download site](https://brainmclore.github.io/deep-freeze-launcher-qt/) | [Russian](https://brainmclore.github.io/deep-freeze-launcher-qt/ru.html) | [GitHub Release v0.7.0](https://github.com/BrainMcLore/deep-freeze-launcher-qt/releases/tag/v0.7.0)

## Windows installation

Download **DeepFreezeSetup.exe** from the release for native Windows x64. Setup installs per user without administrator rights, keeps ordinary data separately, and does not migrate an existing Prism installation. The setup and launcher do not install Java automatically.

The installer is **unsigned**. Compare its SHA-256 with the published checksum. If Windows blocks it, do not disable its protections. If Setup reports a missing runtime, use the [official Microsoft Visual C++ Redistributable x64](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist).

In the launcher, **Accounts > Add Microsoft** opens device-code sign-in. Enter the code personally on Microsoft's verification page. A valid Minecraft Java licence and compatible Java runtime are required. The default developer build does not embed a Microsoft application ID or third-party provider key.

The launcher and setup contain no modpack, third-party mod JARs, or Minecraft game binaries. **Add Instance** can create a clean Minecraft/Fabric instance or import a pack you already have.

## Privacy and support

Read the [privacy statement](https://brainmclore.github.io/deep-freeze-launcher-qt/privacy.html) and [connected-service terms](https://brainmclore.github.io/deep-freeze-launcher-qt/terms.html). Contact the project privately at vovayltra123@gmail.com. Do not send passwords, device codes, account files, or unredacted logs.

## Source and credits

The release supplies the matching versioned application source, dependency source archives, checksums and [Windows build instructions](release/REPRODUCE-WINDOWS.md). The optional official build configuration is supplied as a separate release asset, not stored in the repository.

Deep Freeze changes maintained by BrainMcLore. Original Prism Launcher, PolyMC, MultiMC and third-party authors retain their respective credits and licences. See [COPYING](COPYING.md), [GPL-3.0-only text](LICENSE), and [Prism upstream attribution](release/PRISM-UPSTREAM-README.md).

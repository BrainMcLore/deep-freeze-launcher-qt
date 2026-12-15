# Deep Freeze Launcher

Deep Freeze is an independent native Qt launcher for Minecraft Java Edition,
built on [Prism Launcher 12.0.0](https://github.com/PrismLauncher/PrismLauncher/tree/9e44e925e7c8b16e2935de3e6878483afef8b032).
It is not official Minecraft, Microsoft, Mojang or Prism software. The public
release is a work in progress; this repository snapshot alone is not a
published installer or a claim about sign-in or gameplay.

## Windows

The staged setup is native Qt, per-user, and does not request administrator
rights. Its application files and ordinary data live separately. The
installer is designed not to open or move an existing Prism installation,
start Java or the game, or overwrite another product's folder. An offline
setup preview is not the final public installer. Do not disable SmartScreen
or install unsigned artifacts from a source you do not trust.

In an authorized sign-in-enabled build, Accounts > Add Microsoft opens
device-code sign-in. You enter the code yourself on Microsoft's site. A
Minecraft Java entitlement is still required. The default developer profile
does not embed a Microsoft Application ID or third-party provider key.
Official binaries require a separate explicit approved release profile.

See [privacy](PRIVACY.md), [connected-service terms](SERVICE-TERMS.md),
[Windows build documentation](release/REPRODUCE-WINDOWS.md), and
[release gates](release/GATES.md). Contact the project privately at vovayltra123@gmail.com for support or privacy
questions. Do not post personal information to a public issue tracker.

## Instances and local import

The launcher and setup ship without a modpack, third-party mod JARs, or
Minecraft game binaries. Use Add Instance to create a clean Minecraft/Fabric
instance or to import a pack you already have. A modpack's terms and
compatibility are separate from the launcher. Keep personal configurations,
worlds, servers and account data out of anything you share.

## Source and credits

Deep Freeze fork changes are maintained by BrainMcLore. Preserve the original
copyright, attribution, licences and notices of Prism Launcher, PolyMC,
MultiMC and third-party components. See [COPYING](COPYING.md),
[GPL-3.0-only text](LICENSE), and the
[original upstream readme](release/PRISM-UPSTREAM-README.md). Release assets
must be accompanied by the exact corresponding source and build/install
instructions for that revision; a portable file or a prior source ZIP is not
the source of a later installer.

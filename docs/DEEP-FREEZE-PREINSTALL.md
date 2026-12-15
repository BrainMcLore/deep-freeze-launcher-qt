# First-run pack initialization on Windows

This is not the general Prism ZIP importer. The application never opens the
owner's original archive. It can initialize a profile only on an ordinary
start in its own adjacent portable UserData directory, using the default
instances directory and no additional instance roots. Explicit data paths,
launch arguments and import entry points do not opt in.

## Reviewed inputs and privacy

The optional application build variable Launcher_DEEP_FREEZE_PACK_SHA256
pins the exact SHA-256 of one generated pack6/manifest.json. Ordinary builds
without a reviewed manifest and all synthetic application QA leave it empty.
The manifest format is version 1; only Minecraft 26.4, Fabric Loader 0.20.1,
and explicit SHA-256 and size pairs for up to 128 approved local JAR files are
accepted. Files are sibling pack6/files/{sha256}.jar. There are no recursive
archive imports, URLs, original filenames, setup scripts, account fields or
settings in the format.

The clean-base package has an empty JAR list. A separate local-only payload
can be used only with prior review and the owner's authorization. Do not send
its manifest or JARs to a repository, Library or external service. A digest
checks bytes, not authorship, license, malware safety, or in-game
compatibility. Static review never substitutes for a later separately
authorized play test.

The new instance has only newly generated launcher/profile metadata and the
approved selected binaries if any. It starts with no imported game options,
controls, resource packs, shaders, worlds, servers, logs, accounts or mod
configuration. The game and approved mods can create their own defaults
later. Provisioning does not start Java, Minecraft, a mod or a network
request.

## One-time behavior

The fixed profile ID is deep-freeze-26-4mods. A zero-mod base is explicitly
labeled 26.4mods (clean base). The Windows path policy rejects redirected,
linked and nonlocal roots for this initializer. Every selected input file
is bounded and rehashed before staging; a failed member does not expose a
partial instance. The staging directory is outside the scanned instance
directory.

The installer exclusively creates a small reservation in its own UserData,
then publishes the staged directory without replacement. An existing
instance is not loaded or changed by the initializer. The marker prevents
automatic restoration after deletion or automatic retry if execution is
interrupted between reservation and publication. The launcher may show a
fixed local notice instead of exposing filenames or parser details. These
controls do not turn the general launcher or a same-user Windows session
into a sandbox.

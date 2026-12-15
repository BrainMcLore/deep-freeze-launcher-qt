# Release gates

This is a local release candidate, not authorization to publish.

1. App identity: the owner confirmed that the same application's public
   downloadable deployment is covered. The official distribution still
   requires explicit approved settings and a real consent and sign-in check
   with the owner entering any code personally. Build without a shipped ID
   by default; do not present that generic build as the official release.
2. The owner selected the project privacy/support address vovayltra123@gmail.com. Finish
   and publish the accurate privacy/terms pages, and register their final
   public URLs in Entra for the consent screen. Don't add a personal address
   without approval or direct people with account details to a public issue.
3. Confirm exact Windows install/upgrade/rollback/uninstall in a clean
   synthetic scope. No Prism migration, no administrator requirement, no
   auto-start of app/game/Java, and no cleanup of arbitrary directories.
   Validate the real per-user runtime data directory. Explicitly inventory
   Microsoft Identity API-derived records, account-bound selections,
   provider skin/cape assets, and shortcut data; show exact cleanup without
   deleting unrelated worlds or user files. Legacy storage/exports need
   honest user controls and a documented limit, not guessed deletion.
4. Verify ordinary launcher startup and scoped owned Microsoft sign-in and
   Minecraft functionality separately. Offline tests cannot prove live
   sign-in, entitlement, Java, game or multiplayer behavior.
5. This is a launcher-only public release. Preserve the standard local import
   without including a modpack or catalog preset, the maintainer's local
   pack/files/fingerprints, another user's data, Minecraft binaries or
   unapproved caches. Exclude both experimental pack directories and their
   generated files from the clean public source and binary export. Private
   local provisioning is a separate task and does not gate this release.
6. Stage exact executable(s), dependency set, notices and corresponding
   source. Verify content hashes, import closure, no private or QA payload,
   reproduction recipe, and complete accessible matching source offer.
   If not independently verified Authenticode-signed, identify it as
   unsigned. Do not advise bypassing OS security restrictions.
7. Prepare one new repository/release with the parent's final approval.
   Never change the existing Rust repository or push a private working
   history. Recheck repository/owner, visibility, tag, archive hashes, and
   the real release URL before saying it was published.

# Identity retention: follow-up design, not release evidence

This is a read-only source audit and a proposed narrow design. No runtime, real
profiles, provider requests, deletion, product code or current build flags
were exercised or changed for this note.

## Stable local selector

`MinecraftAccount::MinecraftAccount()` creates `AccountData::internalId`
with `QUuid::createUuid().toString(QUuid::Id128)` on every new object. It is
declared runtime-only, used by `AccountList` refresh queues, and not written by
`AccountData::saveState()`. The protected V3 validator rejects unrecognized
row keys. Refresh copies it to a candidate, but that does not make it stable
after reload. Do not overload this queue identifier or use a hash of the
Microsoft/Minecraft name or UUID.

- Add a distinct, random version-4 local selector (e.g. `df-` plus 32
  canonical lowercase hex characters) to the Windows protected-record schema.
  Validate exact format, nonzero value and uniqueness transactionally before
  publishing the whole list. Keep the DPAPI envelope, file, user scope,
  backup/error/privacy rules and launch authorization unchanged. The selector
  is an opaque reference, not a credential, authority or anonymous identifier.
- Read existing **encrypted** V3 without contacting a provider; use an explicit
  schema version strategy for newer records. Assign unique selectors and
  commit the protected snapshot atomically before exposing any selector to
  outside configuration or a shortcut. Keep V3 ciphertext on failure and
  avoid replacing the user's settings with an uncommitted selector. No
  plaintext migration or fallback; handle old reader compatibility explicitly.
- Keep a selector for the same account on refresh and after an independently
  authenticated replacement matching the old exact Microsoft Java profile
  under the same approved client and account type; never preserve it based on a
  display name. Removal revokes the mapping. A later addition gets a new
  selector. Use a typed bounded `AccountList` resolver (unique, current record);
  no lookup of absent/malformed selectors by profile name/UUID and no silent
  fallback to a different account. Continue existing checks for protected
  store health, entitlement, fresh session and launch modes.
- Instance: register a **new** `InstanceLocalAccountId` beside existing
  `UseAccountForInstance` in `MinecraftInstance`. Read/write the opaque
  selector via `MinecraftSettingsWidget` item data rather than a row index;
  resolve it in `LaunchController::decideAccount`. On an explicitly approved
  legacy migration, match the old exact `InstanceAccountId` only inside the
  same validated vault, save the protected selector first, then replace the one
  setting and remove the old value safely. If unknown/unmigratable, ask to
  choose again, never traverse arbitrary instance roots to scrub data. Copy
  and explicit archive export may currently include `instance.cfg`; sanitize
  both old and new binding keys and the per-instance override flag from any
  public/shareable output, not from the source user's instance or world.
- Shortcuts: `CreateShortcutDialog::createShortcut` currently writes
  `--profile <playername>` with `ShortcutUtils`; the username/face in
  the dialog is just selection UI and saved icon is the instance icon.
  Generate `--local-account-id <opaque selector>` only on explicit account
  override. Keep manual `--profile` as a compatibility input, never as new
  output. Add parser and forwarding field in
  `Application.cpp`/`Application.h` for direct launch **and existing-process
  IPC**; reject missing `--launch`, simultaneous account selectors, malformed,
  missing or stale references, and require a unique match. Do not place the
  selector/name or raw IPC message in logs (there are still raw profile
  diagnostic strings around both legacy entrypoints). Do not advertise a
  cross-install account selector or change CLI/game identity authority.
- Removing the protected mapping invalidates any remaining opaque shortcuts
  without enumerating Desktop, Start Menu, arbitrary shortcut picks or backups.
  Already generated **legacy** links containing names and exported archives
  require user-directed cleanup/recreation. A registered shortcut path is not a
  proof of ownership or permission to edit/delete external files.

## Provider textures versus the local library

Normal sign-in's `GetSkinStep` receives provider PNG bytes in memory and
`AccountData::profileToJSONV3` stores the optional cosmetic bytes plus
profile metadata in the vault. On opening Manage Skins, *additional*
persistence is currently created outside the vault:

- `SkinList::update()` saves the current profile skin in configured
  `SkinsDir` (default `skins`) as a profile-name or texture-name PNG and
  passes the provider URL and active cape ID into its `index.json` through
  `SkinModel::toJSON()`. It also links an existing matching saved entry by
  URL. `SkinManageDialog::accept()` writes the refreshed provider URL back
  through `SkinModel::setURL`.
- `SkinManageDialog::setupCapes()` saves account-derived capes as
  `SkinsDir/capes/<cape ID>.png`, then reloads those files. That cache is not
  removed by deleting the account vault.
- Explicit file picker/drag/drop uses `SkinList::installSkin` to copy a
  **user-authored/imported** PNG. It is not an implicit provider cache.
  Explicit `on_userBtn_clicked` currently writes the player query into a
  filename and persists upstream URL/cape/model metadata. Explicit URL
  download also writes immediately. These are currently separate saves, not
  ordinary login behavior.

Minimal separation without deleting favorites:

1. Keep file-backed `SkinList` strictly for local library rows. Drop its
   automatic current-profile copy and URL-based link/rewrite. Add a
   `SkinModel` read-only preview factory from a validated in-memory image
   (reuse existing model/arm/texture preview rendering). The dialog can show a
   separate current-skin preview or a distinctly typed read-only row, never
   identified by filename or Git archive. Do not give that row a file path or
   run rename/delete/favorite save on it; preserve rename/delete/edit for
   file-backed rows. Keep model variant in local index but do not newly
   persist provider URL/account/cape identifiers through send or refresh.
2. Keep cape images in the existing dialog-owned `m_capes`, keyed by the
   current validated account data only in memory. Use bounded byte-array
   retrieval from the exact official HTTPS texture origin/path (same policy as
   `GetSkinStep`, no redirects/credentials) with aggregate size and count,
   decoded dimensions, timeout and cancel limits. No `FileSink`,
   `QFile::save`, reads of legacy image caches, or disk writes for previews.
   Fail closed on unverified metadata; cosmetic failure does not invalidate
   account eligibility.
3. For an explicit username/URL action, fetch to the same ephemeral preview;
   offer a separately named `Save a copy`/import action after local preview,
   with a user label or neutral name and no username/account ID/remote URL
   in placement or index. Keep ordinary local imports/favorites; they
   should continue to reopen with their chosen model. Current-skin-only
   cape change can call the checked one-shot cape operation without uploading
   the existing skin. Only a separate, explicit export is a user-directed
   copy; do not treat mere preview, account refresh or applying a cape as
   consent to export. Disclose exported copies and how to remove them;
   don't assume an exemption from provider terms for copied API data.
4. Existing `SkinsDir` can be outside app control, with indistinguishable
   user files and historical generated PNGs. Do not recursively scan,
   infer provenance from basenames, erase `skins/index.json`, or purge that
   directory automatically. Provide explicit review/manual cleanup guidance for
   historical copies; do not market the new behavior as retrospective removal.
   If release wants **all** cosmetic bytes ephemeral, separately stop
   serializing `skin.data`/`cape.data` in the protected record and document
   offline avatar placeholder behavior. Account profile/licence/session fields
   remain protected and are independent of this optional cache design.

## Still red / verification

- Source audit is not proof of data removal. Need tested exact-leaf purge of
  app-owned identity data: forget/remove, corrupt vault, portable removal and
  real final uninstall separately from upgrade; no world/mod/texture-folder
  tree purge, no honoring arbitrary import/alternate roots. Legacy files
  and manually exported artifacts need deliberate handling, not a promise of
  secure erasure or deletion on storage owned by another party.
- Synthetic coverage: duplicate/malformed local selectors, old encrypted
  V3 migration with failed-write rollback, roundtrip stability, same-account
  replacement and all identity-change refusals, reversed selector spoofing,
  current vs second Qt process IPC parity, no profile name/UUID in generated
  .lnk or shared instance archive, unknown stale selector fails closed,
  per-instance opt-out preserves normal default choice, no raw diagnostic
  selectors. Security/entitlement authorization remains the production path.
- Disposable synthetic library coverage: open profile preview with untouched
  index/files; canceled/invalid/oversize/foreign provider texture creates no
  file; no request on closing/default startup; each explicit save writes only
  the chosen new file and permitted metadata; local imports/favorites preserve
  rename/delete/model; cape previews and current-skin selection work without
  persistent autosave or re-upload; legacy shared directory untouched.
  Follow with offscreen native tests; no production credential test is assumed.
- Update the published privacy statement against observed behavior before
  claiming automatic identity retention is resolved. No test here establishes
  retroactive cleanup, live provider behavior or authorization outside the
  existing supported contract.

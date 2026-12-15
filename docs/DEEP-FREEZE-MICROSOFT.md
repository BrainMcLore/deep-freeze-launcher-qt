# Deep Freeze Launcher: Microsoft device sign-in

The private Windows build uses its own public Entra **Application (client)
ID**. No manual ID, app secret, browser OAuth redirect URI, or local
callback server is required. The user's ordinary browser (or another
device) opens the official Microsoft verification page for the short code
displayed by the launcher. There is no separate "browser sign-in" mode.

## Use and scope

1. Unpack the private ZIP into a new folder. For a clean test, do not copy
   Prism or another install's UserData. Open the bundled Deep Freeze.
2. Choose **Accounts → Add Microsoft**. The code dialog starts the single
   device authorization attempt. Sign in yourself on the official Microsoft
   page; don't send the password, device code, app logs or vault elsewhere.
3. Minecraft Java entitlement and the Java profile are checked after
   Microsoft/Xbox sign-in. Successfully entering a Microsoft code does not
   prove a Java license, a game launch or that every loader works.
4. **Settings → Services** reports whether device sign-in is configured.
   No existing configuration or account vault is copied into the build.
   Windows stores new account data in a user-bound DPAPI file; it does not
   migrate old plaintext files or protect against all software running as
   the same Windows user. An unreadable vault fails closed.

The operator uses their own [Entra public app registration](https://learn.microsoft.com/en-us/entra/identity-platform/quickstart-register-app)
that accepts personal Microsoft accounts and allows public client flows for
[device authorization](https://learn.microsoft.com/en-us/entra/identity-platform/v2-oauth2-device-code).
Do not supply a secret or use someone else's app identity. Separate
[Minecraft Java Game Service API approval](https://aka.ms/mce-reviewappid)
applies to the same public ID. This document does not initiate a new
application or promise a provider's decision.

## Build and QA separation

For this reviewed package, configure the canonical public UUID using
`Launcher_MSA_CLIENT_ID` and explicitly opt in with
`DEEP_FREEZE_SHIP_PUBLIC_MSA_ID=ON`. This package's CMake guard verifies
the exact approved ID. The compiled value outranks any legacy override
so a local old settings file cannot silently select a different app.
An unconfigured developer build can still use a validated explicit
settings override. The separate synthetic QA target requires the
compiled ID to be empty, does not contain the production app ID and
does not contact identity providers. The deprecated
`Launcher_LOGIN_CALLBACK_URL` must remain empty. Provider/feed
credentials are not bundled.

Device authorization begins at the Microsoft consumers `/devicecode`
endpoint and uses `/token` for polling or refresh. Protected requests
do not follow redirects, reuse ambient cookie/auth state or expose
provider reply bodies, device codes, credential URLs or raw tokens
to application logs. The user can cancel the current attempt. The
Microsoft verification-page link is deliberately distinct from a
launcher OAuth callback; there is no listener or redirect flow.

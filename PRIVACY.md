# Deep Freeze Launcher privacy statement

Release candidate. Review the described retention, data-removal controls and
service configuration before a public sign-in-enabled release.

Deep Freeze Launcher is an independent desktop application based on Prism
Launcher. It is not made, sponsored, supported, or endorsed by Microsoft,
Mojang, or Prism Launcher. "Microsoft" and "Minecraft" describe the services
the user chooses to use.

Maintainer and privacy/support contact: BrainMcLore, vovayltra123@gmail.com.
Do not send passwords, codes, account files, worlds, or raw diagnostic logs
to a public issue tracker. Support messages are user-initiated and may
contain information the user elects to provide through the approved channel.

## Sign-in and account controls

When you choose Accounts > Add Microsoft, the launcher requests a short-lived
device challenge from Microsoft. You enter the code and any Microsoft
credentials personally on Microsoft's verification page. Do not send that code
to anyone else. The launcher does not ask you to enter your Microsoft password
into its own interface. It receives a session token after successful consent,
exchanges the session with Xbox and Minecraft services, and checks your
Minecraft Java entitlement and profile. A licensed account is still required.

The Windows account store is local. It holds identity/profile and session
data including the refresh grant and ordinary game profile details, and
Windows DPAPI encrypts the store for the current Windows user. This is not a
defense against all software running under the same Windows account. Device
codes and tokens are not a diagnostic attachment. The launcher uses retained
session material to refresh sign-in until the account is removed, the session
is invalid, or Microsoft authorization is revoked.

You can remove a saved account using the launcher's Accounts page. Revoking
authorization in Microsoft's account privacy settings is a separate action
and does not delete a local file. Removing a local account does not cancel an
entitlement or erase the service's own records.

Identity data can also be written locally by optional features, such as
provider skin/cape handling and attaching an account to an instance or
shortcut. These legacy data paths and final release removal behavior require
verification before this notice becomes a release promise. Do not copy a
different launcher's account store or reuse a saved Windows vault as a
portable credential backup.

## Downloads, logs, and local project files

The launcher uses service endpoints for identity, Minecraft metadata,
game/runtime assets, and the download or mod catalog actions you request.
Connections are made to the service and content providers that answer the
request; the service receives the ordinary network information needed to
respond. Third-party download and catalog services have their own privacy
terms. The launcher ships without Minecraft game binaries or a bundled
modpack. Instances you choose to create or import use their own files.
Mods, servers and user-added Java code can make their own requests; their
behavior is not controlled by this launcher.

The launcher stores the local configuration, game files, instances and
diagnostic logs needed to operate. Diagnostic output may contain profile
details, file locations, mod names and server information. Review and redact
it before choosing to send it. A paste/upload action in the application is a
separate user choice and not implied by a request for support.

The per-user setup is designed to keep ordinary UserData such as worlds,
game settings and controls separate from removable application files.
Identity-derived data retention and removal are separately verified release
requirements. Portable copies and files deliberately exported to another
location are not silently discovered or deleted by the installer. No
public claim that this application emits zero telemetry or makes zero
background requests is made before an exact network and logging audit.

## Your choices

You can decline or cancel Microsoft sign-in, remove saved accounts, revoke
access at the provider, and decide whether to download mods or share
diagnostics. Further privacy rights depend on the applicable law and on
which party handles the data. Contact the provider for the copy it holds,
or use the project's approved private contact for questions about this
launcher. Do not put personal data into a public repository or issue.

Microsoft privacy statement: https://privacy.microsoft.com/privacystatement
Microsoft app registration guidance:
https://learn.microsoft.com/en-us/entra/identity-platform/howto-add-terms-of-service-privacy-statement

---

Кратко: код и пароль Microsoft вводятся только на странице Microsoft.
Лаунчер хранит локальный сеанс Windows зашифрованным DPAPI. Не публикуйте
логи, файл аккаунтов и коды. Миры, моды и настройки не считаются файлами
самого установщика. По вопросам конфиденциальности пишите на vovayltra123@gmail.com.

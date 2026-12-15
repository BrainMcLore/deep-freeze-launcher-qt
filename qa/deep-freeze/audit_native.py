#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Read-only regression guard for the native Prism main window.

The baseline comes from the fixed local Git object. This guard checks source
structure and reports presentation exceptions for human review; no Qt loaded.
"""
import argparse
from collections import Counter
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
PIN = "9e44e925e7c8b16e2935de3e6878483afef8b032"
MAIN = "launcher/ui/MainWindow"
NEW_UI = re.compile(r"launcher/ui/(?:DeepFreeze\w+|themes/DeepFreezeTheme)\.(?:cpp|h|ui)")
KNOWN = {
    "CMakeLists.txt",
    "launcher/CMakeLists.txt",
    "launcher/Application.cpp",
    "launcher/ui/themes/ThemeManager.cpp",
    "launcher/translations/TranslationsModel.cpp",
    "launcher/ui/pages/modplatform/import_ftb/ListModel.cpp",
    "launcher/ui/pages/modplatform/import_ftb/ListModel.h",
    *(MAIN + ext for ext in (".cpp", ".h", ".ui")),
}
PACK_SEED = {
    "launcher/Application.h",
    "launcher/PreinstalledPack.cpp",
    "launcher/PreinstalledPack.h",
    "launcher/PreinstalledPackConfig.cpp.in",
    "launcher/PreinstalledPackConfig.h",
    "docs/DEEP-FREEZE-PREINSTALL.md",
}
# Account/runtime changes are permitted only when the new review mode
# is explicitly requested; they are not absorbed into the legacy UI audit.
ACCOUNTS = {
    "cmake/DeepFreezeClientId.cmake",
    "buildconfig/BuildConfig.cpp.in",
    "buildconfig/BuildConfig.h",
    "launcher/minecraft/auth/MinecraftAccount.h",
    "launcher/ui/dialogs/MSALoginDialog.ui",
    "docs/DEEP-FREEZE-RELEASE-GATE.md",
    "docs/DEEP-FREEZE-NATIVE-LAUNCH.md",
    "docs/DEEP-FREEZE-MICROSOFT.md",
    "launcher/LaunchController.cpp",
    "launcher/launch/LaunchTask.h",
    "launcher/launch/steps/CheckJava.cpp",
    "launcher/launch/steps/CheckJava.h",
    "launcher/minecraft/auth/AccountData.cpp",
    "launcher/minecraft/auth/ProtectedAccountRecords.h",
    "launcher/minecraft/PackProfile.cpp",
    "launcher/minecraft/PackProfile.h",
    "launcher/minecraft/auth/AuthPolicy.h",
    "launcher/minecraft/auth/AuthFlow.cpp",
    "launcher/minecraft/auth/AuthFlow.h",
    "launcher/minecraft/auth/steps/MSAStep.cpp",
    "launcher/minecraft/auth/steps/MSAStep.h",
    "launcher/minecraft/auth/steps/MSADeviceCodeStep.cpp",
    "launcher/minecraft/auth/steps/MSADeviceCodeStep.h",
    "launcher/minecraft/auth/AccountList.cpp",
    "launcher/minecraft/auth/AccountList.h",
    "launcher/minecraft/auth/AccountFileProtection.cpp",
    "launcher/minecraft/auth/AccountFileProtection.h",
    "launcher/minecraft/auth/AccountStorage.h",
    "launcher/minecraft/auth/AuthStep.h",
    "launcher/minecraft/auth/MinecraftAccount.cpp",
    "launcher/minecraft/auth/Parsers.cpp",
    "launcher/minecraft/auth/steps/EntitlementsStep.cpp",
    "launcher/minecraft/auth/steps/GetSkinStep.cpp",
    "launcher/minecraft/auth/steps/LauncherLoginStep.cpp",
    "launcher/minecraft/auth/steps/MinecraftProfileStep.cpp",
    "launcher/minecraft/auth/steps/XboxAuthorizationStep.cpp",
    "launcher/minecraft/auth/steps/XboxAuthorizationStep.h",
    "launcher/minecraft/auth/steps/XboxUserStep.cpp",
    "launcher/minecraft/launch/NativeGameLaunch.h",
    "launcher/minecraft/launch/LauncherPartLaunch.cpp",
    "launcher/minecraft/MinecraftInstance.cpp",
    "launcher/net/Request.cpp",
    "launcher/net/Request.h",
    "launcher/net/ApiHeaderProxy.h",
    "tests/CMakeLists.txt",
    "tests/NativeGameLaunch_test.cpp",
    "tests/NativeGameLaunch_test.h",
    "launcher/ui/LoaderVersionFilter.h",
    "launcher/ui/dialogs/InstallLoaderDialog.cpp",
    "launcher/ui/dialogs/InstallLoaderDialog.h",
    "launcher/ui/dialogs/MSALoginDialog.cpp",
    "launcher/ui/dialogs/MSALoginDialog.h",
    "launcher/ui/pages/global/APIPage.cpp",
    "launcher/ui/pages/global/APIPage.h",
    "launcher/ui/pages/global/APIPage.ui",
    "launcher/ui/pages/global/AccountListPage.cpp",
    "launcher/ui/pages/global/AccountListPage.ui",
    "launcher/ui/pages/modplatform/CustomPage.cpp",
    "launcher/ui/pages/modplatform/CustomPage.h",
}
ITEMS = {
    "connect", "disconnect", "setShortcut", "setShortcuts", "QShortcut", "addAction",
    "addActions", "addMenu", "addSeparator", "insertActionBefore", "insertSeparator",
    "setMenu", "removeAction", "setSourceModel", "setModel", "setSelectionMode",
    "installEventFilter", "setContextMenuPolicy", "setSourceOfGroupCollapseStatus",
    "setPopupMode", "setSelectedInstanceById", "setInstanceActionsEnabled",
    "getInstanceById", "populateLaunchMenu", "setupUi",
}
SELECTION = {
    "instanceChanged", "instanceDataChanged", "instanceSelectRequest", "selectionBad",
    "setInstanceActionsEnabled", "setSelectedInstanceById", "refreshCurrentInstance",
}
TOKEN = re.compile(
    r'''(?P<raw>(?:(?:u8|u|U|L)?R)"(?P<delim>[^\s()\\]{0,16})\(.*?\)(?P=delim)")'''
    r'''|//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|'''
    r'''[a-zA-Z_]\w*|::|->|&&|\|\||==|!=|[^\s]''',
    re.S,
)


def git(*args):
    env = dict(os.environ, GIT_ALLOW_PROTOCOL="", GIT_TERMINAL_PROMPT="0", GIT_OPTIONAL_LOCKS="0")
    return subprocess.check_output(
        ["git", "--no-lazy-fetch", "--no-replace-objects", *args],
        cwd=ROOT, timeout=30, env=env,
    )


def baseline(path):
    return git("cat-file", "blob", f"{PIN}:{path}").decode("utf-8-sig")


def current(path):
    f = ROOT / path
    if not f.is_file() or f.resolve() != f or f.stat().st_nlink != 1:
        raise ValueError(f"Expected regular checked-out file: {path}")
    if f.stat().st_size > 1_000_000:
        raise ValueError(f"Unexpected size: {path}")
    return f.read_text(encoding="utf-8-sig")


def tokens(source):
    return [t.group() for t in TOKEN.finditer(source) if not t.group().startswith(("//", "/*"))]


def closing(data, start, opening, close):
    depth = 1
    for i in range(start + 1, len(data)):
        depth += int(data[i] == opening) - int(data[i] == close)
        if depth == 0:
            return i
    raise ValueError("Unbalanced C++ delimiters")


def calls(t):
    result = Counter()
    for i in range(len(t) - 1):
        if t[i] not in ITEMS or t[i + 1] != "(":
            continue
        if i >= 2 and t[i - 1] == "->":
            start = i - 4 if t[i - 3] == "->" else i - 2
        else:
            start = i
        end = closing(t, i + 1, "(", ")")
        result[tuple(t[max(0, start):end + 1])] += 1
    return result


def selection_bodies(t):
    result = {}
    for i in range(2, len(t) - 1):
        if t[i - 2:i] == ["MainWindow", "::"] and t[i] in SELECTION and t[i + 1] == "(":
            end = closing(t, i + 1, "(", ")") + 1
            if t[end] != "{":
                raise ValueError(f"Cannot locate native body: {t[i]}")
            result[t[i]] = t[end + 1:closing(t, end, "{", "}")]
    return result


def subsequence(expected, seen):
    actual = iter(seen)
    return all(any(item == other for other in actual) for item in expected)


def widget_check(before, after):
    def index(tree, kind):
        items = tree.findall(f".//{kind}")
        found = {item.attrib["name"]: item for item in items}
        if len(found) != len(items):
            raise ValueError(f"Nonunique XML identifier: {kind}")
        return found

    a, b = ET.fromstring(before), ET.fromstring(after)
    if a.findtext("./class") != "MainWindow" or b.findtext("./class") != "MainWindow":
        raise ValueError("Changed native UI form class")
    actions = index(a, "action")
    new_actions = index(b, "action")
    wa = index(a, "widget")
    wb = index(b, "widget")
    keys = 0
    links = 0
    for name, old in actions.items():
        new = new_actions[name]
        for prop in ("checkable", "checked", "enabled", "visible", "shortcut", "shortcutContext", "menuRole", "autoRepeat"):
            lhs = old.find(f"property[@name='{prop}']")
            rhs = new.find(f"property[@name='{prop}']")
            normalize = lambda v: None if v is None else tuple((x.tag, (x.text or "").strip(), sorted(x.attrib.items())) for x in v.iter())
            if normalize(lhs) != normalize(rhs):
                raise ValueError(f"Changed action behavior: {name}/{prop}")
            keys += prop == "shortcut" and lhs is not None
    for name, old in wa.items():
        cur = wb[name]
        if old.get("class") != cur.get("class"):
            raise ValueError(f"Changed existing widget class: {name}")
        prior = [n.get("name") for n in old.findall("addaction")]
        now = [n.get("name") for n in cur.findall("addaction")]
        if not subsequence(prior, now):
            raise ValueError(f"Lost/reordered original menu items: {name}")
        links += len(prior)
    def bindings(root):
        return [
            tuple(c.findtext(key) for key in ("sender", "signal", "receiver", "slot"))
            for c in root.findall("./connections/connection")
        ]
    if bindings(a) != bindings(b):
        raise ValueError("Changed Designer signal-slot wiring")
    return {"actions": len(actions), "menus": sum(w.get("class") == "QMenu" for w in wa.values()),
            "toolbars": 3, "menu_entries_including_separators": links, "designer_shortcuts": keys}


def changed_paths():
    def split(raw):
        return {p.decode("utf-8") for p in raw.split(b"\0") if p}
    changed = split(git("diff", "--name-only", "-z", "--no-ext-diff", "--no-textconv",
                        "--ignore-submodules=none", PIN, "--"))
    new = split(git("ls-files", "-z", "--others", "--exclude-standard"))
    return changed, new


def allowed(path):
    return (
        path in KNOWN or NEW_UI.fullmatch(path)
        or path.startswith(("launcher/ui/instanceview/", "program_info/", "qa/deep-freeze/"))
        or path in {"docs/PRIVATE-QA.md", "docs/DEEP-FREEZE.md", "docs/DEEP-FREEZE-ISOLATION.md",
                    "docs/DEEP-FREEZE-NOTICES.md", "docs/DEEP-FREEZE-PORTABLE.md"}
    )


def account_entries(device_only=False):
    dialog_entry = "MSALoginDialog dlg(parent)" if device_only else "QMessageBox method"
    paths = {
        "controller": ("launcher/LaunchController.cpp", "void LaunchController::executeTask()", "MSALoginDialog::hasConfiguration()", "JavaCommon::checkJVMArgs"),
        "application": ("launcher/Application.cpp", "bool Application::launch(", "MSALoginDialog::hasConfiguration()", "instance->setLaunchController"),
        "account-add": ("launcher/ui/pages/global/AccountListPage.cpp", "void AccountListPage::on_actionAddMicrosoft_triggered()", "MSALoginDialog::hasConfiguration()", "MSALoginDialog::newAccount"),
        "auth-method": ("launcher/ui/dialogs/MSALoginDialog.cpp", "MinecraftAccountPtr MSALoginDialog::newAccount(", "if (!hasConfiguration()", dialog_entry),
        "auth-exec": ("launcher/ui/dialogs/MSALoginDialog.cpp", "int MSALoginDialog::exec()", "m_clientId.isEmpty()", "new AuthFlow"),
    }
    for case, (name, signature, guard, first_effect) in paths.items():
        text = current(name).split(signature, 1)[1].split("\n}\n", 1)[0]
        if guard not in text or first_effect not in text or text.index(guard) >= text.index(first_effect):
            raise ValueError(f"Account guard does not precede side effects: {case}")
    if (ROOT / "launcher/minecraft/auth/AccountStorage.h").is_file():
        app = current("launcher/Application.cpp")
        block = app.split("// and accounts", 1)[1].split("// init the http meta cache", 1)[0]
        if not re.search(r'#ifdef Q_OS_WIN\s+.*?setProtectedListFilePath\(.*?accounts\.dpapi.*?'
                         r'#else\s+.*?setListFilePath\("accounts\.json".*?#endif', block, re.S):
            raise ValueError("Windows account storage no longer switches independently to the protected format")
        protected = current("launcher/minecraft/auth/AccountStorage.h")
        accounts = current("launcher/minecraft/auth/AccountList.cpp")
        if "setDirectWriteFallback(false)" not in protected or "removeRecursively" in accounts or not all(
                pointer in accounts for pointer in ("&AccountFileProtection::protect", "&AccountFileProtection::unprotect")):
            raise ValueError("Protected account store lost fixed DPAPI callbacks or no-direct-write guarantee")
        ordered_storage = {
            "storage-launch": ("launcher/Application.cpp", "bool Application::launch(",
                               "accounts()->protectedStorageUsable()", "instance->setLaunchController"),
            "storage-controller": ("launcher/LaunchController.cpp", "void LaunchController::executeTask()",
                                   "accounts()->protectedStorageUsable()", "JavaCommon::checkJVMArgs"),
            "storage-auth-method": ("launcher/ui/dialogs/MSALoginDialog.cpp", "MinecraftAccountPtr MSALoginDialog::newAccount(",
                                    "accounts()->protectedStorageUsable()", dialog_entry),
            "storage-auth-task": ("launcher/ui/dialogs/MSALoginDialog.cpp", "int MSALoginDialog::exec()",
                                  "accounts()->protectedStorageUsable()", "new AuthFlow"),
        }
        for case, (name, signature, guard, effect) in ordered_storage.items():
            body = current(name).split(signature, 1)[1].split("\n}\n", 1)[0]
            if guard not in body or effect not in body or body.index(guard) >= body.index(effect):
                raise ValueError(f"Protected storage guard does not precede side effects: {case}")
        paths.update(ordered_storage)
        paths["windows-protected-storage"] = None
    return sorted(paths)



def verify_device_only_sources():
    dialog = current("launcher/ui/dialogs/MSALoginDialog.cpp")
    settings = current("launcher/ui/pages/global/APIPage.cpp")
    settings_ui = current("launcher/ui/pages/global/APIPage.ui")
    app = current("launcher/Application.cpp").split("QString Application::getMSAClientID()", 1)[1].split("\n}\n", 1)[0]
    flow = current("launcher/minecraft/auth/AuthFlow.cpp")
    flow_header = current("launcher/minecraft/auth/AuthFlow.h")
    root_cmake = current("CMakeLists.txt")
    launch_cmake = current("launcher/CMakeLists.txt")
    new_account = dialog.split("MinecraftAccountPtr MSALoginDialog::newAccount(", 1)[1].split("\n}\n", 1)[0]
    entry = dialog.split("int MSALoginDialog::exec()", 1)[1].split("\n}\n", 1)[0]
    queued_start = "QMetaObject::invokeMethod(this" in entry and "Qt::QueuedConnection" in entry
    if (new_account.count("MSALoginDialog dlg(parent)") != 1 or "QMessageBox method" in new_account
            or not queued_start or entry.count("m_task->start()") != 1
            or not (entry.index("QMetaObject::invokeMethod(this") < entry.index("m_task->start()")
                    < entry.index("Qt::QueuedConnection") < entry.index("return QDialog::exec()"))
            or entry.count("new AuthFlow") != 1 or entry.count("AuthFlow::Action::DeviceCode") != 1):
        raise ValueError("Device entry is no longer one direct Qt dialog with an interceptable pre-auth start")
    if ("enum class Action { Refresh = 0, DeviceCode = 2 }" not in flow_header
            or "m_action != Action::Refresh && m_action != Action::DeviceCode" not in flow
            or any(token in dialog + flow + flow_header + root_cmake + launch_cmake
                   for token in ("QOAuth2AuthorizationCodeFlow", "QOAuthHttpServerReplyHandler",
                                 "&AuthFlow::authorizeWithBrowser,", "Action::Login", "Qt6::NetworkAuth"))):
        raise ValueError("Device-only source reintroduced the browser grant/loopback path")
    if ("deepFreezeMsaServiceStatus" not in settings_ui or 'name="msaClientID"' in settings_ui
            or 'name="msaClientIDError"' in settings_ui or 's->set("MSAClientIDOverride"' in settings):
        raise ValueError("The Services page must present status only and avoid altering an ID")
    if ("if (!BuildConfig.MSA_CLIENT_ID.isEmpty())" not in app
            or app.find("return AuthPolicy::clientId(BuildConfig.MSA_CLIENT_ID)") < 0
            or app.find("return AuthPolicy::clientId(BuildConfig.MSA_CLIENT_ID)") >= app.find("MSAClientIDOverride")
            or "if(DEEP_FREEZE_BUILD_QA AND (DEEP_FREEZE_SHIP_PUBLIC_MSA_ID" not in root_cmake):
        raise ValueError("The approved built-in public identity must precede an override and remain absent from QA")
    return ["direct-device-entry", "queued-auth-start", "no-browser-grant", "readonly-services",
            "compiled-id-precedence", "qa-built-in-id-forbidden"]


def verify_pack_seed_sources():
    app = current("launcher/Application.cpp")
    start = app.index("// initialize and load all instances")
    end = app.index("// and accounts", start)
    startup = app[start:end]
    app_guard = (
        'm_portable && !parser.isSet("dir") && dataDirEnv.isEmpty()',
        'instDir == QStringLiteral("instances") && additionalDirs.isEmpty()',
        '!m_liveCheck && m_instanceIdToLaunch.isEmpty() && m_instanceIdToShowWindowOf.isEmpty()',
        'm_urlsToImport.isEmpty()',
        'QDir::cleanPath(m_dataPath) == QDir(m_rootPath).filePath(QStringLiteral("UserData"))',
        'DeepFreezePreinstall::install(m_rootPath, m_dataPath, DeepFreezePreinstall::manifestSha256())',
        'm_preinstalledPackWarning = (seeded == Result::Missing || seeded == Result::Rejected)',
        'm_instances.reset(new InstanceList(',
        'm_instances->loadList()',
    )
    order = [startup.index(token) for token in app_guard]
    if (order != sorted(order) or app.count("DeepFreezePreinstall::install(") != 1
            or "#ifdef Q_OS_WIN" not in startup[:order[0]] or "#endif" not in startup[order[6]:order[7]]
            or "std::exchange(m_preinstalledPackWarning, false)" not in app):
        raise ValueError("First-run installer lost its one, guarded pre-enumeration entry")
    helper = current("launcher/PreinstalledPack.cpp")
    evidence = (
        'MaxManifest = 64 * 1024', 'MaxMod = 256 * 1024 * 1024', 'MaxModsTotal = 1024LL * 1024 * 1024',
        'MaxMods = 128', 'GetDriveTypeW(wide(drive)) != DRIVE_FIXED', 'FILE_FLAG_OPEN_REPARSE_POINT',
        'FILE_ATTRIBUTE_REPARSE_POINT', 'info.nNumberOfLinks != 1', 'QCryptographicHash::Sha256',
        'uniqueKeys(bytes)', 'seen.contains(digest)', 'FILE_SHARE_READ', 'QIODevice::NewOnly',
        'CREATE_NEW', 'Result::AlreadyHandled', 'MoveFileExW(wide(sourceNative), wide(targetNative), 0)',
        'QStringLiteral("/UserData")', 'QStringLiteral("/instances")', 'QStringLiteral("/deep-freeze-26-4mods")',
        'QStringLiteral("/.deep-freeze-pack6-once")', 'QStringLiteral("/manifest.json")',
        "name=26.4mods (clean base)",
    )
    if not all(token in helper for token in evidence) or any(token in helper for token in (
            "QProcess", "QNetwork", "QStandardPaths", "ExtractZip", "InstanceImportTask", "removeRecursively", "getenv")):
        raise ValueError("Preinstall helper expanded beyond its local copy/commit policy")
    source = current(MAIN + ".cpp")
    modal = source.split("MainWindow::showPreinstalledPackWarning()")[1].split("void MainWindow::resizeEvent", 1)[0]
    if (not all(x in modal for x in ('!isVisible() || isMinimized() || !APPLICATION->takePreinstalledPackWarning()',
            '"deepFreezePreinstalledPackWarning"', "Qt::PlainText", "Qt::NonModal", "warning->show()"))
            or any(x in modal for x in ("m_dataPath", "m_rootPath", "exec()", "openUrl"))):
        raise ValueError("One-time preinstall warning must be non-modal and not disclose a path")
    cfg = current("launcher/PreinstalledPackConfig.cpp.in")
    cmake = current("CMakeLists.txt")
    if ('QByteArrayLiteral("@Launcher_DEEP_FREEZE_PACK_SHA256@")' not in cfg
            or 'set(Launcher_DEEP_FREEZE_PACK_SHA256 "" CACHE STRING' not in cmake):
        raise ValueError("Packaging seed configuration must be empty by default and exact when sealed")
    return {"first_run_before_instance_scan": True, "owner_root_and_one_shot": True, "runtime_verified": False}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--accounts", action="store_true", help="Separately review exact Accounts/runtime source paths")
    parser.add_argument("--pack-seed", action="store_true", help="Review exact one-shot preinstall scope")
    parser.add_argument("--device-only", action="store_true", help="Require the Qt5 device-only source contract")
    args = parser.parse_args()
    if args.device_only and not args.accounts:
        parser.error("--device-only requires --accounts")
    if git("rev-parse", PIN).decode().strip() != PIN:
        raise ValueError("Missing pinned source")
    changed, untracked = changed_paths()
    unknown = sorted(p for p in changed | untracked if not allowed(p)
                     and not (args.accounts and p in ACCOUNTS) and not (args.pack_seed and p in PACK_SEED))
    if unknown:
        raise ValueError(f"Unexpected changes outside allowed paths: {unknown}")
    result = widget_check(baseline(MAIN + ".ui"), current(MAIN + ".ui"))
    old = tokens(baseline(MAIN + ".cpp"))
    now = tokens(current(MAIN + ".cpp"))
    old_calls, new_calls = calls(old), calls(now)
    missing = old_calls - new_calls
    if missing:
        raise ValueError(f"Missing native behaviors: {[' '.join(t[:75]) for t in missing]}")
    old_selection, new_selection = selection_bodies(old), selection_bodies(now)
    if set(old_selection) != SELECTION:
        raise ValueError(f"Unexpected baseline selection inventory: {old_selection.keys()}")
    for method, code in old_selection.items():
        if not subsequence(code, new_selection.get(method, [])):
            raise ValueError(f"Original selection operations missing: {method}")
    def headers(source):
        return Counter(re.findall(r"\b(on_action\w+|isClosing)\s*\(", source))
    h, g = (baseline(MAIN + ".h"), current(MAIN + ".h"))
    if headers(h) - headers(g) or not re.search(r"class\s+MainWindow\s*:\s*public\s+QMainWindow", g):
        raise ValueError("Lost native MainWindow type/implicit slot")
    result.update(pinned_revision=PIN, action_slot_tokens=sum(headers(h).values()),
                  explicit_connect_calls=sum(v for k, v in old_calls.items() if k[0] == "connect"),
                  explicit_disconnect_calls=sum(v for k, v in old_calls.items() if k[0] == "disconnect"),
                  protected_call_sites=sum(old_calls.values()), selection_methods=len(old_selection),
                  changed=sorted(changed), untracked_review_scope=sorted(untracked),
                  visual_exception_requires_manual_review=sorted(changed & KNOWN),
                  runtime_verified=False)
    if args.accounts:
        result["account_changes_for_manual_review"] = sorted((changed | untracked) & ACCOUNTS)
        result["account_source_edges"] = account_entries(args.device_only)
    if args.device_only:
        result["device_only_source_contract"] = verify_device_only_sources()
    if args.pack_seed:
        result["pack_seed_source_contract"] = verify_pack_seed_sources()
    print(json.dumps(result, indent=2, ensure_ascii=True))


if __name__ == "__main__":
    try:
        main()
    except (ValueError, KeyError, ET.ParseError, OSError, subprocess.SubprocessError) as error:
        print(f"Static parity audit: FAIL: {error}", file=sys.stderr)
        sys.exit(1)

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""In a VS x64 dev shell after configure: python -B qa/deep-freeze/verify_isolation.py.

Compile (never execute) the two production startup decisions against constexpr
fake profiles.  A non-Windows control ensures probes would be observable.
The test does not execute a launcher, use a real profile, or follow its paths.
"""
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "build-private"
if not BUILD.is_dir() or BUILD.resolve() != BUILD:
    raise SystemExit("Expected the private build area")

source = (ROOT / "launcher/Application.cpp").read_text(encoding="utf-8-sig")
config = (BUILD / "msvc-x64/buildconfig/BuildConfig.cpp").read_text(encoding="utf-8-sig")
ui = (ROOT / "launcher/ui/MainWindow.cpp").read_text(encoding="utf-8-sig")
dialog = (ROOT / "launcher/ui/dialogs/NewInstanceDialog.cpp").read_text(encoding="utf-8-sig")

for key, value in [("LAUNCHER_CONFIGFILE", "deepfreeze.cfg"), ("LAUNCHER_NAME", "DeepFreeze")]:
    if re.findall(r'^\s*' + key + r'\s*=\s*"([^"]*)";', config, re.M) != [value]:
        raise SystemExit("Wrong generated " + key)

ctor = source.split("Application::Application(int& argc, char** argv)", 1)[1].split("performMainStartupAction();", 1)[0]
if not all(token in ctor for token in (
        "setOrganizationName(BuildConfig.LAUNCHER_NAME);",
        "setApplicationName(BuildConfig.LAUNCHER_NAME);",
        'FS::PathCombine(m_rootPath, "UserData")',
        "dataPath = portableUserData;")):
    raise SystemExit("Unreviewed directory-selection policy")

def guarded(marker):
    i = ctor.index(marker)
    section = ctor[ctor.rindex("\n#if", 0, i)+1:ctor.index("\n#endif", i)+7]
    for line in section.splitlines():
        if "#" in line and line.strip() not in ("#ifdef Q_OS_WIN", "#ifndef Q_OS_WIN", "#else", "#endif"):
            raise SystemExit("Unreviewed directive")
    return section

migration = guarded("auto migrated = handleDataMigration(")
settings = guarded("m_settings.reset(new INISettingsObject(BuildConfig.LAUNCHER_CONFIGFILE")
remaining = ctor.replace(migration, "").replace(settings, "")
remaining = re.sub(r"//.*", "", remaining)
# qrc-only icon directories are not filesystem paths.
remaining = re.sub(r'":/icons/multimc/(?:32x32|50x50|128x128|scalable)/instances/"', '""', remaining)
if re.search(r"handleDataMigration|multimc|polymc|prismlauncher\.cfg|new INISettingsObject", remaining, re.I):
    raise SystemExit("Unexpected additional startup path")
if not all(token in ui for token in (
        "void MainWindow::on_actionAddInstance_triggered()", "NewInstanceDialog newInstDlg(",
        "addInstance(QUrl::fromLocalFile(path).toString());", "void MainWindow::processURLs(")):
    raise SystemExit("Missing manual instance import action")
if not all(token in dialog for token in ("m_importPage = new ImportPage(this);",
                                         "m_importPage->setUrl(url);", "pages.append(m_importPage);")):
    raise SystemExit("Missing import page")

probe = r"""
#include <initializer_list>
#include <string_view>
using S = std::string_view;
struct QStandardPaths {
    enum { AppDataLocation };
    static constexpr int writableLocation(int) { return 1; }
};
struct FS { static constexpr S PathCombine(int, S path) { return path; } };
struct Build { S LAUNCHER_CONFIGFILE = "deepfreeze.cfg"; };
struct App {
    bool poly, multi;
    S dataPath = "isolated";
    Build BuildConfig;
    int probes = 0;
    int configCount = 0;
    bool correct = true;
    constexpr bool handleDataMigration(S, S path, S, S) {
        ++probes;
        if (path == "../../PolyMC") return poly;
        if (path == "../../multimc") return multi;
        correct = false;
        return false;
    }
    struct INISettingsObject {
        constexpr INISettingsObject(S path, App* app) {
            app->correct &= path == "deepfreeze.cfg";
            ++app->configCount;
        }
        constexpr INISettingsObject(std::initializer_list<S> paths, App* app) {
            app->correct &= *paths.begin() == "deepfreeze.cfg";
            app->configCount += static_cast<int>(paths.size());
        }
    };
    struct Settings {
        constexpr void reset(INISettingsObject* obj) { delete obj; }
    } m_settings;
    constexpr bool check() {
@migration@
@settings@
#ifdef Q_OS_WIN
        return correct && probes == 0 && configCount == 1;
#else
        return correct && probes == (poly ? 1 : 2) && configCount == 3;
#endif
    }
};
static_assert(App{false, false}.check());
static_assert(App{true, false}.check());
static_assert(App{false, true}.check());
static_assert(App{true, true}.check());
""".replace("@migration@", migration).replace("@settings@", settings)

cl = shutil.which("cl.exe")
if not cl or not Path(cl).is_absolute():
    raise SystemExit("Run under the x64 MSVC developer environment")
env = {k:v for k,v in os.environ.items() if k.upper() not in ("CL", "_CL_")}
with tempfile.TemporaryDirectory(prefix="isolation-", dir=BUILD) as out:
    unit = Path(out) / "decisions.cpp"
    unit.write_text(probe, encoding="utf-8")
    for mode in ("/UQ_OS_WIN", "/DQ_OS_WIN=1"):
        subprocess.run([cl, "/nologo", "/Zs", "/std:c++20", "/utf-8", "/EHsc", mode, str(unit)],
                       check=True, env=env, cwd=out, timeout=60)
print("PASS: 4 Windows synthetic states, 4 non-Windows controls; manual import source wiring retained.")

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Generate a private, QA-only Application.cpp outside the source tree."""
import argparse
from pathlib import Path
import re


def emit(source, out):
    original = source.read_text(encoding="utf-8-sig")
    ctor = "Application::Application(int& argc, char** argv) : QApplication(argc, argv)\n{\n"
    end = "\n    performMainStartupAction();\n}\n"
    if original.count(ctor) != 1 or original.count(end) != 1:
        raise ValueError("Unrecognized Application constructor: review shadow splice")
    before, remainder = original.split(ctor)
    boot, after = remainder.split(end)
    # Copy only declarative registerSetting calls, not the bootstrap block.
    start = 'm_settings->registerSetting("IconTheme", QString());'
    stop = '// Init page provider'
    if boot.count(start) != 1 or boot.count(stop) != 1:
        raise ValueError("Unrecognized settings block")
    segment = boot.split(start)[1].split(stop)[0]
    settings = [start]
    rx = re.compile(r'm_settings->registerSetting\((?:\{ "[A-Za-z0-9_", ]+" \}|"\w+"), (?:Q?String\(\)|"[^"\\]*"|true|false|-?\d+)\);')
    for line in segment.splitlines():
        stripped = line.strip()
        if rx.fullmatch(stripped):
            settings.append(stripped)
    settings += [
        'm_settings->registerSetting("ConsoleFont", "Consolas");',
        'm_settings->registerSetting("ConsoleFontSize", 11);',
        'm_settings->registerSetting("DownloadsDir", "downloads");',
        'm_settings->registerSetting({"MaxMemAlloc", "MaxMemoryAlloc"}, 2048);',
        'm_settings->registerSetting("AutomaticJavaSwitch", false);',
        'm_settings->registerSetting("AutomaticJavaDownload", false);',
        'm_settings->registerSetting("PastebinType", 0);',
        'm_settings->registerSetting("MetaURLOverride", "");',
        'm_settings->registerSetting("ResourceURLOverride", "");',
        'm_settings->registerSetting("LegacyFMLLibsURLOverride", "");',
    ]
    if len(settings) < 100:
        raise ValueError("Missing majority of audited literal settings")
    settings_file = out.parent / "QaSettings.inc"
    settings_file.write_text("// Settings adapted from launcher/Application.cpp (see shadow source header).\n" +
                             "\n".join(settings) + "\n", encoding="utf-8")
    register = boot.split("    // Commandline parsing\n", 1)[1].split("    parser.process(arguments());", 1)[0]
    start_guard = "    // Account selectors are not standalone operations.\n"
    if boot.count(start_guard) != 1 or register.count("parser.addOptions(") != 1:
        raise ValueError("Unrecognized CLI argument registrations/guard")
    guard = boot.split(start_guard, 1)[1].split("        std::cerr", 1)[0]
    expected_guard = (
        "    if ((!m_serverToJoin.isEmpty() || !m_worldToJoin.isEmpty() || !m_profileToUse.isEmpty() ||\n"
        "         !m_localAccountReferenceToUse.isEmpty() || m_launchOffline) && m_instanceIdToLaunch.isEmpty()) {\n"
    )
    if guard != expected_guard:
        raise ValueError("Unrecognized CLI argument combination check")

    # Mirror only the audited, pure selector block. The production error
    # handler is deliberately not copied; shadow parsing exits with false.
    selector = (
        '    const auto legacyProfile = parser.value("profile");\n'
        '    const auto localReference = parser.value("local-account-id");\n'
        '    const auto selector = LocalAccountReference::select(\n'
        '        parser.isSet("local-account-id") ? std::optional<QStringView>(QStringView(localReference)) : std::nullopt,\n'
        '        parser.isSet("profile") ? std::optional<QStringView>(QStringView(legacyProfile)) : std::nullopt);\n'
    )
    assign_selector = (
        '    if (selector->kind == LocalAccountReference::SelectorKind::LocalReference) {\n'
        '        m_localAccountReferenceToUse = selector->value;\n'
        '    } else if (selector->kind == LocalAccountReference::SelectorKind::LegacyName) {\n'
        '        m_profileToUse = selector->value;\n'
        '    }\n'
    )
    reject_selector = (
        '    if (!selector) {\n'
        '        std::cerr << "Provide exactly one valid account selector.\\n";\n'
        '        m_status = Application::Failed;\n'
        '        return;\n'
        '    }\n'
    )
    if boot.count(selector + reject_selector + assign_selector) != 1:
        raise ValueError("Unrecognized CLI account selector validation")
    definitions = (
        '    const auto m_serverToJoin = parser.value("server");\n'
        '    const auto m_worldToJoin = parser.value("world");\n'
        '    const auto m_launchOffline = parser.isSet("offline");\n'
        '    const auto m_instanceIdToLaunch = parser.value("launch");\n'
        '    QString m_profileToUse;\n'
        '    QString m_localAccountReferenceToUse;\n'
        + selector + '    if (!selector) return false;\n' + assign_selector
    )
    qa_cli = out.parent / "QaCommandline.inc"
    qa_cli.write_text("// Adapted from the Prism Application.cpp startup parser (see generated shadow source).\n"
                      '#include "minecraft/auth/LocalAccountReference.h"\n'
                      "inline bool parseQaLaunchShape(const QStringList& arguments)\n{\n"
                      "    const QLatin1String g_liveCheckFile(\"live.check\");\n"
                      + register + "    if (!parser.parse(arguments)) return false;\n"
                      + definitions + guard + "        return false;\n    }\n    return true;\n}\n",
                      encoding="utf-8")
    out.write_text(before + '#include "QaBootstrap.h"\n\n' + ctor
                   + '#include "Bootstrap.inc"\n}\n' + after, encoding="utf-8")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("source", type=Path)
    p.add_argument("output", type=Path)
    args = p.parse_args()
    source = args.source.resolve(strict=True)
    root = Path(__file__).resolve().parents[2]
    output = args.output.resolve()
    area = root / "build-private"
    if (source != root / "launcher" / "Application.cpp" or not area.is_dir()
            or area.resolve() != area or area not in output.parents
            or output.name != "ApplicationQa.cpp" or not output.parent.is_dir()):
        p.error("Source or private QA output outside the approved workspace")
    for file in (output, output.parent / "QaSettings.inc", output.parent / "QaCommandline.inc"):
        if file.is_symlink() or (file.exists() and (not file.is_file() or file.stat().st_nlink != 1)):
            p.error("QA output must be absent or a single regular file")
    emit(source, output)

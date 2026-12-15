#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Generate the private FTB source with one substitution, never a production file."""
import argparse
from pathlib import Path

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("source", type=Path)
p.add_argument("output", type=Path)
args = p.parse_args()
root = Path(__file__).resolve().parents[2]
source = args.source.resolve(strict=True)
output = args.output.resolve()
if (source != root / "launcher/ui/pages/modplatform/import_ftb/ListModel.cpp"
        or root / "build-private" not in output.parents
        or output.name != "ListModelQa.cpp" or not output.parent.is_dir()):
    p.error("Expected a project FTB source and a private build target")
content = source.read_text(encoding="utf-8-sig")
old = "    QString partialPath = QDir::homePath();"
if content.count(old) != 1 or "QDir::homePath()" not in old:
    p.error("Unexpected FTB source shape")
if output.is_symlink() or (output.exists() and output.stat().st_nlink != 1):
    p.error("Output must be an unlinked, regular private build file")
output.write_text('#include "QaFtbFixture.h"\n' + content.replace(old, "    QString partialPath = qaFtbHome();"), encoding="utf-8")

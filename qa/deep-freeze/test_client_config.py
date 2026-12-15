#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the actual CMake client-ID policy without configuring Qt or calling providers."""
import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
MODULE = ROOT / "cmake/DeepFreezeClientId.cmake"
MARKER = "must be empty or a single nonzero Microsoft Application (client) ID"
CASES = (
    ("unset remains disabled", "", ""),
    ("whitespace remains disabled", " \t ", ""),
    ("registered-ID shape (synthetic)", "15ed61ae-82d0-41fb-8dd1-d24a1f2c87e7", "15ed61ae-82d0-41fb-8dd1-d24a1f2c87e7"),
    ("pasted uppercase ID and whitespace", " \t15ED61AE-82D0-41FB-8DD1-D24A1F2C87E7  ", "15ed61ae-82d0-41fb-8dd1-d24a1f2c87e7"),
    ("null ID", "00000000-0000-0000-0000-000000000000", None),
    ("trailing input", "15ed61ae-82d0-41fb-8dd1-d24a1f2c87e7;bad", None),
    ("braces", "{15ed61ae-82d0-41fb-8dd1-d24a1f2c87e7}", None),
    ("non-ID token-shaped text", "this-is-not-a-client-id", None),
    ("strips no interior spaces", "15ed61a -82d0-41fb-8dd1-d24a1f2c87e7", None),
    ("ASCII only", "15ed61aé-82d0-41fb-8dd1-d24a1f2c87e7", None),
)
def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cmake", required=True, type=Path)
    parser.add_argument("--private-dir", required=True, type=Path)
    args = parser.parse_args()
    location = args.private_dir.resolve(strict=True)
    workspace = ROOT / "build-private"
    if not location.is_relative_to(workspace):
        raise SystemExit("Require project build-private work directory")
    cmake = args.cmake.resolve(strict=True)
    if cmake.name not in {"cmake", "cmake.exe"} or not cmake.is_file():
        raise SystemExit("Require the trusted CMake toolchain on this computer")
    with tempfile.TemporaryDirectory(dir=location, prefix="id-gate-") as work:
        script = Path(work) / "check.cmake"
        for name, value, expected in CASES:
            expected_value = expected or ""
            script.write_text(
                f"cmake_minimum_required(VERSION 3.25)\n"
                f"include([[{MODULE.as_posix()}]])\n"
                f"deep_freeze_normalize_client_id(result [[{value}]])\n"
                f"if(NOT result STREQUAL [[{expected_value}]])\n"
                f"  message(FATAL_ERROR \"Unexpected canonical ID\")\n"
                f"endif()\nmessage(STATUS \"synthetic client policy passed\")\n",
                encoding="utf-8",
            )
            p = subprocess.run([cmake, "-P", script], cwd=work, shell=False, stdin=subprocess.DEVNULL,
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=15)
            if expected is not None:
                if p.returncode != 0 or b"synthetic client policy passed" not in p.stdout:
                    raise RuntimeError(f"Case rejected: {name}")
            elif p.returncode == 0 or MARKER.split(" Microsoft")[0].encode("ascii") not in p.stderr:
                raise RuntimeError(f"Case accepted or unexpected error: {name}")
    print(f"PASS {len(CASES)} isolated CMake identity cases")
if __name__ == "__main__":
    main()

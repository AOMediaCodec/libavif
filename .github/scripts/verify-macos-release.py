#!/usr/bin/env python3
"""Verify the signatures of the three tools in a libavif macOS release ZIP."""

import argparse
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile


TOOLS = ("avifenc", "avifdec", "avifgainmaputil")
CODESIGN = "/usr/bin/codesign"


def require_developer_id(path, team_id):
    requirement = (
        "anchor apple generic"
        " and certificate 1[field.1.2.840.113635.100.6.2.6] exists"
        " and certificate leaf[field.1.2.840.113635.100.6.1.13] exists"
        f' and certificate leaf[subject.OU] = "{team_id}"'
    )
    verification = subprocess.run(
        [CODESIGN, "--verify", "--strict", "--all-architectures", "-R", f"={requirement}", str(path)],
        capture_output=True,
        text=True,
        check=False,
    )
    if verification.returncode:
        raise ValueError("signature fails Developer ID requirement for the expected team")

    architectures = subprocess.check_output(
        ["/usr/bin/lipo", "-archs", str(path)], stderr=subprocess.PIPE, text=True
    ).split()
    if not architectures:
        raise ValueError("no Mach-O architectures found")
    for architecture in architectures:
        details = subprocess.run(
            [CODESIGN, "--display", "--verbose=4", "--arch", architecture, str(path)],
            capture_output=True,
            text=True,
            check=True,
        ).stderr
        flags = re.search(r"^CodeDirectory .*?flags=0x([0-9a-f]+)", details, re.MULTILINE)
        if flags is None or not int(flags.group(1), 16) & 0x10000:
            raise ValueError(f"{architecture} signature lacks hardened runtime")
        if re.search(r"^Timestamp=.+$", details, re.MULTILINE) is None:
            raise ValueError(f"{architecture} signature lacks a secure timestamp")


def verify_archive(archive, team_id):
    failed = False
    with zipfile.ZipFile(archive) as release, tempfile.TemporaryDirectory() as staging:
        names = release.namelist()
        for name in TOOLS:
            try:
                if names.count(name) != 1:
                    raise ValueError("archive must contain exactly one copy at its root")
                extracted = Path(staging, name)
                with release.open(name) as source, extracted.open("wb") as destination:
                    shutil.copyfileobj(source, destination)
                require_developer_id(extracted, team_id)
            except (ValueError, subprocess.CalledProcessError) as error:
                print(f"{name}: FAIL ({error})", file=sys.stderr)
                failed = True
            else:
                print(f"{name}: verified Developer ID, hardened runtime, and timestamp")
    return 1 if failed else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("team_id")
    args = parser.parse_args()
    if re.fullmatch(r"[A-Z0-9]{10}", args.team_id) is None:
        parser.error("expected a 10-character Apple Team ID")
    try:
        return verify_archive(args.archive, args.team_id)
    except (OSError, zipfile.BadZipFile) as error:
        parser.exit(1, f"{args.archive}: {error}\n")


if __name__ == "__main__":
    raise SystemExit(main())

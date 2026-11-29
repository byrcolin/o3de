#!/usr/bin/env python3
#
# Copyright (c) Contributors to the Open 3D Engine Project.
# For complete copyright and license terms please see the LICENSE at the root of this distribution.
#
# SPDX-License-Identifier: Apache-2.0 OR MIT
#
#
"""
Creates the Shine and ShineExamples gems as a mechanical copy of LyShine and LyShineExamples.

Every file tracked by git under Gems/LyShine and Gems/LyShineExamples is copied, with the
"LyShine" name replaced in file paths and in the contents of text files. Nothing else changes:
type ids, serialized data and behavior stay identical to LyShine. Binary files (and Git LFS
pointers, which never contain the name) are copied byte for byte.

Run it from a clean checkout to reproduce the copy commit and diff the result against it:

    python scripts/migration/lyshine_to_shine.py
    git status            # only Gems/Shine and Gems/ShineExamples are new

Name mapping (case preserving, applied longest match first):
    LyShine -> Shine      lyShine -> shine      lyshine -> shine      LYSHINE -> SHINE

Links to the o3de.org documentation keep pointing at the LyShine pages until Shine has its own.
"""

import argparse
import pathlib
import re
import shutil
import subprocess
import sys

GEMS = {
    "Gems/LyShine": "Gems/Shine",
    "Gems/LyShineExamples": "Gems/ShineExamples",
}

# Order matters only for readability: the alternatives below never overlap.
NAME_MAP = {
    b"LyShine": b"Shine",
    b"lyShine": b"shine",
    b"lyshine": b"shine",
    b"LYSHINE": b"SHINE",
}
NAME_PATTERN = re.compile(b"|".join(re.escape(k) for k in NAME_MAP))

# Documentation links are left alone: there are no Shine pages on o3de.org yet.
PROTECTED_PATTERN = re.compile(rb"https?://(?:www\.)?o3de\.org/docs/[^\s\"'<>)]*")


def rename_bytes(data: bytes) -> bytes:
    pieces = []
    last = 0
    for protected in PROTECTED_PATTERN.finditer(data):
        pieces.append(NAME_PATTERN.sub(lambda m: NAME_MAP[m.group(0)], data[last:protected.start()]))
        pieces.append(protected.group(0))
        last = protected.end()
    pieces.append(NAME_PATTERN.sub(lambda m: NAME_MAP[m.group(0)], data[last:]))
    return b"".join(pieces)


def rename_path(relative_path: str) -> str:
    return rename_bytes(relative_path.encode("utf-8")).decode("utf-8")


def is_binary(data: bytes) -> bool:
    return b"\0" in data[:8192]


def tracked_files(engine_root: pathlib.Path, gem_dir: str) -> list:
    result = subprocess.run(
        ["git", "-C", str(engine_root), "ls-files", "-z", "--", gem_dir],
        check=True, capture_output=True)
    return [p for p in result.stdout.decode("utf-8").split("\0") if p]


def copy_gem(engine_root: pathlib.Path, source_gem: str, target_gem: str) -> int:
    count = 0
    for source_relative in tracked_files(engine_root, source_gem):
        target_relative = target_gem + rename_path(source_relative[len(source_gem):])
        source = engine_root / source_relative
        target = engine_root / target_relative
        target.parent.mkdir(parents=True, exist_ok=True)
        data = source.read_bytes()
        if is_binary(data):
            shutil.copyfile(source, target)
        else:
            target.write_bytes(rename_bytes(data))
        shutil.copymode(source, target)
        count += 1
    return count


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--engine-root", type=pathlib.Path,
                        default=pathlib.Path(__file__).resolve().parents[2],
                        help="Root of the o3de checkout (default: the checkout holding this script).")
    parser.add_argument("--force", action="store_true",
                        help="Delete existing Gems/Shine and Gems/ShineExamples first.")
    args = parser.parse_args()

    engine_root = args.engine_root.resolve()
    for source_gem, target_gem in GEMS.items():
        target = engine_root / target_gem
        if target.exists():
            if not args.force:
                print(f"{target} already exists; pass --force to replace it.", file=sys.stderr)
                return 1
            shutil.rmtree(target)

    for source_gem, target_gem in GEMS.items():
        count = copy_gem(engine_root, source_gem, target_gem)
        print(f"{source_gem} -> {target_gem}: {count} files")
    return 0


if __name__ == "__main__":
    sys.exit(main())

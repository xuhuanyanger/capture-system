#!/usr/bin/env python3
"""Check project-owned C/C++ files using the pinned clang-format release."""

import pathlib
import shutil
import subprocess
import sys


FORMATTER_VERSION = "19.1.7"
SOURCE_DIRECTORIES = ("include", "src", "tests", "tools")
SOURCE_SUFFIXES = {".c", ".h", ".cpp", ".hpp"}


def main():
    repository_root = pathlib.Path(__file__).resolve().parents[2]
    formatter = shutil.which("clang-format")
    if formatter is None:
        print(
            f"Install clang-format=={FORMATTER_VERSION} before checking format.",
            file=sys.stderr,
        )
        return 1

    version = subprocess.run(
        [formatter, "--version"], check=True, capture_output=True, text=True
    ).stdout.split()
    version_position = version.index("version") + 1 if "version" in version else 0
    if (
        version_position == 0
        or version_position >= len(version)
        or version[version_position] != FORMATTER_VERSION
    ):
        print(f"Expected clang-format {FORMATTER_VERSION}.", file=sys.stderr)
        return 1

    sources = sorted(
        str(path.relative_to(repository_root))
        for directory in SOURCE_DIRECTORIES
        for path in (repository_root / directory).rglob("*")
        if path.is_file() and path.suffix in SOURCE_SUFFIXES
    )
    if not sources:
        print("No project C/C++ sources found.", file=sys.stderr)
        return 1

    return subprocess.run(
        [formatter, "--dry-run", "--Werror", *sources], cwd=repository_root
    ).returncode


if __name__ == "__main__":
    sys.exit(main())

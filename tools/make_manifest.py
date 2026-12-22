"""Writes the file list of a package, `iraklia-files.txt` (format: client/updater/manifest.hpp).

    python tools/make_manifest.py <package folder> <version>

The updater only replaces or removes the files listed there, and checks each of them.
"""

import hashlib
import re
import sys
from pathlib import Path

NAME = "iraklia-files.txt"


def make_manifest(folder: Path, version: str) -> int:
    if not re.fullmatch(r"\d+\.\d+\.\d+(-[0-9A-Za-z.-]+)?", version):
        raise SystemExit(f"not a version: {version!r}")
    files = sorted(p for p in folder.rglob("*") if p.is_file() and p != folder / NAME)
    lines = [f"iraklia-files 1 {version}"]
    for p in files:
        lines.append(f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.relative_to(folder).as_posix()}")
    (folder / NAME).write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    return len(files)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    print(f"{NAME}: {make_manifest(Path(sys.argv[1]), sys.argv[2])} files")

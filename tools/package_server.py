"""Makes the server package: dist/Iraklia-server-<version>-windows-x64.zip or -linux-x64.tar.gz.

    python tools/package_server.py <version> <build folder> [--out dist] [--test-build]

Contents: the server (maps inside), start-server, README.txt, CHANGELOG.md and the file list used by updates
(iraklia-files.txt). On the system the server was built for. The release CI uses this script too.
"""

import argparse
import shutil
import subprocess
import sys
import tarfile
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from make_manifest import make_manifest  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
WINDOWS = sys.platform == "win32"


def main() -> None:
    parser = argparse.ArgumentParser(description=(__doc__ or "").splitlines()[0])
    parser.add_argument("version")
    parser.add_argument("build", type=Path)
    parser.add_argument("--out", type=Path, default=ROOT / "dist")
    parser.add_argument("--test-build", action="store_true", help="built with IRAKLIA_UPDATE_TEST (never published)")
    args = parser.parse_args()
    version = args.version.removeprefix("v")

    exe_name = "iraklia-server.exe" if WINDOWS else "iraklia-server"
    exe = next((p for p in (args.build / "bin/Release" / exe_name, args.build / "bin" / exe_name) if p.exists()), None)
    if exe is None:
        raise SystemExit(f"no {exe_name} in {args.build}")
    if (b"IRAKLIA_UPDATE_API" in exe.read_bytes()) != args.test_build:  # looks for updates on this computer
        raise SystemExit(f"{exe}: update test build = {not args.test_build} (IRAKLIA_UPDATE_TEST)")
    shown = subprocess.run([exe, "--version"], capture_output=True, text=True, check=True).stdout.strip()
    if shown != version:
        raise SystemExit(f"the executable says version {shown!r}, not {version!r}")

    name = f"Iraklia-server-{version}-" + ("windows-x64" if WINDOWS else "linux-x64")
    folder = args.out / name
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)
    shutil.copy2(exe, folder / exe_name)
    (folder / exe_name).chmod(0o755)
    start = "start-server.bat" if WINDOWS else "start-server.sh"
    script = (ROOT / "server/native" / start).read_text("utf-8")
    (folder / start).write_text(script, "utf-8", newline="\r\n" if WINDOWS else "\n")
    (folder / start).chmod(0o755)
    readme = (ROOT / "server/native/README-release.txt").read_text("utf-8").replace("{VERSION}", version)
    (folder / "README.txt").write_text(readme, "utf-8", newline="\r\n" if WINDOWS else "\n")
    shutil.copy2(ROOT / "CHANGELOG.md", folder)
    make_manifest(folder, version)

    if WINDOWS:
        package = args.out / f"{name}.zip"
        with zipfile.ZipFile(package, "w", zipfile.ZIP_DEFLATED) as z:
            for p in sorted(folder.rglob("*")):
                z.write(p, p.relative_to(args.out))
    else:
        package = args.out / f"{name}.tar.gz"
        with tarfile.open(package, "w:gz", format=tarfile.GNU_FORMAT) as t:
            t.add(folder, name)
    print(f"{package} ({package.stat().st_size / 1e6:.1f} MB)")


if __name__ == "__main__":
    main()

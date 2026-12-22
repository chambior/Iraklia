"""A whole update, for real: a small game (update_fake_game.cpp), the real updater, a local server for GitHub.

    python update_e2e.py <folder of the executables>

Also what goes wrong: download cut, wrong checksum, file that cannot be replaced, broken updater.
"""

import functools
import hashlib
import http.server
import json
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
import threading
import time
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from make_manifest import make_manifest  # noqa: E402

print = functools.partial(print, flush=True)
WINDOWS = os.name == "nt"
EXE = ".exe" if WINDOWS else ""
GAME, UPDATER = "iraklia-client" + EXE, "iraklia-update" + EXE
bin_dir = Path(sys.argv[1]).resolve()
NETWORK, CHECKSUM, CANCELLED = 1, 3, 6


def package(folder: Path, version: str, updater: bytes | None = None) -> Path:
    """The files of a version, as the packaging scripts make them."""
    folder.mkdir(parents=True)
    shutil.copy2(bin_dir / ("update_fake_game" + EXE), folder / GAME)
    shutil.copy2(bin_dir / ("iraklia-update-test" + EXE), folder / UPDATER)
    if updater is not None:
        (folder / UPDATER).write_bytes(updater)
    else:  # each version has its own updater (bytes added at the end do not change the program)
        with (folder / UPDATER).open("ab") as f:
            f.write(b"\n" + version.encode())
    (folder / "version.txt").write_text(version)
    (folder / "assets").mkdir()
    (folder / "assets" / "common.txt").write_text("content of " + version)
    (folder / "assets" / f"only {version} é.txt").write_text(version)
    make_manifest(folder, version)
    return folder


class Server(http.server.ThreadingHTTPServer):
    release: dict = {}
    files: dict[str, bytes] = {}
    cut = False


class Handler(http.server.BaseHTTPRequestHandler):
    server: Server

    def do_GET(self) -> None:
        name = self.path.rsplit("/", 1)[-1]
        data = json.dumps(self.server.release).encode() if name == "latest" else self.server.files.get(name)
        if data is None:
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data[: len(data) // 2] if self.server.cut and name != "latest" else data)

    def log_message(self, *args: object) -> None:
        pass


class Case:
    def __init__(self, name: str, server: Server, updater: bytes | None = None) -> None:
        print(f"- {name}")
        self.dir = Path(tempfile.mkdtemp(prefix="iraklia e2e é "))
        self.game = package(self.dir / "game", "1.0.0", updater)
        (self.game / "assets" / "mine.txt").write_text("player")
        self.state = self.dir / "state"
        self.state.mkdir()
        self.env = os.environ | {
            "IRAKLIA_E2E_STATE": str(self.state),
            "IRAKLIA_UPDATE_API": f"http://127.0.0.1:{server.server_address[1]}/latest",
        }
        self.server = server

    def run(self, *args: str) -> None:
        game = subprocess.Popen([self.game / GAME, "--go", *args], env=self.env, cwd=self.game)
        try:
            assert game.wait(40) == 0
        except subprocess.TimeoutExpired:
            log = self.game / "update.log"
            print(f"stuck: {self.said()}\n{log.read_text() if log.exists() else 'no update.log'}")
            print((self.state / "trace.txt").read_text())
            cdb = Path(r"C:\Program Files (x86)\Windows Kits\10\Debuggers\x64\cdb.exe")
            if WINDOWS and cdb.exists():  # where it is stuck
                subprocess.run("tasklist /FO CSV", shell=True)
                subprocess.run([cdb, "-p", str(game.pid), "-c", "~*k;q"], timeout=60)
            game.kill()
            raise

    def said(self) -> list[str]:
        p = self.state / "said.txt"
        return p.read_text(encoding="utf-8").split("\n")[:-1] if p.exists() else []

    def wait_end(self) -> list[str]:
        """Waits for the game started again by the updater to finish."""
        for _ in range(400):
            if self.said()[-1:] == ["end"]:
                time.sleep(0.3)
                return self.said()
            time.sleep(0.1)
        log = self.game / "update.log"
        raise SystemExit(f"the game did not start again: {self.said()}\n{log.read_text() if log.exists() else ''}")

    def check(self, version: str) -> None:
        """The folder holds exactly this version, and the player's file."""
        assert (self.game / "version.txt").read_text() == version
        folder = package(self.dir / f"want {time.time_ns()}", version)
        want = {p.relative_to(folder).as_posix() for p in folder.rglob("*") if p.is_file()}
        have = {p.relative_to(self.game).as_posix() for p in self.game.rglob("*") if p.is_file()}
        assert have - {"update.log"} == want | {"assets/mine.txt"}, have ^ want
        for line in (self.game / "iraklia-files.txt").read_text(encoding="utf-8").splitlines()[1:]:
            digest, path = line.split("  ", 1)
            assert hashlib.sha256((self.game / path).read_bytes()).hexdigest() == digest, path
        assert (self.game / "assets" / "mine.txt").read_text() == "player"

    def close(self) -> None:
        shutil.rmtree(self.dir, ignore_errors=True)


def same(got: list[str], want: list[str]) -> None:
    assert got == want, f"\n  got  {got}\n  want {want}"


def main() -> None:
    server = Server(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    port = server.server_address[1]
    work = Path(tempfile.mkdtemp(prefix="iraklia-e2e-release-"))
    top = "Iraklia-1.1.0-" + ("windows-x64" if WINDOWS else "linux-x64")
    new = package(work / top, "1.1.0")
    archive = work / (top + (".zip" if WINDOWS else ".tar.gz"))
    if WINDOWS:
        with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as z:
            for p in new.rglob("*"):
                z.write(p, p.relative_to(work))
    else:
        with tarfile.open(archive, "w:gz", format=tarfile.GNU_FORMAT) as t:
            t.add(new, top)
    data = archive.read_bytes()

    def publish(version: str = "1.1.0", digest: str = hashlib.sha256(data).hexdigest()) -> None:
        server.files = {archive.name: data}
        server.release = {
            "tag_name": "v" + version,
            "assets": [{
                "name": archive.name,
                "browser_download_url": f"http://127.0.0.1:{port}/v{version}/{archive.name}",
                "digest": "sha256:" + digest,
            }],
        }

    updated = ["start 1.0.0 none", "available 1.1.0", "close", "start 1.1.0 updated", "end"]

    publish()
    c = Case("update, the updater replaces itself", server)
    c.run()
    same(c.wait_end(), updated)
    c.check("1.1.0")
    assert not (c.state / "update-pending.json").exists()
    c.run()  # already up to date
    same(c.said()[5:], ["start 1.1.0 none", "nothing"])
    c.close()

    c = Case("cancelled by the player", server)
    c.run("--cancel")
    same(c.said(), ["start 1.0.0 none", "available 1.1.0", f"failed {CANCELLED}"])
    c.check("1.0.0")
    c.close()

    c = Case("wrong checksum", server)
    publish(digest="0" * 64)
    c.run()
    same(c.said()[-1:], [f"failed {CHECKSUM}"])
    c.check("1.0.0")
    publish()
    c.close()

    c = Case("download cut, then a second try", server)
    server.cut = True
    c.run()
    same(c.said()[-1:], [f"failed {NETWORK}"])
    c.check("1.0.0")
    server.cut = False
    c.run()
    same(c.wait_end()[3:], updated)
    c.check("1.1.0")
    c.close()

    c = Case("file that cannot be replaced: everything comes back, then a second try", server)
    if WINDOWS:
        held = (c.game / "assets" / "common.txt").open()  # open without sharing the right to rename
    else:
        (c.game / "assets").chmod(0o555)
    c.run()
    try:
        same(c.wait_end(), updated[:3] + ["start 1.0.0 failed", "end"])
    finally:
        if WINDOWS:
            held.close()
        else:
            (c.game / "assets").chmod(0o755)
    c.check("1.0.0")
    c.run()
    same(c.wait_end()[5:], ["start 1.0.0 failed", "available 1.1.0", "close", "start 1.1.0 updated", "end"])
    c.check("1.1.0")
    c.close()

    c = Case("published updater that does not start: repaired by the game", server, updater=b"not a program")
    c.run()
    same(c.wait_end(), updated)
    c.check("1.1.0")
    c.close()

    c = Case("published updater that says nothing: repaired by the game", server,
             updater=(bin_dir / ("user_dirs_tests" + EXE)).read_bytes())
    c.run()
    same(c.wait_end(), updated)
    c.check("1.1.0")
    c.close()

    c = Case("updater missing: repaired by the game", server)
    (c.game / UPDATER).unlink()
    c.run()
    same(c.wait_end(), updated)
    c.check("1.1.0")
    c.close()

    server.shutdown()
    server.server_close()
    c = Case("no network: nothing is said", server)
    c.run()
    same(c.said(), ["start 1.0.0 none", "nothing"])
    c.close()
    shutil.rmtree(work, ignore_errors=True)
    print("ok")


if __name__ == "__main__":
    main()

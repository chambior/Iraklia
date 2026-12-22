"""The server updates itself when it starts, for real: two packages, a local server for GitHub.

    python server/native/tests/update_e2e.py <folder of the packages> <old version> <new version>

The packages are made by tools/package_server.py --test-build. Checked: update, options kept, other
files kept, --no-update, wrong checksum, no network.
"""

import hashlib
import http.server
import json
import os
import shutil
import signal
import socket
import subprocess
import sys
import tarfile
import tempfile
import threading
import time
import zipfile
from pathlib import Path

WINDOWS = os.name == "nt"
EXE = "iraklia-server.exe" if WINDOWS else "iraklia-server"
release: dict = {}
files: dict[str, bytes] = {}


class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self) -> None:
        name = self.path.rsplit("/", 1)[-1]
        data = json.dumps(release).encode() if name == "latest" else files.get(name)
        if data is None:
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, *args: object) -> None:
        pass


def package(folder: Path, version: str) -> Path:
    return folder / (
        f"Iraklia-server-{version}-" + ("windows-x64.zip" if WINDOWS else "linux-x64.tar.gz")
    )


def unpack(archive: Path, to: Path) -> Path:
    if WINDOWS:
        with zipfile.ZipFile(archive) as z:
            z.extractall(to)
    else:
        with tarfile.open(archive) as t:
            t.extractall(to, filter="data")
    return next(to.iterdir())


def start(folder: Path, api: str, *options: str) -> tuple[str, int, int]:
    """Starts the server, waits until it answers, stops it: its output, exit code and port."""
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = int(s.getsockname()[1])
    env = {k: v for k, v in os.environ.items() if k != "IRAKLIA_SERVER_UPDATED"} | {
        "IRAKLIA_UPDATE_API": api
    }
    out = folder.parent / "out.txt"
    with out.open("wb") as f:
        p = subprocess.Popen(
            [folder / EXE, "--port", str(port), *options],
            cwd=folder,
            env=env,
            stderr=f,
            creationflags=getattr(subprocess, "CREATE_NEW_PROCESS_GROUP", 0),
        )
        try:
            for _ in range(300):
                assert p.poll() is None, out.read_text("utf-8")
                try:
                    with socket.create_connection(("127.0.0.1", port), 0.2) as s:
                        s.sendall(b"GET / HTTP/1.1\r\n\r\n")
                        assert s.recv(100).startswith(b"HTTP/1.1 426")
                    break
                except OSError:
                    time.sleep(0.1)
            else:
                raise SystemExit("no answer:\n" + out.read_text("utf-8"))
            p.send_signal(signal.CTRL_BREAK_EVENT if WINDOWS else signal.SIGTERM)
            code = p.wait(15)
        finally:
            p.kill()
    return out.read_text("utf-8"), code, port


def main() -> None:
    dist, old, new = Path(sys.argv[1]), sys.argv[2], sys.argv[3]
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    base = f"http://127.0.0.1:{server.server_address[1]}"
    data = package(dist, new).read_bytes()
    name = package(dist, new).name
    files[name] = data

    def publish(digest: str) -> None:
        release.update(
            tag_name="v" + new,
            assets=[
                {
                    "name": name,
                    "browser_download_url": f"{base}/{name}",
                    "digest": "sha256:" + digest,
                }
            ],
        )

    work = Path(tempfile.mkdtemp(prefix="iraklia serveur é "))
    try:
        folder = unpack(package(dist, old), work)
        (folder / "logs/games").mkdir(parents=True)
        (folder / "logs/games/mine.txt").write_text("kept")

        def version() -> str:
            shown = subprocess.run([folder / EXE, "--version"], capture_output=True, check=True)
            return shown.stdout.decode().strip()

        publish("0" * 64)
        text, code, _ = start(folder, base + "/latest")
        assert code == 0 and "wrong checksum" in text and version() == old, text
        print("- wrong checksum: starts as before")

        publish(hashlib.sha256(data).hexdigest())
        text, code, _ = start(folder, base + "/latest", "--no-update")
        assert code == 0 and "mise à jour" not in text and version() == old, text
        print("- --no-update")

        text, code, _ = start(folder, base + "/latest")
        assert (
            code == 0
            and f"mise à jour : {old} -> {new}" in text
            and f"Iraklia {new}" in text
            and version() == new
        ), text
        assert (folder / "logs/games/mine.txt").read_text() == "kept"
        for line in (folder / "iraklia-files.txt").read_text("utf-8").splitlines()[1:]:
            digest, path = line.split("  ", 1)
            assert hashlib.sha256((folder / path).read_bytes()).hexdigest() == digest, path
        print("- updated, then started with the same options")

        text, code, _ = start(folder, base + "/latest")
        assert code == 0 and "mise à jour" not in text, text
        assert not (folder / ".update").exists()
        print("- up to date, nothing left behind")

        text, code, _ = start(folder, "http://127.0.0.1:9/latest")
        assert code == 0 and f"Iraklia {new}" in text, text
        print("- no network: starts")
        print("ok")
    finally:
        server.shutdown()
        shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    main()

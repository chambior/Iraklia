"""Stands for GitHub to try an update by hand, with a test build (cmake -DIRAKLIA_UPDATE_TEST=ON).

    python tools/update_test_server.py <folder of the packages> <version>

Serves Iraklia-<version>-windows-x64.zip, -windows-x64-setup.exe and -linux-x64.tar.gz found in the folder as the
latest release, on 127.0.0.1:39040, the address test builds ask. Released builds never look here.
"""

import hashlib
import http.server
import json
import sys
from pathlib import Path

PORT = 39040


def main() -> None:
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    folder, version = Path(sys.argv[1]), sys.argv[2]
    names = [f"Iraklia-{version}-{end}" for end in ("windows-x64.zip", "windows-x64-setup.exe", "linux-x64.tar.gz")]
    files = {name: (folder / name).read_bytes() for name in names if (folder / name).exists()}
    if not files:
        raise SystemExit(f"no package of version {version} in {folder}")
    release = json.dumps({
        "tag_name": "v" + version,
        "assets": [{
            "name": name,
            "browser_download_url": f"http://127.0.0.1:{PORT}/{name}",
            "digest": "sha256:" + hashlib.sha256(data).hexdigest(),
        } for name, data in files.items()],
    }).encode()

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self) -> None:
            name = self.path.rsplit("/", 1)[-1]
            data = release if name == "latest" else files.get(name)
            if data is None:
                self.send_error(404)
                return
            self.send_response(200)
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

    print(f"Version {version}: {', '.join(files)}\nhttp://127.0.0.1:{PORT} (Ctrl+C to stop)", flush=True)
    http.server.ThreadingHTTPServer(("127.0.0.1", PORT), Handler).serve_forever()


if __name__ == "__main__":
    main()

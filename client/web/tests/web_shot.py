"""Lance le client compilé pour le navigateur dans Chromium sans écran et récupère un fichier qu'il
écrit (capture hors-ligne), pour le comparer au même rendu natif (check.sh).

    python web_shot.py <dossier servi> <sortie locale> <chemin dans le client> -- <arguments du client…>

Exemple : web_shot.py build-web/bin /tmp/b.png /out.png -- --board /server/src/iraklia/maps/5p.json --screenshot /out.png
Nécessite Playwright et Chromium (WebGL2 logiciel : SwiftShader).
"""

from __future__ import annotations

import functools
import http.server
import json
import sys
import threading
import urllib.parse

from playwright.sync_api import sync_playwright


def main() -> int:
    served, local_out, client_out = sys.argv[1:4]
    client_args = sys.argv[sys.argv.index("--") + 1 :]
    class Quiet(http.server.SimpleHTTPRequestHandler):
        def log_message(self, *args: object) -> None:
            pass

    handler = functools.partial(Quiet, directory=served)
    httpd = http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler)
    threading.Thread(target=httpd.serve_forever, daemon=True).start()
    url = f"http://127.0.0.1:{httpd.server_address[1]}/iraklia-client.html?args=" + urllib.parse.quote(json.dumps(client_args))
    with sync_playwright() as p:
        browser = p.chromium.launch(args=["--enable-unsafe-swiftshader", "--use-angle=swiftshader", "--ignore-gpu-blocklist"])
        page = browser.new_page(viewport={"width": 800, "height": 600})
        errors: list[str] = []
        page.on("pageerror", lambda e: errors.append(str(e)))
        page.on("console", lambda m: errors.append(m.text) if m.type == "error" else None)
        page.goto(url)
        js = "p => { try { return Module.FS.analyzePath(p).exists; } catch (e) { return false; } }"
        try:
            page.wait_for_function(js, arg=client_out, timeout=120_000, polling=250)
            page.wait_for_timeout(300)  # fin de l'écriture
            data = page.evaluate("p => Array.from(Module.FS.readFile(p))", client_out)
        except Exception as exc:  # noqa: BLE001 — on rapporte tout pour le diagnostic
            print(f"pas de fichier {client_out} : {exc}\n" + "\n".join(errors[-20:]))
            browser.close()
            return 1
        open(local_out, "wb").write(bytes(data))
        browser.close()
    httpd.shutdown()
    return 0


if __name__ == "__main__":
    sys.exit(main())

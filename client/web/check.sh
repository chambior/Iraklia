#!/usr/bin/env bash
# Vérifie que le client compilé pour le navigateur dessine comme le client natif : mêmes captures
# hors-ligne (sonde de rendu, plateaux de 2 à 5 joueurs, partie en cours, perspective), comparées
# pixel à pixel (tests/compare_render.py). À lancer depuis la racine du dépôt, après avoir construit :
#   cmake -S client -B build-client -G Ninja && cmake --build build-client
#   source ~/emsdk/emsdk_env.sh && emcmake cmake -S client -B build-web -G Ninja && cmake --build build-web
# Il faut Xvfb (affichage virtuel pour le client natif) et Playwright avec Chromium (PYTHON=… si
# Playwright n'est pas dans le python3 par défaut).
set -euo pipefail
NATIVE=${NATIVE:-build-client/bin}
WEB=${WEB:-build-web/bin}
PY=${PYTHON:-python3}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
FONT=/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
fail=0

run_native() { timeout 120 xvfb-run -a -s "-screen 0 1280x1024x24" "$NATIVE/$@" >/dev/null 2>&1; }

check() {  # check <nom> <arguments communs…>  (le dernier argument natif est le fichier de sortie)
    local name=$1; shift
    run_native iraklia-client "$@" --screenshot "$OUT/$name-native.png"
    "$PY" client/web/tests/web_shot.py "$WEB" "$OUT/$name-web.png" /out.png -- "$@" --screenshot /out.png
    printf '%-22s ' "$name"
    python3 client/tests/compare_render.py "$OUT/$name-native.png" "$OUT/$name-web.png" --diff "$OUT/$name-diff.png" || fail=1
}

# Sonde : un échantillon de tout ce qu'utilise le client (formes, textures, texte, mélanges…)
timeout 60 xvfb-run -a -s "-screen 0 1024x768x24" "$NATIVE/render_probe" "$OUT/probe-native.png" "$FONT" >/dev/null 2>&1
"$PY" - "$WEB" "$OUT/probe-web.png" <<'PY'
import functools, http.server, sys, threading
from playwright.sync_api import sync_playwright
served, out = sys.argv[1:3]
class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *a): pass
h = functools.partial(Quiet, directory=served)
s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), h); threading.Thread(target=s.serve_forever, daemon=True).start()
with sync_playwright() as p:
    b = p.chromium.launch(args=["--enable-unsafe-swiftshader", "--use-angle=swiftshader", "--ignore-gpu-blocklist"])
    pg = b.new_page(); pg.goto(f"http://127.0.0.1:{s.server_address[1]}/render_probe.html")
    pg.wait_for_function("window.probeDone === true", timeout=60000)
    open(out, "wb").write(bytes(pg.evaluate("window.probePng")))
    b.close()
s.shutdown()
PY
printf '%-22s ' "sonde"
python3 client/tests/compare_render.py "$OUT/probe-native.png" "$OUT/probe-web.png" || fail=1

for n in 2 3 4 5; do check "plateau-${n}p" --board "server/src/iraklia/maps/${n}p.json"; done
check "partie-5p" --board server/src/iraklia/maps/5p.json --state client/tests/data/state_p1.json
# « un peu de tout » (tools/demo_state.py) : bâtiments, figurines, Kraken (illustration recomposée
# dans une RenderTexture par board_view.cpp)
check "demo-5p" --board server/src/iraklia/maps/5p.json --state client/tests/data/state_demo5.json
check "perspective-5p" --board server/src/iraklia/maps/5p.json --perspective 0.6

# Son (pas une capture) : SoundBuffer et Sound du portage Web Audio, aucun son avant un geste
if [[ -f $WEB/audio_probe.html ]]; then
    printf '%-22s ' "son"
    "$PY" client/web/tests/web_audio.py "$WEB" | tail -1 | grep -q OK && echo OK || { echo ÉCHEC; fail=1; }
fi

if [[ -n ${KEEP:-} ]]; then cp "$OUT"/*.png "$KEEP"/; echo "images dans $KEEP"; fi
exit $fail

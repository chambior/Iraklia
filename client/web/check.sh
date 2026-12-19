#!/usr/bin/env bash
# Checks that the client built for the browser draws like the native client: same offline
# screenshots (render probe, 2- to 5-player boards, game in progress, perspective), compared
# pixel by pixel (tests/compare_render.py). Run from the repository root, after building:
#   cmake -S client -B build-client -G Ninja && cmake --build build-client
#   source ~/emsdk/emsdk_env.sh && emcmake cmake -S client -B build-web -G Ninja && cmake --build build-web
# Requires Xvfb (virtual display for the native client) and Playwright with Chromium (PYTHON=... if
# Playwright is not in the default python3).
set -euo pipefail
NATIVE=${NATIVE:-build-client/bin}
WEB=${WEB:-build-web/bin}
PY=${PYTHON:-python3}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
FONT=/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
fail=0

run_native() { timeout 120 xvfb-run -a -s "-screen 0 1280x1024x24" "$NATIVE/$@" >/dev/null 2>&1; }

check() {  # check <name> <common arguments...>  (the last native argument is the output file)
    local name=$1; shift
    run_native iraklia-client "$@" --screenshot "$OUT/$name-native.png"
    "$PY" client/web/tests/web_shot.py "$WEB" "$OUT/$name-web.png" /out.png -- "$@" --screenshot /out.png
    printf '%-22s ' "$name"
    python3 client/tests/compare_render.py "$OUT/$name-native.png" "$OUT/$name-web.png" --diff "$OUT/$name-diff.png" || fail=1
}

# Probe: a sample of everything the client uses (shapes, textures, text, blending...)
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
# "a bit of everything" (tools/demo_state.py): buildings, figures, Kraken (artwork recomposed
# in a RenderTexture by board_view.cpp)
check "demo-5p" --board server/src/iraklia/maps/5p.json --state client/tests/data/state_demo5.json
check "perspective-5p" --board server/src/iraklia/maps/5p.json --perspective 0.6

# Sound (not a screenshot): SoundBuffer and Sound of the Web Audio port, no sound before a gesture
if [[ -f $WEB/audio_probe.html ]]; then
    printf '%-22s ' "son"
    "$PY" client/web/tests/web_audio.py "$WEB" | tail -1 | grep -q OK && echo OK || { echo ÉCHEC; fail=1; }
fi

if [[ -n ${KEEP:-} ]]; then cp "$OUT"/*.png "$KEEP"/; echo "images dans $KEEP"; fi
exit $fail

"""Checks the browser client's sound (client/web/sfml/Audio.cpp) in Chromium.

Usage: web_audio.py <folder containing audio_probe.html>
Serves the folder, opens the probe, clicks when it waits for a gesture, then checks window.audioProbe.
Exits 0 if everything matches.
"""

import functools
import http.server
import json
import sys
import threading

from playwright.sync_api import sync_playwright

EXPECTED = {
    "load_wav": True,
    "load_ogg": False,  # fake OGG: cleanly rejected
    "load_real_ogg": True,  # a real client sound in OGG Vorbis
    "ogg_playing": "playing",
    "load_missing": False,
    "load_8bit": True,
    "before_gesture": "stopped",  # no sound before a user gesture
    "after_gesture": "playing",
    "fast_ended": "stopped",  # pitch 2: 0.5 s played in 0.25 s
    "paused": "paused",
    "resumed": "playing",
    "stopped": "stopped",
    "voices_left": 0,
}
APPROX = {  # value, tolerance
    "duration": (0.5, 0.001),
    "ogg_rate": (44100, 0),
    "ogg_duration": (2.45, 0.01),  # batiment.ogg
    "rate": (22050, 0),
    "duration_8bit": (0.25, 0.001),
    "vector_copy_duration": (0.5, 0.001),
    "gain": (0.5, 0.001),
    "rate_js": (2.0, 0.001),
    "paused_at": (0.2, 0.08),
    "resumed_at": (0.25, 0.08),
    "live_gain": (0.2, 0.001),
}


def main() -> int:
    folder = sys.argv[1]

    class Quiet(http.server.SimpleHTTPRequestHandler):
        def log_message(self, *args: object) -> None:
            pass

    handler = functools.partial(Quiet, directory=folder)
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    try:
        with sync_playwright() as p:
            browser = p.chromium.launch()
            page = browser.new_page()
            page.goto(f"http://127.0.0.1:{server.server_port}/audio_probe.html")
            page.wait_for_function("window.audioProbeWaiting === true", timeout=60000)
            page.keyboard.press(
                "Shift"
            )  # the gesture that unlocks the AudioContext (no click: the page has links)
            page.evaluate("window.irakliaGesture = true")
            page.wait_for_function("window.audioProbe !== undefined", timeout=60000)
            got = page.evaluate("window.audioProbe")
            browser.close()
    finally:
        server.shutdown()
    bad = {k: (got.get(k), v) for k, v in EXPECTED.items() if got.get(k) != v}
    for k, (v, tol) in APPROX.items():
        if k not in got or abs(float(got[k]) - v) > tol:
            bad[k] = (got.get(k), v)
    print(json.dumps(got, ensure_ascii=False))
    for k, (seen, want) in bad.items():
        print(f"ÉCHEC {k} : {seen!r}, attendu {want!r}")
    print("son : OK" if not bad else "son : ÉCHEC")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())

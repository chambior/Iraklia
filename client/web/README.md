# The client in the browser

The web client **is** the C++ client: the same `main.cpp`, the same `board_view.cpp`, the same
`track_view.cpp`, compiled to WebAssembly by Emscripten. No rule and no screen is written
twice; any change to the client shows up as is in the browser.

```
browser ─▶ C++ client ─▶ SFML (original headers) ─┬─ native: SFML 3.0.2 (OpenGL)
                                                     └─ browser: client/web/sfml (WebGL2)
```

## What changes in the browser (and only that)

| Native | Browser | Where |
|---|---|---|
| SFML: rendering, textures, `RenderTexture`, window and events | rewritten on WebGL2 and the DOM, same headers, same behaviour | `sfml/` |
| SFML: shapes, sprites, text (FreeType), images (stb), views, transforms | **the SFML 3.0.2 sources themselves** | `CMakeLists.txt` |
| imgui-sfml | same functions (`ImGui::SFML::*`, `ImGui::Image`) on ImGui's official WebGL2 backend | `imgui/` |
| IXWebSocket | the browser's WebSocket (only change to the shared code: the socket type in `src/net.hpp`) | `net_web.cpp` |
| files (fonts, art, maps) | preloaded into the virtual file system, **at the same paths** | `CMakeLists.txt` |
| `while (window.isOpen())` loop | kept as is: `display()` yields to the browser (ASYNCIFY) | `sfml/Window.cpp` |
| window size | the canvas size in **physical pixels** (screen density, browser zoom): sharp rendering | `sfml/Window.cpp` |
| F11 | left to the browser (page full screen): the client does not receive it and follows the new size | `sfml/Window.cpp` |
| files kept between runs (`iraklia-session.json`: session and seat token; `imgui.ini`) | in IndexedDB, read back before startup: `Reprendre ma place` (Take my seat back) works after a reload | `persist.pre.js` |
| Windows system fonts (`segoeui.ttf`, `arial.ttf`), not redistributable | Selawik and Liberation Sans (OFL), with the same metrics, preloaded at those paths | `fonts/` |
| SFML Audio: `sf::SoundBuffer`, `sf::Sound` (miniaudio) | rewritten on Web Audio, same headers: volume, pitch (speed), loop, pause, duration. **WAV** (PCM 8/16/24/32-bit, float) and **OGG Vorbis** (libvorbisfile, Emscripten port), fully decoded on load; FLAC does not load (`loadFromFile` returns false). No sound before the first click or key press (browser rule): an earlier `play()` does nothing. No `sf::Music`, spatialisation or effects | `sfml/Audio.cpp` |
| ImGui clipboard | the browser's, hence the system's (copy: `navigator.clipboard`; paste: `paste` event from Ctrl+V) | `imgui/` |

`SFML/Config.hpp` and `SFML/Window/WindowHandle.hpp` do not know Emscripten: the build
generates a copy that adds that case, without modifying SFML. SFML code taken over or adapted stays
under its licence (zlib/png, © Laurent Gomila and contributors).

## Building

```bash
source ~/emsdk/emsdk_env.sh
emcmake cmake -S client -B build-web -G Ninja -DCMAKE_BUILD_TYPE=Release   # IRAKLIA_ART=…: art
cmake --build build-web        # build-web/bin/iraklia-client.{html,js,wasm,data}
```

The preloaded art is `client/assets/art` (in the repository since 1.1.0), or another folder with
`-DIRAKLIA_ART=/path`. Without it, the client draws shapes, as in the native build.

Serve `build-web/bin/` as static files. The page (`shell.html`) passes `--url` to the client: by default
`wss://<host>/<path>/ws` (reverse proxy), or `?url=ws://host:39039`; `?salon=…&nom=…` (lobby, name) joins
automatically.

## Guarantee: same rendering as native

`check.sh` (repository root, after both builds, native and browser) produces the same
offline screenshots with the native client (under Xvfb) and the browser client (Chromium, software
WebGL2), and compares them pixel by pixel (`client/tests/compare_render.py`): the render probe
(`client/tests/render_probe.cpp`, a sample of everything the client uses), the boards for 2
to 5 players, a game in progress, the perspective view. Measured on 2026-12-12: mean difference
0.02 to 0.37/255, 0.01% to 0.45% of pixels different (shape edges and text, which the two
software renderers do not rasterise exactly the same way). Thresholds: 1/255 and 1%. (The figures differ slightly: the reference native build, on Linux, does not have
Segoe UI and falls back to DejaVu; the browser uses Selawik, with Segoe UI's metrics.)

Sound is not a screenshot: `check.sh` also runs `tests/audio_probe.cpp` in Chromium
(`tests/web_audio.py`) and checks loading (WAV, a real OGG Vorbis sound from the client, a fake OGG rejected, a missing file), blocking before
a user gesture, the volume and pitch sent to Web Audio (also during playback), the end of a sound,
pause and resume.

If the client starts using an SFML class or function that `sfml/` does not implement,
the browser build fails at link time (missing symbol). **Exceptions**, which
compile but do nothing in the browser (the client does not use them today):
`Texture::update(Window)` (so `--ui-shot` captures nothing), stencil, sRGB,
`pushGLStates`/`popGLStates`, `RenderTexture` anti-aliasing, `sf::VertexBuffer`.

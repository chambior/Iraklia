# Building Iraklia

To play, you don't need to build anything: the Windows and Linux clients are in the
[releases](https://github.com/chambior/Iraklia/releases). What follows is for changing the game or running a
server.

All commands run from the root of the repository. The C++ dependencies (SFML, Dear ImGui, IXWebSocket,
nlohmann/json, Catch2) are downloaded by CMake on the first configure, at pinned versions: you only need
Internet access and Git. Expect a few minutes the first time.

## Prerequisites

| For… | Windows | Linux (Debian, Ubuntu) |
|---|---|---|
| everything | [Git](https://git-scm.com), [CMake](https://cmake.org/download/) ≥ 3.24 | `sudo apt install git cmake ninja-build` |
| client, core | [Visual Studio 2022](https://visualstudio.microsoft.com/downloads/) or its *Build Tools*, "Desktop development with C++" workload | GCC ≥ 13 or Clang ≥ 17 (`sudo apt install build-essential`) |
| client (Linux only) | — | `sudo apt install libx11-dev libxrandr-dev libxcursor-dev libxi-dev libudev-dev libgl1-mesa-dev libfreetype-dev libogg-dev libvorbis-dev libflac-dev` |
| server | [Python](https://www.python.org/downloads/) 3.12 | `sudo apt install python3 python3-venv python3-dev` |
| browser client | — | [emsdk](https://emscripten.org/docs/getting_started/downloads.html) |

## Client (Windows)

    cmake -S client -B build
    cmake --build build --config Release
    ctest --test-dir build -C Release
    build\bin\Release\iraklia-client.exe

The client looks for its files (`client/assets`: art, fonts, sounds) from the current directory: run it from
the root of the repository, or from a folder that contains `assets/` (as in the zip). The executable needs no
DLL: the Visual C++ runtime is linked statically.

To show a version number on the home screen (otherwise: "Version de développement", i.e. development version):
`cmake -S client -B build "-DIRAKLIA_VERSION=1.2.3"` (with the quotes: PowerShell cuts the version at its first dot
without them). Only a build with a version looks for updates ([`docs/updates.md`](docs/updates.md)).

### Making the zip and the installer

    powershell -ExecutionPolicy Bypass -File tools\package.ps1 -Version 1.2.3 -Installer

Result: `dist\Iraklia-1.2.3-windows-x64.zip` (game, `iraklia-update.exe`, `assets/`, `README.txt`, `CHANGELOG.md`,
`iraklia-files.txt`) and `dist\Iraklia-1.2.3-windows-x64-setup.exe`. Python makes the file list; the installer needs
[Inno Setup](https://jrsoftware.org/isdl.php) 6.3 (leave out `-Installer` without it). The release CI uses the same script.

## Client (Linux)

    cmake -S client -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build
    ctest --test-dir build
    build/bin/iraklia-client

Linux archive, as published in the releases:

    tools/package-linux.sh 1.2.3 build

Result: `dist/Iraklia-1.2.3-linux-x64.tar.gz` (game, launcher `iraklia`, `iraklia-update`, `assets/`,
`README.txt`, `CHANGELOG.md`, `iraklia-files.txt`). The release CI uses the same script, on a client configured with
`-DSFML_USE_SYSTEM_DEPS=OFF "-DCMAKE_EXE_LINKER_FLAGS=-static-libstdc++ -static-libgcc"`: SFML's audio and font
libraries are then built in, and the executable only needs X11, OpenGL, udev and glibc 2.38 or newer.

## Browser client

The same code, compiled to WebAssembly by Emscripten (details: [`client/web/README.md`](client/web/README.md)):

    source ~/emsdk/emsdk_env.sh
    emcmake cmake -S client -B build-web -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build-web

`build-web/bin/iraklia-client.{html,js,wasm,data}`: serve them as static files. The client connects to
`wss://<host>/<path>/ws` (reverse proxy), or to the address given in the page: `?url=ws://host:39039`.

## Rules core and bots

    cmake -S core -B build-core
    cmake --build build-core --config Release
    ctest --test-dir build-core -C Release

Warnings are errors (`-DIRAKLIA_WERROR=OFF` to turn that off locally). The bots' arena:
[`docs/bots.md`](docs/bots.md).

## Server

The server plays its games with the C++ core: first build its Python module, with the Python of the server's
virtual environment.

Windows:

    py -3.12 -m venv server\.venv
    server\.venv\Scripts\activate
    pip install -e "./server[dev]" nanobind
    cmake -S core -B build-core -DIRAKLIA_BUILD_PYTHON=ON -DPython_EXECUTABLE=%CD%\server\.venv\Scripts\python.exe
    cmake --build build-core --config Release --target iraklia_core
    cd server
    pytest
    python -m iraklia.server

Linux:

    python3 -m venv server/.venv
    . server/.venv/bin/activate
    pip install -e "./server[dev]" nanobind
    cmake -S core -B build-core -G Ninja -DCMAKE_BUILD_TYPE=Release -DIRAKLIA_BUILD_PYTHON=ON -DPython_EXECUTABLE=$(which python)
    cmake --build build-core --target iraklia_core
    cd server
    pytest
    python -m iraklia.server

The server listens on port 39039. A full local game (server, 4 bots and the client): `py tools/dev_game.py`
(see the [README](README.md)).

## Server in C++

    cmake -S server/native -B build-server
    cmake --build build-server --config Release
    ctest --test-dir build-server -C Release

The one published in the releases; options, comparison with the Python server and package: [`docs/server.md`](docs/server.md).

## Publishing a version

1. The PR that merges `dev` into `main` adds a `## 1.2.3 — DD/MM/YYYY` section at the top of `CHANGELOG.md`.
2. Once it is merged, tag `main`:

       git switch main && git pull
       git tag v1.2.3
       git push origin v1.2.3

3. The CI ([`.github/workflows/release.yml`](.github/workflows/release.yml)) builds the Windows and Linux
   clients and servers with that version, runs their tests and publishes the release: Windows installer and zip, Linux
   archive, and a server for each system. Players of the previous version are then offered the update ([`docs/updates.md`](docs/updates.md)). Its
   notes are the CHANGELOG section: without it, nothing is published. It takes about ten minutes.

A tag with a hyphen (`v1.2.3-rc1`) gives a pre-release. To publish a tag that already exists (created before
the workflow, or whose release failed): *Actions* tab → *Release* → *Run workflow*, with the tag.

## Continuous integration

[`.github/workflows/ci.yml`](.github/workflows/ci.yml) runs on pushes to `dev` and `main` and on PRs to
`main` (not for a change limited to `docs/` or Markdown files). Only the jobs affected by the change run: core
(MSVC, GCC, Clang), server on Linux, Windows and Linux clients, browser client. Compilations go through a cache, and a
new push cancels the run in progress on the same branch. It is a safety net: tests run locally first.

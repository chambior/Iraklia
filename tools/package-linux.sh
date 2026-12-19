#!/usr/bin/env bash
# Makes the Linux client archive: dist/Iraklia-<version>-linux-x64.tar.gz
#
#     tools/package-linux.sh [version] [build-dir]
#
# Build the client first (BUILDING.md, "Client (Linux)"). The release CI (.github/workflows/release.yml) uses
# this script with the tag's version, on a client built with the bundled audio and font libraries
# (-DSFML_USE_SYSTEM_DEPS=OFF) and the static C++ runtime, so that the executable only needs the usual
# desktop libraries (X11, OpenGL, udev).
#
# Archive contents, like the Windows zip: the executable, the launcher `iraklia` (starts the client from its
# own folder, where it finds its assets and keeps its settings), the game files tracked by git (client/assets),
# README.txt (client/README-release-linux.txt with the version filled in) and CHANGELOG.md.
set -euo pipefail
cd "$(dirname "$0")/.."

version=${1:-$(git describe --tags --always --dirty 2>/dev/null || echo dev)}
version=${version#v}
build=${2:-build}
exe=$build/bin/iraklia-client
[[ -x $exe ]] || { echo "No executable $exe: build the client first (BUILDING.md)." >&2; exit 1; }

name="Iraklia-$version-linux-x64"
stage=dist/$name
rm -rf "$stage"
mkdir -p "$stage"
install -m 755 "$exe" "$stage/iraklia-client"
strip "$stage/iraklia-client" 2>/dev/null || true

cat > "$stage/iraklia" <<'SH'
#!/bin/sh
# Starts Iraklia from its own folder (the client looks for assets/ there and keeps its settings there).
cd "$(dirname "$(readlink -f "$0")")" && exec ./iraklia-client "$@"
SH
chmod 755 "$stage/iraklia"

# Game files: only those tracked by git (no contact sheet, no work files)
git ls-files -z -- client/assets | while IFS= read -r -d '' f; do
    dest="$stage/assets/${f#client/assets/}"
    mkdir -p "$(dirname "$dest")"
    cp "$f" "$dest"
done
[[ -d $stage/assets ]] || { echo "git ls-files client/assets returned nothing" >&2; exit 1; }

sed "s/{{VERSION}}/$version/g" client/README-release-linux.txt > "$stage/README.txt"
cp CHANGELOG.md "$stage/"

tar -C dist -czf "dist/$name.tar.gz" "$name"
echo "dist/$name.tar.gz ($(du -h "dist/$name.tar.gz" | cut -f1))"

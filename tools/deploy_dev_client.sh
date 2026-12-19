#!/usr/bin/env bash
# Development client in a fixed place (Windows): an Iraklia.exe you can pin to the taskbar, updated after
# every build. The game files (client/assets) are a link to the repo, so they are always up to date.
#
#   tools/deploy_dev_client.sh [folder]      # default: $IRAKLIA_DEV_DIR, else ~/Documents/Dev/Iraklia-dev
#
# If the client is running, its executable is renamed (Windows allows it) then replaced: the pin starts the new
# one on next launch. Old executables are deleted as soon as they are no longer running.
set -euo pipefail
repo="$(cd "$(dirname "$0")/.." && pwd)"
dest="${1:-${IRAKLIA_DEV_DIR:-$HOME/Documents/Dev/Iraklia-dev}}"
exe="$repo/build/bin/Release/iraklia-client.exe"
[ -f "$exe" ] || { echo "pas d'exécutable : $exe (compiler le client d'abord)"; exit 1; }
mkdir -p "$dest/logs"

rm -f "$dest"/Iraklia.ancien-*.exe 2>/dev/null || true  # those no longer running
if [ -f "$dest/Iraklia.exe" ]; then mv "$dest/Iraklia.exe" "$dest/Iraklia.ancien-$(date +%H%M%S).exe"; fi
cp "$exe" "$dest/Iraklia.exe"

for dll in msvcp140.dll vcruntime140.dll vcruntime140_1.dll; do  # Visual C++ runtime library
    [ -f "$dest/$dll" ] || cp "/c/Windows/System32/$dll" "$dest/"
done

if [ ! -e "$dest/assets" ]; then  # link (junction) to the repo's game files
    powershell -NoProfile -Command "New-Item -ItemType Junction -Path '$(cygpath -w "$dest/assets")' -Target '$(cygpath -w "$repo/client/assets")'" >/dev/null
fi

echo "client à jour : $(cygpath -w "$dest/Iraklia.exe") ($(git -C "$repo" rev-parse --short HEAD))"

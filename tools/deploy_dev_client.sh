#!/usr/bin/env bash
# Client de développement à un endroit fixe (Windows) : Iraklia.exe épinglable dans la barre des tâches, mis à
# jour après chaque compilation. Les fichiers du jeu (client/assets) sont un lien vers le dépôt : toujours à jour.
#
#   tools/deploy_dev_client.sh [dossier]      # défaut : $IRAKLIA_DEV_DIR, sinon ~/Documents/Dev/Iraklia-dev
#
# Si le client tourne, son exécutable est renommé (Windows le permet) puis remplacé : l'épingle lance le nouveau
# au prochain démarrage. Les anciens exécutables sont effacés dès qu'ils ne tournent plus.
set -euo pipefail
repo="$(cd "$(dirname "$0")/.." && pwd)"
dest="${1:-${IRAKLIA_DEV_DIR:-$HOME/Documents/Dev/Iraklia-dev}}"
exe="$repo/build/bin/Release/iraklia-client.exe"
[ -f "$exe" ] || { echo "pas d'exécutable : $exe (compiler le client d'abord)"; exit 1; }
mkdir -p "$dest/logs"

rm -f "$dest"/Iraklia.ancien-*.exe 2>/dev/null || true  # ceux qui ne tournent plus
if [ -f "$dest/Iraklia.exe" ]; then mv "$dest/Iraklia.exe" "$dest/Iraklia.ancien-$(date +%H%M%S).exe"; fi
cp "$exe" "$dest/Iraklia.exe"

for dll in msvcp140.dll vcruntime140.dll vcruntime140_1.dll; do  # bibliothèque d'exécution de Visual C++
    [ -f "$dest/$dll" ] || cp "/c/Windows/System32/$dll" "$dest/"
done

if [ ! -e "$dest/assets" ]; then  # lien (jonction) vers les fichiers du jeu du dépôt
    powershell -NoProfile -Command "New-Item -ItemType Junction -Path '$(cygpath -w "$dest/assets")' -Target '$(cygpath -w "$repo/client/assets")'" >/dev/null
fi

echo "client à jour : $(cygpath -w "$dest/Iraklia.exe") ($(git -C "$repo" rev-parse --short HEAD))"

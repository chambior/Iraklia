# Le client dans le navigateur

Le client web **est** le client C++ : le même `main.cpp`, le même `board_view.cpp`, le même
`track_view.cpp`, compilés en WebAssembly par Emscripten. Aucune règle ni aucun écran n'est écrit
deux fois ; une évolution du client se retrouve telle quelle dans le navigateur.

```
navigateur ─▶ client C++ ─▶ SFML (en-têtes d'origine) ─┬─ natif : SFML 3.0.2 (OpenGL)
                                                          └─ navigateur : client/web/sfml (WebGL2)
```

## Ce qui change dans le navigateur (et seulement ça)

| Natif | Navigateur | Où |
|---|---|---|
| SFML : rendu, textures, `RenderTexture`, fenêtre et événements | réécrits sur WebGL2 et le DOM, mêmes en-têtes, même comportement | `sfml/` |
| SFML : formes, sprites, texte (FreeType), images (stb), vues, transformations | **sources de SFML 3.0.2 elles-mêmes** | `CMakeLists.txt` |
| imgui-sfml | mêmes fonctions (`ImGui::SFML::*`, `ImGui::Image`) sur le backend officiel d'ImGui pour WebGL2 | `imgui/` |
| IXWebSocket | WebSocket du navigateur (seul changement du code commun : le type du socket dans `src/net.hpp`) | `net_web.cpp` |
| fichiers (polices, illustrations, cartes) | préchargés dans le système de fichiers virtuel, **aux mêmes chemins** | `CMakeLists.txt` |
| boucle `while (window.isOpen())` | gardée telle quelle : `display()` rend la main au navigateur (ASYNCIFY) | `sfml/Window.cpp` |
| taille de la fenêtre | celle du canvas en **pixels réels** (densité de l'écran, zoom du navigateur) : rendu net | `sfml/Window.cpp` |
| F11 | laissée au navigateur (plein écran de la page) : le client ne la reçoit pas et suit la nouvelle taille | `sfml/Window.cpp` |
| fichiers gardés d'une fois sur l'autre (`iraklia-session.json` : session et jeton de place ; `imgui.ini`) | dans IndexedDB, relus avant le démarrage : « Reprendre ma place » marche après un rechargement | `persist.pre.js` |
| polices système de Windows (`segoeui.ttf`, `arial.ttf`), non redistribuables | Selawik et Liberation Sans (OFL), aux mêmes dimensions, préchargées à ces chemins | `fonts/` |
| SFML Audio : `sf::SoundBuffer`, `sf::Sound` (miniaudio) | réécrits sur Web Audio, mêmes en-têtes : volume, hauteur (vitesse), boucle, pause, durée. **WAV** (PCM 8/16/24/32 bits, flottant) et **OGG Vorbis** (libvorbisfile, port Emscripten), décodés en entier au chargement ; FLAC ne se charge pas (`loadFromFile` renvoie faux). Pas de son avant le premier clic ou la première touche (règle des navigateurs) : un `play()` plus tôt ne fait rien. Ni `sf::Music`, ni spatialisation, ni effets | `sfml/Audio.cpp` |
| presse-papiers d'ImGui | celui du navigateur, donc du système (copier : `navigator.clipboard` ; coller : événement `paste` de Ctrl+V) | `imgui/` |

`SFML/Config.hpp` et `SFML/Window/WindowHandle.hpp` ne connaissent pas Emscripten : la construction
en génère une copie qui ajoute ce cas, sans modifier SFML. Le code de SFML repris ou adapté reste
sous sa licence (zlib/png, © Laurent Gomila et contributeurs).

## Construire

```bash
source ~/emsdk/emsdk_env.sh
emcmake cmake -S client -B build-web -G Ninja -DCMAKE_BUILD_TYPE=Release   # IRAKLIA_ART=… : illustrations
cmake --build build-web        # build-web/bin/iraklia-client.{html,js,wasm,data}
```

Les illustrations ne sont pas dans ce dépôt : la construction prend `client/assets/art` (un lien
vers le dépôt des illustrations suffit) ou `-DIRAKLIA_ART=/chemin`. Sans elles, le client dessine
des formes, comme en natif.

Servir `build-web/bin/` en statique. La page (`shell.html`) passe au client `--url` : par défaut
`wss://<hôte>/<chemin>/ws` (reverse proxy), ou `?url=ws://hôte:39039` ; `?salon=…&nom=…` rejoint
tout seul.

## Garantie : même rendu qu'en natif

`check.sh` (racine du dépôt, après les deux constructions, native et navigateur) produit les mêmes
captures hors-ligne avec le client natif (sous Xvfb) et le client navigateur (Chromium, WebGL2
logiciel), et les compare pixel à pixel (`client/tests/compare_render.py`) : la sonde de rendu
(`client/tests/render_probe.cpp`, un échantillon de tout ce qu'utilise le client), les plateaux de 2
à 5 joueurs, une partie en cours, la vue en perspective. Mesuré le 2026-12-12 : écart moyen
0,02 à 0,37/255, 0,01 % à 0,45 % de pixels différents (bords des formes et texte, que les deux
moteurs logiciels ne tramant pas exactement pareil). Seuils : 1/255 et 1 %. (Les chiffres diffèrent un peu : le natif de référence, sous Linux, n'a pas
Segoe UI et prend DejaVu ; le navigateur prend Selawik, aux dimensions de Segoe UI.)

Le son n'est pas une capture : `check.sh` lance aussi `tests/audio_probe.cpp` dans Chromium
(`tests/web_audio.py`) et vérifie le chargement (WAV, vrai son OGG Vorbis du client, faux OGG refusé, fichier absent), le blocage avant
un geste, le volume et la hauteur envoyés à Web Audio (aussi pendant la lecture), la fin d'un son,
la pause et la reprise.

Si le client se met à utiliser une classe ou une fonction de SFML que `sfml/` n'implémente pas,
l'édition de liens de la construction navigateur échoue (symbole manquant). **Exceptions**, qui
compilent mais ne font rien dans le navigateur (le client ne s'en sert pas aujourd'hui) :
`Texture::update(Window)` (donc `--ui-shot` ne capture rien), le stencil, sRGB,
`pushGLStates`/`popGLStates`, l'anticrénelage des `RenderTexture`, `sf::VertexBuffer`.

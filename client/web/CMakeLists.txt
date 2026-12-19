# Construction du client pour le navigateur (Emscripten, WebAssembly + WebGL2).
# Le code du client est le même que sur ordinateur : seul un sous-ensemble de SFML est remplacé
# (client/web/sfml : rendu, textures, fenêtre, événements) ; le reste de SFML (formes, sprites,
# texte, images, transformations, vues) est compilé depuis ses propres sources. Voir README.md.
#
#   source ~/emsdk/emsdk_env.sh
#   emcmake cmake -S client -B build/web -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/web

include(FetchContent)
# Sources seulement (pas de construction par leurs CMakeLists) : SOURCE_SUBDIR inexistant.
FetchContent_Declare(sfml_src
    GIT_REPOSITORY https://github.com/SFML/SFML.git GIT_TAG 3.0.2 GIT_SHALLOW ON
    SOURCE_SUBDIR do-not-build)
FetchContent_Declare(imgui_src
    GIT_REPOSITORY https://github.com/ocornut/imgui.git GIT_TAG v1.91.9 GIT_SHALLOW ON
    SOURCE_SUBDIR do-not-build)
FetchContent_Declare(json
    GIT_REPOSITORY https://github.com/nlohmann/json.git GIT_TAG v3.11.3 GIT_SHALLOW ON)
FetchContent_MakeAvailable(sfml_src imgui_src json)

set(SFML ${sfml_src_SOURCE_DIR})

# SFML/Config.hpp ne connaît pas Emscripten (« Unix », mais ni Linux ni BSD) : copie qui l'ajoute.
set(SFML_WEB_INCLUDE ${CMAKE_BINARY_DIR}/sfml-web-include)
file(READ ${SFML}/include/SFML/Config.hpp _config)
string(FIND "${_config}" "#elif defined(__unix__)" _at)
if(_at EQUAL -1)
    message(FATAL_ERROR "SFML/Config.hpp a changé : motif « #elif defined(__unix__) » introuvable (client/web/CMakeLists.txt)")
endif()
string(REPLACE "#elif defined(__unix__)" "#elif defined(__EMSCRIPTEN__)\n\n// Navigateur (Emscripten) : backend WebGL2 du client Iraklia\n#define SFML_SYSTEM_EMSCRIPTEN\n\n#elif defined(__unix__)" _config "${_config}")
file(WRITE ${SFML_WEB_INCLUDE}/SFML/Config.hpp "${_config}")
# Idem pour le type de poignée de fenêtre (inutilisé dans le navigateur).
file(READ ${SFML}/include/SFML/Window/WindowHandle.hpp _handle)
string(FIND "${_handle}" "#elif defined(SFML_DOXYGEN)" _at)
if(_at EQUAL -1)
    message(FATAL_ERROR "SFML/Window/WindowHandle.hpp a changé : motif introuvable (client/web/CMakeLists.txt)")
endif()
string(REPLACE "#elif defined(SFML_DOXYGEN)" "#elif defined(SFML_SYSTEM_EMSCRIPTEN)

using WindowHandle = void*;

#elif defined(SFML_DOXYGEN)" _handle "${_handle}")
file(WRITE ${SFML_WEB_INCLUDE}/SFML/Window/WindowHandle.hpp "${_handle}")

set(EM_PORTS "SHELL:-sUSE_FREETYPE=1" "SHELL:-sUSE_OGG=1" "SHELL:-sUSE_VORBIS=1")  # FreeType : texte ; Ogg/Vorbis : sons

add_library(sfml_web STATIC
    # SFML d'origine (sans OpenGL)
    ${SFML}/src/SFML/System/Clock.cpp
    ${SFML}/src/SFML/System/Err.cpp
    ${SFML}/src/SFML/System/FileInputStream.cpp
    ${SFML}/src/SFML/System/MemoryInputStream.cpp
    ${SFML}/src/SFML/System/Sleep.cpp
    ${SFML}/src/SFML/System/Unix/SleepImpl.cpp
    ${SFML}/src/SFML/System/String.cpp
    ${SFML}/src/SFML/System/Utils.cpp
    ${SFML}/src/SFML/System/Vector2.cpp
    ${SFML}/src/SFML/System/Vector3.cpp
    ${SFML}/src/SFML/Graphics/BlendMode.cpp
    ${SFML}/src/SFML/Graphics/CircleShape.cpp
    ${SFML}/src/SFML/Graphics/ConvexShape.cpp
    ${SFML}/src/SFML/Graphics/Font.cpp
    ${SFML}/src/SFML/Graphics/Image.cpp
    ${SFML}/src/SFML/Graphics/RectangleShape.cpp
    ${SFML}/src/SFML/Graphics/RenderStates.cpp
    ${SFML}/src/SFML/Graphics/Shape.cpp
    ${SFML}/src/SFML/Graphics/Sprite.cpp
    ${SFML}/src/SFML/Graphics/StencilMode.cpp
    ${SFML}/src/SFML/Graphics/Text.cpp
    ${SFML}/src/SFML/Graphics/Transform.cpp
    ${SFML}/src/SFML/Graphics/Transformable.cpp
    ${SFML}/src/SFML/Graphics/VertexArray.cpp
    ${SFML}/src/SFML/Graphics/View.cpp
    # Backend WebGL2 (remplace ce qui appelle OpenGL ou la fenêtre)
    sfml/RenderTarget.cpp
    sfml/RenderTexture.cpp
    sfml/Texture.cpp
    sfml/Window.cpp
    # Son : SoundBuffer et Sound au-dessus de Web Audio
    sfml/Audio.cpp)
target_include_directories(sfml_web PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include ${SFML_WEB_INCLUDE} ${SFML}/include)
target_include_directories(sfml_web PRIVATE ${SFML}/src)
target_include_directories(sfml_web SYSTEM PRIVATE ${SFML}/extlibs/headers/stb_image)
target_compile_definitions(sfml_web PUBLIC SFML_STATIC)
target_compile_options(sfml_web PUBLIC ${EM_PORTS})
target_link_options(sfml_web PUBLIC ${EM_PORTS} "SHELL:-sUSE_WEBGL2=1" "SHELL:-sMAX_WEBGL_VERSION=2"
    "SHELL:-sMIN_WEBGL_VERSION=2" "SHELL:-sALLOW_MEMORY_GROWTH=1" "SHELL:-sASYNCIFY=1")
set_target_properties(sfml_web PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)

# --- Sonde de rendu : mêmes tracés en natif et dans le navigateur, comparés pixel à pixel -------
add_executable(render_probe ${CMAKE_CURRENT_SOURCE_DIR}/../tests/render_probe.cpp)
target_link_libraries(render_probe PRIVATE sfml_web)
set_target_properties(render_probe PROPERTIES SUFFIX ".html" CXX_STANDARD 20)
# Sonde du son (tests/web_audio.py) : SoundBuffer et Sound dans Chromium, déblocage par un clic
add_executable(audio_probe tests/audio_probe.cpp)
target_link_libraries(audio_probe PRIVATE sfml_web)
set_target_properties(audio_probe PROPERTIES SUFFIX ".html" CXX_STANDARD 20)
# un vrai son du client (OGG Vorbis) pour le décodage
target_link_options(audio_probe PRIVATE "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/../assets/sounds/batiment.ogg@/batiment.ogg")

set(PROBE_FONT /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf)
target_link_options(render_probe PRIVATE
    "SHELL:--preload-file ${PROBE_FONT}@/fonts/DejaVuSans.ttf"
    "SHELL:--shell-file ${CMAKE_CURRENT_SOURCE_DIR}/shell_probe.html"
    "SHELL:-sEXPORTED_RUNTIME_METHODS=FS,callMain" "SHELL:-sINVOKE_RUN=0" "SHELL:-sEXIT_RUNTIME=0")

# --- Le client ---------------------------------------------------------------------------------
set(IMGUI ${imgui_src_SOURCE_DIR})
FetchContent_Declare(imgui_sfml_src
    GIT_REPOSITORY https://github.com/SFML/imgui-sfml.git GIT_TAG v3.0 GIT_SHALLOW ON
    SOURCE_SUBDIR do-not-build)
FetchContent_MakeAvailable(imgui_sfml_src)

add_library(imgui_web STATIC
    ${IMGUI}/imgui.cpp ${IMGUI}/imgui_draw.cpp ${IMGUI}/imgui_tables.cpp ${IMGUI}/imgui_widgets.cpp
    ${IMGUI}/imgui_demo.cpp ${IMGUI}/backends/imgui_impl_opengl3.cpp
    imgui/imgui_sfml_web.cpp)
# imgui-SFML.h (l'en-tête d'origine) et la configuration d'ImGui d'imgui-sfml (types SFML)
target_include_directories(imgui_web PUBLIC ${IMGUI} ${IMGUI}/backends ${imgui_sfml_src_SOURCE_DIR})
target_compile_definitions(imgui_web PUBLIC IMGUI_IMPL_OPENGL_ES3 "IMGUI_USER_CONFIG=\"imconfig-SFML.h\"")
target_link_libraries(imgui_web PUBLIC sfml_web)
set_target_properties(imgui_web PROPERTIES CXX_STANDARD 20)

set(CLIENT_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../src)
add_executable(iraklia-client
    ${CLIENT_SRC}/main.cpp ${CLIENT_SRC}/board_view.cpp ${CLIENT_SRC}/track_view.cpp ${CLIENT_SRC}/console.cpp
    ${CLIENT_SRC}/audio.cpp net_web.cpp)  # audio.cpp : sur sfml/Audio.cpp (Web Audio)
target_include_directories(iraklia-client PRIVATE ${CLIENT_SRC} ${CMAKE_CURRENT_SOURCE_DIR}/../../core/include)
target_link_libraries(iraklia-client PRIVATE imgui_web nlohmann_json::nlohmann_json)
target_compile_definitions(iraklia-client PRIVATE IRAKLIA_VERSION="${IRAKLIA_VERSION}")  # see client/CMakeLists.txt
set_target_properties(iraklia-client PROPERTIES SUFFIX ".html" CXX_STANDARD 20)

# Fichiers lus par le client, préchargés dans le système de fichiers virtuel (mêmes chemins qu'en
# natif depuis la racine du dépôt). Les illustrations (hors dépôt) : IRAKLIA_ART ou le lien
# client/assets/art ; sans elles, le client dessine des formes comme en natif.
set(IRAKLIA_ART "${CMAKE_CURRENT_SOURCE_DIR}/../assets/art" CACHE PATH "dossier des illustrations")
set(WEB_FONT /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf)
set(PRELOAD
    "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/../assets/fonts@/client/assets/fonts"
    "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/../assets/sounds@/client/assets/sounds"
    "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/../assets/quotes.json@/client/assets/quotes.json"
    # cartes et états de test : captures hors-ligne comparées au natif (check.sh)
    "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/../../server/src/iraklia/maps@/server/src/iraklia/maps"
    "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/../tests/data@/client/tests/data"
    "SHELL:--exclude-file *__pycache__*" "SHELL:--exclude-file *.py"
    "SHELL:--preload-file ${WEB_FONT}@${WEB_FONT}"
    # polices libres aux dimensions de Segoe UI et d'Arial, aux chemins Windows que cherche le
    # client (relatifs pour POSIX : /C:/Windows/Fonts/…) — voir fonts/README.md
    "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/fonts/Selawik-Regular.ttf@/C:/Windows/Fonts/segoeui.ttf"
    "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/fonts/LiberationSans-Regular.ttf@/C:/Windows/Fonts/arial.ttf")
if(EXISTS ${IRAKLIA_ART})
    get_filename_component(_art "${IRAKLIA_ART}" REALPATH)
    list(APPEND PRELOAD "SHELL:--preload-file ${_art}@/client/assets/art")
    # une illustration ajoutée ou retouchée (dépôt des illustrations) refait aussi le paquet .data
    file(GLOB_RECURSE ART_FILES CONFIGURE_DEPENDS ${_art}/*)
endif()
target_link_options(iraklia-client PRIVATE ${PRELOAD}
    "SHELL:--shell-file ${CMAKE_CURRENT_SOURCE_DIR}/shell.html"
    "SHELL:-lwebsocket.js" "SHELL:-lidbfs.js" "SHELL:-sEXPORTED_RUNTIME_METHODS=FS"
    "SHELL:--pre-js ${CMAKE_CURRENT_SOURCE_DIR}/persist.pre.js"
    "SHELL:-sSTACK_SIZE=1048576")
# fichiers préchargés du dépôt : une modification refait le paquet .data
file(GLOB PRELOADED CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../tests/data/* ${CMAKE_CURRENT_SOURCE_DIR}/../assets/fonts/*
    ${CMAKE_CURRENT_SOURCE_DIR}/../assets/sounds/* ${CMAKE_CURRENT_SOURCE_DIR}/../assets/sounds/gameboy/* ${CMAKE_CURRENT_SOURCE_DIR}/../assets/sounds/citations/* ${CMAKE_CURRENT_SOURCE_DIR}/../assets/quotes.json
    ${CMAKE_CURRENT_SOURCE_DIR}/fonts/*.ttf ${CMAKE_CURRENT_SOURCE_DIR}/../../server/src/iraklia/maps/*.json)
set_property(TARGET iraklia-client APPEND PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/shell.html
    ${CMAKE_CURRENT_SOURCE_DIR}/persist.pre.js ${PRELOADED} ${ART_FILES})
set_property(TARGET render_probe APPEND PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/shell_probe.html)

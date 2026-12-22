# Updates of the client

Since 1.2.0 the game updates itself in one click. This page says how, what happens when it goes wrong, and how to
try it. Code: `client/updater/`; display: `client/src/main.cpp` (home screen).

## What the player sees

On the home screen, never during a game or in a lobby: `Nouvelle version disponible` ("New version available") with
`Mettre à jour` ("Update") and `Plus tard` ("Later", back at the next launch). One click downloads the version with
a progress bar, the game closes, and starts again up to date. In a folder that needs administrator rights (Program
Files), Windows asks for them once; elsewhere, nothing is asked. Without a network, nothing is said.

The browser client does not have any of this: whoever hosts it updates it.

## How it works

1. At launch the game asks GitHub for the latest release (`releases/latest`, HTTPS, nothing about the player). A
   file is only used if it comes from our repository's downloads and GitHub gives its SHA-256.
2. On the click, the game starts `iraklia-update`, next to it, and only closes when the updater says it is ready.
   They talk through a small shared memory (`status.hpp`): progress, error, cancel.
3. If the folder cannot be written, the updater starts a second copy of itself as administrator. That copy trusts
   nothing it is given: it only works on its own folder, asks GitHub itself, downloads and checks by itself.
4. The archive is downloaded, checked, unpacked in `<game>/.update/new`, and each file is checked again against
   the package's list, `iraklia-files.txt` (`tools/make_manifest.py`).
5. Once the game is closed, each old file goes to `.update/old` and the new one takes its place. The updater
   replaces itself the same way: Windows allows renaming a running program. Files that are not in the list (added
   by the player) are never touched.
6. The new game is started with the player's normal rights, and what is left in `.update` is removed. No old
   version is kept.

## When it goes wrong

| Problem | What happens |
|---|---|
| No network, download cut, wrong checksum, player cancels, administrator rights refused | The game stays open and says so; nothing has changed |
| Another game window is open | The game asks to close it |
| A file cannot be replaced (disk full, file in use) | Everything is put back, the old version starts again and says so |
| Power cut during the replacement | The journal (`.update/journal`) says what was done: the next update first puts the old files back |
| The updater is missing, changed, does not start or says nothing for 10 s | The game takes the updater of the latest release from its archive, then tries again. In Program Files it downloads and starts the official installer |
| Two failed updates | The button opens the download page |
| The published game itself does not start | Install again by hand. This is why the CI plays real updates before each release |

`update.log`, in the game folder, tells the last update.

The checksum protects from a damaged download, not from someone who controls the GitHub account.

## Player's files

| | Windows | Linux |
|---|---|---|
| Settings, session (nickname, seat), window layout | `%APPDATA%\Iraklia` | `~/.config/iraklia` (`XDG_CONFIG_HOME`) |
| Logs, update in progress | `%LOCALAPPDATA%\Iraklia` | `~/.local/state/iraklia` (`XDG_STATE_HOME`) |

Before 1.2.0 they were in the game folder; they are not moved. Two games open at once share them: the last one to
save wins.

## Trying an update by hand

`ctest` plays everything except the administrator prompt (`client/tests/update_e2e.py`). For the rest, two test
versions, built with `-DIRAKLIA_UPDATE_TEST=ON`: they look for updates on the computer itself, and the packaging
scripts refuse to publish them. The `Release` workflow makes them on each pull request (`update-kit` file of the run).

1. Install `Iraklia-1.2.0-test1-windows-x64-setup.exe` (Program Files, or elsewhere).
2. In the folder of the kit: `python update_test_server.py . 1.2.0-test2`.
3. Start Iraklia: the toast offers 1.2.0-test2.

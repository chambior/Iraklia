# 1.2.0: where it stands

Written on 22/12/2026, at the end of the work on 1.2.0. Delete this file once 1.2.0 is published.
**Nothing is published, nothing is deployed**: the online server and web client are untouched.

## Done

- **Updater**: `docs/updates.md`. Tried by CI on Windows and Linux for real (update, cancel, cut download, wrong
  checksum, locked file, broken or missing updater), and by hand on Windows with the real game in an ordinary folder.
- **Settings** in AppData / `~/.config`, not migrated. **"Version 1"** on Windows fixed, checked by the release workflow.
- **Windows installer** (`tools/installer.iss`): the release workflow installs it, installs over it and uninstalls it, in
  Program Files and elsewhere (`tools/check_installer.ps1`).
- **Server in C++** (`server/native/`, `docs/server.md`): same answers and same logs as the Python server on random games of
  2 to 5 players, each one resuming the other's; update at startup, `--no-update`.
- **Release**: Windows installer and zip, Linux client, Windows and Linux servers. No browser package.

## To try by hand

The files are in the `update-kit` artifact of the last `Release` run of the 1.2.0 pull request.

1. Install `Iraklia-1.2.0-test1-windows-x64-setup.exe` in Program Files: language, shortcuts, the game starts.
2. In the kit's folder: `python update_test_server.py . 1.2.0-test2`, start Iraklia, `Mettre à jour`: Windows asks for
   permission **once**, then the game comes back in 1.2.0-test2. Try refusing the permission first: the game must stay open.
3. Same thing with the zip in an ordinary folder: no permission asked.
4. Uninstall, with then without the box that deletes the settings. The box, the window and its text have not been
   seen by anyone yet: the CI uninstalls silently.
5. Host a game with the server package, with other people, `start-server` on Windows and Linux.

## Left to do

- Date of the `## 1.2.0` section of `CHANGELOG.md`, then merge the pull request and tag `v1.2.0` (`BUILDING.md`).
- Decide when the online server moves to the C++ one: same logs folder, `--no-update` if games are in progress.
- Players of 1.1.2 have no updater: they download 1.2.0 by hand, once.
- `bots-replay` branch: conflicts with `dev`, not part of 1.2.0.

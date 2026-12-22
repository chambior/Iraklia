Iraklia {{VERSION}} - Linux client (x86-64)

Run ./iraklia (or ./iraklia-client from this folder: it looks for the assets folder next to it).
On the home screen: server address, room, name, then Rejoindre (Join).
Variants are chosen when creating a room.

Needs glibc 2.38 or newer (Ubuntu 24.04, Debian 13, Fedora 39 or newer) and the usual desktop
libraries: X11 (libX11, libXrandr, libXcursor, libXi), OpenGL (libGL) and libudev. On a desktop
system they are already installed; otherwise, on Debian or Ubuntu:
    sudo apt install libx11-6 libxrandr2 libxcursor1 libxi6 libgl1 libudev1

Updates: the home screen says when a new version is out; one click installs it.
Settings and nickname: ~/.config/iraklia. Logs: ~/.local/state/iraklia.
Updates need libcurl (libcurl.so.4), present on most systems.

What's new: CHANGELOG.md
Credits and licences (art, fonts, sounds, voices): the README.md files in the assets folders
Source code, releases and build instructions: https://github.com/chambior/Iraklia

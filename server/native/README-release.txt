Iraklia {VERSION} - server
==========================

To host games of Iraklia yourself. Nothing to install: one program, maps included.

Start
  Windows: start-server.bat (or iraklia-server.exe --host 0.0.0.0)
  Linux:   ./start-server.sh (or ./iraklia-server --host 0.0.0.0)
Ctrl+C stops it. Games in progress resume at the next start.

Players
  In the game, home screen, server address:
    on the same computer:      ws://localhost:39039
    on the same local network: ws://<address of this computer>:39039   (for example ws://192.168.1.20:39039)
    over the internet: open TCP port 39039 to this computer on your router and firewall, then
                               ws://<your public address>:39039
  Windows may ask for permission to use the network the first time: accept for private networks.
  For an encrypted address (wss://), put a web server in front of it (Caddy, nginx...).

Options (iraklia-server --help)
  --host HOST      0.0.0.0: everyone who can reach this computer; 127.0.0.1 (default): this computer only
  --port PORT      default 39039
  --game-logs DIR  where games are recorded (default logs/games)
  --no-game-logs   record nothing: games are lost when the server stops
  --no-update      do not look for a new version when starting
start-server passes on the options it is given.

Updates
  The server looks for a new version only when it starts, never while it runs, installs it, then starts it.
  A new version that changes the rules cannot resume the games of the old one: finish them first, or use
  --no-update.

Keep the logs folder private: it holds what lets players take their seat back.

Source code, documentation: https://github.com/chambior/Iraklia (docs/server.md)

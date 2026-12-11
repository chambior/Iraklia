# Mise en ligne

Exemples à adapter (`iraklia.example.org`, `/srv/iraklia`, compte `iraklia`). Rien ici n'est
appliqué automatiquement, et aucun secret n'est nécessaire : le serveur n'a pas encore
d'authentification (le jeton de siège est donné par le serveur à chaque joueur).

## Principe

    navigateur ──https──▶ reverse proxy ──▶ web/dist (fichiers statiques)
               ──wss:// …/ws──▶ reverse proxy ──ws──▶ 127.0.0.1:39039 (python -m iraklia.server)

Le client construit l'adresse du serveur à partir de la page : servi depuis
`https://iraklia.example.org/`, il se connecte à `wss://iraklia.example.org/ws` (servi depuis un
sous-dossier `/iraklia/`, à `/iraklia/ws`). Le serveur de jeu n'a **pas besoin d'être modifié** : il
écoute par défaut sur 127.0.0.1, seul le reverse proxy lui parle, en HTTPS pour les joueurs. Il ne
vérifie pas l'en-tête `Origin` ; ce serait une protection faible tant qu'il n'y a pas
d'authentification (n'importe quel client peut se connecter sans navigateur).

## Étapes (Linux)

1. Dépôt et cœur C++ (le serveur ne démarre pas sans le module `iraklia_core`) :

       git clone https://github.com/chambior/Iraklia /srv/iraklia && cd /srv/iraklia
       python3 -m venv server/.venv
       server/.venv/bin/pip install -e "server[dev]" nanobind cmake ninja
       server/.venv/bin/cmake -S core -B build-core -G Ninja -DCMAKE_BUILD_TYPE=Release \
           -DIRAKLIA_BUILD_PYTHON=ON -DPython_EXECUTABLE=$PWD/server/.venv/bin/python
       server/.venv/bin/cmake --build build-core --target iraklia_core
       (cd server && .venv/bin/pytest -q)

2. Client web (Node ≥ 22) : `cd web && npm ci && npm run build` → `web/dist/`. Les illustrations
   ne sont pas dans ce dépôt : sans elles, le client dessine des formes ; avec un accès au dépôt des
   illustrations, le cloner à côté (`../Iraklia-assets`) ou indiquer `IRAKLIA_ART=/chemin/vers/art`
   avant le build (voir `web/README.md`). Le site public servira alors ces images (`dist/art/`).
3. Compte système sans shell (`useradd --system --home /srv/iraklia --shell /usr/sbin/nologin iraklia`),
   propriétaire de rien sinon de ses journaux (`StateDirectory` de l'unité : `/var/lib/iraklia`).
4. Service : `iraklia-server.service` dans `/etc/systemd/system/`, puis
   `systemctl daemon-reload && systemctl enable --now iraklia-server`.
5. Reverse proxy : `Caddyfile`, `nginx.conf` ou `apache.conf` (modules `proxy_wstunnel` et
   `headers`). Tester la configuration (`nginx -t`, `apache2ctl -t`, `caddy validate`) avant de
   recharger, puis `curl -I https://iraklia.example.org/`.
6. Mise à jour : `git pull`, recompiler le module si `core/` ou `bindings/` ont changé, `npm run build`,
   `systemctl restart iraklia-server`. **Un redémarrage termine les parties en cours** (pas encore de
   sauvegarde, voir `docs/todo.md`) : prévenir les joueurs.

## Réseau

- **DNS** : un nom pour le jeu (enregistrement A/AAAA, ou CNAME vers la machine).
- **Ports** : seulement 443 (et 80 pour le certificat Let's Encrypt en HTTP et la redirection). Le
  WebSocket passe par 443. **Ne pas ouvrir 39039** : le serveur de jeu ne doit pas être joignable
  directement.
- Limites actuelles : 200 salons au plus, messages de 1 Mio au plus (valeur par défaut de
  `websockets`), pas de limite de débit par client. À durcir avant une ouverture large (voir
  `docs/todo.md` : authentification, limites de débit).

# Icône

Icône d'Iraklia (exécutable Windows, fenêtre du jeu, onglet du client navigateur) : une colonne dorique
blanche sur un carré arrondi bleu égéen, avec une bande de mer ; à partir de 48 px, un soleil et des
vagues.

Provenance : dessin procédural original (script `make_icon.py`, Pillow), sans modèle génératif ni
ressource tierce. Auteur : chambior. Pour la régénérer : `python make_icon.py <dossier>` (Pillow requis).

| Fichier | Usage |
|---|---|
| `iraklia.ico` | icône de l'exécutable Windows (16, 24, 32, 48, 64 et 256 px), via `client/src/iraklia.rc` |
| `iraklia_64.png` | icône de la fenêtre une fois lancée (`setIcon`) |
| `iraklia_32.png` | favicon du client navigateur (incorporé dans `client/web/shell.html`) |
| `iraklia_256.png` | source de référence |

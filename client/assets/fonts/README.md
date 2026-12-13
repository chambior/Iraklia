# Polices

Polices libres, embarquées avec le client (et préchargées par le client navigateur). Les textes de
licence sont à côté des fichiers ; ils doivent rester joints à toute redistribution.

| Fichier | Police | Licence | Usage |
|---|---|---|---|
| `Cinzel.ttf` | Cinzel (The Cinzel Project Authors) | SIL OFL 1.1 (`Cinzel-OFL.txt`) | titres : dieux, créatures, réserve |
| `Marcellus-Regular.ttf` | Marcellus (Astigmatic) | SIL OFL 1.1 (`Marcellus-OFL.txt`) | mots de la piste |
| `CourierPrime-Bold.ttf` | Courier Prime Bold (The Courier Prime Project Authors ; google/fonts) | SIL OFL 1.1 (`CourierPrime-OFL.txt`) | nombres de la piste et du plateau |

Les chiffres elzéviriens de Cinzel et Marcellus rendent `1` et `10` ambigus (`I` et `IO`) : les nombres
ont leur propre police, Courier Prime Bold (chasse fixe, vrai gras, un « 1 » à pied qui se centre bien et un « 0 » simple), la même en natif et dans le
navigateur. Ils sont centrés dans leurs ronds par `client/src/number_text.hpp`. Sans ces fichiers, le
client se rabat sur la police système.

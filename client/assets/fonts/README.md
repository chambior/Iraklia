# Polices

Polices libres, embarquées avec le client (et préchargées par le client navigateur). Les textes de
licence sont à côté des fichiers ; ils doivent rester joints à toute redistribution.

| Fichier | Police | Licence | Usage |
|---|---|---|---|
| `Cinzel.ttf` | Cinzel (The Cinzel Project Authors) | SIL OFL 1.1 (`Cinzel-OFL.txt`) | titres : dieux, créatures, réserve |
| `Marcellus-Regular.ttf` | Marcellus (Astigmatic) | SIL OFL 1.1 (`Marcellus-OFL.txt`) | mots de la piste |
| `DejaVuSansMono-Bold.ttf` | DejaVu Sans Mono Bold (Bitstream Vera, DejaVu ; version 2.37 de dejavu-fonts) | licence Bitstream Vera, modifications DejaVu dans le domaine public (`DejaVu-LICENSE.txt`) | nombres de la piste et du plateau |

Les chiffres elzéviriens de Cinzel et Marcellus rendent `1` et `10` ambigus (`I` et `IO`) : les nombres
ont leur propre police, DejaVu Sans Mono Bold (chasse fixe, vrai gras, un « 1 » à pied qui se centre bien), la même en natif et dans le
navigateur. Ils sont centrés dans leurs ronds par `client/src/number_text.hpp`. Sans ces fichiers, le
client se rabat sur la police système.

# Polices système du client, pour le navigateur

Le client cherche des polices de Windows qui ne sont pas redistribuables : `segoeui.ttf` (Segoe UI,
chiffres de la piste et du plateau) et `arial.ttf` (Arial, fenêtres ImGui). Dans le navigateur, on
précharge à ces chemins exacts des polices libres **aux mêmes dimensions** (métriquement
compatibles), pour que le texte occupe la même place qu'en natif sous Windows :

| Fichier | Police | Licence | Remplace |
|---|---|---|---|
| `Selawik-Regular.ttf` | Selawik 1.01 (Microsoft, github.com/microsoft/Selawik) | SIL OFL 1.1 (`Selawik-OFL.txt`) | Segoe UI |
| `LiberationSans-Regular.ttf` | Liberation Sans 2.1.5 (Red Hat, github.com/liberationfonts) | SIL OFL 1.1 (`LiberationSans-OFL.txt`) | Arial |

Les textes de licence doivent rester joints à toute redistribution.

# Fonts

Free fonts, shipped with the client (and preloaded by the browser client). The license texts sit
next to the files; they must be included with any redistribution.

| File | Font | License | Use |
|---|---|---|---|
| `Cinzel.ttf` | Cinzel (The Cinzel Project Authors) | SIL OFL 1.1 (`Cinzel-OFL.txt`) | titles: gods, creatures, reserve |
| `Marcellus-Regular.ttf` | Marcellus (Astigmatic) | SIL OFL 1.1 (`Marcellus-OFL.txt`) | words on the track |
| `CourierPrime-Bold.ttf` | Courier Prime Bold (The Courier Prime Project Authors; google/fonts) | SIL OFL 1.1 (`CourierPrime-OFL.txt`) | numbers on the track and the board |

The old-style figures of Cinzel and Marcellus make `1` and `10` ambiguous (`I` and `IO`), so numbers
have their own font, Courier Prime Bold (monospaced, true bold, a "1" with a foot that centers well and a plain "0"), the same in native and in the
browser. They are centered in their circles by `client/src/number_text.hpp`. Without these files, the
client falls back to the system font.

# Client system fonts, for the browser

The client looks for Windows fonts that cannot be redistributed: `segoeui.ttf` (Segoe UI, digits on
the track and the board) and `arial.ttf` (Arial, ImGui windows). In the browser, free fonts **with
the same metrics** (metrically compatible) are preloaded at those exact paths, so that text takes
up the same space as in the native client on Windows:

| File | Font | License | Replaces |
|---|---|---|---|
| `Selawik-Regular.ttf` | Selawik 1.01 (Microsoft, github.com/microsoft/Selawik) | SIL OFL 1.1 (`Selawik-OFL.txt`) | Segoe UI |
| `LiberationSans-Regular.ttf` | Liberation Sans 2.1.5 (Red Hat, github.com/liberationfonts) | SIL OFL 1.1 (`LiberationSans-OFL.txt`) | Arial |

The license texts must be included with any redistribution.

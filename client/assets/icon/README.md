# Icon

Iraklia's icon (Windows executable, game window, browser client tab): a white Doric column on a
rounded Aegean-blue square, with a band of sea; from 48 px up, a sun and waves.

Origin: original procedural drawing (script `make_icon.py`, Pillow), with no generative model or
third-party asset. Author: chambior. To regenerate it: `python make_icon.py <folder>` (requires Pillow).

| File | Use |
|---|---|
| `iraklia.ico` | Windows executable icon (16, 24, 32, 48, 64 and 256 px), via `client/src/iraklia.rc` |
| `iraklia_64.png` | window icon once the game is running (`setIcon`) |
| `iraklia_32.png` | browser client favicon (embedded in `client/web/shell.html`) |
| `iraklia_256.png` | reference source |

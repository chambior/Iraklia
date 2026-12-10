"""Réduit les illustrations de `ressources/` en `client/assets/art/<id>.png` (360 px de large ; le canal alpha des images détourées est conservé).

Les images sources (1664x2432) sont trop lourdes pour le client ; l'identifiant de sortie est celui
du protocole (`siren`, `apollo`, ...). Le dossier de sortie est ignoré par git : la provenance des
illustrations n'est pas établie, elles restent locales (voir docs/todo.md).
"""
from __future__ import annotations

import sys
from pathlib import Path

from PIL import Image

NAMES = {
    "apollon": "apollo", "zeus": "zeus", "ares": "ares", "athena": "athena", "poseidon": "poseidon",
    "hades": "hades", "sirene": "siren", "pegase": "pegasus", "geant": "giant",
    "chimere": "chimera", "cyclope": "cyclops", "sphinx": "sphinx", "sylphe": "sylph",
    "minotaure": "minotaur", "griffon": "griffin", "meduse": "medusa", "chiron": "chiron",
    "harpie_c": "harpy", "polypheme": "polyphemus", "grees": "fates", "satyre": "satyr",
    "dryade": "dryad", "kraken": "kraken",
}


def main(src: Path, dst: Path) -> int:
    dst.mkdir(parents=True, exist_ok=True)
    n = 0
    for f in sorted(src.glob("*_x2.png")):
        key = NAMES.get(f.name.removesuffix("_x2.png"))
        if key is None:
            print("ignoré :", f.name)
            continue
        with Image.open(f) as im:
            im.convert("RGBA" if "A" in im.getbands() else "RGB").resize((360, round(360 * im.height / im.width)), Image.LANCZOS).save(
                dst / f"{key}.png", optimize=True)
        n += 1
    print(n, "illustrations ->", dst)
    return 0


if __name__ == "__main__":
    root = Path(__file__).resolve().parent.parent
    sys.exit(main(root / "ressources", root / "client" / "assets" / "art"))

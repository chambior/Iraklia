"""Prépare les illustrations : `ressources/sans fond final/` (sinon `sans_fond/`, sinon `ressources/`), fichiers `<nom>_x2[_corrected].png` -> `client/assets/art/<id>.png`.

Chaque image est recadrée selon `tools/art_crops.json` : `{"id": {"x": 0.5, "y": 0.25, "zoom": 1.4}}`
(x, y : centre du cadrage en fraction de l'image ; zoom 1 = toute la largeur). Les créatures sortent
en 17:20 (cartes de la piste, hautes depuis que l'ordre du tour est à gauche), les dieux en 3:4 (bandes de portrait). Sans entrée, un cadrage par
défaut est utilisé. Une planche-contact `client/assets/art/_contact.png` montre, pour chaque image,
la source avec son cadre rouge et le résultat : on ajuste le JSON, on relance, on regarde.

Le dossier de sortie est ignoré par git : la provenance des illustrations n'est pas établie.
Le canal alpha des images détourées est conservé.

    py tools/prepare_art.py [id ...]     # sans id : tout ; avec des id : seulement ces illustrations
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

from PIL import Image, ImageDraw

NAMES = {
    "apollon": "apollo", "zeus": "zeus", "ares": "ares", "athena": "athena", "poseidon": "poseidon",
    "hades": "hades", "sirene": "siren", "pegase": "pegasus", "geant": "giant",
    "chimere": "chimera", "cyclope": "cyclops", "sphinx": "sphinx", "sylphe": "sylph",
    "minotaure": "minotaur", "griffon": "griffin", "meduse": "medusa", "chiron": "chiron",
    "harpie_c": "harpy", "polypheme": "polyphemus", "grees": "fates", "satyre": "satyr",
    "dryade": "dryad", "kraken": "kraken",
}
GODS = {"apollo", "zeus", "ares", "athena", "poseidon", "hades"}
ASPECT = {"god": 3 / 4, "creature": 17 / 20}  # largeur / hauteur de sortie
OUT_W = {"god": 360, "creature": 480}
DEFAULTS = {"god": {"x": 0.5, "y": 0.4, "zoom": 1.0}, "creature": {"x": 0.5, "y": 0.28, "zoom": 1.5}}


def square_box(alpha: Image.Image, margin: float = 0.04) -> tuple[int, int, int, int]:
    """Carré centré sur le centre de masse du contenu visible (canal alpha), assez grand pour tout contenir.

    Le centre de masse donne le centre optique : une longue crête ou une queue ne décale pas l'icône.
    """
    import numpy as np

    a = np.asarray(alpha, dtype=np.float32)
    ys, xs = np.nonzero(a > 128)
    if xs.size == 0:
        return 0, 0, *alpha.size
    wgt = a / 255.0
    cy = float((wgt.sum(axis=1) * np.arange(a.shape[0])).sum() / wgt.sum())
    cx = float((wgt.sum(axis=0) * np.arange(a.shape[1])).sum() / wgt.sum())
    half = max(cx - xs.min(), xs.max() - cx, cy - ys.min(), ys.max() - cy) * (1 + margin)
    return round(cx - half), round(cy - half), round(cx + half), round(cy + half)


def split_helmet(path: Path, dst: Path) -> None:
    """Casque en deux calques en niveaux de gris : le corps, et la crête (pixels rouges de l'original).

    Le client dessine le corps tel quel et la crête multipliée par la couleur du joueur : la
    luminosité (canal max) est conservée, donc les traits sombres restent sombres.
    """
    import numpy as np

    with Image.open(path) as im:
        a = np.asarray(im.convert("RGBA"), dtype=np.float32)
    r, g, b, alpha = a[..., 0], a[..., 1], a[..., 2], a[..., 3]
    redness = (r - np.maximum(g, b)) / 255.0
    w = np.clip((redness - 0.3) / 0.15, 0.0, 1.0)  # 0 = corps, 1 = crête (transition douce)
    grey = 0.299 * r + 0.587 * g + 0.114 * b
    value = np.minimum(np.maximum(np.maximum(r, g), b) * 1.35, 255)  # éclaircie : la teinte doit ressortir ; crête : valeur max, sinon le rouge sombre noircirait la teinte
    body = np.stack([grey] * 3 + [alpha * (1 - w)], axis=-1)
    crest = np.stack([value] * 3 + [alpha * w], axis=-1)
    box = square_box(Image.fromarray(alpha.astype("uint8"), "L"))  # même cadrage pour les deux calques
    for name, arr in (("icon_soldier_body", body), ("icon_soldier_crest", crest)):
        Image.fromarray(arr.clip(0, 255).astype("uint8"), "RGBA").crop(box).resize((256, 256), Image.LANCZOS).save(
            dst / f"{name}.png", optimize=True)


def split_ship(path: Path, dst: Path) -> None:
    """Trirème en deux calques : la coque en couleurs, la voile (crème + liseré rouge) en niveaux de gris.

    La voile est repérée comme claire et peu saturée ; le liseré rouge de la vergue est ajouté. Le client
    multiplie ce calque par la couleur du joueur, comme la crête du casque.
    """
    import numpy as np

    with Image.open(path) as im:
        a = np.asarray(im.convert("RGBA"), dtype=np.float32)
    r, g, b, alpha = a[..., 0], a[..., 1], a[..., 2], a[..., 3]
    mx, mn = np.maximum(np.maximum(r, g), b), np.minimum(np.minimum(r, g), b)
    v = mx / 255.0
    sat = (mx - mn) / np.maximum(mx, 1.0)
    cream = np.clip((v - 0.62) / 0.1, 0, 1) * np.clip((0.34 - sat) / 0.08, 0, 1)
    red = np.clip(((r - np.maximum(g, b)) / 255.0 - 0.3) / 0.15, 0, 1) * np.clip((v - 0.45) / 0.1, 0, 1)
    w = np.maximum(cream, red)
    sail_val = np.minimum(mx * 1.05, 255)
    body = np.stack([r, g, b, alpha * (1 - w)], axis=-1)
    sail = np.stack([sail_val] * 3 + [alpha * w], axis=-1)
    box = square_box(Image.fromarray(alpha.astype("uint8"), "L"))
    for name, arr in (("icon_ship_body", body), ("icon_ship_sail", sail)):
        Image.fromarray(arr.clip(0, 255).astype("uint8"), "RGBA").crop(box).resize((256, 256), Image.LANCZOS).save(
            dst / f"{name}.png", optimize=True)


def flat(im: Image.Image) -> Image.Image:
    """Aperçu RGB : les images détourées sont posées sur un fond brun comme celui de la piste."""
    im = im.convert("RGBA")
    bg = Image.new("RGBA", im.size, (52, 38, 30, 255))
    return Image.alpha_composite(bg, im).convert("RGB")


def crop_box(size: tuple[int, int], c: dict[str, float], aspect: float) -> tuple[float, float, float, float]:
    """Rectangle (gauche, haut, droite, bas) en pixels source, borné à l'image."""
    w, h = size
    cw = w / max(c["zoom"], 1.0)
    ch = cw / aspect
    if ch > h:  # image trop courte pour ce cadrage : on réduit
        ch, cw = h, h * aspect
    left = min(max(c["x"] * w - cw / 2, 0), w - cw)
    top = min(max(c["y"] * h - ch / 2, 0), h - ch)
    return left, top, left + cw, top + ch


def rim_mask(img: "Image.Image", width: int = 9, feather: float = 3.0) -> "Image.Image":
    """Bande de `width` px juste à l'intérieur du contour de l'île, adoucie sur `feather` px.

    Le contour est le gradient de Sobel du canal alpha ; la bande va de ce bord vers l'intérieur
    (érosion de la forme), puis on la floute. Résultat : blanc, alpha = bande. Le client la teinte
    à la couleur du joueur.
    """
    import numpy as np
    from PIL import ImageFilter

    # La terre est la partie opaque : l'image a autour un halo d'écume semi-transparent qu'on ignore.
    alpha = img.getchannel("A").point(lambda v: 255 if v >= 235 else 0)
    a = np.asarray(alpha.filter(ImageFilter.GaussianBlur(1.0)), dtype=np.float32) / 255.0
    pad = np.pad(a, 1, mode="edge")
    gx = (pad[:-2, 2:] + 2 * pad[1:-1, 2:] + pad[2:, 2:]) - (pad[:-2, :-2] + 2 * pad[1:-1, :-2] + pad[2:, :-2])
    gy = (pad[2:, :-2] + 2 * pad[2:, 1:-1] + pad[2:, 2:]) - (pad[:-2, :-2] + 2 * pad[:-2, 1:-1] + pad[:-2, 2:])
    edge = np.clip(np.hypot(gx, gy) / 4.0, 0.0, 1.0) * (a > 0.5)  # le trait de bord, côté intérieur
    edge_img = Image.fromarray((edge * 255).astype("uint8"))
    band = edge_img.filter(ImageFilter.MaxFilter(2 * width + 1))  # épaissit le trait vers l'intérieur
    inside = alpha.point(lambda v: 255 if v > 127 else 0)
    band = Image.fromarray(np.minimum(np.asarray(band), np.asarray(inside)))
    band = band.filter(ImageFilter.GaussianBlur(feather))
    out = Image.new("RGBA", img.size, (255, 255, 255, 0))
    out.putalpha(Image.fromarray(np.minimum(np.asarray(band), np.asarray(alpha))))
    return out


def make_busts(src: Path, dst: Path) -> None:
    """Plans torse + tête des prêtres et philosophes (aides de jeu sous Zeus et Athéna) : `bust_<id>.png`.

    Haut du personnage détouré, centré sur la tête, en 5:6 ; le bas s'efface (alpha dégressif sur les
    42 % du bas) pour se fondre dans la piste.
    """
    import numpy as np

    for name, out in (("pretre", "bust_priest"), ("philosophe", "bust_philosopher"), ("pretresse", "bust_priestess")):
        fig = next((d / f"{name}_x2.png" for d in (src, src / "sans_fond", src.parent / "sans_fond", src.parent) if (d / f"{name}_x2.png").exists()), None)
        if fig is None:
            continue
        with Image.open(fig) as im:
            im = im.convert("RGBA")
            w, h = im.size
            alpha = np.asarray(im.getchannel("A"))
            head = alpha[: int(h * 0.12)]
            cols = np.nonzero(head.max(axis=0) > 40)[0]
            cx = int((cols.min() + cols.max()) / 2) if cols.size else w // 2
            rows = np.nonzero(alpha.max(axis=1) > 40)[0]
            top = max(0, (int(rows.min()) if rows.size else 0) - int(h * 0.01))
            bw, bh = int(h * 0.30), int(h * 0.36)  # tête et épaules : la moitié haute du buste
            x0 = min(max(cx - bw // 2, 0), max(0, w - bw))
            bust = im.crop((x0, top, x0 + bw, top + bh)).resize((400, 480), Image.LANCZOS)
            a = np.asarray(bust.getchannel("A"), dtype=np.float32)
            fade = np.ones(a.shape[0], dtype=np.float32)
            start = int(a.shape[0] * 0.58)
            ramp = np.linspace(1.0, 0.0, a.shape[0] - start)
            fade[start:] = ramp * ramp * (3 - 2 * ramp)  # smoothstep : fondu doux vers le bas
            bust.putalpha(Image.fromarray((a * fade[:, None]).astype(np.uint8)))
            bust.save(dst / f"{out}.png", optimize=True)


def main(src: Path, dst: Path, crops_file: Path, only: set[str]) -> int:
    dst.mkdir(parents=True, exist_ok=True)
    if not only:
        extras(src, dst)
    return illustrations(src, dst, crops_file, only)


def extras(src: Path, dst: Path) -> None:
    """Icônes, bustes, bâtiments, îles et textures (seulement quand on prépare tout)."""
    # Icônes (ressources/icones) : soldat en niveaux de gris (teinté ensuite par le client), pièce en couleur.
    icons = (src.parent if src.name != "ressources" else src) / "icones"
    if (icons / "casque_corinthien_zimage.png").exists():
        split_helmet(icons / "casque_corinthien_zimage.png", dst)
    if (icons / "trireme_cote_zimage_seed1.png").exists():
        split_ship(icons / "trireme_cote_zimage_seed1.png", dst)
    # La pièce de la 1.0.4 (retouchée sans liseré blanc le 14/12) n'a pas de source ici : on ne l'écrase pas avec
    # l'ancienne pièce, qui ne sert que si art/ n'en a pas encore.
    if (icons / "piece_athena_zimage_seed2.png").exists() and not (dst / "icon_coin.png").exists():
        with Image.open(icons / "piece_athena_zimage_seed2.png") as im:
            im = im.convert("RGBA")
            im.crop(square_box(im.getchannel("A"))).resize((256, 256), Image.LANCZOS).save(dst / "icon_coin.png", optimize=True)
    # Bustes des prêtres / philosophes (icônes de la réserve) : haut du personnage détouré, recadré en carré.
    import numpy as np

    for name, out in (("pretre", "icon_priest"), ("philosophe", "icon_philosopher"), ("pretresse", "icon_priestess")):
        fig = next((d / f"{name}_x2.png" for d in (src, src.parent / "sans_fond", src.parent) if (d / f"{name}_x2.png").exists()), None)
        if fig is None:
            continue
        with Image.open(fig) as im:
            im = im.convert("RGBA")
            w, h = im.size
            band = np.asarray(im.getchannel("A").crop((0, 0, w, int(h * 0.22))))
            cols = np.nonzero(band.max(axis=0) > 40)[0]
            cx = int((cols.min() + cols.max()) / 2) if cols.size else w // 2
            rows = np.nonzero(np.asarray(im.getchannel("A")).max(axis=1) > 40)[0]
            top = int(rows.min()) if rows.size else 0
            side = int(h * 0.2)
            x0 = min(max(cx - side // 2, 0), w - side)
            im.crop((x0, top, x0 + side, top + side)).resize((192, 192), Image.LANCZOS).save(dst / f"{out}.png", optimize=True)
    make_busts(src, dst)
    # Lingot d'or : cornes d'abondance (revenu) sur le plateau.
    if (icons / "lingot_or_zimage_seed0.png").exists():
        with Image.open(icons / "lingot_or_zimage_seed0.png") as im:
            im = im.convert("RGBA")
            im.crop(square_box(im.getchannel("A"))).resize((256, 256), Image.LANCZOS).save(dst / "icon_ingot.png", optimize=True)
    # Bâtiments (ressources/icones) : recadrés sur le dessin, centrés dans un carré de 192 px.
    for fr, out in (("port", "port"), ("forteresse", "fortress"), ("temple", "temple"),
                    ("universite", "university"), ("metropole", "metropolis")):
        hits = sorted(icons.glob(f"{fr}_*.png")) if icons.exists() else []
        if not hits:
            continue
        with Image.open(hits[0]) as im:
            im = im.convert("RGBA")
            box = im.getchannel("A").point(lambda v: 255 if v > 16 else 0).getbbox()
            im = im.crop(box)
            if out == "temple":  # toit (tuiles rouges) et dorures passés au violet : se distingue de l'université
                import numpy as np
                hsv = np.asarray(im.convert("RGB").convert("HSV")).copy()
                h, sat, val = hsv[..., 0].astype(int), hsv[..., 1], hsv[..., 2]
                warm = ((h <= 46) | (h >= 234)) & (sat > 90) & (val > 70)  # rouge, orange, or
                hsv[..., 0] = np.where(warm, 196, hsv[..., 0])  # ~277° : violet
                hsv[..., 1] = np.where(warm, np.minimum(255, sat * 1.15), sat).astype("uint8")
                rgb = Image.fromarray(hsv, "HSV").convert("RGB")
                im = Image.merge("RGBA", (*rgb.split(), im.getchannel("A")))
            side = max(im.size)
            im = im.resize((round(im.width * 184 / side), round(im.height * 184 / side)), Image.LANCZOS)
            canvas = Image.new("RGBA", (192, 192), (0, 0, 0, 0))
            canvas.alpha_composite(im, ((192 - im.width) // 2, (192 - im.height) // 2))
            canvas.save(dst / f"building_{out}.png", optimize=True)
    # Îles entières (ressources/iles) : une image par forme, réduites de moitié ; le client les pose,
    # tournées/retournées si besoin, sur les îles dont la forme correspond (shapes.json = cases en rayons).
    iles = (src if src.name == "ressources" else src.parent) / "iles"
    if (iles / "manifest.json").exists():
        man = json.loads((iles / "manifest.json").read_text(encoding="utf-8"))
        out_dir = dst / "islands"
        out_dir.mkdir(exist_ok=True)
        half = man["hex_radius_px"] / 2
        shapes = []
        for key, sh in man["shapes"].items():
            img = iles / sh["files"]["olive"]
            if not img.exists():
                continue
            with Image.open(img) as im:
                w, h = im.size
                small = im.convert("RGBA").resize((w // 2, h // 2), Image.LANCZOS)
                # Saturation relevée (surtout les verts) ; la bande de bord est calculée sur l'alpha, donc inchangée.
                from PIL import ImageEnhance
                rgb = ImageEnhance.Color(small.convert("RGB")).enhance(1.35)
                rgb = ImageEnhance.Contrast(rgb).enhance(1.05)
                small = Image.merge("RGBA", (*rgb.split(), small.getchannel("A")))
            small.save(out_dir / f"{key}.png", optimize=True)
            rim_mask(small).save(out_dir / f"{key}_rim.png", optimize=True)
            # Variante décolorée, posée à moitié opaque sur les îles sans propriétaire.
            grey = ImageEnhance.Color(small.convert("RGB")).enhance(0.15)
            Image.merge("RGBA", (*grey.split(), small.getchannel("A"))).save(out_dir / f"{key}_gray.png", optimize=True)
            shapes.append({
                "file": f"islands/{key}.png", "radius": half,
                "origin": [sh["origin_px"][0] / 2, sh["origin_px"][1] / 2],
                # case (a, b) du manifeste -> position écran en rayons, relative à la case (0, 0)
                "tiles": [[0.8660254 * (a + b), 1.5 * (b - a)] for a, b in sh["tiles"]],
            })
        (dst / "islands.json").write_text(json.dumps(shapes), encoding="utf-8")
    cities(src if src.name == "ressources" else src.parent, dst)
    # Textures de terrain répétables (ressources/textures) : mer et terre, réduites à 512 px.
    for name, out in (("eau2_seed4", "terrain_sea"), ("olive_seed1", "terrain_land")):
        tex = src.parent / "textures" / f"{name}.png" if src.name != "ressources" else src / "textures" / f"{name}.png"
        if tex.exists():
            with Image.open(tex) as im:
                im.convert("RGB").resize((512, 512), Image.LANCZOS).save(dst / f"{out}.png", optimize=True)


def cities(res: Path, dst: Path) -> None:
    """Cités sur deux cases (ressources/cites, session des illustrations) : une image par orientation de la paire,
    réduite au tiers (rayon de case 300 -> 100 px), et cities.json (clé -> fichier, rayon, centre de la 1re case et
    de la 2e, en pixels de l'image réduite). Le client choisit l'image selon le vecteur écran entre les deux cases."""
    folder = res / "cites"
    if not (folder / "manifest.json").exists():
        return
    man = json.loads((folder / "manifest.json").read_text(encoding="utf-8"))
    k = 100 / man["hex_radius_px"]
    out_dir = dst / "cities"
    out_dir.mkdir(exist_ok=True)
    out = {}
    for key, sh in man["shapes"].items():
        img = folder / sh["file"]
        if not img.exists():
            continue
        with Image.open(img) as im:
            w, h = im.size
            im.convert("RGBA").resize((round(w * k), round(h * k)), Image.LANCZOS).save(out_dir / f"{key}.png", optimize=True)
        out[key] = {"file": f"cities/{key}.png", "radius": 100,
                    "origin": [sh["origin_px"][0] * k, sh["origin_px"][1] * k],
                    "second": [sh["second_tile_px"][0] * k, sh["second_tile_px"][1] * k]}
    (dst / "cities.json").write_text(json.dumps(out, indent=1), encoding="utf-8")


# Défilé de l'écran d'attente (avant le début d'une partie) : l'image entière, détourée, posée sur le fond sombre
# de cet écran (FULL_BG, le même que le client) et réduite à FULL_H de haut, en JPEG (léger, sans transparence).
FULL_H = 1600
FULL_BG = (16, 12, 10)


def save_full(im: Image.Image, out: Path) -> None:
    out.parent.mkdir(exist_ok=True)
    rgba = im.convert("RGBA")
    if rgba.height > FULL_H:
        rgba = rgba.resize((round(rgba.width * FULL_H / rgba.height), FULL_H), Image.LANCZOS)
    flat_im = Image.alpha_composite(Image.new("RGBA", rgba.size, (*FULL_BG, 255)), rgba).convert("RGB")
    flat_im.save(out, quality=90, optimize=True)


def illustrations(src: Path, dst: Path, crops_file: Path, only: set[str]) -> int:
    """Portraits des dieux et cartes de créatures, recadrés ; planche-contact."""
    crops = json.loads(crops_file.read_text(encoding="utf-8")) if crops_file.exists() else {}
    cells: list[tuple[str, Image.Image, Image.Image]] = []
    # Une seule source par illustration : la plus retouchée l'emporte (« _final », détourage final de la
    # session des illustrations, 1.0.7 ; puis « _fixed », « _fixedborder », puis « _nosun » sans halo solaire,
    # puis « _corrected », puis la version de base).
    best: dict[str, tuple[tuple[bool, int, bool, bool], Path]] = {}
    for f in src.glob("*_x2*.png"):
        stem = f.name.removesuffix(".png")
        base, _, tail = stem.partition("_x2")
        key = NAMES.get(base)
        if key is None:
            print("ignoré :", f.name)
            continue
        rank = ("final" in tail, tail.count("fixed"), "nosun" in tail, "corrected" in tail)
        if key not in best or rank > best[key][0]:
            best[key] = (rank, f)
    for key, (_, f) in sorted(best.items()):
        kind = "god" if key in GODS else "creature"
        c = {**DEFAULTS[kind], **crops.get(key, {})}
        with Image.open(f) as im:
            im = im.convert("RGBA" if "A" in im.getbands() else "RGB")
            box = crop_box(im.size, c, ASPECT[kind])
            if not only or key in only:
                w = OUT_W[kind]
                im.crop(tuple(round(v) for v in box)).resize((w, round(w / ASPECT[kind])), Image.LANCZOS).save(
                    dst / f"{key}.png", optimize=True)
                save_full(im, dst / "full" / f"{key}.jpg")
            thumb = flat(im).resize((160, round(160 * im.height / im.width)))
            k = 160 / im.width
            ImageDraw.Draw(thumb).rectangle([v * k for v in box], outline=(255, 40, 40), width=2)
            cells.append((key, thumb, flat(Image.open(dst / f"{key}.png")).resize((144, round(144 / ASPECT[kind])))))
    # Planche-contact : source + cadre rouge, résultat, nom.
    cols, cw, chh = 4, 330, 250
    sheet = Image.new("RGB", (cols * cw, ((len(cells) + cols - 1) // cols) * chh), (30, 26, 24))
    d = ImageDraw.Draw(sheet)
    for i, (key, thumb, out) in enumerate(cells):
        x, y = (i % cols) * cw, (i // cols) * chh
        sheet.paste(thumb.crop((0, 0, 160, min(thumb.height, chh - 24))), (x + 4, y + 4))
        sheet.paste(out, (x + 172, y + 4))
        d.text((x + 172, y + 4 + out.height + 6), key, fill=(255, 255, 255))
    sheet.save(dst / "_contact.png")
    print(len(cells), "illustrations ->", dst, "(planche : _contact.png)")
    return 0


if __name__ == "__main__":
    root = Path(__file__).resolve().parent.parent
    cutouts = next((d for d in (root / "ressources" / "sans fond final", root / "ressources" / "sans_fond") if d.is_dir()), root / "ressources")
    sys.exit(main(cutouts, root / "client" / "assets" / "art", root / "tools" / "art_crops.json", set(sys.argv[1:])))

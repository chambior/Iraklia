"""Prepares the artwork: `ressources/sans fond final/` (else `sans_fond/`, else `ressources/`), files `<name>_x2[_corrected].png` -> `client/assets/art/<id>.png`.

Each image is cropped according to `tools/art_crops.json`: `{"id": {"x": 0.5, "y": 0.25, "zoom": 1.4}}`
(x, y: crop centre as a fraction of the image; zoom 1 = full width). Creatures come out
in 17:20 (track cards, tall since the turn order moved to the left), gods in 3:4 (portrait strips). With no entry, a default
crop is used. A contact sheet `client/assets/art/_contact.png` shows, for each image,
the source with its red frame and the result: tweak the JSON, rerun, look.

The output folder is ignored by git: the provenance of the artwork is not established.
The alpha channel of cut-out images is kept.

    py tools/prepare_art.py [id ...]     # no id: everything; with ids: only those images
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
ASPECT = {"god": 3 / 4, "creature": 17 / 20}  # output width / height
OUT_W = {"god": 360, "creature": 480}
DEFAULTS = {"god": {"x": 0.5, "y": 0.4, "zoom": 1.0}, "creature": {"x": 0.5, "y": 0.28, "zoom": 1.5}}


def square_box(alpha: Image.Image, margin: float = 0.04) -> tuple[int, int, int, int]:
    """Square centred on the centre of mass of the visible content (alpha channel), big enough to hold it all.

    The centre of mass gives the optical centre: a long crest or a tail does not shift the icon.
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
    """Helmet as two greyscale layers: the body, and the crest (the original's red pixels).

    The client draws the body as is and the crest multiplied by the player colour: the
    brightness (max channel) is kept, so dark lines stay dark.
    """
    import numpy as np

    with Image.open(path) as im:
        a = np.asarray(im.convert("RGBA"), dtype=np.float32)
    r, g, b, alpha = a[..., 0], a[..., 1], a[..., 2], a[..., 3]
    redness = (r - np.maximum(g, b)) / 255.0
    w = np.clip((redness - 0.3) / 0.15, 0.0, 1.0)  # 0 = body, 1 = crest (smooth transition)
    grey = 0.299 * r + 0.587 * g + 0.114 * b
    value = np.minimum(np.maximum(np.maximum(r, g), b) * 1.35, 255)  # brightened so the tint shows; crest: max value, otherwise the dark red would darken the tint
    body = np.stack([grey] * 3 + [alpha * (1 - w)], axis=-1)
    crest = np.stack([value] * 3 + [alpha * w], axis=-1)
    box = square_box(Image.fromarray(alpha.astype("uint8"), "L"))  # same crop for both layers
    for name, arr in (("icon_soldier_body", body), ("icon_soldier_crest", crest)):
        Image.fromarray(arr.clip(0, 255).astype("uint8"), "RGBA").crop(box).resize((256, 256), Image.LANCZOS).save(
            dst / f"{name}.png", optimize=True)


def split_ship(path: Path, dst: Path) -> None:
    """Trireme as two layers: the hull in colour, the sail (cream + red trim) in greyscale.

    The sail is detected as light and low-saturated; the yard's red trim is added. The client
    multiplies this layer by the player colour, like the helmet crest.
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
    """RGB preview: cut-out images are laid on a brown background like the track's."""
    im = im.convert("RGBA")
    bg = Image.new("RGBA", im.size, (52, 38, 30, 255))
    return Image.alpha_composite(bg, im).convert("RGB")


def crop_box(size: tuple[int, int], c: dict[str, float], aspect: float) -> tuple[float, float, float, float]:
    """Rectangle (left, top, right, bottom) in source pixels, clamped to the image."""
    w, h = size
    cw = w / max(c["zoom"], 1.0)
    ch = cw / aspect
    if ch > h:  # image too short for this crop: shrink it
        ch, cw = h, h * aspect
    left = min(max(c["x"] * w - cw / 2, 0), w - cw)
    top = min(max(c["y"] * h - ch / 2, 0), h - ch)
    return left, top, left + cw, top + ch


def rim_mask(img: "Image.Image", width: int = 9, feather: float = 3.0) -> "Image.Image":
    """Band of `width` px just inside the island outline, softened over `feather` px.

    The outline is the Sobel gradient of the alpha channel; the band runs from that edge inwards
    (erosion of the shape), then is blurred. Result: white, alpha = band. The client tints it
    with the player colour.
    """
    import numpy as np
    from PIL import ImageFilter

    # The land is the opaque part: the image has a semi-transparent foam halo around it, ignored.
    alpha = img.getchannel("A").point(lambda v: 255 if v >= 235 else 0)
    a = np.asarray(alpha.filter(ImageFilter.GaussianBlur(1.0)), dtype=np.float32) / 255.0
    pad = np.pad(a, 1, mode="edge")
    gx = (pad[:-2, 2:] + 2 * pad[1:-1, 2:] + pad[2:, 2:]) - (pad[:-2, :-2] + 2 * pad[1:-1, :-2] + pad[2:, :-2])
    gy = (pad[2:, :-2] + 2 * pad[2:, 1:-1] + pad[2:, 2:]) - (pad[:-2, :-2] + 2 * pad[:-2, 1:-1] + pad[:-2, 2:])
    edge = np.clip(np.hypot(gx, gy) / 4.0, 0.0, 1.0) * (a > 0.5)  # the edge line, inner side
    edge_img = Image.fromarray((edge * 255).astype("uint8"))
    band = edge_img.filter(ImageFilter.MaxFilter(2 * width + 1))  # thickens the line inwards
    inside = alpha.point(lambda v: 255 if v > 127 else 0)
    band = Image.fromarray(np.minimum(np.asarray(band), np.asarray(inside)))
    band = band.filter(ImageFilter.GaussianBlur(feather))
    out = Image.new("RGBA", img.size, (255, 255, 255, 0))
    out.putalpha(Image.fromarray(np.minimum(np.asarray(band), np.asarray(alpha))))
    return out


def make_busts(src: Path, dst: Path) -> None:
    """Head-and-torso shots of priests and philosophers (player aids under Zeus and Athena): `bust_<id>.png`.

    Top of the cut-out figure, centred on the head, in 5:6; the bottom fades out (alpha ramp over the
    bottom 42%) to blend into the track.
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
            bw, bh = int(h * 0.30), int(h * 0.36)  # head and shoulders: the upper half of the bust
            x0 = min(max(cx - bw // 2, 0), max(0, w - bw))
            bust = im.crop((x0, top, x0 + bw, top + bh)).resize((400, 480), Image.LANCZOS)
            a = np.asarray(bust.getchannel("A"), dtype=np.float32)
            fade = np.ones(a.shape[0], dtype=np.float32)
            start = int(a.shape[0] * 0.58)
            ramp = np.linspace(1.0, 0.0, a.shape[0] - start)
            fade[start:] = ramp * ramp * (3 - 2 * ramp)  # smoothstep: soft fade towards the bottom
            bust.putalpha(Image.fromarray((a * fade[:, None]).astype(np.uint8)))
            bust.save(dst / f"{out}.png", optimize=True)


def main(src: Path, dst: Path, crops_file: Path, only: set[str]) -> int:
    dst.mkdir(parents=True, exist_ok=True)
    if not only:
        extras(src, dst)
    return illustrations(src, dst, crops_file, only)


def extras(src: Path, dst: Path) -> None:
    """Icons, busts, buildings, islands and textures (only when preparing everything)."""
    # Icons (ressources/icones): soldier in greyscale (tinted later by the client), coin in colour.
    icons = (src.parent if src.name != "ressources" else src) / "icones"
    if (icons / "casque_corinthien_zimage.png").exists():
        split_helmet(icons / "casque_corinthien_zimage.png", dst)
    if (icons / "trireme_cote_zimage_seed1.png").exists():
        split_ship(icons / "trireme_cote_zimage_seed1.png", dst)
    # The 1.0.4 coin (retouched without the white rim on 14/12) has no source here: do not overwrite it with
    # the old coin, which is only used if art/ has none yet.
    if (icons / "piece_athena_zimage_seed2.png").exists() and not (dst / "icon_coin.png").exists():
        with Image.open(icons / "piece_athena_zimage_seed2.png") as im:
            im = im.convert("RGBA")
            im.crop(square_box(im.getchannel("A"))).resize((256, 256), Image.LANCZOS).save(dst / "icon_coin.png", optimize=True)
    # Priest / philosopher busts (reserve icons): top of the cut-out figure, cropped to a square.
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
    # Gold ingot: cornucopias (income) on the board.
    if (icons / "lingot_or_zimage_seed0.png").exists():
        with Image.open(icons / "lingot_or_zimage_seed0.png") as im:
            im = im.convert("RGBA")
            im.crop(square_box(im.getchannel("A"))).resize((256, 256), Image.LANCZOS).save(dst / "icon_ingot.png", optimize=True)
    # Buildings (ressources/icones): cropped to the drawing, centred in a 192 px square.
    for fr, out in (("port", "port"), ("forteresse", "fortress"), ("temple", "temple"),
                    ("universite", "university"), ("metropole", "metropolis")):
        hits = sorted(icons.glob(f"{fr}_*.png")) if icons.exists() else []
        if not hits:
            continue
        with Image.open(hits[0]) as im:
            im = im.convert("RGBA")
            box = im.getchannel("A").point(lambda v: 255 if v > 16 else 0).getbbox()
            im = im.crop(box)
            if out == "temple":  # roof (red tiles) and gilding turned purple: tells it apart from the university
                import numpy as np
                hsv = np.asarray(im.convert("RGB").convert("HSV")).copy()
                h, sat, val = hsv[..., 0].astype(int), hsv[..., 1], hsv[..., 2]
                warm = ((h <= 46) | (h >= 234)) & (sat > 90) & (val > 70)  # red, orange, gold
                hsv[..., 0] = np.where(warm, 196, hsv[..., 0])  # ~277°: purple
                hsv[..., 1] = np.where(warm, np.minimum(255, sat * 1.15), sat).astype("uint8")
                rgb = Image.fromarray(hsv, "HSV").convert("RGB")
                im = Image.merge("RGBA", (*rgb.split(), im.getchannel("A")))
            side = max(im.size)
            im = im.resize((round(im.width * 184 / side), round(im.height * 184 / side)), Image.LANCZOS)
            canvas = Image.new("RGBA", (192, 192), (0, 0, 0, 0))
            canvas.alpha_composite(im, ((192 - im.width) // 2, (192 - im.height) // 2))
            canvas.save(dst / f"building_{out}.png", optimize=True)
    # Whole islands (ressources/iles): one image per shape, halved in size; the client lays them,
    # rotated/flipped if needed, on islands of matching shape (shapes.json = hexes in radii).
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
                # Saturation raised (greens especially); the rim band is computed from alpha, so unchanged.
                from PIL import ImageEnhance
                rgb = ImageEnhance.Color(small.convert("RGB")).enhance(1.35)
                rgb = ImageEnhance.Contrast(rgb).enhance(1.05)
                small = Image.merge("RGBA", (*rgb.split(), small.getchannel("A")))
            small.save(out_dir / f"{key}.png", optimize=True)
            rim_mask(small).save(out_dir / f"{key}_rim.png", optimize=True)
            # Desaturated variant, laid half-opaque on islands with no owner.
            grey = ImageEnhance.Color(small.convert("RGB")).enhance(0.15)
            Image.merge("RGBA", (*grey.split(), small.getchannel("A"))).save(out_dir / f"{key}_gray.png", optimize=True)
            shapes.append({
                "file": f"islands/{key}.png", "radius": half,
                "origin": [sh["origin_px"][0] / 2, sh["origin_px"][1] / 2],
                # manifest hex (a, b) -> screen position in radii, relative to hex (0, 0)
                "tiles": [[0.8660254 * (a + b), 1.5 * (b - a)] for a, b in sh["tiles"]],
            })
        (dst / "islands.json").write_text(json.dumps(shapes), encoding="utf-8")
    cities(src if src.name == "ressources" else src.parent, dst)
    # Tileable terrain textures (ressources/textures): sea and land, scaled down to 512 px.
    for name, out in (("eau2_seed4", "terrain_sea"), ("olive_seed1", "terrain_land")):
        tex = src.parent / "textures" / f"{name}.png" if src.name != "ressources" else src / "textures" / f"{name}.png"
        if tex.exists():
            with Image.open(tex) as im:
                im.convert("RGB").resize((512, 512), Image.LANCZOS).save(dst / f"{out}.png", optimize=True)


def cities(res: Path, dst: Path) -> None:
    """Two-hex cities (ressources/cites, artwork session): one image per orientation of the pair,
    scaled to a third (hex radius 300 -> 100 px), and cities.json (key -> file, radius, centre of the 1st hex and
    of the 2nd, in pixels of the scaled image). The client picks the image from the screen vector between the hexes."""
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


# Waiting screen slideshow (before a game starts): the whole cut-out image, laid on that screen's dark
# background (FULL_BG, same as the client) and scaled to FULL_H high, as JPEG (light, no transparency).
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
    """God portraits and creature cards, cropped; contact sheet."""
    crops = json.loads(crops_file.read_text(encoding="utf-8")) if crops_file.exists() else {}
    cells: list[tuple[str, Image.Image, Image.Image]] = []
    # One source per image: the most retouched wins ("_final", final cut-out from the artwork
    # session, 1.0.7; then "_fixed", "_fixedborder", then "_nosun" without the sun halo,
    # then "_corrected", then the base version).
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
    # Contact sheet: source + red frame, result, name.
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

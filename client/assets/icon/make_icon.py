"""Iraklia icon, drawn procedurally with Pillow (no AI model, no third-party art).
Usage: python make_icon.py <outdir>"""
import sys, os
from PIL import Image, ImageDraw

S = 1024  # supersampled canvas
BLUE_D, BLUE_L = (16, 58, 122), (38, 110, 190)
WHITE, GOLD, SEA = (250, 248, 240), (244, 186, 52), (120, 190, 235)

def badge(detail=True):
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    # vertical gradient in a rounded square
    grad = Image.new("RGBA", (S, S))
    gd = ImageDraw.Draw(grad)
    for y in range(S):
        t = y / (S - 1)
        c = tuple(int(BLUE_L[i] * (1 - t) + BLUE_D[i] * t) for i in range(3))
        gd.line([(0, y), (S, y)], fill=c + (255,))
    mask = Image.new("L", (S, S), 0)
    m = 40
    ImageDraw.Draw(mask).rounded_rectangle([m, m, S - m, S - m], radius=200, fill=255)
    img.paste(grad, (0, 0), mask)
    d = ImageDraw.Draw(img)
    if detail:
        d.ellipse([600, 150, 840, 390], fill=GOLD)           # sun
    # sea band at the bottom (clipped to the badge)
    sea = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    sd = ImageDraw.Draw(sea)
    sd.rectangle([0, 800, S, S], fill=SEA + (255,))
    if detail:
        for x0 in range(-60, S, 180):
            sd.ellipse([x0, 770, x0 + 180, 830], fill=SEA + (255,))
    img.paste(sea, (0, 0), Image.composite(sea, Image.new("RGBA", (S, S)), mask).split()[3])
    # Doric column
    cx = S // 2
    d.rectangle([cx - 230, 190, cx + 230, 270], fill=WHITE)        # abacus
    d.polygon([(cx - 190, 270), (cx + 190, 270), (cx + 140, 330), (cx - 140, 330)], fill=WHITE)  # echinus
    d.polygon([(cx - 120, 330), (cx + 120, 330), (cx + 140, 760), (cx - 140, 760)], fill=WHITE)  # shaft
    d.rectangle([cx - 210, 760, cx + 210, 830], fill=WHITE)        # stylobate
    if detail:
        for off in (-62, 0, 62):                                   # flutes
            d.polygon([(cx + off - 14, 360), (cx + off + 14, 360),
                       (cx + off * 1.15 + 14, 730), (cx + off * 1.15 - 14, 730)], fill=(205, 215, 230))
    return img

def render(size):
    detail = size >= 48
    return badge(detail).resize((size, size), Image.LANCZOS)

out = sys.argv[1]
render(256).save(os.path.join(out, "iraklia_256.png"))
for s in (16, 24, 32, 48, 64, 128):
    render(s).save(os.path.join(out, f"iraklia_{s}.png"))
sizes = [16, 24, 32, 48, 64, 256]
big = render(256)
big.save(os.path.join(out, "iraklia.ico"), sizes=[(s, s) for s in sizes],
         append_images=[render(s) for s in sizes[:-1]])
# preview sheet: each size at 1x, plus 16/32 magnified x8/x4
sheet = Image.new("RGBA", (900, 420), (40, 40, 40, 255))
x = 10
for s in (16, 24, 32, 48, 64, 128, 256):
    sheet.alpha_composite(render(s), (x, 10)); x += s + 20
sheet.alpha_composite(render(16).resize((128, 128), Image.NEAREST), (10, 280))
sheet.alpha_composite(render(32).resize((128, 128), Image.NEAREST), (160, 280))
light = Image.new("RGBA", (300, 140), (235, 235, 235, 255))
light.alpha_composite(render(16), (10, 10)); light.alpha_composite(render(32), (40, 10)); light.alpha_composite(render(64), (90, 10))
sheet.alpha_composite(light, (320, 280))
sheet.save(os.path.join(out, "apercu_icone.png"))

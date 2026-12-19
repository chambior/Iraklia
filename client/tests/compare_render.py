"""Compare two PNG images (native SFML render and WebGL2 browser render) pixel by pixel.

Standard library only. Since the two renderers (Mesa under Xvfb, Chromium's SwiftShader) do not
rasterize edges and text exactly the same way, we measure:
  - the mean difference per channel (0..255);
  - the share of pixels with a channel differing by more than `--tol` (16 by default).
Exits with an error if either exceeds its threshold; optionally writes a difference image (`--diff`).

    python3 compare_render.py native.png web.png [--max-mean 1.0] [--max-share 0.01] [--diff d.png]
"""

from __future__ import annotations

import argparse
import struct
import sys
import zlib


def read_png(path: str) -> tuple[int, int, bytes]:
    """8-bit RGBA or RGB PNG, non-interlaced (what SFML and stb produce) -> (w, h, RGBA)."""
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path} : pas un PNG")
    pos, idat, width = 8, b"", 0
    height = depth = color = interlace = 0
    while pos < len(data):
        (length,) = struct.unpack(">I", data[pos : pos + 4])
        kind = data[pos + 4 : pos + 8]
        chunk = data[pos + 8 : pos + 8 + length]
        if kind == b"IHDR":
            width, height, depth, color, _, _, interlace = struct.unpack(">IIBBBBB", chunk)
        elif kind == b"IDAT":
            idat += chunk
        pos += 12 + length
    if depth != 8 or color not in (2, 6) or interlace:
        raise ValueError(f"{path} : format non pris en charge (profondeur {depth}, couleur {color})")
    bpp = 4 if color == 6 else 3
    raw = zlib.decompress(idat)
    stride = width * bpp
    out = bytearray(height * stride)
    prev = bytearray(stride)
    for y in range(height):
        f = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1 : (y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if f == 1:
                line[i] = (line[i] + a) & 255
            elif f == 2:
                line[i] = (line[i] + b) & 255
            elif f == 3:
                line[i] = (line[i] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        out[y * stride : (y + 1) * stride] = line
        prev = line
    if bpp == 3:
        rgba = bytearray(width * height * 4)
        for i in range(width * height):
            rgba[i * 4 : i * 4 + 3] = out[i * 3 : i * 3 + 3]
            rgba[i * 4 + 3] = 255
        out = rgba
    return width, height, bytes(out)


def write_png(path: str, width: int, height: int, rgba: bytes) -> None:
    raw = b"".join(b"\x00" + rgba[y * width * 4 : (y + 1) * width * 4] for y in range(height))

    def chunk(kind: bytes, payload: bytes) -> bytes:
        return struct.pack(">I", len(payload)) + kind + payload + struct.pack(">I", zlib.crc32(kind + payload))

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
    open(path, "wb").write(png + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("native")
    ap.add_argument("web")
    ap.add_argument("--tol", type=int, default=16)
    ap.add_argument("--max-mean", type=float, default=1.0)
    ap.add_argument("--max-share", type=float, default=0.01)
    ap.add_argument("--diff")
    args = ap.parse_args()
    w1, h1, a = read_png(args.native)
    w2, h2, b = read_png(args.web)
    if (w1, h1) != (w2, h2):
        print(f"tailles différentes : {w1}x{h1} et {w2}x{h2}")
        return 1
    total = 0
    bad = 0
    diff = bytearray(len(a))
    for i in range(0, len(a), 4):
        d = max(abs(a[i + k] - b[i + k]) for k in range(4))
        total += sum(abs(a[i + k] - b[i + k]) for k in range(4))
        if d > args.tol:
            bad += 1
            diff[i : i + 4] = b"\xff\x00\xff\xff"
        else:
            g = a[i] // 3
            diff[i : i + 4] = bytes((g, g, g, 255))
    pixels = w1 * h1
    mean = total / (pixels * 4)
    share = bad / pixels
    ok = mean <= args.max_mean and share <= args.max_share
    print(f"{w1}x{h1} : écart moyen {mean:.2f}/255, pixels différents (> {args.tol}) {share:.2%} -> {'OK' if ok else 'ÉCHEC'}")
    if args.diff:
        write_png(args.diff, w1, h1, bytes(diff))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())

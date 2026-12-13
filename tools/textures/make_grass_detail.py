"""Builds assets/textures/grass_detail.jpg, the turf detail of the pitch shader.

Source: "Grass 005" from ambientCG (https://ambientcg.com/a/Grass005),
Creative Commons CC0 1.0 Universal. Download the 1K-JPG package and pass the
folder that holds Grass005_1K-JPG_Color.jpg and Grass005_1K-JPG_Displacement.jpg.

Usage:
  python3 -I tools/textures/make_grass_detail.py --src <folder> --out assets/textures/grass_detail.jpg

The photo is not used as the pitch colour (the stadium and the weather decide
the greens and the mowing pattern). Only its small-scale structure is kept, as
three high-passed channels centred on 128 (mean = no change):
  R  blade brightness   (luminance / local mean - 1) * 1.25 + 0.5
  G  blade tint         (red/green ratio / local mean - 1) * 1.5 + 0.5
  B  blade height       (displacement - local mean) * 1.9 + 0.5
The local mean is a Gaussian blur (sigma 24 px, about 3 cm) that wraps around
the edges, so the result still tiles and has no patches larger than a few
centimetres that would repeat visibly across the pitch. The shader decodes the
channels with the inverse factors (src/render/Shaders.cpp, kPitchFs).
"""
import argparse
import os
import sys

import numpy as np
from PIL import Image

SIGMA = 24.0
SCALES = (1.25, 1.5, 1.9)


def wrap_blur(a, sigma):
    n_y, n_x = a.shape
    fy = np.fft.fftfreq(n_y)[:, None]
    fx = np.fft.fftfreq(n_x)[None, :]
    g = np.exp(-2.0 * np.pi ** 2 * sigma ** 2 * (fx ** 2 + fy ** 2))
    return np.real(np.fft.ifft2(np.fft.fft2(a) * g))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", required=True, help="folder with the Grass005 1K-JPG maps")
    ap.add_argument("--out", required=True)
    ap.add_argument("--size", type=int, default=1024)
    ap.add_argument("--quality", type=int, default=90)
    args = ap.parse_args()

    src = os.path.abspath(args.src)
    color = Image.open(os.path.join(src, "Grass005_1K-JPG_Color.jpg")).convert("RGB")
    disp = Image.open(os.path.join(src, "Grass005_1K-JPG_Displacement.jpg")).convert("L")
    if color.size != (args.size, args.size):
        color = color.resize((args.size, args.size), Image.LANCZOS)
        disp = disp.resize((args.size, args.size), Image.LANCZOS)
    c = np.asarray(color).astype(np.float64) / 255.0
    h = np.asarray(disp).astype(np.float64) / 255.0

    lum = 0.2126 * c[..., 0] + 0.7152 * c[..., 1] + 0.0722 * c[..., 2]
    bright = lum / np.maximum(wrap_blur(lum, SIGMA), 1e-4) - 1.0
    rg = c[..., 0] / np.maximum(c[..., 1], 1e-3)
    tint = rg / np.maximum(wrap_blur(rg, SIGMA), 1e-4) - 1.0
    height = h - wrap_blur(h, SIGMA)

    out = np.stack([0.5 + bright * SCALES[0], 0.5 + tint * SCALES[1], 0.5 + height * SCALES[2]], axis=-1)
    clipped = float(np.mean((out < 0.0) | (out > 1.0)))
    img = Image.fromarray(np.clip(np.round(out * 255.0), 0, 255).astype(np.uint8), "RGB")
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    img.save(args.out, "JPEG", quality=args.quality, subsampling=0)
    for i, name in enumerate(("brilho", "tom", "altura")):
        ch = out[..., i]
        print("%-7s media %.3f desvio %.3f" % (name, ch.mean(), ch.std()))
    print("valores cortados: %.2f%%" % (clipped * 100.0))
    print("gravado: %s (%d bytes)" % (args.out, os.path.getsize(args.out)))
    return 0


if __name__ == "__main__":
    sys.exit(main())

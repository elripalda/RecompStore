#!/usr/bin/env python3
"""RecompStore 2.7: the brand pictures, from the approved logo (three pieces) and the brand
gradient (#34f2e8 at the top, #377bb6 at the bottom).

  assets/brand/mark-arrow.png, mark-bowl.png, mark-leg.png  640x640, each piece where it sits in
      the whole mark, the gradient running over the whole mark (so the pieces line up when drawn
      on top of each other)
  assets/brand/mark.png        the whole mark, 640x640
  assets/brand/mark-glow.png   the mark blurred, 1024x1024, for the boot's glow
  assets/brand/logo-512.png    the app's icon: Ruben's, tools/ps5-art/icon-27.jpg
  sce_sys/icon0.png            the same, for the home screen
  assets/ui/cat-*.png          the four category icons (gradient), 256x256

usage: tools/make-brand-27.py <app dir> <folder with games.png emulators.png apps.png tools.png> [website logo-1024.png]
"""
import sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

TOP = np.array([0x34, 0xF2, 0xE8], float)
BOTTOM = np.array([0x37, 0x7B, 0xB6], float)

# The approved logo (RecompStore approved logo, 256 units), translate(4 -2) applied.
ARROW = [(40, 40), (88, 40), (88, 168), (116, 168), (64, 220), (12, 168), (40, 168)]
BOWL = [(104, 40), (172, 40), (216, 84), (216, 116), (180, 152), (104, 152), (104, 116), (164, 116),
        (180, 100), (180, 92), (164, 76), (104, 76)]
LEG = [(132, 168), (184, 168), (236, 220), (184, 220)]
PIECES = {'arrow': ARROW, 'bowl': BOWL, 'leg': LEG}
DX, DY = 4, -2
Y0, Y1 = 40 + DY, 220 + DY  # the gradient runs over the whole mark's height


def mask(polys, size, scale, ox, oy, ss=4):
    """Coverage of the polygons, drawn ss times bigger and brought down (smooth edges)."""
    big = Image.new('L', (size * ss, size * ss), 0)
    d = ImageDraw.Draw(big)
    for poly in polys:
        d.polygon([((x + DX) * scale * ss + ox * ss, (y + DY) * scale * ss + oy * ss) for x, y in poly], fill=255)
    return big.resize((size, size), Image.LANCZOS)


def gradient(size, scale, oy):
    y = (np.arange(size) + 0.5 - oy) / scale  # back in logo units
    t = np.clip((y - Y0) / (Y1 - Y0), 0, 1)[:, None, None]
    rgb = TOP * (1 - t) + BOTTOM * t
    return np.broadcast_to(rgb, (size, size, 3))


def mark_image(polys, size, scale, ox, oy):
    a = np.asarray(mask(polys, size, scale, ox, oy), float)
    rgb = gradient(size, scale, oy)
    out = np.dstack([rgb, a]).round().clip(0, 255).astype(np.uint8)
    return Image.fromarray(out, 'RGBA')


def main():
    app, cats = sys.argv[1], sys.argv[2]
    # The mark in a 640 box as before (2.5 px a unit), centred.
    S, sc = 640, 2.5
    ox, oy = S / 2 - 128 * sc, S / 2 - 128 * sc
    for name, poly in PIECES.items():
        mark_image([poly], S, sc, ox, oy).save(f'{app}/assets/brand/mark-{name}.png', optimize=True)
    whole = mark_image(list(PIECES.values()), S, sc, ox, oy)
    whole.save(f'{app}/assets/brand/mark.png', optimize=True)

    # The glow: the mark on a 1024 canvas, blurred twice (a tight halo and a wide one).
    G = 1024
    g = Image.new('RGBA', (G, G), (0, 0, 0, 0))
    g.paste(whole, ((G - S) // 2, (G - S) // 2), whole)
    a = np.asarray(g, float)
    soft = np.asarray(g.filter(ImageFilter.GaussianBlur(22)), float)
    wide = np.asarray(g.filter(ImageFilter.GaussianBlur(70)), float)
    alpha = np.clip(soft[..., 3] * 0.75 + wide[..., 3] * 0.9, 0, 255)
    col = np.zeros((G, G, 3))
    w = soft[..., 3:4] + wide[..., 3:4] + 1e-6
    col = (soft[..., :3] * soft[..., 3:4] + wide[..., :3] * wide[..., 3:4]) / w
    Image.fromarray(np.dstack([col, alpha]).round().clip(0, 255).astype(np.uint8), 'RGBA').save(
        f'{app}/assets/brand/mark-glow.png', optimize=True)

    # The icon: Ruben's own, tools/ps5-art/icon-27.jpg (512x512), as it is.
    icon = Image.open(f'{app}/tools/ps5-art/icon-27.jpg').convert('RGB')
    icon.save(f'{app}/assets/brand/logo-512.png', optimize=True)
    icon.save(f'{app}/sce_sys/icon0.png', optimize=True)
    if len(sys.argv) > 3:  # the website's 1024 one
        icon.resize((1024, 1024), Image.LANCZOS).save(sys.argv[3], optimize=True)
    cat_icons(app, cats)


def make_icon(N):
    yy, xx = np.mgrid[0:N, 0:N].astype(float) / N
    bg = np.zeros((N, N, 3)) + np.array([5, 9, 16], float)
    def glow(cx, cy, r, c, k):
        f = np.exp(-(((xx - cx) ** 2 + (yy - cy) ** 2) / r ** 2))[..., None]
        return f * np.array(c, float) * k
    bg += glow(0.25, 1.05, 0.55, BOTTOM, 0.55)
    bg += glow(0.80, 1.00, 0.50, TOP, 0.32)
    bg += glow(0.50, 0.55, 0.45, BOTTOM, 0.18)
    sc2 = 1.62 * N / 512  # the mark about 360px wide at 512
    o2 = N / 2 - 128 * sc2
    m = mark_image(list(PIECES.values()), N, sc2, o2, o2 + 4 * N / 512)
    halo = np.asarray(m.filter(ImageFilter.GaussianBlur(18 * N / 512)), float)
    ha = halo[..., 3:4] / 255 * 0.55
    bg = bg * (1 - ha) + halo[..., :3] * ha + bg * 0  # a soft light round the mark
    ma = np.asarray(m, float)
    k = ma[..., 3:4] / 255
    out = bg * (1 - k) + ma[..., :3] * k
    out += np.random.default_rng(3).uniform(-0.5, 0.5, out.shape)
    return Image.fromarray(out.round().clip(0, 255).astype(np.uint8), 'RGB')


def cat_icons(app, cats):
    # The categories: the gradient icons, fitted to 256 with a little room round them.
    for c in ('games', 'emulators', 'apps', 'tools'):
        im = Image.open(f'{cats}/{c}.png').convert('RGBA')
        bb = im.getchannel('A').getbbox()
        im = im.crop(bb)
        side = 232
        s = side / max(im.size)
        im = im.resize((max(1, round(im.width * s)), max(1, round(im.height * s))), Image.LANCZOS)
        out = Image.new('RGBA', (256, 256), (0, 0, 0, 0))
        out.paste(im, ((256 - im.width) // 2, (256 - im.height) // 2), im)
        out.save(f'{app}/assets/ui/cat-{c}.png', optimize=True)


if __name__ == '__main__':
    main()

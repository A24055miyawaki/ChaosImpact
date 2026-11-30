"""
デットボール合衆国の国旗 (2026-11-30, the user: the old one looked far too much like the American flag): an original design.
A crimson field; across its lower part a white band with gold edges, the arc of a thrown ball; over it a navy disc in a
gold ring with six gold studs (the President's six hands), holding a white dodgeball with its gold seam.
The same design, as a function of the cloth's (x, y) in 0..1 with its aspect, serves the hall's hanging banners
(make_hall_textures.py: T_Hall_Banner) and, written in HLSL, the opening's waving flag (Scripts/Opening/import_opening.py).
  python dettball_flag.py     -> T_Hall_Banner.png and flag_preview.png beside this file
"""
import math
import os

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))

RED = np.array([0.62, 0.05, 0.10])
RED_DARK = np.array([0.42, 0.03, 0.07])
NAVY = np.array([0.04, 0.07, 0.26])
WHITE = np.array([0.95, 0.94, 0.90])
GOLD = np.array([0.86, 0.63, 0.22])


def fbm(h, w, octaves=6, seed=0):
    """Tileable fractal noise in 0..1 (as make_hall_textures.py's, for the cloth's folds)."""
    r = np.random.default_rng(seed)
    out = np.zeros((h, w))
    amp, total = 1.0, 0.0
    for o in range(octaves):
        n = 4 * 2 ** o
        grid = r.random((n, n))
        big = np.tile(grid, (3, 3))
        im = Image.fromarray((big * 255).astype(np.uint8)).resize((w * 3, h * 3), Image.BICUBIC)
        out += np.asarray(im, dtype=np.float64)[h:2 * h, w:2 * w] / 255.0 * amp
        total += amp
        amp *= 0.5
    return out / total


def smooth_in(d, edge, soft):
    """1 inside (d < edge), 0 outside, a soft edge of width soft (anti-aliased)."""
    return np.clip((edge - d) / soft + 0.5, 0.0, 1.0)


def design(px, py, disc_at, disc_r, arc_center, arc_r, arc_w, soft):
    """The flag in plain colours at points (px, py) in the cloth's units (y down)."""
    h = py.max() if py.size else 1.0
    col = RED[None, None, :] * (1.0 - 0.35 * (py / max(h, 1e-6)))[..., None] + RED_DARK[None, None, :] * 0.35 * (py / max(h, 1e-6))[..., None]

    def put(mask, colour):
        nonlocal col
        col = col * (1.0 - mask[..., None]) + colour[None, None, :] * mask[..., None]

    # The ball's arc: a white band edged in gold.
    d = np.abs(np.hypot(px - arc_center[0], py - arc_center[1]) - arc_r)
    put(smooth_in(d, arc_w * 1.32, soft), GOLD)
    put(smooth_in(d, arc_w, soft), WHITE)
    # The disc: gold ring, navy inside.
    r = np.hypot(px - disc_at[0], py - disc_at[1])
    put(smooth_in(r, disc_r, soft), GOLD)
    put(smooth_in(r, disc_r * 0.88, soft), NAVY)
    # Six gold studs on the ring.
    a = np.arctan2(py - disc_at[1], px - disc_at[0])
    step = 2.0 * math.pi / 6.0
    na = np.round((a + math.pi / 2.0) / step) * step - math.pi / 2.0
    sx = disc_at[0] + np.cos(na) * disc_r * 0.94
    sy = disc_at[1] + np.sin(na) * disc_r * 0.94
    put(smooth_in(np.hypot(px - sx, py - sy), disc_r * 0.085, soft), np.array([1.0, 0.86, 0.45]))
    # The white ball with its seam.
    br = disc_r * 0.55
    put(smooth_in(r, br, soft), WHITE)
    # (The game's ball: one gold seam waving across it, not a crescent.)
    seam = np.abs(py - (disc_at[1] + br * 0.28 * np.sin((px - disc_at[0]) / br * 2.6)))
    put(smooth_in(seam, br * 0.06, soft) * smooth_in(r, br * 0.97, soft), GOLD)
    # A little shade on the ball's lower right, so it reads round.
    shade = np.clip((px - disc_at[0] + py - disc_at[1]) / (br * 2.0), 0.0, 1.0) * smooth_in(r, br, soft)
    col = col * (1.0 - 0.18 * shade[..., None])
    return col


def banner(w=512, h=1024, ss=3):
    """The hall's hanging banner: the flag upright over 90% of it, a gold fringe below."""
    W, H = w * ss, h * ss
    body = int(H * 0.9)
    y, x = np.mgrid[0:body, 0:W].astype(np.float64)
    px, py = x / W, y / W  # cloth units: width 1
    col = design(px, py, disc_at=(0.5, 0.42), disc_r=0.36, arc_center=(1.25, 2.15), arc_r=1.25, arc_w=0.07, soft=1.5 / W)
    img = np.zeros((H, W, 3))
    img[:body] = col
    # The fringe: a gold band and tassels (as before).
    img[body:body + int(18 * ss)] = GOLD * 0.95
    yy, xx = np.mgrid[body + int(18 * ss):H, 0:W]
    k = (xx % (W / 16)) / (W / 16)
    tip = (yy - (body + 18 * ss)) / max(H - 6 * ss - (body + 18 * ss), 1)
    tassel = np.abs(k - 0.5) * 2.0 < (1.0 - tip)
    img[body + int(18 * ss):][tassel] = GOLD * 0.88
    img[body + int(18 * ss):][~tassel] = np.array([0.94, 0.93, 0.91])
    return np.asarray(Image.fromarray((np.clip(img, 0, 1) * 255).astype(np.uint8)).resize((w, h), Image.LANCZOS), dtype=np.float64) / 255.0


def flag(w=800, h=500, ss=2):
    """The opening's waving flag (landscape), for a preview of what the HLSL draws."""
    W, H = w * ss, h * ss
    y, x = np.mgrid[0:H, 0:W].astype(np.float64)
    px, py = x / H, y / H  # cloth units: height 1
    col = design(px, py, disc_at=(0.62, 0.42), disc_r=0.3, arc_center=(1.0, 2.25), arc_r=1.6, arc_w=0.075, soft=1.5 / H)
    return np.asarray(Image.fromarray((np.clip(col, 0, 1) * 255).astype(np.uint8)).resize((w, h), Image.LANCZOS), dtype=np.float64) / 255.0


if __name__ == "__main__":
    b = banner()
    H, W = b.shape[:2]
    cloth = fbm(H, W, 5, 81)
    xx = np.mgrid[0:H, 0:W][1]
    folds = 0.88 + 0.12 * np.sin(xx / W * math.pi * 6 + cloth * 2)
    b = b * (folds * (0.9 + 0.15 * cloth))[..., None]
    Image.fromarray((np.clip(b, 0, 1) * 255).astype(np.uint8)).save(os.path.join(HERE, "T_Hall_Banner.png"))
    Image.fromarray((np.clip(flag(), 0, 1) * 255).astype(np.uint8)).save(os.path.join(HERE, "flag_preview.png"))
    print("wrote T_Hall_Banner.png, flag_preview.png")

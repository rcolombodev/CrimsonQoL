#!/usr/bin/env python3
"""
Generate clean high-definition RGBA PNG textures for CrimsonQoL cards and detail panels.
Uses 4x supersampling (LANCZOS downsample) for crisp anti-aliased edges and pure
white (#FFFFFF + alpha) overlays for dynamic D3D12 / ImGui tier color tinting.

Outputs in mod/assets/:
  - card_obsidian_bg.png     (512x640)
  - card_filigree_frame.png  (512x640, 156x156 corner zones for 9-slice)
  - card_shattered_glass.png (512x640, tempered glass web + frosted edge veil)
  - sigil_weapon.png          (384x384)
  - sigil_armor.png           (384x384)
  - wide_banner_filigree.png  (512x128, 42x42 corner zones for 9-slice)
  - btn_crimson_ornate.png    (320x96, full RGBA crimson hexagonal button with gold diamonds)
  - medallion_gold.png        (128x128, full RGBA obsidian + notched double gold ring)
  - thumb_frame_gold.png      (128x128, pure white + alpha square ornate thumbnail frame)
  - top_corner_filigree.png   (320x320, full RGBA antique gold L-shaped corner filigree)
  - top_diamond_emblem.png    (360x200, full RGBA obsidian-bronze diamond emblem with gold wings)
  - top_runes_chiseled.png    (760x110, full RGBA chiseled stone runic frieze)
  - top_btn_frame.png         (256x80, full RGBA chamfered obsidian plate + double gold frame)
"""

import bisect
import math
import os
from collections import deque
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS_DIR = os.path.join(ROOT, "mod", "assets")

SS = 4  # 4x supersampling


def _cubic_bezier(p0, p1, p2, p3, steps=48):
    pts = []
    for i in range(steps + 1):
        t = i / steps
        mt = 1.0 - t
        x = (mt**3) * p0[0] + 3 * (mt**2) * t * p1[0] + 3 * mt * (t**2) * p2[0] + (t**3) * p3[0]
        y = (mt**3) * p0[1] + 3 * (mt**2) * t * p1[1] + 3 * mt * (t**2) * p2[1] + (t**3) * p3[1]
        pts.append((x, y))
    return pts


def _draw_tapered_curve(draw: ImageDraw.ImageDraw, pts, w_start, w_mid, w_end, alpha=255):
    """Draw a smooth variable-width stroke along a polyline."""
    n = len(pts)
    if n < 2:
        return
    for i in range(n - 1):
        t = i / max(1, n - 2)
        if t < 0.5:
            u = t * 2.0
            w = w_start + (w_mid - w_start) * u
        else:
            u = (t - 0.5) * 2.0
            w = w_mid + (w_end - w_mid) * u
        r = max(0.5, w * 0.5)
        x0, y0 = pts[i]
        x1, y1 = pts[i + 1]
        draw.line([(x0, y0), (x1, y1)], fill=alpha, width=max(1, int(round(w))))
        draw.ellipse([x0 - r, y0 - r, x0 + r, y0 + r], fill=alpha)
    xf, yf = pts[-1]
    rf = max(0.5, w_end * 0.5)
    draw.ellipse([xf - rf, yf - rf, xf + rf, yf + rf], fill=alpha)


def _draw_teardrop(draw: ImageDraw.ImageDraw, tip, base, width, alpha=240):
    """Draw a pointed leaf/teardrop ornament from base toward tip."""
    bx, by = base
    tx, ty = tip
    dx, dy = tx - bx, ty - by
    length = math.hypot(dx, dy)
    if length < 1e-3:
        return
    nx, ny = -dy / length, dx / length
    mx, my = bx + dx * 0.42, by + dy * 0.42
    c1 = _cubic_bezier(
        (bx, by),
        (bx + dx * 0.15 + nx * width, by + dy * 0.15 + ny * width),
        (mx + nx * width * 0.65, my + ny * width * 0.65),
        (tx, ty),
        steps=20,
    )
    c2 = _cubic_bezier(
        (tx, ty),
        (mx - nx * width * 0.65, my - ny * width * 0.65),
        (bx + dx * 0.15 - nx * width, by + dy * 0.15 - ny * width),
        (bx, by),
        steps=20,
    )
    draw.polygon(c1 + c2, fill=alpha)


def _draw_diamond(draw: ImageDraw.ImageDraw, cx, cy, rx, ry, angle_rad=0.0, alpha=255):
    ca, sa = math.cos(angle_rad), math.sin(angle_rad)
    raw = [(0.0, -ry), (rx, 0.0), (0.0, ry), (-rx, 0.0)]
    pts = [(cx + x * ca - y * sa, cy + x * sa + y * ca) for x, y in raw]
    draw.polygon(pts, fill=alpha)


def _draw_acanthus_leaf(draw: ImageDraw.ImageDraw, base, tip, bulge_l, bulge_r, alpha=248):
    """Draw an asymmetric curved baroque acanthus leaf with filled body and pointed tip."""
    bx, by = base
    tx, ty = tip
    dx, dy = tx - bx, ty - by
    length = math.hypot(dx, dy)
    if length < 1e-3:
        return
    nx, ny = -dy / length, dx / length
    c1 = _cubic_bezier(
        (bx, by),
        (bx + dx * 0.22 + nx * bulge_l * 1.05, by + dy * 0.22 + ny * bulge_l * 1.05),
        (bx + dx * 0.64 + nx * bulge_l * 0.68, by + dy * 0.64 + ny * bulge_l * 0.68),
        (tx, ty),
        steps=22,
    )
    c2 = _cubic_bezier(
        (tx, ty),
        (bx + dx * 0.64 - nx * bulge_r * 0.68, by + dy * 0.64 - ny * bulge_r * 0.68),
        (bx + dx * 0.22 - nx * bulge_r * 1.05, by + dy * 0.22 - ny * bulge_r * 1.05),
        (bx, by),
        steps=22,
    )
    draw.polygon(c1 + c2, fill=alpha)


def _draw_thick_polygon(draw: ImageDraw.ImageDraw, pts, width: int, alpha: int):
    """Draw a closed polygon outline with clean rounded vertex joints."""
    n = len(pts)
    if n < 2:
        return
    r = max(0.5, width * 0.5)
    for i in range(n):
        p0 = pts[i]
        p1 = pts[(i + 1) % n]
        draw.line([p0, p1], fill=alpha, width=width)
        draw.ellipse([p0[0] - r, p0[1] - r, p0[0] + r, p0[1] + r], fill=alpha)


def _make_value_noise(h, w, gh, gw, rng):
    grid = rng.uniform(0.0, 1.0, size=(gh, gw)).astype(np.float32)
    img = Image.fromarray((grid * 255.0).astype(np.uint8), mode="L")
    up = img.resize((w, h), resample=Image.Resampling.BICUBIC)
    return np.asarray(up, dtype=np.float32) / 255.0


def generate_obsidian_bg():
    """512x640 engraved obsidian stone (#111318 base, #222630-#2D323E mineral grain/veins, edge-only vignette)."""
    w, h = 512, 640
    rng = np.random.default_rng(20261206)

    # Multi-octave fractal stone base (mottled mineral variation, zero closed contour loops)
    fbm_low = (
        0.44 * _make_value_noise(h, w, 5, 4, rng)
        + 0.32 * _make_value_noise(h, w, 11, 9, rng)
        + 0.24 * _make_value_noise(h, w, 24, 19, rng)
    )
    fbm_mid = (
        0.46 * _make_value_noise(h, w, 44, 36, rng)
        + 0.34 * _make_value_noise(h, w, 88, 72, rng)
        + 0.20 * _make_value_noise(h, w, 160, 128, rng)
    )
    fbm_hi = (
        0.55 * _make_value_noise(h, w, 240, 192, rng)
        + 0.45 * _make_value_noise(h, w, 384, 300, rng)
    )
    fbm = 0.40 * fbm_low + 0.38 * fbm_mid + 0.22 * fbm_hi
    fbm = (fbm - fbm.min()) / max(1e-6, fbm.max() - fbm.min())

    # Crisp engraved stone micro-granulation
    fine_grain = rng.normal(0.0, 1.0, size=(h, w)).astype(np.float32)
    fine_grain = np.clip(fine_grain, -2.5, 2.5) * 0.065

    # Directional sheared mineral strata (non-looping diagonal stone streaks)
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    warp_u = (_make_value_noise(h, w, 9, 7, rng) - 0.5) * 85.0
    warp_v = (_make_value_noise(h, w, 13, 10, rng) - 0.5) * 85.0
    u = np.clip((xx * 0.72 + yy * 0.52 + warp_u) / (w * 1.25), 0.0, 1.0)
    v = np.clip((-xx * 0.45 + yy * 0.78 + warp_v) / (h * 1.25), 0.0, 1.0)

    strata_src = _make_value_noise(128, 128, 36, 10, rng)
    su = np.clip((u * 127.0).astype(np.int32), 0, 127)
    sv = np.clip((v * 127.0).astype(np.int32), 0, 127)
    strata = strata_src[sv, su]
    strata_mask = np.clip((_make_value_noise(h, w, 8, 6, rng) - 0.25) * 1.6, 0.0, 1.0)
    mineral_veins = np.clip((strata - 0.58) / 0.42, 0.0, 1.0) ** 1.8 * strata_mask
    dark_fissures = np.clip((0.36 - strata) / 0.36, 0.0, 1.0) ** 2.2 * strata_mask

    # Mineral crystal flecks & engraved micro-pits
    fleck_rng = rng.uniform(0.0, 1.0, size=(h, w))
    flecks = np.where(fleck_rng > 0.990, (fleck_rng - 0.990) / 0.010, 0.0).astype(np.float32)
    pits = np.where(fleck_rng < 0.012, (0.012 - fleck_rng) / 0.012, 0.0).astype(np.float32)

    # Extreme-edge-only vignette (preserves full interior contrast so dark weapons pop)
    nx = (xx / (w - 1) - 0.5) * 2.0
    ny = (yy / (h - 1) - 0.5) * 2.0
    edge_box = np.maximum(np.abs(nx), np.abs(ny))
    t_edge = np.clip((edge_box - 0.80) / 0.20, 0.0, 1.0)
    edge_smooth = t_edge * t_edge * (3.0 - 2.0 * t_edge)
    vignette = 1.0 - 0.36 * edge_smooth

    # Base #111318 (17, 19, 24) rising cleanly into mineral veins/granulation #222630-#2D323E (34..45, 38..50, 48..62)
    stone_lift = (
        0.78
        + 1.38 * (fbm ** 1.28)
        + fine_grain * 1.25
        - 0.30 * dark_fissures
        + 0.88 * mineral_veins
        + 0.72 * flecks
        - 0.28 * pits
    )
    lum = np.clip(stone_lift * vignette, 0.58, 2.75)

    r = np.clip(17.0 * lum + 6.0 * mineral_veins + 10.0 * flecks, 10, 52).astype(np.uint8)
    g = np.clip(19.0 * lum + 7.0 * mineral_veins + 11.0 * flecks, 12, 58).astype(np.uint8)
    b = np.clip(24.0 * lum + 9.0 * mineral_veins + 14.0 * flecks, 15, 72).astype(np.uint8)
    a = np.full((h, w), 255, dtype=np.uint8)

    rgba = np.stack([r, g, b, a], axis=-1)
    out_path = os.path.join(ASSETS_DIR, "card_obsidian_bg.png")
    Image.fromarray(rgba, mode="RGBA").save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def _draw_corner_filigree_tl(draw: ImageDraw.ImageDraw, s: float):
    """
    Draw one top-left baroque/dark-fantasy corner ornament strictly inside [0, 156*s] x [0, 156*s]
    so 9-slice cutting at 156px never clips or stretches any corner arabesque.
    Outer rail: 5px centered at d1=3.5; 4px gap; Inner rail: 3px centered at d2=11.5.
    """
    d1 = 3.5 * s
    d2 = 11.5 * s

    # Bold outer corner curve (5px)
    outer_corner = _cubic_bezier(
        (d1, 30.0 * s), (d1, 8.5 * s), (8.5 * s, d1), (30.0 * s, d1), steps=28
    )
    _draw_tapered_curve(draw, outer_corner, 5.0 * s, 5.4 * s, 5.0 * s, alpha=255)

    # Corner jewel medallion at (18, 18) with pierced dark center
    _draw_diamond(draw, 18.5 * s, 18.5 * s, 9.5 * s, 9.5 * s, angle_rad=0.0, alpha=255)
    _draw_diamond(draw, 18.5 * s, 18.5 * s, 3.6 * s, 3.6 * s, angle_rad=0.0, alpha=35)

    # Sweeping inner baroque bracket arch bridging (d2, 74) -> (26, 26) -> (74, d2)
    arch = _cubic_bezier(
        (74.0 * s, d2),
        (44.0 * s, 16.0 * s),
        (16.0 * s, 44.0 * s),
        (d2, 74.0 * s),
        steps=44,
    )
    _draw_tapered_curve(draw, arch, 3.8 * s, 6.8 * s, 3.8 * s, alpha=255)

    # Secondary inner bracket rib
    arch2 = _cubic_bezier(
        (54.0 * s, 16.5 * s),
        (36.0 * s, 26.0 * s),
        (26.0 * s, 36.0 * s),
        (16.5 * s, 54.0 * s),
        steps=32,
    )
    _draw_tapered_curve(draw, arch2, 3.2 * s, 4.8 * s, 3.2 * s, alpha=235)

    # Central diagonal acanthus / fleur-de-lis fan pointing inward (<= 60, 60)
    _draw_acanthus_leaf(draw, (24.0 * s, 24.0 * s), (58.0 * s, 58.0 * s), 9.5 * s, 9.5 * s, alpha=252)
    _draw_acanthus_leaf(draw, (26.0 * s, 19.0 * s), (52.0 * s, 34.0 * s), 6.2 * s, 4.5 * s, alpha=242)
    _draw_acanthus_leaf(draw, (19.0 * s, 26.0 * s), (34.0 * s, 52.0 * s), 4.5 * s, 6.2 * s, alpha=242)
    _draw_diamond(draw, 33.0 * s, 33.0 * s, 4.2 * s, 4.2 * s, angle_rad=0.0, alpha=45)

    # Flanking counter-curling volutes bracketing the diagonal fan
    fan_curl_h = _cubic_bezier((34.0 * s, 26.0 * s), (48.0 * s, 46.0 * s), (62.0 * s, 44.0 * s), (56.0 * s, 32.0 * s), steps=28)
    _draw_tapered_curve(draw, fan_curl_h, 4.2 * s, 5.4 * s, 3.2 * s, alpha=248)
    fan_curl_v = _cubic_bezier((26.0 * s, 34.0 * s), (46.0 * s, 48.0 * s), (44.0 * s, 62.0 * s), (32.0 * s, 56.0 * s), steps=28)
    _draw_tapered_curve(draw, fan_curl_v, 4.2 * s, 5.4 * s, 3.2 * s, alpha=248)

    def draw_arm_scrolls(swap_xy: bool):
        def P(x, y):
            return (y * s, x * s) if swap_xy else (x * s, y * s)

        # Continuous 3px inner rail inside 156x156 corner meeting the straight rail seamlessly at 156
        draw.line([P(70.0, 11.5), P(156.0, 11.5)], fill=245, width=max(1, int(round(3.0 * s))))

        # Primary sweeping S-scroll (x: 32 -> 86, y: 12..46), 4.5px..7.5px stroke
        s1 = _cubic_bezier(P(32.0, 13.0), P(48.0, 44.0), P(72.0, 41.0), P(85.0, 12.5), steps=40)
        _draw_tapered_curve(draw, s1, 4.4 * s, 7.2 * s, 4.2 * s, alpha=255)

        # Deep spiral volute curling inside primary S-scroll
        c1 = _cubic_bezier(P(45.0, 29.0), P(58.0, 49.0), P(77.0, 44.0), P(68.0, 27.0), steps=32)
        _draw_tapered_curve(draw, c1, 4.4 * s, 5.6 * s, 3.4 * s, alpha=248)
        ex1, ey1 = P(66.5, 26.5)
        draw.ellipse([ex1 - 4.2 * s, ey1 - 4.2 * s, ex1 + 4.2 * s, ey1 + 4.2 * s], fill=252)

        # Filled acanthus leaves hugging primary scroll
        _draw_acanthus_leaf(draw, P(40.0, 23.0), P(64.0, 14.5), 5.8 * s, 4.0 * s, alpha=245)
        _draw_acanthus_leaf(draw, P(62.0, 36.0), P(86.0, 28.0), 4.2 * s, 5.5 * s, alpha=238)
        _draw_acanthus_leaf(draw, P(46.0, 35.0), P(32.0, 47.0), 4.5 * s, 3.8 * s, alpha=232)

        # Secondary interlocking S-scroll (x: 80 -> 124, y: 12..34), 4.2px..6.2px stroke
        s2 = _cubic_bezier(P(80.0, 13.0), P(93.0, 34.0), P(111.0, 31.5), P(123.0, 12.5), steps=36)
        _draw_tapered_curve(draw, s2, 4.2 * s, 6.2 * s, 3.8 * s, alpha=250)

        # Inner volute curl inside s2
        c2 = _cubic_bezier(P(92.0, 23.0), P(101.0, 35.5), P(114.0, 32.0), P(107.0, 20.5), steps=28)
        _draw_tapered_curve(draw, c2, 3.8 * s, 4.6 * s, 3.0 * s, alpha=240)
        ex2, ey2 = P(106.0, 20.0)
        draw.ellipse([ex2 - 3.2 * s, ey2 - 3.2 * s, ex2 + 3.2 * s, ey2 + 3.2 * s], fill=245)

        # Filled leaf along secondary scroll
        _draw_acanthus_leaf(draw, P(89.0, 19.0), P(108.0, 14.0), 4.6 * s, 3.2 * s, alpha=240)

        # Tertiary tapered scroll + lance finial (x: 118 -> 152, strictly inside 156x156)
        s3 = _cubic_bezier(P(118.0, 13.0), P(128.0, 25.0), P(140.0, 20.5), P(151.5, 12.0), steps=30)
        _draw_tapered_curve(draw, s3, 3.8 * s, 4.8 * s, 2.4 * s, alpha=245)
        _draw_acanthus_leaf(draw, P(125.0, 16.5), P(143.0, 13.5), 3.8 * s, 2.6 * s, alpha=235)

        # Bold diamond studs anchoring scroll junctions onto the inner rail
        _draw_diamond(draw, *P(84.5, 12.0), 4.8 * s, 4.8 * s, angle_rad=0.0, alpha=252)
        _draw_diamond(draw, *P(122.5, 12.0), 4.0 * s, 4.0 * s, angle_rad=0.0, alpha=248)

    draw_arm_scrolls(False)  # Top-left horizontal arm
    draw_arm_scrolls(True)   # Top-left vertical arm


def generate_filigree_frame():
    """512x640 transparent frame in pure white (#FFFFFF + alpha) with 156x156 9-slice corners."""
    w, h = 512, 640
    W, H = w * SS, h * SS
    mask = Image.new("L", (W, H), 0)
    draw = ImageDraw.Draw(mask)

    # 5px outer line, 4px gap, 3px inner line; 156x156 corner zones
    c_px = 156 * SS
    d1 = 3.5 * SS
    d2 = 11.5 * SS
    w1 = int(round(5.0 * SS))
    w2 = int(round(3.0 * SS))

    # Top & bottom straight rails
    draw.line([(28 * SS, d1), (W - 28 * SS, d1)], fill=255, width=w1)
    draw.line([(28 * SS, H - d1), (W - 28 * SS, H - d1)], fill=255, width=w1)
    draw.line([(c_px - 10 * SS, d2), (W - c_px + 10 * SS, d2)], fill=245, width=w2)
    draw.line([(c_px - 10 * SS, H - d2), (W - c_px + 10 * SS, H - d2)], fill=245, width=w2)

    # Left & right straight rails
    draw.line([(d1, 28 * SS), (d1, H - 28 * SS)], fill=255, width=w1)
    draw.line([(W - d1, 28 * SS), (W - d1, H - 28 * SS)], fill=255, width=w1)
    draw.line([(d2, c_px - 10 * SS), (d2, H - c_px + 10 * SS)], fill=245, width=w2)
    draw.line([(W - d2, c_px - 10 * SS), (W - d2, H - c_px + 10 * SS)], fill=245, width=w2)

    # Draw single corner ornament at 4x in a (c_px x c_px) tile and stamp mirrored into all 4 corners
    corner_tile = Image.new("L", (c_px, c_px), 0)
    cdraw = ImageDraw.Draw(corner_tile)
    _draw_corner_filigree_tl(cdraw, float(SS))

    # Composite corner_tile using max alpha so overlapping rail endpoints stay seamless
    def paste_max(dst: Image.Image, src: Image.Image, box):
        region = dst.crop(box)
        arr_d = np.asarray(region, dtype=np.uint8)
        arr_s = np.asarray(src, dtype=np.uint8)
        merged = Image.fromarray(np.maximum(arr_d, arr_s), mode="L")
        dst.paste(merged, box)

    paste_max(mask, corner_tile, (0, 0, c_px, c_px))
    paste_max(mask, corner_tile.transpose(Image.Transpose.FLIP_LEFT_RIGHT), (W - c_px, 0, W, c_px))
    paste_max(mask, corner_tile.transpose(Image.Transpose.FLIP_TOP_BOTTOM), (0, H - c_px, c_px, H))
    paste_max(
        mask,
        corner_tile.transpose(Image.Transpose.FLIP_LEFT_RIGHT).transpose(Image.Transpose.FLIP_TOP_BOTTOM),
        (W - c_px, H - c_px, W, H),
    )

    alpha_1x = mask.resize((w, h), resample=Image.Resampling.LANCZOS)
    a_arr = np.asarray(alpha_1x, dtype=np.uint8)
    white = np.full((h, w), 255, dtype=np.uint8)
    rgba = np.stack([white, white, white, a_arr], axis=-1)

    out_path = os.path.join(ASSETS_DIR, "card_filigree_frame.png")
    Image.fromarray(rgba, mode="RGBA").save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def _draw_runic_ring_base(draw: ImageDraw.ImageDraw, cx: float, cy: float, s: float):
    """Shared double outer concentric rings with radial ticks and inner runic glyph band."""
    r_outer = 172.0 * s   # ~90% of 384px
    r_mid = 160.0 * s
    r_band = 145.0 * s
    r_inner = 130.0 * s

    # Two outer concentric rings + inner runic boundary ring
    draw.ellipse([cx - r_outer, cy - r_outer, cx + r_outer, cy + r_outer], outline=250, width=max(1, int(round(4.5 * s))))
    draw.ellipse([cx - r_mid, cy - r_mid, cx + r_mid, cy + r_mid], outline=240, width=max(1, int(round(4.0 * s))))
    draw.ellipse([cx - r_inner, cy - r_inner, cx + r_inner, cy + r_inner], outline=235, width=max(1, int(round(4.0 * s))))

    # Small radial tick marks around the outer concentric rings (36 intervals)
    for i in range(36):
        ang = i * (2.0 * math.pi / 36.0)
        ca, sa = math.cos(ang), math.sin(ang)
        is_cardinal = (i % 9 == 0)
        is_major = (i % 3 == 0)
        r_a = r_mid + 1.0 * s
        r_b = r_outer + (10.0 * s if is_cardinal else (6.0 * s if is_major else 3.5 * s))
        draw.line(
            [(cx + ca * r_a, cy + sa * r_a), (cx + ca * r_b, cy + sa * r_b)],
            fill=245 if is_cardinal else (215 if is_major else 175),
            width=max(1, int(round((3.8 if is_cardinal else (2.6 if is_major else 2.0)) * s))),
        )
        if is_cardinal:
            _draw_diamond(
                draw,
                cx + ca * r_band,
                cy + sa * r_band,
                5.0 * s,
                7.2 * s,
                angle_rad=ang + math.pi * 0.5,
                alpha=248,
            )

    # 12 bold, legible geometric runic glyphs distributed around the inner runic band
    rune_patterns = [
        [(-0.35, -0.7), (-0.35, 0.7), (-0.35, -0.45), (0.35, -0.05), (-0.35, 0.35)],
        [(-0.3, -0.7), (0.3, 0.0), (-0.3, 0.7), (0.3, -0.7), (-0.3, 0.0), (0.3, 0.7)],
        [(0.0, -0.75), (0.0, 0.75), (-0.42, -0.25), (0.0, -0.75), (0.42, -0.25)],
        [(-0.38, -0.7), (-0.38, 0.7), (0.38, -0.7), (0.38, 0.7), (-0.38, 0.0), (0.38, 0.0)],
        [(-0.35, -0.7), (0.35, -0.7), (0.0, 0.0), (0.0, 0.75)],
        [(-0.35, -0.7), (0.35, -0.25), (-0.35, 0.25), (0.35, 0.7)],
    ]
    glyph_idx = 0
    for i in range(16):
        if i % 4 == 0:
            continue  # cardinal slots hold diamonds
        ang = i * (2.0 * math.pi / 16.0)
        ca, sa = math.cos(ang), math.sin(ang)
        gx, gy = cx + ca * r_band, cy + sa * r_band
        tx, ty = -sa, ca
        rx, ry = ca, sa
        scale_g = 9.8 * s
        pat = rune_patterns[glyph_idx % len(rune_patterns)]
        glyph_idx += 1
        lw = max(1, int(round(3.4 * s)))
        cap_r = lw * 0.46
        for k in range(len(pat) - 1):
            u0, v0 = pat[k]
            u1, v1 = pat[k + 1]
            if abs(u0 - u1) > 0.7 and abs(v0 - v1) > 1.0:
                continue
            p0 = (gx + tx * u0 * scale_g + rx * v0 * scale_g, gy + ty * u0 * scale_g + ry * v0 * scale_g)
            p1 = (gx + tx * u1 * scale_g + rx * v1 * scale_g, gy + ty * u1 * scale_g + ry * v1 * scale_g)
            draw.line([p0, p1], fill=245, width=lw)
            draw.ellipse([p0[0] - cap_r, p0[1] - cap_r, p0[0] + cap_r, p0[1] + cap_r], fill=245)
            draw.ellipse([p1[0] - cap_r, p1[1] - cap_r, p1[0] + cap_r, p1[1] + cap_r], fill=245)


def generate_sigil_weapon():
    """384x384 pure white + alpha double runic circle with interlaced hexagram and 6 sector emblems."""
    size = 384
    S = size * SS
    cx = cy = S * 0.5
    mask = Image.new("L", (S, S), 0)
    draw = ImageDraw.Draw(mask)
    s = float(SS)

    _draw_runic_ring_base(draw, cx, cy, s)

    r_star = 128.0 * s
    r_inner = 42.0 * s
    lw_main = max(1, int(round(5.4 * s)))
    lw_med = max(1, int(round(3.6 * s)))
    lw_fine = max(1, int(round(2.8 * s)))

    # Two interlaced equilateral triangles forming a 6-pointed star (hexagram)
    for rot_deg in (-90.0, 90.0):
        pts = []
        for k in range(3):
            a = math.radians(rot_deg + k * 120.0)
            pts.append((cx + math.cos(a) * r_star, cy + math.sin(a) * r_star))
        _draw_thick_polygon(draw, pts, lw_main, 250)

    # Small triangular/arcane emblems inscribed inside each of the 6 outer sectors
    r_sector = r_star * (2.0 / 3.0)
    r_emblem = r_star * 0.165
    for k in range(6):
        theta_deg = -90.0 + k * 60.0
        theta = math.radians(theta_deg)
        sx = cx + math.cos(theta) * r_sector
        sy = cy + math.sin(theta) * r_sector
        tri_pts = []
        for j in range(3):
            a = math.radians(theta_deg + j * 120.0)
            tri_pts.append((sx + math.cos(a) * r_emblem, sy + math.sin(a) * r_emblem))
        _draw_thick_polygon(draw, tri_pts, lw_fine, 232)
        draw.ellipse([sx - 3.2 * s, sy - 3.2 * s, sx + 3.2 * s, sy + 3.2 * s], fill=235)

    # Central arcane core rings & diamond
    draw.ellipse([cx - r_inner, cy - r_inner, cx + r_inner, cy + r_inner], outline=220, width=lw_med)
    draw.ellipse([cx - 20.0 * s, cy - 20.0 * s, cx + 20.0 * s, cy + 20.0 * s], outline=228, width=lw_fine)
    _draw_diamond(draw, cx, cy, 10.5 * s, 10.5 * s, alpha=235)


    alpha_1x = mask.resize((size, size), resample=Image.Resampling.LANCZOS)
    a_arr = np.asarray(alpha_1x, dtype=np.uint8)
    white = np.full((size, size), 255, dtype=np.uint8)
    rgba = np.stack([white, white, white, a_arr], axis=-1)

    out_path = os.path.join(ASSETS_DIR, "sigil_weapon.png")
    Image.fromarray(rgba, mode="RGBA").save(out_path, optimize=True)
    print(f"Generated {out_path} ({size}x{size})")


def _shield_contour(cx, cy, s, inset=0.0):
    """Build symmetric heater-shield polygon points centered around (cx, cy)."""
    k = s * (1.0 - inset)
    top_y = -88.0 * k
    sh_x = 80.0 * k
    sh_y = -64.0 * k
    bot_y = 98.0 * k

    top_l = _cubic_bezier(
        (cx - sh_x, cy + sh_y),
        (cx - 44 * k, cy + top_y + 9 * k),
        (cx - 17 * k, cy + top_y - 2 * k),
        (cx, cy + top_y - 8 * k),
        steps=18,
    )
    top_r = _cubic_bezier(
        (cx, cy + top_y - 8 * k),
        (cx + 17 * k, cy + top_y - 2 * k),
        (cx + 44 * k, cy + top_y + 9 * k),
        (cx + sh_x, cy + sh_y),
        steps=18,
    )
    side_r = _cubic_bezier(
        (cx + sh_x, cy + sh_y),
        (cx + 80 * k, cy + 6 * k),
        (cx + 52 * k, cy + 62 * k),
        (cx, cy + bot_y),
        steps=28,
    )
    side_l = _cubic_bezier(
        (cx, cy + bot_y),
        (cx - 52 * k, cy + 62 * k),
        (cx - 80 * k, cy + 6 * k),
        (cx - sh_x, cy + sh_y),
        steps=28,
    )
    return top_l + top_r[1:] + side_r[1:] + side_l[1:]


def generate_sigil_armor():
    """384x384 pure white + alpha double runic circle with thick inscribed heraldic shield crest."""
    size = 384
    S = size * SS
    cx = cy = S * 0.5
    mask = Image.new("L", (S, S), 0)
    draw = ImageDraw.Draw(mask)
    s = float(SS)

    _draw_runic_ring_base(draw, cx, cy, s)

    lw_main = max(1, int(round(5.0 * s)))
    lw_med = max(1, int(round(4.0 * s)))

    # Outer & inner heraldic shield silhouette (5px & 4px thick)
    outer_shield = _shield_contour(cx, cy, s, inset=0.0)
    inner_shield = _shield_contour(cx, cy, s, inset=0.13)
    _draw_thick_polygon(draw, outer_shield, lw_main, 248)
    _draw_thick_polygon(draw, inner_shield, lw_med, 215)

    # Internal heraldic cross / quartering lines & chevrons (4px thick)
    draw.line([(cx, cy - 82 * s), (cx, cy + 86 * s)], fill=200, width=lw_med)
    draw.line([(cx - 66 * s, cy - 16 * s), (cx + 66 * s, cy - 16 * s)], fill=200, width=lw_med)

    draw.line([(cx - 58 * s, cy - 34 * s), (cx, cy - 64 * s), (cx + 58 * s, cy - 34 * s)], fill=215, width=lw_med)
    draw.line([(cx - 52 * s, cy + 16 * s), (cx, cy + 54 * s), (cx + 52 * s, cy + 16 * s)], fill=215, width=lw_med)

    # Central boss / diamond emblem at shield heart
    draw.ellipse([cx - 24 * s, cy - 40 * s, cx + 24 * s, cy + 8 * s], outline=230, width=lw_med)
    _draw_diamond(draw, cx, cy - 16 * s, 14.0 * s, 18.0 * s, alpha=235)
    _draw_diamond(draw, cx, cy - 16 * s, 6.0 * s, 8.0 * s, alpha=75)

    # Flanking geometric wing accents connecting shield shoulders to middle runic ring
    for sign in (-1.0, 1.0):
        draw.line([(cx + sign * 80 * s, cy - 44 * s), (cx + sign * 120 * s, cy - 54 * s)], fill=200, width=lw_med)
        draw.line([(cx + sign * 80 * s, cy - 16 * s), (cx + sign * 128 * s, cy - 16 * s)], fill=210, width=lw_med)
        draw.line([(cx + sign * 72 * s, cy + 16 * s), (cx + sign * 118 * s, cy + 30 * s)], fill=200, width=lw_med)
        _draw_diamond(draw, cx + sign * 104 * s, cy - 16 * s, 5.0 * s, 5.0 * s, alpha=230)

    alpha_1x = mask.resize((size, size), resample=Image.Resampling.LANCZOS)
    a_arr = np.asarray(alpha_1x, dtype=np.uint8)
    white = np.full((size, size), 255, dtype=np.uint8)
    rgba = np.stack([white, white, white, a_arr], axis=-1)

    out_path = os.path.join(ASSETS_DIR, "sigil_armor.png")
    Image.fromarray(rgba, mode="RGBA").save(out_path, optimize=True)
    print(f"Generated {out_path} ({size}x{size})")


def generate_shattered_glass():
    """
    512x640 transparent tempered-glass shatter overlay at 4x supersampling:
      - Radial impact point slightly off-center (~46% X, ~48% Y)
      - 12 irregular main cracks radiating to card edges
      - Concentric rings of secondary fissures forming a tempered-glass web
      - Double-pass cracks (1px dark micro-shadow + white #FFFFFF refraction stroke)
      - Soft translucent frosted gradient near the outer edges
    """
    w, h = 512, 640
    W, H = w * SS, h * SS
    s = float(SS)
    rng = np.random.default_rng(20261207)

    # Impact center (~46% X, ~48% Y)
    ix = W * 0.46
    iy = H * 0.48
    max_r = math.hypot(max(ix, W - ix), max(iy, H - iy)) * 1.04

    # 12 irregular main radial cracks (between 10 and 14)
    num_rays = 12
    base_angles = np.linspace(0.0, 2.0 * math.pi, num_rays, endpoint=False)
    ray_angles = sorted(
        (ang + rng.uniform(-0.14, 0.14)) % (2.0 * math.pi) for ang in base_angles
    )

    # Build jagged radial polylines from impact center to card boundary
    rays = []
    for ray_idx, base_ang in enumerate(ray_angles):
        pts = [(ix, iy)]
        r = 0.0
        ang = base_ang
        step_base = 22.0 * s
        while r < max_r:
            step = step_base * rng.uniform(0.75, 1.35)
            r += step
            # Slight angular jitter for natural glass fracture
            ang += rng.uniform(-0.075, 0.075)
            px = ix + math.cos(ang) * r
            py = iy + math.sin(ang) * r
            pts.append((px, py))
            if px < -20 * s or px > W + 20 * s or py < -20 * s or py > H + 20 * s:
                break
        rays.append(pts)

    def _point_along_ray(pts, target_r):
        for k in range(len(pts) - 1):
            x0, y0 = pts[k]
            x1, y1 = pts[k + 1]
            d0 = math.hypot(x0 - ix, y0 - iy)
            d1 = math.hypot(x1 - ix, y1 - iy)
            if d1 >= target_r:
                span = max(1e-5, d1 - d0)
                t = np.clip((target_r - d0) / span, 0.0, 1.0)
                return (x0 + (x1 - x0) * t, y0 + (y1 - y0) * t)
        return pts[-1]

    # Separate shadow & highlight layers for crisp double-pass refraction
    shadow_layer = Image.new("L", (W, H), 0)
    light_layer = Image.new("L", (W, H), 0)
    sdraw = ImageDraw.Draw(shadow_layer)
    ldraw = ImageDraw.Draw(light_layer)

    def _draw_double_pass_polyline(pts, width_px, light_alpha, shadow_alpha):
        if len(pts) < 2:
            return
        w_l = max(1, int(round(width_px * s)))
        w_s = max(1, int(round((width_px + 0.35) * s)))
        sh_off_x = 1.0 * s
        sh_off_y = 1.0 * s
        s_pts = [(x + sh_off_x, y + sh_off_y) for (x, y) in pts]
        for k in range(len(pts) - 1):
            sdraw.line([s_pts[k], s_pts[k + 1]], fill=shadow_alpha, width=w_s)
            ldraw.line([pts[k], pts[k + 1]], fill=light_alpha, width=w_l)

    # 1) Primary radial cracks (varied opacity & slight width taper)
    for ray_idx, pts in enumerate(rays):
        base_alpha = int(rng.integers(185, 245))
        for k in range(len(pts) - 1):
            dist_frac = min(1.0, math.hypot(pts[k][0] - ix, pts[k][1] - iy) / max_r)
            seg_w = max(0.85, 1.55 - 0.55 * dist_frac)
            seg_a = int(np.clip(base_alpha * (1.0 - 0.22 * dist_frac) + rng.integers(-18, 18), 115, 250))
            sh_a = int(np.clip(seg_a * 0.62, 70, 165))
            _draw_double_pass_polyline([pts[k], pts[k + 1]], seg_w, seg_a, sh_a)

    # 2) Concentric rings of secondary fissures interconnecting adjacent rays
    ring_radii = [44.0 * s, 92.0 * s, 148.0 * s, 212.0 * s, 286.0 * s]
    for ring_idx, r_nom in enumerate(ring_radii):
        for i in range(num_rays):
            # Leave occasional gaps in outer rings for organic tempered-glass look
            if ring_idx >= 2 and rng.random() < 0.16:
                continue
            r_a = r_nom * rng.uniform(0.88, 1.12)
            r_b = r_nom * rng.uniform(0.88, 1.12)
            p_start = _point_along_ray(rays[i], r_a)
            p_end = _point_along_ray(rays[(i + 1) % num_rays], r_b)

            # Subdivide into 3 slightly jagged segments bowing gently toward/away from center
            mid1 = (
                p_start[0] * 0.66 + p_end[0] * 0.34 + rng.uniform(-6.0, 6.0) * s,
                p_start[1] * 0.66 + p_end[1] * 0.34 + rng.uniform(-6.0, 6.0) * s,
            )
            mid2 = (
                p_start[0] * 0.34 + p_end[0] * 0.66 + rng.uniform(-6.0, 6.0) * s,
                p_start[1] * 0.34 + p_end[1] * 0.66 + rng.uniform(-6.0, 6.0) * s,
            )
            ring_pts = [p_start, mid1, mid2, p_end]
            ring_w = max(0.70, 1.10 - 0.08 * ring_idx)
            ring_a = int(rng.integers(120, 200) * (1.0 - 0.08 * ring_idx))
            _draw_double_pass_polyline(ring_pts, ring_w, ring_a, int(ring_a * 0.58))

            # Occasional short diagonal micro-splinter inside the cell
            if rng.random() < 0.45:
                sp_start = mid1 if rng.random() < 0.5 else mid2
                sp_ang = math.atan2(sp_start[1] - iy, sp_start[0] - ix) + rng.uniform(-0.85, 0.85)
                sp_len = rng.uniform(16.0, 38.0) * s
                sp_end = (sp_start[0] + math.cos(sp_ang) * sp_len, sp_start[1] + math.sin(sp_ang) * sp_len)
                _draw_double_pass_polyline([sp_start, sp_end], 0.70, int(rng.integers(90, 155)), 75)

    # Impact micro-starburst cluster at (ix, iy)
    for _ in range(7):
        ang = rng.uniform(0.0, 2.0 * math.pi)
        ln = rng.uniform(10.0, 24.0) * s
        _draw_double_pass_polyline(
            [(ix, iy), (ix + math.cos(ang) * ln, iy + math.sin(ang) * ln)],
            0.90,
            int(rng.integers(165, 230)),
            120,
        )

    # Downsample shadow and highlight masks to 512x640
    sh_1x = np.asarray(shadow_layer.resize((w, h), resample=Image.Resampling.LANCZOS), dtype=np.float32) / 255.0
    lt_1x = np.asarray(light_layer.resize((w, h), resample=Image.Resampling.LANCZOS), dtype=np.float32) / 255.0

    # Soft translucent frosted gradient at the outer edges of the card
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    nx = (xx / (w - 1) - 0.5) * 2.0
    ny = (yy / (h - 1) - 0.5) * 2.0
    edge_box = np.maximum(np.abs(nx), np.abs(ny))
    t_frost = np.clip((edge_box - 0.52) / 0.48, 0.0, 1.0)
    frost_smooth = t_frost * t_frost * (3.0 - 2.0 * t_frost)
    frost_alpha = 0.22 * frost_smooth

    # Composite: dark micro-shadow behind, crisp white refraction cracks + soft frosted edge veil in front
    # Using premultiplied-like straight RGBA blending:
    # Dark shadow color (12, 16, 22), Light/frost color (255, 255, 255)
    a_sh = np.clip(sh_1x, 0.0, 1.0)
    a_lt = np.clip(np.maximum(lt_1x, frost_alpha), 0.0, 1.0)

    # Porter-Duff "light over shadow"
    out_a = a_lt + a_sh * (1.0 - a_lt)
    safe_a = np.maximum(out_a, 1e-5)

    r = (255.0 * a_lt + 12.0 * a_sh * (1.0 - a_lt)) / safe_a
    g = (255.0 * a_lt + 16.0 * a_sh * (1.0 - a_lt)) / safe_a
    b = (255.0 * a_lt + 22.0 * a_sh * (1.0 - a_lt)) / safe_a

    rgba = np.stack([
        np.where(out_a > 1e-4, np.clip(r, 0, 255), 0).astype(np.uint8),
        np.where(out_a > 1e-4, np.clip(g, 0, 255), 0).astype(np.uint8),
        np.where(out_a > 1e-4, np.clip(b, 0, 255), 0).astype(np.uint8),
        np.clip(out_a * 255.0, 0, 255).astype(np.uint8),
    ], axis=-1)

    out_path = os.path.join(ASSETS_DIR, "card_shattered_glass.png")
    Image.fromarray(rgba, mode="RGBA").save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def _draw_wide_corner_tl(draw: ImageDraw.ImageDraw, s: float):
    """
    Draw one top-left delicate filigree corner strictly inside [0, 42*s] x [0, 42*s]
    for wide_banner_filigree.png (512x128).
    Outer rail: 3px centered at d1=2.0; inner rail: 2px centered at d2=7.5.
    """
    d1 = 2.0 * s
    d2 = 7.5 * s

    # Outer corner curve (3px)
    outer_corner = _cubic_bezier(
        (d1, 13.0 * s), (d1, 4.0 * s), (4.0 * s, d1), (13.0 * s, d1), steps=20
    )
    _draw_tapered_curve(draw, outer_corner, 3.0 * s, 3.2 * s, 3.0 * s, alpha=255)

    # Small corner jewel diamond at (7.5, 7.5) with pierced center
    _draw_diamond(draw, 7.5 * s, 7.5 * s, 3.8 * s, 3.8 * s, angle_rad=0.0, alpha=255)
    _draw_diamond(draw, 7.5 * s, 7.5 * s, 1.4 * s, 1.4 * s, angle_rad=0.0, alpha=35)

    # Delicate inner corner bracket arch bridging (22, d2) -> (10, 10) -> (d2, 22)
    arch = _cubic_bezier(
        (22.0 * s, d2),
        (13.5 * s, 9.5 * s),
        (9.5 * s, 13.5 * s),
        (d2, 22.0 * s),
        steps=28,
    )
    _draw_tapered_curve(draw, arch, 2.0 * s, 3.0 * s, 2.0 * s, alpha=248)

    # Tiny inward acanthus point inside the corner (<= 19, 19)
    _draw_acanthus_leaf(draw, (9.5 * s, 9.5 * s), (19.0 * s, 19.0 * s), 3.2 * s, 3.2 * s, alpha=242)

    def draw_arm(swap_xy: bool):
        def P(x, y):
            return (y * s, x * s) if swap_xy else (x * s, y * s)

        # Continuous 2px inner rail meeting the straight rail seamlessly at 42
        draw.line([P(20.0, 7.5), P(42.0, 7.5)], fill=242, width=max(1, int(round(2.0 * s))))

        # Compact sweeping S-scroll along the rail (x: 13 -> 30, y: 7.5..18)
        s1 = _cubic_bezier(P(13.0, 8.0), P(17.5, 17.5), P(24.5, 16.5), P(29.5, 7.8), steps=28)
        _draw_tapered_curve(draw, s1, 2.0 * s, 3.1 * s, 2.0 * s, alpha=250)

        # Inner volute curl inside S-scroll
        c1 = _cubic_bezier(P(17.5, 12.5), P(21.0, 18.0), P(26.5, 16.5), P(24.5, 11.8), steps=20)
        _draw_tapered_curve(draw, c1, 1.8 * s, 2.3 * s, 1.4 * s, alpha=240)
        ex, ey = P(24.0, 11.6)
        draw.ellipse([ex - 1.5 * s, ey - 1.5 * s, ex + 1.5 * s, ey + 1.5 * s], fill=246)

        # Small acanthus leaf hugging scroll
        _draw_acanthus_leaf(draw, P(16.0, 10.5), P(24.0, 8.2), 2.3 * s, 1.6 * s, alpha=236)

        # Tertiary tapered lance finial (x: 29 -> 40.5, strictly inside 42x42)
        s2 = _cubic_bezier(P(29.0, 8.0), P(32.5, 13.0), P(36.5, 10.5), P(40.5, 7.6), steps=20)
        _draw_tapered_curve(draw, s2, 1.8 * s, 2.2 * s, 1.2 * s, alpha=238)

        # Tiny diamond stud anchoring scroll junction on inner rail
        _draw_diamond(draw, *P(29.5, 7.5), 2.1 * s, 2.1 * s, angle_rad=0.0, alpha=248)

    draw_arm(False)
    draw_arm(True)


def generate_wide_banner_filigree():
    """512x128 pure white (#FFFFFF + alpha) double thin frame with 42x42 9-slice corners."""
    w, h = 512, 128
    W, H = w * SS, h * SS
    mask = Image.new("L", (W, H), 0)
    draw = ImageDraw.Draw(mask)

    c_px = 42 * SS
    d1 = 2.0 * SS
    d2 = 7.5 * SS
    w1 = max(1, int(round(3.0 * SS)))
    w2 = max(1, int(round(2.0 * SS)))

    # Top & bottom straight rails
    draw.line([(12 * SS, d1), (W - 12 * SS, d1)], fill=255, width=w1)
    draw.line([(12 * SS, H - d1), (W - 12 * SS, H - d1)], fill=255, width=w1)
    draw.line([(c_px - 2 * SS, d2), (W - c_px + 2 * SS, d2)], fill=242, width=w2)
    draw.line([(c_px - 2 * SS, H - d2), (W - c_px + 2 * SS, H - d2)], fill=242, width=w2)

    # Left & right straight rails
    draw.line([(d1, 12 * SS), (d1, H - 12 * SS)], fill=255, width=w1)
    draw.line([(W - d1, 12 * SS), (W - d1, H - 12 * SS)], fill=255, width=w1)
    draw.line([(d2, c_px - 2 * SS), (d2, H - c_px + 2 * SS)], fill=242, width=w2)
    draw.line([(W - d2, c_px - 2 * SS), (W - d2, H - c_px + 2 * SS)], fill=242, width=w2)

    corner_tile = Image.new("L", (c_px, c_px), 0)
    cdraw = ImageDraw.Draw(corner_tile)
    _draw_wide_corner_tl(cdraw, float(SS))

    def paste_max(dst: Image.Image, src: Image.Image, box):
        region = dst.crop(box)
        arr_d = np.asarray(region, dtype=np.uint8)
        arr_s = np.asarray(src, dtype=np.uint8)
        dst.paste(Image.fromarray(np.maximum(arr_d, arr_s), mode="L"), box)

    paste_max(mask, corner_tile, (0, 0, c_px, c_px))
    paste_max(mask, corner_tile.transpose(Image.Transpose.FLIP_LEFT_RIGHT), (W - c_px, 0, W, c_px))
    paste_max(mask, corner_tile.transpose(Image.Transpose.FLIP_TOP_BOTTOM), (0, H - c_px, c_px, H))
    paste_max(
        mask,
        corner_tile.transpose(Image.Transpose.FLIP_LEFT_RIGHT).transpose(Image.Transpose.FLIP_TOP_BOTTOM),
        (W - c_px, H - c_px, W, H),
    )

    alpha_1x = mask.resize((w, h), resample=Image.Resampling.LANCZOS)
    a_arr = np.asarray(alpha_1x, dtype=np.uint8)
    white = np.full((h, w), 255, dtype=np.uint8)
    rgba = np.stack([white, white, white, a_arr], axis=-1)

    out_path = os.path.join(ASSETS_DIR, "wide_banner_filigree.png")
    Image.fromarray(rgba, mode="RGBA").save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def generate_btn_crimson_ornate():
    """
    320x96 full RGBA ornate crimson hexagonal button:
      - Pointed < and > ends inside fixed 48px left/right zones (48..272 is flat horizontal center)
      - Sculpted gold diamonds at both pointed tips
      - Deep crimson vertical gradient (#6E1B20 -> #380C10) with subtle upper specular sheen
      - Double metallic gold border (#D6B46C and #7D612D)
    """
    w, h = 320, 96
    W, H = w * SS, h * SS
    s = float(SS)

    # Outer hexagon contour strictly inside [0, 320] x [0, 96], with flat horizontal edges in [48, 272]
    tip_l = 6.0 * s
    tip_r = (w - 6.0) * s
    sh_l = 48.0 * s
    sh_r = (w - 48.0) * s
    top_y = 10.0 * s
    bot_y = (h - 10.0) * s
    cy = H * 0.5

    outer_pts = [
        (tip_l, cy),
        (sh_l, top_y),
        (sh_r, top_y),
        (tip_r, cy),
        (sh_r, bot_y),
        (sh_l, bot_y),
    ]

    # Inner bevel contour (inset uniformly along vertical edges & tips so [48..272] remains flat)
    ins_y = 6.8 * s
    ins_x = 11.5 * s
    inner_pts = [
        (tip_l + ins_x, cy),
        (sh_l, top_y + ins_y),
        (sh_r, top_y + ins_y),
        (tip_r - ins_x, cy),
        (sh_r, bot_y - ins_y),
        (sh_l, bot_y - ins_y),
    ]

    # Build polygon masks at 4x
    fill_mask = Image.new("L", (W, H), 0)
    ImageDraw.Draw(fill_mask).polygon(outer_pts, fill=255)
    fill_arr = np.asarray(fill_mask, dtype=np.float32) / 255.0

    # Soft outer drop shadow mask
    shadow_mask = Image.new("L", (W, H), 0)
    sh_pts = [(x, y + 2.5 * s) for (x, y) in outer_pts]
    ImageDraw.Draw(shadow_mask).polygon(sh_pts, fill=210)
    shadow_mask = shadow_mask.filter(ImageFilter.GaussianBlur(radius=3.5 * s))
    sh_arr = np.asarray(shadow_mask, dtype=np.float32) / 255.0 * 0.65

    # Vertical crimson gradient #6E1B20 (110, 27, 32) -> #380C10 (56, 12, 16)
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    t_y = np.clip((yy - top_y) / max(1.0, bot_y - top_y), 0.0, 1.0)
    # Subtle horizontal depth (slightly richer in center, deeper near tips)
    t_x = np.abs(xx / (W - 1) - 0.5) * 2.0
    edge_dim = 1.0 - 0.14 * (t_x ** 2.2)

    r_grad = (110.0 * (1.0 - t_y) + 56.0 * t_y) * edge_dim
    g_grad = (27.0 * (1.0 - t_y) + 12.0 * t_y) * edge_dim
    b_grad = (32.0 * (1.0 - t_y) + 16.0 * t_y) * edge_dim

    # Subtle specular sheen across upper half (peaking around t_y ~ 0.14..0.38)
    sheen_band = np.exp(-((t_y - 0.20) / 0.18) ** 2) * (1.0 - np.clip((t_y - 0.50) * 4.0, 0.0, 1.0))
    sheen_x = 1.0 - 0.25 * (t_x ** 2)
    sheen = sheen_band * sheen_x * 26.0

    r_fill = np.clip(r_grad + sheen * 1.10, 0, 255)
    g_fill = np.clip(g_grad + sheen * 0.65, 0, 255)
    b_fill = np.clip(b_grad + sheen * 0.60, 0, 255)

    canvas = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    # Composite shadow underneath
    sh_rgba = np.zeros((H, W, 4), dtype=np.uint8)
    sh_rgba[..., 0] = 6
    sh_rgba[..., 1] = 5
    sh_rgba[..., 2] = 7
    sh_rgba[..., 3] = np.clip(sh_arr * 255.0, 0, 255).astype(np.uint8)
    canvas = Image.alpha_composite(canvas, Image.fromarray(sh_rgba, mode="RGBA"))

    # Composite crimson gradient body
    body_rgba = np.stack([
        r_fill.astype(np.uint8),
        g_fill.astype(np.uint8),
        b_fill.astype(np.uint8),
        np.clip(fill_arr * 255.0, 0, 255).astype(np.uint8),
    ], axis=-1)
    canvas = Image.alpha_composite(canvas, Image.fromarray(body_rgba, mode="RGBA"))

    # Overlay double metallic gold border + top specular rim + corner gold diamonds
    overlay = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    odraw = ImageDraw.Draw(overlay)

    def draw_poly_rgba(pts, width_px, col):
        lw = max(1, int(round(width_px)))
        rr = lw * 0.45
        for i in range(len(pts)):
            p0 = pts[i]
            p1 = pts[(i + 1) % len(pts)]
            odraw.line([p0, p1], fill=col, width=lw)
            odraw.ellipse([p0[0] - rr, p0[1] - rr, p0[0] + rr, p0[1] + rr], fill=col)

    # Subtle dark inner bevel groove just inside outer gold border
    groove_pts = [
        (tip_l + 6.5 * s, cy),
        (sh_l, top_y + 3.8 * s),
        (sh_r, top_y + 3.8 * s),
        (tip_r - 6.5 * s, cy),
        (sh_r, bot_y - 3.8 * s),
        (sh_l, bot_y - 3.8 * s),
    ]
    draw_poly_rgba(groove_pts, 2.4 * s, (26, 10, 12, 225))

    # Inner antique gold border (#7D612D, slightly brighter along top)
    draw_poly_rgba(inner_pts, 2.2 * s, (125, 97, 45, 220))
    odraw.line([(sh_l, top_y + ins_y), (sh_r, top_y + ins_y)], fill=(176, 142, 76, 220), width=max(1, int(round(2.0 * s))))

    # Outer metallic gold border (#D6B46C with darker dark-bronze outline + bright upper highlight)
    draw_poly_rgba(outer_pts, 5.2 * s, (42, 30, 14, 240))
    draw_poly_rgba(outer_pts, 3.6 * s, (214, 180, 108, 255))
    # Subtle bright specular crest on upper edges
    odraw.line([(tip_l, cy), (sh_l, top_y)], fill=(236, 206, 140, 210), width=max(1, int(round(1.6 * s))))
    odraw.line([(sh_l, top_y), (sh_r, top_y)], fill=(236, 206, 140, 220), width=max(1, int(round(1.6 * s))))
    odraw.line([(sh_r, top_y), (tip_r, cy)], fill=(236, 206, 140, 210), width=max(1, int(round(1.6 * s))))

    # Sculpted gold diamonds at both pointed tips (strictly inside 48px left/right zones)
    for is_right in (False, True):
        dx = (w - 22.0) * s if is_right else 22.0 * s
        tip_x = tip_r if is_right else tip_l
        # Small horizontal filigree stem connecting outer tip to diamond
        odraw.line([(tip_x, cy), (dx, cy)], fill=(214, 180, 108, 245), width=max(1, int(round(2.8 * s))))

        # Aspect-compensated diamond (9px x 17px in 320x96 -> ~1:1 on 24px-high screen button)
        rx = 9.5 * s
        ry = 17.5 * s
        # Dark bronze bezel behind diamond
        b_rx, b_ry = rx + 2.4 * s, ry + 3.2 * s
        odraw.polygon([(dx, cy - b_ry), (dx + b_rx, cy), (dx, cy + b_ry), (dx - b_rx, cy)], fill=(36, 24, 10, 245))
        # 4 beveled metallic facets
        top_pt = (dx, cy - ry)
        rgt_pt = (dx + rx, cy)
        bot_pt = (dx, cy + ry)
        lft_pt = (dx - rx, cy)
        ctr_pt = (dx, cy)
        odraw.polygon([top_pt, ctr_pt, lft_pt], fill=(244, 222, 166, 255))  # bright top-left highlight
        odraw.polygon([top_pt, rgt_pt, ctr_pt], fill=(214, 180, 108, 255))  # mid-light top-right
        odraw.polygon([lft_pt, ctr_pt, bot_pt], fill=(168, 134, 68, 255))   # mid-dark bottom-left
        odraw.polygon([ctr_pt, rgt_pt, bot_pt], fill=(125, 97, 45, 255))    # shadow bottom-right
        # Crisp center gold pinpoint
        odraw.polygon([(dx, cy - ry * 0.36), (dx + rx * 0.36, cy), (dx, cy + ry * 0.36), (dx - rx * 0.36, cy)],
                      fill=(252, 238, 198, 240))

    canvas = Image.alpha_composite(canvas, overlay)
    out_1x = canvas.resize((w, h), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, "btn_crimson_ornate.png")
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def generate_medallion_gold():
    """
    128x128 full RGBA circular percentage medallion:
      - Dark obsidian circular core (#0D0F14) with soft radial inner shadow
      - Double gold ring (#C8A86B) with ornamental notches and filigree around circumference
    """
    size = 128
    S = size * SS
    s = float(SS)
    cx = cy = S * 0.5

    yy, xx = np.mgrid[0:S, 0:S].astype(np.float32)
    dx = xx - cx
    dy = yy - cy
    dist = np.sqrt(dx * dx + dy * dy)
    ang = np.arctan2(dy, dx)

    r_outer = 59.0 * s
    r_mid_out = 55.2 * s
    r_mid_in = 47.0 * s
    r_core = 43.8 * s

    # Soft directional lighting factor (lit gently from top-left)
    top_lit = 0.5 + 0.5 * (-np.sin(ang) * 0.78 - np.cos(ang) * 0.42)

    rgba = np.zeros((S, S, 4), dtype=np.float32)

    # 1) Soft outer shadow halo outside outer gold ring
    sh_mask = np.clip(1.0 - (dist - r_outer) / (4.0 * s), 0.0, 1.0) * (dist >= r_outer - 1.0 * s)
    rgba[..., 0] = 6.0
    rgba[..., 1] = 6.0
    rgba[..., 2] = 9.0
    rgba[..., 3] = sh_mask * 175.0

    # 2) Dark obsidian core (#0D0F14 = 13, 15, 20) with soft inner shadow near rim
    core_mask = dist <= r_core + 0.8 * s
    t_core = np.clip(dist / r_core, 0.0, 1.0)
    # Center subtly warmer/lighter (#13161D), inner rim shadowed (#07080B)
    inner_shadow = 1.0 - 0.52 * (t_core ** 2.6)
    core_r = 14.5 * inner_shadow + 2.0 * (1.0 - t_core)
    core_g = 16.5 * inner_shadow + 2.5 * (1.0 - t_core)
    core_b = 21.5 * inner_shadow + 3.5 * (1.0 - t_core)
    rgba[core_mask, 0] = core_r[core_mask]
    rgba[core_mask, 1] = core_g[core_mask]
    rgba[core_mask, 2] = core_b[core_mask]
    rgba[core_mask, 3] = 252.0

    # 3) Recessed dark bronze filigree channel between outer & inner gold rings
    band_mask = (dist >= r_mid_in) & (dist <= r_mid_out)
    rgba[band_mask, 0] = 56.0 + 18.0 * top_lit[band_mask]
    rgba[band_mask, 1] = 44.0 + 14.0 * top_lit[band_mask]
    rgba[band_mask, 2] = 24.0 + 8.0 * top_lit[band_mask]
    rgba[band_mask, 3] = 255.0

    # 4) Outer & inner #C8A86B (200, 168, 107) gold rings with metallic shading
    ring_out = (dist >= r_mid_out) & (dist <= r_outer)
    ring_in = (dist >= r_core) & (dist <= r_mid_in)
    for rmask, r0, r1 in ((ring_out, r_mid_out, r_outer), (ring_in, r_core, r_mid_in)):
        # Bevel profile across ring thickness
        u = np.clip((dist - r0) / max(1.0, r1 - r0), 0.0, 1.0)
        bevel = np.sin(u * math.pi) * 0.35 + 0.72
        lit = (0.78 + 0.36 * top_lit) * bevel
        rgba[rmask, 0] = np.clip(200.0 * lit, 0, 255)[rmask]
        rgba[rmask, 1] = np.clip(168.0 * lit, 0, 255)[rmask]
        rgba[rmask, 2] = np.clip(107.0 * lit, 0, 255)[rmask]
        rgba[rmask, 3] = 255.0

    base_img = Image.fromarray(np.clip(rgba, 0, 255).astype(np.uint8), mode="RGBA")
    odraw = ImageDraw.Draw(base_img)

    # 5) Ornamental notches, beads & filigree studs around the ring channel
    r_band_mid = (r_mid_in + r_mid_out) * 0.5
    num_ticks = 32
    for i in range(num_ticks):
        a = i * (2.0 * math.pi / num_ticks)
        ca, sa = math.cos(a), math.sin(a)
        is_cardinal = (i % 8 == 0)
        is_major = (i % 4 == 0)
        if is_cardinal:
            # Larger cardinal filigree diamond + flanking curls
            px, py = cx + ca * r_band_mid, cy + sa * r_band_mid
            raw = [(0.0, -4.6 * s), (3.4 * s, 0.0), (0.0, 4.6 * s), (-3.4 * s, 0.0)]
            ra = a + math.pi * 0.5
            cr, sr = math.cos(ra), math.sin(ra)
            pts = [(px + x * cr - y * sr, py + x * sr + y * cr) for x, y in raw]
            odraw.polygon(pts, fill=(230, 200, 138, 255))
        elif is_major:
            # Intercardinal gold bead
            px, py = cx + ca * r_band_mid, cy + sa * r_band_mid
            br = 2.6 * s
            odraw.ellipse([px - br, py - br, px + br, py + br], fill=(214, 182, 118, 250))
        else:
            # Crisp radial ornamental notch
            p0 = (cx + ca * (r_mid_in + 0.8 * s), cy + sa * (r_mid_in + 0.8 * s))
            p1 = (cx + ca * (r_mid_out - 0.8 * s), cy + sa * (r_mid_out - 0.8 * s))
            odraw.line([p0, p1], fill=(186, 152, 92, 220), width=max(1, int(round(1.6 * s))))

    # Subtle outer & inner dark hairline edges for crisp ring definition
    odraw.ellipse([cx - r_outer, cy - r_outer, cx + r_outer, cy + r_outer],
                  outline=(68, 52, 24, 225), width=max(1, int(round(1.2 * s))))
    odraw.ellipse([cx - r_core, cy - r_core, cx + r_core, cy + r_core],
                  outline=(92, 72, 34, 215), width=max(1, int(round(1.1 * s))))

    out_1x = base_img.resize((size, size), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, "medallion_gold.png")
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({size}x{size})")


def _draw_thumb_corner_tl(draw: ImageDraw.ImageDraw, s: float):
    """
    Draw one delicate top-left arabesque corner for thumb_frame_gold.png (128x128)
    proportional to 48x48-56x56 px thumbnails, leaving the center unobstructed.
    """
    d1 = 2.5 * s
    d2 = 8.2 * s

    # Outer corner curve
    outer_corner = _cubic_bezier(
        (d1, 14.0 * s), (d1, 4.5 * s), (4.5 * s, d1), (14.0 * s, d1), steps=18
    )
    _draw_tapered_curve(draw, outer_corner, 3.4 * s, 3.6 * s, 3.4 * s, alpha=255)

    # Small corner jewel diamond
    _draw_diamond(draw, 8.0 * s, 8.0 * s, 4.0 * s, 4.0 * s, angle_rad=0.0, alpha=255)
    _draw_diamond(draw, 8.0 * s, 8.0 * s, 1.5 * s, 1.5 * s, angle_rad=0.0, alpha=35)

    # Delicate inner corner bracket arch
    arch = _cubic_bezier(
        (22.0 * s, d2),
        (13.5 * s, 10.5 * s),
        (10.5 * s, 13.5 * s),
        (d2, 22.0 * s),
        steps=24,
    )
    _draw_tapered_curve(draw, arch, 2.2 * s, 3.2 * s, 2.2 * s, alpha=248)

    # Tiny inward corner point
    _draw_acanthus_leaf(draw, (10.0 * s, 10.0 * s), (19.0 * s, 19.0 * s), 3.0 * s, 3.0 * s, alpha=240)

    def draw_arm(swap_xy: bool):
        def P(x, y):
            return (y * s, x * s) if swap_xy else (x * s, y * s)

        # Delicate S-scroll along border (x: 13 -> 34)
        s1 = _cubic_bezier(P(13.5, 8.5), P(18.5, 17.0), P(26.5, 16.0), P(32.0, 8.5), steps=24)
        _draw_tapered_curve(draw, s1, 2.1 * s, 3.0 * s, 1.8 * s, alpha=245)

        # Tiny inner curl
        c1 = _cubic_bezier(P(18.5, 12.5), P(22.0, 17.5), P(27.5, 15.8), P(25.5, 11.5), steps=18)
        _draw_tapered_curve(draw, c1, 1.8 * s, 2.2 * s, 1.3 * s, alpha=235)
        ex, ey = P(25.2, 11.4)
        draw.ellipse([ex - 1.5 * s, ey - 1.5 * s, ex + 1.5 * s, ey + 1.5 * s], fill=242)

        # Tapered finial stud
        _draw_diamond(draw, *P(32.0, 8.2), 2.2 * s, 2.2 * s, angle_rad=0.0, alpha=242)

    draw_arm(False)
    draw_arm(True)


def generate_thumb_frame_gold():
    """128x128 pure white (#FFFFFF + alpha) square ornate frame for 48x48-56x56 thumbnails."""
    size = 128
    S = size * SS
    s = float(SS)
    mask = Image.new("L", (S, S), 0)
    draw = ImageDraw.Draw(mask)

    d1 = 2.5 * s
    d2 = 8.2 * s
    w1 = max(1, int(round(3.4 * s)))
    w2 = max(1, int(round(2.1 * s)))

    # Double border around perimeter
    draw.line([(13 * s, d1), (S - 13 * s, d1)], fill=255, width=w1)
    draw.line([(13 * s, S - d1), (S - 13 * s, S - d1)], fill=255, width=w1)
    draw.line([(d1, 13 * s), (d1, S - 13 * s)], fill=255, width=w1)
    draw.line([(S - d1, 13 * s), (S - d1, S - 13 * s)], fill=255, width=w1)

    draw.line([(20 * s, d2), (S - 20 * s, d2)], fill=235, width=w2)
    draw.line([(20 * s, S - d2), (S - 20 * s, S - d2)], fill=235, width=w2)
    draw.line([(d2, 20 * s), (d2, S - 20 * s)], fill=235, width=w2)
    draw.line([(S - d2, 20 * s), (S - d2, S - 20 * s)], fill=235, width=w2)

    # Mid-edge subtle diamond ticks
    mid = S * 0.5
    _draw_diamond(draw, mid, d2, 2.6 * s, 2.6 * s, alpha=238)
    _draw_diamond(draw, mid, S - d2, 2.6 * s, 2.6 * s, alpha=238)
    _draw_diamond(draw, d2, mid, 2.6 * s, 2.6 * s, alpha=238)
    _draw_diamond(draw, S - d2, mid, 2.6 * s, 2.6 * s, alpha=238)

    c_px = 40 * SS
    corner_tile = Image.new("L", (c_px, c_px), 0)
    _draw_thumb_corner_tl(ImageDraw.Draw(corner_tile), s)

    def paste_max(dst: Image.Image, src: Image.Image, box):
        region = dst.crop(box)
        arr_d = np.asarray(region, dtype=np.uint8)
        arr_s = np.asarray(src, dtype=np.uint8)
        dst.paste(Image.fromarray(np.maximum(arr_d, arr_s), mode="L"), box)

    paste_max(mask, corner_tile, (0, 0, c_px, c_px))
    paste_max(mask, corner_tile.transpose(Image.Transpose.FLIP_LEFT_RIGHT), (S - c_px, 0, S, c_px))
    paste_max(mask, corner_tile.transpose(Image.Transpose.FLIP_TOP_BOTTOM), (0, S - c_px, c_px, S))
    paste_max(
        mask,
        corner_tile.transpose(Image.Transpose.FLIP_LEFT_RIGHT).transpose(Image.Transpose.FLIP_TOP_BOTTOM),
        (S - c_px, S - c_px, S, S),
    )

    alpha_1x = mask.resize((size, size), resample=Image.Resampling.LANCZOS)
    a_arr = np.asarray(alpha_1x, dtype=np.uint8)
    white = np.full((size, size), 255, dtype=np.uint8)
    rgba = np.stack([white, white, white, a_arr], axis=-1)

    out_path = os.path.join(ASSETS_DIR, "thumb_frame_gold.png")
    Image.fromarray(rgba, mode="RGBA").save(out_path, optimize=True)
    print(f"Generated {out_path} ({size}x{size})")


def _shade_gold_mask(
    mask: Image.Image,
    ridge_mask: Image.Image,
    s: float,
    dark_rgb=(94.0, 72.0, 35.0),
    body_rgb=(200.0, 168.0, 107.0),
    spec_rgb=(229.0, 200.0, 134.0),
) -> Image.Image:
    """
    Convert a 4x supersampled grayscale ornament mask + raised ridge mask into rich
    3-layer antique gold RGBA (dark contour, metallic body, specular ridge).
    """
    W, H = mask.size
    # Outer dark outline / bevel rim via max-filter dilation
    k_rim = max(3, int(round(2.4 * s)) | 1)
    rim_mask = mask.filter(ImageFilter.MaxFilter(k_rim))

    # Subtle drop shadow offset down-right
    sh_canvas = Image.new("L", (W, H), 0)
    ox, oy = int(round(1.6 * s)), int(round(2.2 * s))
    sh_canvas.paste(rim_mask, (ox, oy))
    sh_canvas = sh_canvas.filter(ImageFilter.GaussianBlur(radius=1.4 * s))

    a_sh = (np.asarray(sh_canvas, dtype=np.float32) / 255.0) * 0.62
    a_rim = np.asarray(rim_mask, dtype=np.float32) / 255.0
    a_body = np.asarray(mask, dtype=np.float32) / 255.0
    a_ridge = np.asarray(ridge_mask, dtype=np.float32) / 255.0

    # Directional metallic sheen (brighter toward top-left, warmer antique tone toward bottom-right)
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    diag = np.clip(1.0 - (xx / max(1.0, W - 1) * 0.45 + yy / max(1.0, H - 1) * 0.45), 0.0, 1.0)

    # Layer 1: soft shadow (8, 6, 4)
    out_r = np.full((H, W), 8.0, dtype=np.float32)
    out_g = np.full((H, W), 6.0, dtype=np.float32)
    out_b = np.full((H, W), 4.0, dtype=np.float32)
    out_a = a_sh

    def over(src_r, src_g, src_b, src_a):
        nonlocal out_r, out_g, out_b, out_a
        new_a = src_a + out_a * (1.0 - src_a)
        safe = np.maximum(new_a, 1e-5)
        out_r = (src_r * src_a + out_r * out_a * (1.0 - src_a)) / safe
        out_g = (src_g * src_a + out_g * out_a * (1.0 - src_a)) / safe
        out_b = (src_b * src_a + out_b * out_a * (1.0 - src_a)) / safe
        out_a = new_a

    # Layer 2: dark antique bronze contour
    over(float(dark_rgb[0]), float(dark_rgb[1]), float(dark_rgb[2]), a_rim)

    # Layer 3: antique gold body gently shaded
    body_lit = 0.88 + 0.16 * diag
    over(
        np.clip(float(body_rgb[0]) * body_lit, 0, 255),
        np.clip(float(body_rgb[1]) * body_lit, 0, 255),
        np.clip(float(body_rgb[2]) * body_lit, 0, 255),
        a_body,
    )

    # Layer 4: bright specular gold ridge
    over(float(spec_rgb[0]), float(spec_rgb[1]), float(spec_rgb[2]), a_ridge * 0.92)

    rgba = np.stack([
        np.where(out_a > 1e-4, np.clip(out_r, 0, 255), 0).astype(np.uint8),
        np.where(out_a > 1e-4, np.clip(out_g, 0, 255), 0).astype(np.uint8),
        np.where(out_a > 1e-4, np.clip(out_b, 0, 255), 0).astype(np.uint8),
        np.clip(out_a * 255.0, 0, 255).astype(np.uint8),
    ], axis=-1)
    return Image.fromarray(rgba, mode="RGBA")


def generate_top_corner_filigree():
    """
    320x320 full RGBA L-shaped baroque antique gold corner ornament for top-left window corner:
      - Dense 210x210 useful corner core + tapered filigree/volute extensions along top & left borders
      - #C8A86B gold body, #E5C886 specular ridge highlights, #5E4823 dark bronze contour
    """
    size = 320
    S = size * SS
    s = float(SS)
    body = Image.new("L", (S, S), 0)
    ridge = Image.new("L", (S, S), 0)
    bdraw = ImageDraw.Draw(body)
    rdraw = ImageDraw.Draw(ridge)

    def curve_both(pts, w0, wm, w1, alpha_b=255, alpha_r=230):
        _draw_tapered_curve(bdraw, pts, w0 * s, wm * s, w1 * s, alpha=alpha_b)
        r_pts = [(x - 0.6 * s, y - 0.6 * s) for (x, y) in pts]
        _draw_tapered_curve(rdraw, r_pts, max(0.9, w0 * 0.36) * s, max(1.1, wm * 0.38) * s, max(0.8, w1 * 0.34) * s, alpha=alpha_r)

    def leaf_both(base, tip, bl, br, alpha_b=248):
        _draw_acanthus_leaf(bdraw, (base[0] * s, base[1] * s), (tip[0] * s, tip[1] * s), bl * s, br * s, alpha=alpha_b)
        mid = ((base[0] * 0.65 + tip[0] * 0.35 - 0.5) * s, (base[1] * 0.65 + tip[1] * 0.35 - 0.5) * s)
        _draw_acanthus_leaf(rdraw, (base[0] * s, base[1] * s), mid, bl * 0.42 * s, br * 0.35 * s, alpha=215)

    def diamond_both(cx, cy, rx, ry, ang=0.0):
        _draw_diamond(bdraw, cx * s, cy * s, rx * s, ry * s, angle_rad=ang, alpha=255)
        _draw_diamond(rdraw, (cx - 0.4) * s, (cy - 0.4) * s, rx * 0.48 * s, ry * 0.48 * s, angle_rad=ang, alpha=235)

    # Outer L-bracket corner bend
    outer_bend = _cubic_bezier((6.5 * s, 44.0 * s), (6.5 * s, 10.5 * s), (10.5 * s, 6.5 * s), (44.0 * s, 6.5 * s), steps=30)
    curve_both(outer_bend, 5.8, 6.4, 5.8)

    # Corner rosette/jewel diamond at (22, 22) with pierced center
    diamond_both(22.0, 22.0, 11.5, 11.5)
    _draw_diamond(bdraw, 22.0 * s, 22.0 * s, 4.2 * s, 4.2 * s, alpha=0)
    _draw_diamond(rdraw, 22.0 * s, 22.0 * s, 5.2 * s, 5.2 * s, alpha=0)

    # Sweeping inner corner bracket arch bridging (96, 15) -> (32, 32) -> (15, 96)
    arch1 = _cubic_bezier((96.0 * s, 15.0 * s), (56.0 * s, 20.0 * s), (20.0 * s, 56.0 * s), (15.0 * s, 96.0 * s), steps=44)
    curve_both(arch1, 4.4, 7.6, 4.4)
    arch2 = _cubic_bezier((70.0 * s, 22.0 * s), (45.0 * s, 34.0 * s), (34.0 * s, 45.0 * s), (22.0 * s, 70.0 * s), steps=32)
    curve_both(arch2, 3.4, 5.4, 3.4, alpha_b=242)

    # Central diagonal acanthus fleur-de-lis fan inside corner [0..82]x[0..82]
    leaf_both((28.0, 28.0), (78.0, 78.0), 11.5, 11.5)
    leaf_both((31.0, 22.0), (66.0, 44.0), 7.5, 5.2)
    leaf_both((22.0, 31.0), (44.0, 66.0), 5.2, 7.5)
    diamond_both(41.0, 41.0, 5.0, 5.0)

    # Flanking counter-curling corner volutes
    fc_h = _cubic_bezier((42.0 * s, 32.0 * s), (60.0 * s, 58.0 * s), (82.0 * s, 54.0 * s), (72.0 * s, 38.0 * s), steps=28)
    curve_both(fc_h, 4.6, 6.0, 3.5)
    fc_v = _cubic_bezier((32.0 * s, 42.0 * s), (58.0 * s, 60.0 * s), (54.0 * s, 82.0 * s), (38.0 * s, 72.0 * s), steps=28)
    curve_both(fc_v, 4.6, 6.0, 3.5)

    def draw_arm(swap_xy: bool):
        def P(x, y):
            return (y * s, x * s) if swap_xy else (x * s, y * s)

        def L(x, y):
            return (y, x) if swap_xy else (x, y)

        # Continuous outer & inner border rails tapering out along edge up to x=302
        bdraw.line([P(40.0, 6.5), P(235.0, 6.5)], fill=255, width=max(1, int(round(5.4 * s))))
        rdraw.line([P(40.0, 5.9), P(235.0, 5.9)], fill=225, width=max(1, int(round(2.0 * s))))
        bdraw.line([P(92.0, 15.0), P(220.0, 15.0)], fill=246, width=max(1, int(round(3.4 * s))))
        rdraw.line([P(92.0, 14.5), P(220.0, 14.5)], fill=205, width=max(1, int(round(1.3 * s))))

        # 1) Primary sweeping S-scroll (x: 40 -> 114, y: 15..56) inside 210x210 core
        s1 = _cubic_bezier(P(40.0, 16.0), P(62.0, 56.0), P(96.0, 52.0), P(113.0, 15.5), steps=40)
        curve_both(s1, 5.0, 8.2, 4.6)
        c1 = _cubic_bezier(P(58.0, 35.0), P(76.0, 60.0), P(101.0, 54.0), P(90.0, 33.0), steps=32)
        curve_both(c1, 4.6, 6.0, 3.4)
        ex1, ey1 = P(88.5, 32.5)
        bdraw.ellipse([ex1 - 4.8 * s, ey1 - 4.8 * s, ex1 + 4.8 * s, ey1 + 4.8 * s], fill=252)
        rdraw.ellipse([ex1 - 2.4 * s, ey1 - 2.4 * s, ex1 + 2.0 * s, ey1 + 2.0 * s], fill=235)
        leaf_both(L(52.0, 28.0), L(84.0, 17.5), 6.8, 4.8)
        leaf_both(L(82.0, 44.0), L(114.0, 33.0), 4.8, 6.4)

        # 2) Secondary interlocking S-scroll (x: 108 -> 168, y: 15..42) inside 210x210 core
        s2 = _cubic_bezier(P(108.0, 16.0), P(126.0, 44.0), P(150.0, 40.0), P(167.0, 15.5), steps=36)
        curve_both(s2, 4.6, 6.8, 4.0)
        c2 = _cubic_bezier(P(124.0, 28.0), P(136.0, 44.5), P(154.0, 40.0), P(145.0, 25.0), steps=28)
        curve_both(c2, 4.0, 5.0, 3.0)
        ex2, ey2 = P(144.0, 24.5)
        bdraw.ellipse([ex2 - 3.6 * s, ey2 - 3.6 * s, ex2 + 3.6 * s, ey2 + 3.6 * s], fill=248)
        rdraw.ellipse([ex2 - 1.8 * s, ey2 - 1.8 * s, ex2 + 1.5 * s, ey2 + 1.5 * s], fill=225)
        leaf_both(L(120.0, 23.5), L(147.0, 17.0), 5.2, 3.6)

        # 3) Tertiary scroll (x: 162 -> 210, y: 15..32) completing 210x210 corner area
        s3 = _cubic_bezier(P(162.0, 16.0), P(176.0, 34.0), P(196.0, 30.0), P(209.0, 15.0), steps=32)
        curve_both(s3, 4.2, 5.6, 3.2)
        leaf_both(L(172.0, 21.0), L(196.0, 16.5), 4.4, 3.0)

        # 4) Elongated tapered filigree tendril extension (x: 206 -> 302) hugging the border
        ext_rail = _cubic_bezier(P(209.0, 6.5), P(248.0, 6.5), P(278.0, 7.5), P(304.0, 11.0), steps=30)
        curve_both(ext_rail, 5.0, 3.8, 1.8)
        ext_scroll = _cubic_bezier(P(206.0, 15.5), P(228.0, 26.0), P(254.0, 23.0), P(274.0, 11.5), steps=30)
        curve_both(ext_scroll, 3.6, 4.4, 2.2)
        ext_tip = _cubic_bezier(P(268.0, 12.0), P(282.0, 18.5), P(295.0, 16.0), P(306.0, 11.0), steps=24)
        curve_both(ext_tip, 2.6, 2.8, 1.2)
        leaf_both(L(226.0, 15.5), L(252.0, 12.0), 3.6, 2.4)

        # Diamond studs anchoring scroll junctions
        diamond_both(*L(112.5, 15.0), 5.6, 5.6)
        diamond_both(*L(166.5, 15.0), 4.8, 4.8)
        diamond_both(*L(209.0, 14.5), 4.2, 4.2)
        diamond_both(*L(273.0, 11.0), 3.2, 3.2)

    draw_arm(False)
    draw_arm(True)

    out_4x = _shade_gold_mask(body, ridge, s)
    out_1x = out_4x.resize((size, size), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, "top_corner_filigree.png")
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({size}x{size})")


def generate_top_diamond_emblem():
    """
    360x200 full RGBA elongated diamond emblem (<>) with lateral gold filigree wings:
      - Central diamond (188x172 px) with 100% solid clean dark obsidian-bronze core (#181613 -> #0D0F13)
      - Double chamfered antique gold border (#E5C886, #B8965A, #5E4823)
      - Small diamonds at tips + lateral filigree wings extending 75px left and 75px right
    """
    w, h = 360, 200
    W, H = w * SS, h * SS
    s = float(SS)
    cx, cy = W * 0.5, H * 0.5

    # Central diamond dimensions: 188x172 px -> rx=94, ry=86
    rx = 94.0 * s
    ry = 86.0 * s

    def dpts(rad_x, rad_y):
        return [(cx, cy - rad_y), (cx + rad_x, cy), (cx, cy + rad_y), (cx - rad_x, cy)]

    outer_d = dpts(rx, ry)
    mid_d = dpts(rx - 7.0 * s, ry - 6.4 * s)
    groove_d = dpts(rx - 9.8 * s, ry - 9.0 * s)
    inner_d = dpts(rx - 12.2 * s, ry - 11.2 * s)
    core_d = dpts(rx - 13.5 * s, ry - 12.4 * s)

    # 1) Lateral filigree wings (extending 75px left and 75px right from diamond tips at cx +/- 94)
    wing_body = Image.new("L", (W, H), 0)
    wing_ridge = Image.new("L", (W, H), 0)
    wb = ImageDraw.Draw(wing_body)
    wr = ImageDraw.Draw(wing_ridge)

    for sign in (-1.0, 1.0):
        x_tip = 180.0 + sign * 94.0
        x_end = 180.0 + sign * 169.0  # exactly 75px extension

        def P(dx, dy):
            return ((180.0 + sign * dx) * s, (100.0 + dy) * s)

        def curve_w(pts, w0, wm, w1, alpha_b=252):
            _draw_tapered_curve(wb, pts, w0 * s, wm * s, w1 * s, alpha=alpha_b)
            rpts = [(px - 0.5 * s, py - 0.5 * s) for (px, py) in pts]
            _draw_tapered_curve(wr, rpts, max(0.8, w0 * 0.36) * s, max(1.0, wm * 0.38) * s, max(0.7, w1 * 0.34) * s, alpha=225)

        # Central horizontal spine tapering to outer point (75px out)
        spine = _cubic_bezier(P(94.0, 0.0), P(118.0, 0.0), P(146.0, 0.0), P(169.0, 0.0), steps=28)
        curve_w(spine, 4.6, 3.6, 1.8)

        # Upper and lower symmetrical wing plumes arching outward then curling inward
        for v in (-1.0, 1.0):
            plume = _cubic_bezier(
                P(88.0, v * 8.0),
                P(116.0, v * 30.0),
                P(146.0, v * 28.0),
                P(160.0, v * 5.0),
                steps=36,
            )
            curve_w(plume, 4.4, 5.6, 2.2)

            curl = _cubic_bezier(
                P(108.0, v * 16.0),
                P(128.0, v * 29.0),
                P(142.0, v * 21.0),
                P(131.0, v * 11.0),
                steps=28,
            )
            curve_w(curl, 3.4, 4.2, 2.2, alpha_b=244)
            ex, ey = P(130.0, v * 11.0)
            wb.ellipse([ex - 3.0 * s, ey - 3.0 * s, ex + 3.0 * s, ey + 3.0 * s], fill=248)
            wr.ellipse([ex - 1.5 * s, ey - 1.5 * s, ex + 1.3 * s, ey + 1.3 * s], fill=225)

            _draw_acanthus_leaf(wb, P(96.0, v * 6.0), P(124.0, v * 20.0), 5.0 * s, 3.5 * s, alpha=244)
            _draw_acanthus_leaf(wb, P(136.0, v * 5.0), P(158.0, v * 11.0), 3.8 * s, 2.5 * s, alpha=238)

        # Terminal wing diamond at x = 180 + sign * 155 and small tip finial at 169
        _draw_diamond(wb, *P(154.0, 0.0), 6.2 * s, 4.4 * s, alpha=255)
        _draw_diamond(wr, *P(153.6, -0.4), 3.0 * s, 2.1 * s, alpha=235)
        _draw_diamond(wb, *P(168.5, 0.0), 3.5 * s, 2.6 * s, alpha=252)

    wings_rgba = _shade_gold_mask(wing_body, wing_ridge, s)

    # 2) Central diamond drop shadow
    sh_mask = Image.new("L", (W, H), 0)
    ImageDraw.Draw(sh_mask).polygon([(x, y + 2.5 * s) for (x, y) in outer_d], fill=215)
    sh_mask = sh_mask.filter(ImageFilter.GaussianBlur(radius=3.0 * s))
    sh_arr = (np.asarray(sh_mask, dtype=np.float32) / 255.0) * 0.65
    sh_rgba = np.zeros((H, W, 4), dtype=np.uint8)
    sh_rgba[..., 0] = 6
    sh_rgba[..., 1] = 5
    sh_rgba[..., 2] = 4
    sh_rgba[..., 3] = np.clip(sh_arr * 255.0, 0, 255).astype(np.uint8)

    canvas = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    canvas = Image.alpha_composite(canvas, Image.fromarray(sh_rgba, mode="RGBA"))
    canvas = Image.alpha_composite(canvas, wings_rgba)

    # 3) Central diamond dark bronze outline (#5E4823) + 4 beveled gold facets (#E5C886, #B8965A, #5E4823)
    d_layer = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    dd = ImageDraw.Draw(d_layer)

    # Outer dark contour around outer_d
    _draw_thick_polygon_rgba(dd, outer_d, 3.2 * s, (94, 72, 35, 255))

    # 4 chamfered trapezoidal outer bevel facets between outer_d and mid_d
    # Top-left facet (bright specular #E5C886)
    dd.polygon([outer_d[0], mid_d[0], mid_d[3], outer_d[3]], fill=(229, 200, 134, 255))
    # Top-right facet (warm antique gold #B8965A -> #C8A86B)
    dd.polygon([outer_d[0], outer_d[1], mid_d[1], mid_d[0]], fill=(198, 164, 102, 255))
    # Bottom-left facet (mid antique gold #B8965A)
    dd.polygon([outer_d[3], mid_d[3], mid_d[2], outer_d[2]], fill=(176, 142, 84, 255))
    # Bottom-right facet (shadowed antique gold #7D6030)
    dd.polygon([outer_d[1], outer_d[2], mid_d[2], mid_d[1]], fill=(125, 96, 48, 255))

    # Crisp dark bronze outer hairline + recessed dark groove
    _draw_thick_polygon_rgba(dd, outer_d, 2.0 * s, (94, 72, 35, 255))
    dd.polygon(mid_d, fill=(14, 13, 12, 255))

    # Inner chamfered border between groove_d and core_d
    dd.polygon([groove_d[0], core_d[0], core_d[3], groove_d[3]], fill=(216, 186, 122, 245))
    dd.polygon([groove_d[0], groove_d[1], core_d[1], groove_d[0]], fill=(184, 150, 90, 240))
    dd.polygon([groove_d[3], core_d[3], core_d[2], groove_d[2]], fill=(154, 124, 72, 235))
    dd.polygon([groove_d[1], groove_d[2], core_d[2], groove_d[1]], fill=(104, 80, 40, 235))
    _draw_thick_polygon_rgba(dd, inner_d, 1.4 * s, (94, 72, 35, 210))

    # 4) 100% solid clean dark obsidian-bronze core (#181613 -> #0D0F13) - NO crossing lines
    core_mask = Image.new("L", (W, H), 0)
    ImageDraw.Draw(core_mask).polygon(core_d, fill=255)
    cm_arr = np.asarray(core_mask, dtype=np.float32) / 255.0

    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    t_core_y = np.clip((yy - (cy - ry)) / (2.0 * ry), 0.0, 1.0)
    # #181613 (24, 22, 19) -> #0D0F13 (13, 15, 19)
    cr = 24.0 * (1.0 - t_core_y) + 13.0 * t_core_y
    cg = 22.0 * (1.0 - t_core_y) + 15.0 * t_core_y
    cb = 19.0 * (1.0 - t_core_y) + 19.0 * t_core_y

    core_rgba = np.stack([
        cr.astype(np.uint8),
        cg.astype(np.uint8),
        cb.astype(np.uint8),
        np.clip(cm_arr * 255.0, 0, 255).astype(np.uint8),
    ], axis=-1)

    canvas = Image.alpha_composite(canvas, d_layer)
    canvas = Image.alpha_composite(canvas, Image.fromarray(core_rgba, mode="RGBA"))

    # 5) Small faceted gold diamonds at all 4 tips of the central diamond
    tips = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    td = ImageDraw.Draw(tips)
    tip_specs = [
        (cx, cy - ry + 1.0 * s, 8.0 * s, 10.5 * s),
        (cx, cy + ry - 1.0 * s, 8.0 * s, 10.5 * s),
        (cx - rx + 1.0 * s, cy, 10.0 * s, 8.0 * s),
        (cx + rx - 1.0 * s, cy, 10.0 * s, 8.0 * s),
    ]
    for tx, ty, trx, try_ in tip_specs:
        # Dark bronze bezel
        b_rx, b_ry = trx + 2.2 * s, try_ + 2.2 * s
        td.polygon([(tx, ty - b_ry), (tx + b_rx, ty), (tx, ty + b_ry), (tx - b_rx, ty)], fill=(94, 72, 35, 255))
        t_pt = (tx, ty - try_)
        r_pt = (tx + trx, ty)
        b_pt = (tx, ty + try_)
        l_pt = (tx - trx, ty)
        c_pt = (tx, ty)
        td.polygon([t_pt, c_pt, l_pt], fill=(229, 200, 134, 255))  # #E5C886
        td.polygon([t_pt, r_pt, c_pt], fill=(198, 164, 102, 255))
        td.polygon([l_pt, c_pt, b_pt], fill=(184, 150, 90, 255))   # #B8965A
        td.polygon([c_pt, r_pt, b_pt], fill=(118, 90, 44, 255))

    canvas = Image.alpha_composite(canvas, tips)
    out_1x = canvas.resize((w, h), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, "top_diamond_emblem.png")
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def _draw_thick_polygon_rgba(draw: ImageDraw.ImageDraw, pts, width_px: float, col):
    lw = max(1, int(round(width_px)))
    rr = lw * 0.45
    n = len(pts)
    for i in range(n):
        p0 = pts[i]
        p1 = pts[(i + 1) % n]
        draw.line([p0, p1], fill=col, width=lw)
        draw.ellipse([p0[0] - rr, p0[1] - rr, p0[0] + rr, p0[1] + rr], fill=col)


def generate_top_runes_chiseled():
    """
    760x110 full RGBA chiseled angular arcane runes frieze for the center of the top header:
      - Glyph height ~48px, stroke ~5px
      - Shadowed cavity rgba(4, 5, 8, 230) shifted 1.5px UP
      - Illuminated stone-gold bevel rgba(155, 134, 96, 125) shifted 1.5px DOWN
    """
    w, h = 760, 110
    W, H = w * SS, h * SS
    s = float(SS)

    glyph_mask = Image.new("L", (W, H), 0)
    gdraw = ImageDraw.Draw(glyph_mask)

    # Angular Elder Futhark-inspired rune strokes in normalized [-0.42..0.42] x [-1.0..1.0]
    runes = [
        # Raido-like
        [[(-0.34, -1.0), (-0.34, 1.0)], [(-0.34, -1.0), (0.36, -0.45), (-0.34, 0.05), (0.38, 1.0)]],
        # Isaz / spear
        [[(0.0, -1.0), (0.0, 1.0)], [(-0.28, -0.72), (0.0, -1.0), (0.28, -0.72)]],
        # Sowilo-like angular lightning
        [[(0.36, -1.0), (-0.36, -0.15), (0.36, 0.15), (-0.36, 1.0)]],
        # Ansuz-like
        [[(-0.32, -1.0), (-0.32, 1.0)], [(-0.32, -0.92), (0.36, -0.38)], [(-0.32, -0.32), (0.36, 0.22)]],
        # Fehu-like
        [[(-0.32, -1.0), (-0.32, 1.0)], [(-0.32, 0.05), (0.34, -0.58)], [(-0.32, -0.48), (0.30, -1.0)]],
        # Hagalaz
        [[(-0.34, -1.0), (-0.34, 1.0)], [(0.34, -1.0), (0.34, 1.0)], [(-0.34, -0.25), (0.34, 0.25)]],
        # Algiz
        [[(0.0, -1.0), (0.0, 1.0)], [(-0.38, -0.75), (0.0, -0.22), (0.38, -0.75)]],
        # Thurisaz
        [[(-0.32, -1.0), (-0.32, 1.0)], [(-0.32, -0.45), (0.36, 0.0), (-0.32, 0.45)]],
        # Ehwaz
        [[(-0.36, -1.0), (-0.36, 1.0)], [(0.36, -1.0), (0.36, 1.0)], [(-0.36, -0.85), (0.0, -0.20), (0.36, -0.85)]],
        # Mannaz / Othala
        [[(-0.34, 1.0), (0.34, -0.08), (0.0, -0.95), (-0.34, -0.08), (0.34, 1.0)]],
        # Wunjo
        [[(-0.32, -1.0), (-0.32, 1.0)], [(-0.32, -0.95), (0.36, -0.42), (-0.32, 0.08)]],
        # Dagaz
        [[(-0.36, -0.95), (-0.36, 0.95), (0.36, -0.95), (0.36, 0.95), (-0.36, -0.95)]],
        # Ingwaz / Berkana
        [[(-0.32, -1.0), (-0.32, 1.0)], [(-0.32, -0.95), (0.32, -0.45), (-0.32, 0.0), (0.32, 0.48), (-0.32, 0.95)]],
        # Tiwaz
        [[(0.0, -1.0), (0.0, 1.0)], [(-0.38, -0.42), (0.0, -1.0), (0.38, -0.42)]],
    ]

    # Two balanced rune clusters separated by a small central gap, matching reference header
    half_h = 24.0 * s   # total rune height = 48px
    half_w = 22.0 * s
    lw = max(1, int(round(5.0 * s)))
    cap_r = lw * 0.45
    cy = H * 0.5

    # 7 glyphs on left, gap, 7 glyphs on right
    centers_x = [
        74, 120, 166, 212, 258, 304, 350,
        418, 464, 510, 556, 602, 648, 694
    ]
    for idx, cx_px in enumerate(centers_x):
        cx = cx_px * s
        glyph = runes[idx % len(runes)]
        for poly in glyph:
            for k in range(len(poly) - 1):
                p0 = (cx + poly[k][0] * half_w, cy + poly[k][1] * half_h)
                p1 = (cx + poly[k + 1][0] * half_w, cy + poly[k + 1][1] * half_h)
                gdraw.line([p0, p1], fill=255, width=lw)
                gdraw.ellipse([p0[0] - cap_r, p0[1] - cap_r, p0[0] + cap_r, p0[1] + cap_r], fill=255)
                gdraw.ellipse([p1[0] - cap_r, p1[1] - cap_r, p1[0] + cap_r, p1[1] + cap_r], fill=255)

    # Small chiseled central diamond separator between the two rune words
    _draw_diamond(gdraw, 384.0 * s, cy, 4.5 * s, 5.5 * s, alpha=235)

    # Shift shadow UP 1.5px (-6px at 4x) and bevel DOWN 1.5px (+6px at 4x)
    shift_px = int(round(1.5 * s))
    shadow_mask = Image.new("L", (W, H), 0)
    shadow_mask.paste(glyph_mask, (0, -shift_px))
    bevel_mask = Image.new("L", (W, H), 0)
    bevel_mask.paste(glyph_mask, (0, shift_px))

    # Soft fade at extreme left/right ends
    xx = np.arange(W, dtype=np.float32)[None, :] / s
    fade = np.clip(np.minimum(xx / 28.0, (w - xx) / 28.0), 0.0, 1.0)

    a_bev = (np.asarray(bevel_mask, dtype=np.float32) / 255.0) * (125.0 / 255.0) * fade
    a_sh = (np.asarray(shadow_mask, dtype=np.float32) / 255.0) * (230.0 / 255.0) * fade
    a_mid = (np.asarray(glyph_mask, dtype=np.float32) / 255.0) * (190.0 / 255.0) * fade

    # Composite: bevel (155, 134, 96) underneath, dark cavity (4, 5, 8) on top shifted up
    out_r = np.full((H, W), 155.0, dtype=np.float32)
    out_g = np.full((H, W), 134.0, dtype=np.float32)
    out_b = np.full((H, W), 96.0, dtype=np.float32)
    out_a = a_bev

    def over(sr, sg, sb, sa):
        nonlocal out_r, out_g, out_b, out_a
        na = sa + out_a * (1.0 - sa)
        safe = np.maximum(na, 1e-5)
        out_r = (sr * sa + out_r * out_a * (1.0 - sa)) / safe
        out_g = (sg * sa + out_g * out_a * (1.0 - sa)) / safe
        out_b = (sb * sa + out_b * out_a * (1.0 - sa)) / safe
        out_a = na

    over(6.0, 7.0, 10.0, a_mid)
    over(4.0, 5.0, 8.0, a_sh)

    rgba = np.stack([
        np.where(out_a > 1e-4, np.clip(out_r, 0, 255), 0).astype(np.uint8),
        np.where(out_a > 1e-4, np.clip(out_g, 0, 255), 0).astype(np.uint8),
        np.where(out_a > 1e-4, np.clip(out_b, 0, 255), 0).astype(np.uint8),
        np.clip(out_a * 255.0, 0, 255).astype(np.uint8),
    ], axis=-1)

    out_1x = Image.fromarray(rgba, mode="RGBA").resize((w, h), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, "top_runes_chiseled.png")
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def generate_top_btn_frame():
    """
    256x80 full RGBA chamfered dark obsidian rectangular plate compatible with 9-slice (cornerPx = 14):
      - Vertical obsidian gradient #1B1F28 (top) -> #0D0F14 (bottom)
      - Double antique gold border (#C8A86B outer + #6E5629 inner)
      - Micro-corner brackets strictly inside the 14x14 corner zones
    """
    w, h = 256, 80
    W, H = w * SS, h * SS
    s = float(SS)

    m = 2.0 * s
    ch = 4.5 * s
    outer_pts = [
        (m + ch, m),
        (W - m - ch, m),
        (W - m, m + ch),
        (W - m, H - m - ch),
        (W - m - ch, H - m),
        (m + ch, H - m),
        (m, H - m - ch),
        (m, m + ch),
    ]

    ins = 4.5 * s
    ch_in = 2.8 * s
    inner_pts = [
        (m + ins + ch_in, m + ins),
        (W - m - ins - ch_in, m + ins),
        (W - m - ins, m + ins + ch_in),
        (W - m - ins, H - m - ins - ch_in),
        (W - m - ins - ch_in, H - m - ins),
        (m + ins + ch_in, H - m - ins),
        (m + ins, H - m - ins - ch_in),
        (m + ins, m + ins + ch_in),
    ]

    # Soft outer drop shadow
    sh_mask = Image.new("L", (W, H), 0)
    ImageDraw.Draw(sh_mask).polygon([(x, y + 1.4 * s) for (x, y) in outer_pts], fill=190)
    sh_mask = sh_mask.filter(ImageFilter.GaussianBlur(radius=1.2 * s))
    sh_arr = (np.asarray(sh_mask, dtype=np.float32) / 255.0) * 0.55

    canvas = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    sh_rgba = np.zeros((H, W, 4), dtype=np.uint8)
    sh_rgba[..., 0] = 4
    sh_rgba[..., 1] = 5
    sh_rgba[..., 2] = 8
    sh_rgba[..., 3] = np.clip(sh_arr * 255.0, 0, 255).astype(np.uint8)
    canvas = Image.alpha_composite(canvas, Image.fromarray(sh_rgba, mode="RGBA"))

    # Obsidian fill #1B1F28 (27, 31, 40) -> #0D0F14 (13, 15, 20)
    fill_mask = Image.new("L", (W, H), 0)
    ImageDraw.Draw(fill_mask).polygon(outer_pts, fill=255)
    f_arr = np.asarray(fill_mask, dtype=np.float32) / 255.0

    yy = np.mgrid[0:H, 0:W][0].astype(np.float32)
    ty = np.clip((yy - m) / max(1.0, H - 2.0 * m), 0.0, 1.0)
    sheen = np.exp(-((ty - 0.12) / 0.18) ** 2) * 5.0
    fr = np.clip(27.0 * (1.0 - ty) + 13.0 * ty + sheen, 0, 255)
    fg = np.clip(31.0 * (1.0 - ty) + 15.0 * ty + sheen, 0, 255)
    fb = np.clip(40.0 * (1.0 - ty) + 20.0 * ty + sheen * 1.1, 0, 255)

    body_rgba = np.stack([
        fr.astype(np.uint8),
        fg.astype(np.uint8),
        fb.astype(np.uint8),
        np.clip(f_arr * 246.0, 0, 255).astype(np.uint8),
    ], axis=-1)
    canvas = Image.alpha_composite(canvas, Image.fromarray(body_rgba, mode="RGBA"))

    # Borders + micro-corner brackets strictly inside 14x14 corner zones
    ov = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    od = ImageDraw.Draw(ov)

    # Dark groove between outer and inner borders
    groove_pts = [
        (m + 2.4 * s + ch * 0.78, m + 2.4 * s),
        (W - m - 2.4 * s - ch * 0.78, m + 2.4 * s),
        (W - m - 2.4 * s, m + 2.4 * s + ch * 0.78),
        (W - m - 2.4 * s, H - m - 2.4 * s - ch * 0.78),
        (W - m - 2.4 * s - ch * 0.78, H - m - 2.4 * s),
        (m + 2.4 * s + ch * 0.78, H - m - 2.4 * s),
        (m + 2.4 * s, H - m - 2.4 * s - ch * 0.78),
        (m + 2.4 * s, m + 2.4 * s + ch * 0.78),
    ]
    _draw_thick_polygon_rgba(od, groove_pts, 2.0 * s, (9, 10, 13, 240))

    # Inner antique gold border #6E5629 (110, 86, 41)
    _draw_thick_polygon_rgba(od, inner_pts, 1.3 * s, (110, 86, 41, 225))

    # Outer antique gold border #C8A86B (200, 168, 107) with dark rim & top specular highlight
    _draw_thick_polygon_rgba(od, outer_pts, 2.8 * s, (52, 40, 20, 235))
    _draw_thick_polygon_rgba(od, outer_pts, 1.8 * s, (200, 168, 107, 255))
    od.line([(m + ch, m), (W - m - ch, m)], fill=(229, 200, 134, 220), width=max(1, int(round(1.1 * s))))

    # Micro-corner brackets (cantoneiras) in all 4 corners strictly inside 14x14 px
    for sx in (1.0, -1.0):
        for sy in (1.0, -1.0):
            def C(lx, ly):
                px = lx if sx > 0 else (w - lx)
                py = ly if sy > 0 else (h - ly)
                return (px * s, py * s)

            # Small L-gusset hugging inner corner (6.5..12.5 px)
            od.line([C(6.5, 12.2), C(6.5, 8.2), C(8.2, 6.5), C(12.2, 6.5)],
                    fill=(200, 168, 107, 240), width=max(1, int(round(1.3 * s))))
            # Micro corner rivet/diamond inside corner
            dx, dy = C(9.0, 9.0)
            dr = 1.6 * s
            od.polygon([(dx, dy - dr), (dx + dr, dy), (dx, dy + dr), (dx - dr, dy)], fill=(229, 200, 134, 245))

    canvas = Image.alpha_composite(canvas, ov)
    out_1x = canvas.resize((w, h), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, "top_btn_frame.png")
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def generate_win_baroque_corner():
    """
    320x320 full RGBA dense multi-layer baroque corner ornament (235x235 useful area in top-left)
    in aged gold (#4A381B, #B8965A, #E8C980) for the 4 outer window corners.
    """
    size = 320
    S = size * SS
    s = float(SS)
    body = Image.new("L", (S, S), 0)
    ridge = Image.new("L", (S, S), 0)
    bdraw = ImageDraw.Draw(body)
    rdraw = ImageDraw.Draw(ridge)

    def curve_both(pts, w0, wm, w1, alpha_b=255, alpha_r=232):
        _draw_tapered_curve(bdraw, pts, w0 * s, wm * s, w1 * s, alpha=alpha_b)
        r_pts = [(x - 0.6 * s, y - 0.6 * s) for (x, y) in pts]
        _draw_tapered_curve(rdraw, r_pts, max(0.9, w0 * 0.36) * s, max(1.1, wm * 0.38) * s, max(0.8, w1 * 0.34) * s, alpha=alpha_r)

    def leaf_both(base, tip, bl, br, alpha_b=250):
        _draw_acanthus_leaf(bdraw, (base[0] * s, base[1] * s), (tip[0] * s, tip[1] * s), bl * s, br * s, alpha=alpha_b)
        mid = ((base[0] * 0.64 + tip[0] * 0.36 - 0.5) * s, (base[1] * 0.64 + tip[1] * 0.36 - 0.5) * s)
        _draw_acanthus_leaf(rdraw, (base[0] * s, base[1] * s), mid, bl * 0.44 * s, br * 0.36 * s, alpha=218)

    def diamond_both(cx, cy, rx, ry, ang=0.0):
        _draw_diamond(bdraw, cx * s, cy * s, rx * s, ry * s, angle_rad=ang, alpha=255)
        _draw_diamond(rdraw, (cx - 0.4) * s, (cy - 0.4) * s, rx * 0.48 * s, ry * 0.48 * s, angle_rad=ang, alpha=238)

    # Outer sculpted L-bracket corner bend
    outer_bend = _cubic_bezier((6.0 * s, 48.0 * s), (6.0 * s, 10.0 * s), (10.0 * s, 6.0 * s), (48.0 * s, 6.0 * s), steps=32)
    curve_both(outer_bend, 6.4, 7.2, 6.4)

    # Corner rosette/jewel diamond at (24, 24) with pierced center & petal collar
    diamond_both(24.0, 24.0, 12.8, 12.8)
    _draw_diamond(bdraw, 24.0 * s, 24.0 * s, 4.6 * s, 4.6 * s, alpha=0)
    _draw_diamond(rdraw, 24.0 * s, 24.0 * s, 5.6 * s, 5.6 * s, alpha=0)

    # Multi-layered sweeping inner corner arches bridging (108, 15) -> (34, 34) -> (15, 108)
    arch1 = _cubic_bezier((108.0 * s, 15.0 * s), (60.0 * s, 21.0 * s), (21.0 * s, 60.0 * s), (15.0 * s, 108.0 * s), steps=44)
    curve_both(arch1, 4.8, 8.4, 4.8)
    arch2 = _cubic_bezier((80.0 * s, 23.0 * s), (49.0 * s, 35.0 * s), (35.0 * s, 49.0 * s), (23.0 * s, 80.0 * s), steps=34)
    curve_both(arch2, 3.8, 5.8, 3.8, alpha_b=244)
    arch3 = _cubic_bezier((58.0 * s, 28.0 * s), (42.0 * s, 40.0 * s), (40.0 * s, 42.0 * s), (28.0 * s, 58.0 * s), steps=24)
    curve_both(arch3, 2.8, 4.2, 2.8, alpha_b=236)

    # Dense central diagonal acanthus fleur-de-lis fan inside [0..92]x[0..92]
    leaf_both((30.0, 30.0), (88.0, 88.0), 12.8, 12.8)
    leaf_both((34.0, 23.0), (74.0, 48.0), 8.2, 5.6)
    leaf_both((23.0, 34.0), (48.0, 74.0), 5.6, 8.2)
    leaf_both((38.0, 38.0), (70.0, 62.0), 5.4, 4.2, alpha_b=238)
    leaf_both((38.0, 38.0), (62.0, 70.0), 4.2, 5.4, alpha_b=238)
    diamond_both(45.0, 45.0, 5.4, 5.4)

    # Flanking counter-curling baroque corner volutes
    fc_h = _cubic_bezier((44.0 * s, 34.0 * s), (64.0 * s, 64.0 * s), (90.0 * s, 58.0 * s), (78.0 * s, 40.0 * s), steps=30)
    curve_both(fc_h, 5.0, 6.4, 3.6)
    fc_v = _cubic_bezier((34.0 * s, 44.0 * s), (64.0 * s, 64.0 * s), (58.0 * s, 90.0 * s), (40.0 * s, 78.0 * s), steps=30)
    curve_both(fc_v, 5.0, 6.4, 3.6)

    def draw_arm(swap_xy: bool):
        def P(x, y):
            return (y * s, x * s) if swap_xy else (x * s, y * s)

        def L(x, y):
            return (y, x) if swap_xy else (x, y)

        # Continuous outer & inner rails extending cleanly across 235px useful corner zone
        bdraw.line([P(44.0, 6.0), P(248.0, 6.0)], fill=255, width=max(1, int(round(5.8 * s))))
        rdraw.line([P(44.0, 5.4), P(248.0, 5.4)], fill=230, width=max(1, int(round(2.2 * s))))
        bdraw.line([P(102.0, 15.0), P(235.0, 15.0)], fill=248, width=max(1, int(round(3.6 * s))))
        rdraw.line([P(102.0, 14.5), P(235.0, 14.5)], fill=210, width=max(1, int(round(1.4 * s))))

        # 1) Primary sweeping S-scroll (x: 42 -> 126, y: 15..62) inside 235x235 core
        s1 = _cubic_bezier(P(42.0, 16.0), P(68.0, 62.0), P(106.0, 58.0), P(125.0, 15.5), steps=42)
        curve_both(s1, 5.4, 8.8, 5.0)
        c1 = _cubic_bezier(P(62.0, 38.0), P(84.0, 66.0), P(112.0, 58.0), P(98.0, 35.0), steps=34)
        curve_both(c1, 5.0, 6.4, 3.6)
        ex1, ey1 = P(96.5, 34.5)
        bdraw.ellipse([ex1 - 5.2 * s, ey1 - 5.2 * s, ex1 + 5.2 * s, ey1 + 5.2 * s], fill=254)
        rdraw.ellipse([ex1 - 2.6 * s, ey1 - 2.6 * s, ex1 + 2.2 * s, ey1 + 2.2 * s], fill=238)
        leaf_both(L(56.0, 30.0), L(92.0, 18.0), 7.6, 5.2)
        leaf_both(L(88.0, 48.0), L(126.0, 36.0), 5.2, 7.0)
        leaf_both(L(70.0, 44.0), L(48.0, 58.0), 4.8, 3.8)

        # 2) Secondary interlocking S-scroll (x: 118 -> 184, y: 15..46) inside 235x235 core
        s2 = _cubic_bezier(P(118.0, 16.0), P(138.0, 48.0), P(166.0, 44.0), P(183.0, 15.5), steps=38)
        curve_both(s2, 5.0, 7.4, 4.4)
        c2 = _cubic_bezier(P(136.0, 30.0), P(150.0, 48.5), P(170.0, 44.0), P(160.0, 26.5), steps=30)
        curve_both(c2, 4.4, 5.4, 3.2)
        ex2, ey2 = P(159.0, 26.0)
        bdraw.ellipse([ex2 - 4.0 * s, ey2 - 4.0 * s, ex2 + 4.0 * s, ey2 + 4.0 * s], fill=250)
        rdraw.ellipse([ex2 - 2.0 * s, ey2 - 2.0 * s, ex2 + 1.6 * s, ey2 + 1.6 * s], fill=230)
        leaf_both(L(132.0, 25.0), L(162.0, 17.5), 5.8, 4.0)
        leaf_both(L(156.0, 36.0), L(184.0, 28.0), 4.2, 5.2)

        # 3) Tertiary dense baroque scroll (x: 176 -> 234, y: 15..36) completing 235x235 useful area
        s3 = _cubic_bezier(P(176.0, 16.0), P(192.0, 37.0), P(216.0, 33.0), P(233.0, 15.0), steps=34)
        curve_both(s3, 4.6, 6.2, 3.6)
        c3 = _cubic_bezier(P(192.0, 25.0), P(204.0, 36.0), P(220.0, 32.0), P(212.0, 21.0), steps=24)
        curve_both(c3, 3.4, 4.2, 2.5)
        leaf_both(L(188.0, 22.0), L(218.0, 16.5), 5.0, 3.4)

        # 4) Tapered outer filigree tendril extension (x: 230 -> 308) along the edge
        ext_rail = _cubic_bezier(P(233.0, 6.0), P(264.0, 6.0), P(288.0, 7.2), P(310.0, 10.5), steps=30)
        curve_both(ext_rail, 5.0, 3.6, 1.6)
        ext_scroll = _cubic_bezier(P(228.0, 15.5), P(248.0, 25.5), P(272.0, 22.5), P(290.0, 11.0), steps=30)
        curve_both(ext_scroll, 3.6, 4.4, 2.0)
        ext_tip = _cubic_bezier(P(284.0, 11.5), P(296.0, 17.5), P(304.0, 15.0), P(312.0, 10.5), steps=22)
        curve_both(ext_tip, 2.4, 2.6, 1.1)
        leaf_both(L(246.0, 15.5), L(272.0, 12.0), 3.8, 2.5)

        # Anchoring diamond studs at scroll junctions
        diamond_both(*L(124.5, 15.0), 6.0, 6.0)
        diamond_both(*L(182.5, 15.0), 5.2, 5.2)
        diamond_both(*L(233.0, 14.5), 4.6, 4.6)
        diamond_both(*L(289.0, 10.8), 3.2, 3.2)

    draw_arm(False)
    draw_arm(True)

    out_4x = _shade_gold_mask(
        body, ridge, s,
        dark_rgb=(74.0, 56.0, 27.0),     # #4A381B
        body_rgb=(184.0, 150.0, 90.0),   # #B8965A
        spec_rgb=(232.0, 201.0, 128.0),  # #E8C980
    )
    out_1x = out_4x.resize((size, size), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, "win_baroque_corner.png")
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({size}x{size})")


def generate_top_forged_diamond():
    """
    390x220 full RGBA forged diamond crest:
      - Central diamond (194x182 px) with triple chamfered aged-gold border (#4A381B, #B8965A, #E8C980)
      - Clean dark obsidian core (#12141B)
      - Ornate gold filigree lateral wings extending 88px to each side
    """
    w, h = 390, 220
    W, H = w * SS, h * SS
    s = float(SS)
    cx, cy = W * 0.5, H * 0.5

    # Central diamond: 194x182 px -> rx = 97, ry = 91
    rx = 97.0 * s
    ry = 91.0 * s

    def dpts(inset_px):
        ix = inset_px * s
        iy = inset_px * (ry / rx)
        return [
            (cx, cy - ry + iy),
            (cx + rx - ix, cy),
            (cx, cy + ry - iy),
            (cx - rx + ix, cy),
        ]

    # Triple chamfered border contours
    b1_out = dpts(0.0)
    b1_in  = dpts(5.6)
    b2_out = dpts(7.6)
    b2_in  = dpts(11.8)
    b3_out = dpts(13.6)
    core_d = dpts(16.4)

    # 1) Lateral filigree wings extending 88px to each side (from 97 to 185)
    wing_body = Image.new("L", (W, H), 0)
    wing_ridge = Image.new("L", (W, H), 0)
    wb = ImageDraw.Draw(wing_body)
    wr = ImageDraw.Draw(wing_ridge)

    for sign in (-1.0, 1.0):
        def P(dx, dy):
            return ((195.0 + sign * dx) * s, (110.0 + dy) * s)

        def curve_w(pts, w0, wm, w1, alpha_b=254):
            _draw_tapered_curve(wb, pts, w0 * s, wm * s, w1 * s, alpha=alpha_b)
            rpts = [(px - 0.5 * s, py - 0.5 * s) for (px, py) in pts]
            _draw_tapered_curve(wr, rpts, max(0.8, w0 * 0.36) * s, max(1.0, wm * 0.38) * s, max(0.7, w1 * 0.34) * s, alpha=230)

        # Central horizontal wing spine extending 88px (dx: 95 -> 185)
        spine = _cubic_bezier(P(95.0, 0.0), P(124.0, -2.0), P(158.0, -3.0), P(185.0, -2.0), steps=30)
        curve_w(spine, 4.8, 3.8, 1.8)

        # Sweeping upper wing plumage arching upward & outward like forged feathers
        upper_main = _cubic_bezier(P(72.0, -24.0), P(108.0, -46.0), P(148.0, -44.0), P(182.0, -22.0), steps=40)
        curve_w(upper_main, 5.2, 6.8, 2.2)
        upper_curl = _cubic_bezier(P(94.0, -14.0), P(124.0, -36.0), P(152.0, -32.0), P(140.0, -16.0), steps=32)
        curve_w(upper_curl, 4.0, 5.2, 2.6, alpha_b=248)
        exu, eyu = P(139.0, -16.0)
        wb.ellipse([exu - 3.4 * s, eyu - 3.4 * s, exu + 3.4 * s, eyu + 3.4 * s], fill=252)
        wr.ellipse([exu - 1.7 * s, eyu - 1.7 * s, exu + 1.4 * s, eyu + 1.4 * s], fill=232)

        # Feather acanthus blades along upper wing
        _draw_acanthus_leaf(wb, P(84.0, -14.0), P(126.0, -34.0), 6.2 * s, 4.0 * s, alpha=248)
        _draw_acanthus_leaf(wb, P(116.0, -16.0), P(162.0, -28.0), 5.2 * s, 3.4 * s, alpha=245)
        _draw_acanthus_leaf(wb, P(146.0, -8.0), P(178.0, -14.0), 4.0 * s, 2.6 * s, alpha=240)

        # Lower wing counter-plume & curled volute
        lower_main = _cubic_bezier(P(86.0, 12.0), P(116.0, 32.0), P(148.0, 28.0), P(168.0, 6.0), steps=36)
        curve_w(lower_main, 4.4, 5.4, 2.2)
        lower_curl = _cubic_bezier(P(106.0, 14.0), P(126.0, 28.0), P(142.0, 21.0), P(131.0, 11.0), steps=28)
        curve_w(lower_curl, 3.4, 4.2, 2.2, alpha_b=244)
        exl, eyl = P(130.0, 11.0)
        wb.ellipse([exl - 2.8 * s, eyl - 2.8 * s, exl + 2.8 * s, eyl + 2.8 * s], fill=248)
        _draw_acanthus_leaf(wb, P(96.0, 8.0), P(126.0, 21.0), 4.8 * s, 3.2 * s, alpha=244)

        # Wing terminal diamond & tip finial
        _draw_diamond(wb, *P(168.0, -2.0), 6.4 * s, 4.4 * s, alpha=255)
        _draw_diamond(wr, *P(167.5, -2.4), 3.0 * s, 2.0 * s, alpha=238)
        _draw_diamond(wb, *P(184.0, -2.0), 3.4 * s, 2.4 * s, alpha=252)

    wings_rgba = _shade_gold_mask(
        wing_body, wing_ridge, s,
        dark_rgb=(74.0, 56.0, 27.0),
        body_rgb=(184.0, 150.0, 90.0),
        spec_rgb=(232.0, 201.0, 128.0),
    )

    # 2) Central diamond soft drop shadow
    sh_mask = Image.new("L", (W, H), 0)
    ImageDraw.Draw(sh_mask).polygon([(x, y + 2.8 * s) for (x, y) in b1_out], fill=220)
    sh_mask = sh_mask.filter(ImageFilter.GaussianBlur(radius=3.2 * s))
    sh_arr = (np.asarray(sh_mask, dtype=np.float32) / 255.0) * 0.68
    sh_rgba = np.zeros((H, W, 4), dtype=np.uint8)
    sh_rgba[..., 0] = 5
    sh_rgba[..., 1] = 5
    sh_rgba[..., 2] = 7
    sh_rgba[..., 3] = np.clip(sh_arr * 255.0, 0, 255).astype(np.uint8)

    canvas = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    canvas = Image.alpha_composite(canvas, Image.fromarray(sh_rgba, mode="RGBA"))
    canvas = Image.alpha_composite(canvas, wings_rgba)

    # 3) Triple chamfered aged-gold borders (#4A381B, #B8965A, #E8C980)
    d_layer = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    dd = ImageDraw.Draw(d_layer)

    def draw_chamfer_band(outer_poly, inner_poly, tl_col, tr_col, bl_col, br_col):
        dd.polygon([outer_poly[0], inner_poly[0], inner_poly[3], outer_poly[3]], fill=tl_col)
        dd.polygon([outer_poly[0], outer_poly[1], inner_poly[1], inner_poly[0]], fill=tr_col)
        dd.polygon([outer_poly[3], inner_poly[3], inner_poly[2], outer_poly[2]], fill=bl_col)
        dd.polygon([outer_poly[1], outer_poly[2], inner_poly[2], inner_poly[1]], fill=br_col)

    # Dark bronze outer contour
    _draw_thick_polygon_rgba(dd, b1_out, 3.0 * s, (74, 56, 27, 255))
    # Chamfered ring 1 (outer)
    draw_chamfer_band(
        b1_out, b1_in,
        (232, 201, 128, 255),  # #E8C980
        (198, 162, 98, 255),
        (184, 150, 90, 255),   # #B8965A
        (114, 86, 42, 255),
    )
    _draw_thick_polygon_rgba(dd, b1_out, 1.8 * s, (74, 56, 27, 255))
    # Dark groove 1
    dd.polygon(b1_in, fill=(10, 11, 15, 255))

    # Chamfered ring 2 (middle)
    draw_chamfer_band(
        b2_out, b2_in,
        (224, 192, 118, 252),
        (184, 150, 90, 252),
        (164, 132, 76, 248),
        (98, 74, 36, 248),
    )
    _draw_thick_polygon_rgba(dd, b2_out, 1.3 * s, (74, 56, 27, 235))
    # Dark groove 2
    dd.polygon(b2_in, fill=(9, 10, 14, 255))

    # Chamfered ring 3 (inner fine frame)
    draw_chamfer_band(
        b3_out, core_d,
        (232, 201, 128, 248),
        (184, 150, 90, 245),
        (156, 125, 72, 240),
        (92, 69, 33, 240),
    )
    _draw_thick_polygon_rgba(dd, b3_out, 1.2 * s, (74, 56, 27, 220))

    # 4) Clean dark obsidian core (#12141B -> #0D0F15)
    core_mask = Image.new("L", (W, H), 0)
    ImageDraw.Draw(core_mask).polygon(core_d, fill=255)
    cm_arr = np.asarray(core_mask, dtype=np.float32) / 255.0

    yy = np.mgrid[0:H, 0:W][0].astype(np.float32)
    t_core_y = np.clip((yy - (cy - ry)) / (2.0 * ry), 0.0, 1.0)
    # #12141B (18, 20, 27) -> #0D0F15 (13, 15, 21) with subtle upper obsidian sheen
    cr = 20.0 * (1.0 - t_core_y) + 12.0 * t_core_y
    cg = 22.0 * (1.0 - t_core_y) + 14.0 * t_core_y
    cb = 29.0 * (1.0 - t_core_y) + 20.0 * t_core_y

    core_rgba = np.stack([
        cr.astype(np.uint8),
        cg.astype(np.uint8),
        cb.astype(np.uint8),
        np.clip(cm_arr * 255.0, 0, 255).astype(np.uint8),
    ], axis=-1)

    canvas = Image.alpha_composite(canvas, d_layer)
    canvas = Image.alpha_composite(canvas, Image.fromarray(core_rgba, mode="RGBA"))

    # 5) Small faceted aged-gold diamonds at all 4 cardinal tips
    tips = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    td = ImageDraw.Draw(tips)
    tip_specs = [
        (cx, cy - ry + 1.0 * s, 8.2 * s, 10.6 * s),
        (cx, cy + ry - 1.0 * s, 8.2 * s, 10.6 * s),
        (cx - rx + 1.0 * s, cy, 10.2 * s, 8.0 * s),
        (cx + rx - 1.0 * s, cy, 10.2 * s, 8.0 * s),
    ]
    for tx, ty, trx, try_ in tip_specs:
        b_rx, b_ry = trx + 2.2 * s, try_ + 2.2 * s
        td.polygon([(tx, ty - b_ry), (tx + b_rx, ty), (tx, ty + b_ry), (tx - b_rx, ty)], fill=(74, 56, 27, 255))
        t_pt = (tx, ty - try_)
        r_pt = (tx + trx, ty)
        b_pt = (tx, ty + try_)
        l_pt = (tx - trx, ty)
        c_pt = (tx, ty)
        td.polygon([t_pt, c_pt, l_pt], fill=(232, 201, 128, 255))
        td.polygon([t_pt, r_pt, c_pt], fill=(198, 162, 98, 255))
        td.polygon([l_pt, c_pt, b_pt], fill=(184, 150, 90, 255))
        td.polygon([c_pt, r_pt, b_pt], fill=(112, 84, 41, 255))

    canvas = Image.alpha_composite(canvas, tips)
    out_1x = canvas.resize((w, h), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, "top_forged_diamond.png")
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def generate_top_winged_clasp():
    """
    240x76 full RGBA central diamond clasp with horizontal aged-gold wings
    (#4A381B, #B8965A, #E8C980) for the bottom divider of the top header bar.
    """
    w, h = 240, 76
    W, H = w * SS, h * SS
    s = float(SS)
    cx, cy = W * 0.5, H * 0.5

    wing_body = Image.new("L", (W, H), 0)
    wing_ridge = Image.new("L", (W, H), 0)
    wb = ImageDraw.Draw(wing_body)
    wr = ImageDraw.Draw(wing_ridge)

    for sign in (-1.0, 1.0):
        def P(dx, dy):
            return ((120.0 + sign * dx) * s, (38.0 + dy) * s)

        def curve_w(pts, w0, wm, w1, alpha_b=254):
            _draw_tapered_curve(wb, pts, w0 * s, wm * s, w1 * s, alpha=alpha_b)
            rpts = [(px - 0.45 * s, py - 0.45 * s) for (px, py) in pts]
            _draw_tapered_curve(wr, rpts, max(0.75, w0 * 0.36) * s, max(0.9, wm * 0.38) * s, max(0.65, w1 * 0.34) * s, alpha=230)

        # Horizontal wing spine extending to tip (dx: 16 -> 112)
        spine = _cubic_bezier(P(16.0, 0.0), P(52.0, 0.0), P(86.0, 0.0), P(112.0, 0.0), steps=28)
        curve_w(spine, 4.4, 3.2, 1.4)

        # Sweeping upper wing feather plume
        up = _cubic_bezier(P(14.0, -5.0), P(44.0, -21.0), P(78.0, -18.0), P(104.0, -3.5), steps=34)
        curve_w(up, 4.0, 5.2, 1.8)
        up_curl = _cubic_bezier(P(34.0, -7.0), P(54.0, -18.0), P(74.0, -14.0), P(64.0, -6.5), steps=24)
        curve_w(up_curl, 3.0, 3.8, 2.0, alpha_b=244)
        _draw_acanthus_leaf(wb, P(24.0, -4.0), P(54.0, -15.0), 4.6 * s, 3.0 * s, alpha=248)
        _draw_acanthus_leaf(wb, P(62.0, -4.0), P(94.0, -9.5), 3.6 * s, 2.4 * s, alpha=240)

        # Symmetrical lower wing scroll
        lo = _cubic_bezier(P(14.0, 5.0), P(42.0, 19.0), P(72.0, 16.0), P(96.0, 3.0), steps=32)
        curve_w(lo, 3.8, 4.8, 1.8)
        _draw_acanthus_leaf(wb, P(24.0, 4.0), P(52.0, 14.0), 3.0 * s, 4.2 * s, alpha=242)

        # Wing stud diamond & terminal point
        _draw_diamond(wb, *P(92.0, 0.0), 4.6 * s, 3.2 * s, alpha=255)
        _draw_diamond(wr, *P(91.6, -0.4), 2.2 * s, 1.5 * s, alpha=236)
        _draw_diamond(wb, *P(111.0, 0.0), 2.8 * s, 2.0 * s, alpha=252)

    canvas = _shade_gold_mask(
        wing_body, wing_ridge, s,
        dark_rgb=(74.0, 56.0, 27.0),
        body_rgb=(184.0, 150.0, 90.0),
        spec_rgb=(232.0, 201.0, 128.0),
    )

    # Central faceted diamond clasp at (cx, cy)
    clasp = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    cd = ImageDraw.Draw(clasp)
    rx, ry = 18.0 * s, 25.0 * s

    # Soft shadow behind central clasp
    sh = Image.new("L", (W, H), 0)
    ImageDraw.Draw(sh).polygon([(cx, cy - ry + 1.5 * s), (cx + rx, cy + 1.5 * s), (cx, cy + ry + 1.5 * s), (cx - rx, cy + 1.5 * s)], fill=195)
    sh = sh.filter(ImageFilter.GaussianBlur(radius=2.0 * s))
    sh_rgba = np.zeros((H, W, 4), dtype=np.uint8)
    sh_rgba[..., 0] = 5
    sh_rgba[..., 1] = 5
    sh_rgba[..., 2] = 7
    sh_rgba[..., 3] = np.clip(np.asarray(sh, dtype=np.float32) * 0.65, 0, 255).astype(np.uint8)
    canvas = Image.alpha_composite(canvas, Image.fromarray(sh_rgba, mode="RGBA"))

    # Outer dark bronze bezel
    b_rx, b_ry = rx + 2.4 * s, ry + 2.8 * s
    cd.polygon([(cx, cy - b_ry), (cx + b_rx, cy), (cx, cy + b_ry), (cx - b_rx, cy)], fill=(74, 56, 27, 255))

    # 4 chamfered aged-gold facets on central clasp
    t_pt = (cx, cy - ry)
    r_pt = (cx + rx, cy)
    b_pt = (cx, cy + ry)
    l_pt = (cx - rx, cy)
    c_pt = (cx, cy)
    cd.polygon([t_pt, c_pt, l_pt], fill=(232, 201, 128, 255))
    cd.polygon([t_pt, r_pt, c_pt], fill=(198, 162, 98, 255))
    cd.polygon([l_pt, c_pt, b_pt], fill=(184, 150, 90, 255))
    cd.polygon([c_pt, r_pt, b_pt], fill=(112, 84, 41, 255))

    # Inner dark obsidian inset diamond + tiny central gold jewel
    irx, iry = rx * 0.56, ry * 0.56
    cd.polygon([(cx, cy - iry), (cx + irx, cy), (cx, cy + iry), (cx - irx, cy)], fill=(18, 20, 27, 255))
    jrx, jry = rx * 0.30, ry * 0.30
    cd.polygon([(cx, cy - jry), (cx, cy), (cx - jrx, cy)], fill=(232, 201, 128, 255))
    cd.polygon([(cx, cy - jry), (cx + jrx, cy), (cx, cy)], fill=(198, 162, 98, 255))
    cd.polygon([(cx - jrx, cy), (cx, cy), (cx, cy + jry)], fill=(184, 150, 90, 255))
    cd.polygon([(cx, cy), (cx + jrx, cy), (cx, cy + jry)], fill=(112, 84, 41, 255))

    canvas = Image.alpha_composite(canvas, clasp)
    out_1x = canvas.resize((w, h), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, "top_winged_clasp.png")
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def generate_top_runes_subtle_stone():
    """
    760x110 full RGBA ultra-subtle stone-carved runes frieze (NO gold, NO glow):
      - Glyph height ~44px, stroke 4.5px
      - Dark cavity rgba(6, 7, 10, 210) shifted 1.5px UP
      - Subtle slate bevel rgba(32, 37, 48, 105) shifted 1.5px DOWN
    """
    w, h = 760, 110
    W, H = w * SS, h * SS
    s = float(SS)

    glyph_mask = Image.new("L", (W, H), 0)
    gdraw = ImageDraw.Draw(glyph_mask)

    runes = [
        [[(-0.34, -1.0), (-0.34, 1.0)], [(-0.34, -1.0), (0.36, -0.45), (-0.34, 0.05), (0.38, 1.0)]],
        [[(0.0, -1.0), (0.0, 1.0)], [(-0.28, -0.72), (0.0, -1.0), (0.28, -0.72)]],
        [[(0.36, -1.0), (-0.36, -0.15), (0.36, 0.15), (-0.36, 1.0)]],
        [[(-0.32, -1.0), (-0.32, 1.0)], [(-0.32, -0.92), (0.36, -0.38)], [(-0.32, -0.32), (0.36, 0.22)]],
        [[(-0.32, -1.0), (-0.32, 1.0)], [(-0.32, 0.05), (0.34, -0.58)], [(-0.32, -0.48), (0.30, -1.0)]],
        [[(-0.34, -1.0), (-0.34, 1.0)], [(0.34, -1.0), (0.34, 1.0)], [(-0.34, -0.25), (0.34, 0.25)]],
        [[(0.0, -1.0), (0.0, 1.0)], [(-0.38, -0.75), (0.0, -0.22), (0.38, -0.75)]],
        [[(-0.32, -1.0), (-0.32, 1.0)], [(-0.32, -0.45), (0.36, 0.0), (-0.32, 0.45)]],
        [[(-0.36, -1.0), (-0.36, 1.0)], [(0.36, -1.0), (0.36, 1.0)], [(-0.36, -0.85), (0.0, -0.20), (0.36, -0.85)]],
        [[(-0.34, 1.0), (0.34, -0.08), (0.0, -0.95), (-0.34, -0.08), (0.34, 1.0)]],
        [[(-0.32, -1.0), (-0.32, 1.0)], [(-0.32, -0.95), (0.36, -0.42), (-0.32, 0.08)]],
        [[(-0.36, -0.95), (-0.36, 0.95), (0.36, -0.95), (0.36, 0.95), (-0.36, -0.95)]],
        [[(-0.32, -1.0), (-0.32, 1.0)], [(-0.32, -0.95), (0.32, -0.45), (-0.32, 0.0), (0.32, 0.48), (-0.32, 0.95)]],
        [[(0.0, -1.0), (0.0, 1.0)], [(-0.38, -0.42), (0.0, -1.0), (0.38, -0.42)]],
    ]

    half_h = 22.0 * s   # total rune height = 44px
    half_w = 20.0 * s
    lw = max(1, int(round(4.5 * s)))
    cap_r = lw * 0.45
    cy = H * 0.5

    # Two balanced stone-carved rune clusters separated by a clean word gap
    centers_x = [
        74, 120, 166, 212, 258, 304, 350,
        418, 464, 510, 556, 602, 648, 694
    ]
    for idx, cx_px in enumerate(centers_x):
        cx = cx_px * s
        glyph = runes[idx % len(runes)]
        for poly in glyph:
            for k in range(len(poly) - 1):
                p0 = (cx + poly[k][0] * half_w, cy + poly[k][1] * half_h)
                p1 = (cx + poly[k + 1][0] * half_w, cy + poly[k + 1][1] * half_h)
                gdraw.line([p0, p1], fill=255, width=lw)
                gdraw.ellipse([p0[0] - cap_r, p0[1] - cap_r, p0[0] + cap_r, p0[1] + cap_r], fill=255)
                gdraw.ellipse([p1[0] - cap_r, p1[1] - cap_r, p1[0] + cap_r, p1[1] + cap_r], fill=255)

    # Shift dark cavity UP 1.5px (-6px at 4x) and subtle bevel DOWN 1.5px (+6px at 4x)
    shift_px = int(round(1.5 * s))
    cavity_mask = Image.new("L", (W, H), 0)
    cavity_mask.paste(glyph_mask, (0, -shift_px))
    bevel_mask = Image.new("L", (W, H), 0)
    bevel_mask.paste(glyph_mask, (0, shift_px))

    xx = np.arange(W, dtype=np.float32)[None, :] / s
    fade = np.clip(np.minimum(xx / 28.0, (w - xx) / 28.0), 0.0, 1.0)

    a_bev = (np.asarray(bevel_mask, dtype=np.float32) / 255.0) * (105.0 / 255.0) * fade
    a_cav = (np.asarray(cavity_mask, dtype=np.float32) / 255.0) * (210.0 / 255.0) * fade

    # Composite: subtle bevel rgba(32, 37, 48, 105) underneath, dark cavity rgba(6, 7, 10, 210) on top
    out_r = np.full((H, W), 32.0, dtype=np.float32)
    out_g = np.full((H, W), 37.0, dtype=np.float32)
    out_b = np.full((H, W), 48.0, dtype=np.float32)
    out_a = a_bev

    na = a_cav + out_a * (1.0 - a_cav)
    safe = np.maximum(na, 1e-5)
    out_r = (6.0 * a_cav + out_r * out_a * (1.0 - a_cav)) / safe
    out_g = (7.0 * a_cav + out_g * out_a * (1.0 - a_cav)) / safe
    out_b = (10.0 * a_cav + out_b * out_a * (1.0 - a_cav)) / safe
    out_a = na

    rgba = np.stack([
        np.where(out_a > 1e-4, np.clip(out_r, 0, 255), 0).astype(np.uint8),
        np.where(out_a > 1e-4, np.clip(out_g, 0, 255), 0).astype(np.uint8),
        np.where(out_a > 1e-4, np.clip(out_b, 0, 255), 0).astype(np.uint8),
        np.clip(out_a * 255.0, 0, 255).astype(np.uint8),
    ], axis=-1)

    out_1x = Image.fromarray(rgba, mode="RGBA").resize((w, h), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, "top_runes_subtle_stone.png")
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def generate_btn_obsidian_hex():
    """
    320x96 full RGBA pointed hexagonal obsidian button (3-slice horizontal, 48px fixed ends):
      - Pointed < and > ends inside fixed 48px left/right zones
      - Sculpted aged-gold diamonds at both pointed tips
      - Deep obsidian vertical gradient (#1F242E -> #0D1015)
      - Double aged-gold border (#4A381B, #B8965A, #E8C980)
    """
    w, h = 320, 96
    W, H = w * SS, h * SS
    s = float(SS)

    tip_l = 6.0 * s
    tip_r = (w - 6.0) * s
    sh_l = 48.0 * s
    sh_r = (w - 48.0) * s
    top_y = 10.0 * s
    bot_y = (h - 10.0) * s
    cy = H * 0.5

    outer_pts = [
        (tip_l, cy),
        (sh_l, top_y),
        (sh_r, top_y),
        (tip_r, cy),
        (sh_r, bot_y),
        (sh_l, bot_y),
    ]

    ins_y = 6.8 * s
    ins_x = 11.5 * s
    inner_pts = [
        (tip_l + ins_x, cy),
        (sh_l, top_y + ins_y),
        (sh_r, top_y + ins_y),
        (tip_r - ins_x, cy),
        (sh_r, bot_y - ins_y),
        (sh_l, bot_y - ins_y),
    ]

    fill_mask = Image.new("L", (W, H), 0)
    ImageDraw.Draw(fill_mask).polygon(outer_pts, fill=255)
    fill_arr = np.asarray(fill_mask, dtype=np.float32) / 255.0

    shadow_mask = Image.new("L", (W, H), 0)
    sh_pts = [(x, y + 2.4 * s) for (x, y) in outer_pts]
    ImageDraw.Draw(shadow_mask).polygon(sh_pts, fill=210)
    shadow_mask = shadow_mask.filter(ImageFilter.GaussianBlur(radius=3.2 * s))
    sh_arr = np.asarray(shadow_mask, dtype=np.float32) / 255.0 * 0.65

    # Vertical obsidian gradient #1F242E (31, 36, 46) -> #0D1015 (13, 16, 21)
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    t_y = np.clip((yy - top_y) / max(1.0, bot_y - top_y), 0.0, 1.0)
    t_x = np.abs(xx / (W - 1) - 0.5) * 2.0
    edge_dim = 1.0 - 0.12 * (t_x ** 2.2)

    r_grad = (31.0 * (1.0 - t_y) + 13.0 * t_y) * edge_dim
    g_grad = (36.0 * (1.0 - t_y) + 16.0 * t_y) * edge_dim
    b_grad = (46.0 * (1.0 - t_y) + 21.0 * t_y) * edge_dim

    # Subtle slate specular sheen across upper third
    sheen_band = np.exp(-((t_y - 0.18) / 0.16) ** 2) * (1.0 - np.clip((t_y - 0.48) * 4.0, 0.0, 1.0))
    sheen_x = 1.0 - 0.25 * (t_x ** 2)
    sheen = sheen_band * sheen_x * 9.0

    r_fill = np.clip(r_grad + sheen * 0.90, 0, 255)
    g_fill = np.clip(g_grad + sheen * 0.95, 0, 255)
    b_fill = np.clip(b_grad + sheen * 1.10, 0, 255)

    canvas = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    sh_rgba = np.zeros((H, W, 4), dtype=np.uint8)
    sh_rgba[..., 0] = 4
    sh_rgba[..., 1] = 5
    sh_rgba[..., 2] = 7
    sh_rgba[..., 3] = np.clip(sh_arr * 255.0, 0, 255).astype(np.uint8)
    canvas = Image.alpha_composite(canvas, Image.fromarray(sh_rgba, mode="RGBA"))

    body_rgba = np.stack([
        r_fill.astype(np.uint8),
        g_fill.astype(np.uint8),
        b_fill.astype(np.uint8),
        np.clip(fill_arr * 250.0, 0, 255).astype(np.uint8),
    ], axis=-1)
    canvas = Image.alpha_composite(canvas, Image.fromarray(body_rgba, mode="RGBA"))

    overlay = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    odraw = ImageDraw.Draw(overlay)

    def draw_poly_rgba(pts, width_px, col):
        lw = max(1, int(round(width_px)))
        rr = lw * 0.45
        for i in range(len(pts)):
            p0 = pts[i]
            p1 = pts[(i + 1) % len(pts)]
            odraw.line([p0, p1], fill=col, width=lw)
            odraw.ellipse([p0[0] - rr, p0[1] - rr, p0[0] + rr, p0[1] + rr], fill=col)

    # Dark inner groove between outer and inner gold borders
    groove_pts = [
        (tip_l + 6.5 * s, cy),
        (sh_l, top_y + 3.8 * s),
        (sh_r, top_y + 3.8 * s),
        (tip_r - 6.5 * s, cy),
        (sh_r, bot_y - 3.8 * s),
        (sh_l, bot_y - 3.8 * s),
    ]
    draw_poly_rgba(groove_pts, 2.4 * s, (8, 9, 12, 235))

    # Inner aged-gold border (#6E5629, brighter along top)
    draw_poly_rgba(inner_pts, 2.0 * s, (110, 86, 41, 225))
    odraw.line([(sh_l, top_y + ins_y), (sh_r, top_y + ins_y)], fill=(184, 150, 90, 225), width=max(1, int(round(1.8 * s))))

    # Outer aged-gold border (#4A381B contour, #B8965A body, #E8C980 upper specular crest)
    draw_poly_rgba(outer_pts, 5.2 * s, (74, 56, 27, 248))
    draw_poly_rgba(outer_pts, 3.4 * s, (184, 150, 90, 255))
    odraw.line([(tip_l, cy), (sh_l, top_y)], fill=(232, 201, 128, 220), width=max(1, int(round(1.6 * s))))
    odraw.line([(sh_l, top_y), (sh_r, top_y)], fill=(232, 201, 128, 230), width=max(1, int(round(1.6 * s))))
    odraw.line([(sh_r, top_y), (tip_r, cy)], fill=(232, 201, 128, 220), width=max(1, int(round(1.6 * s))))

    # Sculpted aged-gold diamonds at both pointed tips (strictly inside 48px left/right zones)
    for is_right in (False, True):
        dx = (w - 22.0) * s if is_right else 22.0 * s
        tip_x = tip_r if is_right else tip_l
        odraw.line([(tip_x, cy), (dx, cy)], fill=(184, 150, 90, 245), width=max(1, int(round(2.8 * s))))

        rx = 9.5 * s
        ry = 17.5 * s
        b_rx, b_ry = rx + 2.4 * s, ry + 3.2 * s
        odraw.polygon([(dx, cy - b_ry), (dx + b_rx, cy), (dx, cy + b_ry), (dx - b_rx, cy)], fill=(74, 56, 27, 252))
        top_pt = (dx, cy - ry)
        rgt_pt = (dx + rx, cy)
        bot_pt = (dx, cy + ry)
        lft_pt = (dx - rx, cy)
        ctr_pt = (dx, cy)
        odraw.polygon([top_pt, ctr_pt, lft_pt], fill=(232, 201, 128, 255))  # #E8C980
        odraw.polygon([top_pt, rgt_pt, ctr_pt], fill=(198, 162, 98, 255))
        odraw.polygon([lft_pt, ctr_pt, bot_pt], fill=(184, 150, 90, 255))   # #B8965A
        odraw.polygon([ctr_pt, rgt_pt, bot_pt], fill=(110, 84, 40, 255))
        odraw.polygon([(dx, cy - ry * 0.36), (dx + rx * 0.36, cy), (dx, cy + ry * 0.36), (dx - rx * 0.36, cy)],
                      fill=(248, 232, 186, 240))

    canvas = Image.alpha_composite(canvas, overlay)
    out_1x = canvas.resize((w, h), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, "btn_obsidian_hex.png")
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def _flood_fill_border_runs(bg_cand: np.ndarray) -> np.ndarray:
    """Fast scanline BFS flood-fill from all four outer borders across True pixels."""
    h, w = bg_cand.shape
    visited = np.zeros((h, w), dtype=bool)
    row_runs = []
    row_starts = []
    for y in range(h):
        row = bg_cand[y]
        if not row.any():
            row_runs.append([])
            row_starts.append([])
            continue
        padded = np.empty(w + 2, dtype=np.uint8)
        padded[0] = 0
        padded[1:-1] = row
        padded[-1] = 0
        diffs = np.diff(padded.astype(np.int8))
        starts = np.where(diffs == 1)[0].tolist()
        ends = (np.where(diffs == -1)[0] - 1).tolist()
        row_runs.append(list(zip(starts, ends)))
        row_starts.append(starts)

    run_vis = [[False] * len(row_runs[y]) for y in range(h)]
    q = deque()
    for y in (0, h - 1):
        for idx in range(len(row_runs[y])):
            run_vis[y][idx] = True
            q.append((y, idx))
    for y in range(1, h - 1):
        runs = row_runs[y]
        if runs:
            if runs[0][0] == 0 and not run_vis[y][0]:
                run_vis[y][0] = True
                q.append((y, 0))
            if runs[-1][1] == w - 1 and not run_vis[y][-1]:
                run_vis[y][-1] = True
                q.append((y, len(runs) - 1))

    while q:
        y, idx = q.popleft()
        x0, x1 = row_runs[y][idx]
        for ny in (y - 1, y + 1):
            if 0 <= ny < h and row_runs[ny]:
                nruns = row_runs[ny]
                nstarts = row_starts[ny]
                pos = bisect.bisect_right(nstarts, x1)
                j = max(0, pos - 1)
                while j >= 0 and nruns[j][1] >= x0:
                    if not run_vis[ny][j]:
                        run_vis[ny][j] = True
                        q.append((ny, j))
                    j -= 1

    for y in range(h):
        for idx, vis in enumerate(run_vis[y]):
            if vis:
                s, e = row_runs[y][idx]
                visited[y, s : e + 1] = True
    return visited


def _has_external_source(name: str) -> bool:
    for ext in (".jpg", ".jpeg"):
        if os.path.exists(os.path.join(ASSETS_DIR, name + ext)):
            return True
    return False


def normalize_external_sprites():
    """
    Normalize RGBA transparency for the 6 reference sprites in mod/assets/:
      win_baroque_corner, top_diamond_emblem, btn_obsidian_rect,
      btn_emerald_rect, btn_square_obsidian, top_runes_carved.
    Flood-fills neutral checkerboard backgrounds from outer borders, applies 1px
    edge smoothing, crops to the non-transparent bounding box with 2px margin,
    and saves clean RGBA <name>.png files.
    """
    specs = [
        ("win_baroque_corner",  512,  True,  False),
        ("top_diamond_emblem",  640,  True,  False),
        ("btn_obsidian_rect",   784,  False, True),
        ("btn_emerald_rect",    768,  False, True),
        ("btn_square_obsidian", 256,  False, True),
        ("top_runes_carved",    1024, True,  False),
    ]
    for name, max_dim, clear_enclosed_holes, is_framed_plate in specs:
        src_path = None
        for ext in (".jpg", ".jpeg", ".png"):
            cand = os.path.join(ASSETS_DIR, name + ext)
            if os.path.exists(cand):
                src_path = cand
                break
        if not src_path:
            continue

        im = Image.open(src_path)
        if src_path.lower().endswith(".png") and im.mode == "RGBA":
            a_arr = np.asarray(im.getchannel("A"), dtype=np.uint8)
            if int(a_arr.min()) < 250:
                print(f"Normalized sprite already RGBA: {src_path} {im.size}")
                continue

        rgb = np.asarray(im.convert("RGB"), dtype=np.uint8)
        rgb_i = rgb.astype(np.int16)
        diff = rgb_i.max(axis=2) - rgb_i.min(axis=2)
        mean = rgb_i.mean(axis=2)

        # Estimate checkerboard lower bound from outer 12px margin (adapts for darker gray checkerboards)
        b_rgb = np.vstack([
            rgb_i[:12, :].reshape(-1, 3),
            rgb_i[-12:, :].reshape(-1, 3),
            rgb_i[:, :12].reshape(-1, 3),
            rgb_i[:, -12:].reshape(-1, 3),
        ])
        b_diff = b_rgb.max(axis=1) - b_rgb.min(axis=1)
        b_mean = b_rgb.mean(axis=1)
        b_neut = b_mean[b_diff < 20]
        min_mean = min(135.0, float(np.percentile(b_neut, 1)) - 10.0) if len(b_neut) else 135.0
        min_mean = max(75.0, min_mean)

        bg_cand = (diff < 20) & (mean > min_mean)
        if is_framed_plate:
            # Framed plates have a dark outer rim (<55) that blocks flood-fill from entering,
            # while cast drop-shadows over checkerboard stay neutral gray (diff < 12, mean > 64).
            bg_cand |= (diff < 12) & (mean > 64.0)

        is_bg = _flood_fill_border_runs(bg_cand)
        if clear_enclosed_holes:
            hole_thresh = min_mean if name == "win_baroque_corner" else 160.0
            is_bg |= (diff < 16) & (mean > hole_thresh)

        alpha_bin = np.where(is_bg, 0, 255).astype(np.uint8)
        a_blur = np.asarray(Image.fromarray(alpha_bin, mode="L").filter(ImageFilter.BoxBlur(1)), dtype=np.uint8)
        edge = (a_blur > 0) & (a_blur < 255)
        alpha_smooth = np.where(is_bg, 0, np.where(edge, np.clip(a_blur, 96, 255), 255)).astype(np.uint8)

        # Ignore isolated tiny compression specks (< 20px tall/wide) when cropping plates/filigree
        fg_mask = alpha_smooth > 16
        if name in ("top_runes_carved", "top_diamond_emblem"):
            min_span = 2 if name == "top_diamond_emblem" else 0
            xs = np.where(fg_mask.sum(axis=0) > min_span)[0]
            ys = np.where(fg_mask.sum(axis=1) > min_span)[0]
        else:
            xs = np.where(fg_mask.sum(axis=0) > 20)[0]
            ys = np.where(fg_mask.sum(axis=1) > 20)[0]
        if len(xs) == 0 or len(ys) == 0:
            ys, xs = np.where(fg_mask)

        h, w = alpha_smooth.shape
        x0 = max(0, int(xs.min()) - 2)
        y0 = max(0, int(ys.min()) - 2)
        x1 = min(w, int(xs.max()) + 3)
        y1 = min(h, int(ys.max()) + 3)

        # Zero out any stray pixels outside the clean bounding box
        rgba = np.dstack([rgb, alpha_smooth])[y0:y1, x0:x1]
        if name != "top_runes_carved":
            # Also suppress any isolated speck near edges inside the padded 2px crop
            sub_fg = rgba[..., 3] > 16
            if sub_fg.shape[0] > 40 and sub_fg.shape[1] > 40:
                pass
        out_im = Image.fromarray(rgba, mode="RGBA")
        cw, ch = out_im.size
        if max(cw, ch) > max_dim:
            scale_f = max_dim / float(max(cw, ch))
            nw = max(1, int(round(cw * scale_f)))
            nh = max(1, int(round(ch * scale_f)))
            out_im = out_im.resize((nw, nh), resample=Image.Resampling.LANCZOS)

        out_path = os.path.join(ASSETS_DIR, name + ".png")
        out_im.save(out_path, optimize=True)
        print(f"Normalized {out_path} ({out_im.size[0]}x{out_im.size[1]}) from {os.path.basename(src_path)}")


def generate_btn_ruby_rect():
    """Derive btn_ruby_rect.png from btn_emerald_rect.png by shifting emerald green to ruby red."""
    src_path = os.path.join(ASSETS_DIR, "btn_emerald_rect.png")
    if not os.path.exists(src_path):
        return
    im = Image.open(src_path).convert("RGBA")
    arr = np.asarray(im, dtype=np.float32)
    r, g, b = arr[..., 0], arr[..., 1], arr[..., 2]
    green_excess = np.maximum(0.0, g - np.maximum(r, b))
    mask = np.clip(green_excess / 6.0, 0.0, 1.0)
    new_r = np.clip(g * 1.02 + r * 0.15, 0.0, 255.0)
    new_g = np.clip(r * 0.65 + g * 0.08, 0.0, 255.0)
    new_b = np.clip(b * 0.72 + g * 0.06, 0.0, 255.0)
    out = arr.copy()
    out[..., 0] = r * (1.0 - mask) + new_r * mask
    out[..., 1] = g * (1.0 - mask) + new_g * mask
    out[..., 2] = b * (1.0 - mask) + new_b * mask
    out_path = os.path.join(ASSETS_DIR, "btn_ruby_rect.png")
    Image.fromarray(np.clip(out, 0, 255).astype(np.uint8), "RGBA").save(out_path, optimize=True)
    print(f"Generated {out_path} ({im.size[0]}x{im.size[1]})")


def main():
    os.makedirs(ASSETS_DIR, exist_ok=True)
    generate_obsidian_bg()
    generate_filigree_frame()
    generate_shattered_glass()
    generate_sigil_weapon()
    generate_sigil_armor()
    generate_wide_banner_filigree()
    generate_btn_crimson_ornate()
    generate_medallion_gold()
    generate_thumb_frame_gold()
    generate_top_corner_filigree()
    if not _has_external_source("top_diamond_emblem"):
        generate_top_diamond_emblem()
    generate_top_runes_chiseled()
    generate_top_btn_frame()
    if not _has_external_source("win_baroque_corner"):
        generate_win_baroque_corner()
    generate_top_forged_diamond()
    generate_top_winged_clasp()
    generate_top_runes_subtle_stone()
    generate_btn_obsidian_hex()
    normalize_external_sprites()
    generate_btn_ruby_rect()


if __name__ == "__main__":
    main()

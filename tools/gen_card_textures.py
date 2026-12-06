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
  - diamond_emblem_gold.png   (360x210, full RGBA 196x180 antique-bronze diamond + clean #25211B->#13110E core + 75px filigree side wings)
  - header_runes_watermark.png (820x120, full RGBA 56px chiseled Nordic runes in carved slate stone)
  - btn_obsidian_ornate.png   (256x80, full RGBA beveled dark slate plate + antique gold double border, 9-slice cornerPx=16)
  - btn_emerald_ornate.png    (320x80, full RGBA beveled forest-emerald plate + antique gold double border, 9-slice cornerPx=16)
  - btn_emerald_capsule.png   (384x96, full RGBA emerald capsule + semicircular gold orb housing & filigree end-cap, 3-slice 76px ends)
  - header_stone_bg.png       (1024x128, full RGBA fractured dark basalt/slate stone slab for header bar)
  - window_corner_filigree.png (320x320, full RGBA elongated L-shaped antique-bronze baroque corner ornament)
"""

import math
import os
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


def _generate_hex_ornate_button(
    filename: str,
    top_rgb: tuple,
    bot_rgb: tuple,
    groove_rgba: tuple,
    sheen_tint: tuple,
    sheen_strength: float,
    edge_dim_strength: float,
):
    """
    320x96 full RGBA ornate hexagonal button:
      - Pointed < and > ends inside fixed 48px left/right zones (48..272 is flat horizontal center)
      - Sculpted gold diamonds at both pointed tips
      - Vertical gradient fill with subtle upper specular sheen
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

    fill_mask = Image.new("L", (W, H), 0)
    ImageDraw.Draw(fill_mask).polygon(outer_pts, fill=255)
    fill_arr = np.asarray(fill_mask, dtype=np.float32) / 255.0

    # Soft outer drop shadow mask
    shadow_mask = Image.new("L", (W, H), 0)
    sh_pts = [(x, y + 2.5 * s) for (x, y) in outer_pts]
    ImageDraw.Draw(shadow_mask).polygon(sh_pts, fill=210)
    shadow_mask = shadow_mask.filter(ImageFilter.GaussianBlur(radius=3.5 * s))
    sh_arr = np.asarray(shadow_mask, dtype=np.float32) / 255.0 * 0.65

    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    t_y = np.clip((yy - top_y) / max(1.0, bot_y - top_y), 0.0, 1.0)
    t_x = np.abs(xx / (W - 1) - 0.5) * 2.0
    edge_dim = 1.0 - edge_dim_strength * (t_x ** 2.2)

    r_grad = (top_rgb[0] * (1.0 - t_y) + bot_rgb[0] * t_y) * edge_dim
    g_grad = (top_rgb[1] * (1.0 - t_y) + bot_rgb[1] * t_y) * edge_dim
    b_grad = (top_rgb[2] * (1.0 - t_y) + bot_rgb[2] * t_y) * edge_dim

    sheen_band = np.exp(-((t_y - 0.20) / 0.18) ** 2) * (1.0 - np.clip((t_y - 0.50) * 4.0, 0.0, 1.0))
    sheen_x = 1.0 - 0.25 * (t_x ** 2)
    sheen = sheen_band * sheen_x * sheen_strength

    r_fill = np.clip(r_grad + sheen * sheen_tint[0], 0, 255)
    g_fill = np.clip(g_grad + sheen * sheen_tint[1], 0, 255)
    b_fill = np.clip(b_grad + sheen * sheen_tint[2], 0, 255)

    canvas = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    sh_rgba = np.zeros((H, W, 4), dtype=np.uint8)
    sh_rgba[..., 0] = 6
    sh_rgba[..., 1] = 5
    sh_rgba[..., 2] = 7
    sh_rgba[..., 3] = np.clip(sh_arr * 255.0, 0, 255).astype(np.uint8)
    canvas = Image.alpha_composite(canvas, Image.fromarray(sh_rgba, mode="RGBA"))

    body_rgba = np.stack([
        r_fill.astype(np.uint8),
        g_fill.astype(np.uint8),
        b_fill.astype(np.uint8),
        np.clip(fill_arr * 255.0, 0, 255).astype(np.uint8),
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

    groove_pts = [
        (tip_l + 6.5 * s, cy),
        (sh_l, top_y + 3.8 * s),
        (sh_r, top_y + 3.8 * s),
        (tip_r - 6.5 * s, cy),
        (sh_r, bot_y - 3.8 * s),
        (sh_l, bot_y - 3.8 * s),
    ]
    draw_poly_rgba(groove_pts, 2.4 * s, groove_rgba)

    # Inner antique gold border (#7D612D)
    draw_poly_rgba(inner_pts, 2.2 * s, (125, 97, 45, 225))
    odraw.line([(sh_l, top_y + ins_y), (sh_r, top_y + ins_y)], fill=(176, 142, 76, 220), width=max(1, int(round(2.0 * s))))

    # Outer metallic gold border (#D6B46C)
    draw_poly_rgba(outer_pts, 5.2 * s, (42, 30, 14, 240))
    draw_poly_rgba(outer_pts, 3.6 * s, (214, 180, 108, 255))
    odraw.line([(tip_l, cy), (sh_l, top_y)], fill=(236, 206, 140, 210), width=max(1, int(round(1.6 * s))))
    odraw.line([(sh_l, top_y), (sh_r, top_y)], fill=(236, 206, 140, 220), width=max(1, int(round(1.6 * s))))
    odraw.line([(sh_r, top_y), (tip_r, cy)], fill=(236, 206, 140, 210), width=max(1, int(round(1.6 * s))))

    # Sculpted gold diamonds at both pointed tips (strictly inside 48px left/right zones)
    for is_right in (False, True):
        dx = (w - 22.0) * s if is_right else 22.0 * s
        tip_x = tip_r if is_right else tip_l
        odraw.line([(tip_x, cy), (dx, cy)], fill=(214, 180, 108, 245), width=max(1, int(round(2.8 * s))))

        rx = 9.5 * s
        ry = 17.5 * s
        b_rx, b_ry = rx + 2.4 * s, ry + 3.2 * s
        odraw.polygon([(dx, cy - b_ry), (dx + b_rx, cy), (dx, cy + b_ry), (dx - b_rx, cy)], fill=(36, 24, 10, 245))
        top_pt = (dx, cy - ry)
        rgt_pt = (dx + rx, cy)
        bot_pt = (dx, cy + ry)
        lft_pt = (dx - rx, cy)
        ctr_pt = (dx, cy)
        odraw.polygon([top_pt, ctr_pt, lft_pt], fill=(244, 222, 166, 255))
        odraw.polygon([top_pt, rgt_pt, ctr_pt], fill=(214, 180, 108, 255))
        odraw.polygon([lft_pt, ctr_pt, bot_pt], fill=(168, 134, 68, 255))
        odraw.polygon([ctr_pt, rgt_pt, bot_pt], fill=(125, 97, 45, 255))
        odraw.polygon([(dx, cy - ry * 0.36), (dx + rx * 0.36, cy), (dx, cy + ry * 0.36), (dx - rx * 0.36, cy)],
                      fill=(252, 238, 198, 240))

    canvas = Image.alpha_composite(canvas, overlay)
    out_1x = canvas.resize((w, h), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, filename)
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def generate_btn_crimson_ornate():
    """320x96 full RGBA ornate crimson hexagonal button (#6E1B20 -> #380C10)."""
    _generate_hex_ornate_button(
        "btn_crimson_ornate.png",
        top_rgb=(110.0, 27.0, 32.0),
        bot_rgb=(56.0, 12.0, 16.0),
        groove_rgba=(26, 10, 12, 225),
        sheen_tint=(1.10, 0.65, 0.60),
        sheen_strength=26.0,
        edge_dim_strength=0.14,
    )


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


def _antique_gold_ramp(lit: np.ndarray):
    """
    Map [0, 1] metallic lighting to the exact Reference 2 antique-bronze/gold palette:
      #4A381B (74, 56, 27)  -> #8A6D3B (138, 109, 59)
      -> #B8965A (184, 150, 90) -> #DFC48C (223, 196, 140)
    """
    u = np.clip(lit, 0.0, 1.0)
    r = np.where(u < 0.32,
                 74.0 + (138.0 - 74.0) * (u / 0.32),
                 np.where(u < 0.72,
                          138.0 + (184.0 - 138.0) * ((u - 0.32) / 0.40),
                          184.0 + (223.0 - 184.0) * ((u - 0.72) / 0.28)))
    g = np.where(u < 0.32,
                 56.0 + (109.0 - 56.0) * (u / 0.32),
                 np.where(u < 0.72,
                          109.0 + (150.0 - 109.0) * ((u - 0.32) / 0.40),
                          150.0 + (196.0 - 150.0) * ((u - 0.72) / 0.28)))
    b = np.where(u < 0.32,
                 27.0 + (59.0 - 27.0) * (u / 0.32),
                 np.where(u < 0.72,
                          59.0 + (90.0 - 59.0) * ((u - 0.32) / 0.40),
                          90.0 + (140.0 - 90.0) * ((u - 0.72) / 0.28)))
    return r, g, b


def generate_diamond_emblem_gold():
    """
    360x210 full RGBA antique-bronze diamond emblem matching Reference 2:
      - Large central diamond (196x180 px) with 100% clean smoky charcoal-bronze core (#25211B center -> #13110E edges)
      - Thick double beveled antique-gold frame (#DFC48C, #B8965A, #8A6D3B, #4A381B)
      - Small faceted diamonds at the 4 N/S/E/W points
      - Delicate horizontal gold filigree wings extending 75px to each side
    """
    w, h = 360, 210
    W, H = w * SS, h * SS
    s = float(SS)
    cx, cy = W * 0.5, H * 0.5

    # Central 196x180 px diamond
    rx_out  = 98.0 * s
    ry_out  = 90.0 * s
    rx_ch   = 86.0 * s
    ry_ch   = 78.5 * s
    rx_in   = 81.0 * s
    ry_in   = 74.0 * s
    rx_core = 76.0 * s
    ry_core = 69.0 * s

    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    dx = xx - cx
    dy = yy - cy

    d_ch   = np.abs(dx) / rx_ch + np.abs(dy) / ry_ch
    d_in   = np.abs(dx) / rx_in + np.abs(dy) / ry_in
    d_core = np.abs(dx) / rx_core + np.abs(dy) / ry_core

    sil_mask = Image.new("L", (W, H), 0)
    ridge_mask = Image.new("L", (W, H), 0)
    sdraw = ImageDraw.Draw(sil_mask)
    rdraw = ImageDraw.Draw(ridge_mask)

    outer_poly = [(cx, cy - ry_out), (cx + rx_out, cy), (cx, cy + ry_out), (cx - rx_out, cy)]
    sdraw.polygon(outer_poly, fill=255)

    # Delicate baroque arched lobes hugging the 4 diagonal slopes + small corner point finials
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            p_a = (cx + sx * rx_out * 0.25, cy + sy * ry_out * 0.75)
            p_b = (cx + sx * rx_out * 0.75, cy + sy * ry_out * 0.25)
            c1  = (cx + sx * rx_out * 0.42, cy + sy * ry_out * 0.89)
            c2  = (cx + sx * rx_out * 0.89, cy + sy * ry_out * 0.42)
            lobe_pts = _cubic_bezier(p_a, c1, c2, p_b, steps=30)
            sdraw.polygon(lobe_pts + [p_a], fill=255)
            _draw_tapered_curve(sdraw, lobe_pts, 4.5 * s, 7.6 * s, 4.5 * s, alpha=255)
            _draw_tapered_curve(rdraw, lobe_pts, 1.8 * s, 3.6 * s, 1.8 * s, alpha=240)

            # Recessed pierced slit inside baroque arch
            sa = (cx + sx * rx_out * 0.35, cy + sy * ry_out * 0.69)
            sb = (cx + sx * rx_out * 0.69, cy + sy * ry_out * 0.35)
            sc1 = (cx + sx * rx_out * 0.45, cy + sy * ry_out * 0.78)
            sc2 = (cx + sx * rx_out * 0.78, cy + sy * ry_out * 0.45)
            _draw_tapered_curve(sdraw, _cubic_bezier(sa, sc1, sc2, sb, steps=22), 1.8 * s, 3.2 * s, 1.8 * s, alpha=55)

            # Small stepped shoulder notches near N/S/E/W points
            _draw_diamond(sdraw, cx + sx * rx_out * 0.80, cy + sy * ry_out * 0.20, 5.5 * s, 4.8 * s, alpha=255)
            _draw_diamond(sdraw, cx + sx * rx_out * 0.20, cy + sy * ry_out * 0.80, 4.8 * s, 5.5 * s, alpha=255)

            # Delicate horizontal filigree side wings extending 75px to left & right (cx +- 98 -> cx +- 173)
            wx_base = cx + sx * (rx_out - 4.0 * s)
            wx_tip  = cx + sx * (rx_out + 75.0 * s)
            # Sweeping upper/lower wing scroll from shoulder outward
            w1 = _cubic_bezier(
                (wx_base - sx * 4.0 * s, cy + sy * 8.5 * s),
                (wx_base + sx * 22.0 * s, cy + sy * 20.5 * s),
                (wx_base + sx * 46.0 * s, cy + sy * 12.5 * s),
                (wx_base + sx * 62.0 * s, cy + sy * 2.5 * s),
                steps=32,
            )
            _draw_tapered_curve(sdraw, w1, 3.6 * s, 4.8 * s, 1.8 * s, alpha=255)
            _draw_tapered_curve(rdraw, w1, 1.4 * s, 2.2 * s, 0.8 * s, alpha=220)

            # Inner counter-curl volute nestled inside the wing
            w2 = _cubic_bezier(
                (wx_base + sx * 14.0 * s, cy + sy * 12.0 * s),
                (wx_base + sx * 28.0 * s, cy + sy * 22.0 * s),
                (wx_base + sx * 44.0 * s, cy + sy * 19.0 * s),
                (wx_base + sx * 36.0 * s, cy + sy * 9.0 * s),
                steps=24,
            )
            _draw_tapered_curve(sdraw, w2, 2.8 * s, 3.6 * s, 1.8 * s, alpha=248)
            _draw_tapered_curve(rdraw, w2, 1.1 * s, 1.5 * s, 0.7 * s, alpha=205)

            # Slender acanthus leaf hugging wing spine
            _draw_acanthus_leaf(
                sdraw,
                (wx_base + sx * 6.0 * s, cy + sy * 6.0 * s),
                (wx_base + sx * 34.0 * s, cy + sy * 5.0 * s),
                3.2 * s,
                2.2 * s,
                alpha=245,
            )

        # Horizontal central tapered wing spine + lance tip at +-75px
        wx0 = cx + sx * (rx_out - 4.0 * s)
        wx1 = cx + sx * (rx_out + 75.0 * s)
        spine = [(wx0, cy), (wx0 + sx * 38.0 * s, cy), (wx1, cy)]
        _draw_tapered_curve(sdraw, spine, 4.2 * s, 3.4 * s, 1.0 * s, alpha=255)
        _draw_tapered_curve(rdraw, spine, 1.8 * s, 1.4 * s, 0.5 * s, alpha=230)
        _draw_diamond(sdraw, wx0 + sx * 52.0 * s, cy, 5.2 * s, 4.2 * s, alpha=255)
        _draw_diamond(rdraw, wx0 + sx * 52.0 * s, cy, 2.4 * s, 1.9 * s, alpha=235)
        _draw_diamond(sdraw, wx1 - sx * 3.0 * s, cy, 4.0 * s, 2.6 * s, alpha=255)

    # Top and bottom subtle point finials
    for sy in (-1.0, 1.0):
        _draw_diamond(sdraw, cx, cy + sy * (ry_out + 2.0 * s), 4.5 * s, 7.0 * s, alpha=255)
        _draw_diamond(rdraw, cx, cy + sy * (ry_out + 2.0 * s), 2.0 * s, 3.4 * s, alpha=235)

    # Raised metallic bevel ridges along outer & inner diamond rims
    for poly, col_v, lw_v in (
        (outer_poly, 218, 3.2 * s),
        ([(cx, cy - ry_ch), (cx + rx_ch, cy), (cx, cy + ry_ch), (cx - rx_ch, cy)], 190, 2.4 * s),
        ([(cx, cy - ry_in), (cx + rx_in, cy), (cx, cy + ry_in), (cx - rx_in, cy)], 226, 2.2 * s),
    ):
        for i in range(4):
            rdraw.line([poly[i], poly[(i + 1) % 4]], fill=col_v, width=max(1, int(round(lw_v))))

    # 3D metallic normal shading in exact antique bronze/gold palette
    sil_arr = np.asarray(sil_mask, dtype=np.float32) / 255.0
    ridge_arr = np.asarray(ridge_mask.filter(ImageFilter.GaussianBlur(radius=1.4 * s)), dtype=np.float32) / 255.0
    dome = np.asarray(sil_mask.filter(ImageFilter.GaussianBlur(radius=2.8 * s)), dtype=np.float32) / 255.0
    height = (0.65 * dome + 0.45 * ridge_arr) * sil_arr

    gy, gx = np.gradient(height)
    light_dot = (-gx * 0.62 - gy * 0.78) * 10.0
    facet_bias = 0.14 * (-dy / ry_out) + 0.08 * (-dx / rx_out)
    lit = np.clip(0.42 + light_dot + ridge_arr * 0.34 + facet_bias, 0.0, 1.0)
    r_g, g_g, b_g = _antique_gold_ramp(lit)

    # Recessed dark bronze groove between outer & inner diamond rims
    in_ch = d_ch <= 1.0
    in_inner = d_in <= 1.0
    in_core = d_core <= 1.0
    ch_ring = in_ch & (~in_inner)
    r_g = np.where(ch_ring, 26.0 + 12.0 * lit, r_g)
    g_g = np.where(ch_ring, 21.0 + 9.0 * lit, g_g)
    b_g = np.where(ch_ring, 13.0 + 5.0 * lit, b_g)

    # 100% clean smoky charcoal-bronze core: #25211B (37, 33, 27) at center -> #13110E (19, 17, 14) at edges
    t_c = np.clip(d_core, 0.0, 1.0) ** 1.35
    r_core = 37.0 * (1.0 - t_c) + 19.0 * t_c
    g_core = 33.0 * (1.0 - t_c) + 17.0 * t_c
    b_core = 27.0 * (1.0 - t_c) + 14.0 * t_c
    r_g = np.where(in_core, r_core, r_g)
    g_g = np.where(in_core, g_core, g_g)
    b_g = np.where(in_core, b_core, b_g)

    body_rgba = np.stack([
        np.clip(r_g, 0, 255).astype(np.uint8),
        np.clip(g_g, 0, 255).astype(np.uint8),
        np.clip(b_g, 0, 255).astype(np.uint8),
        np.clip(sil_arr * 255.0, 0, 255).astype(np.uint8),
    ], axis=-1)

    # Drop shadow + dark bronze depth contour (#4A381B darkened)
    rim_mask = sil_mask.filter(ImageFilter.MaxFilter(5))
    sh_mask = rim_mask.transform(
        rim_mask.size,
        Image.Transform.AFFINE,
        (1.0, 0.0, 0.0, 0.0, 1.0, -2.5 * s),
        resample=Image.Resampling.BILINEAR,
    ).filter(ImageFilter.GaussianBlur(radius=3.0 * s))
    rim_arr = np.asarray(rim_mask, dtype=np.float32) / 255.0
    sh_arr = np.asarray(sh_mask, dtype=np.float32) / 255.0

    canvas = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    sh_rgba = np.zeros((H, W, 4), dtype=np.uint8)
    sh_rgba[..., 0] = 5
    sh_rgba[..., 1] = 5
    sh_rgba[..., 2] = 7
    sh_rgba[..., 3] = np.clip(sh_arr * 190.0, 0, 255).astype(np.uint8)
    canvas = Image.alpha_composite(canvas, Image.fromarray(sh_rgba, mode="RGBA"))

    rim_rgba = np.zeros((H, W, 4), dtype=np.uint8)
    rim_rgba[..., 0] = 36
    rim_rgba[..., 1] = 27
    rim_rgba[..., 2] = 13
    rim_rgba[..., 3] = np.clip(rim_arr * 242.0, 0, 255).astype(np.uint8)
    canvas = Image.alpha_composite(canvas, Image.fromarray(rim_rgba, mode="RGBA"))

    body_img = Image.fromarray(body_rgba, mode="RGBA")
    bdraw = ImageDraw.Draw(body_img)

    # Crisp inner antique gold rim around clean smoky core
    pts_in = [(cx, cy - ry_core), (cx + rx_core, cy), (cx, cy + ry_core), (cx - rx_core, cy)]
    for i in range(4):
        bdraw.line([pts_in[i], pts_in[(i + 1) % 4]], fill=(138, 109, 59, 235), width=max(1, int(round(1.5 * s))))
    bdraw.line([pts_in[3], pts_in[0]], fill=(223, 196, 140, 220), width=max(1, int(round(1.3 * s))))
    bdraw.line([pts_in[0], pts_in[1]], fill=(184, 150, 90, 220), width=max(1, int(round(1.3 * s))))

    # Small faceted diamond studs at the 4 N/S/E/W points
    def draw_tip_diamond(gx, gy, rx, ry):
        s_rx, s_ry = rx + 2.4 * s, ry + 2.4 * s
        bdraw.polygon([(gx, gy - s_ry), (gx + s_rx, gy), (gx, gy + s_ry), (gx - s_rx, gy)],
                      fill=(38, 28, 14, 255))
        g_rx, g_ry = rx + 1.0 * s, ry + 1.0 * s
        bdraw.polygon([(gx, gy - g_ry), (gx + g_rx, gy), (gx, gy + g_ry), (gx - g_rx, gy)],
                      fill=(184, 150, 90, 250))
        t_pt = (gx, gy - ry)
        r_pt = (gx + rx, gy)
        b_pt = (gx, gy + ry)
        l_pt = (gx - rx, gy)
        c_pt = (gx, gy)
        bdraw.polygon([t_pt, c_pt, l_pt], fill=(238, 233, 224, 255))
        bdraw.polygon([t_pt, r_pt, c_pt], fill=(204, 200, 194, 255))
        bdraw.polygon([l_pt, c_pt, b_pt], fill=(162, 158, 152, 255))
        bdraw.polygon([c_pt, r_pt, b_pt], fill=(116, 112, 108, 255))
        bdraw.polygon([(gx, gy - ry * 0.34), (gx + rx * 0.34, gy),
                       (gx, gy + ry * 0.34), (gx - rx * 0.34, gy)],
                      fill=(252, 249, 242, 240))

    draw_tip_diamond(cx, cy - ry_out + 13.0 * s, 6.8 * s, 7.2 * s)
    draw_tip_diamond(cx, cy + ry_out - 13.0 * s, 6.8 * s, 7.2 * s)
    draw_tip_diamond(cx - rx_out + 15.0 * s, cy, 7.2 * s, 6.8 * s)
    draw_tip_diamond(cx + rx_out - 15.0 * s, cy, 7.2 * s, 6.8 * s)

    canvas = Image.alpha_composite(canvas, body_img)
    out_1x = canvas.resize((w, h), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, "diamond_emblem_gold.png")
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def generate_header_runes_watermark():
    """
    820x120 full RGBA large chiseled Elder Futhark arcane runes (56px height, 5.5px stroke, 4x SS):
      - Dark inner engraved cavity rgba(6, 7, 10, 225) shifted 2px up
      - Subtle cold slate stone catchlight rgba(78, 86, 102, 115) shifted 2px down
    """
    w, h = 820, 120
    W, H = w * SS, h * SS
    s = float(SS)
    cy = H * 0.5

    runes_left = [
        # Raido (R)
        [((-0.34, -0.50), (-0.34, 0.50)), ((-0.34, -0.50), (0.34, -0.16)), ((0.34, -0.16), (-0.34, 0.04)), ((-0.34, 0.04), (0.36, 0.50))],
        # Tiwaz (T)
        [((0.0, -0.50), (0.0, 0.50)), ((-0.38, -0.14), (0.0, -0.50)), ((0.0, -0.50), (0.38, -0.14))],
        # Sowilo (S)
        [((0.28, -0.50), (-0.28, -0.04)), ((-0.28, -0.04), (0.28, 0.04)), ((0.28, 0.04), (-0.28, 0.50))],
        # Laguz (L)
        [((-0.26, -0.50), (-0.26, 0.50)), ((-0.26, -0.50), (0.32, -0.10))],
        # Fehu (F)
        [((-0.32, -0.50), (-0.32, 0.50)), ((-0.32, -0.44), (0.34, -0.16)), ((-0.32, -0.04), (0.28, 0.22))],
        # Hagalaz (H)
        [((-0.32, -0.50), (-0.32, 0.50)), ((0.32, -0.50), (0.32, 0.50)), ((-0.32, -0.14), (0.32, 0.16))],
        # Ansuz / Laguz
        [((-0.28, -0.50), (-0.28, 0.50)), ((-0.28, -0.48), (0.32, -0.10))],
    ]
    runes_right = [
        # Wunjo (W)
        [((-0.28, -0.50), (-0.28, 0.50)), ((-0.28, -0.44), (0.32, -0.14)), ((0.32, -0.14), (-0.28, 0.16))],
        # Fehu (F)
        [((-0.32, -0.50), (-0.32, 0.50)), ((-0.32, -0.44), (0.34, -0.16)), ((-0.32, -0.04), (0.28, 0.22))],
        # Mannaz (M)
        [((-0.32, -0.50), (-0.32, 0.50)), ((0.32, -0.50), (0.32, 0.50)), ((-0.32, -0.48), (0.32, 0.08)), ((0.32, -0.48), (-0.32, 0.08))],
        # Uruz (U)
        [((-0.32, -0.50), (-0.32, 0.50)), ((-0.32, -0.50), (0.32, -0.22)), ((0.32, -0.22), (0.32, 0.50))],
        # Raido (R)
        [((-0.34, -0.50), (-0.34, 0.50)), ((-0.34, -0.50), (0.34, -0.16)), ((0.34, -0.16), (-0.34, 0.04)), ((-0.34, 0.04), (0.36, 0.50))],
        # Thurisaz (Th)
        [((-0.28, -0.50), (-0.28, 0.50)), ((-0.28, -0.26), (0.32, 0.0)), ((0.32, 0.0), (-0.28, 0.26))],
    ]

    glyph_mask = Image.new("L", (W, H), 0)
    gdraw = ImageDraw.Draw(glyph_mask)

    rune_h = 56.0 * s
    rune_w = 32.0 * s
    lw = max(1, int(round(5.5 * s)))
    r0 = lw * 0.42

    def draw_rune(segs, gx, gy):
        for (u0, v0), (u1, v1) in segs:
            p0 = (gx + u0 * rune_w, gy + v0 * rune_h)
            p1 = (gx + u1 * rune_w, gy + v1 * rune_h)
            gdraw.line([p0, p1], fill=255, width=lw)
            gdraw.ellipse([p0[0] - r0, p0[1] - r0, p0[0] + r0, p0[1] + r0], fill=255)
            gdraw.ellipse([p1[0] - r0, p1[1] - r0, p1[0] + r0, p1[1] + r0], fill=255)

    step_x = 53.0 * s
    left_start = (w * 0.5 - 32.0 - 6.0 * 53.0) * s
    right_start = (w * 0.5 + 32.0) * s

    for i, segs in enumerate(runes_left):
        draw_rune(segs, left_start + i * step_x, cy)

    for i, segs in enumerate(runes_right):
        draw_rune(segs, right_start + i * step_x, cy)

    def shift_mask(img: Image.Image, dx_px: float, dy_px: float) -> np.ndarray:
        shifted = img.transform(
            img.size,
            Image.Transform.AFFINE,
            (1.0, 0.0, -dx_px, 0.0, 1.0, -dy_px),
            resample=Image.Resampling.BILINEAR,
        )
        return np.asarray(shifted, dtype=np.float32) / 255.0

    # Cold stone light rim shifted 2px down, dark inner cavity shifted 2px up
    hi_mask_arr = shift_mask(glyph_mask, 0.0, 2.0 * s)
    dark_mask_arr = shift_mask(glyph_mask, 0.0, -2.0 * s)

    canvas = Image.new("RGBA", (W, H), (0, 0, 0, 0))

    hi_rgba = np.zeros((H, W, 4), dtype=np.uint8)
    hi_rgba[..., 0] = 78
    hi_rgba[..., 1] = 86
    hi_rgba[..., 2] = 102
    hi_rgba[..., 3] = np.clip(hi_mask_arr * 115.0, 0, 255).astype(np.uint8)
    canvas = Image.alpha_composite(canvas, Image.fromarray(hi_rgba, mode="RGBA"))

    sh_rgba = np.zeros((H, W, 4), dtype=np.uint8)
    sh_rgba[..., 0] = 6
    sh_rgba[..., 1] = 7
    sh_rgba[..., 2] = 10
    sh_rgba[..., 3] = np.clip(dark_mask_arr * 225.0, 0, 255).astype(np.uint8)
    canvas = Image.alpha_composite(canvas, Image.fromarray(sh_rgba, mode="RGBA"))

    out_1x = canvas.resize((w, h), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, "header_runes_watermark.png")
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def generate_window_corner_filigree():
    """
    320x320 full RGBA elongated L-shaped baroque corner ornament for the top-left window corner:
      - Dense ornamental vertex cluster inside 96x96 px
      - Graceful arabesque/volute scroll arms extending to 290px horizontally and 270px vertically
      - Metallic layered shading strictly using #4A381B -> #8A6D3B -> #B8965A -> #DFC48C
    """
    size = 320
    S = size * SS
    s = float(SS)

    sil_mask = Image.new("L", (S, S), 0)
    ridge_mask = Image.new("L", (S, S), 0)
    sdraw = ImageDraw.Draw(sil_mask)
    rdraw = ImageDraw.Draw(ridge_mask)

    # Outer L-rail along the window border extending to 290px (H) and 270px (V)
    d_rail = 5.5 * s
    _draw_tapered_curve(sdraw, [(d_rail, 268.0 * s), (d_rail, d_rail)], 3.0 * s, 9.2 * s, 10.2 * s, alpha=255)
    _draw_tapered_curve(sdraw, [(d_rail, d_rail), (288.0 * s, d_rail)], 10.2 * s, 9.2 * s, 3.0 * s, alpha=255)
    _draw_tapered_curve(rdraw, [(d_rail, 260.0 * s), (d_rail, d_rail)], 1.2 * s, 4.0 * s, 4.4 * s, alpha=240)
    _draw_tapered_curve(rdraw, [(d_rail, d_rail), (280.0 * s, d_rail)], 4.4 * s, 4.0 * s, 1.2 * s, alpha=240)

    # Dense 96x96 vertex ornamental cluster
    # 1) Sculpted corner bezel & diagonal baroque shield plate
    _draw_diamond(sdraw, 18.0 * s, 18.0 * s, 15.0 * s, 15.0 * s, alpha=255)
    _draw_diamond(rdraw, 18.0 * s, 18.0 * s, 9.0 * s, 9.0 * s, alpha=245)

    # 2) Sweeping primary & secondary corner arches bridging (94, 15) -> (30, 30) -> (15, 94)
    arch1 = _cubic_bezier((94.0 * s, 15.0 * s), (54.0 * s, 21.0 * s), (21.0 * s, 54.0 * s), (15.0 * s, 94.0 * s), steps=44)
    _draw_tapered_curve(sdraw, arch1, 5.8 * s, 11.2 * s, 5.8 * s, alpha=255)
    _draw_tapered_curve(rdraw, arch1, 2.4 * s, 4.8 * s, 2.4 * s, alpha=235)

    arch2 = _cubic_bezier((74.0 * s, 20.0 * s), (48.0 * s, 29.0 * s), (29.0 * s, 48.0 * s), (20.0 * s, 74.0 * s), steps=36)
    _draw_tapered_curve(sdraw, arch2, 4.4 * s, 7.6 * s, 4.4 * s, alpha=252)
    _draw_tapered_curve(rdraw, arch2, 1.8 * s, 3.2 * s, 1.8 * s, alpha=220)

    # 3) Diagonal acanthus fan & counter-curling volutes strictly inside 96x96
    _draw_acanthus_leaf(sdraw, (30.0 * s, 30.0 * s), (72.0 * s, 72.0 * s), 11.0 * s, 11.0 * s, alpha=255)
    _draw_acanthus_leaf(rdraw, (32.0 * s, 32.0 * s), (66.0 * s, 66.0 * s), 4.6 * s, 4.6 * s, alpha=245)
    _draw_acanthus_leaf(sdraw, (34.0 * s, 26.0 * s), (68.0 * s, 46.0 * s), 7.0 * s, 5.0 * s, alpha=250)
    _draw_acanthus_leaf(sdraw, (26.0 * s, 34.0 * s), (46.0 * s, 68.0 * s), 5.0 * s, 7.0 * s, alpha=250)

    fan_h = _cubic_bezier((42.0 * s, 34.0 * s), (60.0 * s, 56.0 * s), (78.0 * s, 54.0 * s), (72.0 * s, 40.0 * s), steps=28)
    _draw_tapered_curve(sdraw, fan_h, 4.8 * s, 6.2 * s, 3.4 * s, alpha=252)
    _draw_tapered_curve(rdraw, fan_h, 1.8 * s, 2.6 * s, 1.4 * s, alpha=220)
    fan_v = _cubic_bezier((34.0 * s, 42.0 * s), (56.0 * s, 60.0 * s), (54.0 * s, 78.0 * s), (40.0 * s, 72.0 * s), steps=28)
    _draw_tapered_curve(sdraw, fan_v, 4.8 * s, 6.2 * s, 3.4 * s, alpha=252)
    _draw_tapered_curve(rdraw, fan_v, 1.8 * s, 2.6 * s, 1.4 * s, alpha=220)

    def draw_elongated_arm(swap_xy: bool, max_len: float):
        def P(x, y):
            return (y * s, x * s) if swap_xy else (x * s, y * s)

        # Primary S-scroll inside/exiting the 96px vertex cluster (44 -> 128)
        s1 = _cubic_bezier(P(44.0, 16.0), P(68.0, 44.0), P(104.0, 38.0), P(128.0, 14.0), steps=40)
        _draw_tapered_curve(sdraw, s1, 6.0 * s, 9.6 * s, 5.4 * s, alpha=255)
        _draw_tapered_curve(rdraw, s1, 2.4 * s, 4.2 * s, 2.2 * s, alpha=230)

        c1 = _cubic_bezier(P(64.0, 30.0), P(82.0, 46.0), P(106.0, 42.0), P(96.0, 26.0), steps=30)
        _draw_tapered_curve(sdraw, c1, 5.0 * s, 6.8 * s, 4.0 * s, alpha=252)
        ex1, ey1 = P(94.5, 25.5)
        sdraw.ellipse([ex1 - 5.2 * s, ey1 - 5.2 * s, ex1 + 5.2 * s, ey1 + 5.2 * s], fill=255)
        rdraw.ellipse([ex1 - 2.4 * s, ey1 - 2.4 * s, ex1 + 2.4 * s, ey1 + 2.4 * s], fill=235)
        _draw_acanthus_leaf(sdraw, P(52.0, 23.0), P(92.0, 15.5), 7.2 * s, 5.2 * s, alpha=252)

        # Secondary S-scroll hugging the edge cleanly (124 -> 208, max 29px from border)
        s2 = _cubic_bezier(P(124.0, 14.0), P(146.0, 31.0), P(182.0, 28.0), P(208.0, 12.5), steps=36)
        _draw_tapered_curve(sdraw, s2, 5.2 * s, 7.6 * s, 4.0 * s, alpha=255)
        _draw_tapered_curve(rdraw, s2, 2.0 * s, 3.2 * s, 1.6 * s, alpha=220)

        c2 = _cubic_bezier(P(144.0, 21.0), P(160.0, 32.0), P(182.0, 29.0), P(172.0, 17.5), steps=26)
        _draw_tapered_curve(sdraw, c2, 4.0 * s, 5.0 * s, 3.0 * s, alpha=248)
        ex2, ey2 = P(171.0, 17.0)
        sdraw.ellipse([ex2 - 4.0 * s, ey2 - 4.0 * s, ex2 + 4.0 * s, ey2 + 4.0 * s], fill=255)
        _draw_acanthus_leaf(sdraw, P(134.0, 17.5), P(168.0, 12.5), 5.6 * s, 3.8 * s, alpha=248)

        # Tertiary elongated arabesque + tapered lance finial reaching max_len (290 H / 270 V)
        t_mid1 = 206.0 + (max_len - 206.0) * 0.34
        t_mid2 = 206.0 + (max_len - 206.0) * 0.68
        s3 = _cubic_bezier(P(204.0, 12.5), P(t_mid1, 24.0), P(t_mid2, 18.5), P(max_len, 9.0), steps=36)
        _draw_tapered_curve(sdraw, s3, 4.2 * s, 5.4 * s, 1.6 * s, alpha=255)
        _draw_tapered_curve(rdraw, s3, 1.6 * s, 2.2 * s, 0.7 * s, alpha=210)
        _draw_acanthus_leaf(sdraw, P(214.0, 14.0), P(t_mid2 - 8.0, 10.5), 4.6 * s, 3.0 * s, alpha=248)

        # Anchor diamond studs along the border rail
        for sx_pos, rad in ((126.0, 6.2), (206.0, 5.2)):
            _draw_diamond(sdraw, *P(sx_pos, 12.5), rad * s, rad * s, alpha=255)
            _draw_diamond(rdraw, *P(sx_pos, 12.5), rad * 0.50 * s, rad * 0.50 * s, alpha=240)
        _draw_diamond(sdraw, *P(max_len - 4.0, 9.0), 4.2 * s, 2.8 * s, alpha=255)

    draw_elongated_arm(False, 290.0)
    draw_elongated_arm(True, 270.0)

    sil_arr = np.asarray(sil_mask, dtype=np.float32) / 255.0
    ridge_arr = np.asarray(ridge_mask.filter(ImageFilter.GaussianBlur(radius=1.3 * s)), dtype=np.float32) / 255.0
    dome = np.asarray(sil_mask.filter(ImageFilter.GaussianBlur(radius=2.5 * s)), dtype=np.float32) / 255.0
    height = (0.68 * dome + 0.48 * ridge_arr) * sil_arr

    gy, gx = np.gradient(height)
    light_dot = (-gx * 0.68 - gy * 0.72) * 11.0
    crest_lift = (ridge_arr * 0.40 + dome * 0.20 - 0.16)
    lit = np.clip(0.38 + light_dot + crest_lift, 0.0, 1.0)
    r_gold, g_gold, b_gold = _antique_gold_ramp(lit)

    gold_rgba = np.stack([
        np.clip(r_gold, 0, 255).astype(np.uint8),
        np.clip(g_gold, 0, 255).astype(np.uint8),
        np.clip(b_gold, 0, 255).astype(np.uint8),
        np.clip(sil_arr * 255.0, 0, 255).astype(np.uint8),
    ], axis=-1)

    rim_mask = sil_mask.filter(ImageFilter.MaxFilter(5))
    sh_mask = rim_mask.transform(
        rim_mask.size,
        Image.Transform.AFFINE,
        (1.0, 0.0, -1.5 * s, 0.0, 1.0, -1.8 * s),
        resample=Image.Resampling.BILINEAR,
    ).filter(ImageFilter.GaussianBlur(radius=2.0 * s))
    rim_arr = np.asarray(rim_mask, dtype=np.float32) / 255.0
    sh_arr = np.asarray(sh_mask, dtype=np.float32) / 255.0

    canvas = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    sh_rgba = np.zeros((S, S, 4), dtype=np.uint8)
    sh_rgba[..., 0] = 5
    sh_rgba[..., 1] = 5
    sh_rgba[..., 2] = 7
    sh_rgba[..., 3] = np.clip(sh_arr * 185.0, 0, 255).astype(np.uint8)
    canvas = Image.alpha_composite(canvas, Image.fromarray(sh_rgba, mode="RGBA"))

    rim_rgba = np.zeros((S, S, 4), dtype=np.uint8)
    rim_rgba[..., 0] = 36
    rim_rgba[..., 1] = 27
    rim_rgba[..., 2] = 13
    rim_rgba[..., 3] = np.clip(rim_arr * 242.0, 0, 255).astype(np.uint8)
    canvas = Image.alpha_composite(canvas, Image.fromarray(rim_rgba, mode="RGBA"))

    canvas = Image.alpha_composite(canvas, Image.fromarray(gold_rgba, mode="RGBA"))

    # Faceted silver-ivory corner diamond stud set inside the corner bezel (no red ruby)
    gem_layer = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    gdraw = ImageDraw.Draw(gem_layer)
    gx_c, gy_c = 18.0 * s, 18.0 * s
    rx_g, ry_g = 5.6 * s, 5.6 * s
    _draw_diamond(gdraw, gx_c, gy_c, rx_g + 2.0 * s, ry_g + 2.0 * s, alpha=(34, 25, 12, 250))
    t_pt = (gx_c, gy_c - ry_g)
    r_pt = (gx_c + rx_g, gy_c)
    b_pt = (gx_c, gy_c + ry_g)
    l_pt = (gx_c - rx_g, gy_c)
    c_pt = (gx_c, gy_c)
    gdraw.polygon([t_pt, c_pt, l_pt], fill=(238, 233, 224, 255))
    gdraw.polygon([t_pt, r_pt, c_pt], fill=(204, 198, 188, 255))
    gdraw.polygon([l_pt, c_pt, b_pt], fill=(162, 154, 144, 255))
    gdraw.polygon([c_pt, r_pt, b_pt], fill=(116, 108, 98, 255))
    canvas = Image.alpha_composite(canvas, gem_layer)

    out_1x = canvas.resize((size, size), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, "window_corner_filigree.png")
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({size}x{size})")


def _generate_beveled_ornate_button(
    filename: str,
    w: int,
    h: int,
    top_rgb: tuple,
    bot_rgb: tuple,
    outer_gold_rgb: tuple,
    inner_gold_rgb: tuple,
    sheen_rgb: tuple,
    sheen_strength: float,
):
    """
    Shared 4x-supersampled beveled rectangular button texture with 9-slice cornerPx=16:
      - 45-degree chamfered rectangular plate (no hex tips)
      - Double antique-gold border (outer + dark groove + inner)
      - Corner micro-ornament brackets strictly inside 16x16 corner zones
    """
    W, H = w * SS, h * SS
    s = float(SS)

    pad = 2.0 * s
    ch = 5.2 * s
    x0, y0 = pad, pad
    x1, y1 = W - pad, H - pad

    outer_pts = [
        (x0 + ch, y0),
        (x1 - ch, y0),
        (x1, y0 + ch),
        (x1, y1 - ch),
        (x1 - ch, y1),
        (x0 + ch, y1),
        (x0, y1 - ch),
        (x0, y0 + ch),
    ]

    fill_mask = Image.new("L", (W, H), 0)
    ImageDraw.Draw(fill_mask).polygon(outer_pts, fill=255)
    fill_arr = np.asarray(fill_mask, dtype=np.float32) / 255.0

    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    t_y = np.clip((yy - y0) / max(1.0, y1 - y0), 0.0, 1.0)
    r_grad = top_rgb[0] * (1.0 - t_y) + bot_rgb[0] * t_y
    g_grad = top_rgb[1] * (1.0 - t_y) + bot_rgb[1] * t_y
    b_grad = top_rgb[2] * (1.0 - t_y) + bot_rgb[2] * t_y

    sheen = np.exp(-((t_y - 0.16) / 0.18) ** 2) * (1.0 - np.clip((t_y - 0.48) * 4.0, 0.0, 1.0)) * sheen_strength
    body_rgba = np.stack([
        np.clip(r_grad + sheen * sheen_rgb[0], 0, 255).astype(np.uint8),
        np.clip(g_grad + sheen * sheen_rgb[1], 0, 255).astype(np.uint8),
        np.clip(b_grad + sheen * sheen_rgb[2], 0, 255).astype(np.uint8),
        np.clip(fill_arr * 252.0, 0, 255).astype(np.uint8),
    ], axis=-1)
    canvas = Image.fromarray(body_rgba, mode="RGBA")

    overlay = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    odraw = ImageDraw.Draw(overlay)

    def poly_offset(ins_px: float):
        c = max(1.5 * s, ch - ins_px * 0.45)
        return [
            (x0 + ins_px + c, y0 + ins_px),
            (x1 - ins_px - c, y0 + ins_px),
            (x1 - ins_px,     y0 + ins_px + c),
            (x1 - ins_px,     y1 - ins_px - c),
            (x1 - ins_px - c, y1 - ins_px),
            (x0 + ins_px + c, y1 - ins_px),
            (x0 + ins_px,     y1 - ins_px - c),
            (x0 + ins_px,     y0 + ins_px + c),
        ]

    def draw_poly_stroke(pts, width_px, col):
        lw = max(1, int(round(width_px)))
        rr = lw * 0.42
        for i in range(len(pts)):
            p0 = pts[i]
            p1 = pts[(i + 1) % len(pts)]
            odraw.line([p0, p1], fill=col, width=lw)
            odraw.ellipse([p0[0] - rr, p0[1] - rr, p0[0] + rr, p0[1] + rr], fill=col)

    # Dark depth groove between outer and inner borders
    groove_pts = poly_offset(2.4 * s)
    draw_poly_stroke(groove_pts, 2.0 * s, (9, 10, 13, 235))

    # Inner antique-gold border (#5E4823)
    inner_pts = poly_offset(4.2 * s)
    draw_poly_stroke(inner_pts, 1.5 * s, (*inner_gold_rgb, 235))

    # Outer dark bronze depth outline + main antique gold border + specular top edge
    draw_poly_stroke(outer_pts, 3.2 * s, (42, 31, 14, 240))
    draw_poly_stroke(outer_pts, 2.0 * s, (*outer_gold_rgb, 255))
    odraw.line([(x0 + ch, y0 + 0.4 * s), (x1 - ch, y0 + 0.4 * s)],
               fill=(223, 196, 140, 205), width=max(1, int(round(1.1 * s))))

    # Micro-ornaments / corner brackets strictly inside 16x16 corner zones (cornerPx = 16)
    for sx in (0, 1):
        for sy in (0, 1):
            bx = (W - 1.0) if sx else 0.0
            by = (H - 1.0) if sy else 0.0
            dx = -1.0 if sx else 1.0
            dy = -1.0 if sy else 1.0
            # Tiny corner L-flourish & diamond stud inside [2..15]
            p_diag = (bx + dx * 6.5 * s, by + dy * 6.5 * s)
            p_h = (bx + dx * 13.5 * s, by + dy * 4.5 * s)
            p_v = (bx + dx * 4.5 * s, by + dy * 13.5 * s)
            odraw.line([p_h, p_diag, p_v], fill=(*outer_gold_rgb, 230), width=max(1, int(round(1.4 * s))))
            _draw_diamond(odraw, p_diag[0], p_diag[1], 2.2 * s, 2.2 * s, alpha=(223, 196, 140, 245))
            _draw_diamond(odraw, p_h[0], p_h[1], 1.4 * s, 1.4 * s, alpha=(*outer_gold_rgb, 235))
            _draw_diamond(odraw, p_v[0], p_v[1], 1.4 * s, 1.4 * s, alpha=(*outer_gold_rgb, 235))

    canvas = Image.alpha_composite(canvas, overlay)
    out_1x = canvas.resize((w, h), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, filename)
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def generate_btn_obsidian_ornate():
    """256x80 full RGBA beveled obsidian plate (#1B1F27 -> #0E1015, #B8965A + #5E4823, 9-slice cornerPx=16)."""
    _generate_beveled_ornate_button(
        "btn_obsidian_ornate.png",
        w=256,
        h=80,
        top_rgb=(27.0, 31.0, 39.0),
        bot_rgb=(14.0, 16.0, 21.0),
        outer_gold_rgb=(184, 150, 90),
        inner_gold_rgb=(94, 72, 35),
        sheen_rgb=(1.0, 0.96, 0.88),
        sheen_strength=6.5,
    )


def generate_btn_emerald_ornate():
    """320x80 full RGBA beveled forest-emerald plate (#183526 -> #0D1E16, #C8A668 + #5E4823, 9-slice cornerPx=16)."""
    _generate_beveled_ornate_button(
        "btn_emerald_ornate.png",
        w=320,
        h=80,
        top_rgb=(24.0, 53.0, 38.0),
        bot_rgb=(13.0, 30.0, 22.0),
        outer_gold_rgb=(200, 166, 104),
        inner_gold_rgb=(94, 72, 35),
        sheen_rgb=(0.70, 1.0, 0.82),
        sheen_strength=9.5,
    )


def generate_btn_emerald_capsule():
    """
    384x96 full RGBA ornate emerald capsule matching Reference 2 (3-slice 76px fixed ends):
      - Left semicircular golden medallion orb housing (center x=46, y=48) + stepped notch tabs
      - Right semicircular golden filigree end-cap (center x=338, y=48) + pierced crescent + notch tabs
      - Rich emerald vertical gradient (#18663E -> #0B3A22) with double beveled metallic gold rails
    """
    w, h = 384, 96
    W, H = w * SS, h * SS
    s = float(SS)
    cy = H * 0.5

    cap_l = 46.0 * s
    cap_r = (w - 46.0) * s
    rail_top = 18.0 * s
    rail_bot = (h - 18.0) * s
    r_left_out = 40.0 * s
    r_left_in  = 27.0 * s
    r_right_out = 38.0 * s
    r_right_in  = 24.8 * s  # Exact match to (rail_bot - rail_top - 10.4) / 2 so right end is 100% seamless!

    # 1) Emerald green pill interior fill (covers the bar + right semicircle; left orb sits in left circle)
    fill_mask = Image.new("L", (W, H), 0)
    fdraw = ImageDraw.Draw(fill_mask)
    fdraw.ellipse([cap_l - r_left_in, cy - r_left_in, cap_l + r_left_in, cy + r_left_in], fill=255)
    fdraw.rectangle([cap_l, cy - r_right_in, cap_r, cy + r_right_in], fill=255)
    fdraw.ellipse([cap_r - r_right_in, cy - r_right_in, cap_r + r_right_in, cy + r_right_in], fill=255)
    fill_arr = np.asarray(fill_mask, dtype=np.float32) / 255.0

    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    t_y = np.clip((yy - (rail_top + 4.0 * s)) / max(1.0, (rail_bot - rail_top - 8.0 * s)), 0.0, 1.0)
    r_grad = 18.0 * (1.0 - t_y) + 7.0 * t_y
    g_grad = 96.0 * (1.0 - t_y) + 46.0 * t_y
    b_grad = 56.0 * (1.0 - t_y) + 27.0 * t_y
    sheen = np.exp(-((t_y - 0.22) / 0.18) ** 2) * (1.0 - np.clip((t_y - 0.48) * 4.0, 0.0, 1.0)) * 20.0

    canvas = Image.fromarray(np.stack([
        np.clip(r_grad + sheen * 0.55, 0, 255).astype(np.uint8),
        np.clip(g_grad + sheen * 1.10, 0, 255).astype(np.uint8),
        np.clip(b_grad + sheen * 0.65, 0, 255).astype(np.uint8),
        np.clip(fill_arr * 252.0, 0, 255).astype(np.uint8),
    ], axis=-1), mode="RGBA")

    # 2) Sculpted 3D metallic gold housing & filigree end-caps
    sil_mask = Image.new("L", (W, H), 0)
    ridge_mask = Image.new("L", (W, H), 0)
    cut_mask = Image.new("L", (W, H), 0)
    sdraw = ImageDraw.Draw(sil_mask)
    rdraw = ImageDraw.Draw(ridge_mask)
    cdraw = ImageDraw.Draw(cut_mask)

    # Left circular medallion housing + far-left equatorial stud
    sdraw.ellipse([cap_l - r_left_out, cy - r_left_out, cap_l + r_left_out, cy + r_left_out], fill=255)
    rdraw.ellipse([cap_l - (r_left_out - 3.5 * s), cy - (r_left_out - 3.5 * s),
                   cap_l + (r_left_out - 3.5 * s), cy + (r_left_out - 3.5 * s)], outline=235, width=max(1, int(round(3.5 * s))))
    _draw_diamond(sdraw, 5.5 * s, cy, 4.5 * s, 5.2 * s, alpha=255)

    # Right rounded filigree end-cap + far-right equatorial stud
    sdraw.ellipse([cap_r - r_right_out, cy - r_right_out, cap_r + r_right_out, cy + r_right_out], fill=255)
    rdraw.ellipse([cap_r - (r_right_out - 3.5 * s), cy - (r_right_out - 3.5 * s),
                   cap_r + (r_right_out - 3.5 * s), cy + (r_right_out - 3.5 * s)], outline=225, width=max(1, int(round(3.0 * s))))
    _draw_diamond(sdraw, (w - 8.5) * s, cy, 4.5 * s, 5.2 * s, alpha=255)

    # Straight horizontal double gold borders in [76..308]
    sdraw.rectangle([cap_l, rail_top - 4.0 * s, cap_r, rail_top + 6.5 * s], fill=255)
    sdraw.rectangle([cap_l, rail_bot - 6.5 * s, cap_r, rail_bot + 4.0 * s], fill=255)
    rdraw.line([(cap_l, rail_top), (cap_r, rail_top)], fill=240, width=max(1, int(round(3.2 * s))))
    rdraw.line([(cap_l, rail_bot), (cap_r, rail_bot)], fill=215, width=max(1, int(round(3.0 * s))))

    # Top & bottom stepped golden notch tabs at both end-caps (strictly inside 76px fixed ends)
    for tx in (64.5 * s, (w - 64.5) * s):
        for sy in (-1.0, 1.0):
            ty = cy + sy * 32.0 * s
            _draw_diamond(sdraw, tx, ty, 6.2 * s, 9.0 * s, alpha=255)
            _draw_diamond(rdraw, tx, ty, 3.0 * s, 4.5 * s, alpha=245)

    # Cut out the inner capsule track so the emerald fill remains visible seamlessly
    cdraw.ellipse([cap_l - r_left_in, cy - r_left_in, cap_l + r_left_in, cy + r_left_in], fill=255)
    cdraw.rectangle([cap_l + 4.0 * s, cy - r_right_in, cap_r, cy + r_right_in], fill=255)
    cdraw.ellipse([cap_r - r_right_in, cy - r_right_in, cap_r + r_right_in, cy + r_right_in], fill=255)

    sil_arr = np.asarray(sil_mask, dtype=np.float32) / 255.0
    cut_arr = np.asarray(cut_mask, dtype=np.float32) / 255.0
    frame_arr = np.clip(sil_arr * (1.0 - cut_arr), 0.0, 1.0)

    frame_img = Image.fromarray((frame_arr * 255.0).astype(np.uint8), mode="L")
    dome = np.asarray(frame_img.filter(ImageFilter.GaussianBlur(radius=2.2 * s)), dtype=np.float32) / 255.0
    ridge_arr = np.asarray(ridge_mask.filter(ImageFilter.GaussianBlur(radius=1.2 * s)), dtype=np.float32) / 255.0
    height = (0.65 * dome + 0.45 * ridge_arr) * frame_arr

    gy, gx = np.gradient(height)
    light_dot = (-gx * 0.52 - gy * 0.85) * 10.0
    lit = np.clip(0.44 + light_dot + ridge_arr * 0.36, 0.0, 1.0)

    r_g = np.where(lit < 0.38, 92.0 + (136.0 - 92.0) * (lit / 0.38), 136.0 + (236.0 - 136.0) * ((lit - 0.38) / 0.62))
    g_g = np.where(lit < 0.38, 70.0 + (108.0 - 70.0) * (lit / 0.38), 108.0 + (206.0 - 108.0) * ((lit - 0.38) / 0.62))
    b_g = np.where(lit < 0.38, 30.0 + (50.0 - 30.0) * (lit / 0.38), 50.0 + (132.0 - 50.0) * ((lit - 0.38) / 0.62))

    gold_rgba = np.stack([
        np.clip(r_g, 0, 255).astype(np.uint8),
        np.clip(g_g, 0, 255).astype(np.uint8),
        np.clip(b_g, 0, 255).astype(np.uint8),
        np.clip(frame_arr * 255.0, 0, 255).astype(np.uint8),
    ], axis=-1)

    rim_mask = frame_img.filter(ImageFilter.MaxFilter(5))
    rim_arr = np.asarray(rim_mask, dtype=np.float32) / 255.0
    rim_rgba = np.zeros((H, W, 4), dtype=np.uint8)
    rim_rgba[..., 0] = 24
    rim_rgba[..., 1] = 18
    rim_rgba[..., 2] = 9
    rim_rgba[..., 3] = np.clip(rim_arr * 230.0, 0, 255).astype(np.uint8)

    frame_layer = Image.alpha_composite(Image.fromarray(rim_rgba, mode="RGBA"), Image.fromarray(gold_rgba, mode="RGBA"))
    fdraw2 = ImageDraw.Draw(frame_layer)
    # Filigree radial engravings inside left & right semicircular rings
    for deg in range(112, 252, 18):
        a = math.radians(deg)
        p0 = (cap_l + math.cos(a) * (r_left_in + 3.0 * s), cy + math.sin(a) * (r_left_in + 3.0 * s))
        p1 = (cap_l + math.cos(a) * (r_left_out - 4.0 * s), cy + math.sin(a) * (r_left_out - 4.0 * s))
        fdraw2.line([p0, p1], fill=(54, 40, 17, 215), width=max(1, int(round(1.6 * s))))
    for deg in range(-68, 72, 18):
        a = math.radians(deg)
        p0 = (cap_r + math.cos(a) * (r_right_in + 3.0 * s), cy + math.sin(a) * (r_right_in + 3.0 * s))
        p1 = (cap_r + math.cos(a) * (r_right_out - 4.0 * s), cy + math.sin(a) * (r_right_out - 4.0 * s))
        fdraw2.line([p0, p1], fill=(54, 40, 17, 215), width=max(1, int(round(1.6 * s))))
    # Thin dark inner gold-groove along straight pill track
    fdraw2.line([(cap_l + 6.0 * s, rail_top + 4.8 * s), (cap_r, rail_top + 4.8 * s)],
                fill=(42, 32, 14, 220), width=max(1, int(round(1.3 * s))))
    fdraw2.line([(cap_l + 6.0 * s, rail_bot - 4.8 * s), (cap_r, rail_bot - 4.8 * s)],
                fill=(42, 32, 14, 220), width=max(1, int(round(1.3 * s))))

    canvas = Image.alpha_composite(canvas, frame_layer)
    out_1x = canvas.resize((w, h), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, "btn_emerald_capsule.png")
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def generate_header_stone_bg():
    """
    1024x128 full RGBA carved dark basalt/slate stone slab matching Reference 3:
      - Cool charcoal-slate stone texture (#181B21 - #262B34)
      - Angular fractured rock fissures & chiseled bevel edges along block joints
      - Horizontally seamless for clean tiling across the top header bar
    """
    w, h = 1024, 128
    rng = np.random.default_rng(20261209)

    def tileable_noise(gh, gw):
        grid = rng.uniform(0.0, 1.0, size=(gh, gw)).astype(np.float32)
        pad_g = np.concatenate([grid[:, -2:], grid, grid[:, :2]], axis=1)
        img = Image.fromarray((pad_g * 255.0).astype(np.uint8), mode="L")
        up_w = int(round(w * (gw + 4) / gw))
        up = np.asarray(img.resize((up_w, h), resample=Image.Resampling.BICUBIC), dtype=np.float32) / 255.0
        cut = int(round(w * 2 / gw))
        return up[:, cut:cut + w]

    fbm = (
        0.42 * tileable_noise(4, 16)
        + 0.30 * tileable_noise(9, 40)
        + 0.18 * tileable_noise(20, 96)
        + 0.10 * tileable_noise(48, 220)
    )
    fbm = (fbm - fbm.min()) / max(1e-6, fbm.max() - fbm.min())

    grain = rng.normal(0.0, 1.0, size=(h, w)).astype(np.float32)
    grain = np.clip(grain, -2.4, 2.4) * 0.045

    pit_rng = rng.uniform(0.0, 1.0, size=(h, w))
    pits = np.where(pit_rng < 0.015, (0.015 - pit_rng) / 0.015, 0.0).astype(np.float32)

    lum = 0.72 + 0.56 * (fbm ** 1.15) + grain - 0.28 * pits
    r = np.clip(24.0 * lum, 14, 48).astype(np.float32)
    g = np.clip(27.0 * lum, 16, 53).astype(np.float32)
    b = np.clip(33.0 * lum, 20, 64).astype(np.float32)

    crack_mask = Image.new("L", (w * 2, h * 2), 0)
    cdraw = ImageDraw.Draw(crack_mask)

    def draw_jagged_crack(pts_1x, base_w=1.8, depth=235):
        pts = [(x * 2.0, y * 2.0) for (x, y) in pts_1x]
        for i in range(len(pts) - 1):
            x0, y0 = pts[i]
            x1, y1 = pts[i + 1]
            segs = 5
            prev = (x0, y0)
            for k in range(1, segs + 1):
                t = k / segs
                jitter_x = 0.0 if k == segs else rng.uniform(-4.5, 4.5)
                jitter_y = 0.0 if k == segs else rng.uniform(-3.5, 3.5)
                nxt = (x0 + (x1 - x0) * t + jitter_x, y0 + (y1 - y0) * t + jitter_y)
                lw = max(1, int(round(base_w * 2.0 * rng.uniform(0.8, 1.25))))
                cdraw.line([prev, nxt], fill=depth, width=lw)
                prev = nxt

    draw_jagged_crack([(56, 128), (112, 68), (178, 36), (264, 58), (342, 114), (402, 128)], 2.1, 240)
    draw_jagged_crack([(178, 36), (218, 0)], 1.6, 210)
    draw_jagged_crack([(264, 58), (318, 22), (430, 8), (540, 18), (672, 14), (796, 22), (886, 62), (968, 128)], 2.0, 235)
    draw_jagged_crack([(430, 8), (446, 0)], 1.5, 195)
    draw_jagged_crack([(540, 18), (568, 0)], 1.4, 190)
    draw_jagged_crack([(796, 22), (836, 0)], 1.6, 200)
    draw_jagged_crack([(886, 62), (924, 18), (990, 0)], 1.7, 215)
    draw_jagged_crack([(392, 112), (510, 108), (642, 114), (784, 106), (892, 118)], 1.6, 200)
    draw_jagged_crack([(12, 24), (74, 48), (112, 68)], 1.3, 175)
    draw_jagged_crack([(924, 18), (1012, 34)], 1.3, 175)

    cr_1x = np.asarray(crack_mask.resize((w, h), resample=Image.Resampling.LANCZOS), dtype=np.float32) / 255.0
    cr_hi = np.roll(cr_1x, shift=(1, 1), axis=(0, 1)) * (1.0 - cr_1x * 0.85)
    cr_sh = np.roll(cr_1x, shift=(-1, -1), axis=(0, 1)) * 0.45

    yy = np.linspace(0.0, 1.0, h, dtype=np.float32)[:, None]
    edge_shade = 1.0 - 0.18 * (np.exp(-((yy / 0.09) ** 2)) + np.exp(-(((1.0 - yy) / 0.09) ** 2)))

    r = (r * edge_shade) * (1.0 - 0.72 * np.maximum(cr_1x, cr_sh)) + 26.0 * cr_hi
    g = (g * edge_shade) * (1.0 - 0.72 * np.maximum(cr_1x, cr_sh)) + 29.0 * cr_hi
    b = (b * edge_shade) * (1.0 - 0.72 * np.maximum(cr_1x, cr_sh)) + 34.0 * cr_hi

    rgba = np.stack([
        np.clip(r, 4, 80).astype(np.uint8),
        np.clip(g, 5, 86).astype(np.uint8),
        np.clip(b, 7, 98).astype(np.uint8),
        np.full((h, w), 255, dtype=np.uint8),
    ], axis=-1)

    out_path = os.path.join(ASSETS_DIR, "header_stone_bg.png")
    Image.fromarray(rgba, mode="RGBA").save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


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
    generate_diamond_emblem_gold()
    generate_header_runes_watermark()
    generate_btn_obsidian_ornate()
    generate_btn_emerald_ornate()
    generate_btn_emerald_capsule()
    generate_header_stone_bg()
    generate_window_corner_filigree()


if __name__ == "__main__":
    main()

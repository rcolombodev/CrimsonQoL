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
  - diamond_emblem_gold.png   (260x220, full RGBA 1:1 rotated square obsidian diamond + 4 corner jewels + compact filigree brackets)
  - header_runes_watermark.png (720x110, full RGBA chiseled Nordic runes + subtle carved stone fissures)
  - btn_obsidian_ornate.png   (256x80, full RGBA clean rounded dark obsidian plate + antique gold border, 9-slice cornerPx=18)
  - btn_emerald_capsule.png   (320x96, full RGBA emerald capsule + curved gold filigree ends, 3-slice 48px ends)
  - window_corner_filigree.png (256x256, full RGBA antique-gold baroque corner ornament with crimson corner accent)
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


def generate_diamond_emblem_gold():
    """
    260x220 full RGBA 1:1 rotated square obsidian diamond (<>) matching the reference header:
      - 100% clean dark obsidian core (#111114) with zero interior crossing lines
      - Double beveled metallic gold border (#DFC07A & #7A5E2A) with recessed bronze channel
      - 4 bright faceted silver-gold diamond jewels embedded at North, South, East, West tips
      - Compact baroque golden filigree brackets hugging the left & right edges
    """
    w, h = 260, 220
    W, H = w * SS, h * SS
    s = float(SS)
    cx, cy = W * 0.5, H * 0.5

    # True 1:1 rotated square diamond (rx == ry == 94) so top/bottom tips extend boldly past header borders
    rx_out  = 94.0 * s
    ry_out  = 94.0 * s
    rx_ch   = 83.5 * s
    ry_ch   = 83.5 * s
    rx_in   = 78.5 * s
    ry_in   = 78.5 * s
    rx_core = 73.5 * s
    ry_core = 73.5 * s

    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    dx = xx - cx
    dy = yy - cy

    d_out  = np.abs(dx) / rx_out + np.abs(dy) / ry_out
    d_ch   = np.abs(dx) / rx_ch + np.abs(dy) / ry_ch
    d_in   = np.abs(dx) / rx_in + np.abs(dy) / ry_in
    d_core = np.abs(dx) / rx_core + np.abs(dy) / ry_core

    # Soft outer drop shadow behind diamond
    shadow_mask = Image.new("L", (W, H), 0)
    sh_pts = [(cx, cy - ry_out + 3.2 * s), (cx + rx_out, cy + 3.2 * s),
              (cx, cy + ry_out + 3.2 * s), (cx - rx_out, cy + 3.2 * s)]
    ImageDraw.Draw(shadow_mask).polygon(sh_pts, fill=230)
    shadow_mask = shadow_mask.filter(ImageFilter.GaussianBlur(radius=4.8 * s))
    sh_arr = np.asarray(shadow_mask, dtype=np.float32) / 255.0 * 0.72

    canvas = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    sh_rgba = np.zeros((H, W, 4), dtype=np.uint8)
    sh_rgba[..., 0] = 4
    sh_rgba[..., 1] = 4
    sh_rgba[..., 2] = 6
    sh_rgba[..., 3] = np.clip(sh_arr * 255.0, 0, 255).astype(np.uint8)
    canvas = Image.alpha_composite(canvas, Image.fromarray(sh_rgba, mode="RGBA"))

    # Compact baroque golden filigree brackets hugging the left & right diamond slopes
    wings_layer = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    wdraw = ImageDraw.Draw(wings_layer)

    def draw_tapered_rgba(draw_ctx, pts, w_start, w_mid, w_end, col):
        n = len(pts)
        if n < 2:
            return
        for i in range(n - 1):
            t = i / max(1, n - 2)
            if t < 0.5:
                u = t * 2.0
                ww = w_start + (w_mid - w_start) * u
            else:
                u = (t - 0.5) * 2.0
                ww = w_mid + (w_end - w_mid) * u
            rr = max(0.5, ww * 0.5)
            x0, y0 = pts[i]
            x1, y1 = pts[i + 1]
            draw_ctx.line([(x0, y0), (x1, y1)], fill=col, width=max(1, int(round(ww))))
            draw_ctx.ellipse([x0 - rr, y0 - rr, x0 + rr, y0 + rr], fill=col)
        xf, yf = pts[-1]
        rf = max(0.5, w_end * 0.5)
        draw_ctx.ellipse([xf - rf, yf - rf, xf + rf, yf + rf], fill=col)

    for sign_x in (-1.0, 1.0):
        # Short pointed lance tip extending horizontally from lateral jewel
        stem_x0 = cx + sign_x * (rx_out + 2.0 * s)
        stem_x1 = cx + sign_x * (rx_out + 24.0 * s)
        wdraw.line([(stem_x0, cy), (stem_x1, cy)], fill=(28, 20, 9, 240), width=max(1, int(round(6.8 * s))))
        wdraw.line([(stem_x0, cy), (stem_x1, cy)], fill=(223, 192, 122, 255), width=max(1, int(round(3.6 * s))))

        for sign_y in (-1.0, 1.0):
            col_gold = (223, 192, 122, 255) if sign_y < 0 else (178, 144, 76, 248)
            col_aged = (122, 94, 42, 245)

            # Outer hugging scroll bracket sweeping from upper/lower slope toward side tip
            wing_pts = _cubic_bezier(
                (cx + sign_x * 46.0 * s, cy + sign_y * 48.0 * s),
                (cx + sign_x * 84.0 * s, cy + sign_y * 46.0 * s),
                (cx + sign_x * 112.0 * s, cy + sign_y * 28.0 * s),
                (cx + sign_x * 124.0 * s, cy + sign_y * 6.0 * s),
                steps=32,
            )
            draw_tapered_rgba(wdraw, wing_pts, 5.2 * s, 8.0 * s, 3.2 * s, (28, 20, 9, 240))
            draw_tapered_rgba(wdraw, wing_pts, 3.0 * s, 5.0 * s, 1.8 * s, col_gold)

            # Inner counter-curl tucking gracefully behind the outer bracket
            curl_pts = _cubic_bezier(
                (cx + sign_x * 76.0 * s, cy + sign_y * 30.0 * s),
                (cx + sign_x * 98.0 * s, cy + sign_y * 36.0 * s),
                (cx + sign_x * 110.0 * s, cy + sign_y * 22.0 * s),
                (cx + sign_x * 96.0 * s, cy + sign_y * 14.0 * s),
                steps=24,
            )
            draw_tapered_rgba(wdraw, curl_pts, 3.4 * s, 4.8 * s, 2.4 * s, (28, 20, 9, 225))
            draw_tapered_rgba(wdraw, curl_pts, 2.0 * s, 3.0 * s, 1.4 * s, col_aged)

            # Upper/lower subtle shoulder flourish near top/bottom slopes
            sh_pts = _cubic_bezier(
                (cx + sign_x * 30.0 * s, cy + sign_y * 64.0 * s),
                (cx + sign_x * 58.0 * s, cy + sign_y * 66.0 * s),
                (cx + sign_x * 78.0 * s, cy + sign_y * 54.0 * s),
                (cx + sign_x * 84.0 * s, cy + sign_y * 40.0 * s),
                steps=22,
            )
            draw_tapered_rgba(wdraw, sh_pts, 3.0 * s, 4.4 * s, 1.8 * s, (28, 20, 9, 215))
            draw_tapered_rgba(wdraw, sh_pts, 1.8 * s, 2.8 * s, 1.0 * s, col_aged)

    canvas = Image.alpha_composite(canvas, wings_layer)

    # Obsidian core + double beveled metallic gold diamond frame
    body = np.zeros((H, W, 4), dtype=np.float32)

    in_outer = d_out <= 1.0
    in_ch    = d_ch <= 1.0
    in_inner = d_in <= 1.0
    in_core  = d_core <= 1.0

    facet_lit = np.clip(0.56 + 0.32 * (-dy / ry_out) + 0.24 * (-dx / rx_out), 0.14, 1.06)

    # 1) Outer beveled gold border (#DFC07A = 223,192,122 -> #7A5E2A = 122,94,42)
    outer_ring = in_outer & (~in_ch)
    t_ring = np.clip((d_out - 0.888) / (1.0 - 0.888), 0.0, 1.0)
    bevel_crest = 0.72 + 0.38 * np.sin(t_ring * math.pi)
    mix_hi = np.clip(facet_lit * bevel_crest, 0.0, 1.0)
    body[outer_ring, 0] = np.clip(112.0 + (228.0 - 112.0) * mix_hi, 0, 255)[outer_ring]
    body[outer_ring, 1] = np.clip(86.0  + (196.0 - 86.0)  * mix_hi, 0, 255)[outer_ring]
    body[outer_ring, 2] = np.clip(38.0  + (126.0 - 38.0)  * mix_hi, 0, 255)[outer_ring]
    body[outer_ring, 3] = 255.0

    # 2) Deep recessed dark bronze channel between the two gold borders
    channel_ring = in_ch & (~in_inner)
    body[channel_ring, 0] = 24.0 + 12.0 * facet_lit[channel_ring]
    body[channel_ring, 1] = 19.0 + 10.0 * facet_lit[channel_ring]
    body[channel_ring, 2] = 11.0 + 6.0  * facet_lit[channel_ring]
    body[channel_ring, 3] = 255.0

    # 3) Inner aged-gold border (#7A5E2A -> #C8A86B)
    inner_ring = in_inner & (~in_core)
    mix_in = np.clip(facet_lit * 0.80, 0.0, 1.0)
    body[inner_ring, 0] = np.clip(96.0 + (208.0 - 96.0) * mix_in, 0, 255)[inner_ring]
    body[inner_ring, 1] = np.clip(74.0 + (174.0 - 74.0) * mix_in, 0, 255)[inner_ring]
    body[inner_ring, 2] = np.clip(34.0 + (106.0 - 34.0) * mix_in, 0, 255)[inner_ring]
    body[inner_ring, 3] = 255.0

    # 4) 100% clean dark obsidian-umber core (#121114 center -> #0A0A0D inner rim)
    t_c = np.clip(d_core, 0.0, 1.0)
    rim_ao = 1.0 - 0.44 * (t_c ** 2.8)
    body[in_core, 0] = 22.0 * rim_ao[in_core]
    body[in_core, 1] = 20.0 * rim_ao[in_core]
    body[in_core, 2] = 22.0 * rim_ao[in_core]
    body[in_core, 3] = 255.0

    body_img = Image.fromarray(np.clip(body, 0, 255).astype(np.uint8), mode="RGBA")
    bdraw = ImageDraw.Draw(body_img)

    pts_out = [(cx, cy - ry_out), (cx + rx_out, cy), (cx, cy + ry_out), (cx - rx_out, cy)]
    pts_in  = [(cx, cy - ry_core), (cx + rx_core, cy), (cx, cy + ry_core), (cx - rx_core, cy)]
    for i in range(4):
        bdraw.line([pts_out[i], pts_out[(i + 1) % 4]], fill=(30, 21, 9, 245), width=max(1, int(round(2.0 * s))))
        bdraw.line([pts_in[i], pts_in[(i + 1) % 4]], fill=(48, 36, 16, 225), width=max(1, int(round(1.3 * s))))
    bdraw.line([pts_out[3], pts_out[0]], fill=(246, 224, 164, 235), width=max(1, int(round(1.8 * s))))
    bdraw.line([pts_out[0], pts_out[1]], fill=(228, 196, 126, 205), width=max(1, int(round(1.5 * s))))

    # 4 bright faceted silver-gold diamond jewels set in dark bronze bezels at North, South, East, West
    def draw_silver_gem(gx, gy, rx, ry):
        b_rx, b_ry = rx + 3.2 * s, ry + 3.2 * s
        # Outer gold rim around socket
        bdraw.polygon([(gx, gy - b_ry - 1.5 * s), (gx + b_rx + 1.5 * s, gy),
                       (gx, gy + b_ry + 1.5 * s), (gx - b_rx - 1.5 * s, gy)],
                      fill=(28, 20, 9, 250))
        bdraw.polygon([(gx, gy - b_ry), (gx + b_rx, gy), (gx, gy + b_ry), (gx - b_rx, gy)],
                      fill=(178, 144, 76, 255))
        # Dark recessed jewel bezel
        s_rx, s_ry = rx + 1.2 * s, ry + 1.2 * s
        bdraw.polygon([(gx, gy - s_ry), (gx + s_rx, gy), (gx, gy + s_ry), (gx - s_rx, gy)],
                      fill=(24, 20, 14, 255))
        # 4 bright faceted silver-champagne gem facets
        t_pt = (gx, gy - ry)
        r_pt = (gx + rx, gy)
        b_pt = (gx, gy + ry)
        l_pt = (gx - rx, gy)
        c_pt = (gx, gy)
        bdraw.polygon([t_pt, c_pt, l_pt], fill=(252, 248, 240, 255))
        bdraw.polygon([t_pt, r_pt, c_pt], fill=(226, 218, 204, 255))
        bdraw.polygon([l_pt, c_pt, b_pt], fill=(184, 174, 158, 255))
        bdraw.polygon([c_pt, r_pt, b_pt], fill=(138, 128, 114, 255))

    draw_silver_gem(cx, cy - ry_out + 2.0 * s, 7.6 * s, 8.2 * s)
    draw_silver_gem(cx, cy + ry_out - 2.0 * s, 7.6 * s, 8.2 * s)
    draw_silver_gem(cx - rx_out + 1.0 * s, cy, 8.2 * s, 7.6 * s)
    draw_silver_gem(cx + rx_out - 1.0 * s, cy, 8.2 * s, 7.6 * s)

    canvas = Image.alpha_composite(canvas, body_img)
    out_1x = canvas.resize((w, h), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, "diamond_emblem_gold.png")
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def generate_header_runes_watermark():
    """
    720x110 full RGBA chiseled Nordic rune frieze with subtle carved slate-stone cracks:
      - Two clean rune words separated by a central space (no center diamond)
      - Deep carved dark groove rgba(3, 4, 6, 238) + subtle stone bevel rim light
      - Faint diagonal carved rock fissure lines fading softly toward left/right edges
    """
    w, h = 720, 110
    W, H = w * SS, h * SS
    s = float(SS)
    cy = H * 0.5

    runes_left = [
        # Raido (R)
        [((-0.34, -0.50), (-0.34, 0.50)), ((-0.34, -0.50), (0.34, -0.16)), ((0.34, -0.16), (-0.34, 0.06)), ((-0.34, 0.06), (0.38, 0.50))],
        # Tiwaz (T)
        [((0.0, -0.50), (0.0, 0.50)), ((-0.40, -0.14), (0.0, -0.50)), ((0.0, -0.50), (0.40, -0.14))],
        # Sowilo (S)
        [((0.30, -0.50), (-0.30, -0.04)), ((-0.30, -0.04), (0.30, 0.06)), ((0.30, 0.06), (-0.30, 0.50))],
        # Isa / Thurisaz
        [((0.0, -0.50), (0.0, 0.50)), ((0.0, -0.26), (0.38, -0.02)), ((0.38, -0.02), (0.0, 0.24))],
        # Fehu (F)
        [((-0.34, -0.50), (-0.34, 0.50)), ((-0.34, -0.44), (0.36, -0.14)), ((-0.34, -0.04), (0.32, 0.24))],
        # Hagalaz (H)
        [((-0.34, -0.50), (-0.34, 0.50)), ((0.34, -0.50), (0.34, 0.50)), ((-0.34, -0.12), (0.34, 0.16))],
        # Ansuz (A)
        [((-0.32, -0.50), (-0.32, 0.50)), ((-0.32, -0.48), (0.36, -0.16)), ((-0.32, -0.10), (0.32, 0.20))],
    ]
    runes_right = [
        # Perth / Wunjo
        [((-0.34, -0.50), (-0.34, 0.50)), ((-0.34, -0.48), (0.36, -0.14)), ((0.36, -0.14), (-0.34, 0.16))],
        # Ehwaz / Fehu
        [((-0.34, -0.50), (-0.34, 0.50)), ((-0.34, -0.44), (0.36, -0.14)), ((-0.34, -0.04), (0.32, 0.24))],
        # Dagaz / Othala
        [((0.0, -0.50), (-0.36, -0.10)), ((0.0, -0.50), (0.36, -0.10)), ((-0.36, -0.10), (0.36, 0.50)), ((0.36, -0.10), (-0.36, 0.50))],
        # Mannaz (M)
        [((-0.34, -0.50), (-0.34, 0.50)), ((0.34, -0.50), (0.34, 0.50)), ((-0.34, -0.48), (0.34, 0.06)), ((0.34, -0.48), (-0.34, 0.06))],
        # Raido
        [((-0.34, -0.50), (-0.34, 0.50)), ((-0.34, -0.50), (0.34, -0.16)), ((0.34, -0.16), (-0.34, 0.06)), ((-0.34, 0.06), (0.38, 0.50))],
        # Thurisaz
        [((0.0, -0.50), (0.0, 0.50)), ((0.0, -0.26), (0.38, -0.02)), ((0.38, -0.02), (0.0, 0.24))],
    ]

    glyph_mask = Image.new("L", (W, H), 0)
    gdraw = ImageDraw.Draw(glyph_mask)

    rune_h = 46.0 * s
    rune_w = 27.0 * s
    lw = max(1, int(round(4.6 * s)))
    r0 = lw * 0.45

    def draw_rune(segs, gx, gy):
        for (u0, v0), (u1, v1) in segs:
            p0 = (gx + u0 * rune_w, gy + v0 * rune_h)
            p1 = (gx + u1 * rune_w, gy + v1 * rune_h)
            gdraw.line([p0, p1], fill=255, width=lw)
            gdraw.ellipse([p0[0] - r0, p0[1] - r0, p0[0] + r0, p0[1] + r0], fill=255)
            gdraw.ellipse([p1[0] - r0, p1[1] - r0, p1[0] + r0, p1[1] + r0], fill=255)

            dx, dy = p1[0] - p0[0], p1[1] - p0[1]
            ln = math.hypot(dx, dy)
            if ln > 1e-3:
                nx, ny = -dy / ln, dx / ln
                flare = 2.8 * s
                for pt in (p0, p1):
                    gdraw.line([(pt[0] - nx * flare, pt[1] - ny * flare),
                                (pt[0] + nx * flare, pt[1] + ny * flare)],
                               fill=235, width=max(1, int(round(2.0 * s))))

    step_x = 43.0 * s
    left_start = (w * 0.5 - 32.0 - 6.0 * 43.0) * s
    right_start = (w * 0.5 + 32.0) * s

    for i, segs in enumerate(runes_left):
        draw_rune(segs, left_start + i * step_x, cy)

    for i, segs in enumerate(runes_right):
        draw_rune(segs, right_start + i * step_x, cy)

    # Subtle carved jagged stone fissures across the rune slate (fading out softly at left/right edges)
    crack_mask = Image.new("L", (W, H), 0)
    cdraw = ImageDraw.Draw(crack_mask)
    cracks = [
        [(65*s, 18*s), (88*s, 29*s), (102*s, 41*s), (126*s, 49*s), (144*s, 61*s), (168*s, 72*s), (188*s, 89*s)],
        [(144*s, 61*s), (162*s, 49*s), (184*s, 42*s), (206*s, 27*s)],
        [(264*s, 12*s), (282*s, 28*s), (294*s, 45*s), (314*s, 58*s), (328*s, 76*s), (344*s, 96*s)],
        [(398*s, 20*s), (418*s, 36*s), (434*s, 49*s), (456*s, 58*s), (474*s, 72*s), (498*s, 90*s)],
        [(456*s, 58*s), (480*s, 46*s), (508*s, 38*s), (542*s, 20*s)],
        [(574*s, 24*s), (596*s, 42*s), (614*s, 55*s), (634*s, 72*s), (652*s, 86*s)],
    ]
    for pts in cracks:
        cdraw.line(pts, fill=105, width=max(1, int(round(1.6 * s))))

    def shift_mask(img: Image.Image, dx_px: float, dy_px: float) -> np.ndarray:
        shifted = img.transform(
            img.size,
            Image.Transform.AFFINE,
            (1.0, 0.0, -dx_px, 0.0, 1.0, -dy_px),
            resample=Image.Resampling.BILINEAR,
        )
        return np.asarray(shifted, dtype=np.float32) / 255.0

    # Horizontal soft fade near edges so stone cracks never cut sharply at texture bounds
    xx = np.linspace(0.0, 1.0, W, dtype=np.float32)[None, :]
    edge_fade = np.clip(np.minimum(xx / 0.10, (1.0 - xx) / 0.10), 0.0, 1.0)

    hi_mask_arr = (shift_mask(glyph_mask, 0.8 * s, 1.8 * s) * 0.95 + shift_mask(crack_mask, 0.8 * s, 1.4 * s) * 0.45) * edge_fade
    sh_mask_arr = shift_mask(glyph_mask, 0.0, -1.5 * s)
    core_arr = np.asarray(glyph_mask, dtype=np.float32) / 255.0
    crack_arr = (np.asarray(crack_mask, dtype=np.float32) / 255.0) * edge_fade
    dark_mask_arr = np.clip(np.maximum(np.maximum(sh_mask_arr, core_arr * 0.96), crack_arr * 0.65), 0.0, 1.0)

    canvas = Image.new("RGBA", (W, H), (0, 0, 0, 0))

    hi_rgba = np.zeros((H, W, 4), dtype=np.uint8)
    hi_rgba[..., 0] = 162
    hi_rgba[..., 1] = 148
    hi_rgba[..., 2] = 126
    hi_rgba[..., 3] = np.clip(hi_mask_arr * 105.0, 0, 255).astype(np.uint8)
    canvas = Image.alpha_composite(canvas, Image.fromarray(hi_rgba, mode="RGBA"))

    sh_rgba = np.zeros((H, W, 4), dtype=np.uint8)
    sh_rgba[..., 0] = 3
    sh_rgba[..., 1] = 4
    sh_rgba[..., 2] = 6
    sh_rgba[..., 3] = np.clip(dark_mask_arr * 238.0, 0, 255).astype(np.uint8)
    canvas = Image.alpha_composite(canvas, Image.fromarray(sh_rgba, mode="RGBA"))

    out_1x = canvas.resize((w, h), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, "header_runes_watermark.png")
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def generate_window_corner_filigree():
    """
    256x256 full RGBA sleek baroque/dark-fantasy metallic gold corner ornament (#DFC07A with #7A5E2A shading)
    with a small crimson-ruby corner jewel tucked in the outer corner vertex, hugging the window edges cleanly.
    """
    size = 256
    S = size * SS
    s = float(SS)

    sil_mask = Image.new("L", (S, S), 0)
    ridge_mask = Image.new("L", (S, S), 0)
    sdraw = ImageDraw.Draw(sil_mask)
    rdraw = ImageDraw.Draw(ridge_mask)

    # Outer L-rail hugging the top-left corner inside 190x190 px
    d_rail = 7.0 * s
    sdraw.line([(d_rail, 186.0 * s), (d_rail, d_rail), (186.0 * s, d_rail)], fill=255, width=max(1, int(round(11.0 * s))))
    rdraw.line([(d_rail, 182.0 * s), (d_rail, d_rail), (182.0 * s, d_rail)], fill=240, width=max(1, int(round(4.4 * s))))

    # Sleek corner bracket arch bridging (102, 16) -> (30, 30) -> (16, 102)
    arch = _cubic_bezier((102.0 * s, 16.0 * s), (54.0 * s, 21.0 * s), (21.0 * s, 54.0 * s), (16.0 * s, 102.0 * s), steps=44)
    _draw_tapered_curve(sdraw, arch, 6.2 * s, 12.0 * s, 6.2 * s, alpha=255)
    _draw_tapered_curve(rdraw, arch, 2.5 * s, 5.0 * s, 2.5 * s, alpha=235)

    # Sculpted corner bezel around (20, 20)
    _draw_diamond(sdraw, 20.0 * s, 20.0 * s, 16.0 * s, 16.0 * s, alpha=255)
    _draw_diamond(rdraw, 20.0 * s, 20.0 * s, 9.5 * s, 9.5 * s, alpha=250)

    # Subtle inward acanthus finial
    _draw_acanthus_leaf(sdraw, (30.0 * s, 30.0 * s), (62.0 * s, 62.0 * s), 10.5 * s, 10.5 * s, alpha=255)
    _draw_acanthus_leaf(rdraw, (32.0 * s, 32.0 * s), (56.0 * s, 56.0 * s), 4.4 * s, 4.4 * s, alpha=245)

    def draw_arm(swap_xy: bool):
        def P(x, y):
            return (y * s, x * s) if swap_xy else (x * s, y * s)

        # Sleek primary S-scroll hugging close to the border rail (stays <= 42px from edge)
        s1 = _cubic_bezier(P(38.0, 16.0), P(62.0, 44.0), P(96.0, 40.0), P(118.0, 15.0), steps=40)
        _draw_tapered_curve(sdraw, s1, 6.5 * s, 10.8 * s, 6.0 * s, alpha=255)
        _draw_tapered_curve(rdraw, s1, 2.5 * s, 4.8 * s, 2.4 * s, alpha=230)

        c1 = _cubic_bezier(P(58.0, 31.0), P(76.0, 46.0), P(98.0, 42.0), P(88.0, 26.0), steps=30)
        _draw_tapered_curve(sdraw, c1, 5.8 * s, 7.6 * s, 4.4 * s, alpha=252)
        ex1, ey1 = P(86.5, 25.5)
        sdraw.ellipse([ex1 - 6.0 * s, ey1 - 6.0 * s, ex1 + 6.0 * s, ey1 + 6.0 * s], fill=255)
        rdraw.ellipse([ex1 - 2.8 * s, ey1 - 2.8 * s, ex1 + 2.8 * s, ey1 + 2.8 * s], fill=235)

        _draw_acanthus_leaf(sdraw, P(48.0, 24.0), P(84.0, 16.5), 8.2 * s, 5.8 * s, alpha=252)

        # Secondary S-scroll tapering cleanly to 188px
        s2 = _cubic_bezier(P(114.0, 15.0), P(134.0, 36.0), P(162.0, 28.0), P(188.0, 10.5), steps=36)
        _draw_tapered_curve(sdraw, s2, 5.8 * s, 8.6 * s, 2.6 * s, alpha=255)
        _draw_tapered_curve(rdraw, s2, 2.2 * s, 3.6 * s, 1.0 * s, alpha=215)
        _draw_acanthus_leaf(sdraw, P(128.0, 20.0), P(168.0, 13.0), 6.2 * s, 4.2 * s, alpha=248)

        _draw_diamond(sdraw, *P(116.0, 13.5), 7.0 * s, 7.0 * s, alpha=255)
        _draw_diamond(rdraw, *P(116.0, 13.5), 3.6 * s, 3.6 * s, alpha=245)

    draw_arm(False)
    draw_arm(True)

    sil_arr = np.asarray(sil_mask, dtype=np.float32) / 255.0
    ridge_arr = np.asarray(ridge_mask.filter(ImageFilter.GaussianBlur(radius=1.4 * s)), dtype=np.float32) / 255.0
    dome = np.asarray(sil_mask.filter(ImageFilter.GaussianBlur(radius=2.6 * s)), dtype=np.float32) / 255.0
    height = (0.68 * dome + 0.48 * ridge_arr) * sil_arr

    gy, gx = np.gradient(height)
    light_dot = (-gx * 0.68 - gy * 0.72) * 11.5
    crest_lift = (ridge_arr * 0.42 + dome * 0.22 - 0.18)
    lit = np.clip(0.38 + light_dot + crest_lift, 0.0, 1.0)

    r_gold = np.where(lit < 0.35,
                      84.0 + (122.0 - 84.0) * (lit / 0.35),
                      np.where(lit < 0.72,
                               122.0 + (223.0 - 122.0) * ((lit - 0.35) / 0.37),
                               223.0 + (246.0 - 223.0) * ((lit - 0.72) / 0.28)))
    g_gold = np.where(lit < 0.35,
                      64.0 + (94.0 - 64.0) * (lit / 0.35),
                      np.where(lit < 0.72,
                               94.0 + (192.0 - 94.0) * ((lit - 0.35) / 0.37),
                               192.0 + (224.0 - 192.0) * ((lit - 0.72) / 0.28)))
    b_gold = np.where(lit < 0.35,
                      28.0 + (42.0 - 28.0) * (lit / 0.35),
                      np.where(lit < 0.72,
                               42.0 + (122.0 - 42.0) * ((lit - 0.35) / 0.37),
                               122.0 + (164.0 - 122.0) * ((lit - 0.72) / 0.28)))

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
    sh_rgba[..., 3] = np.clip(sh_arr * 190.0, 0, 255).astype(np.uint8)
    canvas = Image.alpha_composite(canvas, Image.fromarray(sh_rgba, mode="RGBA"))

    rim_rgba = np.zeros((S, S, 4), dtype=np.uint8)
    rim_rgba[..., 0] = 32
    rim_rgba[..., 1] = 24
    rim_rgba[..., 2] = 10
    rim_rgba[..., 3] = np.clip(rim_arr * 240.0, 0, 255).astype(np.uint8)
    canvas = Image.alpha_composite(canvas, Image.fromarray(rim_rgba, mode="RGBA"))

    canvas = Image.alpha_composite(canvas, Image.fromarray(gold_rgba, mode="RGBA"))

    # Deep crimson corner cabochon jewel at (20, 20)
    gem_layer = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    gdraw = ImageDraw.Draw(gem_layer)
    gx, gy = 20.0 * s, 20.0 * s
    _draw_diamond(gdraw, gx, gy, 7.6 * s, 7.6 * s, alpha=(28, 18, 8, 250))
    _draw_diamond(gdraw, gx, gy, 5.6 * s, 5.6 * s, alpha=(146, 36, 38, 255))
    gdraw.ellipse([gx - 2.6 * s, gy - 2.6 * s, gx + 0.6 * s, gy + 0.6 * s], fill=(224, 118, 112, 220))
    canvas = Image.alpha_composite(canvas, gem_layer)

    out_1x = canvas.resize((size, size), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, "window_corner_filigree.png")
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({size}x{size})")


def generate_btn_obsidian_ornate():
    """
    256x80 full RGBA clean rounded dark obsidian plate compatible with 9-slice (cornerPx = 18):
      - Vertical obsidian gradient #1A1E26 -> #0D0F13
      - Crisp antique gold double bevel border (#B49658 outer + #584624 inner groove)
      - Used for Revelacoes, Observar, ?, and X
    """
    w, h = 256, 80
    W, H = w * SS, h * SS
    s = float(SS)

    pad = 1.5 * s
    rad = 5.5 * s
    x0, y0 = pad, pad
    x1, y1 = W - pad, H - pad

    fill_mask = Image.new("L", (W, H), 0)
    ImageDraw.Draw(fill_mask).rounded_rectangle([x0, y0, x1, y1], radius=rad, fill=255)
    fill_arr = np.asarray(fill_mask, dtype=np.float32) / 255.0

    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    t_y = np.clip((yy - y0) / max(1.0, y1 - y0), 0.0, 1.0)
    r_grad = 26.0 * (1.0 - t_y) + 12.0 * t_y
    g_grad = 30.0 * (1.0 - t_y) + 14.0 * t_y
    b_grad = 38.0 * (1.0 - t_y) + 18.0 * t_y

    sheen = np.exp(-((t_y - 0.14) / 0.18) ** 2) * (1.0 - np.clip((t_y - 0.45) * 4.0, 0.0, 1.0)) * 7.0
    body_rgba = np.stack([
        np.clip(r_grad + sheen, 0, 255).astype(np.uint8),
        np.clip(g_grad + sheen * 0.95, 0, 255).astype(np.uint8),
        np.clip(b_grad + sheen * 0.85, 0, 255).astype(np.uint8),
        np.clip(fill_arr * 250.0, 0, 255).astype(np.uint8),
    ], axis=-1)
    canvas = Image.fromarray(body_rgba, mode="RGBA")

    overlay = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    odraw = ImageDraw.Draw(overlay)

    ins = 3.2 * s
    odraw.rounded_rectangle([x0 + ins, y0 + ins, x1 - ins, y1 - ins],
                            radius=max(1.0, rad - ins * 0.5),
                            outline=(88, 70, 36, 215), width=max(1, int(round(1.4 * s))))
    odraw.rounded_rectangle([x0, y0, x1, y1],
                            radius=rad,
                            outline=(34, 26, 12, 235), width=max(1, int(round(2.8 * s))))
    odraw.rounded_rectangle([x0, y0, x1, y1],
                            radius=rad,
                            outline=(180, 150, 88, 255), width=max(1, int(round(1.9 * s))))
    odraw.line([(x0 + rad, y0 + 0.5 * s), (x1 - rad, y0 + 0.5 * s)],
               fill=(226, 198, 134, 215), width=max(1, int(round(1.0 * s))))

    canvas = Image.alpha_composite(canvas, overlay)
    out_1x = canvas.resize((w, h), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, "btn_obsidian_ornate.png")
    out_1x.save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def generate_btn_emerald_capsule():
    """
    320x96 full RGBA emerald-green capsule with curved baroque gold filigree end-curls (48px fixed ends):
      - Rich emerald gradient (#1C693D -> #0E371F) with radial center glow
      - Double beveled metallic gold border (#DFC07A outer + #7A5E2A inner)
      - Baroque gold filigree wing curls at left & right ends matching Saque automatico ATIVO
    """
    w, h = 320, 96
    W, H = w * SS, h * SS
    s = float(SS)

    sh_l = 48.0 * s
    sh_r = (w - 48.0) * s
    x0 = 17.0 * s
    x1 = (w - 17.0) * s
    top_y = 16.0 * s
    bot_y = (h - 16.0) * s
    rad = 30.0 * s   # x0 + rad = 47.0 < 48.0 so 3-slice center [48..272] is 100% flat!
    cy = H * 0.5

    fill_mask = Image.new("L", (W, H), 0)
    ImageDraw.Draw(fill_mask).rounded_rectangle([x0, top_y, x1, bot_y], radius=rad, fill=255)
    fill_arr = np.asarray(fill_mask, dtype=np.float32) / 255.0

    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    t_y = np.clip((yy - top_y) / max(1.0, bot_y - top_y), 0.0, 1.0)
    t_x = np.abs(xx / (W - 1) - 0.5) * 2.0

    # Emerald green gradient with bright central glow
    glow_x = np.exp(-((t_x * 0.85) ** 2))
    r_grad = (20.0 + 14.0 * glow_x) * (1.0 - 0.35 * t_y)
    g_grad = (86.0 + 42.0 * glow_x) * (1.0 - 0.38 * t_y)
    b_grad = (48.0 + 20.0 * glow_x) * (1.0 - 0.38 * t_y)
    sheen = np.exp(-((t_y - 0.22) / 0.18) ** 2) * (1.0 - np.clip((t_y - 0.50) * 4.0, 0.0, 1.0)) * 22.0

    body_rgba = np.stack([
        np.clip(r_grad + sheen * 0.55, 0, 255).astype(np.uint8),
        np.clip(g_grad + sheen * 1.15, 0, 255).astype(np.uint8),
        np.clip(b_grad + sheen * 0.70, 0, 255).astype(np.uint8),
        np.clip(fill_arr * 252.0, 0, 255).astype(np.uint8),
    ], axis=-1)
    canvas = Image.fromarray(body_rgba, mode="RGBA")

    overlay = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    odraw = ImageDraw.Draw(overlay)

    # Double metallic gold frame around capsule
    ins = 4.2 * s
    odraw.rounded_rectangle([x0 + ins, top_y + ins, x1 - ins, bot_y - ins],
                            radius=max(2.0, rad - ins * 0.6),
                            outline=(122, 94, 42, 230), width=max(1, int(round(1.8 * s))))
    odraw.rounded_rectangle([x0, top_y, x1, bot_y],
                            radius=rad,
                            outline=(34, 24, 10, 240), width=max(1, int(round(4.6 * s))))
    odraw.rounded_rectangle([x0, top_y, x1, bot_y],
                            radius=rad,
                            outline=(223, 192, 122, 255), width=max(1, int(round(3.0 * s))))
    odraw.line([(sh_l, top_y + 0.6 * s), (sh_r, top_y + 0.6 * s)],
               fill=(246, 224, 164, 220), width=max(1, int(round(1.4 * s))))

    # Curved baroque gold filigree curls hugging the left & right rounded caps (strictly inside 48px ends)
    def draw_tapered_rgba(draw_ctx, pts, w_start, w_mid, w_end, col):
        n = len(pts)
        if n < 2:
            return
        for i in range(n - 1):
            t = i / max(1, n - 2)
            ww = w_start + (w_mid - w_start) * (t * 2.0) if t < 0.5 else w_mid + (w_end - w_mid) * ((t - 0.5) * 2.0)
            rr = max(0.5, ww * 0.5)
            x_a, y_a = pts[i]
            x_b, y_b = pts[i + 1]
            draw_ctx.line([(x_a, y_a), (x_b, y_b)], fill=col, width=max(1, int(round(ww))))
            draw_ctx.ellipse([x_a - rr, y_a - rr, x_a + rr, y_a + rr], fill=col)
        xf, yf = pts[-1]
        rf = max(0.5, w_end * 0.5)
        draw_ctx.ellipse([xf - rf, yf - rf, xf + rf, yf + rf], fill=col)

    for is_right in (False, True):
        sx = -1.0 if is_right else 1.0
        base_x = (w * s) if is_right else 0.0
        for sy in (-1.0, 1.0):
            # Outer sweeping filigree wing flaring out from capsule shoulder to edge
            pts = _cubic_bezier(
                (base_x + sx * 42.0 * s, cy + sy * 34.0 * s),
                (base_x + sx * 24.0 * s, cy + sy * 36.0 * s),
                (base_x + sx * 12.0 * s, cy + sy * 22.0 * s),
                (base_x + sx * 4.5 * s,  cy + sy * 8.0 * s),
                steps=24,
            )
            draw_tapered_rgba(odraw, pts, 3.2 * s, 4.8 * s, 2.2 * s, (30, 21, 9, 240))
            draw_tapered_rgba(odraw, pts, 1.8 * s, 3.0 * s, 1.3 * s, (223, 192, 122, 255) if sy < 0 else (182, 148, 78, 250))

            # Tight inner curl tucking toward capsule tip
            c_pts = _cubic_bezier(
                (base_x + sx * 26.0 * s, cy + sy * 26.0 * s),
                (base_x + sx * 14.0 * s, cy + sy * 28.0 * s),
                (base_x + sx * 9.0 * s,  cy + sy * 16.0 * s),
                (base_x + sx * 16.0 * s, cy + sy * 10.0 * s),
                steps=18,
            )
            draw_tapered_rgba(odraw, c_pts, 2.2 * s, 3.2 * s, 1.6 * s, (30, 21, 9, 220))
            draw_tapered_rgba(odraw, c_pts, 1.3 * s, 2.0 * s, 1.0 * s, (206, 174, 102, 245))

        # Small gold side finial stud at the extreme outer tip
        tx = base_x + sx * 6.5 * s
        odraw.polygon([(tx, cy - 5.5 * s), (tx + sx * 4.5 * s, cy), (tx, cy + 5.5 * s), (tx - sx * 4.5 * s, cy)],
                      fill=(30, 21, 9, 245))
        odraw.polygon([(tx, cy - 3.8 * s), (tx + sx * 3.0 * s, cy), (tx, cy + 3.8 * s), (tx - sx * 3.0 * s, cy)],
                      fill=(223, 192, 122, 255))

    canvas = Image.alpha_composite(canvas, overlay)
    out_1x = canvas.resize((w, h), resample=Image.Resampling.LANCZOS)
    out_path = os.path.join(ASSETS_DIR, "btn_emerald_capsule.png")
    out_1x.save(out_path, optimize=True)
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
    generate_btn_emerald_capsule()
    generate_window_corner_filigree()


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""
Generate clean high-definition RGBA PNG textures for CrimsonQoL cards and detail panels.
Uses 4x supersampling (LANCZOS downsample) for crisp anti-aliased edges and pure
white (#FFFFFF + alpha) overlays for dynamic D3D12 / ImGui tier color tinting.

Outputs in mod/assets/:
  - card_obsidian_bg.png    (512x640)
  - card_filigree_frame.png (512x640, 96x96 corner zones for 9-slice)
  - sigil_weapon.png        (384x384)
  - sigil_armor.png         (384x384)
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


def _make_value_noise(h, w, gh, gw, rng):
    grid = rng.uniform(0.0, 1.0, size=(gh, gw)).astype(np.float32)
    img = Image.fromarray((grid * 255.0).astype(np.uint8), mode="L")
    up = img.resize((w, h), resample=Image.Resampling.BICUBIC)
    return np.asarray(up, dtype=np.float32) / 255.0


def generate_obsidian_bg():
    """512x640 engraved dark obsidian stone (#0E1015) with mineral grain, micro-veins, and vignette."""
    w, h = 512, 640
    rng = np.random.default_rng(20261206)

    # Multi-octave fractal stone base (fine mineral variation, zero contour loops)
    fbm_low = (
        0.48 * _make_value_noise(h, w, 6, 5, rng)
        + 0.30 * _make_value_noise(h, w, 14, 11, rng)
        + 0.22 * _make_value_noise(h, w, 28, 22, rng)
    )
    fbm_hi = (
        0.45 * _make_value_noise(h, w, 56, 44, rng)
        + 0.35 * _make_value_noise(h, w, 112, 88, rng)
        + 0.20 * _make_value_noise(h, w, 224, 176, rng)
    )
    fbm = 0.55 * fbm_low + 0.45 * fbm_hi
    fbm = (fbm - fbm.min()) / max(1e-6, fbm.max() - fbm.min())

    # Fine mineral micro-grain + subtle engraved stone pitting
    fine_grain = rng.normal(0.0, 1.0, size=(h, w)).astype(np.float32)
    fine_grain = np.clip(fine_grain, -2.5, 2.5) * 0.022

    # Organic domain-warped diagonal mineral micro-veins (non-periodic fBm ridges)
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    wx = (_make_value_noise(h, w, 12, 10, rng) - 0.5) * 0.45
    wy = (_make_value_noise(h, w, 12, 10, rng) - 0.5) * 0.45

    def ridge_layer(freq_u, freq_v, seed_gh, seed_gw, power):
        base = _make_value_noise(h, w, seed_gh, seed_gw, rng)
        # Mild linear ramp mod 1 avoided: blend fbm noise with directional shear
        grad = ((xx / w) * freq_u + (yy / h) * freq_v + wx + wy)
        # Soft localized ridge using smooth noise zero-crossings
        v_noise = _make_value_noise(h, w, seed_gh * 2, seed_gw * 2, rng)
        ridge = 1.0 - np.abs(2.0 * np.clip(0.65 * base + 0.35 * v_noise - 0.5 + 0.12 * np.cos(grad * 3.14159), -0.5, 0.5) + 0.0) * 2.0
        ridge = np.clip(ridge, 0.0, 1.0) ** power
        mask = np.clip((_make_value_noise(h, w, 7, 6, rng) - 0.28) * 1.8, 0.0, 1.0)
        return ridge * mask

    vein_dark = ridge_layer(0.9, 0.6, 16, 13, 10.0)
    vein_pale = ridge_layer(-0.7, 0.85, 22, 18, 16.0)

    # Sparse subtle mineral crystal flecks & micro-pits
    fleck_rng = rng.uniform(0.0, 1.0, size=(h, w))
    flecks = np.where(fleck_rng > 0.9955, (fleck_rng - 0.9955) / 0.0045, 0.0).astype(np.float32)
    pits = np.where(fleck_rng < 0.006, (0.006 - fleck_rng) / 0.006, 0.0).astype(np.float32)

    # Smooth edge vignette (radial + box blend)
    nx = (xx / (w - 1) - 0.5) * 2.0
    ny = (yy / (h - 1) - 0.5) * 2.0
    r2 = np.clip((nx * nx * 0.82 + ny * ny * 0.92), 0.0, 1.8)
    edge_box = np.maximum(np.abs(nx), np.abs(ny))
    vignette = 1.0 - 0.32 * np.clip(r2 * 0.55 + (edge_box ** 3) * 0.45, 0.0, 1.0)

    # Base obsidian #0E1015 = (14, 16, 21) modulated subtly
    lum = 0.72 + 0.52 * fbm + fine_grain - 0.24 * vein_dark + 0.28 * vein_pale + 0.34 * flecks - 0.22 * pits
    lum = np.clip(lum * vignette, 0.45, 1.55)

    r = np.clip(14.0 * lum + 3.5 * vein_pale + 15.0 * flecks, 5, 48).astype(np.uint8)
    g = np.clip(16.0 * lum + 4.0 * vein_pale + 16.0 * flecks, 6, 52).astype(np.uint8)
    b = np.clip(21.0 * lum + 5.0 * vein_pale + 19.0 * flecks, 8, 64).astype(np.uint8)
    a = np.full((h, w), 255, dtype=np.uint8)

    rgba = np.stack([r, g, b, a], axis=-1)
    out_path = os.path.join(ASSETS_DIR, "card_obsidian_bg.png")
    Image.fromarray(rgba, mode="RGBA").save(out_path, optimize=True)
    print(f"Generated {out_path} ({w}x{h})")


def _draw_corner_filigree_tl(draw: ImageDraw.ImageDraw, s: float):
    """
    Draw one top-left corner filigree ornament strictly inside [0, 96*s] x [0, 96*s]
    so 9-slice cutting at 96px never clips or stretches any corner scroll.
    """
    # Outer corner bezel highlight & inner miter notch
    # Outer line is centered at 3.5, inner line at 10.5 (both stop/curve at corner)
    d1 = 3.5 * s
    d2 = 10.5 * s

    # Corner outer frame miter/bevel flourish
    outer_corner = _cubic_bezier(
        (d1, 22 * s), (d1, 8 * s), (8 * s, d1), (22 * s, d1), steps=24
    )
    _draw_tapered_curve(draw, outer_corner, 2.5 * s, 3.0 * s, 2.5 * s, alpha=255)

    # Corner jewel / trefoil anchor at (13, 13)
    _draw_diamond(draw, 13.5 * s, 13.5 * s, 5.2 * s, 5.2 * s, angle_rad=0.0, alpha=245)
    _draw_diamond(draw, 13.5 * s, 13.5 * s, 2.2 * s, 2.2 * s, angle_rad=0.0, alpha=110)

    # Inner diagonal arch sweeping from (d2, 48) -> (26, 26) -> (48, d2)
    arch = _cubic_bezier(
        (46.0 * s, d2),
        (30.0 * s, 14.0 * s),
        (14.0 * s, 30.0 * s),
        (d2, 46.0 * s),
        steps=40,
    )
    _draw_tapered_curve(draw, arch, 1.5 * s, 2.3 * s, 1.5 * s, alpha=245)

    # Secondary delicate inner bracket echo
    arch2 = _cubic_bezier(
        (35.0 * s, 14.0 * s),
        (24.0 * s, 19.0 * s),
        (19.0 * s, 24.0 * s),
        (14.0 * s, 35.0 * s),
        steps=32,
    )
    _draw_tapered_curve(draw, arch2, 0.9 * s, 1.4 * s, 0.9 * s, alpha=205)

    # Diagonal corner fleur-de-lis finial pointing gently inward (kept <= (34, 34))
    _draw_teardrop(draw, (34.0 * s, 34.0 * s), (20.5 * s, 20.5 * s), 3.4 * s, alpha=240)
    _draw_teardrop(draw, (28.0 * s, 19.0 * s), (18.5 * s, 15.5 * s), 2.1 * s, alpha=215)
    _draw_teardrop(draw, (19.0 * s, 28.0 * s), (15.5 * s, 18.5 * s), 2.1 * s, alpha=215)

    def draw_arm_scrolls(swap_xy: bool):
        def P(x, y):
            return (y * s, x * s) if swap_xy else (x * s, y * s)

        # Continuous inner rail segment inside the 96x96 corner connecting seamlessly at x=96
        draw.line([P(46.0, 10.5), P(96.0, 10.5)], fill=235, width=max(1, int(round(1.5 * s))))

        # Primary S-scroll along the edge (x: 22 -> 58, y: 10..27)
        s1 = _cubic_bezier(P(22, 11.5), P(32, 26.0), P(46, 23.0), P(55, 11.5), steps=36)
        _draw_tapered_curve(draw, s1, 1.6 * s, 2.5 * s, 1.3 * s, alpha=250)

        # Curl inward from the S-scroll
        c1 = _cubic_bezier(P(30, 21.0), P(39, 31.0), P(50, 27.5), P(45, 18.0), steps=28)
        _draw_tapered_curve(draw, c1, 1.5 * s, 1.9 * s, 0.9 * s, alpha=235)
        draw.ellipse([P(44.2, 17.2)[0] - 1.6 * s, P(44.2, 17.2)[1] - 1.6 * s,
                      P(44.2, 17.2)[0] + 1.6 * s, P(44.2, 17.2)[1] + 1.6 * s], fill=240)

        # Secondary outer tendril (x: 51 -> 81, y: 10..21)
        s2 = _cubic_bezier(P(51, 12.5), P(60, 23.5), P(71, 20.5), P(79, 11.5), steps=32)
        _draw_tapered_curve(draw, s2, 1.4 * s, 2.0 * s, 1.1 * s, alpha=240)

        # Small volute inside s2
        c2 = _cubic_bezier(P(60, 18.5), P(66, 25.0), P(73, 22.0), P(69, 15.5), steps=24)
        _draw_tapered_curve(draw, c2, 1.2 * s, 1.4 * s, 0.8 * s, alpha=220)

        # Tapered lance / finial tip ending cleanly before x = 93 (stays inside 96x96!)
        s3 = _cubic_bezier(P(76, 11.8), P(82, 15.5), P(87, 12.0), P(92.0, 10.6), steps=24)
        _draw_tapered_curve(draw, s3, 1.2 * s, 1.5 * s, 0.5 * s, alpha=230)

        # Delicate leaf buds along the scroll crest
        _draw_teardrop(draw, P(40, 12.5), P(29, 17.5), 2.2 * s, alpha=230)
        _draw_teardrop(draw, P(66, 12.2), P(57, 16.2), 1.8 * s, alpha=220)
        _draw_diamond(draw, *P(55.0, 11.5), 2.5 * s, 2.5 * s, angle_rad=0.0, alpha=245)
        _draw_diamond(draw, *P(79.0, 11.2), 2.0 * s, 2.0 * s, angle_rad=0.0, alpha=235)

    draw_arm_scrolls(False)  # Top-left horizontal arm
    draw_arm_scrolls(True)   # Top-left vertical arm


def generate_filigree_frame():
    """512x640 transparent frame in pure white (#FFFFFF + alpha) with 96x96 9-slice corners."""
    w, h = 512, 640
    W, H = w * SS, h * SS
    mask = Image.new("L", (W, H), 0)
    draw = ImageDraw.Draw(mask)

    # Straight outer & inner borders across full width/height, leaving corner 96x96 clean for corner art
    c_px = 96 * SS
    d1 = 3.5 * SS
    d2 = 10.5 * SS
    w1 = int(round(2.5 * SS))
    w2 = int(round(1.5 * SS))

    # Top & bottom straight rails
    draw.line([(20 * SS, d1), (W - 20 * SS, d1)], fill=255, width=w1)
    draw.line([(20 * SS, H - d1), (W - 20 * SS, H - d1)], fill=255, width=w1)
    draw.line([(c_px - 8 * SS, d2), (W - c_px + 8 * SS, d2)], fill=235, width=w2)
    draw.line([(c_px - 8 * SS, H - d2), (W - c_px + 8 * SS, H - d2)], fill=235, width=w2)

    # Left & right straight rails
    draw.line([(d1, 20 * SS), (d1, H - 20 * SS)], fill=255, width=w1)
    draw.line([(W - d1, 20 * SS), (W - d1, H - 20 * SS)], fill=255, width=w1)
    draw.line([(d2, c_px - 8 * SS), (d2, H - c_px + 8 * SS)], fill=235, width=w2)
    draw.line([(W - d2, c_px - 8 * SS), (W - d2, H - c_px + 8 * SS)], fill=235, width=w2)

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
    """Shared double concentric runic ring + cardinal marks + glyphs for weapon/armor sigils."""
    r_outer = 172.0 * s
    r_mid = 144.0 * s
    r_band = 158.0 * s
    r_inner = 104.0 * s

    # Outer & middle concentric rings
    draw.ellipse([cx - r_outer, cy - r_outer, cx + r_outer, cy + r_outer], outline=245, width=max(1, int(round(2.2 * s))))
    draw.ellipse([cx - r_mid, cy - r_mid, cx + r_mid, cy + r_mid], outline=230, width=max(1, int(round(1.9 * s))))
    draw.ellipse([cx - r_inner, cy - r_inner, cx + r_inner, cy + r_inner], outline=135, width=max(1, int(round(1.2 * s))))

    # Subtle outer tick halo at 24 intervals
    for i in range(24):
        ang = i * (2.0 * math.pi / 24.0)
        ca, sa = math.cos(ang), math.sin(ang)
        is_cardinal = (i % 6 == 0)
        r_a = r_outer + (1.5 * s if is_cardinal else 1.0 * s)
        r_b = r_outer + (10.5 * s if is_cardinal else 5.0 * s)
        draw.line(
            [(cx + ca * r_a, cy + sa * r_a), (cx + ca * r_b, cy + sa * r_b)],
            fill=235 if is_cardinal else 155,
            width=max(1, int(round((2.0 if is_cardinal else 1.1) * s))),
        )
        if is_cardinal:
            _draw_diamond(
                draw,
                cx + ca * r_band,
                cy + sa * r_band,
                4.0 * s,
                5.5 * s,
                angle_rad=ang + math.pi * 0.5,
                alpha=240,
            )

    # 12 delicate geometric runic glyphs placed inside the ring band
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
        # Local tangent & radial basis so glyphs orient radially around the circle
        tx, ty = -sa, ca
        rx, ry = ca, sa
        scale_g = 9.0 * s
        pat = rune_patterns[glyph_idx % len(rune_patterns)]
        glyph_idx += 1
        lw = max(1, int(round(1.6 * s)))
        for k in range(len(pat) - 1):
            u0, v0 = pat[k]
            u1, v1 = pat[k + 1]
            # Avoid connecting disjoint strokes for H-like glyph
            if abs(u0 - u1) > 0.7 and abs(v0 - v1) > 1.0:
                continue
            p0 = (gx + tx * u0 * scale_g + rx * v0 * scale_g, gy + ty * u0 * scale_g + ry * v0 * scale_g)
            p1 = (gx + tx * u1 * scale_g + rx * v1 * scale_g, gy + ty * u1 * scale_g + ry * v1 * scale_g)
            draw.line([p0, p1], fill=220, width=lw)


def generate_sigil_weapon():
    """384x384 pure white + alpha double runic circle with inscribed arcane geometric star."""
    size = 384
    S = size * SS
    cx = cy = S * 0.5
    mask = Image.new("L", (S, S), 0)
    draw = ImageDraw.Draw(mask)
    s = float(SS)

    _draw_runic_ring_base(draw, cx, cy, s)

    r_star = 143.0 * s
    r_inner = 48.0 * s
    lw_main = max(1, int(round(2.1 * s)))
    lw_fine = max(1, int(round(1.2 * s)))

    # Inscribed hexagram (two overlapping equilateral triangles)
    for rot_deg in (-90.0, 90.0):
        pts = []
        for k in range(3):
            a = math.radians(rot_deg + k * 120.0)
            pts.append((cx + math.cos(a) * r_star, cy + math.sin(a) * r_star))
        draw.polygon(pts, outline=235, width=lw_main)

    # Inscribed inner regular hexagon + radial arcane spokes
    r_hex = r_star / math.sqrt(3.0)
    hex_pts = []
    for k in range(6):
        a = math.radians(-60.0 + k * 60.0)
        hex_pts.append((cx + math.cos(a) * r_hex, cy + math.sin(a) * r_hex))
    draw.polygon(hex_pts, outline=165, width=lw_fine)

    for k in range(6):
        a = math.radians(-90.0 + k * 60.0)
        ca, sa = math.cos(a), math.sin(a)
        draw.line(
            [(cx + ca * r_inner, cy + sa * r_inner), (cx + ca * r_star, cy + sa * r_star)],
            fill=150,
            width=lw_fine,
        )
        # Small star-tip diamond node
        _draw_diamond(draw, cx + ca * (r_star - 10 * s), cy + sa * (r_star - 10 * s), 3.2 * s, 3.2 * s, alpha=215)

    # Central arcane core ring & diamond
    draw.ellipse([cx - r_inner, cy - r_inner, cx + r_inner, cy + r_inner], outline=170, width=lw_fine)
    draw.ellipse([cx - 22 * s, cy - 22 * s, cx + 22 * s, cy + 22 * s], outline=190, width=lw_fine)
    _draw_diamond(draw, cx, cy, 10.0 * s, 10.0 * s, alpha=200)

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
    top_y = -92.0 * k
    sh_x = 84.0 * k
    sh_y = -68.0 * k
    bot_y = 104.0 * k

    # Top curved crest (left shoulder -> center peak -> right shoulder)
    top_l = _cubic_bezier(
        (cx - sh_x, cy + sh_y),
        (cx - 46 * k, cy + top_y + 10 * k),
        (cx - 18 * k, cy + top_y - 2 * k),
        (cx, cy + top_y - 8 * k),
        steps=18,
    )
    top_r = _cubic_bezier(
        (cx, cy + top_y - 8 * k),
        (cx + 18 * k, cy + top_y - 2 * k),
        (cx + 46 * k, cy + top_y + 10 * k),
        (cx + sh_x, cy + sh_y),
        steps=18,
    )
    side_r = _cubic_bezier(
        (cx + sh_x, cy + sh_y),
        (cx + 84 * k, cy + 6 * k),
        (cx + 54 * k, cy + 66 * k),
        (cx, cy + bot_y),
        steps=28,
    )
    side_l = _cubic_bezier(
        (cx, cy + bot_y),
        (cx - 54 * k, cy + 66 * k),
        (cx - 84 * k, cy + 6 * k),
        (cx - sh_x, cy + sh_y),
        steps=28,
    )
    return top_l + top_r[1:] + side_r[1:] + side_l[1:]


def generate_sigil_armor():
    """384x384 pure white + alpha double runic circle with inscribed heraldic shield crest."""
    size = 384
    S = size * SS
    cx = cy = S * 0.5
    mask = Image.new("L", (S, S), 0)
    draw = ImageDraw.Draw(mask)
    s = float(SS)

    _draw_runic_ring_base(draw, cx, cy, s)

    lw_main = max(1, int(round(2.2 * s)))
    lw_fine = max(1, int(round(1.3 * s)))

    # Outer & inner heraldic shield silhouette
    outer_shield = _shield_contour(cx, cy, s, inset=0.0)
    inner_shield = _shield_contour(cx, cy, s, inset=0.11)
    draw.polygon(outer_shield, outline=240, width=lw_main)
    draw.polygon(inner_shield, outline=190, width=lw_fine)

    # Internal heraldic cross / quartering lines & chevron
    draw.line([(cx, cy - 88 * s), (cx, cy + 92 * s)], fill=165, width=lw_fine)
    draw.line([(cx - 72 * s, cy - 16 * s), (cx + 72 * s, cy - 16 * s)], fill=165, width=lw_fine)

    # Upper chevron & lower V-chevron inside shield
    draw.line([(cx - 64 * s, cy - 36 * s), (cx, cy - 68 * s), (cx + 64 * s, cy - 36 * s)], fill=185, width=lw_fine)
    draw.line([(cx - 56 * s, cy + 16 * s), (cx, cy + 58 * s), (cx + 56 * s, cy + 16 * s)], fill=185, width=lw_fine)

    # Central boss / diamond emblem at shield heart
    draw.ellipse([cx - 24 * s, cy - 40 * s, cx + 24 * s, cy + 8 * s], outline=210, width=lw_fine)
    _draw_diamond(draw, cx, cy - 16 * s, 13.0 * s, 17.0 * s, alpha=215)
    _draw_diamond(draw, cx, cy - 16 * s, 5.5 * s, 7.5 * s, alpha=95)

    # Flanking geometric wing accents connecting shield shoulders to middle runic ring
    for sign in (-1.0, 1.0):
        draw.line([(cx + sign * 84 * s, cy - 46 * s), (cx + sign * 126 * s, cy - 58 * s)], fill=165, width=lw_fine)
        draw.line([(cx + sign * 84 * s, cy - 16 * s), (cx + sign * 136 * s, cy - 16 * s)], fill=175, width=lw_fine)
        draw.line([(cx + sign * 76 * s, cy + 16 * s), (cx + sign * 124 * s, cy + 32 * s)], fill=165, width=lw_fine)
        _draw_diamond(draw, cx + sign * 112 * s, cy - 16 * s, 4.0 * s, 4.0 * s, alpha=210)

    alpha_1x = mask.resize((size, size), resample=Image.Resampling.LANCZOS)
    a_arr = np.asarray(alpha_1x, dtype=np.uint8)
    white = np.full((size, size), 255, dtype=np.uint8)
    rgba = np.stack([white, white, white, a_arr], axis=-1)

    out_path = os.path.join(ASSETS_DIR, "sigil_armor.png")
    Image.fromarray(rgba, mode="RGBA").save(out_path, optimize=True)
    print(f"Generated {out_path} ({size}x{size})")


def main():
    os.makedirs(ASSETS_DIR, exist_ok=True)
    generate_obsidian_bg()
    generate_filigree_frame()
    generate_sigil_weapon()
    generate_sigil_armor()


if __name__ == "__main__":
    main()

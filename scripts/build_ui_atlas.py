"""Deterministic Dark Fantasy UI sprite & packed atlas builder for CrimsonQoL Phase 1.

Reads docs/design/sprite_manifest.json, renders 4x-supersampled monochrome tintable
RGBA sprites with clean anti-aliased Lanczos downsampling, packs them into a single
512x512 power-of-2 atlas (mod/data/ui_atlas.png), and emits:
  - docs/design/sprites/<id>.png
  - mod/src/gui/ui_atlas_uv.h
  - docs/design/atlas_preview.png
"""
from __future__ import annotations

import json
import math
import os
from pathlib import Path
from typing import Callable, Tuple

from PIL import Image, ImageDraw, ImageFont

REPO_ROOT = Path(__file__).resolve().parent.parent
MANIFEST_PATH = REPO_ROOT / "docs" / "design" / "sprite_manifest.json"
SS = 4  # 4x supersampling for crisp anti-aliased vector edges
WHT = (255, 255, 255, 255)
WHT_DIM = (255, 255, 255, 160)
WHT_SOFT = (255, 255, 255, 96)
CLR = (0, 0, 0, 0)


def _new_canvas(w: int, h: int) -> Tuple[Image.Image, ImageDraw.ImageDraw]:
    im = Image.new("RGBA", (w * SS, h * SS), CLR)
    return im, ImageDraw.Draw(im)


def _finish(im: Image.Image, w: int, h: int) -> Image.Image:
    return im.resize((w, h), Image.Resampling.LANCZOS)


def _diamond_pts(cx: float, cy: float, rx: float, ry: float | None = None):
    if ry is None:
        ry = rx
    return [(cx, cy - ry), (cx + rx, cy), (cx, cy + ry), (cx - rx, cy)]


# --- Monochrome tintable UI Icons (32x32 target, drawn at 128x128) ---

def draw_icon_search(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.ellipse([6*s, 6*s, 21*s, 21*s], outline=WHT, width=int(2.6*s))
    d.line([18.5*s, 18.5*s, 26*s, 26*s], fill=WHT, width=int(3.0*s))
    d.ellipse([24.5*s, 24.5*s, 27.5*s, 27.5*s], fill=WHT)
    return _finish(im, w, h)


def draw_icon_clear(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.ellipse([5*s, 5*s, 27*s, 27*s], outline=WHT_DIM, width=int(2.0*s))
    d.line([11.5*s, 11.5*s, 20.5*s, 20.5*s], fill=WHT, width=int(2.6*s))
    d.line([20.5*s, 11.5*s, 11.5*s, 20.5*s], fill=WHT, width=int(2.6*s))
    return _finish(im, w, h)


def draw_icon_filter(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    pts = [(5*s, 7*s), (27*s, 7*s), (19*s, 16.5*s), (19*s, 25*s), (13*s, 27*s), (13*s, 16.5*s)]
    d.polygon(pts, fill=WHT_SOFT, outline=WHT, width=int(2.0*s))
    return _finish(im, w, h)


def draw_icon_lock(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.arc([9.5*s, 5*s, 22.5*s, 18*s], start=180, end=360, fill=WHT, width=int(2.6*s))
    d.line([9.5*s, 11.5*s, 9.5*s, 14*s], fill=WHT, width=int(2.6*s))
    d.line([22.5*s, 11.5*s, 22.5*s, 14*s], fill=WHT, width=int(2.6*s))
    d.rounded_rectangle([7*s, 13.5*s, 25*s, 27*s], radius=int(3*s), fill=WHT)
    d.ellipse([13.5*s, 17.5*s, 18.5*s, 22.5*s], fill=CLR)
    d.rectangle([15*s, 20.5*s, 17*s, 24.5*s], fill=CLR)
    return _finish(im, w, h)


def draw_icon_eye(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.polygon([(4*s, 16*s), (10*s, 10*s), (16*s, 8.5*s), (22*s, 10*s), (28*s, 16*s),
               (22*s, 22*s), (16*s, 23.5*s), (10*s, 22*s)], fill=WHT_SOFT, outline=WHT, width=int(2.2*s))
    d.ellipse([12*s, 12*s, 20*s, 20*s], fill=WHT)
    d.ellipse([14.2*s, 14.2*s, 17.8*s, 17.8*s], fill=CLR)
    return _finish(im, w, h)


def draw_icon_eye_off(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.polygon([(4*s, 16*s), (10*s, 10*s), (16*s, 8.5*s), (22*s, 10*s), (28*s, 16*s),
               (22*s, 22*s), (16*s, 23.5*s), (10*s, 22*s)], outline=WHT_DIM, width=int(2.0*s))
    d.ellipse([12.5*s, 12.5*s, 19.5*s, 19.5*s], outline=WHT_DIM, width=int(2.0*s))
    d.line([6*s, 26*s, 26*s, 6*s], fill=WHT, width=int(2.8*s))
    return _finish(im, w, h)


def draw_icon_heart(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    pts = []
    for i in range(96):
        t = (i / 96.0) * math.tau
        x = 16.0 * (math.sin(t) ** 3)
        y = -(13.0 * math.cos(t) - 5.0 * math.cos(2 * t) - 2.0 * math.cos(3 * t) - math.cos(4 * t))
        pts.append(((16.0 + x * 0.68) * s, (16.5 + y * 0.68) * s))
    d.polygon(pts, fill=WHT)
    return _finish(im, w, h)


def draw_icon_trust_dot(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.ellipse([7*s, 7*s, 25*s, 25*s], outline=WHT_DIM, width=int(2.0*s))
    d.ellipse([10.5*s, 10.5*s, 21.5*s, 21.5*s], fill=WHT)
    return _finish(im, w, h)


def draw_icon_shop(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.polygon([(5*s, 12*s), (8*s, 6*s), (24*s, 6*s), (27*s, 12*s)], fill=WHT)
    d.rectangle([7*s, 13.5*s, 25*s, 26*s], outline=WHT, width=int(2.2*s))
    d.rectangle([13*s, 19*s, 19*s, 26*s], fill=WHT)
    return _finish(im, w, h)


def draw_icon_trade(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    # Top arrow right
    d.line([6*s, 11.5*s, 22*s, 11.5*s], fill=WHT, width=int(2.6*s))
    d.polygon([(27*s, 11.5*s), (20*s, 6.5*s), (20*s, 16.5*s)], fill=WHT)
    # Bottom arrow left
    d.line([10*s, 20.5*s, 26*s, 20.5*s], fill=WHT, width=int(2.6*s))
    d.polygon([(5*s, 20.5*s), (12*s, 15.5*s), (12*s, 25.5*s)], fill=WHT)
    return _finish(im, w, h)


def draw_icon_pin(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.ellipse([8.5*s, 5*s, 23.5*s, 20*s], fill=WHT)
    d.polygon([(9.6*s, 15.5*s), (22.4*s, 15.5*s), (16*s, 27.5*s)], fill=WHT)
    d.ellipse([12.8*s, 9.2*s, 19.2*s, 15.6*s], fill=CLR)
    return _finish(im, w, h)


def draw_icon_collapse(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.rounded_rectangle([7*s, 14*s, 25*s, 18*s], radius=int(1.5*s), fill=WHT)
    return _finish(im, w, h)


def draw_icon_expand(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.rounded_rectangle([7*s, 14*s, 25*s, 18*s], radius=int(1.5*s), fill=WHT)
    d.rounded_rectangle([14*s, 7*s, 18*s, 25*s], radius=int(1.5*s), fill=WHT)
    return _finish(im, w, h)


def draw_icon_close(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.line([8*s, 8*s, 24*s, 24*s], fill=WHT, width=int(3.0*s))
    d.line([24*s, 8*s, 8*s, 24*s], fill=WHT, width=int(3.0*s))
    return _finish(im, w, h)


def draw_icon_reset(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.arc([6*s, 6*s, 26*s, 26*s], start=40, end=315, fill=WHT, width=int(2.6*s))
    d.polygon([(27*s, 11.5*s), (19.5*s, 12.5*s), (24*s, 4.5*s)], fill=WHT)
    return _finish(im, w, h)


def draw_icon_warning(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.polygon([(16*s, 4.5*s), (28*s, 26.5*s), (4*s, 26.5*s)], fill=WHT)
    d.rounded_rectangle([14.4*s, 11*s, 17.6*s, 20*s], radius=int(1.4*s), fill=CLR)
    d.ellipse([14.2*s, 21.5*s, 17.8*s, 25.1*s], fill=CLR)
    return _finish(im, w, h)


def draw_icon_loot(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.rounded_rectangle([5*s, 8*s, 27*s, 25*s], radius=int(2.5*s), outline=WHT, width=int(2.2*s))
    d.line([5*s, 15*s, 27*s, 15*s], fill=WHT, width=int(2.2*s))
    d.rectangle([13.5*s, 12.5*s, 18.5*s, 18*s], fill=WHT)
    return _finish(im, w, h)


def draw_icon_bonds(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.ellipse([9.5*s, 6*s, 22.5*s, 19*s], outline=WHT, width=int(2.3*s))
    d.ellipse([12.5*s, 11*s, 19.5*s, 18*s], fill=WHT_SOFT)
    d.polygon([(16*s, 19*s), (26*s, 26*s), (6*s, 26*s)], fill=WHT)
    return _finish(im, w, h)


def draw_icon_settings(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    cx, cy = 16*s, 16*s
    for i in range(8):
        ang = i * (math.tau / 8.0)
        x0 = cx + math.cos(ang) * 7.5 * s
        y0 = cy + math.sin(ang) * 7.5 * s
        x1 = cx + math.cos(ang) * 11.8 * s
        y1 = cy + math.sin(ang) * 11.8 * s
        d.line([x0, y0, x1, y1], fill=WHT, width=int(4.2*s))
    d.ellipse([8*s, 8*s, 24*s, 24*s], fill=WHT)
    d.ellipse([12*s, 12*s, 20*s, 20*s], fill=CLR)
    return _finish(im, w, h)


def draw_icon_overview(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.polygon(_diamond_pts(16*s, 16*s, 11*s, 11*s), outline=WHT, width=int(2.2*s))
    d.polygon(_diamond_pts(16*s, 16*s, 5.5*s, 5.5*s), fill=WHT)
    return _finish(im, w, h)


def draw_icon_drag_grip(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    for y in (9, 16, 23):
        for x in (11, 21):
            d.ellipse([(x - 2.1)*s, (y - 2.1)*s, (x + 2.1)*s, (y + 2.1)*s], fill=WHT)
    return _finish(im, w, h)


def draw_icon_check(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.line([(6.5*s, 16.5*s), (13*s, 23*s), (25.5*s, 9.5*s)], fill=WHT, width=int(3.2*s), joint="curve")
    return _finish(im, w, h)


def draw_icon_live_pulse(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.ellipse([4.5*s, 4.5*s, 27.5*s, 27.5*s], outline=WHT_SOFT, width=int(1.8*s))
    d.ellipse([8.5*s, 8.5*s, 23.5*s, 23.5*s], outline=WHT_DIM, width=int(2.0*s))
    d.ellipse([11.8*s, 11.8*s, 20.2*s, 20.2*s], fill=WHT)
    return _finish(im, w, h)


def draw_icon_map(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.polygon([(5*s, 9*s), (12.5*s, 6*s), (19.5*s, 9*s), (27*s, 6*s),
               (27*s, 23*s), (19.5*s, 26*s), (12.5*s, 23*s), (5*s, 26*s)],
              fill=WHT_SOFT, outline=WHT, width=int(2.0*s))
    d.line([12.5*s, 6*s, 12.5*s, 23*s], fill=WHT, width=int(1.6*s))
    d.line([19.5*s, 9*s, 19.5*s, 26*s], fill=WHT, width=int(1.6*s))
    return _finish(im, w, h)


# --- 9-Slice Frames & Ornaments (tintable monochrome white/silver) ---

def draw_frame_card_9s(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.rounded_rectangle([1*s, 1*s, (w - 1)*s, (h - 1)*s], radius=int(5*s), outline=WHT, width=int(1.5*s))
    d.rounded_rectangle([4*s, 4*s, (w - 4)*s, (h - 4)*s], radius=int(3*s), outline=WHT_SOFT, width=int(1.0*s))
    # Corner diamond studs
    for cx, cy in [(6, 6), (w - 6, 6), (6, h - 6), (w - 6, h - 6)]:
        d.polygon(_diamond_pts(cx*s, cy*s, 3.0*s), fill=WHT)
    return _finish(im, w, h)


def draw_frame_thumb_9s(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.rectangle([1*s, 1*s, (w - 1)*s, (h - 1)*s], outline=WHT, width=int(2.0*s))
    d.rectangle([4*s, 4*s, (w - 4)*s, (h - 4)*s], outline=WHT_DIM, width=int(1.0*s))
    # Tiny chamfer ticks on corners
    for cx, cy in [(3, 3), (w - 3, 3), (3, h - 3), (w - 3, h - 3)]:
        d.polygon(_diamond_pts(cx*s, cy*s, 2.4*s), fill=WHT)
    return _finish(im, w, h)


def draw_frame_badge_9s(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    d.rounded_rectangle([1*s, 1*s, (w - 1)*s, (h - 1)*s], radius=int(4*s), fill=(255, 255, 255, 42), outline=WHT, width=int(1.4*s))
    d.rounded_rectangle([3.2*s, 3.2*s, (w - 3.2)*s, (h - 3.2)*s], radius=int(2.5*s), outline=WHT_SOFT, width=int(0.8*s))
    return _finish(im, w, h)


def draw_frame_chip_pill_9s(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    r = int((h / 2 - 1) * s)
    d.rounded_rectangle([1*s, 1*s, (w - 1)*s, (h - 1)*s], radius=r, fill=(255, 255, 255, 36), outline=WHT, width=int(1.4*s))
    return _finish(im, w, h)


def draw_frame_medallion_ring(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    cx, cy = w * s / 2.0, h * s / 2.0
    d.ellipse([3*s, 3*s, (w - 3)*s, (h - 3)*s], outline=WHT, width=int(3.0*s))
    d.ellipse([7.5*s, 7.5*s, (w - 7.5)*s, (h - 7.5)*s], outline=WHT_DIM, width=int(1.5*s))
    for i in range(4):
        ang = i * (math.tau / 4.0)
        dx = cx + math.cos(ang) * (w / 2 - 4.2) * s
        dy = cy + math.sin(ang) * (h / 2 - 4.2) * s
        d.polygon(_diamond_pts(dx, dy, 4.2*s), fill=WHT)
    return _finish(im, w, h)


def draw_banner_filigree_9s(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    # Double ornate horizontal rails
    d.line([6*s, 6*s, (w - 6)*s, 6*s], fill=WHT, width=int(1.8*s))
    d.line([10*s, 10*s, (w - 10)*s, 10*s], fill=WHT_SOFT, width=int(1.0*s))
    d.line([6*s, (h - 6)*s, (w - 6)*s, (h - 6)*s], fill=WHT, width=int(1.8*s))
    d.line([10*s, (h - 10)*s, (w - 10)*s, (h - 10)*s], fill=WHT_SOFT, width=int(1.0*s))
    # Subtle interior fill for 9-slice banner background
    d.rectangle([10*s, 10*s, (w - 10)*s, (h - 10)*s], fill=(255, 255, 255, 24))
    # Side diamond finials
    for cx in (14, w - 14):
        d.polygon(_diamond_pts(cx*s, (h/2)*s, 6*s, 10*s), outline=WHT, width=int(1.6*s))
        d.polygon(_diamond_pts(cx*s, (h/2)*s, 2.5*s, 4.5*s), fill=WHT)
    return _finish(im, w, h)


def draw_divider_ornate(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    cy = (h / 2.0) * s
    # Tapered line fades horizontally from center
    for x in range(w * s):
        t = abs((x / (w * s)) - 0.5) * 2.0  # 0 center -> 1 edge
        a = int(max(0.0, min(1.0, (1.0 - t) ** 0.75)) * 255)
        d.line([x, cy - 0.8*s, x, cy + 0.8*s], fill=(255, 255, 255, a))
    # Center diamond + two side studs
    cx = (w / 2.0) * s
    d.polygon(_diamond_pts(cx, cy, 6.0*s, 5.2*s), fill=WHT)
    d.polygon(_diamond_pts(cx - 14*s, cy, 2.6*s, 2.6*s), fill=WHT_DIM)
    d.polygon(_diamond_pts(cx + 14*s, cy, 2.6*s, 2.6*s), fill=WHT_DIM)
    return _finish(im, w, h)


def draw_corner_ornament_sm(w: int, h: int) -> Image.Image:
    im, d = _new_canvas(w, h)
    s = SS
    # Top-left L-bracket + inner curve + diamond finial
    d.line([2*s, 2*s, (w - 4)*s, 2*s], fill=WHT, width=int(2.2*s))
    d.line([2*s, 2*s, 2*s, (h - 4)*s], fill=WHT, width=int(2.2*s))
    d.line([6*s, 6*s, (w - 14)*s, 6*s], fill=WHT_DIM, width=int(1.2*s))
    d.line([6*s, 6*s, 6*s, (h - 14)*s], fill=WHT_DIM, width=int(1.2*s))
    d.arc([6*s, 6*s, 28*s, 28*s], start=180, end=270, fill=WHT, width=int(1.8*s))
    d.polygon(_diamond_pts(6*s, 6*s, 3.6*s), fill=WHT)
    d.polygon(_diamond_pts((w - 6)*s, 3.5*s, 2.6*s), fill=WHT_DIM)
    d.polygon(_diamond_pts(3.5*s, (h - 6)*s, 2.6*s), fill=WHT_DIM)
    return _finish(im, w, h)


GENERATORS: dict[str, Callable[[int, int], Image.Image]] = {
    "icon_search": draw_icon_search,
    "icon_clear": draw_icon_clear,
    "icon_filter": draw_icon_filter,
    "icon_lock": draw_icon_lock,
    "icon_eye": draw_icon_eye,
    "icon_eye_off": draw_icon_eye_off,
    "icon_heart": draw_icon_heart,
    "icon_trust_dot": draw_icon_trust_dot,
    "icon_shop": draw_icon_shop,
    "icon_trade": draw_icon_trade,
    "icon_pin": draw_icon_pin,
    "icon_collapse": draw_icon_collapse,
    "icon_expand": draw_icon_expand,
    "icon_close": draw_icon_close,
    "icon_reset": draw_icon_reset,
    "icon_warning": draw_icon_warning,
    "icon_loot": draw_icon_loot,
    "icon_bonds": draw_icon_bonds,
    "icon_settings": draw_icon_settings,
    "icon_overview": draw_icon_overview,
    "icon_drag_grip": draw_icon_drag_grip,
    "icon_check": draw_icon_check,
    "icon_live_pulse": draw_icon_live_pulse,
    "icon_map": draw_icon_map,
    "frame_card_9s": draw_frame_card_9s,
    "frame_thumb_9s": draw_frame_thumb_9s,
    "frame_badge_9s": draw_frame_badge_9s,
    "frame_chip_pill_9s": draw_frame_chip_pill_9s,
    "frame_medallion_ring": draw_frame_medallion_ring,
    "banner_filigree_9s": draw_banner_filigree_9s,
    "divider_ornate": draw_divider_ornate,
    "corner_ornament_sm": draw_corner_ornament_sm,
}


def _to_pascal(name: str) -> str:
    return "".join(part.capitalize() for part in name.split("_"))


def _make_checkerboard(w: int, h: int, cell: int = 16) -> Image.Image:
    im = Image.new("RGBA", (w, h), (34, 36, 42, 255))
    d = ImageDraw.Draw(im)
    for y in range(0, h, cell):
        for x in range(0, w, cell):
            if ((x // cell) + (y // cell)) % 2 == 1:
                d.rectangle([x, y, x + cell - 1, y + cell - 1], fill=(52, 55, 64, 255))
    return im


def main() -> None:
    manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    atlas_cfg = manifest["atlas"]
    aw, ah = atlas_cfg["size"]
    pad = int(atlas_cfg["padding_px"])

    sprites_dir = REPO_ROOT / atlas_cfg["sprites_dir"]
    sprites_dir.mkdir(parents=True, exist_ok=True)
    out_png = REPO_ROOT / atlas_cfg["output_png"]
    out_png.parent.mkdir(parents=True, exist_ok=True)
    out_hdr = REPO_ROOT / atlas_cfg["output_header"]
    out_hdr.parent.mkdir(parents=True, exist_ok=True)
    preview_png = REPO_ROOT / atlas_cfg["preview_png"]
    preview_png.parent.mkdir(parents=True, exist_ok=True)

    # Render individual PNGs
    rendered = []
    for entry in manifest["packed_sprites"]:
        sid = entry["id"]
        sw, sh = entry["size"]
        img = GENERATORS[sid](sw, sh)
        img.save(sprites_dir / f"{sid}.png", optimize=True)
        rendered.append((entry, img))

    # Shelf-pack sorted tallest-first
    rendered.sort(key=lambda pair: (-pair[0]["size"][1], -pair[0]["size"][0], pair[0]["id"]))
    atlas = Image.new("RGBA", (aw, ah), CLR)
    cur_x, cur_y, shelf_h = pad, pad, 0
    placements = []

    for entry, img in rendered:
        sw, sh = entry["size"]
        if cur_x + sw + pad > aw:
            cur_x = pad
            cur_y += shelf_h + pad
            shelf_h = 0
        if cur_y + sh + pad > ah:
            raise RuntimeError(f"Atlas {aw}x{ah} overflowed placing {entry['id']} ({sw}x{sh})")
        atlas.paste(img, (cur_x, cur_y), img)
        placements.append((entry, cur_x, cur_y, sw, sh))
        cur_x += sw + pad
        shelf_h = max(shelf_h, sh)

    atlas.save(out_png, optimize=True)

    # Emit C++ header mod/src/gui/ui_atlas_uv.h (sorted by manifest order for stability)
    order = {e["id"]: i for i, e in enumerate(manifest["packed_sprites"])}
    placements.sort(key=lambda p: order[p[0]["id"]])

    lines = [
        "#pragma once",
        "// Auto-generated by scripts/build_ui_atlas.py — do NOT edit by hand.",
        f"// Source atlas: {atlas_cfg['output_png']} ({aw}x{ah} RGBA, padding={pad}px)",
        "",
        "#include <cstdint>",
        "",
        "namespace ml::ui::atlas",
        "{",
        f"    inline constexpr int kAtlasWidth  = {aw};",
        f"    inline constexpr int kAtlasHeight = {ah};",
        f"    inline constexpr int kAtlasPadding = {pad};",
        f"    inline constexpr int kRcIdCandidate = {atlas_cfg['rc_id_candidate']};",
        "",
        "    enum class UiSpriteId : uint16_t",
        "    {",
    ]
    for idx, (entry, *_) in enumerate(placements):
        lines.append(f"        {_to_pascal(entry['id'])} = {idx},")
    lines += [
        f"        Count = {len(placements)}",
        "    };",
        "",
        "    struct UiSpriteRect",
        "    {",
        "        const char* id;",
        "        int x, y, w, h;",
        "        float u0, v0, u1, v1;",
        "        int sliceL, sliceT, sliceR, sliceB;",
        "        bool tintable;",
        "    };",
        "",
        "    inline constexpr UiSpriteRect kUiSprites[static_cast<int>(UiSpriteId::Count)] = {",
    ]
    for entry, x, y, sw, sh in placements:
        u0 = x / aw
        v0 = y / ah
        u1 = (x + sw) / aw
        v1 = (y + sh) / ah
        ns = entry["nine_slice"] or [0, 0, 0, 0]
        tint = "true" if entry["tintable"] else "false"
        lines.append(
            f'        {{ "{entry["id"]}", {x}, {y}, {sw}, {sh}, '
            f"{u0:.6f}f, {v0:.6f}f, {u1:.6f}f, {v1:.6f}f, "
            f"{ns[0]}, {ns[1]}, {ns[2]}, {ns[3]}, {tint} }},"
        )
    lines += [
        "    };",
        "",
        "    inline constexpr const UiSpriteRect& GetSprite(UiSpriteId id)",
        "    {",
        "        return kUiSprites[static_cast<int>(id)];",
        "    }",
        "}",
        "",
    ]
    out_hdr.write_text("\n".join(lines), encoding="utf-8")

    # Save checkerboard preview (scaled 2x so labels are legible)
    scale = 2
    pw, ph = aw * scale, ah * scale
    prev = _make_checkerboard(pw, ph, cell=16)
    prev.alpha_composite(atlas.resize((pw, ph), Image.Resampling.NEAREST))
    pd = ImageDraw.Draw(prev)
    font_path = REPO_ROOT / "mod" / "data" / "fonts" / "notosans_regular.ttf"
    lbl_font = ImageFont.truetype(str(font_path), 10) if font_path.exists() else ImageFont.load_default()
    for entry, x, y, sw, sh in placements:
        rx0, ry0, rx1, ry1 = x * scale, y * scale, (x + sw) * scale, (y + sh) * scale
        col = (110, 184, 138, 220) if entry["nine_slice"] else (216, 185, 121, 200)
        pd.rectangle([rx0 - 1, ry0 - 1, rx1, ry1], outline=col, width=1)
        tag = f"{entry['id']} ({sw}x{sh})"
        pd.rectangle([rx0, ry1 - 12, min(pw, rx0 + len(tag) * 5 + 4), ry1], fill=(12, 14, 18, 210))
        pd.text((rx0 + 2, ry1 - 12), tag, fill=(234, 230, 220, 255), font=lbl_font)
    prev.save(preview_png, optimize=True)

    nine_count = sum(1 for e, *_ in placements if e["nine_slice"])
    tint_icons = sum(1 for e, *_ in placements if e["category"] == "icon" and e["tintable"])
    print(f"Atlas: {out_png} ({aw}x{ah}, {os.path.getsize(out_png)} bytes)")
    print(f"Sprites: {len(placements)} total, {nine_count} 9-slice, {tint_icons} tintable icons")
    print(f"Header: {out_hdr}")
    print(f"Preview: {preview_png}")


if __name__ == "__main__":
    main()

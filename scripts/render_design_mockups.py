"""1:1 ImGui-faithful visual mockup generator for CrimsonQoL Phase 1.

Reads EXCLUSIVELY:
  - docs/design/design_tokens.json (no hardcoded theme overrides)
  - Bundled .ttf fonts in mod/data/fonts/
  - Real sprite crops sliced straight from mod/data/ui_atlas.png via mod/src/gui/ui_atlas_uv.h
  - Kept legacy textures from mod/assets/ (at exact 0.35 nine-slice clamp)

Outputs under docs/design/mockups/:
  - 01_style_sheet.png
  - 02_bonds_tab.png
  - 03_looting_trade_overlay.png
  - 04_before_after_summary.png
"""
from __future__ import annotations

import json
import re
from pathlib import Path
from typing import Dict, Tuple

from PIL import Image, ImageChops, ImageDraw, ImageFont

REPO_ROOT = Path(__file__).resolve().parent.parent
TOKENS_PATH = REPO_ROOT / "docs" / "design" / "design_tokens.json"
ATLAS_PNG = REPO_ROOT / "mod" / "data" / "ui_atlas.png"
ATLAS_HDR = REPO_ROOT / "mod" / "src" / "gui" / "ui_atlas_uv.h"
ASSETS_DIR = REPO_ROOT / "mod" / "assets"
PRINTS_DIR = REPO_ROOT / "CrimsonQoL Prints"
OUT_DIR = REPO_ROOT / "docs" / "design" / "mockups"

RGBA = Tuple[int, int, int, int]


def hex_to_rgba(h: str, alpha: int = 255) -> RGBA:
    h = h.lstrip("#")
    return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16), alpha)


def load_tokens() -> dict:
    return json.loads(TOKENS_PATH.read_text(encoding="utf-8"))


def parse_atlas_header() -> Dict[str, dict]:
    """Parse pixel rects and 9-slice insets directly from generated ui_atlas_uv.h."""
    txt = ATLAS_HDR.read_text(encoding="utf-8")
    pat = re.compile(
        r'\{\s*"([^"]+)",\s*(\d+),\s*(\d+),\s*(\d+),\s*(\d+),\s*'
        r'([0-9.]+)f,\s*([0-9.]+)f,\s*([0-9.]+)f,\s*([0-9.]+)f,\s*'
        r'(\d+),\s*(\d+),\s*(\d+),\s*(\d+),\s*(true|false)\s*\}'
    )
    out: Dict[str, dict] = {}
    for m in pat.finditer(txt):
        out[m.group(1)] = {
            "x": int(m.group(2)),
            "y": int(m.group(3)),
            "w": int(m.group(4)),
            "h": int(m.group(5)),
            "slice": (int(m.group(10)), int(m.group(11)), int(m.group(12)), int(m.group(13))),
            "tintable": m.group(14) == "true",
        }
    return out


class ThemeCtx:
    def __init__(self) -> None:
        self.tokens = load_tokens()
        self.pal = self.tokens["palette"]
        self.geo = self.tokens["geometry"]
        self.eff = self.tokens["imgui_effects"]
        self.sm = self.tokens["state_matrix"]
        self.atlas = Image.open(ATLAS_PNG).convert("RGBA")
        self.rects = parse_atlas_header()
        self.fonts: Dict[Tuple[str, int], ImageFont.FreeTypeFont] = {}
        self.legacy: Dict[str, Image.Image] = {}

    def col(self, key: str, alpha_override: int | None = None) -> RGBA:
        r, g, b, a = self.pal[key]["rgba"]
        return (r, g, b, a if alpha_override is None else alpha_override)

    def scol(self, hex_str: str, alpha: int = 255) -> RGBA:
        return hex_to_rgba(hex_str, alpha)

    def font(self, role: str, scale: float = 1.0) -> ImageFont.FreeTypeFont:
        spec = self.tokens["typography"][role]
        px = max(8, int(round(spec["size_px_at_1x"] * scale)))
        fp = str(REPO_ROOT / spec["font_file"])
        k = (fp, px)
        if k not in self.fonts:
            self.fonts[k] = ImageFont.truetype(fp, px)
        return self.fonts[k]

    def sprite(self, sid: str, tint: RGBA | None = None, size: Tuple[int, int] | None = None) -> Image.Image:
        r = self.rects[sid]
        crop = self.atlas.crop((r["x"], r["y"], r["x"] + r["w"], r["y"] + r["h"]))
        if size is not None and crop.size != size:
            crop = crop.resize(size, Image.Resampling.LANCZOS)
        if tint is not None:
            t_img = Image.new("RGBA", crop.size, tint)
            crop = ImageChops.multiply(crop, t_img)
        return crop

    def legacy_tex(self, filename: str) -> Image.Image | None:
        if filename not in self.legacy:
            p = ASSETS_DIR / filename
            self.legacy[filename] = Image.open(p).convert("RGBA") if p.exists() else None
        return self.legacy[filename]

    def draw_9slice(
        self,
        canvas: Image.Image,
        src: Image.Image,
        box: Tuple[int, int, int, int],
        insets: Tuple[int, int, int, int],
        tint: RGBA | None = None,
    ) -> None:
        x0, y0, x1, y1 = box
        w, h = x1 - x0, y1 - y0
        if w <= 2 or h <= 2:
            return
        max_ratio = float(self.geo["nine_slice_max_ratio"])
        sl, st, sr, sb = insets
        # Clamp destination corner sizes to 0.35 ratio matching DrawImage9Slice in crimson_theme.cpp
        dl = min(sl, int(w * max_ratio))
        dr = min(sr, int(w * max_ratio))
        dt = min(st, int(h * max_ratio))
        db = min(sb, int(h * max_ratio))

        if tint is not None:
            src = ImageChops.multiply(src, Image.new("RGBA", src.size, tint))

        sw, sh = src.size
        xs_s = [0, sl, sw - sr, sw]
        ys_s = [0, st, sh - sb, sh]
        xs_d = [x0, x0 + dl, x1 - dr, x1]
        ys_d = [y0, y0 + dt, y1 - db, y1]

        for iy in range(3):
            sh_i = ys_s[iy + 1] - ys_s[iy]
            dh_i = ys_d[iy + 1] - ys_d[iy]
            if sh_i <= 0 or dh_i <= 0:
                continue
            for ix in range(3):
                sw_i = xs_s[ix + 1] - xs_s[ix]
                dw_i = xs_d[ix + 1] - xs_d[ix]
                if sw_i <= 0 or dw_i <= 0:
                    continue
                part = src.crop((xs_s[ix], ys_s[iy], xs_s[ix + 1], ys_s[iy + 1]))
                if part.size != (dw_i, dh_i):
                    part = part.resize((dw_i, dh_i), Image.Resampling.BILINEAR)
                canvas.alpha_composite(part, (xs_d[ix], ys_d[iy]))

    def draw_9slice_sprite(self, canvas: Image.Image, sid: str, box: Tuple[int, int, int, int], tint: RGBA | None = None) -> None:
        r = self.rects[sid]
        crop = self.atlas.crop((r["x"], r["y"], r["x"] + r["w"], r["y"] + r["h"]))
        self.draw_9slice(canvas, crop, box, r["slice"], tint)

    def vgrad_rect(self, canvas: Image.Image, box: Tuple[int, int, int, int], top: RGBA, bot: RGBA, radius: int = 0) -> None:
        x0, y0, x1, y1 = box
        w, h = x1 - x0, y1 - y0
        if w <= 0 or h <= 0:
            return
        grad = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        gd = ImageDraw.Draw(grad)
        for y in range(h):
            t = y / max(1, h - 1)
            c = tuple(int(top[i] + (bot[i] - top[i]) * t) for i in range(4))
            gd.line([(0, y), (w - 1, y)], fill=c)
        if radius > 0:
            mask = Image.new("L", (w, h), 0)
            ImageDraw.Draw(mask).rounded_rectangle([0, 0, w - 1, h - 1], radius=radius, fill=255)
            grad.putalpha(ImageChops.multiply(grad.getchannel("A"), mask))
        canvas.alpha_composite(grad, (x0, y0))

    def draw_active_glow(self, d: ImageDraw.ImageDraw, box: Tuple[int, int, int, int], hex_col: str, radius: int = 4) -> None:
        x0, y0, x1, y1 = box
        g = self.eff["active_glow_rects"]
        r1, r2 = int(round(g["ring_1_expand_px"])), int(round(g["ring_2_expand_px"]))
        d.rounded_rectangle([x0 - r1, y0 - r1, x1 + r1, y1 + r1], radius=radius + r1,
                            outline=hex_to_rgba(hex_col, g["ring_1_alpha"]), width=1)
        d.rounded_rectangle([x0 - r2, y0 - r2, x1 + r2, y1 + r2], radius=radius + r2,
                            outline=hex_to_rgba(hex_col, g["ring_2_alpha"]), width=1)

    def draw_outer_window_frame(self, canvas: Image.Image, box: Tuple[int, int, int, int], with_baroque: bool = True) -> None:
        x0, y0, x1, y1 = box
        d = ImageDraw.Draw(canvas)
        f = self.eff["window_outer_frame"]
        d.rectangle([x0, y0, x1 - 1, y1 - 1], outline=self.col(f["outer_color"]), width=2)
        d.rectangle([x0 + 2, y0 + 2, x1 - 3, y1 - 3], outline=self.col(f["groove_color"]), width=2)
        d.rectangle([x0 + 4, y0 + 4, x1 - 5, y1 - 5], outline=self.col(f["inner_color"]), width=1)
        if with_baroque:
            corner = self.legacy_tex("win_baroque_corner.png")
            if corner:
                cs = min(int(f["corner_size_px"]), int(min(x1 - x0, y1 - y0) * float(f["corner_max_ratio"])))
                c_tl = corner.resize((cs, cs), Image.Resampling.LANCZOS)
                canvas.alpha_composite(c_tl, (x0, y0))
                canvas.alpha_composite(c_tl.transpose(Image.Transpose.FLIP_LEFT_RIGHT), (x1 - cs, y0))
                canvas.alpha_composite(c_tl.transpose(Image.Transpose.FLIP_TOP_BOTTOM), (x0, y1 - cs))
                canvas.alpha_composite(c_tl.transpose(Image.Transpose.ROTATE_180), (x1 - cs, y1 - cs))

    def draw_header_bar(self, canvas: Image.Image, box: Tuple[int, int, int, int], spoilers_active: bool = True) -> None:
        x0, y0, x1, y1 = box
        h = y1 - y0
        stone = self.legacy_tex("header_stone_tile.png")
        if stone:
            tw = max(8, int(h * stone.width / stone.height))
            tile = stone.resize((tw, h), Image.Resampling.LANCZOS)
            tile_f = tile.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
            idx, x = 0, x0
            while x < x1:
                use = tile if idx % 2 == 0 else tile_f
                cw = min(tw, x1 - x)
                canvas.alpha_composite(use.crop((0, 0, cw, h)), (x, y0))
                x += tw
                idx += 1
        else:
            self.vgrad_rect(canvas, box, tuple(self.eff["vertical_gradient"]["header_top_rgba"]),
                            tuple(self.eff["vertical_gradient"]["header_bot_rgba"]))
        # Top/bottom vignette overlay matching DrawHeaderStoneAndGlyphs
        vh = max(6, int(h * 0.28))
        self.vgrad_rect(canvas, (x0, y0, x1, y0 + vh), (8, 10, 14, 110), (8, 10, 14, 0))
        self.vgrad_rect(canvas, (x0, y1 - vh, x1, y1), (8, 10, 14, 0), (8, 10, 14, 125))
        d = ImageDraw.Draw(canvas)
        d.line([(x0, y1 - 4), (x1, y1 - 4)], fill=self.col("accent_gold_border"), width=2)
        d.line([(x0, y1 - 2), (x1, y1 - 2)], fill=self.col("border_groove"), width=1)
        d.line([(x0, y1 - 1), (x1, y1 - 1)], fill=self.col("accent_gold_inner"), width=1)

        # Title glyphs + centered diamond emblem
        glyphs = self.legacy_tex("header_crimsonqol_glyphs.png")
        if glyphs:
            gh = h - 16
            gw = int(gh * glyphs.width / glyphs.height)
            canvas.alpha_composite(glyphs.resize((gw, gh), Image.Resampling.LANCZOS), (x0 + 20, y0 + 8))
        else:
            d.text((x0 + 24, y0 + 14), "CrimsonQoL", font=self.font("title"), fill=self.col("accent_gold_bright"))

        emblem = self.legacy_tex("top_diamond_emblem.png")
        if emblem:
            eh = h - 8
            ew = int(eh * emblem.width / emblem.height)
            canvas.alpha_composite(emblem.resize((ew, eh), Image.Resampling.LANCZOS), ((x0 + x1 - ew) // 2, y0 + 4))

        # Spoilers pill button (emerald active / ruby inactive)
        btn_tex = self.legacy_tex("btn_emerald_rect.png" if spoilers_active else "btn_ruby_rect.png")
        px1 = x1 - 92
        px0 = px1 - 172
        py0, py1 = y0 + 12, y1 - 12
        if btn_tex:
            bt = btn_tex.resize((px1 - px0, py1 - py0), Image.Resampling.LANCZOS)
            canvas.alpha_composite(bt, (px0, py0))
        else:
            st_key = "active" if spoilers_active else "default"
            st = self.sm["toggle_pill"][st_key]
            d.rounded_rectangle([px0, py0, px1, py1], radius=4, fill=self.scol(st["bg"]), outline=self.scol(st["border"]), width=2)
        eye = self.sprite("icon_eye_off" if spoilers_active else "icon_eye",
                          self.col("accent_emerald_text" if spoilers_active else "text_primary"), (16, 16))
        canvas.alpha_composite(eye, (px0 + 10, (py0 + py1 - 16) // 2))
        lbl = "Spoilers: ON" if spoilers_active else "Spoilers: OFF"
        d.text((px0 + 32, py0 + 8), lbl, font=self.font("counter_num"),
               fill=self.col("accent_emerald_text" if spoilers_active else "text_primary"))

        # Square utility buttons (- and x)
        sq = self.legacy_tex("btn_square_obsidian.png")
        for i, ico_id in enumerate(("icon_collapse", "icon_close")):
            sx0 = x1 - 80 + i * 36
            sy0 = y0 + 12
            if sq:
                canvas.alpha_composite(sq.resize((30, 30), Image.Resampling.LANCZOS), (sx0, sy0))
            else:
                d.rounded_rectangle([sx0, sy0, sx0 + 30, sy0 + 30], radius=4, fill=self.col("bg_card"), outline=self.col("accent_gold_inner"))
            ic = self.sprite(ico_id, self.col("text_primary" if i == 0 else "semantic_danger"), (14, 14))
            canvas.alpha_composite(ic, (sx0 + 8, sy0 + 8))

    def draw_sidebar(self, canvas: Image.Image, box: Tuple[int, int, int, int], active_tab: str) -> None:
        x0, y0, x1, y1 = box
        self.vgrad_rect(canvas, box, (16, 18, 24, 246), (11, 13, 17, 248))
        d = ImageDraw.Draw(canvas)
        d.line([(x1 - 1, y0), (x1 - 1, y1)], fill=self.col("divider"), width=1)
        items = [
            ("Overview", "icon_overview"),
            ("Looting", "icon_loot"),
            ("Bonds", "icon_bonds"),
            ("Trade Outposts", "icon_trade"),
            ("World Map", "icon_map"),
            ("Settings", "icon_settings"),
        ]
        y = y0 + 16
        for name, ico in items:
            selected = name == active_tab
            st = self.sm["sidebar_tab"]["selected" if selected else "default"]
            bx = (x0 + 10, y, x1 - 10, y + 34)
            if selected:
                d.rounded_rectangle(bx, radius=4, fill=self.scol(st["bg"]), outline=self.scol(st["border"]), width=2)
                self.draw_active_glow(d, bx, st["border"], radius=4)
                d.rectangle([bx[0] + 1, bx[1] + 5, bx[0] + 4, bx[3] - 5], fill=self.col("accent_crimson_hover"))
            ic = self.sprite(ico, self.scol(st["icon_tint"]), (16, 16))
            canvas.alpha_composite(ic, (bx[0] + 12, y + 9))
            d.text((bx[0] + 36, y + 8), name, font=self.font("tab_label"), fill=self.scol(st["text"]))
            y += 40
            if name in ("Overview", "World Map"):
                div = self.sprite("divider_ornate", self.col("accent_gold_dim", 170), (x1 - x0 - 24, 10))
                canvas.alpha_composite(div, (x0 + 12, y + 2))
                y += 14

    def draw_diamond_bar(self, d: ImageDraw.ImageDraw, x0: int, y0: int, w: int, frac: float, fg_col: RGBA) -> None:
        h = int(self.eff["diamond_tipped_bar"]["track_height_px"])
        dr = float(self.eff["diamond_tipped_bar"]["diamond_half_px"])
        d.rounded_rectangle([x0, y0, x0 + w, y0 + h], radius=2,
                            fill=tuple(self.eff["diamond_tipped_bar"]["track_rgba"]),
                            outline=tuple(self.eff["diamond_tipped_bar"]["border_rgba"]), width=1)
        fw = max(2, int(w * max(0.0, min(1.0, frac))))
        d.rounded_rectangle([x0 + 1, y0 + 1, x0 + fw - 1, y0 + h - 1], radius=1, fill=fg_col)
        tx, ty = x0 + fw, y0 + h / 2.0
        d.polygon([(tx, ty - dr), (tx + dr, ty), (tx, ty + dr), (tx - dr, ty)], fill=fg_col)

    def draw_chip(self, canvas: Image.Image, x: int, y: int, text: str, state: str = "default", icon_id: str | None = None) -> int:
        st = self.sm["filter_chip"][state]
        f = self.font("label_muted")
        tw = int(f.getlength(text))
        iw = 18 if icon_id else 0
        w = tw + iw + 20
        h = int(self.geo["chip_height"])
        d = ImageDraw.Draw(canvas)
        self.draw_9slice_sprite(canvas, "frame_chip_pill_9s", (x, y, x + w, y + h), self.scol(st["border"], 220))
        d.rounded_rectangle([x + 1, y + 1, x + w - 1, y + h - 1], radius=h // 2, fill=self.scol(st["bg"], 225))
        tx = x + 10
        if icon_id:
            canvas.alpha_composite(self.sprite(icon_id, self.scol(st["icon_tint"]), (12, 12)), (tx, y + (h - 12) // 2))
            tx += 16
        d.text((tx, y + 5), text, font=f, fill=self.scol(st["text"]))
        return x + w + 8

    def draw_badge(self, canvas: Image.Image, x: int, y: int, text: str, state: str = "default", icon_id: str | None = None) -> int:
        st = self.sm["badge"][state]
        f = self.font("badge")
        tw = int(f.getlength(text))
        iw = 16 if icon_id else 0
        w = tw + iw + 16
        h = 20
        d = ImageDraw.Draw(canvas)
        d.rounded_rectangle([x, y, x + w, y + h], radius=4, fill=self.scol(st["bg"]), outline=self.scol(st["border"]), width=1)
        tx = x + 8
        if icon_id:
            canvas.alpha_composite(self.sprite(icon_id, self.scol(st["icon_tint"]), (11, 11)), (tx, y + 4))
            tx += 15
        d.text((tx, y + 3), text, font=f, fill=self.scol(st["text"]))
        return x + w + 6

    def draw_card_box(self, canvas: Image.Image, box: Tuple[int, int, int, int], state: str = "default") -> None:
        st = self.sm["card"][state]
        top = tuple(self.eff["vertical_gradient"]["card_top_rgba"]) if state == "default" else self.scol(st["bg"], 244)
        bot = tuple(self.eff["vertical_gradient"]["card_bot_rgba"]) if state == "default" else self.scol(st["bg"], 250)
        self.vgrad_rect(canvas, box, top, bot, radius=int(self.geo["rounding_card"]))
        d = ImageDraw.Draw(canvas)
        d.rounded_rectangle(box, radius=int(self.geo["rounding_card"]),
                            outline=self.scol(st["border"], 230), width=max(1, int(round(st["border_px"]))))
        if state == "selected":
            self.draw_active_glow(d, box, st["border"], radius=int(self.geo["rounding_card"]))
        # 1px inner top hairline highlight
        d.line([(box[0] + 6, box[1] + 1), (box[2] - 6, box[1] + 1)],
               fill=tuple(self.eff["inner_hairline"]["color_rgba"]), width=1)


# --- Mockup 1: Style Sheet ---
def render_style_sheet(ctx: ThemeCtx) -> Path:
    W, H = 1440, 960
    im = Image.new("RGBA", (W, H), ctx.col("bg_window", 255))
    d = ImageDraw.Draw(im)
    ctx.draw_outer_window_frame(im, (12, 12, W - 12, H - 12), with_baroque=True)

    d.text((40, 34), "CrimsonQoL — Phase 1 Design System & Style Sheet", font=ctx.font("title"), fill=ctx.col("accent_gold_bright"))
    d.text((40, 66), "Generated exclusively from design_tokens.json + bundled .ttf fonts + ui_atlas.png (512x512 RGBA)", font=ctx.font("label_muted"), fill=ctx.col("text_muted"))
    im.alpha_composite(ctx.sprite("divider_ornate", ctx.col("accent_gold_dim", 200), (W - 80, 12)), (40, 86))

    # Section A: Palette Swatches
    d.text((40, 110), "1. Palette Tokens", font=ctx.font("section_header"), fill=ctx.col("accent_gold"))
    swatch_keys = [
        "bg_window", "bg_panel", "bg_card", "bg_card_hover", "bg_card_selected", "bg_input",
        "accent_crimson", "accent_crimson_hover", "accent_gold", "accent_gold_bright", "accent_gold_dim", "accent_gold_inner",
        "accent_emerald", "accent_emerald_bright", "accent_emerald_text", "semantic_trust", "semantic_affinity", "semantic_warning",
        "text_primary", "text_secondary", "text_muted", "text_disabled", "semantic_danger", "semantic_spoiler_mask",
    ]
    sx, sy = 40, 142
    for i, k in enumerate(swatch_keys):
        cx = sx + (i % 6) * 226
        cy = sy + (i // 6) * 44
        d.rounded_rectangle([cx, cy, cx + 32, cy + 32], radius=4, fill=ctx.col(k, 255), outline=ctx.col("border_card"), width=1)
        d.text((cx + 40, cy + 2), k, font=ctx.font("label_muted"), fill=ctx.col("text_primary"))
        d.text((cx + 40, cy + 17), ctx.pal[k]["hex"], font=ctx.font("label_muted"), fill=ctx.col("text_muted"))

    # Section B: Bundled Typography
    d.text((40, 336), "2. Typography (Bundled Fonts Only)", font=ctx.font("section_header"), fill=ctx.col("accent_gold"))
    ty = 370
    for role, spec in ctx.tokens["typography"].items():
        fname = Path(spec["font_file"]).name
        sample = f"{role:<15}  {fname:<22}  {spec['size_px_at_1x']}px  —  CrimsonQoL Obsidian & Gold"
        d.text((40, ty), sample, font=ctx.font(role), fill=ctx.col(spec["color_token"]))
        ty += max(22, spec["line_height_px"] + 4)

    # Section C: State Matrix
    d.text((640, 336), "3. State Matrix (ImGui-Reproducible)", font=ctx.font("section_header"), fill=ctx.col("accent_gold"))
    sy = 374
    for comp in ("button", "quick_preset", "filter_chip", "badge", "card"):
        d.text((640, sy + 4), comp, font=ctx.font("label_muted"), fill=ctx.col("text_muted"))
        x = 740
        for st_name, st in ctx.sm[comp].items():
            w = 104
            bx = (x, sy, x + w, sy + 28)
            d.rounded_rectangle(bx, radius=4, fill=ctx.scol(st["bg"]), outline=ctx.scol(st["border"]),
                                width=max(1, int(round(st["border_px"]))))
            if st_name in ("selected", "active"):
                ctx.draw_active_glow(d, bx, st["border"], radius=4)
            d.text((x + 10, sy + 7), st_name, font=ctx.font("label_muted"), fill=ctx.scol(st["text"]))
            x += w + 10
        sy += 40

    # Section D: Packed Atlas Sprites at 1x and 2x
    d.text((40, 616), "4. Packed UI Atlas Sprites (1x & 2x, Monochrome Tintable)", font=ctx.font("section_header"), fill=ctx.col("accent_gold"))
    ctx.draw_card_box(im, (40, 650, W - 40, H - 36), "default")
    gx, gy = 64, 674
    for i, sid in enumerate(ctx.rects.keys()):
        col_i = i % 8
        row_i = i // 8
        cx = gx + col_i * 166
        cy = gy + row_i * 64
        r = ctx.rects[sid]
        s1 = ctx.sprite(sid, ctx.col("accent_gold_bright"), (min(24, r["w"]), min(24, r["h"])))
        s2 = ctx.sprite(sid, ctx.col("text_primary"), (min(36, r["w"] * 2), min(36, r["h"] * 2)))
        im.alpha_composite(s1, (cx, cy + 6))
        im.alpha_composite(s2, (cx + 30, cy))
        d.text((cx + 72, cy + 2), sid.replace("icon_", "").replace("frame_", "f_"), font=ctx.font("label_muted"), fill=ctx.col("text_primary"))
        d.text((cx + 72, cy + 16), f"{r['w']}x{r['h']}", font=ctx.font("label_muted"), fill=ctx.col("text_muted"))

    out = OUT_DIR / "01_style_sheet.png"
    im.save(out, optimize=True)
    return out


# --- Mockup 2: Bonds Tab ---
def render_bonds_tab(ctx: ThemeCtx) -> Path:
    W, H = 1440, 860
    im = Image.new("RGBA", (W, H), ctx.col("bg_window", 255))
    d = ImageDraw.Draw(im)
    ctx.draw_outer_window_frame(im, (10, 10, W - 10, H - 10), with_baroque=True)
    ctx.draw_header_bar(im, (14, 14, W - 14, 70), spoilers_active=True)
    ctx.draw_sidebar(im, (14, 70, 218, H - 14), active_tab="Bonds")

    cx0, cy0 = 234, 84
    d.text((cx0, cy0), "Bonds & NPC Relationships", font=ctx.font("section_header"), fill=ctx.col("accent_gold"))
    # Live: active pill
    lx = cx0 + 250
    lx = ctx.draw_badge(im, lx, cy0 + 2, "Live: active", "active", "icon_live_pulse")
    d.text((cx0, cy0 + 28), "Recruited · In camp · Met   |   42 tracked NPCs", font=ctx.font("label_muted"), fill=ctx.col("text_muted"))

    # Search input
    sbox = (cx0, cy0 + 52, cx0 + 460, cy0 + 84)
    d.rounded_rectangle(sbox, radius=4, fill=ctx.col("bg_input"), outline=ctx.col("border_focus"), width=1)
    im.alpha_composite(ctx.sprite("icon_search", ctx.col("accent_gold"), (16, 16)), (sbox[0] + 10, sbox[1] + 8))
    d.text((sbox[0] + 34, sbox[1] + 8), "Search NPC, faction, outpost, or gift...", font=ctx.font("body"), fill=ctx.col("text_muted"))
    im.alpha_composite(ctx.sprite("icon_clear", ctx.col("text_muted"), (14, 14)), (sbox[2] - 24, sbox[1] + 9))

    # Row-1 and Row-2 Filter chips
    rx = cx0
    rx = ctx.draw_chip(im, rx, cy0 + 96, "All", "default")
    rx = ctx.draw_chip(im, rx, cy0 + 96, "Recruited", "active", "icon_check")
    rx = ctx.draw_chip(im, rx, cy0 + 96, "In camp", "default")
    rx = ctx.draw_chip(im, rx, cy0 + 96, "Met", "default")
    rx = ctx.draw_chip(im, rx, cy0 + 96, "Shopkeeper", "selected", "icon_shop")

    rx2 = cx0
    rx2 = ctx.draw_chip(im, rx2, cy0 + 128, "High Trust (70+)", "default", "icon_trust_dot")
    rx2 = ctx.draw_chip(im, rx2, cy0 + 128, "Marriageable", "default", "icon_heart")
    rx2 = ctx.draw_chip(im, rx2, cy0 + 128, "Spoiler Masked", "spoiler_masked", "icon_lock")

    # Bonds cards list (exact 66px fixed card height from bonds_tab.cpp:2357)
    card_w = 720
    card_h = int(ctx.geo["bonds_card_fixed_height_px"])
    gap = int(ctx.geo["card_gap"])
    npcs = [
        ("Kaelen the Armorer", "Hernand Guild · Recruited", 84, 62, True, False, "selected"),
        ("Mira of the Lantern", "In camp · Herbalist", 92, 88, False, False, "default"),
        ("Dorian the Quartermaster", "Hernand Outpost · Met", 55, 34, True, True, "hover"),
        ("??? (Unmet NPC)", "Spoiler Mode: hidden", 0, 0, False, False, "spoiler_masked"),
        ("Sera of Redhollow", "Recruited · Blacksmith", 71, 49, True, False, "default"),
        ("Taren the Cartographer", "Met · Outpost Scout", 48, 22, False, False, "default"),
    ]
    y = cy0 + 168
    for name, sub, trust, aff, is_shop, pool_warn, st in npcs:
        cbox = (cx0, y, cx0 + card_w, y + card_h)
        ctx.draw_card_box(im, cbox, st)
        # Medallion ring
        ring_col = ctx.col("semantic_spoiler_mask" if st == "spoiler_masked" else "accent_gold")
        im.alpha_composite(ctx.sprite("frame_medallion_ring", ring_col, (46, 46)), (cx0 + 12, y + 10))
        d.text((cx0 + 70, y + 11), name, font=ctx.font("card_title"),
               fill=ctx.col("semantic_spoiler_mask" if st == "spoiler_masked" else "text_primary"))
        d.text((cx0 + 70, y + 34), sub, font=ctx.font("label_muted"), fill=ctx.col("text_muted"))

        bx = cx0 + 290
        if is_shop:
            bx = ctx.draw_badge(im, bx, y + 13, "Shopkeeper", "default", "icon_shop")
        if pool_warn:
            bx = ctx.draw_badge(im, bx, y + 13, "Pool 50+", "warning", "icon_warning")

        if st != "spoiler_masked":
            # Trust dot + X/100
            im.alpha_composite(ctx.sprite("icon_trust_dot", ctx.col("semantic_trust"), (14, 14)), (cx0 + 506, y + 13))
            d.text((cx0 + 526, y + 12), f"{trust}/100", font=ctx.font("counter_num"), fill=ctx.col("semantic_trust"))
            ctx.draw_diamond_bar(d, cx0 + 580, y + 16, 120, trust / 100.0, ctx.col("semantic_trust"))

            # Affinity heart + X/100
            im.alpha_composite(ctx.sprite("icon_heart", ctx.col("semantic_affinity"), (14, 14)), (cx0 + 506, y + 37))
            d.text((cx0 + 526, y + 36), f"{aff}/100", font=ctx.font("counter_num"), fill=ctx.col("semantic_affinity"))
            ctx.draw_diamond_bar(d, cx0 + 580, y + 40, 120, aff / 100.0, ctx.col("semantic_affinity"))
        else:
            im.alpha_composite(ctx.sprite("icon_lock", ctx.col("semantic_spoiler_mask"), (18, 18)), (cx0 + 676, y + 24))
        y += card_h + gap

    # Detail Drawer on right
    dx0, dy0, dx1, dy1 = cx0 + card_w + 20, cy0 + 52, W - 28, H - 28
    ctx.draw_card_box(im, (dx0, dy0, dx1, dy1), "default")
    ctx.draw_9slice_sprite(im, "banner_filigree_9s", (dx0 + 12, dy0 + 12, dx1 - 12, dy0 + 64), ctx.col("accent_gold_dim", 190))
    d.text((dx0 + 28, dy0 + 26), "Kaelen the Armorer", font=ctx.font("section_header"), fill=ctx.col("accent_gold_bright"))
    ctx.draw_badge(im, dx0 + 20, dy0 + 78, "Shopkeeper", "default", "icon_shop")
    ctx.draw_badge(im, dx0 + 122, dy0 + 78, "Recruited", "active", "icon_check")
    d.text((dx0 + 20, dy0 + 114), "Trust Progress", font=ctx.font("label_muted"), fill=ctx.col("text_muted"))
    ctx.draw_diamond_bar(d, dx0 + 20, dy0 + 136, dx1 - dx0 - 40, 0.84, ctx.col("semantic_trust"))
    d.text((dx0 + 20, dy0 + 158), "Affinity Progress", font=ctx.font("label_muted"), fill=ctx.col("text_muted"))
    ctx.draw_diamond_bar(d, dx0 + 20, dy0 + 180, dx1 - dx0 - 40, 0.62, ctx.col("semantic_affinity"))
    im.alpha_composite(ctx.sprite("divider_ornate", ctx.col("accent_gold_dim", 180), (dx1 - dx0 - 40, 12)), (dx0 + 20, dy0 + 204))
    d.text((dx0 + 20, dy0 + 226), "Favorite Gifts", font=ctx.font("card_title"), fill=ctx.col("accent_gold"))
    for i, gname in enumerate(("Tempered Steel Ingot", "Dwarven Whetstone", "Obsidian Clasp")):
        gy = dy0 + 256 + i * 36
        d.rounded_rectangle([dx0 + 20, gy, dx1 - 20, gy + 28], radius=4, fill=ctx.col("bg_input"), outline=ctx.col("border_card"), width=1)
        im.alpha_composite(ctx.sprite("frame_thumb_9s", ctx.col("accent_gold_dim"), (20, 20)), (dx0 + 26, gy + 4))
        d.text((dx0 + 54, gy + 6), gname, font=ctx.font("body"), fill=ctx.col("text_primary"))

    d.text((dx0 + 20, dy0 + 382), "Pool Warning", font=ctx.font("card_title"), fill=ctx.col("semantic_warning"))
    d.text((dx0 + 20, dy0 + 408), "When 50+ items share a pool,\nshop rotation prioritizes unowned\ngoods first (live sync active).", font=ctx.font("body"), fill=ctx.col("text_secondary"))

    out = OUT_DIR / "02_bonds_tab.png"
    im.save(out, optimize=True)
    return out


# --- Mockup 3: Looting + Trade Outposts + World Map Filter Overlay ---
def render_looting_trade_overlay(ctx: ThemeCtx) -> Path:
    W, H = 1440, 860
    im = Image.new("RGBA", (W, H), ctx.col("bg_window", 255))
    d = ImageDraw.Draw(im)
    ctx.draw_outer_window_frame(im, (10, 10, W - 10, H - 10), with_baroque=True)
    ctx.draw_header_bar(im, (14, 14, W - 14, 70), spoilers_active=False)

    # Panel 1: Looting Tab (left)
    p1 = (28, 90, 490, H - 28)
    ctx.draw_card_box(im, p1, "default")
    d.text((48, 108), "Looting — Quick Presets", font=ctx.font("section_header"), fill=ctx.col("accent_gold"))
    px = 48
    for label, st_key in (("Safe", "default"), ("Balanced", "active"), ("Fast Farm", "selected")):
        st = ctx.sm["quick_preset"][st_key]
        bx = (px, 146, px + 132, 182)
        d.rounded_rectangle(bx, radius=4, fill=ctx.scol(st["bg"]), outline=ctx.scol(st["border"]), width=2)
        if st_key in ("active", "selected"):
            ctx.draw_active_glow(d, bx, st["border"], radius=4)
        d.text((px + 18, 155), label, font=ctx.font("tab_label"), fill=ctx.scol(st["text"]))
        px += 142
    im.alpha_composite(ctx.sprite("divider_ornate", ctx.col("accent_gold_dim", 170), (420, 12)), (48, 198))
    loot_rows = [
        ("Auto-Loot Rarity Floor", "Rare+", "active"),
        ("Skip Broken Materials", "Enabled", "active"),
        ("Keep Quest & Lore Items", "Always", "default"),
        ("Fast Animation Speed", "1.35x", "warning"),
    ]
    ry = 224
    for title, val, b_st in loot_rows:
        ctx.draw_card_box(im, (48, ry, 470, ry + 56), "default")
        d.text((64, ry + 18), title, font=ctx.font("body"), fill=ctx.col("text_primary"))
        ctx.draw_badge(im, 368, ry + 18, val, b_st)
        ry += 68

    # Panel 2: Trade Outposts Finder (center)
    p2 = (512, 90, 1030, H - 28)
    ctx.draw_card_box(im, p2, "default")
    d.text((532, 108), "Trade Outposts Finder", font=ctx.font("section_header"), fill=ctx.col("accent_gold"))
    d.text((532, 134), "EN / PT-BR goods, region & Trade Manager lookup", font=ctx.font("label_muted"), fill=ctx.col("text_muted"))
    sbox = (532, 158, 1010, 190)
    d.rounded_rectangle(sbox, radius=4, fill=ctx.col("bg_input"), outline=ctx.col("border_focus"), width=1)
    im.alpha_composite(ctx.sprite("icon_search", ctx.col("accent_gold"), (16, 16)), (542, 166))
    d.text((566, 166), "Iron Ingot / Lingote de Ferro...", font=ctx.font("body"), fill=ctx.col("text_primary"))
    cx = 532
    cx = ctx.draw_chip(im, cx, 202, "Sells", "active")
    cx = ctx.draw_chip(im, cx, 202, "Buys / Demand", "default")
    cx = ctx.draw_chip(im, cx, 202, "All", "default")

    # Outpost card 1 (discovered)
    oc1 = (532, 240, 1010, 396)
    ctx.draw_card_box(im, oc1, "hover")
    d.text((548, 254), "Hernand Trading Post  [Hernand]", font=ctx.font("card_title"), fill=ctx.col("accent_gold_bright"))
    d.text((548, 278), "Manager: Garrick Vance  ·  Merchants Guild", font=ctx.font("label_muted"), fill=ctx.col("text_muted"))
    d.text((548, 306), "Sells (2):", font=ctx.font("label_muted"), fill=ctx.col("accent_emerald_text"))
    gx = 548
    gx = ctx.draw_chip(im, gx, 326, "Spiced Silk (x12)", "active")
    gx = ctx.draw_chip(im, gx, 326, "Iron Ingot (x24)", "active")
    d.text((548, 362), "Buys / Demand: Sunlit Amber · Cured Pelt · Linen", font=ctx.font("label_muted"), fill=ctx.col("accent_gold_dim"))

    # Outpost card 2 (spoiler masked)
    oc2 = (532, 412, 1010, 502)
    ctx.draw_card_box(im, oc2, "spoiler_masked")
    im.alpha_composite(ctx.sprite("icon_lock", ctx.col("semantic_spoiler_mask"), (18, 18)), (548, 434))
    d.text((574, 428), "Undiscovered Outpost  [Masked]", font=ctx.font("card_title"), fill=ctx.col("semantic_spoiler_mask"))
    d.text((574, 452), "Meet Trade Manager in-game or disable Spoiler Mode.", font=ctx.font("label_muted"), fill=ctx.col("text_muted"))

    # Panel 3: World Map Filter Overlay (right, floating style)
    ov = (1054, 130, W - 30, 560)
    ctx.draw_outer_window_frame(im, ov, with_baroque=False)
    ctx.vgrad_rect(im, (ov[0] + 4, ov[1] + 4, ov[2] - 4, ov[3] - 4), (20, 23, 30, 240), (12, 14, 18, 246), radius=4)
    # Header bar with drag grip, -, +, x
    im.alpha_composite(ctx.sprite("icon_drag_grip", ctx.col("accent_gold_dim"), (16, 16)), (ov[0] + 14, ov[1] + 16))
    d.text((ov[0] + 38, ov[1] + 14), "Map Filters", font=ctx.font("card_title"), fill=ctx.col("accent_gold_bright"))
    for i, ico_id in enumerate(("icon_collapse", "icon_expand", "icon_close")):
        bx = ov[2] - 106 + i * 32
        d.rounded_rectangle([bx, ov[1] + 12, bx + 26, ov[1] + 36], radius=4, fill=ctx.col("bg_input"), outline=ctx.col("accent_gold_inner"))
        im.alpha_composite(ctx.sprite(ico_id, ctx.col("semantic_danger" if i == 2 else "text_primary"), (12, 12)), (bx + 7, ov[1] + 18))
    d.line([(ov[0] + 12, ov[1] + 46), (ov[2] - 12, ov[1] + 46)], fill=ctx.col("divider"), width=1)
    map_cats = [
        ("Trade Outposts", True, "icon_trade"),
        ("Unopened Chests", True, "icon_loot"),
        ("Bond NPCs", True, "icon_bonds"),
        ("Lore Monuments", False, "icon_pin"),
        ("Boss Shrines", False, "icon_warning"),
    ]
    my = ov[1] + 62
    for label, on, ico in map_cats:
        st = ctx.sm["filter_chip"]["active" if on else "default"]
        d.rounded_rectangle([ov[0] + 16, my, ov[2] - 16, my + 34], radius=4, fill=ctx.scol(st["bg"]), outline=ctx.scol(st["border"]), width=1)
        im.alpha_composite(ctx.sprite(ico, ctx.scol(st["icon_tint"]), (14, 14)), (ov[0] + 26, my + 10))
        d.text((ov[0] + 48, my + 8), label, font=ctx.font("body"), fill=ctx.scol(st["text"]))
        ctx.draw_badge(im, ov[2] - 66, my + 7, "ON" if on else "OFF", "active" if on else "default")
        my += 44

    out = OUT_DIR / "03_looting_trade_overlay.png"
    im.save(out, optimize=True)
    return out


# --- Mockup 4: Before / After Summary ---
def render_before_after(ctx: ThemeCtx, bonds_path: Path, loot_path: Path) -> Path:
    W, H = 1600, 920
    im = Image.new("RGBA", (W, H), ctx.col("bg_window", 255))
    d = ImageDraw.Draw(im)
    ctx.draw_outer_window_frame(im, (10, 10, W - 10, H - 10), with_baroque=True)
    d.text((38, 30), "CrimsonQoL — Before vs. After (Phase 1 Redesign Preview)", font=ctx.font("title"), fill=ctx.col("accent_gold_bright"))
    im.alpha_composite(ctx.sprite("divider_ornate", ctx.col("accent_gold_dim", 190), (W - 76, 12)), (38, 64))

    # Pick two representative 1920x1080 captures from CrimsonQoL Prints
    prints = sorted(f for f in PRINTS_DIR.glob("CrimsonDesert*.png"))
    bef_a = Image.open(prints[0]).convert("RGBA") if prints else None
    bef_b = Image.open(prints[len(prints) // 2]).convert("RGBA") if len(prints) > 1 else bef_a
    aft_a = Image.open(bonds_path).convert("RGBA")
    aft_b = Image.open(loot_path).convert("RGBA")

    tw, th = 738, 376
    pairs = [
        ("BEFORE — Existing Capture (Top/Bonds View)", bef_a, 38, 92),
        ("AFTER — Phase 1 Bonds Tab Mockup", aft_a, 824, 92),
        ("BEFORE — Existing Capture (Mid-Session View)", bef_b, 38, 502),
        ("AFTER — Phase 1 Looting / Trade / Overlay", aft_b, 824, 502),
    ]
    for title, src, x, y in pairs:
        d.text((x, y), title, font=ctx.font("tab_label"), fill=ctx.col("accent_emerald_text" if "AFTER" in title else "text_muted"))
        box = (x, y + 24, x + tw, y + 24 + th)
        if src is not None:
            resized = src.resize((tw, th), Image.Resampling.LANCZOS)
            im.alpha_composite(resized, (x, y + 24))
        d.rectangle(box, outline=ctx.col("accent_emerald_bright" if "AFTER" in title else "border_card"), width=2)

    out = OUT_DIR / "04_before_after_summary.png"
    im.save(out, optimize=True)
    return out


def main() -> None:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    ctx = ThemeCtx()
    p1 = render_style_sheet(ctx)
    p2 = render_bonds_tab(ctx)
    p3 = render_looting_trade_overlay(ctx)
    p4 = render_before_after(ctx, p2, p3)
    for p in (p1, p2, p3, p4):
        print(f"Rendered: {p} ({p.stat().st_size} bytes)")


if __name__ == "__main__":
    main()

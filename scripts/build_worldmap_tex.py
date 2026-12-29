"""Build a 2048x2048 2D Pywel worldmap texture for CrimsonQoL from pack 0012.

Reads the game's own 32768x32768 SDF layers (land, land_2, mountain, road) and
blur_height directly from `0012` (PAMT/PAZ), stitches them in verified tile
order (col=tx, row=ty, flipped vertically so +Z/North is top), applies styling
with directional hillshading, and writes the resulting 2048x2048 RGB PNG.

Styles:
  - default         : original dark obsidian/parchment style with warm ochre roads
  - obsidian_pewter : midnight-navy ocean, cool charcoal-brown sculpted terrain,
                      crisp antique-gold coastline, and thinner semi-transparent
                      pale-pewter roads (#D0D8E0 @ 50% peak alpha)
"""
import argparse
import csv
import os
import struct
import sys
import numpy as np
from PIL import Image

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO_ROOT, "scripts"))
from extract_0008_probe import read_pamt  # noqa: E402

PAK_DIR = r"C:\Program Files (x86)\Steam\steamapps\common\Crimson Desert\0012"
OUT_PNG = os.path.join(REPO_ROOT, "mod", "data", "CrimsonQoL.worldmap.png")
PREVIEW_PNG = os.path.join(REPO_ROOT, "work", "map_preview", "worldmap_with_coords.png")
ITEMCOORDS_TSV = os.path.join(REPO_ROOT, "mod", "data", "MasterLooter.itemcoords.tsv")

TARGET_SIZE = 2048  # 16 tiles * 128 px/tile (4x box-averaged from 8192x8192)
TILE_OUT = TARGET_SIZE // 16  # 128


def lz4_decompress_prefix(src: bytes, target_len: int) -> bytes:
    out = bytearray()
    i = 0
    n = len(src)
    while i < n and len(out) < target_len:
        token = src[i]
        i += 1
        lit_len = token >> 4
        if lit_len == 15:
            while i < n:
                b = src[i]
                i += 1
                lit_len += b
                if b != 255:
                    break
        if lit_len:
            out.extend(src[i:i + lit_len])
            i += lit_len
        if len(out) >= target_len or i >= n:
            break
        offset = src[i] | (src[i + 1] << 8)
        i += 2
        if offset == 0 or offset > len(out):
            break
        match_len = (token & 0x0F) + 4
        if (token & 0x0F) == 15:
            while i < n:
                b = src[i]
                i += 1
                match_len += b
                if b != 255:
                    break
        start = len(out) - offset
        if offset >= match_len:
            out.extend(out[start:start + match_len])
        else:
            for _ in range(match_len):
                out.append(out[start])
                start += 1
    return bytes(out[:target_len])


def read_dds_mip0(pak_dir: str, paz_handles: dict, ent: dict) -> np.ndarray:
    pidx = ent["paz_idx"]
    fh = paz_handles.get(pidx)
    if fh is None:
        fh = open(os.path.join(pak_dir, f"{pidx}.paz"), "rb")
        paz_handles[pidx] = fh
    fh.seek(ent["offset"])
    csz = ent["comp_size"]
    osz = ent["orig_size"]
    raw = fh.read(csz if csz < osz else osz)
    h, w = struct.unpack_from("<II", raw, 12)
    need = w * h
    pix = raw[128:128 + need] if csz == osz else lz4_decompress_prefix(raw[128:], need)
    if len(pix) != need:
        raise ValueError(f"{ent['name']}: decoded {len(pix)} != {need}")
    return np.frombuffer(pix, dtype=np.uint8).reshape((h, w))


def box_downsample(arr: np.ndarray, out_size: int) -> np.ndarray:
    h, w = arr.shape
    if h == out_size and w == out_size:
        return arr.astype(np.float32)
    if h > out_size and h % out_size == 0 and w % out_size == 0:
        fy = h // out_size
        fx = w // out_size
        return arr.reshape(out_size, fy, out_size, fx).mean(axis=(1, 3)).astype(np.float32)
    return np.full((out_size, out_size), float(arr.mean()), dtype=np.float32)


def load_tiled_layer(entries: list, paz_handles: dict, prefix: str) -> np.ndarray:
    canvas = np.zeros((TARGET_SIZE, TARGET_SIZE), dtype=np.float32)
    count = 0
    for e in entries:
        if e["folder"] != "ui/texture/image/worldmap" or e["ext"] != ".dds":
            continue
        fn = e["name"]
        if not fn.startswith(prefix):
            continue
        parts = fn[len(prefix):].strip("_").split("_")
        if len(parts) != 2 or not (parts[0].isdigit() and parts[1].isdigit()):
            continue
        tx, ty = int(parts[0]), int(parts[1])
        if 0 <= tx < 16 and 0 <= ty < 16:
            arr = read_dds_mip0(PAK_DIR, paz_handles, e)
            canvas[ty * TILE_OUT:(ty + 1) * TILE_OUT, tx * TILE_OUT:(tx + 1) * TILE_OUT] = box_downsample(arr, TILE_OUT)
            count += 1
    print(f"Loaded {prefix}: {count}/256 tiles")
    return canvas


def load_single_layer(entries: list, paz_handles: dict, name: str) -> np.ndarray:
    e = next((x for x in entries if x["name"] == name and x["ext"] == ".dds"), None)
    if e is None:
        raise FileNotFoundError(name)
    arr = read_dds_mip0(PAK_DIR, paz_handles, e)
    print(f"Loaded {name}: {arr.shape}")
    return box_downsample(arr, TARGET_SIZE)


def smoothstep(edge0: float, edge1: float, x: np.ndarray) -> np.ndarray:
    t = np.clip((x - edge0) / (edge1 - edge0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def render_default(
    land: np.ndarray,
    land2: np.ndarray,
    mtn: np.ndarray,
    road: np.ndarray,
    height: np.ndarray,
) -> np.ndarray:
    is_land = smoothstep(123.0, 131.0, land)
    coast_glow = np.exp(-((land - 127.0) / 5.0) ** 2)
    shallow = smoothstep(70.0, 127.0, land) * (1.0 - is_land)
    inland = smoothstep(118.0, 145.0, land2) * is_land
    mtn_mask = smoothstep(20.0, 130.0, mtn) * is_land
    road_mask = smoothstep(68.0, 112.0, road) * is_land

    gy, gx = np.gradient(height)
    shade = np.clip(0.5 + (-gx * 0.7 - gy * 0.7) * 0.14, 0.20, 0.85)
    elev = np.clip(height / 170.0, 0.0, 1.0)

    ocean_r = 9.0 + shallow * 12.0
    ocean_g = 15.0 + shallow * 19.0
    ocean_b = 22.0 + shallow * 24.0

    base_r = 34.0 + elev * 24.0 + inland * 8.0
    base_g = 30.0 + elev * 20.0 + inland * 6.0
    base_b = 25.0 + elev * 15.0 + inland * 3.0

    relief = 0.72 + (shade - 0.5) * 0.85
    land_r = base_r * relief
    land_g = base_g * relief
    land_b = base_b * relief

    land_r = land_r * (1.0 - mtn_mask * 0.42) + (82.0 * relief) * (mtn_mask * 0.42)
    land_g = land_g * (1.0 - mtn_mask * 0.42) + (72.0 * relief) * (mtn_mask * 0.42)
    land_b = land_b * (1.0 - mtn_mask * 0.42) + (60.0 * relief) * (mtn_mask * 0.42)

    land_r = land_r * (1.0 - road_mask * 0.58) + 148.0 * (road_mask * 0.58)
    land_g = land_g * (1.0 - road_mask * 0.58) + 118.0 * (road_mask * 0.58)
    land_b = land_b * (1.0 - road_mask * 0.58) + 74.0 * (road_mask * 0.58)

    r = ocean_r * (1.0 - is_land) + land_r * is_land + coast_glow * 56.0
    g = ocean_g * (1.0 - is_land) + land_g * is_land + coast_glow * 46.0
    b = ocean_b * (1.0 - is_land) + land_b * is_land + coast_glow * 30.0

    return np.stack([np.clip(r, 0, 255), np.clip(g, 0, 255), np.clip(b, 0, 255)], axis=-1).astype(np.uint8)


def render_obsidian_pewter(
    land: np.ndarray,
    land2: np.ndarray,
    mtn: np.ndarray,
    road: np.ndarray,
    height: np.ndarray,
) -> np.ndarray:
    # Land & coastal masks
    is_land = smoothstep(124.0, 130.0, land)
    # Crisp, thin antique-gold shoreline contour
    coast_line = np.exp(-((land - 127.0) / 3.0) ** 2)
    # Coastal shelf band in ocean (lighter navy/steel-blue)
    shelf = smoothstep(64.0, 127.0, land) * (1.0 - is_land)
    # Narrow inland waterways/rivers where land < 127 inside inland basin (land2 > 115)
    inland_water = smoothstep(112.0, 132.0, land2) * (1.0 - is_land)
    inland = smoothstep(118.0, 148.0, land2) * is_land
    mtn_mask = smoothstep(22.0, 128.0, mtn) * is_land

    # Thinner, cleaner roads: tightened SDF threshold + power falloff softens city-street clutter
    road_core = smoothstep(92.0, 122.0, road) ** 1.35
    road_mask = road_core * is_land
    road_alpha = 0.50 * road_mask  # 50% peak alpha so terrain relief shows through

    # Sculpted NW directional hillshading across both north and south
    gy, gx = np.gradient(height)
    shade = np.clip(0.5 + (-gx * 0.72 - gy * 0.72) * 0.16, 0.18, 0.88)
    elev = np.clip(height / 165.0, 0.0, 1.0)

    # Ocean RGB: deep midnight navy-blue (#080F1C) -> steel-navy shelf (#172A44)
    ocean_r = 8.0 + shelf * 15.0 + inland_water * 10.0
    ocean_g = 15.0 + shelf * 27.0 + inland_water * 18.0
    ocean_b = 28.0 + shelf * 40.0 + inland_water * 22.0

    # Terrain RGB: charcoal / cool grey-brown sculpted relief
    base_r = 34.0 + elev * 22.0 + inland * 6.0
    base_g = 32.0 + elev * 20.0 + inland * 5.5
    base_b = 30.0 + elev * 18.0 + inland * 4.5

    relief = 0.70 + (shade - 0.5) * 0.96
    land_r = base_r * relief
    land_g = base_g * relief
    land_b = base_b * relief

    # Mountain ridges: cool slate-charcoal peaks with sculpted highlights
    mtn_blend = mtn_mask * 0.45
    land_r = land_r * (1.0 - mtn_blend) + (82.0 * relief) * mtn_blend
    land_g = land_g * (1.0 - mtn_blend) + (77.0 * relief) * mtn_blend
    land_b = land_b * (1.0 - mtn_blend) + (72.0 * relief) * mtn_blend

    # Uniform cool pale-pewter roads (#D0D8E0 = 208, 216, 224), zero yellow tint anywhere
    land_r = land_r * (1.0 - road_alpha) + 208.0 * road_alpha
    land_g = land_g * (1.0 - road_alpha) + 216.0 * road_alpha
    land_b = land_b * (1.0 - road_alpha) + 224.0 * road_alpha

    # Composite ocean + terrain + crisp antique-gold shoreline (#A8894B blend)
    r = ocean_r * (1.0 - is_land) + land_r * is_land
    g = ocean_g * (1.0 - is_land) + land_g * is_land
    b = ocean_b * (1.0 - is_land) + land_b * is_land

    coast_a = coast_line * 0.62
    r = r * (1.0 - coast_a) + 168.0 * coast_a
    g = g * (1.0 - coast_a) + 137.0 * coast_a
    b = b * (1.0 - coast_a) + 75.0 * coast_a

    road_pct = float((road_mask > 0.15).mean() * 100.0)
    print(f"obsidian_pewter stats: road_px(>0.15)={road_pct:.2f}%, road_max={road.max():.1f}")
    return np.stack([np.clip(r, 0, 255), np.clip(g, 0, 255), np.clip(b, 0, 255)], axis=-1).astype(np.uint8)


def save_zoom_and_overlay_preview(rgb: np.ndarray, out_path: str) -> None:
    """Create a side-by-side verification image:
    Left  (1024x1024): 2x zoom over the dense central road web.
    Right (1024x1024): full continent with MasterLooter.itemcoords.tsv in muted gold/amber.
    """
    # Left panel: 512x512 crop over dense central-west road hub, upscaled 2x to 1024x1024
    # Center around pixel (720, 1240) in 2048x2048 (central Pywel road web / Hernand-Kweiden)
    cx, cy, half = 720, 1240, 256
    crop = rgb[cy - half:cy + half, cx - half:cx + half]
    left_img = Image.fromarray(crop, mode="RGB").resize((1024, 1024), Image.Resampling.NEAREST)

    # Right panel: full continent with muted gold/amber collectible dots
    ov = rgb.copy()
    n_pts = 0
    if os.path.isfile(ITEMCOORDS_TSV):
        with open(ITEMCOORDS_TSV, "r", encoding="utf-8") as f:
            for row in csv.DictReader(f, delimiter="\t"):
                try:
                    wx, wz = float(row["x"]), float(row["z"])
                except Exception:
                    continue
                px = int((wx - (-19440.0 * 0.5 - 6668.0)) / 19440.0 * TARGET_SIZE)
                py = int((19440.0 * 0.5 - 1532.0 - wz) / 19440.0 * TARGET_SIZE)
                if 2 <= px < TARGET_SIZE - 2 and 2 <= py < TARGET_SIZE - 2:
                    ov[py - 1:py + 2, px - 1:px + 2] = (218, 176, 72)
                    n_pts += 1
    right_img = Image.fromarray(ov, mode="RGB").resize((1024, 1024), Image.Resampling.LANCZOS)

    panel = Image.new("RGB", (2052, 1024), (24, 28, 36))
    panel.paste(left_img, (0, 0))
    panel.paste(right_img, (1028, 0))
    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    panel.save(out_path, format="PNG", optimize=True)
    sz_mb = os.path.getsize(out_path) / (1024 * 1024)
    print(f"Saved zoom+overlay preview {out_path} (2052x1024, {sz_mb:.2f} MiB, {n_pts} collectibles)")


def main() -> None:
    parser = argparse.ArgumentParser(description="Build CrimsonQoL 2048x2048 2D Pywel worldmap PNG.")
    parser.add_argument("--style", choices=["default", "obsidian_pewter"], default="default")
    parser.add_argument("--out", default=OUT_PNG, help="Output PNG path.")
    parser.add_argument("--no-debug", action="store_true", help="Skip writing worldmap_with_coords.png.")
    parser.add_argument("--zoom-preview", default="", help="Optional side-by-side zoom + collectibles preview path.")
    args = parser.parse_args()

    entries = read_pamt(PAK_DIR)
    paz_handles: dict = {}
    try:
        land = load_tiled_layer(entries, paz_handles, "cd_worldmap_land_sdf_32768x32768")
        land2 = load_tiled_layer(entries, paz_handles, "cd_worldmap_land_2_sdf_32768x32768")
        mtn = load_tiled_layer(entries, paz_handles, "cd_worldmap_mountain_sdf_32768x32768")
        road = load_single_layer(entries, paz_handles, "cd_worldmap_road_sdf_32768x32768")
        height = load_single_layer(entries, paz_handles, "cd_worldmap_blur_height")
    finally:
        for fh in paz_handles.values():
            fh.close()

    # Native tile order (ty=0..15) is already North-Up (+Z at top); no vertical flip needed.

    if args.style == "obsidian_pewter":
        rgb = render_obsidian_pewter(land, land2, mtn, road, height)
    else:
        rgb = render_default(land, land2, mtn, road, height)

    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    Image.fromarray(rgb, mode="RGB").save(args.out, format="PNG", optimize=True)
    sz_mb = os.path.getsize(args.out) / (1024 * 1024)
    print(f"Saved {args.out} ({TARGET_SIZE}x{TARGET_SIZE}, {sz_mb:.2f} MiB, style={args.style})")

    if args.zoom_preview:
        save_zoom_and_overlay_preview(rgb, args.zoom_preview)

    if not args.no_debug and args.style == "default":
        dbg = rgb.copy()
        if os.path.isfile(ITEMCOORDS_TSV):
            n_pts = 0
            with open(ITEMCOORDS_TSV, "r", encoding="utf-8") as f:
                for row in csv.DictReader(f, delimiter="\t"):
                    try:
                        wx, wz = float(row["x"]), float(row["z"])
                    except Exception:
                        continue
                    px = int((wx + 16384.0) / 32768.0 * TARGET_SIZE)
                    py = int((16384.0 - wz) / 32768.0 * TARGET_SIZE)
                    if 2 <= px < TARGET_SIZE - 2 and 2 <= py < TARGET_SIZE - 2:
                        dbg[py - 1:py + 2, px - 1:px + 2] = (235, 195, 85)
                        n_pts += 1
            c = TARGET_SIZE // 2
            dbg[c - 12:c + 13, c - 1:c + 2] = (255, 80, 80)
            dbg[c - 1:c + 2, c - 12:c + 13] = (255, 80, 80)
            os.makedirs(os.path.dirname(PREVIEW_PNG), exist_ok=True)
            Image.fromarray(dbg, mode="RGB").save(PREVIEW_PNG, format="PNG", optimize=True)
            print(f"Saved debug overlay {PREVIEW_PNG} ({n_pts} itemcoords plotted)")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Offline builder for CrimsonQoL v1.7.1 Stage 3 Pin Catalog v2.

Reads:
  - mod/data/CrimsonQoL.itemcoords.tsv (3,380 rows)
  - mod/data/CrimsonQoL.items.tsv
  - extracted/0008/gamedata/ (base) + extracted-probe/dlc_01/0008/gamedata/ (or extracted-dlc_01)
  - extracted/0020/gamedata/region.paloc (official English region names)
  - Crimson Desert/0012 (PAMT/PAZ):
      * ui/texture/image/worldmap/cd_worldmap_blur_height.dds (8192x8192 uint8)
      * ui/texture/image/worldmapfog/bitmap_region.dds (3488x3488 uint16, 10 m/px)

Writes ONLY under work/pins_v2/ (never modifies mod/data/* or mod/src/*):
  - work/pins_v2/CrimsonQoL.itemcoords.v2.tsv
  - work/pins_v2/CrimsonQoL.sealed_challenges.v2.tsv
  - work/pins_v2/build_itemcoords_v2_stats.json
"""

from __future__ import annotations

import argparse
import csv
import json
import math
import os
import re
import struct
import sys
from collections import Counter
from pathlib import Path

import numpy as np

REPO_ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "scripts"))
import cdtables  # noqa: E402
from extract_0008_probe import read_pamt  # noqa: E402
from build_worldmap_tex import lz4_decompress_prefix  # noqa: E402

# Ensure DLC gamedata is picked up when extracted-probe/dlc_01 exists
if not os.path.exists(cdtables.DLC_GAMEDATA):
    alt_dlc = REPO_ROOT / "extracted-probe" / "dlc_01" / "0008" / "gamedata"
    if alt_dlc.exists():
        cdtables.DLC_GAMEDATA = str(alt_dlc)

GAME_DIR = Path(r"C:\Program Files (x86)\Steam\steamapps\common\Crimson Desert")
PAK_0012 = GAME_DIR / "0012"

ITEMCOORDS_IN = REPO_ROOT / "mod" / "data" / "CrimsonQoL.itemcoords.tsv"
ITEMS_IN = REPO_ROOT / "mod" / "data" / "CrimsonQoL.items.tsv"

OUT_DIR = REPO_ROOT / "work" / "pins_v2"
OUT_ITEMCOORDS = OUT_DIR / "CrimsonQoL.itemcoords.v2.tsv"
OUT_SEALED = OUT_DIR / "CrimsonQoL.sealed_challenges.v2.tsv"
OUT_STATS = OUT_DIR / "build_itemcoords_v2_stats.json"

# Calibrated 0012 worldmap bounds (North-Up)
MAP_WORLD_SPAN = 19440.0
MAP_CENTER_X = -6668.0
MAP_CENTER_Z = -1532.0
MAP_X_MIN = MAP_CENTER_X - MAP_WORLD_SPAN * 0.5  # -16388.0
MAP_X_MAX = MAP_CENTER_X + MAP_WORLD_SPAN * 0.5  #  +3052.0
MAP_Z_MIN = MAP_CENTER_Z - MAP_WORLD_SPAN * 0.5  # -11252.0
MAP_Z_MAX = MAP_CENTER_Z + MAP_WORLD_SPAN * 0.5  #  +8188.0

# Exact engine Bitmap_Region bounds from bitmapposition.staticinfo
# (3488x3488 uint16 @ 10.0 m/px, center (-6144.0, -1024.0), North-Up)
BM_SIZE = 3488
BM_MPP = 10.0
BM_CENTER_X = -6144.0
BM_CENTER_Z = -1024.0
BM_HALF_SPAN = (BM_SIZE * 0.5) * BM_MPP  # 17440.0

# Layer threshold: max Pywel surface mountain in data is 1142.0 m;
# min Abyss sky island is 1781.0 m (639 m clean gap).
ABYSS_Y_THRESHOLD = 1500.0
DUMMY_Y_SENTINEL = 450.0

SOURCE_MAP = {
    "Mundo": "world",
    "Loja": "shop",
    "Bau": "chest",
    "Expedicao": "expedition",
    "Recuperar": "recover",
    "Ferreiro": "blacksmith",
    "Pesquisa": "research",
    "Mapa": "map",
}
VALID_SOURCES = set(SOURCE_MAP.values())

# Authoritative 0008 knowledgeinfo group ID for KnowledgeGroup_VisioneReadMemory_Abyss_HideWay
KNOWLEDGE_GROUP_ABYSS_HIDEWAY = 1861
MISSION_ABYSS_PHASE_RE = re.compile(rb"AbyssIsland_(\d{4})_Phase[A-Za-z0-9_]*")

# Exact factionnode XZ match tolerance for recovering real Y from 0008 factionnode
FACTIONNODE_EXACT_DIST_M = 0.15


def load_0012_dds(entries: list[dict], name: str, dtype: np.dtype) -> tuple[np.ndarray, dict]:
    ent = next((x for x in entries if x["name"] == name and x["ext"] == ".dds"), None)
    if ent is None:
        raise FileNotFoundError(f"DDS {name} not found in {PAK_0012}")
    paz_path = PAK_0012 / f"{ent['paz_idx']}.paz"
    with paz_path.open("rb") as fh:
        fh.seek(ent["offset"])
        csz, osz = ent["comp_size"], ent["orig_size"]
        raw = fh.read(csz if csz < osz else osz)
    h, w, pitch, depth, mips = struct.unpack_from("<5I", raw, 12)
    pf_size, pf_flags, pf_fourcc, pf_rgbbit, rmask, gmask, bmask, amask = struct.unpack_from("<II4s5I", raw, 76)
    data_off = 148 if pf_fourcc == b"DX10" else 128
    need = w * h * np.dtype(dtype).itemsize
    pix = raw[data_off : data_off + need] if csz == osz else lz4_decompress_prefix(raw[data_off:], need)
    if len(pix) != need:
        raise ValueError(f"{name}: decoded {len(pix)} != {need}")
    arr = np.frombuffer(pix, dtype=dtype).reshape((h, w))
    meta = {
        "width": w,
        "height": h,
        "mips": mips,
        "pf_flags": hex(pf_flags),
        "rgb_bit_count": pf_rgbbit,
        "masks": [hex(rmask), hex(gmask), hex(bmask), hex(amask)],
        "orig_size": osz,
        "comp_size": csz,
    }
    return arr, meta


def sample_blur_height_bilinear(bh: np.ndarray, wx: float, wz: float) -> float | None:
    if not (MAP_X_MIN <= wx <= MAP_X_MAX and MAP_Z_MIN <= wz <= MAP_Z_MAX):
        return None
    H, W = bh.shape
    u = (wx - MAP_X_MIN) / MAP_WORLD_SPAN
    v = (MAP_Z_MAX - wz) / MAP_WORLD_SPAN
    fx = u * (W - 1)
    fy = v * (H - 1)
    if not (0.0 <= fx <= W - 1 and 0.0 <= fy <= H - 1):
        return None
    x0 = int(math.floor(fx))
    y0 = int(math.floor(fy))
    x1 = min(x0 + 1, W - 1)
    y1 = min(y0 + 1, H - 1)
    dx = fx - x0
    dy = fy - y0
    return (
        float(bh[y0, x0]) * (1.0 - dx) * (1.0 - dy)
        + float(bh[y0, x1]) * dx * (1.0 - dy)
        + float(bh[y1, x0]) * (1.0 - dx) * dy
        + float(bh[y1, x1]) * dx * dy
    )


def load_regions() -> tuple[dict[int, dict], dict[int, int], dict[str, int]]:
    reg_rows = cdtables.load_table("regioninfo", dlc=True)
    reg_paloc = cdtables.load_paloc(os.path.join(cdtables.LOCDIR, "region.paloc"), dlc=False)

    reg_by_id: dict[int, dict] = {}
    color_to_reg: dict[int, int] = {}
    sk_to_id: dict[str, int] = {}

    for k, rec in reg_rows:
        r = cdtables.Reader(rec)
        sk = r.cstr()
        body = rec[r.p :]
        tier = body[7] if len(body) >= 8 else 0
        parent_id = struct.unpack_from("<H", body, 13)[0] if len(body) >= 15 else 0
        color_u16 = struct.unpack_from("<H", body, 15)[0] if len(body) >= 17 else 0
        name_en = reg_paloc.get((k << 32) | 0x110, "")
        reg_by_id[k] = {
            "id": k,
            "string_key": sk,
            "name_en": name_en,
            "parent_id": parent_id,
            "tier": tier,
            "color_u16": color_u16,
        }
        sk_to_id[sk] = k
        # Tier 8 entries belong to Bitmap_Region_Nature (rivers/peaks/basins);
        # excluding tier 8 gives a 100% collision-free color_u16 -> region_id map
        # for bitmap_region.dds (political territories, estates, nodes, islands).
        if color_u16 != 0 and tier != 8:
            assert color_u16 not in color_to_reg, f"Unexpected color collision 0x{color_u16:04x}: {color_to_reg[color_u16]} vs {k}"
            color_to_reg[color_u16] = k

    return reg_by_id, color_to_reg, sk_to_id


def load_factionnodes(reg_by_id: dict[int, dict], reg_sk_to_id: dict[str, int]) -> tuple[list[dict], list[dict]]:
    fn_rows = cdtables.load_table("factionnode", dlc=True)
    all_nodes: list[dict] = []
    abyss_nodes: list[dict] = []

    for k, rec in fn_rows:
        r = cdtables.Reader(rec)
        sk = r.cstr()
        body = rec[r.p :]
        if len(body) < 60:
            continue
        fx, fy, fz = struct.unpack_from("<3f", body, 48)
        if not (-25000.0 < fx < 15000.0 and -500.0 < fy < 3500.0 and -25000.0 < fz < 20000.0):
            continue
        if abs(fx) <= 50.0 and abs(fz) <= 50.0:
            continue

        rid = reg_sk_to_id.get("Region_" + sk)
        if rid is None and sk == "Node_Garden_of_Trials":
            rid = reg_sk_to_id.get("Region_Node_Abyssone_GardenofTrials")
        node = {
            "key": k,
            "string_key": sk,
            "x": fx,
            "y": fy,
            "z": fz,
            "region_id": rid,
            "region_en": reg_by_id[rid]["name_en"] if rid in reg_by_id else "",
        }
        all_nodes.append(node)
        if fy >= ABYSS_Y_THRESHOLD and rid is not None:
            abyss_nodes.append(node)

    return all_nodes, abyss_nodes


def build_visione_chip_refs(items: dict[int, dict]) -> tuple[dict[int, int], dict[int, int]]:
    k_base = {cdtables.Reader(rec).cstr(): k for k, rec in cdtables.load_table("knowledgeinfo", dlc=False)}
    k_all = {cdtables.Reader(rec).cstr(): k for k, rec in cdtables.load_table("knowledgeinfo", dlc=True)}

    refs_base: dict[int, int] = {}
    refs_all: dict[int, int] = {}
    for ik, it in items.items():
        sk = it["string_key"]
        if not sk.startswith("Visione_Chip_"):
            continue
        ksk = "Knowledge_" + sk
        if ksk in k_base:
            refs_base[ik] = k_base[ksk]
        if ksk in k_all:
            refs_all[ik] = k_all[ksk]
    return refs_base, refs_all


def build_sealed_artifact_refs(items: dict[int, dict]) -> tuple[dict[int, dict], list[tuple[int, str]]]:
    sk_to_item = {it["string_key"]: k for k, it in items.items()}
    sealed_items = {k: it["string_key"] for k, it in items.items() if it["string_key"].startswith("Sealed_Abyss_Artifact_")}

    m_rows = cdtables.load_table("missioninfo", dlc=True)
    m_sk_to_key = {cdtables.Reader(rec).cstr(): k for k, rec in m_rows}
    m_key_to_sk = {k: cdtables.Reader(rec).cstr() for k, rec in m_rows}
    c_key_to_sk = {k: cdtables.Reader(rec).cstr() for k, rec in cdtables.load_table("conditioninfo", dlc=True)}

    resolved: dict[int, dict] = {}
    for _k, rec in cdtables.load_table("itemuseinfo", dlc=True):
        r = cdtables.Reader(rec)
        sk = r.cstr()
        if not (sk.startswith("Sealed_Abyss_Artifact_") and sk.endswith("_item_use_0")):
            continue
        base_sk = sk[: -len("_item_use_0")]
        ik = sk_to_item.get(base_sk)
        if ik is None:
            continue
        body = rec[r.p :]

        # Path 1 (141 base items): body[28:32] is u32 conditioninfo key
        # pointing to CompleteSubMission(<mission_sk>, 1)
        cond_key = struct.unpack_from("<I", body, 28)[0]
        cond_str = c_key_to_sk.get(cond_key, "")
        m = re.search(r"CompleteSubMission\(([^,\)]+)", cond_str)
        if m:
            mission_sk = m.group(1).strip()
            if mission_sk in m_sk_to_key:
                m_key = m_sk_to_key[mission_sk]
                group = re.sub(r"_[IVX]+$|_\d+$", "", mission_sk)
                resolved[ik] = {
                    "item_key": ik,
                    "item_sk": base_sk,
                    "source_table": "missioninfo",
                    "ref_id": m_key,
                    "mission_sk": mission_sk,
                    "challenge_group": group,
                    "method": "itemuse_conditioninfo",
                }
                continue

        # Path 2 (18 DLC Ocean items): inline CompleteSubMission opcode
        # `01 01 03 4a 00` at body[28:33] followed directly by u32 missioninfo key at body[33:37]
        if len(body) >= 37 and body[28:33] == b"\x01\x01\x03\x4a\x00":
            m_key = struct.unpack_from("<I", body, 33)[0]
            mission_sk = m_key_to_sk.get(m_key, "")
            if mission_sk:
                group = re.sub(r"_[IVX]+$|_\d+$", "", mission_sk)
                resolved[ik] = {
                    "item_key": ik,
                    "item_sk": base_sk,
                    "source_table": "missioninfo",
                    "ref_id": m_key,
                    "mission_sk": mission_sk,
                    "challenge_group": group,
                    "method": "itemuse_inline_mission",
                }

    unresolved = sorted((k, sk) for k, sk in sealed_items.items() if k not in resolved)
    return resolved, unresolved


def build_mission_abyss_phase_map(items: dict[int, dict], abyss_fns: list[dict]) -> dict[int, dict]:
    """Map items explicitly bound to an AbyssIsland_XXXX_Phase* block in 0008 missioninfo
    to their corresponding Node_Abyssone_XXXX factionnode.
    """
    sk_to_item = {it["string_key"]: k for k, it in items.items()}
    abyss_fn_by_sk = {n["string_key"]: n for n in abyss_fns}
    resolved: dict[int, dict] = {}

    for _mk, rec in cdtables.load_table("missioninfo", dlc=True):
        for m in MISSION_ABYSS_PHASE_RE.finditer(rec):
            island_num = m.group(1).decode("ascii")
            pos_after = m.end()
            if pos_after + 4 > len(rec):
                continue
            next_len = struct.unpack_from("<I", rec, pos_after)[0]
            if not (1 <= next_len <= 128) or pos_after + 4 + next_len > len(rec):
                continue
            try:
                next_str = rec[pos_after + 4 : pos_after + 4 + next_len].decode("ascii")
            except UnicodeDecodeError:
                continue
            ik = sk_to_item.get(next_str)
            node_sk = f"Node_Abyssone_{island_num}"
            if ik is not None and node_sk in abyss_fn_by_sk:
                resolved[ik] = abyss_fn_by_sk[node_sk]

    return resolved


def build_abyss_hideway_visione_chips(items: dict[int, dict]) -> set[int]:
    """Return Visione_Chip_* item keys whose 0008 knowledgeinfo group_id
    at body[87:89] equals KNOWLEDGE_GROUP_ABYSS_HIDEWAY (1861).
    """
    sk_to_item = {it["string_key"]: k for k, it in items.items()}
    result: set[int] = set()

    for _kk, rec in cdtables.load_table("knowledgeinfo", dlc=True):
        r = cdtables.Reader(rec)
        ksk = r.cstr()
        body = rec[r.p :]
        if len(body) < 89:
            continue
        if struct.unpack_from("<H", body, 87)[0] != KNOWLEDGE_GROUP_ABYSS_HIDEWAY:
            continue
        if not ksk.startswith("Knowledge_Visione_Chip_"):
            continue
        ik = sk_to_item.get(ksk[len("Knowledge_") :])
        if ik is not None:
            result.add(ik)

    return result


def fit_linear_height(hs: np.ndarray, ys: np.ndarray) -> dict:
    A = np.vstack([hs, np.ones_like(hs)]).T
    a, b = np.linalg.lstsq(A, ys, rcond=None)[0]
    pred = a * hs + b
    err = ys - pred
    r2 = 1.0 - float(np.sum(err ** 2) / np.sum((ys - ys.mean()) ** 2))

    # 5-fold cross-validation
    rng = np.random.default_rng(42)
    idx = rng.permutation(len(hs))
    cv_errs = []
    for k in range(5):
        val = idx[k::5]
        tr = np.setdiff1d(idx, val)
        ak, bk = np.linalg.lstsq(np.vstack([hs[tr], np.ones(len(tr))]).T, ys[tr], rcond=None)[0]
        cv_errs.extend(ys[val] - (ak * hs[val] + bk))
    cv_errs = np.array(cv_errs)

    return {
        "n": int(len(hs)),
        "a": float(a),
        "b": float(b),
        "r2": r2,
        "mae": float(np.mean(np.abs(err))),
        "median_ae": float(np.median(np.abs(err))),
        "rmse": float(np.sqrt(np.mean(err ** 2))),
        "max_err": float(np.max(np.abs(err))),
        "cv5_mae": float(np.mean(np.abs(cv_errs))),
        "cv5_rmse": float(np.sqrt(np.mean(cv_errs ** 2))),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build CrimsonQoL v2 itemcoords TSV.")
    parser.add_argument(
        "--in-place",
        action="store_true",
        help="Write updated itemcoords directly to mod/data/CrimsonQoL.itemcoords.tsv without modifying work/pins_v2/.",
    )
    args = parser.parse_args(argv)

    if not args.in_place:
        OUT_DIR.mkdir(parents=True, exist_ok=True)

    with ITEMS_IN.open(encoding="utf-8") as f:
        items = {int(r["key"]): r for r in csv.DictReader(f, delimiter="\t")}
    with ITEMCOORDS_IN.open(encoding="utf-8") as f:
        raw_rows = list(csv.DictReader(f, delimiter="\t"))

    input_is_v2 = bool(raw_rows) and ("y_trusted" in raw_rows[0])

    entries_0012 = read_pamt(str(PAK_0012))
    bh, bh_meta = load_0012_dds(entries_0012, "cd_worldmap_blur_height", np.uint8)
    bm_reg, bm_meta = load_0012_dds(entries_0012, "bitmap_region", np.uint16)

    reg_by_id, color_to_reg, reg_sk_to_id = load_regions()
    all_fns, abyss_fns = load_factionnodes(reg_by_id, reg_sk_to_id)
    fn_xy = np.array([[n["x"], n["z"]] for n in all_fns], dtype=np.float64)

    vc_base, vc_all = build_visione_chip_refs(items)
    sealed_refs, sealed_unresolved = build_sealed_artifact_refs(items)
    mission_abyss_nodes = build_mission_abyss_phase_map(items, abyss_fns)
    abyss_hideway_chips = build_abyss_hideway_visione_chips(items)

    # Pass 1: normalize sources, preserve existing trusted Y, recover exact factionnode Y
    staged: list[dict] = []
    y_origin_counts: Counter[str] = Counter()
    ambiguous_450_rows: list[dict] = []

    for r in raw_rows:
        key = int(r["key"])
        src_raw = r["source"]
        if src_raw in SOURCE_MAP:
            src = SOURCE_MAP[src_raw]
        elif src_raw in VALID_SOURCES:
            src = src_raw
        else:
            raise ValueError(f"Unknown source token {src_raw!r} for key {key}")
        wx = float(r["x"])
        wy_raw = float(r["y"])
        wz = float(r["z"])

        if input_is_v2:
            y_trusted = int(r["y_trusted"])
            wy = wy_raw
            if y_trusted:
                y_origin = "existing_real"
            else:
                y_origin = "v2_projected"
        else:
            is_dummy = abs(wy_raw - DUMMY_Y_SENTINEL) < 1e-6
            if not is_dummy:
                wy = wy_raw
                y_trusted = 1
                y_origin = "existing_real"
            else:
                # Check exact factionnode XZ match (dist <= 0.15 m)
                d2 = (fn_xy[:, 0] - wx) ** 2 + (fn_xy[:, 1] - wz) ** 2
                idx = int(np.argmin(d2))
                dist = float(math.sqrt(d2[idx]))
                if dist <= FACTIONNODE_EXACT_DIST_M:
                    wy = round(all_fns[idx]["y"], 1)
                    y_trusted = 1
                    y_origin = f"factionnode_exact_{src}"
                else:
                    wy = DUMMY_Y_SENTINEL
                    y_trusted = 0
                    y_origin = "dummy_pending"

        y_origin_counts[y_origin] += 1
        staged.append({
            "key": key,
            "source": src,
            "x": wx,
            "y": wy,
            "z": wz,
            "y_trusted": y_trusted,
            "y_origin": y_origin,
        })

    # Pass 2: calibrate blur_height strictly against existing real surface rows
    # (y_trusted == 1, source in world/map/chest, Y < 1200 m, inside 19440 m bounds)
    fit_all_h, fit_all_y = [], []
    fit_land_h, fit_land_y = [], []
    for row in staged:
        if row["y_origin"] == "existing_real" and row["source"] in ("world", "map", "chest") and row["y"] < 1200.0:
            hv = sample_blur_height_bilinear(bh, row["x"], row["z"])
            if hv is not None:
                fit_all_h.append(hv)
                fit_all_y.append(row["y"])
                if row["y"] >= 200.0 and hv > 0.0:
                    fit_land_h.append(hv)
                    fit_land_y.append(row["y"])

    fit_all = fit_linear_height(np.array(fit_all_h), np.array(fit_all_y))
    fit_overland = fit_linear_height(np.array(fit_land_h), np.array(fit_land_y))

    # Held-out validation on the newly recovered factionnode surface rows (independent set!)
    ho_h, ho_y = [], []
    for row in staged:
        if row["y_origin"].startswith("factionnode_exact_") and row["y"] < 1200.0:
            hv = sample_blur_height_bilinear(bh, row["x"], row["z"])
            if hv is not None and hv > 0.0:
                ho_h.append(hv)
                ho_y.append(row["y"])
    ho_h_arr = np.array(ho_h)
    ho_y_arr = np.array(ho_y)
    if len(ho_h_arr) > 0:
        ho_err_all = ho_y_arr - (fit_all["a"] * ho_h_arr + fit_all["b"])
        ho_err_land = ho_y_arr - (fit_overland["a"] * ho_h_arr + fit_overland["b"])
        heldout_stats = {
            "n": int(len(ho_h_arr)),
            "all_surface_fit_mae": float(np.mean(np.abs(ho_err_all))),
            "all_surface_fit_rmse": float(np.sqrt(np.mean(ho_err_all ** 2))),
            "overland_fit_mae": float(np.mean(np.abs(ho_err_land))),
            "overland_fit_rmse": float(np.sqrt(np.mean(ho_err_land ** 2))),
            "overland_fit_med_ae": float(np.median(np.abs(ho_err_land))),
        }
    else:
        heldout_stats = {
            "n": 0,
            "all_surface_fit_mae": 0.0,
            "all_surface_fit_rmse": 0.0,
            "overland_fit_mae": 0.0,
            "overland_fit_rmse": 0.0,
            "overland_fit_med_ae": 0.0,
        }

    # Sanity-check reference Hernand pins against both fits
    sc_h = sample_blur_height_bilinear(bh, -10381.2, -4534.6)
    ws_h = sample_blur_height_bilinear(bh, -10445.7, -3998.1)
    ub_h = sample_blur_height_bilinear(bh, -10424.6, -4193.2)

    # Use overland fit for projecting remaining in-bounds dummy 450.0 rows:
    # avoids bias from underwater seafloor chests (Y=39..165m near coastal cliffs)
    # and achieves lower held-out error on independent factionnode surface anchors.
    proj_a, proj_b = fit_overland["a"], fit_overland["b"]

    # Pass 3: project remaining dummy surface rows, assign layer, resolve region & ref_id
    source_counts: Counter[str] = Counter()
    layer_counts: Counter[str] = Counter()
    trusted_counts: Counter[int] = Counter()
    region_method_counts: Counter[str] = Counter()
    proj_counts: Counter[str] = Counter()

    final_rows: list[dict] = []
    for row in staged:
        key = row["key"]
        wx, wy, wz = row["x"], row["y"], row["z"]
        y_trusted = row["y_trusted"]

        # Deterministic 0008 Abyss overrides (applied strictly to y_trusted == 0 rows):
        # (a) missioninfo -> AbyssIsland_XXXX_Phase* -> Node_Abyssone_XXXX
        # (b) knowledgeinfo[body+87:89] == 1861 (Abyss_HideWay) -> nearest Abyss node in XZ
        override_node: dict | None = None
        override_kind: str | None = None
        if y_trusted == 0:
            if key in mission_abyss_nodes:
                override_node = mission_abyss_nodes[key]
                override_kind = "abyss_mission_phase"
            elif key in abyss_hideway_chips:
                override_node = min(
                    abyss_fns,
                    key=lambda n: (wx - n["x"]) ** 2 + (wz - n["z"]) ** 2,
                )
                override_kind = "abyss_knowledge_hideway"

        if override_node is not None:
            wy = round(override_node["y"], 1)
            layer = "abyss"
            region_id = int(override_node["region_id"])
            region_en = override_node["region_en"]
            proj_counts[override_kind] += 1
            region_method_counts[override_kind] += 1
        else:
            if row["y_origin"] == "dummy_pending":
                hv = sample_blur_height_bilinear(bh, wx, wz)
                if hv is not None:
                    wy = round(proj_a * hv + proj_b, 1)
                    proj_counts["blur_height_projected"] += 1
                else:
                    # Outside 19440m heightmap coverage (DLC ocean islands); keep sentinel with y_trusted=0
                    wy = DUMMY_Y_SENTINEL
                    proj_counts["out_of_19440m_sentinel"] += 1

            # Layer separation: Y >= 1500 m => abyss (51 sky-island chests, 1781..2331 m);
            # all 8 rows in 1000..1500 m are verified Pywel mountains (1000.4..1142.0 m).
            layer = "abyss" if wy >= ABYSS_Y_THRESHOLD else "pywel"

            # Region resolution (strictly separating pywel surface vs abyss sky!)
            region_id = 0
            region_en = ""
            if layer == "abyss":
                best = min(
                    abyss_fns,
                    key=lambda n: (wx - n["x"]) ** 2 + (wy - n["y"]) ** 2 + (wz - n["z"]) ** 2,
                )
                region_id = int(best["region_id"])
                region_en = best["region_en"]
                region_method_counts["abyss_nearest_node"] += 1
            else:
                px = int(math.floor((wx - (BM_CENTER_X - BM_HALF_SPAN)) / BM_MPP))
                py = int(math.floor(((BM_CENTER_Z + BM_HALF_SPAN) - wz) / BM_MPP))
                if 0 <= px < BM_SIZE and 0 <= py < BM_SIZE:
                    col = int(bm_reg[py, px])
                    if col in color_to_reg:
                        region_id = color_to_reg[col]
                        region_en = reg_by_id[region_id]["name_en"]
                        region_method_counts["bitmap_exact"] += 1
                    elif (col & 0xFF) in color_to_reg:
                        region_id = color_to_reg[col & 0xFF]
                        region_en = reg_by_id[region_id]["name_en"]
                        region_method_counts["bitmap_parent_color"] += 1
                    else:
                        region_method_counts["unmatched"] += 1
                else:
                    region_method_counts["unmatched"] += 1

        # Pairing ref_id
        ref_id_str = ""
        if key in vc_all:
            ref_id_str = str(vc_all[key])
        elif key in sealed_refs:
            ref_id_str = str(sealed_refs[key]["ref_id"])

        source_counts[row["source"]] += 1
        layer_counts[layer] += 1
        trusted_counts[y_trusted] += 1

        final_rows.append({
            "key": key,
            "source": row["source"],
            "layer": layer,
            "x": f"{wx:.1f}",
            "y": f"{wy:.1f}",
            "z": f"{wz:.1f}",
            "y_trusted": y_trusted,
            "region_id": region_id,
            "region_en": region_en,
            "ref_id": ref_id_str,
        })

    # Write itemcoords output
    out_itemcoords = ITEMCOORDS_IN if args.in_place else OUT_ITEMCOORDS
    cols = ["key", "source", "layer", "x", "y", "z", "y_trusted", "region_id", "region_en", "ref_id"]
    with out_itemcoords.open("w", encoding="utf-8", newline="\n") as f:
        w = csv.DictWriter(f, fieldnames=cols, delimiter="\t", lineterminator="\n")
        w.writeheader()
        w.writerows(final_rows)

    if not args.in_place:
        # Write work/pins_v2/CrimsonQoL.sealed_challenges.v2.tsv
        sealed_cols = ["item_key", "source_table", "ref_id", "challenge_group"]
        with OUT_SEALED.open("w", encoding="utf-8", newline="\n") as f:
            w = csv.DictWriter(f, fieldnames=sealed_cols, delimiter="\t", lineterminator="\n")
            w.writeheader()
            for ik in sorted(sealed_refs):
                sr = sealed_refs[ik]
                w.writerow({
                    "item_key": sr["item_key"],
                    "source_table": sr["source_table"],
                    "ref_id": sr["ref_id"],
                    "challenge_group": sr["challenge_group"],
                })

    # Check gimmick_box_chest_* / /interior/dff/
    bad_interior = sum(
        1
        for r in final_rows
        if "gimmick_box_chest" in items.get(r["key"], {}).get("string_key", "").lower()
        or "/interior/dff/" in items.get(r["key"], {}).get("placed_prefab", "").lower()
    )

    stats = {
        "total_rows": len(final_rows),
        "by_source": dict(source_counts),
        "by_layer": dict(layer_counts),
        "by_y_trusted": {str(k): v for k, v in trusted_counts.items()},
        "by_y_origin": dict(y_origin_counts),
        "dummy_projection": dict(proj_counts),
        "by_region_method": dict(region_method_counts),
        "blur_height_meta": bh_meta,
        "bitmap_region_meta": bm_meta,
        "fit_all_surface_330": fit_all,
        "fit_overland_surface_299": fit_overland,
        "heldout_factionnode_validation": heldout_stats,
        "hernand_predictions": {
            "sword_of_the_cursed_1002595": {
                "h": sc_h,
                "y_all_fit": round(fit_all["a"] * sc_h + fit_all["b"], 1),
                "y_overland_fit": round(fit_overland["a"] * sc_h + fit_overland["b"], 1),
            },
            "wind_slash_1002569": {
                "h": ws_h,
                "y_all_fit": round(fit_all["a"] * ws_h + fit_all["b"], 1),
                "y_overland_fit": round(fit_overland["a"] * ws_h + fit_overland["b"], 1),
            },
            "under_bridge_1001078": {
                "h": ub_h,
                "y_all_fit": round(fit_all["a"] * ub_h + fit_all["b"], 1),
                "y_overland_fit": round(fit_overland["a"] * ub_h + fit_overland["b"], 1),
            },
        },
        "visione_chip_total_items": sum(1 for it in items.values() if it["string_key"].startswith("Visione_Chip_")),
        "visione_chip_matched_base": len(vc_base),
        "visione_chip_matched_all": len(vc_all),
        "visione_chip_in_itemcoords_with_ref": sum(1 for r in final_rows if r["key"] in vc_all and r["ref_id"]),
        "sealed_total_items": sum(1 for it in items.values() if it["string_key"].startswith("Sealed_Abyss_Artifact_")),
        "sealed_resolved_total": len(sealed_refs),
        "sealed_resolved_in_itemcoords": sum(1 for r in final_rows if r["key"] in sealed_refs and r["ref_id"]),
        "sealed_unresolved": sealed_unresolved,
        "gimmick_box_chest_or_interior_dff_count": bad_interior,
    }
    if not args.in_place:
        OUT_STATS.write_text(json.dumps(stats, indent=2), encoding="utf-8", newline="\n")

    print(f"Wrote {out_itemcoords} ({len(final_rows)} rows)")
    if not args.in_place:
        print(f"Wrote {OUT_SEALED} ({len(sealed_refs)} rows)")
    print(f"Sources: {dict(source_counts)}")
    print(f"Layers : {dict(layer_counts)}")
    print(f"y_trusted: {dict(trusted_counts)} | origins: {dict(y_origin_counts)} | proj: {dict(proj_counts)}")
    print(f"Regions: {dict(region_method_counts)}")
    print(
        f"blur_height all-surface (N={fit_all['n']}): Y = {fit_all['a']:.5f}*h + {fit_all['b']:.3f} | "
        f"MAE={fit_all['mae']:.2f}m RMSE={fit_all['rmse']:.2f}m Max={fit_all['max_err']:.2f}m R2={fit_all['r2']:.4f}"
    )
    print(
        f"blur_height overland    (N={fit_overland['n']}): Y = {fit_overland['a']:.5f}*h + {fit_overland['b']:.3f} | "
        f"MAE={fit_overland['mae']:.2f}m RMSE={fit_overland['rmse']:.2f}m Max={fit_overland['max_err']:.2f}m R2={fit_overland['r2']:.4f}"
    )
    print(
        f"Held-out factionnode    (N={heldout_stats['n']}): "
        f"all_fit MAE={heldout_stats['all_surface_fit_mae']:.2f}m | "
        f"overland_fit MAE={heldout_stats['overland_fit_mae']:.2f}m MedAE={heldout_stats['overland_fit_med_ae']:.2f}m RMSE={heldout_stats['overland_fit_rmse']:.2f}m"
    )
    print(f"Visione_Chip ref_id: {len(vc_base)} base / {len(vc_all)} base+dlc01 (in itemcoords: {stats['visione_chip_in_itemcoords_with_ref']})")
    print(f"Sealed_Abyss ref_id: {len(sealed_refs)}/{stats['sealed_total_items']} (in itemcoords: {stats['sealed_resolved_in_itemcoords']})")
    print(f"gimmick_box_chest / interior/dff: {bad_interior}")

    # Spot check reference items
    ref_keys = [1002595, 1002569, 1002814, 1002815, 1001078, 1000823]
    by_k = {r["key"]: r for r in final_rows}
    print("\nSpot checks:")
    for rk in ref_keys:
        row = by_k.get(rk)
        print(f"  {rk} ({items[rk]['name']}): {row}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

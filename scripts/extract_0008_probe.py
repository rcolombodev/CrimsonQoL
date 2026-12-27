"""Read-only 0008/0020/0030 PAZ/PAMT LZ4 probe extractor and dlc_01 table auditor.

Does NOT touch extracted/ or any shipped TSV. Writes decoded .staticinfoheader/.staticinfobody
files to --out (default: <repo>/extracted-probe, gitignored via extracted-*/).
"""
import argparse
import collections
import csv
import os
import re
import struct
import sys

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO_ROOT, "scripts"))
import cdtables  # noqa: E402

DEFAULT_STEAM = r"C:\Program Files (x86)\Steam\steamapps\common\Crimson Desert"
DEFAULT_OUT = os.path.join(REPO_ROOT, "extracted-probe")


# ----------------------------------------------------------------------------- LZ4 block decoder
try:
    import lz4.block as _lz4_block  # type: ignore

    def lz4_decompress_block(src: bytes, orig_size: int) -> bytes:
        return _lz4_block.decompress(src, uncompressed_size=orig_size)

    LZ4_BACKEND = "lz4.block"
except ImportError:
    def lz4_decompress_block(src: bytes, orig_size: int) -> bytes:
        """Pure-Python raw LZ4 block decoder."""
        out = bytearray()
        i = 0
        n = len(src)
        while i < n:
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
                end = i + lit_len
                if end > n:
                    raise ValueError(f"LZ4 literal overflow: {end} > {n}")
                out.extend(src[i:end])
                i = end
            if i >= n:
                break
            if i + 2 > n:
                raise ValueError("LZ4 truncated offset")
            offset = src[i] | (src[i + 1] << 8)
            i += 2
            if offset == 0 or offset > len(out):
                raise ValueError(f"LZ4 bad offset {offset} (out={len(out)})")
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
                # Overlapping copy: replicate pattern chunk-by-chunk
                for _ in range(match_len):
                    out.append(out[start])
                    start += 1
        if len(out) != orig_size:
            raise ValueError(f"LZ4 size mismatch: got {len(out)}, expected {orig_size}")
        return bytes(out)

    LZ4_BACKEND = "pure-python"


# ----------------------------------------------------------------------------- PAMT/PAZ reader
def decode_trie(buf: bytes) -> dict[int, str]:
    out: dict[int, str] = {}
    i = 0
    n = len(buf)
    while i < n:
        start = i
        delta = 0
        shift = 0
        while True:
            b = buf[i]
            i += 1
            delta |= (b & 0x7F) << shift
            if not (b & 0x80):
                break
            shift += 7
        slen = buf[i]
        i += 1
        prefix = out[start - delta] if delta else ""
        s = prefix + buf[i:i + slen].decode("utf-8", "replace")
        i += slen
        out[start] = s
    return out


def read_pamt(pak_dir: str) -> list[dict]:
    pamt_path = os.path.join(pak_dir, "0.pamt")
    d = open(pamt_path, "rb").read()
    paz_cnt = struct.unpack_from("<I", d, 4)[0]
    off = 16 + paz_cnt * 12 - 4
    ft_sz, = struct.unpack_from("<I", d, off); off += 4; ft = d[off:off + ft_sz]; off += ft_sz
    nt_sz, = struct.unpack_from("<I", d, off); off += 4; nt = d[off:off + nt_sz]; off += nt_sz
    fr_cnt, = struct.unpack_from("<I", d, off); off += 4; fr = d[off:off + fr_cnt * 16]; off += fr_cnt * 16
    fl_cnt, = struct.unpack_from("<I", d, off); off += 4; fl = d[off:off + fl_cnt * 20]; off += fl_cnt * 20
    et_sz, = struct.unpack_from("<I", d, off); off += 4; et = d[off:off + et_sz]
    exts = [e.decode("ascii", "replace") for e in et.split(b"\x00")]

    fnames = decode_trie(ft)
    nnames = decode_trie(nt)
    entries = []
    for fi in range(fr_cnt):
        fto, first, cnt = struct.unpack_from("<III", fr, fi * 16 + 4)
        folder = fnames[fto]
        for j in range(cnt):
            nto, poff, csz, osz, pidx, unk, ctype, eidx = struct.unpack_from(
                "<IIIIBBBB", fl, (first + j) * 20
            )
            ext = exts[eidx] if eidx < len(exts) else ""
            entries.append({
                "folder": folder,
                "name": nnames[nto],
                "ext": ext,
                "offset": poff,
                "comp_size": csz,
                "orig_size": osz,
                "paz_idx": pidx,
                "comp_type": ctype,
            })
    return entries


def read_paz_entry(pak_dir: str, paz_handles: dict[int, object], ent: dict) -> bytes:
    pidx = ent["paz_idx"]
    fh = paz_handles.get(pidx)
    if fh is None:
        fh = open(os.path.join(pak_dir, f"{pidx}.paz"), "rb")
        paz_handles[pidx] = fh
    fh.seek(ent["offset"])
    ct = ent["comp_type"]
    csz = ent["comp_size"]
    osz = ent["orig_size"]
    if ct in (0, 1, 48):
        raw = fh.read(osz)
        if len(raw) != osz:
            raise ValueError(f"short raw read: {len(raw)} != {osz}")
        return raw
    if ct in (2, 50):
        comp = fh.read(csz)
        if len(comp) != csz:
            raise ValueError(f"short comp read: {len(comp)} != {csz}")
        # Check if 4-byte orig-size prefix or pure raw LZ4 block
        try:
            return lz4_decompress_block(comp, osz)
        except Exception as e1:
            if len(comp) >= 4 and struct.unpack_from("<I", comp, 0)[0] == osz:
                return lz4_decompress_block(comp[4:], osz)
            raise e1
    raise ValueError(f"unsupported compType={ct}")


def extract_staticinfo(pak_dir: str, out_gamedata: str, label: str) -> dict:
    os.makedirs(out_gamedata, exist_ok=True)
    entries = read_pamt(pak_dir)
    target_exts = {".staticinfoheader", ".staticinfobody"}
    targets = [e for e in entries if e["ext"].lower() in target_exts]
    paz_handles: dict[int, object] = {}
    stats = collections.Counter()
    failures = []
    try:
        for ent in targets:
            ct = ent["comp_type"]
            stats[f"compType_{ct}"] += 1
            try:
                data = read_paz_entry(pak_dir, paz_handles, ent)
                if len(data) != ent["orig_size"]:
                    raise ValueError(f"len {len(data)} != orig {ent['orig_size']}")
                out_name = ent["name"] + ent["ext"]
                with open(os.path.join(out_gamedata, out_name), "wb") as wf:
                    wf.write(data)
                stats["ok"] += 1
            except Exception as ex:
                stats["fail"] += 1
                failures.append((ent["folder"] + "/" + ent["name"] + ent["ext"], ct, ent["comp_size"], ent["orig_size"], str(ex)))
    finally:
        for fh in paz_handles.values():
            fh.close()
    print(f"[1] {label}: matched={len(targets)} ok={stats['ok']} fail={stats['fail']} "
          f"compTypes={ {k: v for k, v in sorted(stats.items()) if k.startswith('compType_')} }")
    for f in failures[:10]:
        print("    FAIL:", f)
    return {"matched": len(targets), "ok": stats["ok"], "fail": stats["fail"], "failures": failures}


def load_paloc_from_pak(pak_dir: str, target_stem: str) -> dict[int, str]:
    """Read a .paloc (e.g. 'item' or 'item.dlc_01') directly from a pak dir."""
    if not os.path.exists(os.path.join(pak_dir, "0.pamt")):
        return {}
    entries = read_pamt(pak_dir)
    paz_handles: dict[int, object] = {}
    out: dict[int, str] = {}
    try:
        for ent in entries:
            if ent["ext"].lower() != ".paloc":
                continue
            if ent["name"].lower() != target_stem.lower():
                continue
            d = read_paz_entry(pak_dir, paz_handles, ent)
            cnt = struct.unpack_from("<I", d, len(d) - 4)[0]
            off = 0
            for _ in range(cnt):
                off += 8
                kl, = struct.unpack_from("<I", d, off); off += 4
                key = d[off:off + kl].decode("utf-8", "replace"); off += kl
                vl, = struct.unpack_from("<I", d, off); off += 4
                val = d[off:off + vl].decode("utf-8", "replace"); off += vl
                out[int(key)] = val
    finally:
        for fh in paz_handles.values():
            fh.close()
    return out


# ----------------------------------------------------------------------------- Audit guards mirror
def auditguard_reason(prefab_path: str) -> str | None:
    """Mirror mod/src/loot/auditguards.h prefab matchers."""
    s = prefab_path.lower()
    if "poop_spawn" in s or "domestic_insect_mercenary_spawner_01" in s:
        return "IsExcludedSpawnerPrefab"
    if "/99_develop/" in s and "spawner" in s:
        return "IsExcludedSpawnerPrefab(99_develop)"
    for tok in (
        "fall_pillar", "shadowtemplepipe", "pointcontrol_",
        "gimmick_dungeon_break_floor", "gimmick_hanglamp_",
        "gimmick_basecamp_warehouse_box", "gimmick_insectstorage_0001_cover",
        "gimmick_jail_metal_spawn_", "gimmick_breakable_in_dpf_hanger_",
    ):
        if tok in s:
            return f"IsExcludedMechanismPrefab({tok})"
    for tok in ("equip_openclose", "reeddevil"):
        if tok in s:
            return f"IsHandOnlyQuestLockPrefab({tok})"
    for tok in (
        "gimmick_sack_02", "gimmick_enhanced_gunpowdersack_",
        "gimmick_breakable_baggage_", "gimmick_breakable_trollbag_",
        "gimmick_in_dpfo_bag_", "gimmick_item_collectbundle_",
        "gimmick_item_trade_flour_01",
    ):
        if tok in s:
            return f"IsExcludedNonLootPropPrefab({tok})"
    if "recipe" not in s:
        for tok in (
            "lamp_brazier_", "lamp_firepot_", "lamp_dungeon_firepot_",
            "dpf_bigbazier_", "bigbrazier", "firebowl", "fire_bowl",
            "gimmick_brazier", "_brazier_",
        ):
            if tok in s:
                return f"IsExcludedOutdoorBrazierPrefab({tok})"
    for tok in ("levelactionpoint", "cd_basecamp_desk_", "_house_module_", "gimmick_cdfx_housing_"):
        if tok in s:
            return f"IsUntypedSceneryFixture({tok})"
    # Also note equip unsafe tokens if under /00_common/equip/
    if "/00_common/equip/" in s:
        for tok in (
            "_stand", "_rack", "displaystand", "weaponstand",
            "armorstand", "armourstand", "pedestal",
            "gimmick_equip_gimmick_", "gimmick_equip_rocket_",
        ):
            if tok in s:
                return f"IsSafeUnwornEquipPickup:unsafe({tok})"
    return None


def prefab_key(path: str) -> str:
    p = path.replace("\\", "/").lower()
    base = p.rsplit("/", 1)[-1]
    if base.endswith(".prefab"):
        base = base[:-len(".prefab")]
    return base


def extract_ascii_strings(rec: bytes) -> list[str]:
    return [m.decode("ascii", "ignore") for m in re.findall(rb"[ -~]{4,}", rec)]


GIMMICK_MARKERS = (0x01000000, 0xFFFF0000)


def load_make_nodes_markers() -> set[int]:
    """Read exact MARKERS tuple from scripts/make_nodes_tsv.py."""
    p = os.path.join(REPO_ROOT, "scripts", "make_nodes_tsv.py")
    txt = open(p, "r", encoding="utf-8").read()
    m = re.search(r"MARKERS\s*=\s*[\(\{]([^\)\}]+)[\)\}]", txt)
    if not m:
        return set(GIMMICK_MARKERS)
    vals = set()
    for tok in re.findall(r"0x[0-9a-fA-F]+|\d+", m.group(1)):
        vals.add(int(tok, 0))
    return vals


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--steam", default=DEFAULT_STEAM)
    ap.add_argument("--out", default=DEFAULT_OUT)
    args = ap.parse_args()

    base_0008 = os.path.join(args.steam, "0008")
    dlc_0008 = os.path.join(args.steam, "dlc", "dlc_01", "0008")
    base_gd = os.path.join(args.out, "0008", "gamedata")
    dlc_gd = os.path.join(args.out, "dlc_01", "0008", "gamedata")

    print(f"=== 0008 LZ4 Probe Extractor (LZ4 backend: {LZ4_BACKEND}) ===")
    print(f"Steam: {args.steam}")
    print(f"Temp output: {args.out}")

    # 1. Extract & validate all .staticinfoheader / .staticinfobody
    r_base = extract_staticinfo(base_0008, base_gd, "base 0008")
    r_dlc = extract_staticinfo(dlc_0008, dlc_gd, "dlc_01 0008")
    if r_base["fail"] or r_dlc["fail"]:
        print("ERROR: extraction failures detected!")
        return 1

    # Load Dec 5 extracted EN (0020) and PT-BR (0030) item.paloc (read-only, optional)
    en_paloc_path = os.path.join(REPO_ROOT, "extracted", "0020", "gamedata", "item.paloc")
    pt_paloc_path = os.path.join(REPO_ROOT, "extracted", "0030", "gamedata", "item.paloc")
    en_paloc = cdtables._load_paloc(en_paloc_path) if os.path.exists(en_paloc_path) else {}
    pt_paloc = cdtables._load_paloc(pt_paloc_path) if os.path.exists(pt_paloc_path) else {}
    print(f"[paloc] EN item strings={len(en_paloc)}, PT-BR item strings={len(pt_paloc)}")

    # Patch page_data locally for current Steam build (+2 bytes over 1.0.0.3732's 1 byte = 3 bytes)
    def _page_data_live(r, v3732=False):
        p = dict(left=r.cstr(), right=r.cstr(), left_knowledge=r.u32(), right_knowledge=r.u32())
        if v3732:
            p["extra_3b"] = r.d[r.p:r.p + 3].hex()
            r.p += 3
        return p
    cdtables.page_data = _page_data_live

    # Parse iteminfo from base and dlc_01 using live layout (v3663=True, v3732=True + 3b page_data)
    base_item_rows = cdtables._load_table("iteminfo", base_gd, "iteminfo")
    dlc_item_rows = cdtables._load_table("iteminfo.dlc_01", dlc_gd, "iteminfo")
    base_items: dict[int, dict] = {}
    base_parse_err = []
    for k, rec in base_item_rows:
        try:
            it, rdr = cdtables.parse_item(rec, v3663=True, v3732=True)
            if rdr.p != len(rec):
                base_parse_err.append((k, it.get("string_key", ""), f"end {rdr.p} != len {len(rec)}"))
            base_items[k] = it
        except Exception as ex:
            base_parse_err.append((k, cdtables.Reader(rec).cstr(), str(ex)))
    dlc_items: dict[int, dict] = {}
    dlc_parse_err = []
    for k, rec in dlc_item_rows:
        try:
            it, rdr = cdtables.parse_item(rec, v3663=True, v3732=True)
            if rdr.p != len(rec):
                dlc_parse_err.append((k, it.get("string_key", ""), f"end {rdr.p} != len {len(rec)}"))
            dlc_items[k] = it
        except Exception as ex:
            dlc_parse_err.append((k, cdtables.Reader(rec).cstr(), str(ex)))
    print(f"[iteminfo] base rows={len(base_item_rows)} (ok={len(base_items)}, err={len(base_parse_err)}), "
          f"dlc_01 rows={len(dlc_item_rows)} (ok={len(dlc_items)}, err={len(dlc_parse_err)})")
    for e in base_parse_err[:5]:
        print("  base_parse_err:", e)
    for e in dlc_parse_err[:5]:
        print("  dlc_parse_err:", e)

    # Load itemgroupinfo string keys (base + dlc_01) so group IDs are human-readable
    ig_map: dict[int, str] = {}
    for gname, gdir in (("itemgroupinfo", base_gd), ("itemgroupinfo.dlc_01", dlc_gd)):
        if os.path.exists(os.path.join(gdir, gname + ".staticinfoheader")):
            for gk, grec in cdtables._load_table(gname, gdir, "itemgroupinfo"):
                ig_map[gk] = cdtables.Reader(grec).cstr()

    # Also read raw 3840 header entries for base iteminfo to inspect rows 4212, 4213, 4215, 4216, 5548
    base_h = open(os.path.join(base_gd, "iteminfo.staticinfoheader"), "rb").read()
    base_b = open(os.path.join(base_gd, "iteminfo.staticinfobody"), "rb").read()
    hdr_3840 = None
    for w in (2, 4, 1):
        hdr_3840 = cdtables._header_3840(base_h, w, int.from_bytes(base_h[:w], "little"), base_b)
        if hdr_3840 is not None:
            break
    row_idx_map = cdtables.table_row_index("iteminfo", base_gd) or {}
    by_row_idx = {ridx: k for k, ridx in row_idx_map.items()}

    # Helper to format item with full key fields/groups/icons/flags
    def fmt_item(k: int, it: dict | None, src: str) -> str:
        en_name = en_paloc.get((k << 32) | 0x70, "")
        pt_name = pt_paloc.get((k << 32) | 0x70, "")
        en_desc = en_paloc.get((k << 32) | 0x71, "")
        pt_desc = pt_paloc.get((k << 32) | 0x71, "")
        if it is None:
            return f"key={k} ({src}) NOT_PARSED en={en_name!r} pt={pt_name!r}"
        skey = it.get("string_key", "")
        groups_raw = it.get("item_group_info_list") or []
        groups_named = [f"{g}:{ig_map.get(g, '?')}" for g in groups_raw]
        icons = [ic.get("icon_path", "") for ic in it.get("item_icon_list", []) if isinstance(ic, dict) and ic.get("icon_path")]
        prefabs = [pf.get("prefab_path", "") for pf in it.get("prefab_data_list", []) if isinstance(pf, dict) and pf.get("prefab_path")]
        # Key summary fields
        keep = [
            "item_type", "item_classify", "grade", "max_stack_count", "stack_count",
            "is_important_item", "lost_item_recovery_type", "is_discardable", "is_sellable",
            "is_tradeable", "is_quest_item", "filter_type", "item_memo", "weight",
            "price_list", "item_tag_list", "gimmick_tag_list", "item_use_info_list",
            "push_inventory_types",
        ]
        summary = {fk: it[fk] for fk in keep if fk in it and it[fk] not in (0, "", False, None, [], [0]*12)}
        # Include any other nonzero scalar/flag fields so nothing is missed
        other_flags = {fk: fv for fk, fv in it.items()
                       if fk.startswith(("is_", "can_", "enable_", "disable_", "use_", "item_"))
                       and fk not in summary and fk not in ("item_name", "item_desc", "item_desc2", "item_group_info_list", "item_icon_list")
                       and fv not in (0, "", False, None, [])}
        return (f"key={k} [{src}] skey={skey!r}\n"
                f"    EN={en_name!r} | PT-BR={pt_name!r}\n"
                f"    desc_EN={en_desc[:100]!r} | desc_PT={pt_desc[:100]!r}\n"
                f"    icons={icons}\n"
                f"    prefabs={prefabs}\n"
                f"    groups={groups_named}\n"
                f"    summary={summary}\n"
                f"    flags={other_flags}")

    # ------------------------------------------------------------------------- [2] 6 [discover] items & unreadable rows
    dlc_row_idx_map = cdtables.table_row_index("iteminfo.dlc_01", dlc_gd) or {}
    print("\n=== [2] 6 [discover] items (base rows 1170-1174 -> 1007082-1007086, and 1007081 SmuggleBox) ===")
    for k in (1007082, 1007083, 1007084, 1007085, 1007086, 1007081):
        if k in base_items:
            print(fmt_item(k, base_items[k], f"base row={row_idx_map.get(k)}, in_dlc={k in dlc_items}"))
        elif k in dlc_items:
            print(fmt_item(k, dlc_items[k], f"dlc_01 dlc_row={dlc_row_idx_map.get(k)}"))
        else:
            print(fmt_item(k, None, "MISSING"))

    print("\n=== [2b] Unreadable rows (4212, 4213, 4215, 4216, 5548) ===")
    print(f"base iteminfo hdr_3840 count={len(hdr_3840) if hdr_3840 else None}, max_row_idx={max(by_row_idx) if by_row_idx else None}")
    for r in (4212, 4213, 4215, 4216, 5548):
        k_by_ridx = by_row_idx.get(r)
        hdr_pos_info = None
        if hdr_3840 and r < len(hdr_3840):
            hk, hoff, hsz, hsk, hks = hdr_3840[r]
            hdr_pos_info = (hk, hsk.decode("utf-8", "replace"), hsz, row_idx_map.get(hk))
        if k_by_ridx is not None:
            it = base_items.get(k_by_ridx)
            skey = it.get("string_key", "") if it else "?"
            en = en_paloc.get((k_by_ridx << 32) | 0x70, "")
            pt = pt_paloc.get((k_by_ridx << 32) | 0x70, "")
            print(f"  row_idx={r}: key={k_by_ridx} skey={skey!r} en={en!r} pt={pt!r} (hdr_at_pos={hdr_pos_info})")
        else:
            print(f"  row_idx={r}: NO_ROW_WITH_THIS_INDEX (gap in u32 row_index!) hdr_at_pos={hdr_pos_info}")

    # Check if there are any gaps in row_idx_map or empty string_keys
    empty_skeys = [(k, row_idx_map.get(k)) for k, it in base_items.items() if not it.get("string_key")]
    print(f"  base items with empty string_key: {len(empty_skeys)} {empty_skeys[:10]}")
    if by_row_idx:
        all_r = set(by_row_idx.keys())
        max_r = max(all_r)
        gaps = sorted(set(range(max_r + 1)) - all_r)
        print(f"  u32 row_index range 0..{max_r}: total={len(all_r)}, gaps={len(gaps)}, sample_gaps={gaps[:20]}")

    # ------------------------------------------------------------------------- [3] 18 DLC Abyss Blueprints in knowledgeinfo
    print("\n=== [3] Verify ALL 18 DLC Abyss Blueprints (1006090-1006107) in knowledgeinfo ===")
    base_k_rows = cdtables._load_table("knowledgeinfo", base_gd, "knowledgeinfo")
    dlc_k_rows = cdtables._load_table("knowledgeinfo.dlc_01", dlc_gd, "knowledgeinfo")
    k_base = {k: cdtables.Reader(rec).cstr() for k, rec in base_k_rows}
    k_dlc = {k: cdtables.Reader(rec).cstr() for k, rec in dlc_k_rows}
    k_all = dict(k_base)
    k_all.update(k_dlc)
    print(f"knowledgeinfo: base={len(k_base)}, dlc_01={len(k_dlc)}, dlc_only={len(set(k_dlc) - set(k_base))}")

    mismatches = 0
    for ik in range(1006090, 1006108):
        it = dlc_items.get(ik) or base_items.get(ik)
        if not it:
            print(f"  {ik}: MISSING from iteminfo!")
            mismatches += 1
            continue
        skey = it.get("string_key", "")
        rws = [int(ins.get("reward_knowledge_info", 0)) for ins in it.get("inspect_data_list", []) if int(ins.get("reward_knowledge_info", 0))]
        if not rws:
            # Also scan all Knowledge_Recipe_* in k_dlc for substring match
            cands = [(kk, ks) for kk, ks in k_dlc.items() if skey.lower() in ks.lower()]
            print(f"  {ik} {skey}: NO reward_knowledge_info in inspect_data_list! dlc_cands={cands}")
            mismatches += 1
            continue
        for rk in rws:
            ks = k_all.get(rk)
            src = "dlc_01" if rk in k_dlc else ("base" if rk in k_base else "MISSING")
            resolved = ks[10:] if (ks and ks.startswith("Knowledge_Recipe_")) else None
            exact = (resolved == skey)
            status = "OK" if exact else "MISMATCH"
            if not exact:
                mismatches += 1
            print(f"  {ik} item_skey={skey} -> rk={rk} [{src}] know_skey={ks!r} -> resolved={resolved!r} [{status}]")
    print(f"  Total mismatches across 18 blueprints: {mismatches}")

    # ------------------------------------------------------------------------- [4] Scan dlc_01/0008/gimmickinfo
    print("\n=== [4] Scan dlc_01/0008/gimmickinfo for gaps ===")
    base_g_rows = cdtables._load_table("gimmickinfo", base_gd, "gimmickinfo")
    dlc_g_rows = cdtables._load_table("gimmickinfo.dlc_01", dlc_gd, "gimmickinfo")
    base_g_keys = {k for k, _ in base_g_rows}
    dlc_only_g = [(k, rec) for k, rec in dlc_g_rows if k not in base_g_keys]
    print(f"gimmickinfo: base={len(base_g_rows)}, dlc_01={len(dlc_g_rows)}, dlc_only_rows={len(dlc_only_g)}")

    # Load MasterLooter.nodes.tsv
    nodes_tsv = os.path.join(REPO_ROOT, "mod", "data", "MasterLooter.nodes.tsv")
    nodes_map: dict[str, dict] = {}
    with open(nodes_tsv, "r", encoding="utf-8") as f:
        for row in csv.DictReader(f, delimiter="\t"):
            nodes_map[row["prefab"].lower()] = row

    # Load MasterLooter.items.tsv
    items_tsv = os.path.join(REPO_ROOT, "mod", "data", "MasterLooter.items.tsv")
    tsv_items: dict[int, dict] = {}
    with open(items_tsv, "r", encoding="utf-8") as f:
        for row in csv.DictReader(f, delimiter="\t"):
            tsv_items[int(row["key"])] = row

    all_item_keys = set(base_items) | set(dlc_items) | set(tsv_items)
    markers = load_make_nodes_markers()

    def yield_cands_exact(rec: bytes) -> list[int]:
        out = []
        for off in range(4, len(rec) - 3):
            v = struct.unpack_from("<I", rec, off)[0]
            if v not in all_item_keys:
                continue
            if struct.unpack_from("<I", rec, off - 4)[0] not in markers:
                continue
            if v not in out:
                out.append(v)
        return out

    # Also build base prefab set
    base_prefabs = set()
    for _, rec in base_g_rows:
        for s in extract_ascii_strings(rec):
            i = s.lower().find(".prefab")
            if i >= 0:
                base_prefabs.add(prefab_key(s[:i + 7]))
                break

    pat_tokens = (
        "sack", "bag", "basket", "cereal", "flour", "grain",
        "brazier", "hearth", "insect", "chest", "spawner", "cover",
        "storage", "refrigerator", "stand", "rack",
        # explosive / breakable
        "gunpowder", "powder", "bomb", "explos", "dynamite", "breakable",
    )

    # Aggregate DLC-only gimmick rows by prefab_key (keep row keys too)
    dlc_by_prefab: dict[str, dict] = {}
    no_prefab_cnt = 0
    for gk, rec in dlc_only_g:
        ss = extract_ascii_strings(rec)
        # First string is gimmick string_key
        gskey = cdtables.Reader(rec).cstr()
        path = next((s[:s.lower().find(".prefab") + 7] for s in ss if ".prefab" in s.lower()), "")
        if not path:
            no_prefab_cnt += 1
            continue
        pkey = prefab_key(path)
        tags = sorted({s for s in ss if s.startswith(("collect", "catch"))})
        is_break = any(s in ("SelfForceBreakImpulse", "BreakProjectileKey") for s in ss)
        is_explosive = any(t in (pkey + " " + gskey.lower() + " " + path.lower()) for t in ("gunpowder", "powder", "bomb", "explos", "dynamite"))
        yields = yield_cands_exact(rec)

        entry = dlc_by_prefab.get(pkey)
        if entry is None:
            dlc_by_prefab[pkey] = {
                "prefab_key": pkey,
                "path": path,
                "gkeys": [gk],
                "gskeys": [gskey],
                "tags": set(tags),
                "breaks": is_break,
                "explosive": is_explosive,
                "yields": list(yields),
                "in_base_prefab": pkey in base_prefabs,
            }
        else:
            entry["gkeys"].append(gk)
            if gskey not in entry["gskeys"]:
                entry["gskeys"].append(gskey)
            entry["tags"].update(tags)
            entry["breaks"] |= is_break
            entry["explosive"] |= is_explosive
            for y in yields:
                if y not in entry["yields"]:
                    entry["yields"].append(y)

    matched_dlc_only = []
    handled_by_nodes = 0
    handled_by_guard = 0
    unhandled = []
    for pkey, e in sorted(dlc_by_prefab.items()):
        if e["in_base_prefab"]:
            continue  # prefab already exists in base
        hay = (pkey + " " + e["path"] + " " + " ".join(e["gskeys"])).lower()
        pat_hit = [t for t in pat_tokens if t in hay]
        empty_break = e["breaks"] and not e["yields"]
        if not (pat_hit or empty_break or e["explosive"]):
            continue
        matched_dlc_only.append(e)
        node_row = nodes_map.get(pkey)
        guard = auditguard_reason(e["path"])
        if node_row:
            handled_by_nodes += 1
        elif guard:
            handled_by_guard += 1
        else:
            unhandled.append((e, pat_hit))

    print(f"DLC-only gimmick prefabs (unique, not in base): {sum(1 for e in dlc_by_prefab.values() if not e['in_base_prefab'])} "
          f"(rows w/o prefab={no_prefab_cnt})")
    print(f"Matched scan patterns/empty-breakable/explosive: {len(matched_dlc_only)} "
          f"(in nodes.tsv={handled_by_nodes}, guarded by auditguards.h={handled_by_guard}, UNHANDLED={len(unhandled)})")
    for e, pat_hit in unhandled:
        ynames = []
        for y in e["yields"]:
            it = base_items.get(y) or dlc_items.get(y)
            ynames.append(f"{y}:{it['string_key'] if it else '?'}")
        print(f"  UNHANDLED {e['prefab_key']} | breaks={int(e['breaks'])} expl={int(e['explosive'])} "
              f"tags={sorted(e['tags'])} yields={ynames} pat={pat_hit} | path={e['path']}")

    # ------------------------------------------------------------------------- [5] dlc_01 iteminfo vs MasterLooter.items.tsv
    print("\n=== [5] dlc_01 iteminfo vs MasterLooter.items.tsv ===")
    dlc_only_item_keys = sorted(set(dlc_items) - set(base_items))
    missing_from_tsv_dlc = sorted(k for k in dlc_items if k not in tsv_items)
    missing_from_tsv_base = sorted(k for k in base_items if k not in tsv_items)
    print(f"dlc_01 total items={len(dlc_items)}, dlc-only (not in base)={len(dlc_only_item_keys)}")
    print(f"dlc_01 items MISSING from MasterLooter.items.tsv: {len(missing_from_tsv_dlc)}")
    for k in missing_from_tsv_dlc:
        it = dlc_items[k]
        en = en_paloc.get((k << 32) | 0x70, "")
        pt = pt_paloc.get((k << 32) | 0x70, "")
        print(f"  MISSING(dlc_01) key={k} skey={it.get('string_key')!r} en={en!r} pt={pt!r}")
    print(f"base items MISSING from MasterLooter.items.tsv: {len(missing_from_tsv_base)}")
    for k in missing_from_tsv_base[:25]:
        it = base_items[k]
        en = en_paloc.get((k << 32) | 0x70, "")
        pt = pt_paloc.get((k << 32) | 0x70, "")
        print(f"  MISSING(base) key={k} skey={it.get('string_key')!r} en={en!r} pt={pt!r}")

    # Confirm 4 DLC insects, 3 Golden Bugs, and 6 DLC stone braziers
    print("\n--- Check 4 DLC insects, 3 Golden Bugs, 6 DLC stone braziers ---")
    dlc_insects = []
    dlc_braziers = []
    for k in dlc_only_item_keys:
        it = dlc_items[k]
        sk = it.get("string_key", "")
        skl = sk.lower()
        row = tsv_items.get(k)
        tags_set = set(row["tags"].split()) if row else set()
        if (row and (row["class"] == "insect" or "insect" in tags_set)) or any(
            w in skl for w in ("insect", "beetle", "butterfly", "mecoptera", "hydrothermal_snail")
        ):
            dlc_insects.append((k, sk, row["class"] if row else "MISSING", row["tags"] if row else "MISSING"))
        if any(w in skl for w in ("brazier", "bazier", "firepot", "firebowl")):
            dlc_braziers.append((k, sk, row["class"] if row else "MISSING", row["tags"] if row else "MISSING"))
    print(f"DLC-only insects ({len(dlc_insects)}):")
    for x in dlc_insects:
        print(" ", x)
    print("3 Golden Bugs (1004845-1004847):")
    for k in (1004845, 1004846, 1004847):
        it = base_items.get(k) or dlc_items.get(k)
        row = tsv_items.get(k)
        print(f"  {k} skey={it.get('string_key') if it else '?'} in_base={k in base_items} in_dlc={k in dlc_items} "
              f"tsv_class={row['class'] if row else 'MISSING'} tsv_tags={row['tags'] if row else 'MISSING'}")
    print(f"DLC-only braziers ({len(dlc_braziers)}):")
    for x in dlc_braziers:
        print(" ", x)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())

"""Export combat stats, equipment metadata, and localized skill/buff descriptions.

Reads the extracted tables (base + dlc_01) via cdtables.py and writes
mod/data/CrimsonQoL.itemstats.tsv in UTF-8 without BOM with columns:
  key, atk, def, endurance, req_level, sockets,
  base_stats, enchant_stats, skills_en, skills_ptbr

Base + DLC merge follows cdtables.py and build_item_db.py:
  - Tables (iteminfo, statusinfo, skill, itemuseinfo, buffinfo,
    patterndescriptioninfo) load base rows from extracted/0008/gamedata and
    append dlc_01-only rows from extracted-dlc_01/0008/gamedata when present.
  - Localization (.paloc) loads English from extracted/0020/gamedata (plus
    extracted-dlc_01/0020/gamedata) and Portuguese (pt-BR) from
    extracted/0030/gamedata (plus extracted-dlc_01/0030/gamedata).
"""
import collections
import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "scripts"))
import cdtables  # noqa: E402

DST = os.path.join(ROOT, "mod", "data", "CrimsonQoL.itemstats.tsv")
ITEMS_TSV = os.path.join(ROOT, "mod", "data", "CrimsonQoL.items.tsv")
PTBR_LOCDIR = os.path.join(cdtables.EXTRACTED, "0030", "gamedata")
DLC_PTBR_LOCDIR = os.path.join(cdtables.DLC_EXTRACTED, "0030", "gamedata")

# Statusinfo key constants
STAT_HP = 1000000
STAT_DDD = 1000002
STAT_DPV = 1000003
STAT_GUARD_PV = 1000043

# Canonical labels for statusinfo keys used in base_stats / enchant_stats
STAT_LABELS = {
    1000000: "HP",
    1000001: "Fatal",
    1000002: "ATK",
    1000003: "DEF",
    1000004: "Accuracy",
    1000005: "Evasion",
    1000006: "CritDmg",
    1000007: "CritRate",
    1000008: "DmgTakenRate",
    1000009: "DmgReduction",
    1000010: "AttackSpeed",
    1000011: "MoveSpeed",
    1000012: "ClimbSpeed",
    1000013: "SwimSpeed",
    1000016: "FireRes",
    1000017: "IceRes",
    1000018: "LightningRes",
    1000026: "Stamina",
    1000027: "Spirit",
    1000031: "HitRate",
    1000034: "RangeHitRate",
    1000035: "MaxDmgRate",
    1000036: "WeightLimit",
    1000037: "StaminaCost",
    1000039: "MoraleRes",
    1000043: "GuardEfficiency",
    1000046: "SpiritCost",
    1000047: "SilverDropRate",
    1000048: "KnockOut",
    1000049: "DisarmRate",
    1000050: "DPVRate",
    1000051: "DeadeyeMax",
    1000063: "SpiritCostInc",
    1000064: "StaminaRegenPenalty",
    1000078: "Breath",
}

# Official localized names (from knowledge.paloc / localstringinfo.paloc / ui.paloc)
STATIC_TEXT = {
    "en": {
        "SubLevel:Hp": "Health",
        "SubLevel:Mp": "Spirit",
        "SubLevel:Stamina": "Stamina",
        "SubLevel:DDD": "Attack",
        "SubLevel:DPV": "Defense",
        "SubLevel:AttackSpeedRate": "Attack Speed",
        "SubLevel:MoveSpeedRate": "Movement Speed",
        "Status:AttackedDamageReduction": "Damage Reduction",
        "Status:Breath": "Breath",
        "Status:ClimbSpeedRate": "Climb Speed",
        "Status:SwimSpeedRate": "Swim Speed",
        "Status:FireResistance": "Fire Resistance",
        "Status:IceResistance": "Ice Resistance",
        "Status:ElectricityResistance": "Lightning Resistance",
        "Skill:Skill_DeadEyeShot": "Focused Shot",
    },
    "ptbr": {
        "SubLevel:Hp": "Vida",
        "SubLevel:Mp": "Espírito",
        "SubLevel:Stamina": "Vigor",
        "SubLevel:DDD": "Ataque",
        "SubLevel:DPV": "Defesa",
        "SubLevel:AttackSpeedRate": "Vel. de Ataque",
        "SubLevel:MoveSpeedRate": "Vel. de Movimento",
        "Status:AttackedDamageReduction": "Redução de Dano",
        "Status:Breath": "Respiração",
        "Status:ClimbSpeedRate": "Vel. de Escalada",
        "Status:SwimSpeedRate": "Vel. de Nado",
        "Status:FireResistance": "Resistência a Fogo",
        "Status:IceResistance": "Resistência a Gelo",
        "Status:ElectricityResistance": "Resistência a Raio",
        "Skill:Skill_DeadEyeShot": "Disparo Focado",
    },
}

KEY_LABELS = {
    "en": {
        "Key_Skill_1": "Skill 1",
        "Key_Skill_2": "Skill 2",
        "Key_Skill_3": "Skill 3",
        "Key_Skill_5_Start": "Skill 5",
        "Key_Skill_6": "Skill 6",
        "Key_Skill_7": "Skill 7",
        "Key_Skill_12": "Skill 12",
        "Key_Skill_17": "Skill 17",
        "Key_NorAttack": "Light Attack",
        "Key_HardAttack": "Heavy Attack",
        "Key_SubAttack": "Sub Attack",
        "Key_SubAttack_PressStart": "Sub Attack",
        "Key_FistAttack": "Unarmed Attack",
        "Key_KickAttack": "Kick",
        "Key_Guard": "Guard",
        "Key_Roll": "Dodge",
        "Key_Jump": "Jump",
        "Key_Slide": "Slide",
        "Key_RightStick": "Right Stick",
        "InteractionA": "Interact",
        "HudQuickSlotPress": "Quick Slot",
        "CardMiniGamePressLT": "LT",
    },
    "ptbr": {
        "Key_Skill_1": "Hab. 1",
        "Key_Skill_2": "Hab. 2",
        "Key_Skill_3": "Hab. 3",
        "Key_Skill_5_Start": "Hab. 5",
        "Key_Skill_6": "Hab. 6",
        "Key_Skill_7": "Hab. 7",
        "Key_Skill_12": "Hab. 12",
        "Key_Skill_17": "Hab. 17",
        "Key_NorAttack": "Ataque Fraco",
        "Key_HardAttack": "Ataque Forte",
        "Key_SubAttack": "Ataque Sec.",
        "Key_SubAttack_PressStart": "Ataque Sec.",
        "Key_FistAttack": "Golpe Desarmado",
        "Key_KickAttack": "Chute",
        "Key_Guard": "Defesa",
        "Key_Roll": "Esquiva",
        "Key_Jump": "Pulo",
        "Key_Slide": "Deslizar",
        "Key_RightStick": "Analógico Dir.",
        "InteractionA": "Interagir",
        "HudQuickSlotPress": "Atalho",
        "CardMiniGamePressLT": "LT",
    },
}

# Fallback labels for the few buffinfo entries that carry no patterndescription id
BUFF_FALLBACKS = {
    1000055: ("Stamina Cost Lv {lv}", "Custo de Vigor Nv. {lv}", 1, False),
    1000177: ("Spirit Cost Lv {lv}", "Custo de Espírito Nv. {lv}", 1, False),
    1000186: ("Attack Speed Lv+{lv}", "Vel. de Ataque Nv.+{lv}", 1, False),
    1000204: ("Defense Lv+{lv}", "Defesa Nv.+{lv}", 1, False),
    1000205: ("Max Health Lv+{lv}", "Vida Máx. Nv.+{lv}", 1, False),
    1000101: ("Poison", "Veneno", 1, False),
}

SKILL_PAT_FALLBACKS = {
    5105: ("Ignore Spirit Consumption", "Ignora Consumo de Espírito"),
    5106: ("Ignore Stamina Consumption", "Ignora Consumo de Vigor"),
}


def fmt_num(val):
    if isinstance(val, int):
        return str(val)
    if abs(val - round(val)) < 1e-6:
        return str(int(round(val)))
    return f"{val:.2f}".rstrip("0").rstrip(".")


def load_paloc_merged(stem, lang_dir, dlc_dir):
    """Load <stem>.paloc and merge <stem>.dlc_01.paloc when present."""
    out = {}
    base_path = os.path.join(lang_dir, f"{stem}.paloc")
    if os.path.exists(base_path):
        out.update(cdtables.load_paloc(base_path, dlc=False))
    dlc_path = os.path.join(dlc_dir, f"{stem}.{cdtables.DLC}.paloc")
    if os.path.exists(dlc_path):
        for k, v in cdtables.load_paloc(dlc_path, dlc=False).items():
            out.setdefault(k, v)
    return out


def is_rate_stat(sname):
    return (sname.endswith("Rate") or sname.endswith("Resistance")) and sname != "GuardPVRate"


def scale_stat_value(stat_key, change_mb, status_names, is_level=False):
    if is_level:
        return fmt_num(change_mb)
    sname = status_names.get(stat_key, "")
    if is_rate_stat(sname):
        return fmt_num(change_mb / 1e7) + "%"
    return fmt_num(change_mb / 1000.0)


def format_stat_data(esd, status_names, include_atk_def=True):
    parts = []
    for lst_name, prefix, is_lv in (
        ("stat_list_static", "", False),
        ("max_stat_list", "Max ", False),
        ("regen_stat_list", "Regen ", False),
        ("stat_list_static_level", "", True),
    ):
        for e in esd[lst_name]:
            sk = e["stat"]
            val = e["change_mb"]
            if val == 0:
                continue
            if not include_atk_def and sk in (STAT_DDD, STAT_DPV) and not is_lv:
                continue
            label = STAT_LABELS.get(sk) or status_names.get(sk, f"Stat{sk}")
            if is_lv:
                parts.append(f"{prefix}{label} Lv+{val}")
            else:
                sval = scale_stat_value(sk, val, status_names, is_level=False)
                sign = "+" if not sval.startswith("-") else ""
                parts.append(f"{prefix}{label} {sign}{sval}")
    return parts


def extract_atk_def_base(esd):
    atk_mb = 0
    def_mb = 0
    for e in esd["stat_list_static"]:
        if e["stat"] == STAT_DDD:
            atk_mb = e["change_mb"]
        elif e["stat"] == STAT_DPV:
            def_mb = e["change_mb"]
    return fmt_num(atk_mb / 1000.0) if atk_mb else "0", fmt_num(def_mb / 1000.0) if def_mb else "0"


def render_template(tmpl, lang, p1=None, p2=None, repeat_tick=None):
    if not tmpl:
        return ""
    out = tmpl

    def repl_static(m):
        tag = m.group(1)
        return STATIC_TEXT[lang].get(tag, tag.split(":")[-1])

    def repl_key(m):
        k = m.group(1)
        return "[" + KEY_LABELS[lang].get(k, k) + "]"

    out = re.sub(r"\{Staticinfo:([^}]+)\}", repl_static, out)
    out = re.sub(r"\{Key:([^}]+)\}", repl_key, out)
    if p1 is not None:
        out = out.replace("{Param1}", str(p1))
        abs_p1 = str(p1)[1:] if str(p1).startswith("-") else str(p1)
        out = out.replace("{|Param1|}", abs_p1)
    if p2 is not None:
        out = out.replace("{Param2}", str(p2))
    if repeat_tick is not None:
        out = out.replace("{RepeatTick}", str(repeat_tick))
    out = re.sub(r"<br\s*/?>", " ", out, flags=re.I)
    out = re.sub(r"\s+", " ", out).strip()
    return out


def find_pat_offsets(rec, pat_keys):
    return [i for i in range(len(rec) - 3) if struct.unpack_from("<I", rec, i)[0] in pat_keys]


def extract_buff_params(brec, pat_off, tmpl, status_names):
    repeat_tick = "1"
    for back in range(10, 64):
        pos = pat_off - back
        if pos >= 8 and struct.unpack_from("<I", brec, pos)[0] == back - 4:
            ms = struct.unpack_from("<q", brec, pos - 8)[0]
            if 100 <= ms <= 600000:
                repeat_tick = fmt_num(ms / 1000.0)
            break

    p1 = None
    p2 = None
    base = pat_off + 56
    if base + 10 <= len(brec) and brec[base:base + 5] == b"\x03\x00\x00\x00\x00":
        sub = brec[base + 5]
        u32_id = struct.unpack_from("<I", brec, base + 5)[0]
        if ("Lv {Param1}" in tmpl or "Lv +{Param1}" in tmpl) and u32_id > 0x000f0000 and base + 13 <= len(brec):
            p1 = str(struct.unpack_from("<i", brec, base + 9)[0])
        elif u32_id in status_names and base + 17 <= len(brec):
            sname = status_names[u32_id]
            raw = struct.unpack_from("<q", brec, base + 9)[0]
            if is_rate_stat(sname):
                p1 = fmt_num(raw / 1e7)
            else:
                p1 = fmt_num(raw / 1000.0)
        elif sub == 0x00 and base + 22 <= len(brec):
            v_a, v_b = struct.unpack_from("<qq", brec, base + 6)
            if v_a != 0 and v_a == v_b:
                v = fmt_num(v_a / 1000.0)
                p1 = v
                p2 = v
            elif struct.unpack_from("<I", brec, base + 6)[0] in range(1, 100):
                p1 = str(struct.unpack_from("<I", brec, base + 6)[0])
            else:
                raw = struct.unpack_from("<q", brec, base + 9)[0]
                v = fmt_num(raw / 10000.0)
                p1 = v
                p2 = v
        elif sub in (0x00, 0x01, 0x02, 0x03, 0x04) and struct.unpack_from("<I", brec, base + 6)[0] in range(1, 100):
            p1 = str(struct.unpack_from("<I", brec, base + 6)[0])
        elif sub in (0x02, 0x05, 0x06, 0x07, 0x08) and base + 14 <= len(brec) and brec[base + 6:base + 14] != b"\x00" * 8:
            raw = struct.unpack_from("<q", brec, base + 6)[0]
            p1 = fmt_num(raw / 10000.0)
        elif base + 17 <= len(brec):
            raw = struct.unpack_from("<q", brec, base + 9)[0]
            v = fmt_num(raw / 10000.0)
            p1 = v
            p2 = v
    return p1, p2, repeat_tick


def extract_skill_params(srec, pat_off, tmpl, status_names):
    repeat_tick = "1"
    p1 = None
    p2 = None
    base = srec.find(b"\x03\x00\x00\x00\x00", pat_off, pat_off + 72)
    if base != -1 and base + 17 <= len(srec):
        u32_id = struct.unpack_from("<I", srec, base + 5)[0]
        if ("Lv {Param1}" in tmpl or "Lv +{Param1}" in tmpl) and u32_id > 0x000f0000:
            p1 = str(struct.unpack_from("<i", srec, base + 9)[0])
        elif u32_id in status_names:
            sname = status_names[u32_id]
            raw = struct.unpack_from("<q", srec, base + 9)[0]
            if is_rate_stat(sname) or "{Param2}%" in tmpl:
                v = fmt_num(raw / 1e7)
            else:
                v = fmt_num(raw / 1000.0)
            p1 = v
            p2 = v
        elif u32_id == 0x000f424c or (u32_id > 0x000f0000 and struct.unpack_from("<i", srec, base + 9)[0] in range(-30, 30) and struct.unpack_from("<i", srec, base + 9)[0] != 0):
            p1 = str(struct.unpack_from("<i", srec, base + 9)[0])
        elif srec[base + 5] == 0x00 and base + 22 <= len(srec) and struct.unpack_from("<q", srec, base + 6)[0] != 0 and struct.unpack_from("<q", srec, base + 6)[0] == struct.unpack_from("<q", srec, base + 14)[0]:
            v = fmt_num(struct.unpack_from("<q", srec, base + 6)[0] / 1000.0)
            p1 = v
            p2 = v
        elif srec[base + 5:base + 7] == b"\x00\x00":
            raw = struct.unpack_from("<q", srec, base + 7)[0]
            v = fmt_num(raw / 10000.0)
            p1 = v
            p2 = v
        else:
            raw = struct.unpack_from("<q", srec, base + 9)[0]
            v = fmt_num(raw / 1000.0) if abs(raw) < 1000000 else fmt_num(raw / 10000.0)
            p1 = v
            p2 = v
    return p1, p2, repeat_tick


def buff_level_index(brec, level, entry_count):
    if entry_count <= 0:
        return 0
    slen = struct.unpack_from("<I", brec, 0)[0]
    base = 4 + slen
    if base + 33 <= len(brec):
        min_lv, max_lv, _cnt = struct.unpack_from("<iiI", brec, base + 21)
        if min_lv < 0 and max_lv > 0 and entry_count == (max_lv - min_lv):
            if level < 0:
                return max(0, min(entry_count - 1, level - min_lv))
            if level >= 1:
                return max(0, min(entry_count - 1, (-min_lv) + (level - 1)))
    lv_idx = max(0, level - 1) if level >= 1 else 0
    return min(lv_idx, entry_count - 1)


def resolve_buff(bk, level, buffs, pat_keys, pat_en, pat_pt, status_names):
    brec = buffs.get(bk)
    if not brec:
        return None, None
    pats = find_pat_offsets(brec, pat_keys)
    if pats:
        idx = buff_level_index(brec, level, len(pats))
        pat_off = pats[idx]
        pk = struct.unpack_from("<I", brec, pat_off)[0]
        tmpl_en = pat_en.get((pk << 32) | 0xF0, "")
        tmpl_pt = pat_pt.get((pk << 32) | 0xF0, "") or tmpl_en
        p1, p2, rt = extract_buff_params(brec, pat_off, tmpl_en, status_names)
        en = render_template(tmpl_en, "en", p1, p2, rt)
        pt = render_template(tmpl_pt, "ptbr", p1, p2, rt)
        return en or None, pt or None

    fb = BUFF_FALLBACKS.get(bk)
    if fb:
        en_t, pt_t, div, is_abs = fb
        val_str = str(level if level >= 1 else 1)
        pos = 0
        hits = []
        while True:
            idx = brec.find(b"\x03\x00\x00\x00\x00", pos)
            if idx == -1 or idx + 13 > len(brec):
                break
            u32_id = struct.unpack_from("<I", brec, idx + 5)[0]
            if u32_id > 0x000f0000:
                if div > 1 and idx + 17 <= len(brec):
                    hits.append(struct.unpack_from("<q", brec, idx + 9)[0])
                elif div == 1:
                    hits.append(struct.unpack_from("<i", brec, idx + 9)[0])
            pos = idx + 1
        if hits:
            raw = hits[buff_level_index(brec, level, len(hits))]
            v = abs(raw) / div if is_abs else raw / div
            val_str = fmt_num(v)
        en = en_t.format(p=val_str, lv=val_str)
        pt = pt_t.format(p=val_str, lv=val_str)
        return en, pt
    return None, None


def resolve_skill(sid, level, skills, buffs, pat_keys, pat_en, pat_pt, status_names):
    srec = skills.get(sid)
    if not srec:
        return [], []
    pats = find_pat_offsets(srec, pat_keys)
    lv_idx = max(0, level - 1) if level >= 1 else 0
    en_list, pt_list = [], []
    if pats:
        if len(pats) > 1 and len({struct.unpack_from("<I", srec, p)[0] for p in pats}) == 1:
            chosen = [pats[min(lv_idx, len(pats) - 1)]]
        else:
            chosen = pats
        for pat_off in chosen:
            pk = struct.unpack_from("<I", srec, pat_off)[0]
            tmpl_en = pat_en.get((pk << 32) | 0xF0, "")
            tmpl_pt = pat_pt.get((pk << 32) | 0xF0, "") or tmpl_en
            p1, p2, rt = extract_skill_params(srec, pat_off, tmpl_en, status_names)
            if "Lv {Param1}" in tmpl_en and not p1:
                p1 = str(min(lv_idx + 1, len(pats)))
            en = render_template(tmpl_en, "en", p1, p2, rt)
            pt = render_template(tmpl_pt, "ptbr", p1, p2, rt)
            if en:
                en_list.append(en)
            if pt:
                pt_list.append(pt)
        return en_list, pt_list

    if sid in SKILL_PAT_FALLBACKS:
        en, pt = SKILL_PAT_FALLBACKS[sid]
        return [en], [pt]

    # Follow linked buffinfo references (buff_key in buffs, level in 1..60) or direct HP stat changes
    pos = 0
    buff_hits = []
    hp_hits = []
    while True:
        idx = srec.find(b"\x03\x00\x00\x00\x00", pos)
        if idx == -1 or idx + 17 > len(srec):
            break
        bk = struct.unpack_from("<I", srec, idx + 5)[0]
        blv = struct.unpack_from("<I", srec, idx + 9)[0]
        flag = struct.unpack_from("<I", srec, idx + 13)[0]
        if bk in buffs and 1 <= blv <= 60 and flag in (0, 1):
            buff_hits.append((bk, blv))
        elif bk == STAT_HP and blv >= 1000 and flag == 0:
            hp_hits.append(blv)
        pos = idx + 1

    if buff_hits:
        bk, blv = buff_hits[min(lv_idx, len(buff_hits) - 1)]
        en, pt = resolve_buff(bk, blv, buffs, pat_keys, pat_en, pat_pt, status_names)
        if en:
            en_list.append(en)
        if pt:
            pt_list.append(pt)
    elif hp_hits:
        hp = fmt_num(hp_hits[min(lv_idx, len(hp_hits) - 1)] / 1000.0)
        en_list.append(f"Health: +{hp}")
        pt_list.append(f"Vida: +{hp}")
    return en_list, pt_list


def dedup_join(seq):
    seen = set()
    out = []
    for s in seq:
        if not s:
            continue
        clean = s.replace("\t", " ").replace("\n", " ").replace("\r", "").strip()
        if clean and clean not in seen:
            seen.add(clean)
            out.append(clean)
    return " | ".join(out)


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    probe_base = os.path.join(ROOT, "extracted-probe", "0008", "gamedata")
    probe_dlc = os.path.join(ROOT, "extracted-probe", "dlc_01", "0008", "gamedata")
    if os.path.isdir(probe_base):
        cdtables.GAMEDATA = probe_base
    if os.path.isdir(probe_dlc):
        cdtables.DLC_GAMEDATA = probe_dlc
    items, bad = cdtables.parse_all_items()
    assert not bad, f"iteminfo parse errors: {len(bad)}"

    status_names = {k: cdtables.Reader(rec).cstr() for k, rec in cdtables.load_table("statusinfo")}
    skills = dict(cdtables.load_table("skill"))
    uses = dict(cdtables.load_table("itemuseinfo"))
    buffs = dict(cdtables.load_table("buffinfo"))
    pat_tbl = dict(cdtables.load_table("patterndescriptioninfo"))
    pat_keys = set(pat_tbl.keys())

    item_en = load_paloc_merged("item", cdtables.LOCDIR, cdtables.DLC_LOCDIR)
    item_pt = load_paloc_merged("item", PTBR_LOCDIR, DLC_PTBR_LOCDIR)
    pat_en = load_paloc_merged("patterndescription", cdtables.LOCDIR, cdtables.DLC_LOCDIR)
    pat_pt = load_paloc_merged("patterndescription", PTBR_LOCDIR, DLC_PTBR_LOCDIR)

    # Optional skill.paloc if shipped in future/DLC
    skill_paloc_en = load_paloc_merged("skill", cdtables.LOCDIR, cdtables.DLC_LOCDIR)
    skill_paloc_pt = load_paloc_merged("skill", PTBR_LOCDIR, DLC_PTBR_LOCDIR)

    os.makedirs(os.path.dirname(DST), exist_ok=True)
    exported = []
    for it in items:
        key = it["key"]
        endurance = 0 if it["max_endurance"] == 65535 else it["max_endurance"]
        req_level = it["equipable_level"]
        dd = it["drop_default_data"]
        sockets = max(dd["socket_valid_count"], len(dd["add_socket_material_item_list"])) if (dd and dd["use_socket"]) else 0

        enchs = sorted(it["enchant_data_list"], key=lambda e: e["level"])
        atk_val, def_val = "0", "0"
        base_parts = []
        if enchs:
            base_ench = enchs[0]
            atk_val, def_val = extract_atk_def_base(base_ench["enchant_stat_data"])
            base_parts.extend(format_stat_data(base_ench["enchant_stat_data"], status_names, include_atk_def=True))

        sharp = it["sharpness_data"]
        if sharp:
            sh_parts = format_stat_data(sharp["stat_data"], status_names, include_atk_def=True)
            if sh_parts:
                base_parts.append(f"Reinforce: {', '.join(sh_parts)} (max {sharp['max_sharpness']})")

        ench_parts = []
        for ed in enchs[1:]:
            ep = format_stat_data(ed["enchant_stat_data"], status_names, include_atk_def=True)
            if ep:
                ench_parts.append(f"+{ed['level']}: {', '.join(ep)}")

        skills_en = []
        skills_pt = []

        # 1. equip_passive_skill_list
        for ps in it["equip_passive_skill_list"]:
            sid, lv = ps["skill"], ps["level"]
            en_l, pt_l = resolve_skill(sid, lv, skills, buffs, pat_keys, pat_en, pat_pt, status_names)
            if not en_l and skill_paloc_en:
                s_en = skill_paloc_en.get((sid << 32) | 0xA0)
                s_pt = skill_paloc_pt.get((sid << 32) | 0xA0) or s_en
                if s_en:
                    en_l = [s_en]
                if s_pt:
                    pt_l = [s_pt]
            skills_en.extend(en_l)
            skills_pt.extend(pt_l)

        # 2. equip_buffs across enchant levels (deduped, showing range if scaling)
        buff_levels = collections.OrderedDict()
        for ed in enchs:
            for b in ed["equip_buffs"]:
                if b["value"] > 0:
                    buff_levels.setdefault(b["key"], []).append((ed["level"], b["value"]))
        for bk, pairs in buff_levels.items():
            first_lv = pairs[0][1]
            last_lv = pairs[-1][1]
            en0, pt0 = resolve_buff(bk, first_lv, buffs, pat_keys, pat_en, pat_pt, status_names)
            if en0:
                if last_lv != first_lv:
                    en1, pt1 = resolve_buff(bk, last_lv, buffs, pat_keys, pat_en, pat_pt, status_names)
                    if en1 and en1 != en0:
                        skills_en.append(f"{en0} -> {en1} (+{pairs[-1][0]})")
                        skills_pt.append(f"{pt0} -> {pt1} (+{pairs[-1][0]})")
                    else:
                        skills_en.append(en0)
                        skills_pt.append(pt0)
                else:
                    skills_en.append(en0)
                    skills_pt.append(pt0)

        # 3. pattern_description_data_list directly on iteminfo
        for pd in it["pattern_description_data_list"]:
            pk = pd["pattern_description_info"]
            tmpl_en = pat_en.get((pk << 32) | 0xF0, "")
            tmpl_pt = pat_pt.get((pk << 32) | 0xF0, "") or tmpl_en
            p_en = []
            p_pt = []
            for pm in pd["param_string_list"]:
                _cat, idx, dflt = pm["param_string"]
                p_en.append(item_en.get(idx) or dflt)
                p_pt.append(item_pt.get(idx) or item_en.get(idx) or dflt)
            en = render_template(
                tmpl_en, "en",
                p1=p_en[0] if len(p_en) > 0 else None,
                p2=p_en[1] if len(p_en) > 1 else None,
            )
            pt = render_template(
                tmpl_pt, "ptbr",
                p1=p_pt[0] if len(p_pt) > 0 else None,
                p2=p_pt[1] if len(p_pt) > 1 else None,
            )
            if en:
                skills_en.append(en)
            if pt:
                skills_pt.append(pt)

        # 4. item_use_info_list
        for uk in it["item_use_info_list"]:
            urec = uses.get(uk)
            if not urec:
                continue
            for back in (8, 9):
                if len(urec) >= back:
                    sid, lv = struct.unpack_from("<II", urec, len(urec) - back)
                    if sid in skills:
                        en_l, pt_l = resolve_skill(sid, lv, skills, buffs, pat_keys, pat_en, pat_pt, status_names)
                        skills_en.extend(en_l)
                        skills_pt.extend(pt_l)
                        break

        base_str = "; ".join(base_parts)
        ench_str = "; ".join(ench_parts)
        sk_en_str = dedup_join(skills_en)
        sk_pt_str = dedup_join(skills_pt)

        has_data = (
            it["equip_type_info"] != 0
            or atk_val != "0"
            or def_val != "0"
            or endurance != 0
            or req_level != 0
            or sockets != 0
            or bool(base_str)
            or bool(ench_str)
            or bool(sk_en_str)
            or bool(sk_pt_str)
        )
        if not has_data:
            continue

        exported.append((
            str(key), atk_val, def_val, str(endurance), str(req_level), str(sockets),
            base_str, ench_str, sk_en_str, sk_pt_str,
        ))

    with open(DST, "w", encoding="utf-8", newline="\n") as f:
        f.write("key\tatk\tdef\tendurance\treq_level\tsockets\tbase_stats\tenchant_stats\tskills_en\tskills_ptbr\n")
        for row in exported:
            f.write("\t".join(row) + "\n")

    # Audit coverage against CrimsonQoL.items.tsv
    base_keys = {k for k, _ in cdtables.load_table("iteminfo", dlc=False)}
    dlc_only_keys = cdtables.dlc_keys("iteminfo")
    exported_keys = {int(r[0]) for r in exported}

    tsv_base = set()
    tsv_dlc = set()
    if os.path.exists(ITEMS_TSV):
        with open(ITEMS_TSV, encoding="utf-8") as f:
            next(f)
            for line in f:
                p = line.rstrip("\n").split("\t")
                row_id = int(p[0])
                ikey = int(p[1])
                if row_id >= 0:
                    tsv_base.add(ikey)
                else:
                    tsv_dlc.add(ikey)

    print(f"wrote {DST}: {len(exported)} rows")
    print(f"  parsed iteminfo: base={len(base_keys)}, dlc_01={len(dlc_only_keys)}, total={len(items)}")
    print(f"  exported base={len(exported_keys & base_keys)}, dlc_01={len(exported_keys & dlc_only_keys)}")
    if tsv_base or tsv_dlc:
        print(f"  CrimsonQoL.items.tsv: base={len(tsv_base)}, dlc_01={len(tsv_dlc)}, total={len(tsv_base) + len(tsv_dlc)}")
        print(f"  TSV coverage: base={len(exported_keys & tsv_base)}/{len(tsv_base)}, dlc_01={len(exported_keys & tsv_dlc)}/{len(tsv_dlc)}")


if __name__ == "__main__":
    main()

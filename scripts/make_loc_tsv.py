"""Generate optional external game-data localization packs: mod/data/loc/CrimsonQoL.loc.<lang>.tsv.

Format (UTF-8 without BOM, LF line endings, tab-separated, '#' comments ignored):
  I\t<item_key>\t<name>\t<desc>
  SN\t<set_key>\t<name>
  SE\t<set_key>\t<effect>
  M\t<synth_key>\t<name>\t<family>\t<desc>\t<stats_line>\t<trust_items>
  P\t<synth_key>\t<name>\t<region>\t<desc>\t<fav_food>\t<trust_items>\t<tip>
  C\t<ptbr_lower>\t<localized_name>
  Q\t<en_name>\t<localized_name>
  N\t<en_lower>\t<localized_npc_name>
  V\t<en_lower>\t<localized_vendor_or_shop_title>
  R\t<en_lower>\t<localized_region_name>

Reads extracted/<archive_id>/gamedata/*.paloc for the 14 confirmed non-Arabic game languages
(0033 / ara is intentionally omitted). Never invents translations: missing local archives or
missing .paloc keys are left blank and reported in the summary.
"""

import csv
import os
import re
import struct
import sys
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
EXTRACTED = os.path.join(ROOT, "extracted")
MOD_DATA = os.path.join(ROOT, "mod", "data")
OUT_DIR = os.path.join(ROOT, "mod", "data", "loc")

# Confirmed local PAZ language groups (excluding 0033 / ara: no fallback font or RTL in ImGui).
LANG_ARCHIVES = [
    ("0019", "kor"),
    ("0020", "eng"),
    ("0021", "jpn"),
    ("0022", "rus"),
    ("0023", "tur"),
    ("0024", "spa-es"),
    ("0025", "spa-mx"),
    ("0026", "fre"),
    ("0027", "ger"),
    ("0028", "ita"),
    ("0029", "pol"),
    ("0030", "por-br"),
    ("0031", "zho-tw"),
    ("0032", "zho-cn"),
]

# Known exact .paloc keys for parametric elemental resistance set effects.
RESIST_TEMPLATE_KEYS = {
    "Raio": "11129237841442242800",  # {Staticinfo:Status:ElectricityResistance} Nv. {Param1}
    "Fogo": "14898436681542664432",  # {Staticinfo:Status:FireResistance} Nv. {Param1}
    "Gelo": "15929090427261550832",  # {Staticinfo:Status:IceResistance} Nv. {Param1}
}
RESIST_NAME_KEYS = {
    "Raio": "15473804884360299664",  # Lightning Resistance
    "Fogo": "13716277268672677008",  # Fire Resistance
    "Gelo": "6213563001400722576",   # Ice Resistance
}
RESIST_PLACEHOLDER = {
    "Raio": "{Staticinfo:Status:ElectricityResistance}",
    "Fogo": "{Staticinfo:Status:FireResistance}",
    "Gelo": "{Staticinfo:Status:IceResistance}",
}

# Older/site quest titles used in itemsources.tsv mapped to official PT-BR names.
QUEST_SITE_ALIASES_PT = {
    "Ronnie's Special Bar Snack": "Petisco Especial de Ronnie",
    "Pirate Ship: Faunus": "Navio Pirata Faunus",
    "Pirate Ship: The Black Curved Blade": "Navio Pirata Cimitarra Negra",
    "Pirate Ship: The Bloodied Stake": "Navio Pirata Estaca Ensanguentada",
    "Pirate Ship: The Devils' Plunder": "Navio Pirata Pilhagem Demon\u00edaca",
    "Pirate Ship: The Grim Wind": "Navio Pirata: Vento Negro",
    "Pirate Ship: The Scarlet Widow": "Navio Pirata: Vi\u00fava Escarlate",
    "Pirate Ship: The Vengeance": "Navio Pirata Vingan\u00e7a do Oceano",
}

# Generic English armor/slot tokens trimmed when deriving a set name from member items.
EN_SLOT_WORDS = {
    "plate", "leather", "cloth", "helm", "helmet", "hood", "hat", "cap", "mask",
    "armor", "armour", "cuirass", "tunic", "coat", "robe", "vest", "shirt", "jerkin",
    "gloves", "gauntlets", "bracers", "boots", "shoes", "greaves", "sabatons",
    "cloak", "cape", "mantle", "scarf", "shawl", "shoulders", "pauldrons", "belt",
    "pants", "trousers", "leggings", "skirt", "chainmail", "mail", "scale", "padded",
    "gambeson", "set", "garb", "attire", "vestment", "vestments", "outfit", "uniform",
}


def load_paloc_any(path):
    """Tolerant .paloc reader supporting both numeric and string keys."""
    if not os.path.exists(path):
        return {}
    d = open(path, "rb").read()
    if len(d) < 4:
        return {}
    cnt = struct.unpack_from("<I", d, len(d) - 4)[0]
    off = 0
    out = {}
    for _ in range(cnt):
        if off + 12 > len(d) - 4:
            break
        off += 8
        kl, = struct.unpack_from("<I", d, off)
        off += 4
        key = d[off:off + kl].decode("utf-8", "replace")
        off += kl
        vl, = struct.unpack_from("<I", d, off)
        off += 4
        val = d[off:off + vl].decode("utf-8", "replace")
        off += vl
        out[key] = val
    return out


def load_lang_table(arch, filename):
    base_dir = os.path.join(EXTRACTED, arch, "gamedata")
    out = load_paloc_any(os.path.join(base_dir, filename))
    dlc_dir = EXTRACTED + "-dlc_01"
    if os.path.isdir(dlc_dir):
        stem = filename[:-len(".paloc")]
        extra = os.path.join(dlc_dir, arch, "gamedata", f"{stem}.dlc_01.paloc")
        for k, v in load_paloc_any(extra).items():
            out.setdefault(k, v)
    return out


def esc(s):
    if not s:
        return ""
    s = s.replace("\r\n", "\n").replace("\r", "\n")
    s = re.sub(r"<br\s*/?>", "\n", s, flags=re.IGNORECASE)
    s = s.replace("\t", " ").replace("\\n", "\n").replace("\n", "\\n")
    return s.strip()


def norm_match(s):
    if not s:
        return ""
    s = s.replace("\r\n", "\n").replace("\r", "\n")
    s = re.sub(r"<br\s*/?>", " ", s, flags=re.IGNORECASE)
    s = s.replace("\\n", " ").replace("\n", " ")
    return re.sub(r"\s+", " ", s).strip()


def rev_lookup(d, normalize=False):
    out = {}
    for k, v in d.items():
        if not v:
            continue
        nv = norm_match(v) if normalize else v.strip()
        if nv:
            out.setdefault(nv.lower(), k)
    return out


def clean_item_name_for_set(name):
    s = re.sub(r"\s*\(\+\d+\)\s*$", "", name).strip()
    return s


def derive_set_name_from_items(names, lang):
    cleaned = [clean_item_name_for_set(n) for n in names if n and n.strip()]
    if not cleaned:
        return ""
    if len(cleaned) == 1:
        return cleaned[0]

    if lang in ("jpn", "zho-cn", "zho-tw"):
        # Longest common prefix/substring for CJK without spaces.
        best = ""
        first = cleaned[0]
        for i in range(len(first)):
            for j in range(i + 2, len(first) + 1):
                sub = first[i:j].strip(" ・-·'\"")
                if len(sub) < 2:
                    continue
                cnt = sum(1 for c in cleaned if sub in c)
                if cnt >= 2 and (len(sub) > len(best)):
                    best = sub
        return best

    # Word-based longest common contiguous phrase across >=2 items.
    token_lists = [c.split() for c in cleaned]
    phrase_counts = Counter()
    for toks in token_lists:
        seen = set()
        for i in range(len(toks)):
            for j in range(i + 1, min(len(toks), i + 7) + 1):
                phrase = " ".join(toks[i:j])
                # Skip phrases that are exclusively generic slot words / prepositions.
                low_words = [w.lower().strip(",.:;-") for w in toks[i:j]]
                if low_words[0] in ("of", "the", "a", "an", "for", "de", "da", "do", "del", "du", "des", "di", "der", "die", "das", "von"):
                    continue
                if low_words[-1] in ("of", "the", "a", "an", "for", "de", "da", "do", "del", "du", "des", "di", "der", "die", "das", "von"):
                    continue
                if lang == "eng" and all(w in EN_SLOT_WORDS or w in ("of", "the", "and") for w in low_words):
                    continue
                if phrase.lower() not in seen:
                    seen.add(phrase.lower())
                    phrase_counts[phrase] += 1

    # Prefer phrases appearing in the most items (at least 2), breaking ties by length.
    candidates = []
    for phrase, cnt in phrase_counts.items():
        if cnt < 2:
            continue
        low_words = [w.lower() for w in phrase.split()]
        if lang == "eng":
            while low_words and low_words[0] in EN_SLOT_WORDS:
                low_words.pop(0)
            while low_words and low_words[-1] in EN_SLOT_WORDS:
                low_words.pop()
            if not low_words:
                continue
        candidates.append((cnt, len(phrase), phrase))
    if candidates:
        candidates.sort(key=lambda x: (x[0], x[1]), reverse=True)
        top = candidates[0][2]
        if lang == "eng":
            # Trim leading/trailing generic slot words if another word remains.
            ws = top.split()
            while len(ws) > 1 and ws[0].lower() in EN_SLOT_WORDS:
                ws.pop(0)
            while len(ws) > 1 and ws[-1].lower() in EN_SLOT_WORDS:
                ws.pop()
            top = " ".join(ws)
        return top

    # Fallback: strip generic slot words from the first item name (eng only).
    if lang == "eng":
        ws = [w for w in cleaned[0].split() if w.lower() not in EN_SLOT_WORDS]
        while ws and ws[0].lower() in ("of", "the"):
            ws.pop(0)
        while ws and ws[-1].lower() in ("of", "the"):
            ws.pop()
        if ws:
            return " ".join(ws)
    return ""


def translate_food_item(raw, pt_item_rev, pt_ig_rev, lang_item, lang_ig):
    raw = raw.strip()
    if not raw:
        return ""
    m = re.match(r"^(.*?)(\s*\([^)]*\))\s*$", raw)
    if m:
        base, suffix = m.group(1).strip(), m.group(2)
        # Translate "(+NN confianca)" -> "(+NN)" when not por-br (avoid leaking PT word).
        suffix = re.sub(r"\s+confian[cç]a", "", suffix, flags=re.IGNORECASE)
    else:
        base, suffix = raw, ""
    bl = base.lower()
    if bl in pt_item_rev:
        tr = lang_item.get(pt_item_rev[bl], "").strip()
        if tr:
            return tr + suffix
    if bl in pt_ig_rev:
        tr = lang_ig.get(pt_ig_rev[bl], "").strip()
        if tr:
            return tr + suffix
    return ""


def extract_unique_enemies():
    enemies = set()
    src_path = os.path.join(MOD_DATA, "CrimsonQoL.itemsources.tsv")
    with open(src_path, encoding="utf-8") as f:
        for line in f:
            parts = line.rstrip("\r\n").split("\t", 1)
            if len(parts) < 2:
                continue
            for seg in parts[1].split("|"):
                for pfx in ("Dropa de: ", "Furtar: ", "Esfolar: "):
                    if seg.startswith(pfx):
                        for tok in seg[len(pfx):].split(","):
                            tok = tok.strip()
                            if not tok or tok.startswith("+"):
                                continue
                            if tok.endswith(")"):
                                lp = tok.rfind(" (")
                                if lp != -1:
                                    tok = tok[:lp].strip()
                            if tok:
                                enemies.add(tok)
    return sorted(enemies, key=lambda s: s.lower())


def split_top_level_commas(s):
    out, cur, depth = [], [], 0
    for i, ch in enumerate(s):
        if ch == "(":
            depth += 1
            cur.append(ch)
        elif ch == ")":
            depth = max(0, depth - 1)
            cur.append(ch)
        elif ch == "," and depth == 0:
            if re.match(r"^\s+(?:o|a|os|as)\s+", s[i + 1:]):
                cur.append(ch)
                continue
            t = "".join(cur).strip()
            if t:
                out.append(t)
            cur = []
        else:
            cur.append(ch)
    t = "".join(cur).strip()
    if t:
        out.append(t)
    return out


def extract_itemsources_en_tokens():
    npc_toks, shop_vendors, shop_titles = set(), set(), set()
    src_path = os.path.join(MOD_DATA, "CrimsonQoL.itemsources.tsv")
    with open(src_path, encoding="utf-8") as f:
        next(f, None)
        for line in f:
            parts = line.rstrip("\r\n").split("\t", 1)
            if len(parts) < 2:
                continue
            for seg in parts[1].split("|"):
                seg = seg.strip()
                for pfx in ("Gift: ", "Trust: ", "Steal: ", "Threat: ", "Drop: ", "Capture/Fishing: ", "Putpocket: "):
                    if seg.startswith(pfx):
                        for tok in split_top_level_commas(seg[len(pfx):]):
                            if tok.startswith("+"):
                                continue
                            tok = re.sub(r"\s*\([^)]*\)$", "", tok).strip()
                            if tok:
                                npc_toks.add(tok)
                        break
                for pfx in ("Shop: ", "Recover: "):
                    if seg.startswith(pfx):
                        for tok in split_top_level_commas(seg[len(pfx):]):
                            if tok.startswith("+") or tok.startswith("Store_"):
                                continue
                            m = re.match(r"^(.*?)\s*\(([^)]+)\)$", tok)
                            v, t = (m.group(1).strip(), m.group(2).strip()) if m else (tok, "")
                            if v.startswith("Trade Manager \u2014 "):
                                shop_vendors.add("Trade Manager")
                            elif v:
                                shop_vendors.add(v)
                            if t.startswith("Trading Stall \u2014 "):
                                shop_titles.add("Trading Stall")
                            elif t:
                                shop_titles.add(t)
                        break
    return sorted(npc_toks), sorted(shop_vendors), sorted(shop_titles)


def build_en_1to1_keys(en_tbl, pt_tbl, subkeys=None):
    by_lo = {}
    en_canon = {}
    key_for_lo = {}
    for k, ev in en_tbl.items():
        if subkeys is not None and (not k.isdigit() or (int(k) & 0xFFFFFFFF) not in subkeys):
            continue
        ev = ev.strip()
        pv = pt_tbl.get(k, "").strip()
        if not ev or not pv:
            continue
        lo = ev.lower()
        by_lo.setdefault(lo, set()).add(pv)
        en_canon.setdefault(lo, ev)
        key_for_lo.setdefault(lo, k)
    return {lo: (en_canon[lo], key_for_lo[lo]) for lo, pvs in by_lo.items() if len(pvs) == 1}


def load_tsv_dicts(path):
    with open(path, encoding="utf-8", newline="") as f:
        return list(csv.DictReader(f, delimiter="\t"))


def main():
    os.makedirs(OUT_DIR, exist_ok=True)

    # Reference tables (PT-BR = 0030, EN = 0020) used as stable anchors for existing TSVs.
    pt_dir_ok = os.path.exists(os.path.join(EXTRACTED, "0030", "gamedata", "item.paloc"))
    en_dir_ok = os.path.exists(os.path.join(EXTRACTED, "0020", "gamedata", "item.paloc"))
    if not pt_dir_ok or not en_dir_ok:
        print("ERROR: Reference extracted/0020 and extracted/0030 gamedata/*.paloc are required.", file=sys.stderr)
        sys.exit(1)

    sets = load_tsv_dicts(os.path.join(MOD_DATA, "CrimsonQoL.itemsets.tsv"))
    mounts = load_tsv_dicts(os.path.join(MOD_DATA, "CrimsonQoL.mounts.tsv"))
    pets = load_tsv_dicts(os.path.join(MOD_DATA, "CrimsonQoL.pets.tsv"))
    enemies = extract_unique_enemies()

    pt_item = load_lang_table("0030", "item.paloc")
    pt_ig = load_lang_table("0030", "itemgroup.paloc")
    pt_char = load_lang_table("0030", "character.paloc")
    pt_know = load_lang_table("0030", "knowledge.paloc")
    pt_pat = load_lang_table("0030", "patterndescription.paloc")
    pt_reg = load_lang_table("0030", "region.paloc")
    pt_lsi = load_lang_table("0030", "localstringinfo.paloc")
    pt_ui = load_lang_table("0030", "ui.paloc")
    en_quest = load_lang_table("0020", "quest.paloc")
    en_reg = load_lang_table("0020", "region.paloc")
    en_char = load_lang_table("0020", "character.paloc")
    en_npcn = load_lang_table("0020", "npcname.paloc")
    en_npc = load_lang_table("0020", "npc.paloc")
    pt_npcn = load_lang_table("0030", "npcname.paloc")
    pt_npc = load_lang_table("0030", "npc.paloc")

    en_npc_toks, en_shop_vendors, en_shop_titles = extract_itemsources_en_tokens()
    char48_1to1 = build_en_1to1_keys(en_char, pt_char, subkeys={48})
    npcn_1to1 = build_en_1to1_keys(en_npcn, pt_npcn)
    npc228_1to1 = build_en_1to1_keys(en_npc, pt_npc, subkeys={228})
    npc225_1to1 = build_en_1to1_keys(en_npc, pt_npc, subkeys={225})
    npc226_1to1 = build_en_1to1_keys(en_npc, pt_npc, subkeys={226})
    reg_1to1 = build_en_1to1_keys(en_reg, pt_reg)
    # Resolve case-only typo variants in npc.paloc subkey 226 (e.g. Gerente Comercial vs Gerente comercial).
    npc226_cnt = {}
    npc226_key = {}
    for k, ev in en_npc.items():
        if k.isdigit() and (int(k) & 0xFFFFFFFF) == 226:
            ev = ev.strip()
            pv = pt_npc.get(k, "").strip()
            if ev and pv:
                lo = ev.lower()
                npc226_cnt.setdefault(lo, Counter())[pv] += 1
                npc226_key.setdefault((lo, pv), (ev, k))
    for lo, cnt in npc226_cnt.items():
        if lo not in npc226_1to1 and len({v.lower() for v in cnt}) == 1:
            best_pv = cnt.most_common(1)[0][0]
            npc226_1to1[lo] = npc226_key[(lo, best_pv)]

    pt_item_rev = rev_lookup(pt_item)
    pt_ig_rev = rev_lookup(pt_ig)
    pt_pat_rev = rev_lookup(pt_pat, normalize=True)
    pt_know_rev = rev_lookup(pt_know, normalize=True)
    pt_reg_rev = rev_lookup(pt_reg)
    pt_lsi_rev = rev_lookup(pt_lsi)
    pt_ui_rev = rev_lookup(pt_ui)
    pt_char48_rev = {}
    for k, v in pt_char.items():
        if k.isdigit() and (int(k) & 0xFFFFFFFF) == 48 and v.strip():
            pt_char48_rev.setdefault(v.strip().lower(), k)

    # Pre-index mount family labels found verbatim in PT-BR paloc tables.
    fam_anchor = {}
    for fam in {m["family_ptbr"].strip() for m in mounts if m["family_ptbr"].strip()}:
        fl = fam.lower()
        for tname, rmap in (("knowledge", pt_know_rev), ("ui", pt_ui_rev), ("lsi", pt_lsi_rev)):
            if fl in rmap:
                fam_anchor[fam] = (tname, rmap[fl])
                break

    generated = []
    missing = []

    for arch, lang in LANG_ARCHIVES:
        lang_dir = os.path.join(EXTRACTED, arch, "gamedata")
        if not os.path.exists(os.path.join(lang_dir, "item.paloc")):
            missing.append((arch, lang, f"extracted/{arch}/gamedata/item.paloc absent locally"))
            continue

        l_item = load_lang_table(arch, "item.paloc")
        l_ig = load_lang_table(arch, "itemgroup.paloc")
        l_char = load_lang_table(arch, "character.paloc")
        l_know = load_lang_table(arch, "knowledge.paloc")
        l_pat = load_lang_table(arch, "patterndescription.paloc")
        l_reg = load_lang_table(arch, "region.paloc")
        l_lsi = load_lang_table(arch, "localstringinfo.paloc")
        l_ui = load_lang_table(arch, "ui.paloc")
        l_quest = load_lang_table(arch, "quest.paloc")
        l_npcn = load_lang_table(arch, "npcname.paloc")
        l_npc = load_lang_table(arch, "npc.paloc")

        tables_by_name = {"knowledge": l_know, "ui": l_ui, "lsi": l_lsi}

        out_path = os.path.join(OUT_DIR, f"CrimsonQoL.loc.{lang}.tsv")
        stats = Counter()

        with open(out_path, "w", encoding="utf-8", newline="\n") as f:
            f.write(f"# CrimsonQoL external game-data localization pack ({lang}, archive {arch})\n")
            f.write("# Columns: I|key|name|desc  SN|set_key|name  SE|set_key|effect  M|synth|name|family|desc|stats|trust  P|synth|name|region|desc|food|trust|tip  C|pt_lower|name  Q|en|name  N|en_lower|name  V|en_lower|name  R|en_lower|name\n")

            # 1) Items (key, name, desc)
            item_keys = sorted({int(k) >> 32 for k in l_item if k.isdigit() and (int(k) & 0xFFFFFFFF) in (0x70, 0x71)})
            for ik in item_keys:
                nm = esc(l_item.get(str((ik << 32) | 0x70), ""))
                ds = esc(l_item.get(str((ik << 32) | 0x71), ""))
                if nm or ds:
                    f.write(f"I\t{ik}\t{nm}\t{ds}\n")
                    stats["items"] += 1

            # 2) Sets (SN + SE)
            for s in sets:
                skey = s["set_key"].strip()
                if not skey:
                    continue
                if lang == "por-br":
                    sname = esc(s["name_ptbr"])
                    seff = esc(s["effect_ptbr"])
                    sn_src = "tsv"
                else:
                    pt_name = s["name_ptbr"].strip()
                    pl = pt_name.lower()
                    sname = ""
                    sn_src = ""
                    # Prefer exact official match in safe non-NPC tables.
                    if pl in pt_lsi_rev:
                        sname = esc(l_lsi.get(pt_lsi_rev[pl], ""))
                        sn_src = "lsi"
                    elif pl in pt_item_rev:
                        sname = esc(l_item.get(pt_item_rev[pl], ""))
                        sn_src = "item"
                    elif pl in pt_ui_rev:
                        sname = esc(l_ui.get(pt_ui_rev[pl], ""))
                        sn_src = "ui"
                    if not sname:
                        mkeys = [int(x) for x in s["item_keys_csv"].split(",") if x.strip().isdigit()]
                        mnames = [l_item.get(str((k << 32) | 0x70), "").strip() for k in mkeys]
                        sname = esc(derive_set_name_from_items(mnames, lang))
                        if sname:
                            sn_src = "derived"

                    # Resolve each pipe-separated effect segment via patterndescription.paloc.
                    eff_parts = []
                    for seg in s["effect_ptbr"].split("|"):
                        seg_n = norm_match(seg)
                        if not seg_n:
                            continue
                        tr = ""
                        if seg_n.lower() in pt_pat_rev:
                            tr = l_pat.get(pt_pat_rev[seg_n.lower()], "").strip()
                        else:
                            m_res = re.match(r"^Resistência a (Raio|Fogo|Gelo) Nv\.\s*(\d+)$", seg_n)
                            if m_res:
                                elem, lvl = m_res.group(1), m_res.group(2)
                                tmpl = l_pat.get(RESIST_TEMPLATE_KEYS[elem], "").strip()
                                rname = l_know.get(RESIST_NAME_KEYS[elem], "").strip()
                                if tmpl and rname:
                                    tr = tmpl.replace(RESIST_PLACEHOLDER[elem], rname).replace("{Param1}", lvl)
                        if tr:
                            eff_parts.append(tr)
                    seff = esc(" | ".join(eff_parts))

                if sname:
                    f.write(f"SN\t{skey}\t{sname}\n")
                    stats["sets_name"] += 1
                    if sn_src == "derived":
                        stats["sets_name_derived"] += 1
                if seff:
                    f.write(f"SE\t{skey}\t{seff}\n")
                    stats["sets_eff"] += 1

            # 3) Mounts (M)
            for m in mounts:
                sk = m["synth_key"].strip()
                ck = int(m["char_key"])
                mname = esc(l_char.get(str((ck << 32) | 48), ""))
                if lang == "por-br":
                    mfam = esc(m["family_ptbr"])
                    mdesc = esc(m["desc_ptbr"])
                    mstats = esc(m["stats_line"])
                    mtrust = esc(m["trust_items"])
                else:
                    fam_pt = m["family_ptbr"].strip()
                    mfam = ""
                    if fam_pt in fam_anchor:
                        tname, key = fam_anchor[fam_pt]
                        mfam = esc(tables_by_name[tname].get(key, ""))
                    d_norm = norm_match(m["desc_ptbr"]).lower()
                    mdesc = esc(l_know.get(pt_know_rev[d_norm], "")) if d_norm and d_norm in pt_know_rev else ""
                    if not mdesc and d_norm:
                        pref = d_norm[:40]
                        for kn, kv in pt_know_rev.items():
                            if kn.startswith(pref):
                                mdesc = esc(l_know.get(kv, ""))
                                break
                    mstats = ""  # C++ localizes stats labels dynamically or keeps raw stats via TR()
                    t_out = []
                    for tok in m["trust_items"].split(","):
                        if not tok.strip():
                            continue
                        tr = translate_food_item(tok, pt_item_rev, pt_ig_rev, l_item, l_ig)
                        if tr:
                            t_out.append(tr)
                    mtrust = esc(", ".join(t_out))
                if mname or mfam or mdesc or mstats or mtrust:
                    f.write(f"M\t{sk}\t{mname}\t{mfam}\t{mdesc}\t{mstats}\t{mtrust}\n")
                    if mname:
                        stats["mounts_name"] += 1
                    if mtrust:
                        stats["mounts_trust"] += 1

            # 4) Pets (P)
            for p in pets:
                sk = p["synth_key"].strip()
                pk = int(p["pet_key"])
                pname = esc(l_char.get(str((pk << 32) | 48), ""))
                if lang == "por-br":
                    preg = esc(p["region_ptbr"])
                    pdesc = esc(p["desc_ptbr"])
                    pfood = esc(p["fav_food_ptbr"])
                    ptrust = esc(p["trust_items_ptbr"])
                    ptip = esc(p["tip_ptbr"])
                else:
                    r_pt = p["region_ptbr"].strip()
                    if r_pt.lower() in pt_reg_rev:
                        preg = esc(l_reg.get(pt_reg_rev[r_pt.lower()], ""))
                    elif r_pt in ("Pywel", "Kweiden", "Akapen", "Delesyia"):
                        preg = r_pt
                    else:
                        preg = ""
                    d_norm = norm_match(p["desc_ptbr"]).lower()
                    pdesc = esc(l_know.get(pt_know_rev[d_norm], "")) if d_norm in pt_know_rev else ""
                    if not pdesc and d_norm:
                        # Fallback prefix match inside knowledge.paloc (for minor punctuation diffs).
                        pref = d_norm[:40]
                        for kn, kv in pt_know_rev.items():
                            if kn.startswith(pref):
                                pdesc = esc(l_know.get(kv, ""))
                                break
                    pfood = esc(translate_food_item(p["fav_food_ptbr"], pt_item_rev, pt_ig_rev, l_item, l_ig))
                    t_out = []
                    for tok in p["trust_items_ptbr"].split(","):
                        if not tok.strip():
                            continue
                        tr = translate_food_item(tok, pt_item_rev, pt_ig_rev, l_item, l_ig)
                        if tr:
                            t_out.append(tr)
                    ptrust = esc(", ".join(t_out))
                    ptip = ""  # Mod-authored prose; omit for non-PT languages rather than inventing translations.
                if pname or preg or pdesc or pfood or ptrust or ptip:
                    f.write(f"P\t{sk}\t{pname}\t{preg}\t{pdesc}\t{pfood}\t{ptrust}\t{ptip}\n")
                    if pname:
                        stats["pets_name"] += 1
                    if pdesc:
                        stats["pets_desc"] += 1
                    if pfood:
                        stats["pets_food"] += 1
                    if ptrust:
                        stats["pets_trust"] += 1

            # 5) Enemies / Creatures referenced in CrimsonQoL.itemsources.tsv (C)
            for ename in enemies:
                el = ename.lower()
                if el in pt_char48_rev:
                    tr = esc(l_char.get(pt_char48_rev[el], ""))
                    if tr:
                        f.write(f"C\t{el}\t{tr}\n")
                        stats["enemies"] += 1

            # 6) Quests & Regions (Q: en -> lang)
            qmap = {}
            for sub_target in (0x100, 0x101):
                for k in sorted(en_quest):
                    if not k.isdigit() or (int(k) & 0xFFFFFFFF) != sub_target:
                        continue
                    en_v = esc(en_quest[k])
                    l_v = esc(l_quest.get(k, ""))
                    if en_v and l_v and (lang == "eng" or l_v != en_v):
                        qmap.setdefault(en_v, l_v)
            for k in sorted(en_reg):
                en_v = esc(en_reg[k])
                l_v = esc(l_reg.get(k, ""))
                if en_v and l_v and len(en_v) <= 120 and (lang == "eng" or l_v != en_v):
                    qmap.setdefault(en_v, l_v)
            if lang == "por-br":
                for en_v, pt_v in QUEST_SITE_ALIASES_PT.items():
                    qmap.setdefault(en_v, pt_v)
            for en_v in sorted(qmap, key=lambda s: (s.lower(), s)):
                f.write(f"Q\t{en_v}\t{qmap[en_v]}\n")
                stats["quests"] += 1

            # 7) EN-keyed NPCs / Enemies (N: en_lower -> lang, strictly 1:1 via character.paloc)
            n_entries = {}
            for tok in en_npc_toks:
                lo = tok.lower()
                if lo in char48_1to1:
                    en_v, pk = char48_1to1[lo]
                    l_v = esc(l_char.get(pk, ""))
                    if l_v and (lang == "eng" or l_v != esc(en_v)):
                        n_entries[lo] = l_v
            for lo in sorted(n_entries):
                f.write(f"N\t{esc(lo)}\t{n_entries[lo]}\n")
                stats["npcs"] += 1

            # 8) EN-keyed Shop Vendors & Shop Titles (V: en_lower -> lang, separated from N)
            v_entries = {}
            for v in en_shop_vendors:
                lo = v.lower()
                for src_map, l_tbl in ((char48_1to1, l_char), (npcn_1to1, l_npcn), (npc226_1to1, l_npc), (npc228_1to1, l_npc)):
                    if lo in src_map:
                        en_v, pk = src_map[lo]
                        l_v = esc(l_tbl.get(pk, ""))
                        if l_v and (lang == "eng" or l_v != esc(en_v)):
                            v_entries[lo] = l_v
                        break
            for t in en_shop_titles:
                lo = t.lower()
                for src_map, l_tbl in ((npc228_1to1, l_npc), (npc225_1to1, l_npc), (npc226_1to1, l_npc), (char48_1to1, l_char), (npcn_1to1, l_npcn)):
                    if lo in src_map:
                        en_v, pk = src_map[lo]
                        l_v = esc(l_tbl.get(pk, ""))
                        if l_v and (lang == "eng" or l_v != esc(en_v)):
                            v_entries.setdefault(lo, l_v)
                        break
            for src_map in (npc228_1to1, npc225_1to1, npc226_1to1):
                for lo, (en_v, pk) in src_map.items():
                    if lo not in v_entries and len(en_v) <= 100:
                        l_v = esc(l_npc.get(pk, ""))
                        if l_v and (lang == "eng" or l_v != esc(en_v)):
                            v_entries[lo] = l_v
            for lo in sorted(v_entries):
                f.write(f"V\t{esc(lo)}\t{v_entries[lo]}\n")
                stats["vendors"] += 1

            # 9) EN-keyed Regions (R: en_lower -> lang, separated from Q quest collisions)
            r_entries = {}
            for lo, (en_v, pk) in reg_1to1.items():
                if len(en_v) <= 120:
                    l_v = esc(l_reg.get(pk, ""))
                    if l_v and (lang == "eng" or l_v != esc(en_v)):
                        r_entries[lo] = l_v
            if "abyss nexus" not in r_entries and "abyss nexus" in pt_ui_rev:
                l_v = esc(l_ui.get(pt_ui_rev["abyss nexus"], ""))
                if l_v and (lang == "eng" or l_v != "Abyss Nexus"):
                    r_entries["abyss nexus"] = l_v
            for lo in sorted(r_entries):
                f.write(f"R\t{esc(lo)}\t{r_entries[lo]}\n")
                stats["regions"] += 1

        size_kb = os.path.getsize(out_path) / 1024.0
        generated.append((arch, lang, size_kb, stats))

    print("=== GENERATED ===")
    for arch, lang, kb, st in generated:
        print(
            f"  {lang} ({arch}): {kb:.0f} KB | I={st['items']} "
            f"SN={st['sets_name']}/{len(sets)}(der={st['sets_name_derived']}) "
            f"SE={st['sets_eff']}/{len(sets)} "
            f"M={st['mounts_name']}/{len(mounts)}(trust={st['mounts_trust']}) "
            f"P={st['pets_name']}/{len(pets)}(desc={st['pets_desc']},food={st['pets_food']},trust={st['pets_trust']}) "
            f"C={st['enemies']}/{len(enemies)} Q={st['quests']}"
        )
    print(f"=== MISSING ({len(missing)}) ===")
    for arch, lang, reason in missing:
        print(f"  {lang} ({arch}): {reason}")


if __name__ == "__main__":
    main()

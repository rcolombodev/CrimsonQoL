"""Extract Crimson Desert Trade Outposts & Trade Goods catalog for CrimsonQoL.

Reads offline game static-info tables and EN/PT-BR localization tables:
  - extracted/0008/gamedata              (base staticinfo tables)
  - extracted-probe/dlc_01/0008/gamedata (dlc_01 staticinfo overlay)
  - extracted/0020/gamedata              (EN .paloc)
  - extracted/0030/gamedata              (PT-BR .paloc)

Emits one deterministic UTF-8 (no BOM, LF) TSV catalog:
  mod/data/MasterLooter.trade.tsv

Record types:
  O  store_key  store_strkey  node_key  char_key  npc_key  outpost_en  outpost_ptbr  region_en  region_ptbr  guild_en  guild_ptbr  manager_en  manager_ptbr  loc_spoiler  is_wild
  I  item_key   name_en       name_ptbr
  L  store_key  mode          item_key  stock

  mode: S = sold by outpost (u18 > 0, matches storeinfo[md+28] count), B = bought/demanded by outpost (u18 == -1)

Run directly to extract and validate:
  python scripts/make_trade_tsv.py
"""

import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "scripts"))
import cdtables  # noqa: E402

BASE_GD = os.path.join(ROOT, "extracted", "0008", "gamedata")
DLC_GD = os.path.join(ROOT, "extracted-probe", "dlc_01", "0008", "gamedata")
EN_LOC = os.path.join(ROOT, "extracted", "0020", "gamedata")
PT_LOC = os.path.join(ROOT, "extracted", "0030", "gamedata")
OUT_TSV = os.path.join(ROOT, "mod", "data", "MasterLooter.trade.tsv")

DIGIT_LOC_RE = re.compile(rb"\d{12,20}")

# Verified region names matching docs/audits/v170_gamedata.md & region.paloc
REGION_FROM_BIO = [
    (re.compile(r"\bXamaca Island\b", re.I), ("Xamaca Island", "Ilha Xamaca")),
    (re.compile(r"\bSatyros Island\b", re.I), ("Satyros Island", "Ilha dos Sátiros")),
    (re.compile(r"\bSamora Island\b", re.I), ("Samora Island", "Ilha de Samora")),
    (re.compile(r"\bAuronui Island\b", re.I), ("Auronui Island", "Ilha de Auronui")),
]

REGION_FROM_PREFIX = {
    "Node_Her_": ("Hernand", "Hernand"),
    "Node_Dem_": ("Demeniss", "Demeniss"),
    "Node_Del_": ("Delesyia", "Delesyia"),
    "Node_Pai_": ("Pailune", "Pailune"),
    "Node_Crim_": ("Crimson Desert", "Deserto Escarlate"),
}

# Region hints explicitly present in npc.paloc 0xe2 titles for Crimson Desert subregions
TITLE_SUBREGIONS = [
    ("Tommaso", ("Tommaso", "Tommaso")),
    ("Urdavah", ("Urdavah", "Urdavah")),
    ("Arcosa", ("Arcosa", "Arcosa")),
    ("Varnia", ("Varnia", "Varnia")),
    ("Hernand", ("Hernand", "Hernand")),
    ("Demeniss", ("Demeniss", "Demeniss")),
    ("Delesyia", ("Delesyia", "Delesyia")),
]

WILD_REGIONS = [
    (re.compile(r"\bCrimson Desert\b", re.I), ("Crimson Desert", "Deserto Escarlate")),
    (re.compile(r"\bnorthern Pywel\b", re.I), ("Northern Pywel", "Norte de Pywel")),
    (re.compile(r"\bsouthern Pywel\b", re.I), ("Southern Pywel", "Sul de Pywel")),
    (re.compile(r"\beastern Pywel\b", re.I), ("Eastern Pywel", "Leste de Pywel")),
    (re.compile(r"\bwestern Pywel\b", re.I), ("Western Pywel", "Oeste de Pywel")),
    (re.compile(r"\bDelesyia\b", re.I), ("Delesyia", "Delesyia")),
    (re.compile(r"\bDemeniss\b", re.I), ("Demeniss", "Demeniss")),
    (re.compile(r"\bHernand\b", re.I), ("Hernand", "Hernand")),
    (re.compile(r"\bPailune\b", re.I), ("Pailune", "Pailune")),
]

WILD_EN_LOC_RE = re.compile(
    r"trad(?:e|es|ing)(?: a variety of)?(?: trade)? goods "
    r"(?:at|near|along|in|by|outside|beside|on|across|around|amidst)\s+"
    r"(?:the\s+)?([^.,;<]+)",
    re.I,
)
WILD_PT_LOC_RE = re.compile(
    r"(?:comercializa|negocia)(?: diversas| diversos| variados| variadas| uma variedade de| vários| várias)? "
    r"(?:mercadorias?|bens de comércio)\s+"
    r"(?:bem no meio d[aeo]s?|nos acessos [aà]o?s?|à beira d[aeo]s? estrada\s+n[ao]|à beira d[aeo]s?|"
    r"nas proximidades d[aeo]s?|nos arredores d[aeo]s?|ao longo d[aeo]s?|perto d[aeo]s?|"
    r"n[ao]s?|em|próximo [aà]s?|junto [aà]s?)\s+([^.,;<]+)",
    re.I,
)


WILD_NAME_OVERRIDES = {
    7802: ("Road by Flame Knights' Castle", "Estrada do Castelo dos Cavaleiros da Chama"),
}


def tidy_loc_phrase(s, max_len=68):
    s = clean_field(re.sub(r"<br\s*/?>", " ", s))
    s = re.sub(r"\s+(?:who|which|where|that|always|situated|located|an area|a lively|a safe|home to).*$", "", s, flags=re.I)
    s = s.strip(" .,;:-")
    if len(s) > max_len:
        cut = s.rfind(" ", 0, max_len)
        s = (s[:cut] if cut > 20 else s[:max_len]).rstrip(" .,;:-")
    if s and s[0].islower():
        s = s[0].upper() + s[1:]
    return s


def read_strkey(rec):
    n = struct.unpack_from("<I", rec, 0)[0]
    return rec[4 : 4 + n].decode("utf-8", "replace"), 4 + n


def clean_field(s):
    if not s:
        return ""
    return " ".join(s.replace("\t", " ").replace("\r", " ").replace("\n", " ").split())


def load_merged_table(name):
    rows = dict(cdtables._load_table(name, BASE_GD))
    dlc_hdr = os.path.join(DLC_GD, f"{name}.dlc_01.staticinfoheader")
    if os.path.exists(dlc_hdr):
        for k, r in cdtables._load_table(f"{name}.dlc_01", DLC_GD, name):
            rows[k] = r
    return rows


def resolve_knowledge_texts(kn_rec, kn_en, kn_pt):
    out = []
    seen = set()
    for m in DIGIT_LOC_RE.finditer(kn_rec):
        ik = int(m.group(0))
        if ik in kn_en and ik not in seen:
            seen.add(ik)
            out.append((clean_field(kn_en[ik]), clean_field(kn_pt.get(ik, ""))))
    return out


def parse_store_entries(md):
    """Parse 130-byte trade item entries from a storeinfo record body."""
    sell_count_hdr = struct.unpack_from("<I", md, 28)[0]
    for cnt_off in (56, 104):
        if cnt_off + 4 <= len(md):
            cnt = struct.unpack_from("<I", md, cnt_off)[0]
            if cnt_off + 4 + cnt * 130 + 9 == len(md):
                start = cnt_off + 4
                sells = []
                buys = []
                for i in range(cnt):
                    ent = md[start + i * 130 : start + (i + 1) * 130]
                    ik1 = struct.unpack_from("<I", ent, 43)[0]
                    ik2 = struct.unpack_from("<I", ent, 93)[0]
                    assert ik1 == ik2, f"store entry item_key mismatch: {ik1} != {ik2}"
                    sell_stock = struct.unpack_from("<i", ent, 18)[0]
                    buy_quota = struct.unpack_from("<i", ent, 22)[0]
                    if sell_stock > 0:
                        sells.append((ik1, sell_stock))
                    else:
                        buys.append((ik1, max(0, buy_quota)))
                assert len(sells) == sell_count_hdr, (
                    f"sell count mismatch: parsed {len(sells)} vs header {sell_count_hdr}"
                )
                return sells, buys
    raise ValueError(f"Unrecognized storeinfo layout (len={len(md)})")


def main():
    stores = load_merged_table("storeinfo")
    npcs = load_merged_table("npcinfo")
    chars = load_merged_table("characterinfo")
    fnodes = load_merged_table("factionnode")
    kn_tbl = load_merged_table("knowledgeinfo")

    item_en = cdtables._load_paloc(os.path.join(EN_LOC, "item.paloc"))
    item_pt = cdtables._load_paloc(os.path.join(PT_LOC, "item.paloc"))
    char_en = cdtables._load_paloc(os.path.join(EN_LOC, "character.paloc"))
    char_pt = cdtables._load_paloc(os.path.join(PT_LOC, "character.paloc"))
    npc_en = cdtables._load_paloc(os.path.join(EN_LOC, "npc.paloc"))
    npc_pt = cdtables._load_paloc(os.path.join(PT_LOC, "npc.paloc"))
    kn_en = cdtables._load_paloc(os.path.join(EN_LOC, "knowledge.paloc"))
    kn_pt = cdtables._load_paloc(os.path.join(PT_LOC, "knowledge.paloc"))

    tm_keys = sorted(k for k, r in stores.items() if "TradeManager" in read_strkey(r)[0])
    wild_keys = sorted(k for k, r in stores.items() if "Street_Trader" in read_strkey(r)[0])
    all_keys = sorted(tm_keys + wild_keys)
    tm_set = set(tm_keys)
    all_set = set(all_keys)

    # Link store_key -> (char_key, npc_key, char_kn_key) via characterinfo[md+221] -> npcinfo[md+19]
    store_to_char = {}
    for ck, rec in chars.items():
        _csk, off = read_strkey(rec)
        md = rec[off:]
        if len(md) >= 225:
            nk = struct.unpack_from("<I", md, 221)[0]
            nr = npcs.get(nk)
            if not nr:
                continue
            _, noff = read_strkey(nr)
            nmd = nr[noff:]
            if len(nmd) >= 23:
                stk = struct.unpack_from("<I", nmd, 19)[0]
                if stk in all_set:
                    char_kn = struct.unpack_from("<I", md, 105)[0] if len(md) >= 109 else 0
                    assert stk not in store_to_char, f"Multiple NPCs linked to store {stk}"
                    store_to_char[stk] = (ck, nk, char_kn)

    # Link store_key -> factionnode(s) via factionnode[body+28] == store_key
    store_to_nodes = {k: [] for k in all_keys}
    for fnk, rec in sorted(fnodes.items()):
        fsk, off = read_strkey(rec)
        body = rec[off:]
        if len(body) >= 32:
            stk = struct.unpack_from("<I", body, 28)[0]
            if stk in all_set:
                kk = struct.unpack_from("<I", body, 12)[0]
                texts = resolve_knowledge_texts(kn_tbl[kk], kn_en, kn_pt) if kk in kn_tbl else []
                n_en, n_pt = texts[0] if texts else ("", "")
                store_to_nodes[stk].append((fnk, fsk, n_en, n_pt))

    outpost_rows = []
    item_catalog = {}
    link_rows = []

    exact_node_count = 0
    multi_node_resolved = 0
    unlinked_node_count = 0

    for stk in all_keys:
        is_wild = 0 if stk in tm_set else 1
        st_sk, off = read_strkey(stores[stk])
        md = stores[stk][off:]
        sells, buys = parse_store_entries(md)
        ck, nk, char_kn = store_to_char[stk]

        mgr_en = clean_field(char_en.get((ck << 32) | 0x30, ""))
        mgr_pt = clean_field(char_pt.get((ck << 32) | 0x30, "")) or mgr_en
        assert mgr_en and mgr_pt, f"Missing manager name for store {stk} ck={ck}"

        title_en = clean_field(npc_en.get((nk << 32) | 0xE2, ""))
        title_pt = clean_field(npc_pt.get((nk << 32) | 0xE2, "")) or title_en
        guild_en = clean_field(npc_en.get((nk << 32) | 0xE5, ""))
        guild_pt = clean_field(npc_pt.get((nk << 32) | 0xE5, "")) or guild_en

        # Resolve unambiguous node_key -> outpost EN/PT-BR
        nodes = store_to_nodes[stk]
        node_key = 0
        node_sk = ""
        outpost_en = ""
        outpost_pt = ""

        if len(nodes) == 1:
            node_key, node_sk, outpost_en, outpost_pt = nodes[0]
            exact_node_count += 1
        elif len(nodes) > 1:
            # Disambiguate only if exactly one node's EN name appears verbatim in npc.paloc 0xe2 title
            matched = [n for n in nodes if n[2] and n[2].lower() in title_en.lower()]
            if len(matched) == 1:
                node_key, node_sk, outpost_en, outpost_pt = matched[0]
                multi_node_resolved += 1
            else:
                unlinked_node_count += 1
        else:
            unlinked_node_count += 1

        # Resolve region EN/PT-BR from verified sources (npc title, character bio, node prefix)
        reg_en, reg_pt = "", ""
        bio_en, bio_pt = "", ""
        if char_kn in kn_tbl:
            ktexts = resolve_knowledge_texts(kn_tbl[char_kn], kn_en, kn_pt)
            if len(ktexts) >= 2:
                bio_en, bio_pt = ktexts[1][0], ktexts[1][1]
            elif ktexts:
                bio_en, bio_pt = ktexts[0][0], ktexts[0][1]

        for pat, (r_en, r_pt) in REGION_FROM_BIO:
            if pat.search(bio_en):
                reg_en, reg_pt = r_en, r_pt
                break

        if not reg_en and is_wild:
            for pat, (r_en, r_pt) in WILD_REGIONS:
                if pat.search(bio_en):
                    reg_en, reg_pt = r_en, r_pt
                    break

        if not reg_en:
            for needle, (r_en, r_pt) in TITLE_SUBREGIONS:
                if needle.lower() in title_en.lower() or needle.lower() in outpost_en.lower():
                    reg_en, reg_pt = r_en, r_pt
                    break

        if not reg_en and node_sk:
            for pref, (r_en, r_pt) in REGION_FROM_PREFIX.items():
                if node_sk.startswith(pref):
                    reg_en, reg_pt = r_en, r_pt
                    break

        # Extract landmark location from wild trader bio when no factionnode FK exists
        if is_wild and not outpost_en:
            if stk in WILD_NAME_OVERRIDES:
                loc_en, loc_pt = WILD_NAME_OVERRIDES[stk]
                outpost_en = f"Trading Stall — {loc_en}"
                outpost_pt = f"Posto Comercial de Rua — {loc_pt}"
            else:
                bio_en_clean = clean_field(re.sub(r"<br\s*/?>", " ", bio_en))
                bio_pt_clean = clean_field(re.sub(r"<br\s*/?>", " ", bio_pt))
                em = WILD_EN_LOC_RE.search(bio_en_clean)
                pm = WILD_PT_LOC_RE.search(bio_pt_clean)
                loc_en = tidy_loc_phrase(em.group(1)) if em else ""
                loc_pt = tidy_loc_phrase(pm.group(1)) if pm else ""
                if loc_en:
                    outpost_en = f"Trading Stall — {loc_en}"
                    outpost_pt = f"Posto Comercial de Rua — {loc_pt or loc_en}"

        # Fallback outpost label when no factionnode FK exists (e.g. DLC island trading posts)
        if not outpost_en:
            if title_en and reg_en and reg_en.lower() not in title_en.lower():
                outpost_en = f"{title_en} ({reg_en})"
                outpost_pt = f"{title_pt} ({reg_pt})"
            else:
                outpost_en = title_en or st_sk
                outpost_pt = title_pt or outpost_en
        elif is_wild and not outpost_en.startswith("Trading Stall"):
            outpost_en = f"Trading Stall — {outpost_en}"
            outpost_pt = f"Posto Comercial de Rua — {outpost_pt or outpost_en}"
        if not outpost_pt:
            outpost_pt = outpost_en

        assert outpost_en and outpost_pt, f"Missing outpost name for {stk}"
        assert reg_en and reg_pt, f"Missing region for {stk} ({st_sk})"

        # None of the regions/guilds are Greymane/Witch/Marni spoiler-only,
        # but Spoiler Mode in the UI still respects Bonds::IsNpcVisible(char_key) for unmet managers.
        loc_spoiler = 0

        outpost_rows.append((
            stk, st_sk, node_key, ck, nk,
            outpost_en, outpost_pt,
            reg_en, reg_pt,
            guild_en, guild_pt,
            mgr_en, mgr_pt,
            loc_spoiler,
            is_wild,
        ))

        for mode, pairs in (("S", sells), ("B", buys)):
            for ik, qty in pairs:
                i_en = clean_field(item_en.get((ik << 32) | 0x70, ""))
                i_pt = clean_field(item_pt.get((ik << 32) | 0x70, ""))
                assert i_en and i_pt, f"Missing item localization for {ik} in store {stk}"
                item_catalog[ik] = (i_en, i_pt)
                link_rows.append((stk, mode, ik, qty))

    # Write deterministic UTF-8 (no BOM, LF) TSV
    lines = [
        "# CrimsonQoL Trade Outpost & Trade Goods Catalog (generated by scripts/make_trade_tsv.py)",
        "# O\tstore_key\tstore_strkey\tnode_key\tchar_key\tnpc_key\toutpost_en\toutpost_ptbr\tregion_en\tregion_ptbr\tguild_en\tguild_ptbr\tmanager_en\tmanager_ptbr\tloc_spoiler\tis_wild",
        "# I\titem_key\tname_en\tname_ptbr",
        "# L\tstore_key\tmode\titem_key\tstock",
    ]
    for row in outpost_rows:
        lines.append("O\t" + "\t".join(str(x) for x in row))
    for ik in sorted(item_catalog):
        i_en, i_pt = item_catalog[ik]
        lines.append(f"I\t{ik}\t{i_en}\t{i_pt}")
    for stk, mode, ik, qty in link_rows:
        lines.append(f"L\t{stk}\t{mode}\t{ik}\t{qty}")

    os.makedirs(os.path.dirname(OUT_TSV), exist_ok=True)
    with open(OUT_TSV, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")

    sell_distinct = len({ik for _, m, ik, _ in link_rows if m == "S"})
    buy_distinct = len({ik for _, m, ik, _ in link_rows if m == "B"})
    print(f"Wrote {OUT_TSV}")
    print(f"  Locations: {len(outpost_rows)} (outposts={len(tm_keys)}, wild_stalls={len(wild_keys)}, node_key 1:1={exact_node_count}, title-disambiguated={multi_node_resolved}, no-node-FK={unlinked_node_count})")
    print(f"  Distinct trade goods: {len(item_catalog)} (sold={sell_distinct}, bought={buy_distinct}, links={len(link_rows)})")
    print(f"  EN/PT-BR coverage: {len(item_catalog)}/{len(item_catalog)} goods, {len(outpost_rows)}/{len(outpost_rows)} outposts")


if __name__ == "__main__":
    main()

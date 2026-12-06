"""Export official PT-BR quest and quest-group translations from game .paloc files.

Reads English strings from extracted/0020/gamedata/quest.paloc (and region.paloc
for fort/location quest targets) and Brazilian Portuguese strings from
extracted/0030/gamedata/, writing mod/data/MasterLooter.questptbr.tsv as
UTF-8 without BOM (columns: en<TAB>ptbr).
"""

import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from cdtables import EXTRACTED, LOCDIR, load_paloc  # noqa: E402

PT_LOCDIR = os.path.join(EXTRACTED, "0030", "gamedata")
OUT = os.path.join(ROOT, "mod", "data", "MasterLooter.questptbr.tsv")

# Older/site quest titles used in itemsources.tsv mapped to their official PT-BR names from quest.paloc.
SITE_ALIASES = {
    "Ronnie's Special Bar Snack": "Petisco Especial de Ronnie",
    "Pirate Ship: Faunus": "Navio Pirata Faunus",
    "Pirate Ship: The Black Curved Blade": "Navio Pirata Cimitarra Negra",
    "Pirate Ship: The Bloodied Stake": "Navio Pirata Estaca Ensanguentada",
    "Pirate Ship: The Devils' Plunder": "Navio Pirata Pilhagem Demon\u00edaca",
    "Pirate Ship: The Grim Wind": "Navio Pirata: Vento Negro",
    "Pirate Ship: The Scarlet Widow": "Navio Pirata: Vi\u00fava Escarlate",
    "Pirate Ship: The Vengeance": "Navio Pirata Vingan\u00e7a do Oceano",
}


def clean(s):
    return s.replace("\t", " ").replace("\r", "").replace("\n", " ").strip()


def main():
    en_q = load_paloc(os.path.join(LOCDIR, "quest.paloc"))
    pt_q = load_paloc(os.path.join(PT_LOCDIR, "quest.paloc"), dlc=False)

    mapping = {}
    # Prefer quest group (0x100) and quest title (0x101) entries.
    for sub_target in (0x100, 0x101):
        for k in sorted(en_q):
            if (k & 0xFFFFFFFF) != sub_target:
                continue
            en = clean(en_q[k])
            pt = clean(pt_q.get(k, ""))
            if en and pt and en != pt:
                mapping.setdefault(en, pt)

    # Supplement with region names (e.g., "Fort Perwin" -> "Forte de Perwin") for battle/blockade quest entries.
    en_r = load_paloc(os.path.join(LOCDIR, "region.paloc"))
    pt_r = load_paloc(os.path.join(PT_LOCDIR, "region.paloc"), dlc=False)
    for k in sorted(en_r):
        en = clean(en_r[k])
        pt = clean(pt_r.get(k, ""))
        if en and pt and en != pt and len(en) <= 120:
            mapping.setdefault(en, pt)

    for en, pt in SITE_ALIASES.items():
        mapping.setdefault(en, pt)

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write("en\tptbr\n")
        for en in sorted(mapping, key=lambda s: (s.lower(), s)):
            f.write(f"{en}\t{mapping[en]}\n")

    print(f"Wrote {len(mapping)} quest/region PT-BR entries to {os.path.relpath(OUT, ROOT)}")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Generate mod/src/loot/knowledge_aliases.h from extracted/0008/gamedata/.

Reads iteminfo.staticinfo* (inspect_data_list[*].reward_knowledge_info),
knowledgeinfo.staticinfo*, and mod/dist/CrimsonQoL.items.tsv (for item tags).

Rules:
- Source field: ONLY iteminfo.inspect_data_list[*].reward_knowledge_info.
  Never uses iteminfo.knowledge_info (collection props / world props).
- Included item set: items carrying any of the 10 readable/recipe tags
  (recipe-food, recipe-potion, recipe-furniture, recipe-abyss-gear,
   recipe-vehicle, recipe-book, book, skill-book, poster, document)
  PLUS the 5 unique 1-to-1 keepsake items (1002526, 1002566, 1002582, 1002588, 1003257).
- Strictly excludes:
  - Any knowledgeKey shared by >1 item across the entire iteminfo table
    (currently 4 keys: 1002741, 1002333, 1003098, 1000532).
  - Any Knowledge_Collection_Prop_* key (defense-in-depth).
- Multi-reward items (>1 non-colliding reward_knowledge_info on distinct pages):
  emitted into kMultiKnowledgeItems / kMultiKnowledgeKeys and matched ONLY when
  ALL of the item's non-colliding reward_knowledge_info keys are learned.
"""

from __future__ import annotations

import csv
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
import cdtables  # noqa: E402

OUT_HEADER = ROOT / "mod" / "src" / "loot" / "knowledge_aliases.h"
ITEMS_TSV_DATA = ROOT / "mod" / "data" / "CrimsonQoL.items.tsv"
ITEMS_TSV = ITEMS_TSV_DATA if ITEMS_TSV_DATA.exists() else (ROOT / "mod" / "dist" / "CrimsonQoL.items.tsv")

TARGET_TAGS = {
    "recipe-food",
    "recipe-potion",
    "recipe-furniture",
    "recipe-abyss-gear",
    "recipe-vehicle",
    "recipe-book",
    "book",
    "skill-book",
    "poster",
    "document",
}
EXTRA_KEEPSAKE_ITEMS = {1002526, 1002566, 1002582, 1002588, 1003257}
# Explicitly excluded colliding keys (defense-in-depth in addition to global iteminfo collision scan):
# 1006904 = Knowledge_gimmick_tool_paper_flyer_0002
EXPLICIT_EXCLUDED_KNOWLEDGE = {1006904}
# Verified 1-to-1 item_use_info_list -> itemuseinfo -> knowledgeinfo mappings
# for use-immediately bank permits (KnowledgeManager +0x150):
#   1001762 (License_Operation_HernandBank)     -> itemuseinfo[1009227] -> knowledgeinfo[1000698] (Knowledge_Bank_License)
#   1004546 (License_Operation_CopperPaperBank) -> itemuseinfo[1009228] -> knowledgeinfo[1005384] (Knowledge_Bank_License_CopperPaper)
EXPLICIT_ITEM_USE_KNOWLEDGE = (
    (1000698, 1001762),
    (1005384, 1004546),
)


def main() -> int:
    _alt_base = ROOT / "extracted-probe" / "0008" / "gamedata"
    _alt_dlc = ROOT / "extracted-probe" / "dlc_01" / "0008" / "gamedata"
    if _alt_base.exists():
        cdtables.GAMEDATA = str(_alt_base)
    if _alt_dlc.exists():
        cdtables.DLC_GAMEDATA = str(_alt_dlc)
    k_rows = cdtables.load_table("knowledgeinfo", dlc=True)
    k_key_to_str = {k: cdtables.Reader(rec).cstr() for k, rec in k_rows}
    k_str_to_key = {v: k for k, v in k_key_to_str.items()}

    tsv_tags: dict[int, set[str]] = {}
    tsv_sk: dict[int, str] = {}
    with ITEMS_TSV.open(encoding="utf-8") as f:
        for row in csv.DictReader(f, delimiter="\t"):
            ik = int(row["key"])
            tsv_tags[ik] = set(row["tags"].split()) if row["tags"] else set()
            tsv_sk[ik] = row["string_key"]

    items_parsed, bad = cdtables.parse_all_items()
    if bad:
        raise RuntimeError(f"parse_all_items had {len(bad)} errors")

    # 1. Compute global collision set across ALL iteminfo rows (not just target tags).
    global_k_to_items: dict[int, set[int]] = defaultdict(set)
    item_rewards: dict[int, list[int]] = {}
    item_knowledge_info: dict[int, int] = {}
    for it in items_parsed:
        item_key = int(it["key"])
        ki = int(it.get("knowledge_info", 0))
        if ki:
            item_knowledge_info[item_key] = ki
        rws: list[int] = []
        for ins in it.get("inspect_data_list", []):
            rk = int(ins.get("reward_knowledge_info", 0))
            if rk and rk not in rws:
                rws.append(rk)
                global_k_to_items[rk].add(item_key)
        if rws:
            item_rewards[item_key] = rws

    colliding_k = {rk for rk, ikeys in global_k_to_items.items() if len(ikeys) > 1} | EXPLICIT_EXCLUDED_KNOWLEDGE
    prop_k = {rk for rk, s in k_key_to_str.items() if s.startswith("Knowledge_Collection_Prop_")}

    # 2. Partition included items into single-key 1-to-1 vs multi-key ALL-required.
    singles: list[tuple[int, int]] = []  # (knowledgeKey, itemKey)
    multis: list[tuple[int, list[int]]] = []  # (itemKey, sorted [knowledgeKeys])

    for item_key, rws in item_rewards.items():
        tags = tsv_tags.get(item_key, set())
        if not ((tags & TARGET_TAGS) or (item_key in EXTRA_KEEPSAKE_ITEMS)):
            continue
        clean = sorted(rk for rk in rws if rk in k_key_to_str and rk not in colliding_k and rk not in prop_k)
        if not clean:
            continue
        if len(clean) == 1:
            singles.append((clean[0], item_key))
        else:
            multis.append((item_key, clean))

    # 2b. Add 1-to-1 Visione_Chip_* memory fragments (Knowledge_<string_key> == iteminfo.knowledge_info).
    used_k = {k for k, _ in singles} | {k for _, ks in multis for k in ks}
    used_i = {i for _, i in singles} | {i for i, _ in multis}
    vc_count = 0
    for item_key, sk in tsv_sk.items():
        if not sk.startswith("Visione_Chip_"):
            continue
        kk = k_str_to_key.get("Knowledge_" + sk, 0)
        if not kk or kk in colliding_k or kk in prop_k or kk in used_k or item_key in used_i:
            continue
        if item_key in item_knowledge_info and item_knowledge_info[item_key] != kk:
            continue
        singles.append((kk, item_key))
        used_k.add(kk)
        used_i.add(item_key)
        vc_count += 1

    # 2c. Add verified 1-to-1 item_use_info_list bank permit mappings.
    for kk, item_key in EXPLICIT_ITEM_USE_KNOWLEDGE:
        if kk not in k_key_to_str or kk in colliding_k or kk in prop_k or kk in used_k or item_key in used_i:
            raise RuntimeError(f"EXPLICIT_ITEM_USE_KNOWLEDGE entry ({kk}, {item_key}) invalid or colliding")
        singles.append((kk, item_key))
        used_k.add(kk)
        used_i.add(item_key)

    singles.sort(key=lambda pair: pair[0])
    multis.sort(key=lambda pair: pair[0])

    # Sanity assertions: strictly unique knowledgeKeys and strictly unique itemKeys.
    all_kkeys = [k for k, _ in singles] + [k for _, ks in multis for k in ks]
    all_ikeys = [i for _, i in singles] + [i for i, _ in multis]
    assert len(all_kkeys) == len(set(all_kkeys)), "duplicate knowledgeKey detected"
    assert len(all_ikeys) == len(set(all_ikeys)), "duplicate itemKey detected"
    assert not (set(all_kkeys) & colliding_k), "colliding key leaked"
    assert not (set(all_kkeys) & prop_k), "collection prop key leaked"

    flat_multi_keys: list[int] = []
    multi_descriptors: list[tuple[int, int, int]] = []
    for item_key, ks in multis:
        off = len(flat_multi_keys)
        flat_multi_keys.extend(ks)
        multi_descriptors.append((item_key, off, len(ks)))

    lines: list[str] = [
        "#pragma once",
        "// Auto-generated by scripts/gen_knowledge_aliases.py from extracted-probe/0008/gamedata/ (base + dlc_01).",
        "// Strictly 1-to-1 inspect_data_list[*].reward_knowledge_info -> itemKey mappings",
        "// for KnowledgeManager (+0x150) auto-sync.",
        f"//   Single-key 1-to-1 items : {len(singles)} ({len(singles)} knowledge keys)",
        f"//   Multi-key ALL-req items : {len(multis)} ({len(flat_multi_keys)} knowledge keys)",
        f"//   Total mapped items      : {len(all_ikeys)} ({len(all_kkeys)} unique knowledge keys)",
        f"// Excludes all {len(colliding_k)} colliding keys ({', '.join(str(k) for k in sorted(colliding_k))}) and all",
        "// iteminfo.knowledge_info / Knowledge_Collection_Prop_* keys.",
        "#include <algorithm>",
        "#include <cstddef>",
        "#include <cstdint>",
        "#include <cstring>",
        "#include <vector>",
        "",
        "namespace ml::knowledge",
        "{",
        "    struct KnowledgeItemPair",
        "    {",
        "        uint32_t knowledgeKey;",
        "        uint32_t itemKey;",
        "    };",
        "",
        "    struct MultiKnowledgeItem",
        "    {",
        "        uint32_t itemKey;",
        "        uint16_t offset;",
        "        uint16_t count;",
        "    };",
        "",
        f"    inline constexpr KnowledgeItemPair kSingleKnowledgeToItem[{len(singles)}] = {{",
    ]

    for i in range(0, len(singles), 4):
        chunk = singles[i : i + 4]
        row = " ".join(f"{{ {k}u, {it}u }}," for k, it in chunk)
        lines.append(f"        {row}")
    lines.append("    };")
    lines.append("")

    lines.append(f"    inline constexpr uint32_t kMultiKnowledgeKeys[{len(flat_multi_keys)}] = {{")
    for i in range(0, len(flat_multi_keys), 8):
        chunk = flat_multi_keys[i : i + 8]
        row = " ".join(f"{k}u," for k in chunk)
        lines.append(f"        {row}")
    lines.append("    };")
    lines.append("")

    lines.append(f"    inline constexpr MultiKnowledgeItem kMultiKnowledgeItems[{len(multi_descriptors)}] = {{")
    for i in range(0, len(multi_descriptors), 4):
        chunk = multi_descriptors[i : i + 4]
        row = " ".join(f"{{ {it}u, {off}u, {cnt}u }}," for it, off, cnt in chunk)
        lines.append(f"        {row}")
    lines.append("    };")
    lines.append("")

    lines.extend([
        "    inline uint32_t LookupSingleItemKey(uint32_t knowledgeKey)",
        "    {",
        "        if (!knowledgeKey) return 0u;",
        "        const auto* begin = kSingleKnowledgeToItem;",
        "        const auto* end   = kSingleKnowledgeToItem + (sizeof(kSingleKnowledgeToItem) / sizeof(kSingleKnowledgeToItem[0]));",
        "        const auto* it    = std::lower_bound(begin, end, knowledgeKey,",
        "            [](const KnowledgeItemPair& e, uint32_t key) { return e.knowledgeKey < key; });",
        "        return (it != end && it->knowledgeKey == knowledgeKey) ? it->itemKey : 0u;",
        "    }",
        "",
        "    // Pure resolver: maps a set of learned uint32_t knowledgeKeys to unique",
        "    // Checklist itemKeys. Single-key items match directly; multi-page items",
        "    // match only when ALL of their non-colliding reward keys are learned.",
        "    inline std::vector<uint32_t> ResolveLearnedKnowledgeItemKeys(const uint32_t* learnedKeys, size_t count)",
        "    {",
        "        std::vector<uint32_t> out;",
        "        if (!learnedKeys || count == 0) return out;",
        "",
        "        std::vector<uint32_t> sorted;",
        "        sorted.reserve(count);",
        "        for (size_t i = 0; i < count; ++i)",
        "        {",
        "            if (learnedKeys[i]) sorted.push_back(learnedKeys[i]);",
        "        }",
        "        if (sorted.empty()) return out;",
        "        std::sort(sorted.begin(), sorted.end());",
        "        sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());",
        "",
        "        for (uint32_t k : sorted)",
        "        {",
        "            const uint32_t itemKey = LookupSingleItemKey(k);",
        "            if (itemKey) out.push_back(itemKey);",
        "        }",
        "",
        "        for (const MultiKnowledgeItem& m : kMultiKnowledgeItems)",
        "        {",
        "            bool allLearned = (m.count > 0);",
        "            for (uint16_t j = 0; j < m.count; ++j)",
        "            {",
        "                const uint32_t reqKey = kMultiKnowledgeKeys[m.offset + j];",
        "                if (!std::binary_search(sorted.begin(), sorted.end(), reqKey))",
        "                {",
        "                    allLearned = false;",
        "                    break;",
        "                }",
        "            }",
        "            if (allLearned) out.push_back(m.itemKey);",
        "        }",
        "",
        "        std::sort(out.begin(), out.end());",
        "        out.erase(std::unique(out.begin(), out.end()), out.end());",
        "        return out;",
        "    }",
        "",
        "    // Strict string-key fallback for learned recipe knowledge rows whose",
        "    // numeric knowledgeKey is absent from the static table (e.g. DLC",
        "    // Recipe_Item_Skill_AbyssGear_* blueprints when extracted-dlc_01 is",
        "    // unavailable). Verified 293/293 matches with 0 false positives across",
        "    // base iteminfo inspect_data_list[*].reward_knowledge_info.",
        "    inline const char* ResolveRecipeKnowledgeStringKey(const char* knowStringKey)",
        "    {",
        "        if (!knowStringKey || !knowStringKey[0]) return nullptr;",
        "        if (std::strncmp(knowStringKey, \"Knowledge_Collection_Prop_\", 26) == 0) return nullptr;",
        "        if (std::strncmp(knowStringKey, \"Knowledge_Recipe_\", 17) != 0) return nullptr;",
        "        return knowStringKey + 10; // \"Recipe_...\"",
        "    }",
        "",
        "    inline bool IsRecipeKnowledgeTargetClass(const char* klass)",
        "    {",
        "        if (!klass || !klass[0]) return false;",
        "        return std::strcmp(klass, \"recipe-abyss-gear\") == 0 ||",
        "               std::strcmp(klass, \"recipe-food\") == 0 ||",
        "               std::strcmp(klass, \"recipe-potion\") == 0 ||",
        "               std::strcmp(klass, \"recipe-furniture\") == 0 ||",
        "               std::strcmp(klass, \"recipe-vehicle\") == 0 ||",
        "               std::strcmp(klass, \"recipe-book\") == 0;",
        "    }",
        "}",
        "",
    ])

    OUT_HEADER.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    print(f"Wrote {OUT_HEADER}")
    print(f"  colliding keys excluded : {sorted(colliding_k)}")
    print(f"  single-key items        : {len(singles)} ({len(singles)} pairs)")
    print(f"  multi-key items         : {len(multis)} ({len(flat_multi_keys)} required keys)")
    print(f"  total unique items      : {len(all_ikeys)}")
    print(f"  total unique know keys  : {len(all_kkeys)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

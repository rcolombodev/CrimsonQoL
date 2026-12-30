"""Extract Crimson Desert Vínculos / Bonds catalogs for CrimsonQoL (Option 3).

Reads offline game static-info tables and EN/PT-BR localization tables:
  - extracted/0008/gamedata              (base staticinfo tables)
  - extracted-probe/dlc_01/0008/gamedata (dlc_01 staticinfo overlay)
  - extracted/0020/gamedata              (EN .paloc)
  - extracted/0030/gamedata              (PT-BR .paloc)

Emits four deterministic UTF-8 (no BOM, LF) TSV catalogs under mod/data/:
  1. mod/data/MasterLooter.bonds.tsv          (all deduplicated Trust/Affinity unique named NPCs)
  2. mod/data/MasterLooter.bondsynergies.tsv  (153 Friendly/Hostile pairs)
  3. mod/data/MasterLooter.bondskills.tsv     (management worker skills 66002..66066)
  4. mod/data/MasterLooter.bondrewards.tsv    (0x00000800 Trust gift rewards: unique/witch/class pools)

Run directly to extract and validate:
  python scripts/make_bonds_tsv.py
"""

import os
import re
import struct
import sys
from collections import Counter, defaultdict

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "scripts"))
import cdtables  # noqa: E402
import dropsets  # noqa: E402

BASE_GD = os.path.join(ROOT, "extracted", "0008", "gamedata")
DLC_GD = os.path.join(ROOT, "extracted-probe", "dlc_01", "0008", "gamedata")
EN_LOC = os.path.join(ROOT, "extracted", "0020", "gamedata")
PT_LOC = os.path.join(ROOT, "extracted", "0030", "gamedata")

OUT_BONDS = os.path.join(ROOT, "mod", "data", "MasterLooter.bonds.tsv")
OUT_SYNERGIES = os.path.join(ROOT, "mod", "data", "MasterLooter.bondsynergies.tsv")
OUT_SKILLS = os.path.join(ROOT, "mod", "data", "MasterLooter.bondskills.tsv")
OUT_REWARDS = os.path.join(ROOT, "mod", "data", "MasterLooter.bondrewards.tsv")

# Role bitmask flags in MasterLooter.bonds.tsv
ROLE_EMPLOY = 1            # Npc_Employ interaction
ROLE_SKILL_WORKER = 2      # Single-block management skill worker
ROLE_GREYMANE_COMRADE = 4  # Greymane Comrade (1-skill per level-up slot)
ROLE_NOTABLE = 8           # Notable NPC with management buff (sub 0x35/0x36)
ROLE_SYNERGY_ONLY = 16     # Appears only in npcfriendlyinfo.dlc_01
ROLE_NAMED_NPC = 32        # Expanded Trust/Affinity-capable unique named NPC
ROLE_CHEAT_ONLY = 64       # Unrecruitable in normal play (recruitable only via cheat/debug)
ROLE_SHOPKEEPER = 128      # Active vendor linked via characterinfo[md+221] -> npcinfo[md+19] -> storeinfo (item_cnt>0, excl. Store_Dev)
ROLE_UNRECRUITABLE = 256   # Explicitly/natively unrecruitable (md[39]==1 Witches + Varis 164020 + flashback/story-only inactive NPCs)

# Unambiguous region overrides verified via storeinfo prefix, factionnode, charactergroupinfo, and EN/PT-BR region.paloc
UNAMBIGUOUS_REGION_OVERRIDES = {
    1000418: ("Pailune",         "Pailune"),              # CharacterGroup_Pailune_NHM_Citizen
    1000514: ("Demeniss",        "Demeniss"),             # Store_GL_Dem_TradeManager
    1000629: ("Urdavah",         "Urdavah"),              # NHM_Unique_Urdavah_Assistant_2
    1000637: ("Delesyia",        "Delesyia"),             # NHM_Unique_Delesyia_Assistant_4
    1000639: ("Dewhaven",        "Recanto do Orvalho"),   # NHM_Unique_Dewhaven_Assistant_5
    1000808: ("Delesyia",        "Delesyia"),             # Store_Scholar_Contribution
    1000847: ("Calphade",        "Calphade"),             # CharacterGroup_Soldier_UnyieldingShields + Faction_ShieldLanford
    1001380: ("Demeniss",        "Demeniss"),             # Store_Byron_ContactOffice + Node_Dem_WindmereManor_Byron
    1001579: ("Hernand",         "Hernand"),              # Store_Halsius_BlackMarket + Node_Her_HalsiusHospital
    1001603: ("Hernand",         "Hernand"),              # Faction_Celeste_Hernand + Store_Her_ContactOffice
    1001621: ("Hernand",         "Hernand"),              # Store_Bluemont_ContactOffice + Node_Her_BluemontManor_Rupert
    1001656: ("Demeniss",        "Demeniss"),             # Store_Ellimoor_1_ContactOffice + Node_Dem_BrookfieldManor_Elemore
    1001657: ("Demeniss",        "Demeniss"),             # Store_Marcella_ContactOffice + Node_Dem_SungroveManor_Marcella
    1002094: ("Pororin Forest",  "Floresta de Pororin"),  # Store_Por_Dye_00 + Node_Her_PororinVillage
    1003647: ("Pailune",         "Pailune"),              # Store_Pai_4_Fishing
    1004898: ("Samora Island",   "Ilha de Samora"),       # Store_Samora_Relic_Shop
    1004900: ("Satyros Island",  "Ilha dos Sátiros"),     # Store_Satyros_Relic_Shop
    1004901: ("Auronui Island",  "Ilha de Auronui"),      # Store_Auronui_Relic_Shop
}

# Reward kind enum in MasterLooter.bondrewards.tsv
REWARD_UNIQUE_GUARANTEED = 1  # Unique named-NPC 100% Max Trust gift
REWARD_WITCH_POOL = 2         # Elemental Witch Tier III Abyss Gear stat/skill pool
REWARD_ARCHETYPE_POOL = 3     # Shared class/profession favorite-item reward pool

# Confirmed region fixes (applied unconditionally after special spoiler locations)
CONFIRMED_REGION_OVERRIDES = {
    1003907:   ("Vellua",                   "Vellua"),                    # Vellua Farm Owner (Shop_Her_VelluaVillage)
    1003897:   ("Vellua",                   "Vellua"),                    # Vellua Ranch Owner
    1000213:   ("Pailune",                  "Pailune"),                   # Drakane
    1001275:   ("The Great Ocean of Pywel", "O Grande Oceano de Pywel"),  # Wirin
    6030:      ("Delesyia",                 "Delesyia"),                  # Forrex (Shop_*)
    1004469:   ("Xamaca Island",            "Ilha Xamaca"),               # Ludic (region.paloc 45007)
    1004473:   ("Satyros Island",           "Ilha dos Sátiros"),          # Killiian (region.paloc 11500)
    1003973:   ("Hernand",                  "Hernand"),                   # Lacey (factionnode Node_Her_RootFort 1000350)
}

# Fallback applied when region remains blank after all native/override checks
BLANK_REGION_FALLBACK = "Unknown"
BLANK_REGION_FALLBACK_PTBR = "Desconhecido"

# Only bond NPC with a dedicated portraitimage DDS in 0012/0.pamt
GREY0_KEY = 1000006
GREY0_PORTRAIT = "cd_portraitimage_nhm_unique_robot_worker_1"

# Minimal documented explicit overrides (keep native binary rules everywhere else):
#   - PATCH_20702_RECRUITABLE_KEYS: Patch 2.07.02 quest-gated recruits (clear ROLE_CHEAT_ONLY, keep Worker bits 3)
#   - UNRECRUITABLE_EXPLICIT_KEYS:  Non-Witch NPCs verified unrecruitable in normal play (sets ROLE_UNRECRUITABLE)
#   - FLASHBACK_ONLY_KEYS:          Flashback-only NPCs not active in camp (sets ROLE_UNRECRUITABLE)
#   - STORY_ONLY_INACTIVE_KEYS:     Story-only Greymanes not active in camp (sets ROLE_UNRECRUITABLE)
#   - RUNTIME_DLC_GATED_KEYS:       in_base=True, in_dlc=True; 0 hits in entitlementinfo/contentsphaseinfo (runtime spoiler gate in C++)
#   - PRUNED_GENERIC_KEYS:          Finalized 18 roles=32, kn_k=0 zero-data rows (keeping 1000332 & 1002570)
# Note: is_dlc column in MasterLooter.bonds.tsv means "new row in .dlc_01 table, not entitlement-gated".
PATCH_20702_RECRUITABLE_KEYS = {1003651, 1000195}  # Uriel, Grano
UNRECRUITABLE_EXPLICIT_KEYS = {164020}             # Varis (Shopkeeper, not recruitable as Worker)
FLASHBACK_ONLY_KEYS = {401, 411}                   # Young Jian, Jian
STORY_ONLY_INACTIVE_KEYS = {1003988}               # Roy
RUNTIME_DLC_GATED_KEYS = {50901}                   # Matthias (Beyond the Margins DLC post-game recruit)
PRUNED_GENERIC_KEYS = {
    1000194, 1000268, 1000434, 1000629, 1000634, 1000637,
    1000639, 1000802, 1000999, 1001087, 1001090, 1001121,
    1001122, 1001129, 1002087, 1003784, 1003910, 200010236,
}

# Verified cheat-only edge cases among non-Hybrid roles==3 && mar==0 && has_kn && ArchDS:
# Audited all 4 rows in this bucket:
#   - 1000895 Vera (Vellua kidnapped girl quest NPC, DropSet_Middleclass, no synergy/shop) -> cheat-only
#   - 1001779 Rosa (Vellua kidnapped girl quest NPC, DropSet_Middleclass, no synergy/shop) -> cheat-only
#   - 1002490 Natah (Hovels martial arts quest NPC, md[32]==0, DropSet_Middleclass, no synergy/shop) -> cheat-only
#   - 1003529 Eli (Delesyian Institute investigation quest NPC, md[32]==0, DropSet_Scholar, no synergy/shop) -> cheat-only
CHEAT_ONLY_EXPLICIT_EDGE_KEYS = {1000895, 1001779, 1002490, 1003529}

# Official EN/PT-BR discipline names (grounded in knowledge.paloc, ui.paloc, faction.paloc)
# and verified facility hints from factionmanagement.dlc_01.
DISCIPLINE_META = {
    "Banking":        ("Banking",       "Contabilidade",      "Greymane Camp (Investments)"),
    "Farming":        ("Farming",       "Agricultura",        "Greymane Camp (Farming)"),
    "Ranching":       ("Handling",      "Criação",            "Greymane Camp (Ranching)"),
    "Logging":        ("Logging",       "Extração de Madeira","Sawmill (Sawyer) / Greymane Camp"),
    "Mining":         ("Mining",        "Mineração",          "Greymane Camp (Mining)"),
    "Forging":        ("Smithing",      "Ferraria",           "Forge (Blacksmith)"),
    "Fishing":        ("Fishing",       "Pesca",              "Greymane Camp (Fishing)"),
    "Foodprocessing": ("Cooking",       "Culinária",          "Pub / Restaurant (Cook)"),
    "Crafting":       ("Crafting",      "Fabricação",         "Sawmill (Carpenter) / Clothier (Tailor)"),
    "Strengthening":  ("Escort",        "Escolta",            "Greymane Camp (Escort)"),
    "Refining":       ("Exploration",   "Exploração",         "Greymane Camp (Exploration)"),
    "Gathering":      ("Hunting",       "Caça",               "Greymane Camp (Hunting)"),
    "Ornamenting":    ("Jewelcrafting", "Confecção de Joias", "Greymane Camp (Jewelcrafting)"),
    "Building":       ("Construction",  "Construção",         "Greymane Camp (Construction)"),
    "Engineering":    ("Engineering",   "Engenharia",         "Greymane Camp (Engineering)"),
    "Drawing":        ("Painting",      "Pintura",            "Greymane Camp (Painting)"),
    "Weaving":        ("Weaving",       "Tecelagem",          "Clothier (Weaver)"),
    "Service":        ("Service",       "Atendimento",        "Pub / Restaurant (Server)"),
    "Smelting":       ("Smelting",      "Fundição",           "Forge (Smelter)"),
    "SuperWorker":    ("All-Rounder",   "Versátil",           "All Missions"),
    "Worker":         ("Combat",        "Combate",            "Combat"),
}

# Region mapping: CharacterGroup_Region_* (in specificity order) -> (EN, PT-BR)
REGION_GROUP_PRIORITY = [
    ("CharacterGroup_Region_Hernand",           ("Hernand",        "Hernand")),
    ("CharacterGroup_Region_Demeniss",          ("Demeniss",       "Demeniss")),
    ("CharacterGroup_Region_Delesyian",         ("Delesyia",       "Delesyia")),
    ("CharacterGroup_Region_Tashkalp",          ("Tashkalp",       "Tashkalp")),
    ("CharacterGroup_Region_UnyieldingShields", ("Calphade",       "Calphade")),
    ("CharacterGroup_Region_Desert",            ("Crimson Desert", "Deserto Escarlate")),
    ("CharacterGroup_Region_North",             ("Pailune",        "Pailune")),
    ("CharacterGroup_Region_South",             ("Pywel",          "Pywel")),
    ("CharacterGroup_Region_Sea",               ("Pywel Sea",      "Mar de Pywel")),
    ("CharacterGroup_Region_FreshWater",        ("Pywel",          "Pywel")),
    ("CharacterGroup_Region_Pywel",             ("Pywel",          "Pywel")),
]

# Unambiguous town/region names extracted from knowledgeinfo bio text (ordered specific -> broad)
BIO_REGION_PATTERNS = [
    (re.compile(r"\bVellua\b", re.I),            ("Vellua",            "Vellua")),
    (re.compile(r"\bBeighen\b", re.I),           ("Beighen",           "Beighen")),
    (re.compile(r"\bSkoghorn\b", re.I),          ("Skoghorn",          "Skoghorn")),
    (re.compile(r"\bKharonso\b", re.I),          ("Kharonso",          "Kharonso")),
    (re.compile(r"\bArcosa\b", re.I),            ("Arcosa",            "Arcosa")),
    (re.compile(r"\bSamora Island\b", re.I),     ("Samora Island",     "Ilha de Samora")),
    (re.compile(r"\bPororin Forest\b", re.I),    ("Pororin Forest",    "Floresta de Pororin")),
    (re.compile(r"\bWhitesand Retreat\b", re.I), ("Whitesand Retreat", "Retiro de Areialva")),
    (re.compile(r"\bDewhaven\b", re.I),          ("Dewhaven",          "Recanto do Orvalho")),
    (re.compile(r"\bUrdavah\b", re.I),           ("Urdavah",           "Urdavah")),
    (re.compile(r"\bTommaso\b", re.I),           ("Tommaso",           "Tommaso")),
    (re.compile(r"\bVarnia\b", re.I),            ("Varnia",            "Varnia")),
    (re.compile(r"\bTashkalp\b", re.I),          ("Tashkalp",          "Tashkalp")),
    (re.compile(r"\bCalphade\b", re.I),          ("Calphade",          "Calphade")),
    (re.compile(r"\bDelesyia\w*\b", re.I),       ("Delesyia",          "Delesyia")),
    (re.compile(r"\bDemeniss\w*\b", re.I),       ("Demeniss",          "Demeniss")),
    (re.compile(r"\bHernand\w*\b", re.I),        ("Hernand",           "Hernand")),
    (re.compile(r"\bPailun\w*\b", re.I),         ("Pailune",           "Pailune")),
    (re.compile(r"\bCrimson Desert\b", re.I),    ("Crimson Desert",    "Deserto Escarlate")),
    (re.compile(r"\bOdeck\b", re.I),             ("Odeck",             "Odeck")),
    (re.compile(r"\bTariv\b", re.I),             ("Tariv",             "Tariv")),
]

# Faction -> Region fallback when unambiguous
FACTION_TO_REGION = {
    "Greymanes":                      ("Greymane Camp",        "Acampamento dos Jubas Cinzentas"),
    "Witches":                        ("Elemental Sanctuaries","Santuários Elementais"),
    "Pailune Militia":                ("Pailune",              "Pailune"),
    "Pailune Commissions":            ("Pailune",              "Pailune"),
    "Pailune Requests":               ("Pailune",              "Pailune"),
    "Pailune's Politics":             ("Pailune",              "Pailune"),
    "Skoghorn Tribe":                 ("Skoghorn",             "Skoghorn"),
    "Vellua Fishermen's Guild":       ("Vellua",               "Vellua"),
    "National Delesyian Institute":   ("Delesyia",             "Delesyia"),
    "Scholastone Institute":          ("Delesyia",             "Delesyia"),
    "Pororin Forest Guardians":       ("Pororin Forest",       "Floresta de Pororin"),
    "Samora Island":                  ("Samora Island",        "Ilha de Samora"),
    "Varnia":                         ("Varnia",               "Varnia"),
    "Urdavah":                        ("Urdavah",              "Urdavah"),
    "Tommaso":                        ("Tommaso",              "Tommaso"),
    "Odeck Tribe":                    ("Odeck",                "Odeck"),
    "Tariv Sorcerers":                ("Tariv",                "Tariv"),
    "Whitesand Retreat":              ("Whitesand Retreat",    "Retiro de Areialva"),
    "Marni's Tinkertons":             ("Marni's Tinkertons",   "Sucatópolis de Marni"),
    "Marni":                          ("Marni's Tinkertons",   "Sucatópolis de Marni"),
    "Society of Progress":            ("Marni's Tinkertons",   "Sucatópolis de Marni"),
    "Marnirail":                      ("Marni's Tinkertons",   "Sucatópolis de Marni"),
    "St. Halssius's House of Healing":("Hernand",              "Hernand"),
    "Sage of the Desert":             ("Crimson Desert",       "Deserto Escarlate"),
    "Muiquun Outlaws":                ("Crimson Desert",       "Deserto Escarlate"),
    "Sandfang Marauders":             ("Crimson Desert",       "Deserto Escarlate"),
}

# Spoiler-sensitive locations / late-game factions (masked until NPC is met when Spoiler Mode is ON)
SPOILER_REGIONS = {
    "Greymane Camp",
    "Elemental Sanctuaries",
    "Marni's Tinkertons",
}
SPOILER_FACTIONS = {
    "Greymanes",
    "Witches",
    "Marni",
    "Marni's Tinkertons",
    "Society of Progress",
    "Marnirail",
    "The Faceless",
    "The Twilight Messengers",
    "Sage of the Desert",
    "Black Bears",
    "Antumbra",
}

# Shared class/profession reward pool labels (EN, PT-BR)
ARCHETYPE_POOL_LABELS = {
    175214: ("Slave gift pool",                  "Pool de presentes de escravo"),
    175215: ("Greymane gift pool",               "Pool de presentes de Juba Cinzenta"),
    175218: ("Child gift pool",                  "Pool de presentes de criança"),
    175219: ("Beggar gift pool",                 "Pool de presentes de mendigo"),
    175220: ("Patient gift pool",                "Pool de presentes de paciente"),
    175221: ("Citizen gift pool",                "Pool de presentes de cidadão"),
    175222: ("Noble gift pool",                  "Pool de presentes de nobre"),
    175223: ("Chef gift pool",                   "Pool de presentes de cozinheiro"),
    175224: ("Miner gift pool",                  "Pool de presentes de minerador"),
    175225: ("Hunter gift pool",                 "Pool de presentes de caçador"),
    175226: ("Wandering Mercenary gift pool",    "Pool de presentes de mercenário errante"),
    175227: ("Mercenary gift pool",              "Pool de presentes de mercenário"),
    175228: ("Herbalist gift pool",              "Pool de presentes de herbalista"),
    175229: ("Scholar gift pool",                "Pool de presentes de estudioso"),
    175230: ("Technician gift pool",             "Pool de presentes de técnico"),
    175231: ("Priest gift pool",                 "Pool de presentes de padre"),
    175232: ("Farmer gift pool",                 "Pool de presentes de fazendeiro"),
    175233: ("Artist gift pool",                 "Pool de presentes de artista"),
    175235: ("Street Artist gift pool",          "Pool de presentes de artista de rua"),
    175236: ("Tattoo Artisan gift pool",         "Pool de presentes de artesão"),
    175237: ("Dyer gift pool",                   "Pool de presentes de tintureiro"),
    175238: ("Mask Artisan gift pool",           "Pool de presentes de artesão de máscaras"),
    175239: ("Servant gift pool",                "Pool de presentes de servo"),
    175240: ("Peddler gift pool",                "Pool de presentes de mascate"),
    175241: ("Wood Peddler gift pool",           "Pool de presentes de mascate de madeira"),
    175246: ("Honey Porter gift pool",           "Pool de presentes de carregador de mel"),
    175247: ("Worker gift pool",                 "Pool de presentes de trabalhador"),
    175248: ("Beekeeper gift pool",              "Pool de presentes de apicultor"),
    175249: ("Soldier gift pool",                "Pool de presentes de soldado"),
    175250: ("Gambler gift pool",                "Pool de presentes de apostador"),
    175251: ("Noble Gambler gift pool",          "Pool de presentes de apostador nobre"),
    175252: ("Sorcerer gift pool",               "Pool de presentes de feiticeiro"),
    175253: ("Beggar Leader gift pool",          "Pool de presentes do líder dos mendigos"),
    1017405: ("Lumberjack gift pool",            "Pool de presentes de lenhador"),
    1017406: ("Fisher gift pool",                "Pool de presentes de pescador"),
    1017408: ("Marionette Clown gift pool",      "Pool de presentes de palhaço marionete"),
    1017409: ("Merchant gift pool",              "Pool de presentes de mercador"),
    # Shared multi-NPC fixed item gifts (classified as archetype_pool so reward_kind=1 stays strictly unique)
    1000059: ("Witch gift",                      "Presente de bruxa"),
    1000073: ("Quarry worker gift",              "Presente de minerador da pedreira"),
    1000112: ("Angler gift",                     "Presente de pescador"),
    1000318: ("Art merchant gift",               "Presente de mercador de arte"),
    1017410: ("Beggar gift",                     "Presente de mendigo"),
    1017411: ("Shai villager gift",              "Presente de aldeão Shai"),
    1017412: ("Redwind Merchant Guild gift",     "Presente da Guilda Ventorrubro"),
    1017413: ("Marni overseer gift",             "Presente de supervisor de Marni"),
}

WITCH_POOL_LABELS = {
    1017717: ("Witch of Power Tier III Stat pool",    "Pool de Atributo Grau III — Bruxa do Poder"),
    1017718: ("Witch of Power Tier III Skill pool",   "Pool de Habilidade Grau III — Bruxa do Poder"),
    1017719: ("Witch of Wisdom Tier III Stat pool",   "Pool de Atributo Grau III — Bruxa da Sabedoria"),
    1017720: ("Witch of Wisdom Tier III Skill pool",  "Pool de Habilidade Grau III — Bruxa da Sabedoria"),
    1017721: ("Witch of Goodness Tier III Stat pool", "Pool de Atributo Grau III — Bruxa da Bondade"),
    1017722: ("Witch of Goodness Tier III Skill pool","Pool de Habilidade Grau III — Bruxa da Bondade"),
    1017723: ("Witch of Modesty Tier III Stat pool",  "Pool de Atributo Grau III — Bruxa da Modéstia"),
    1017724: ("Witch of Modesty Tier III Skill pool", "Pool de Habilidade Grau III — Bruxa da Modéstia"),
}

# Exclusions for expanded unique named NPCs: generic roles, clones, corpses, memory/injured variants, shop dummies
EXCL_STRKEY_RE = re.compile(
    r"(_Clone|_AI\b|_AI_|_Test|_Corpse|_Dead|_Ghost|_Memory|_Flashback|_Injured|"
    r"_Wounded|_Cutscene|_Seq|_Dummy|_Temp|Boss_|_CrimeTutorial|_GreyMane_|_treasurebox_)",
    re.I,
)

GENERIC_DISPLAY_NAMES = {
    "Stranger", "Guard", "Soldier", "Citizen", "Villager", "Beggar", "Servant", "Noble",
    "Priest", "Scholar", "Merchant", "Trade Manager", "Witch", "Nun", "Novice",
    "Pilgrim", "Aspirant", "Chorister", "Reventine Nun", "Reventine Priest",
    "Shai", "Shai Elder", "Shai Porter", "Shai Stranger", "Shai Cat Caretaker",
    "Shai Catnip Keeper", "Pororin Patrol", "Wildlife Park Prisoner",
    "Varnian Guard Commander", "Varnian Guard Head Commander", "Gilded Guardian",
    "House of Healing Guard", "House of Healing Overseer", "Hallucinogen Addict",
    "Treasure Trader", "Treasure Trader Shai", "Treasure Trader Goblin",
    "Greymane", "Hernandian Guard", "Demenissian Guard", "Demenissian Guard Commander",
    "Calphadean Soldier", "Calphadean Supply Soldier", "Odeck Villager",
    "Tommaso Guard Captain", "Elemore's Servant", "Azerian's Servant",
    "House Azerian Servant", "House Roberts's Servant",
    "St. Halssius's House of Healing Overseer",
    "Ross's Family", "Diederik's Friend", "Oliver's Friend", "Kamu's Friend", "Balder's Family",
    "Old Demenissian Woman", "Woman Who Lost Her Ring", "Unhorsed Wagon Driver",
    "Shai Looking for a Mystical Mushroom",
    "Greymane Cook", "Greymane Equipment Shop", "Greymane Facilities Vendor",
    "Greymane Provisioner's Shop", "Greymane Stable", "Greymane Tailor's Shop",
    "Greymane Dyer", "Greymane Barber", "Greymane Wagonmaster", "Greymane Jeweler",
    "Greymane Smithy",
    "Lonely Jackals", "Bari the Witch", "Pailunese Worker",
}

# Explicit duplicate char_keys that are alternate/cutscene/variant spawns of an existing canonical NPC
EXPLICIT_DUP_SKIP_KEYS = {
    4277, 4278,      # Shakatu duplicates of existing 4276
    5463,            # Bran (Dwarf) duplicate of existing 453
    1001091, 1001374,# Bari / Bari the Witch duplicates of existing 1002940
    1003567,         # Ada Marshell memory variant of existing 1003566
    1004586,         # Edward Thorel dlc_01 duplicate of base 1001083 (which has knowledgeKey)
}

SKILL_BLOCK_PREFIX = bytes.fromhex("0100000001000000")
Z12 = b"\x00" * 12
Z24 = b"\x00" * 24
GIFT_ANCHOR_ITEM = struct.pack("<I", 1002155) + b"\x00\x00\x00\x00"
GIFT_ANCHOR_GRP = b"\x00\x00\x00\x00" + struct.pack("<I", 17511)

TAG_BR_RE = re.compile(r"<br\s*/?>", re.IGNORECASE)
TAG_ANY_RE = re.compile(r"<[^>]+>")
DIGIT_LOC_RE = re.compile(rb"[0-9]{10,20}")


def read_strkey(rec):
    n = struct.unpack_from("<I", rec, 0)[0]
    return rec[4:4 + n].decode("utf-8", "replace"), 4 + n


def load_merged_table_with_sources(name):
    out = {}
    base_keys = set()
    dlc_keys = set()
    base_hdr = os.path.join(BASE_GD, name + ".staticinfoheader")
    if os.path.exists(base_hdr):
        for k, rec in cdtables._load_table(name, BASE_GD):
            out[k] = rec
            base_keys.add(k)
    dlc_hdr = os.path.join(DLC_GD, name + ".dlc_01.staticinfoheader")
    if os.path.exists(dlc_hdr):
        for k, rec in cdtables._load_table(name + ".dlc_01", DLC_GD, name):
            out[k] = rec
            dlc_keys.add(k)
    return out, base_keys, dlc_keys


def load_merged_table(name):
    out, _, _ = load_merged_table_with_sources(name)
    return out


def clean_field(text):
    if not text:
        return ""
    s = TAG_BR_RE.sub(" | ", text)
    s = TAG_ANY_RE.sub("", s)
    s = s.replace("\t", " ").replace("\r", " ").replace("\n", " ")
    s = re.sub(r"\s{2,}", " ", s).strip()
    return s


def extract_skill_blocks(md, mgmt_skill_keys):
    """Extract management worker skill arrays (preceded by 01000000 01000000 <count>)."""
    blocks = []
    pos = 0
    n = len(md)
    while True:
        idx = md.find(SKILL_BLOCK_PREFIX, pos)
        if idx == -1:
            break
        if idx + 12 <= n:
            cnt = struct.unpack_from("<I", md, idx + 8)[0]
            end = idx + 12 + 4 * cnt
            if 1 <= cnt <= 16 and end <= n:
                arr = list(struct.unpack_from(f"<{cnt}I", md, idx + 12))
                if all(x in mgmt_skill_keys for x in arr):
                    blocks.append(arr)
        pos = idx + 1
    return blocks


def extract_affinity_hashes(md):
    """Extract u32 group hashes from the DLC `01 01 <cnt> <hashes>` block."""
    pos = 0
    n = len(md)
    while True:
        idx = md.find(b"\x01\x01", pos)
        if idx == -1:
            return []
        if idx >= 12 and md[idx - 12:idx] == Z12 and idx + 6 <= n:
            cnt = struct.unpack_from("<I", md, idx + 2)[0]
            end_h = idx + 6 + 4 * cnt
            if 1 <= cnt <= 12 and end_h + 24 <= n and md[end_h:end_h + 24] == Z24:
                hashes = list(struct.unpack_from(f"<{cnt}I", md, idx + 6))
                if all(h > 0x10000 for h in hashes):
                    return hashes
        pos = idx + 1


def extract_friendly_gifts(md):
    """Extract per-NPC `_characterFriendlyItemDataList` entries: (kind, key, reward_friendly)."""
    idx = md.find(GIFT_ANCHOR_ITEM)
    if idx == -1:
        idx = md.find(GIFT_ANCHOR_GRP)
    if idx == -1:
        return []
    start = idx
    while start >= 34:
        prev = start - 30
        it_k, grp_k = struct.unpack_from("<II", md, prev)
        rw1, z1, _rw2, z2 = struct.unpack_from("<iiii", md, prev + 14)
        if (it_k != 0) ^ (grp_k != 0) and -1000 <= rw1 <= 1000 and rw1 != 0 and z1 == 0 and z2 == 0:
            start = prev
        else:
            break
    cnt = struct.unpack_from("<I", md, start - 4)[0]
    if not (1 <= cnt <= 50):
        return []
    entries = []
    for i in range(cnt):
        eo = start + i * 30
        if eo + 30 > len(md):
            break
        it_k, grp_k = struct.unpack_from("<II", md, eo)
        rw1, z1, _rw2, z2 = struct.unpack_from("<iiii", md, eo + 14)
        if it_k and not grp_k:
            entries.append(("item", it_k, rw1))
        elif grp_k and not it_k:
            entries.append(("grp", grp_k, rw1))
    return entries


def extract_0800_dropsets(rec, ds_key_set):
    """Extract static 0x00000800 favorite-item / Trust reward dropset keys from characterinfo."""
    length = len(rec)
    found = []
    seen = set()
    p = 0
    while True:
        idx = rec.find(b"\x00\x08\x00\x00", p)
        if idx == -1:
            break
        if idx >= 4 and idx + 8 <= length:
            dk = struct.unpack_from("<I", rec, idx - 4)[0]
            rep = struct.unpack_from("<I", rec, idx + 4)[0]
            if dk in ds_key_set and 1 <= rep <= 200 and dk not in seen:
                seen.add(dk)
                found.append(dk)
        p = idx + 1
    return found


def extract_notable_buff_meta(md, char_key):
    """Extract (duration_s, [buff_key, ...]) immediately following locstr sub 0x36."""
    anchor = b"\x03\x36\x00\x00\x00" + struct.pack("<I", char_key)
    idx = md.find(anchor)
    if idx == -1:
        return 0, []
    slen = struct.unpack_from("<I", md, idx + 9)[0]
    p = idx + 13 + slen
    if p + 12 > len(md):
        return 0, []
    dur, cnt = struct.unpack_from("<QI", md, p)
    if cnt > 16 or p + 12 + 2 * cnt > len(md):
        return int(dur), []
    bks = list(struct.unpack_from(f"<{cnt}H", md, p + 12))
    return int(dur), bks


def resolve_knowledge_names(kn_rec, kn_en, kn_pt):
    for m in DIGIT_LOC_RE.finditer(kn_rec):
        ik = int(m.group(0))
        if ik in kn_en:
            return clean_field(kn_en[ik]), clean_field(kn_pt.get(ik, ""))
    return "", ""


def resolve_knowledge_bio_en(kn_rec, kn_en):
    texts = []
    for m in DIGIT_LOC_RE.finditer(kn_rec):
        ik = int(m.group(0))
        if ik in kn_en:
            t = clean_field(kn_en[ik])
            if t and t not in texts:
                texts.append(t)
    if len(texts) >= 2:
        return texts[1]
    return texts[0] if texts else ""


def parse_skill_internal(internal_key):
    """Return (discipline_key, tier_int) from e.g. Skill_Foodprocessing_III."""
    body = internal_key[len("Skill_"):] if internal_key.startswith("Skill_") else internal_key
    parts = body.split("_")
    roman = {"I": 1, "II": 2, "III": 3}
    if parts[-1] in roman:
        tier = roman[parts[-1]]
        disc_key = parts[0]
    else:
        tier = 0
        disc_key = parts[0]
    return disc_key, tier


def format_buff(title, desc):
    t = clean_field(title)
    d = clean_field(desc)
    if t and d:
        return f"{t}: {d}"
    return t or d


def resolve_region(ck, sk, roles, fac_en, reg_groups, kn_bio_en, is_witch=False):
    """Resolve (region_en, region_ptbr, loc_spoiler) with CharacterGroup_Region_* priority
    plus confirmed overrides, faction, knowledge bio, and unambiguous strkey fallbacks."""
    # 1. Special spoiler locations first
    if is_witch or fac_en == "Witches":
        return "Elemental Sanctuaries", "Santuários Elementais", 1
    if (roles & ROLE_GREYMANE_COMRADE) != 0 or fac_en == "Greymanes" or "_greyfur_" in sk.lower():
        return "Greymane Camp", "Acampamento dos Jubas Cinzentas", 1

    # 1b. Confirmed explicit region overrides (applied unconditionally)
    if ck in CONFIRMED_REGION_OVERRIDES:
        reg_en, reg_pt = CONFIRMED_REGION_OVERRIDES[ck]
        loc_spoiler = 1 if (reg_en in SPOILER_REGIONS or fac_en in SPOILER_FACTIONS) else 0
        return reg_en, reg_pt, loc_spoiler

    # 2. Check CharacterGroup_Region_* in specificity order
    reg_en, reg_pt = "", ""
    rg_set = set(reg_groups)
    for rg_key, (en_label, pt_label) in REGION_GROUP_PRIORITY:
        if rg_key in rg_set:
            reg_en, reg_pt = en_label, pt_label
            break

    # Apply unambiguous verified overrides for broad/empty regions
    if (not reg_en or reg_en in ("Pywel", "Pywel Sea")) and ck in UNAMBIGUOUS_REGION_OVERRIDES:
        reg_en, reg_pt = UNAMBIGUOUS_REGION_OVERRIDES[ck]
        loc_spoiler = 1 if (reg_en in SPOILER_REGIONS or fac_en in SPOILER_FACTIONS) else 0
        return reg_en, reg_pt, loc_spoiler

    # Refine broad regions (Pywel / Pywel Sea / empty) with bio or faction
    if not reg_en or reg_en in ("Pywel", "Pywel Sea"):
        if fac_en in FACTION_TO_REGION:
            f_en, f_pt = FACTION_TO_REGION[fac_en]
            reg_en, reg_pt = f_en, f_pt
        elif kn_bio_en:
            for pat, (b_en, b_pt) in BIO_REGION_PATTERNS:
                if pat.search(kn_bio_en):
                    reg_en, reg_pt = b_en, b_pt
                    break

    # 3. Unambiguous strkey prefix fallback when still empty
    if not reg_en:
        low_sk = sk.lower()
        if "_pororin_" in low_sk:
            reg_en, reg_pt = "Pororin Forest", "Floresta de Pororin"
        elif "_kwe_" in low_sk:
            reg_en, reg_pt = "Pailune", "Pailune"
        elif "_her_" in low_sk:
            reg_en, reg_pt = "Hernand", "Hernand"
        elif "_dem_" in low_sk:
            reg_en, reg_pt = "Demeniss", "Demeniss"
        elif "_del_" in low_sk:
            reg_en, reg_pt = "Delesyia", "Delesyia"
        elif "_pai_" in low_sk:
            reg_en, reg_pt = "Pailune", "Pailune"

    if not reg_en and BLANK_REGION_FALLBACK:
        reg_en, reg_pt = BLANK_REGION_FALLBACK, BLANK_REGION_FALLBACK_PTBR

    loc_spoiler = 1 if (reg_en in SPOILER_REGIONS or fac_en in SPOILER_FACTIONS) else 0
    return reg_en, reg_pt, loc_spoiler


def main():
    # Support 0x3F condition leaf in 1.0.0.3840 dropsets (e.g. DropSet_Wandering_Mercenary_FavoriteItem_Reward)
    dropsets.LEAF_PAYLOAD_3840[0x3F] = 4

    # Load static-info tables (DLC overrides base)
    chars, base_char_keys, dlc_char_keys = load_merged_table_with_sources("characterinfo")
    interactions = load_merged_table("interactioninfo")
    skills_tbl = load_merged_table("skill")
    factions_tbl = load_merged_table("faction")
    kn_tbl = load_merged_table("knowledgeinfo")
    npcs_tbl = load_merged_table("npcinfo")
    stores_tbl = load_merged_table("storeinfo")
    cgroups_tbl = load_merged_table("charactergroupinfo")
    tribes_tbl = load_merged_table("tribeinfo")
    ds_raw = load_merged_table("dropsetinfo")
    items_tbl = load_merged_table("iteminfo")
    nf_tbl = dict(cdtables._load_table("npcfriendlyinfo.dlc_01", DLC_GD, "npcfriendlyinfo"))
    mb_tbl = dict(cdtables._load_table("managementbuffinfo.dlc_01", DLC_GD, "managementbuffinfo"))

    # Dynamic Human tribe lookup from tribeinfo (matches characterinfo md[131:135])
    human_tribe_keys = [k for k, rec in tribes_tbl.items() if read_strkey(rec)[0] == "Human"]
    assert len(human_tribe_keys) == 1, f"expected 1 Human tribe in tribeinfo, got {human_tribe_keys}"
    human_tribe_key = human_tribe_keys[0]

    # Parse dropsets (we parse all needed 0x0800 dropsets cleanly)
    dropsets.detect(list(ds_raw.items()))
    ds_key_set = set(ds_raw.keys())

    # Load EN + PT-BR paloc tables
    char_en = cdtables._load_paloc(os.path.join(EN_LOC, "character.paloc"))
    char_pt = cdtables._load_paloc(os.path.join(PT_LOC, "character.paloc"))
    kn_en = cdtables._load_paloc(os.path.join(EN_LOC, "knowledge.paloc"))
    kn_pt = cdtables._load_paloc(os.path.join(PT_LOC, "knowledge.paloc"))
    item_en = cdtables._load_paloc(os.path.join(EN_LOC, "item.paloc"))
    item_pt = cdtables._load_paloc(os.path.join(PT_LOC, "item.paloc"))

    # Build CharacterGroup_Region_* membership index
    region_groups_by_ck = defaultdict(list)
    for _gk, rec in cgroups_tbl.items():
        sk, off = read_strkey(rec)
        if not sk.startswith("CharacterGroup_Region_"):
            continue
        body = rec[off:]
        if len(body) >= 12:
            _, _, cnt = struct.unpack_from("<III", body, 0)
            if 12 + 4 * cnt <= len(body):
                for c in struct.unpack_from(f"<{cnt}I", body, 12):
                    region_groups_by_ck[c].append(sk)

    # 1. Identify Npc_Employ, Npc_Gift_Romance, and management worker skills (66002..66066)
    inter_by_name = {read_strkey(rec)[0]: k for k, rec in interactions.items()}
    employ_packed = struct.pack("<I", inter_by_name["Npc_Employ"])
    romance_packed = [
        struct.pack("<I", inter_by_name[n])
        for n in ("Npc_Gift_Romance", "Npc_Gift_Romance_120")
        if n in inter_by_name
    ]

    mgmt_skills = {
        k: read_strkey(rec)[0]
        for k, rec in skills_tbl.items()
        if 66000 <= k <= 67000
    }

    # Resolve faction names via faction[+23] -> knowledgeinfo -> knowledge.paloc
    faction_names = {}
    for fk, rec in factions_tbl.items():
        _, off = read_strkey(rec)
        if off + 27 <= len(rec):
            kn_k = struct.unpack_from("<I", rec, off + 23)[0]
            kn_rec = kn_tbl.get(kn_k)
            if kn_rec:
                en_n, pt_n = resolve_knowledge_names(kn_rec, kn_en, kn_pt)
                if en_n:
                    faction_names[fk] = (en_n, pt_n)

    # 2. Extract synergy pairs from npcfriendlyinfo.dlc_01
    synergy_rows = []
    synergy_npcs = set()
    for pair_key, rec in sorted(nf_tbl.items()):
        _, off = read_strkey(rec)
        b0, npc_a, npc_b, rel = struct.unpack_from("<BIIB", rec, off + 8)
        assert b0 == 0 and rel in (0, 1), (pair_key, b0, rel)
        synergy_rows.append((pair_key, npc_a, npc_b, rel))
        synergy_npcs.add(npc_a)
        synergy_npcs.add(npc_b)

    # 3. Classify original 370 bond-union NPCs (ALL preserved unconditionally!)
    employ_npcs = {k for k, rec in chars.items() if employ_packed in rec}
    notable_npcs = {k >> 32 for k in char_en if (k & 0xFFFFFFFF) in (0x35, 0x36)}
    skill_blocks_by_npc = {}
    for k, rec in chars.items():
        _, off = read_strkey(rec)
        blks = extract_skill_blocks(rec[off:], mgmt_skills)
        if blks:
            skill_blocks_by_npc[k] = blks

    actionable_npcs = employ_npcs | set(skill_blocks_by_npc) | notable_npcs
    original_370_keys = actionable_npcs | synergy_npcs
    assert employ_npcs.issubset(original_370_keys), "missing Npc_Employ NPCs in base union"

    # 4. Discover expanded Trust/Affinity-capable unique named NPCs beyond the 370
    #    Criteria:
    #      - Has Trust/Affinity signal: _characterFriendlyItemDataList, affinity hashes,
    #        Npc_Gift_Romance, or 0x00000800 gift reward
    #      - Has localized EN + PT-BR display name
    #      - Either "_Unique_" in strkey OR non-_Unique_ story lead with personal knowledge matching display name
    #      - Excludes _Clone, _AI, _Test, _Corpse, generic citizens/soldiers/beggars, and combat/cutscene dupes
    raw_new_candidates = []
    for ck, rec in sorted(chars.items()):
        if ck in original_370_keys or ck in EXPLICIT_DUP_SKIP_KEYS:
            continue
        sk, off = read_strkey(rec)
        if EXCL_STRKEY_RE.search(sk):
            continue
        name_en = clean_field(char_en.get((ck << 32) | 0x30, ""))
        name_pt = clean_field(char_pt.get((ck << 32) | 0x30, ""))
        if not name_en or not name_pt or name_en in GENERIC_DISPLAY_NAMES:
            continue
        md = rec[off:]
        gifts = extract_friendly_gifts(md)
        aff_h = extract_affinity_hashes(md)
        has_rom = any(p in rec for p in romance_packed)
        ds800 = extract_0800_dropsets(rec, ds_key_set)
        if not (gifts or aff_h or has_rom or ds800):
            continue

        kn_k = struct.unpack_from("<I", md, 105)[0]
        is_unique_sk = ("_unique_" in sk.lower())
        is_story_lead = False
        if not is_unique_sk and kn_k in kn_tbl:
            kn_name_en, _ = resolve_knowledge_names(kn_tbl[kn_k], kn_en, kn_pt)
            if kn_name_en and kn_name_en.lower() == name_en.lower():
                is_story_lead = True

        if not (is_unique_sk or is_story_lead):
            continue

        raw_new_candidates.append({
            "ck": ck,
            "sk": sk,
            "name_en": name_en,
            "kn": kn_k,
            "has_reg": bool(region_groups_by_ck.get(ck)),
            "has_ds": bool(ds800),
            "has_gifts": bool(gifts),
            "is_dlc_only": (ck in dlc_char_keys and ck not in base_char_keys),
        })

    # Deterministically deduplicate expanded candidates that represent the same NPC
    # (same name_en AND same knowledge/prefix archetype; keep distinct people sharing a name
    #  like Paulus vs Sven when their internal strkeys are clearly different people!)
    by_name_new = defaultdict(list)
    for c in raw_new_candidates:
        by_name_new[c["name_en"]].append(c)

    dedup_decisions = []
    expanded_new_keys = set()
    for nm, group in sorted(by_name_new.items()):
        if len(group) == 1:
            expanded_new_keys.add(group[0]["ck"])
            continue
        # Check if entries are truly distinct people (e.g. different character base name in strkey like Paulus vs Sven)
        # Group by normalized identity key: (kn if kn != 0 else strkey_root)
        subgroups = defaultdict(list)
        for c in group:
            # Strip trailing _<digits> and weapon suffixes from strkey to detect combat/cutscene clones
            root = re.sub(r"(_\d+|_Dual\w+|_OneHand\w+|_TwoHand\w+|_SwordShield)+$", "", c["sk"], flags=re.I)
            id_key = f"kn:{c['kn']}" if c["kn"] != 0 else f"sk:{root.lower()}"
            subgroups[id_key].append(c)

        for id_key, sub in subgroups.items():
            if len(sub) == 1:
                expanded_new_keys.add(sub[0]["ck"])
            else:
                # Prefer: base over dlc_only, has knowledge, has 0x0800 reward, has region, has gifts, lowest char_key
                sub_sorted = sorted(
                    sub,
                    key=lambda x: (
                        1 if x["is_dlc_only"] else 0,
                        0 if x["kn"] else 1,
                        0 if x["has_ds"] else 1,
                        0 if x["has_reg"] else 1,
                        0 if x["has_gifts"] else 1,
                        x["ck"],
                    ),
                )
                winner = sub_sorted[0]
                dropped = sub_sorted[1:]
                expanded_new_keys.add(winner["ck"])
                dedup_decisions.append((nm, winner["ck"], winner["sk"], [(d["ck"], d["sk"]) for d in dropped]))

    candidate_bond_keys = sorted(original_370_keys | expanded_new_keys)
    missing_pruned = PRUNED_GENERIC_KEYS - set(candidate_bond_keys)
    assert not missing_pruned, f"PRUNED_GENERIC_KEYS not in candidate set: {sorted(missing_pruned)}"
    all_bond_keys = [ck for ck in candidate_bond_keys if ck not in PRUNED_GENERIC_KEYS]

    # 5. Build bond rows + collect 0x00000800 reward dropsets
    bond_rows = []
    used_skill_keys = set()
    npc_dropsets = {}  # ck -> [dk, ...]
    cheat_only_keys = []
    dlc_only_bond_keys = []
    pruned_verified_count = 0

    for ck in candidate_bond_keys:
        rec = chars[ck]
        sk_raw, off = read_strkey(rec)
        md = rec[off:]

        name_en = clean_field(char_en.get((ck << 32) | 0x30, ""))
        name_pt = clean_field(char_pt.get((ck << 32) | 0x30, ""))

        blks = skill_blocks_by_npc.get(ck, [])
        roles = 0
        if ck in employ_npcs:
            roles |= ROLE_EMPLOY
        if len(blks) == 1:
            roles |= ROLE_SKILL_WORKER
        elif len(blks) > 1:
            roles |= ROLE_GREYMANE_COMRADE
        if ck in notable_npcs:
            roles |= ROLE_NOTABLE
        if roles == 0:
            if ck in synergy_npcs:
                roles = ROLE_SYNERGY_ONLY
            else:
                roles = ROLE_NAMED_NPC

        # Marriageable: native md[39] == 1 marks Witches (marriageable = 2 iff md[28] == 1);
        # otherwise Human (tribeinfo lookup against md[131:135]) & _isMarriageable (md[28] == 1) -> 1.
        # Sylvia (1001369) has md[39]==1, md[28]==0 so she is Unrecruitable Witch with marriageable==0.
        tribe_key = struct.unpack_from("<I", md, 131)[0]
        is_mar_flag = (md[28] == 1)
        is_witch = (len(md) > 39 and md[39] == 1)
        if is_witch and is_mar_flag:
            marriageable = 2
        elif not is_witch and is_mar_flag and tribe_key == human_tribe_key:
            marriageable = 1
        else:
            marriageable = 0

        # Unrecruitable flag: native md[39]==1 Witches + explicit/flashback/story-only inactive overrides
        if (
            is_witch
            or ck in UNRECRUITABLE_EXPLICIT_KEYS
            or ck in FLASHBACK_ONLY_KEYS
            or ck in STORY_ONLY_INACTIVE_KEYS
        ):
            roles |= ROLE_UNRECRUITABLE

        # Cheat-only classification:
        #   - kRoleEmploy && !mar && knowledgeKey == 0 (excluding Patch 2.07.02 recruitables Uriel/Grano)
        #   - PLUS explicit verified edge cases (Rosa 1001779, Vera 1000895, Natah 1002490, Eli 1003529)
        kn_k = struct.unpack_from("<I", md, 105)[0]
        is_cheat_only = (
            ck not in PATCH_20702_RECRUITABLE_KEYS
            and (
                ((roles & ROLE_EMPLOY) != 0 and marriageable == 0 and kn_k == 0)
                or (ck in CHEAT_ONLY_EXPLICIT_EDGE_KEYS)
            )
        )
        if is_cheat_only:
            roles |= ROLE_CHEAT_ONLY
            cheat_only_keys.append(ck)

        # Shopkeeper: characterinfo[md+221] -> npcinfo[md+19] -> storeinfo (item_cnt > 0, excl. Store_Dev)
        if len(md) >= 225:
            npc_k = struct.unpack_from("<I", md, 221)[0]
            npc_rec = npcs_tbl.get(npc_k)
            if npc_rec:
                _, npc_off = read_strkey(npc_rec)
                npc_md = npc_rec[npc_off:]
                if len(npc_md) >= 23:
                    st_k = struct.unpack_from("<I", npc_md, 19)[0]
                    st_rec = stores_tbl.get(st_k)
                    if st_rec:
                        st_sk, st_off = read_strkey(st_rec)
                        st_md = st_rec[st_off:]
                        if st_sk != "Store_Dev" and len(st_md) >= 32 and struct.unpack_from("<I", st_md, 28)[0] > 0:
                            roles |= ROLE_SHOPKEEPER

        # Deduplicate skills preserving block order
        flat_skills = []
        seen_sk = set()
        for blk in blks:
            for sk_k in blk:
                if sk_k not in seen_sk:
                    seen_sk.add(sk_k)
                    flat_skills.append(sk_k)
                    used_skill_keys.add(sk_k)

        # Affinity groups + per-NPC gifts
        aff_hashes = extract_affinity_hashes(md)
        gift_entries = extract_friendly_gifts(md)
        has_affinity = 1 if (aff_hashes or gift_entries) else 0
        aff_tokens = [f"0x{h:08x}" for h in aff_hashes]
        for kind, gk, rw in gift_entries:
            aff_tokens.append(f"{kind}:{gk}:+{rw}" if rw >= 0 else f"{kind}:{gk}:{rw}")

        # Faction at md+155
        fk = struct.unpack_from("<I", md, 155)[0]
        fac_en, fac_pt = faction_names.get(fk, ("", ""))

        # Region + spoiler flag
        kn_bio_en = resolve_knowledge_bio_en(kn_tbl[kn_k], kn_en) if kn_k in kn_tbl else ""
        region_en, region_pt, loc_spoiler = resolve_region(
            ck, sk_raw, roles, fac_en, region_groups_by_ck.get(ck, []), kn_bio_en, is_witch=is_witch
        )

        if ck in PRUNED_GENERIC_KEYS:
            # Invariant: every pruned generic-title row must be zero-data roles==32, kn_k==0
            ds800_prune = extract_0800_dropsets(rec, ds_key_set)
            assert roles == ROLE_NAMED_NPC, f"Pruned {ck} has roles={roles}, expected {ROLE_NAMED_NPC}"
            assert kn_k == 0, f"Pruned {ck} has kn_k={kn_k}, expected 0"
            assert has_affinity == 0, f"Pruned {ck} has has_affinity={has_affinity}, expected 0"
            assert not flat_skills, f"Pruned {ck} has skills={flat_skills}"
            assert not ds800_prune, f"Pruned {ck} has rewards={ds800_prune}"
            assert ck not in synergy_npcs, f"Pruned {ck} has synergy"
            pruned_verified_count += 1
            continue

        # dlc_01-only flag
        is_dlc = 1 if (ck in dlc_char_keys and ck not in base_char_keys) else 0
        if is_dlc:
            dlc_only_bond_keys.append(ck)

        # Notable buff text, buff keys, and duration
        if ck in notable_npcs:
            buff_en = format_buff(
                char_en.get((ck << 32) | 0x35, ""),
                char_en.get((ck << 32) | 0x36, ""),
            )
            buff_pt = format_buff(
                char_pt.get((ck << 32) | 0x35, ""),
                char_pt.get((ck << 32) | 0x36, ""),
            )
            duration_s, buff_keys = extract_notable_buff_meta(md, ck)
            for bk in buff_keys:
                assert bk in mb_tbl, (ck, bk)
        else:
            buff_en = ""
            buff_pt = ""
            duration_s = 0
            buff_keys = []

        portrait = GREY0_PORTRAIT if ck == GREY0_KEY else ""

        # Record 0x00000800 reward dropsets for this NPC
        ds800 = extract_0800_dropsets(rec, ds_key_set)
        if ds800:
            npc_dropsets[ck] = ds800

        bond_rows.append((
            ck,
            name_en,
            name_pt,
            roles,
            marriageable,
            has_affinity,
            ";".join(aff_tokens),
            fac_en,
            fac_pt,
            ";".join(str(s) for s in flat_skills),
            buff_en,
            buff_pt,
            ";".join(str(b) for b in buff_keys),
            duration_s,
            portrait,
            region_en,
            region_pt,
            loc_spoiler,
            is_dlc,
        ))

    assert pruned_verified_count == len(PRUNED_GENERIC_KEYS), (
        f"Expected {len(PRUNED_GENERIC_KEYS)} pruned rows verified, got {pruned_verified_count}"
    )

    # 6. Build Trust gift reward rows (MasterLooter.bondrewards.tsv)
    #    Parse every referenced 0x00000800 dropset and strictly keep ONLY result_type == 0
    #    real localized items (filtering out rt=4 knowledge entries, rt=6 contribution entries,
    #    nested sub-dropsets, and any QA/placeholder keys).
    parsed_ds_cache = {}
    filtered_non_item_entries = 0
    reward_rows = []
    for ck in all_bond_keys:
        ds_list = npc_dropsets.get(ck)
        if not ds_list:
            continue
        for dk in ds_list:
            if dk not in parsed_ds_cache:
                d, r = dropsets.parse_dropset(ds_raw[dk])
                assert r.p == len(ds_raw[dk]), f"dropset {dk} parse mismatch: {r.p} != {len(ds_raw[dk])}"
                parsed_ds_cache[dk] = d
            d = parsed_ds_cache[dk]

            # Determine reward_kind and pool labels
            if dk in WITCH_POOL_LABELS:
                rkind = REWARD_WITCH_POOL
                pool_en, pool_pt = WITCH_POOL_LABELS[dk]
            elif dk in ARCHETYPE_POOL_LABELS:
                rkind = REWARD_ARCHETYPE_POOL
                pool_en, pool_pt = ARCHETYPE_POOL_LABELS[dk]
            else:
                # Single-NPC unique 100% Max Trust reward!
                rkind = REWARD_UNIQUE_GUARANTEED
                pool_en, pool_pt = "Max Trust unique gift", "Presente único de Confiança Máx."

            for e in d["entries"]:
                if e["result_type"] != 0:
                    filtered_non_item_entries += 1
                    continue
                item_key = e.get("tail_key", 0)
                if item_key not in items_tbl:
                    filtered_non_item_entries += 1
                    continue
                it_en = clean_field(item_en.get((item_key << 32) | 0x70, ""))
                it_pt = clean_field(item_pt.get((item_key << 32) | 0x70, ""))
                if not it_en:
                    filtered_non_item_entries += 1
                    continue
                if not it_pt:
                    it_pt = it_en
                qty = max(1, int(e["min"]))
                rate_pct = round(e["percent"] / 10000.0, 2)
                if rate_pct <= 0.0:
                    continue
                rate_str = f"{rate_pct:.2f}".rstrip("0").rstrip(".")
                if "." not in rate_str:
                    rate_str += ".0"
                reward_rows.append((
                    ck,
                    rkind,
                    dk,
                    item_key,
                    qty,
                    rate_str,
                    it_en,
                    it_pt,
                    pool_en,
                    pool_pt,
                ))

    # Sort reward rows deterministically: char_key, reward_kind, -rate_pct, item_key
    reward_rows.sort(key=lambda r: (r[0], r[1], -float(r[5]), r[2], r[3]))

    # 7. Build management skill rows (all 57 management skills 66002..66066)
    skill_rows = []
    for sk_k in sorted(mgmt_skills):
        internal_key = mgmt_skills[sk_k]
        rec = skills_tbl[sk_k]
        _, off = read_strkey(rec)
        kn_k = struct.unpack_from("<I", rec, off + 25)[0]
        name_en, name_pt = resolve_knowledge_names(kn_tbl[kn_k], kn_en, kn_pt)
        disc_key, tier = parse_skill_internal(internal_key)
        disc_en, disc_pt, fac_hint = DISCIPLINE_META[disc_key]
        skill_rows.append((
            sk_k,
            internal_key,
            disc_en,
            disc_pt,
            name_en,
            name_pt,
            tier,
            fac_hint,
        ))

    # 8. Write deterministic UTF-8 (no BOM, LF) TSVs
    def write_tsv(path, header, rows):
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write("\t".join(header) + "\n")
            for row in rows:
                cols = [str(c) for c in row]
                for c in cols:
                    assert "\t" not in c and "\r" not in c and "\n" not in c, (path, row)
                f.write("\t".join(cols) + "\n")

    write_tsv(
        OUT_BONDS,
        [
            "char_key", "name_en", "name_ptbr", "roles", "marriageable",
            "has_affinity", "affinity_groups", "faction_en", "faction_ptbr",
            "skills", "buff_en", "buff_ptbr", "buff_keys", "duration_s", "portrait",
            "region_en", "region_ptbr", "loc_spoiler", "is_dlc",
        ],
        bond_rows,
    )
    write_tsv(
        OUT_SYNERGIES,
        ["pair_key", "npc_a", "npc_b", "relation"],
        synergy_rows,
    )
    write_tsv(
        OUT_SKILLS,
        [
            "skill_key", "internal_key", "discipline_en", "discipline_ptbr",
            "name_en", "name_ptbr", "tier", "facility_hint",
        ],
        skill_rows,
    )
    write_tsv(
        OUT_REWARDS,
        [
            "char_key", "reward_kind", "dropset_key", "item_key", "qty", "rate_pct",
            "item_en", "item_ptbr", "pool_label_en", "pool_label_ptbr",
        ],
        reward_rows,
    )

    # 9. Sanity validation & detailed report
    validate(
        bond_rows, synergy_rows, skill_rows, reward_rows, used_skill_keys,
        original_370_keys, expanded_new_keys, cheat_only_keys, dlc_only_bond_keys,
        dedup_decisions, filtered_non_item_entries,
    )


def employ_npcs_check_ok(bond_rows):
    """Ensure zero rows lack all bond/role/affinity/skill/buff signals."""
    for r in bond_rows:
        if r[3] == 0 and r[4] == 0 and r[5] == 0 and not r[9] and not r[10]:
            return False
    return True


def validate(
    bond_rows, synergy_rows, skill_rows, reward_rows, used_skill_keys,
    original_370_keys, expanded_new_keys, cheat_only_keys, dlc_only_bond_keys,
    dedup_decisions, filtered_non_item_entries,
):
    bond_keys = [r[0] for r in bond_rows]
    bond_key_set = set(bond_keys)
    skill_key_set = {r[0] for r in skill_rows}
    by_ck = {r[0]: r for r in bond_rows}

    assert len(bond_key_set) == len(bond_rows), "duplicate char_key in bonds"
    assert bond_keys == sorted(bond_keys), "bonds not sorted by char_key"
    assert original_370_keys.issubset(bond_key_set), "dropped an existing 370 char_key!"

    actionable = [r for r in bond_rows if (r[3] & 15) != 0]
    syn_only = [r for r in bond_rows if (r[3] & ~ROLE_SHOPKEEPER) == ROLE_SYNERGY_ONLY]
    named_only = [r for r in bond_rows if (r[3] & ROLE_NAMED_NPC) != 0]
    cheat_only = [r for r in bond_rows if (r[3] & ROLE_CHEAT_ONLY) != 0]
    notables = [r for r in bond_rows if (r[3] & ROLE_NOTABLE) != 0]
    hybrids = [r for r in bond_rows if (r[3] & ROLE_NOTABLE) != 0 and (r[3] & (ROLE_EMPLOY | ROLE_SKILL_WORKER | ROLE_GREYMANE_COMRADE)) != 0]
    comrades = [r for r in bond_rows if (r[3] & ROLE_GREYMANE_COMRADE) != 0]
    mar1 = [r for r in bond_rows if r[4] == 1]
    mar2 = [r for r in bond_rows if r[4] == 2]
    with_region = [r for r in bond_rows if r[15]]
    loc_spoiler_cnt = sum(1 for r in bond_rows if r[17] == 1)

    assert len(actionable) == 303, f"expected 303 actionable, got {len(actionable)}"
    assert len(syn_only) == 67, f"expected 67 synergy-only, got {len(syn_only)}"
    assert len(notables) == 32, f"expected 32 notables, got {len(notables)}"
    assert len(hybrids) == 7, f"expected 7 hybrids, got {len(hybrids)}"
    assert len(mar2) == 4, f"expected 4 Elemental Witches, got {len(mar2)}"

    # Signal-coverage invariants (replaces legacy 370-count check)
    assert employ_npcs_check_ok(bond_rows), "zero-signal row detected!"
    assert len(bond_rows) == 666, f"expected 666 bond rows, got {len(bond_rows)}"
    assert 1000332 in bond_key_set and 1002570 in bond_key_set, "expected 1000332 and 1002570 retained"
    assert not (PRUNED_GENERIC_KEYS & bond_key_set), "pruned key leaked into bond_rows"
    assert all(r[15] and r[16] for r in bond_rows), "blank region_en or region_ptbr detected"

    # Cheat-only / unrecruitable / Patch 2.07.02 sanity checks
    for ck in (1002092, 1002090, 1002093, 1001779, 1000895, 1002490, 1003529):
        assert (by_ck[ck][3] & ROLE_CHEAT_ONLY) != 0, f"expected {ck} flagged cheat-only"
    for ck in (1000926, 1004253, 1003651, 1000195):
        assert (by_ck[ck][3] & ROLE_CHEAT_ONLY) == 0, f"expected {ck} NOT flagged cheat-only"
    for ck in (1002938, 1002939, 1002940, 1002941, 1001369, 164020, 401, 411, 1003988):
        assert (by_ck[ck][3] & ROLE_UNRECRUITABLE) != 0, f"expected {ck} flagged unrecruitable"
    assert by_ck[1001369][4] == 0, "Sylvia (1001369) must have marriageable == 0"
    assert by_ck[200010154][4] == 0 and by_ck[200010154][5] == 1, "Boris (200010154) must keep Trust gifts with marriageable == 0"

    # Verify 100% EN/PT names, zero broken markup, zero unmapped skills
    for r in bond_rows:
        assert r[1] and r[2], f"missing name for {r[0]}: {r[1]!r} / {r[2]!r}"
        for field in (r[1], r[2], r[7], r[8], r[10], r[11], r[15], r[16]):
            assert "<" not in field and ">" not in field, f"markup leak in {r[0]}: {field!r}"
        if r[9]:
            for sk in r[9].split(";"):
                assert int(sk) in skill_key_set, f"unmapped skill {sk} on {r[0]}"

    # Synergies validation
    assert len(synergy_rows) == 153, f"expected 153 synergy pairs, got {len(synergy_rows)}"
    pair_keys = [r[0] for r in synergy_rows]
    assert len(set(pair_keys)) == 153 and pair_keys == sorted(pair_keys)
    friendly = sum(1 for r in synergy_rows if r[3] == 0)
    hostile = sum(1 for r in synergy_rows if r[3] == 1)
    assert friendly == 32 and hostile == 121, (friendly, hostile)
    for pair_key, a, b, _rel in synergy_rows:
        assert a in bond_key_set and b in bond_key_set, f"dangling synergy {pair_key}: {a}, {b}"

    # Skills validation
    assert used_skill_keys.issubset(skill_key_set), used_skill_keys - skill_key_set
    for r in skill_rows:
        assert r[2] and r[3] and r[4] and r[5] and r[7], f"incomplete skill row {r}"

    # Rewards validation
    rew_by_ck = defaultdict(list)
    rew_by_kind = Counter()
    npcs_by_kind = defaultdict(set)
    for r in reward_rows:
        assert r[0] in bond_key_set, f"dangling reward char_key {r[0]}"
        assert r[1] in (1, 2, 3), f"bad reward_kind {r}"
        assert r[6] and r[7] and r[8] and r[9], f"missing reward text {r}"
        rew_by_ck[r[0]].append(r)
        rew_by_kind[r[1]] += 1
        npcs_by_kind[r[1]].add(r[0])

    # Key reward assertions
    adeline_sn = [r for r in rew_by_ck[1002092] if r[3] == 1000972]
    assert len(adeline_sn) == 1 and adeline_sn[0][1] == 3 and adeline_sn[0][5] == "3.0", adeline_sn
    patrigio_claw = [r for r in rew_by_ck[3631] if r[3] == 1000088]
    assert len(patrigio_claw) == 1 and patrigio_claw[0][1] == 1 and patrigio_claw[0][5] == "100.0", patrigio_claw
    for r in mar2:
        assert any(rw[1] == 2 for rw in rew_by_ck[r[0]]), f"missing witch_pool on {r[0]}"
    # Verify Scholar (175229) & Wandering Mercenary (175226) contain zero rt!=0 knowledge/chip noise
    assert all(r[3] not in range(1002990, 1003040) for r in reward_rows if r[2] == 175226), "Visione_Chip leaked in 175226!"
    assert all(r[3] != 41001 for r in reward_rows if r[2] == 175229), "Knowledge key leaked in 175229!"

    # Check UTF-8 no BOM, LF only on emitted files
    for p in (OUT_BONDS, OUT_SYNERGIES, OUT_SKILLS, OUT_REWARDS):
        raw = open(p, "rb").read()
        assert not raw.startswith(b"\xef\xbb\xbf"), f"BOM found in {p}"
        assert b"\r" not in raw, f"CR found in {p}"
        raw.decode("utf-8")

    print("VALIDATION PASSED:")
    print(f"  bonds.tsv:         {len(bond_rows)} rows (370 original + {len(expanded_new_keys)} net new; "
          f"{len(actionable)} actionable, {len(syn_only)} synergy-only, {len(named_only)} named-only, "
          f"{len(cheat_only)} cheat-only, {len(dlc_only_bond_keys)} dlc_01-only)")
    print(f"  roles detail:      {len(comrades)} comrades, {len(notables)} notables, {len(hybrids)} hybrids, "
          f"marriageable: {len(mar1)} Human + {len(mar2)} Witch")
    print(f"  regions:           {len(with_region)}/{len(bond_rows)} ({len(with_region)/len(bond_rows)*100:.1f}%) "
          f"mapped, {loc_spoiler_cnt} spoiler-flagged, {len(set(r[15] for r in with_region))} distinct regions")
    print(f"  bondsynergies.tsv: {len(synergy_rows)} pairs ({friendly} Friendly + {hostile} Hostile)")
    print(f"  bondskills.tsv:    {len(skill_rows)} skills ({len(used_skill_keys)} used by workers)")
    print(f"  bondrewards.tsv:   {len(reward_rows)} rows across {len(rew_by_ck)} NPCs "
          f"(kind1 unique={rew_by_kind[1]}/{len(npcs_by_kind[1])} NPCs, "
          f"kind2 witch={rew_by_kind[2]}/{len(npcs_by_kind[2])} NPCs, "
          f"kind3 archetype={rew_by_kind[3]}/{len(npcs_by_kind[3])} NPCs; "
          f"filtered {filtered_non_item_entries} non-item/knowledge entries)")
    print(f"  dedup merges:      {len(dedup_decisions)}")
    for nm, wck, wsk, drops in dedup_decisions[:8]:
        print(f"    {nm}: kept {wck} ({wsk}), dropped {drops}")


if __name__ == "__main__":
    main()

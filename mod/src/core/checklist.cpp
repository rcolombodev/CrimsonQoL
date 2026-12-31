#include "checklist.h"

#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

#include "itemdb.h"
#include "itemstats.h"
#include "log.h"
#include "paths.h"

namespace ml::Checklist
{
    static std::mutex                              g_mu;
    static std::unordered_map<uint32_t, CheckEntryState> g_states;
    static bool     g_dirty           = false;
    static DWORD    g_dirtySince      = 0;
    static uint32_t g_trackedKey      = 0;
    static bool     g_blockLegacyImport = false;
    static int      g_importedCount   = 0;
    static bool     g_baselineDone    = false;
    static std::vector<uint32_t> g_discoveries;
    static std::atomic<int>      g_sessionDiscoveries{ 0 };
    static std::atomic<uint64_t> g_version{ 1 };
    static std::mutex            g_goalMu;
    static std::vector<GoalNeedEntry> g_goalNeedsPinned;
    static std::vector<GoalNeedEntry> g_goalNeedsRoute;
    static std::vector<GoalNeedEntry> g_goalNeeds;

    static void RebuildMergedGoalNeedsLocked()
    {
        g_goalNeeds.clear();
        auto mergeFrom = [](const std::vector<GoalNeedEntry>& src) {
            for (const GoalNeedEntry& e : src)
            {
                if (e.need <= 0 || (e.key == 0 && e.tagSpec.empty())) continue;
                bool merged = false;
                for (GoalNeedEntry& dst : g_goalNeeds)
                {
                    if ((e.key != 0 && dst.key == e.key) ||
                        (e.key == 0 && dst.key == 0 && !e.tagSpec.empty() && dst.tagSpec == e.tagSpec))
                    {
                        if (e.need > dst.need) dst.need = e.need;
                        merged = true;
                        break;
                    }
                }
                if (!merged) g_goalNeeds.push_back(e);
            }
        };
        mergeFrom(g_goalNeedsPinned);
        mergeFrom(g_goalNeedsRoute);
    }

    static std::vector<CachedItemMeta> g_catalog;
    static std::unordered_set<uint32_t> g_catalogKeys;
    static size_t         g_catalogSize     = 0;
    static const Item*    g_catalogHead     = nullptr;
    static bool           g_statsValid      = false;
    static size_t         g_statsItemCount  = 0;
    static ChecklistStats g_cachedStats;
    static int            g_cachedSubTotal[static_cast<int>(ChecklistCat::Count)][8] = {};
    static int            g_cachedSubOwned[static_cast<int>(ChecklistCat::Count)][8] = {};

    static std::string ToLowerAscii(const std::string& s)
    {
        std::string r;
        r.reserve(s.size());
        for (size_t i = 0; i < s.size(); ++i)
        {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            if (c == 0xC3 && i + 1 < s.size())
            {
                const unsigned char n = static_cast<unsigned char>(s[i + 1]);
                char mapped = 0;
                if ((n >= 0x80 && n <= 0x85) || (n >= 0xA0 && n <= 0xA5)) mapped = 'a';
                else if (n == 0x87 || n == 0xA7) mapped = 'c';
                else if ((n >= 0x88 && n <= 0x8B) || (n >= 0xA8 && n <= 0xAB)) mapped = 'e';
                else if ((n >= 0x8C && n <= 0x8F) || (n >= 0xAC && n <= 0xAF)) mapped = 'i';
                else if (n == 0x91 || n == 0xB1) mapped = 'n';
                else if ((n >= 0x92 && n <= 0x96) || (n >= 0xB2 && n <= 0xB6)) mapped = 'o';
                else if ((n >= 0x99 && n <= 0x9C) || (n >= 0xB9 && n <= 0xBC)) mapped = 'u';
                else if (n == 0x9D || n == 0xBD || n == 0xBF) mapped = 'y';
                if (mapped) { r.push_back(mapped); ++i; continue; }
            }
            r.push_back(static_cast<char>(std::tolower(c)));
        }
        return r;
    }

    struct PtBrEntry
    {
        std::string name;
        std::string desc;
    };
    static std::unordered_map<uint32_t, PtBrEntry> g_ptbr;
    static bool                                    g_ptbrLoaded = false;

    static std::string UnescapeNewlines(const char* s, size_t len)
    {
        std::string out;
        out.reserve(len);
        for (size_t i = 0; i < len; ++i)
        {
            if (i + 1 < len && s[i] == '\\' && s[i + 1] == 'n')
            {
                out.push_back('\n');
                ++i;
            }
            else
            {
                out.push_back(s[i]);
            }
        }
        return out;
    }

    static void EnsurePtBrLocked()
    {
        if (g_ptbrLoaded) return;
        g_ptbrLoaded = true;
        std::string text;
        bool fromFile = false;
        if (!Paths::ReadDataText(L"CrimsonQoL.itemptbr.tsv", L"ML_ITEMPTBR_TSV", text, &fromFile))
            return;

        g_ptbr.reserve(8192);
        size_t pos = 0;
        bool header = true;
        while (pos < text.size())
        {
            size_t eol = text.find('\n', pos);
            if (eol == std::string::npos) eol = text.size();
            size_t lineLen = eol - pos;
            if (lineLen > 0 && text[pos + lineLen - 1] == '\r') --lineLen;
            if (lineLen > 0)
            {
                if (header && text.compare(pos, 4, "key\t") == 0)
                {
                    header = false;
                }
                else
                {
                    header = false;
                    const char* line = text.data() + pos;
                    const char* t1 = static_cast<const char*>(std::memchr(line, '\t', lineLen));
                    if (t1)
                    {
                        const uint32_t ik = static_cast<uint32_t>(std::strtoul(line, nullptr, 10));
                        const size_t nStart = static_cast<size_t>((t1 + 1) - line);
                        if (ik && nStart <= lineLen)
                        {
                            const char* t2 = static_cast<const char*>(std::memchr(line + nStart, '\t', lineLen - nStart));
                            PtBrEntry entry;
                            if (t2)
                            {
                                const size_t dStart = static_cast<size_t>((t2 + 1) - line);
                                entry.name.assign(line + nStart, static_cast<size_t>(t2 - (line + nStart)));
                                if (dStart < lineLen)
                                    entry.desc = UnescapeNewlines(line + dStart, lineLen - dStart);
                            }
                            else
                            {
                                entry.name.assign(line + nStart, lineLen - nStart);
                            }
                            g_ptbr.emplace(ik, std::move(entry));
                        }
                    }
                }
            }
            pos = (eol < text.size()) ? (eol + 1) : eol;
        }
        LOG("[checklist] loaded PT-BR item localization for %d items (%s)",
            static_cast<int>(g_ptbr.size()), fromFile ? "file" : "embedded");
    }

    static void BumpVersionLocked()
    {
        g_statsValid = false;
        g_version.fetch_add(1, std::memory_order_release);
    }

    uint64_t Version()
    {
        return g_version.load(std::memory_order_acquire);
    }

    bool IsHiddenDevItem(const Item& it)
    {
        if (it.stringKey.rfind("Dev_QA", 0) == 0 || it.name.rfind("[QA]", 0) == 0)
            return true;
        if (it.klass != "dev")
            return false;
        // Legitimate obtainable player items tagged class=="dev" in game tables:
        // - 68 Trade_*_PackedInVehicle wagon trade goods (sold at Trade Managers)
        // - 3 Abyss_InfiniteStat_* permanent stat boosts crafted at Abyss Forge (19994..19996)
        // - 1005447 Test_OneHandSpeargun ("Harpoon Gun", quest reward & craftable)
        if (it.stringKey.find("_PackedInVehicle") != std::string::npos)
            return false;
        if (it.stringKey.rfind("Abyss_InfiniteStat_", 0) == 0)
            return false;
        if (it.key == 1005447)
            return false;
        return true;
    }

    static void EnsureCatalogLocked()
    {
        EnsurePtBrLocked();
        const auto& all = ItemDb::All();
        const Item* head = all.empty() ? nullptr : &all.front();
        if (all.size() != g_catalogSize || head != g_catalogHead)
        {
            g_catalog.clear();
            g_catalog.reserve(all.size());
            g_catalogKeys.clear();
            g_catalogKeys.reserve(all.size());
            for (const Item& it : all)
            {
                // Keep confirmed dev/QA/cut items in ItemDb for runtime safety rules,
                // but out of the player-facing collection catalog and progress totals.
                // Persisted rows in CrimsonQoL.checklist.tsv are never deleted from disk.
                if (IsHiddenDevItem(it))
                    continue;
                CachedItemMeta m;
                m.item    = &it;
                m.cat     = CategoryOf(it);
                const int nSub = SubCategoryCount(m.cat);
                m.sub     = std::clamp(SubCategoryOf(it), 0, nSub - 1);
                m.loName  = ToLowerAscii(it.name);
                const auto ptit = g_ptbr.find(it.key);
                if (ptit != g_ptbr.end() && !ptit->second.name.empty())
                    m.loPtBrName = ToLowerAscii(ptit->second.name);
                m.loKey   = ToLowerAscii(it.stringKey);
                m.loClass = ToLowerAscii(it.klass);
                m.loTags  = ToLowerAscii(it.tags);
                g_catalogKeys.insert(it.key);
                g_catalog.push_back(std::move(m));
            }
            g_catalogSize = all.size();
            g_catalogHead = head;
            g_statsValid = false;
        }
    }

    const std::vector<CachedItemMeta>& Catalog()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureCatalogLocked();
        return g_catalog;
    }

    bool IsCatalogReady()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureCatalogLocked();
        return !g_catalog.empty();
    }

    bool IsInCatalog(uint32_t key)
    {
        if (key == 0) return false;
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureCatalogLocked();
        return g_catalogKeys.find(key) != g_catalogKeys.end();
    }

    bool PassesSourceFilter(const std::string& src, int originFilter, bool hideNoSourceItems)
    {
        // Mode 9 ("No source listed") explicitly asks to inspect unsourced items,
        // so it overrides hideNoSourceItems instead of producing an empty list.
        if (originFilter == 9) return src.empty();
        if (hideNoSourceItems && src.empty()) return false;
        if (originFilter == 0) return true;
        if (src.empty()) return false;

        struct OriginPrefix { const char* prefix; int group; };
        static constexpr OriginPrefix kOriginPrefixes[] = {
            // Canonical English prefixes (itemsources.v2.tsv)
            { "Shop: ",             1 }, { "Shop/Obj: ",        1 },
            { "Chest/Box: ",        2 }, { "World drop: ",      2 },
            { "World object: ",     2 }, { "Chest/Obj: ",       2 }, { "Map location: ", 2 },
            { "Drop: ",             3 }, { "Equip/Drop: ",      3 }, { "Steal: ",        3 },
            { "Quest: ",            4 }, { "Expedition: ",      4 },
            { "Craft: ",            5 }, { "Blueprint: ",       5 },
            { "Blueprint (site): ", 5 }, { "Recipe teaches: ",  5 },
            { "Trust: ",            6 }, { "Gift: ",            6 },
            { "Putpocket: ",        6 }, { "Threat: ",          6 },
            { "Capture/Fishing: ",  7 }, { "World gather: ",    7 },
            { "Gather: ",           7 }, { "Capture: ",         7 },
            { "Research: ",         7 }, { "MiniGame_Success: ", 7 }, { "Help: ", 7 },
            // Legacy PT-BR prefixes (backward compatibility)
            { "Loja: ",             1 },
            { "Bau/Caixa: ",        2 }, { "Chao do mundo: ",   2 },
            { "Objeto no mundo: ",  2 }, { "Local no mapa: ",   2 },
            { "Dropa de: ",         3 }, { "Furtar: ",          3 }, { "Esfolar: ",       3 },
            { "Missao: ",           4 }, { "Expedicao: ",       4 },
            { "Fabricar: ",         5 }, { "Projeto: ",         5 },
            { "Projeto do site: ",  5 }, { "Receita ensina: ",  5 },
            { "Confianca: ",        6 },
            { "Captura/Pesca: ",    7 }, { "Coleta no mundo: ", 7 },
            { "Coletar: ",          7 }, { "Capturar: ",        7 },
            { "Pesquisa: ",         7 },
        };
        if (originFilter == 8)
        {
            for (const auto& op : kOriginPrefixes)
                if (src.find(op.prefix) != std::string::npos) return false;
            return true;
        }
        for (const auto& op : kOriginPrefixes)
            if (op.group == originFilter && src.find(op.prefix) != std::string::npos) return true;
        return false;
    }

    static void EnsureStatsLocked()
    {
        EnsureCatalogLocked();
        if (g_statsValid && g_statsItemCount == g_catalogSize)
            return;

        g_cachedStats = ChecklistStats{};
        for (int ci = 0; ci < static_cast<int>(ChecklistCat::Count); ++ci)
            for (int s = 0; s < 8; ++s)
                g_cachedSubTotal[ci][s] = g_cachedSubOwned[ci][s] = 0;

        for (const CachedItemMeta& m : g_catalog)
        {
            const int ci = static_cast<int>(m.cat);
            ++g_cachedStats.total;
            ++g_cachedStats.catTotal[ci];
            ++g_cachedSubTotal[ci][m.sub];
            const auto s = g_states.find(m.item->key);
            const bool owned = (s != g_states.end() && s->second.IsOwned());
            if (owned)
            {
                ++g_cachedStats.owned;
                ++g_cachedStats.catOwned[ci];
                ++g_cachedSubOwned[ci][m.sub];
            }
            else
            {
                ++g_cachedStats.missing;
            }
        }
        g_statsItemCount = g_catalogSize;
        g_statsValid = true;
    }

    ChecklistCat CategoryOf(const Item& it)
    {
        auto hasTag = [&](const char* tag) { return it.HasTag(tag); };

        // 1. Abyss Gear
        if (hasTag("abyss-gear") || hasTag("abyss-gear-box") || hasTag("kuku-core") ||
            hasTag("kuku-power-core") || hasTag("recipe-abyss-gear"))
            return ChecklistCat::AbyssGear;

        // 2. Abyss
        if (hasTag("abyss-item") || hasTag("artifact") || hasTag("sealed-artifact"))
            return ChecklistCat::Abyss;

        // 3. Ships & Wagons
        if (hasTag("vehicle-part") || hasTag("recipe-vehicle") || hasTag("cannonball"))
            return ChecklistCat::Ships;

        // 4. Keys & Tokens
        if (hasTag("key") || hasTag("key-item") || hasTag("keepsake") || hasTag("treasure"))
            return ChecklistCat::Keys;

        // 4.5 Cooking Recipes & Dyes (checked BEFORE Lore "document" and Housing "dye")
        if (hasTag("recipe-food") || hasTag("recipe-potion") || hasTag("dye"))
            return ChecklistCat::Cooking;

        // 5. Lore & Writings
        if (hasTag("book") || hasTag("document") || hasTag("note") || hasTag("bounty-notice") ||
            hasTag("poster") || hasTag("skill-poster") || hasTag("skill-book") ||
            hasTag("recipe-book") || hasTag("treasure-map") || hasTag("legendary-animal-report"))
            return ChecklistCat::Lore;

        // 6. Mounts & Pets (Equipment & Feed items only; real Mounts & Pets come from Mounts()/Pets() TSVs)
        if (hasTag("mount-gear") || hasTag("mount-feed") || hasTag("mount-utility") || hasTag("pet-gear"))
            return ChecklistCat::MountsPets;

        // 7. Housing & Props
        if (hasTag("furniture") || hasTag("flower-pot") || hasTag("decoration") || hasTag("lamp") ||
            hasTag("painting") || hasTag("gimmick") || hasTag("recipe-furniture") ||
            hasTag("household") || hasTag("storage") || hasTag("collectible"))
            return ChecklistCat::Housing;

        // 8. Cooking & Elixirs (exclude non-dish rest-area utility packs -> Materials)
        if (!hasTag("rest-area") &&
            (hasTag("food") || hasTag("drink") || hasTag("elixir") || hasTag("potion") ||
             hasTag("cooking-basic") || hasTag("cooking-facility") || hasTag("field-cooked") ||
             hasTag("store-food")))
            return ChecklistCat::Cooking;

        // 9. Gear (Weapons, Armor, Shields, Accessories, Ammo)
        if (hasTag("weapon") || hasTag("armor") || hasTag("body-armor") || hasTag("shield") ||
            hasTag("boots") || hasTag("gloves") || hasTag("helm") || hasTag("cloak") ||
            hasTag("accessory") || hasTag("earring") || hasTag("necklace") || hasTag("ring") ||
            hasTag("ammo") || hasTag("ammo-bundle") || hasTag("arrow") || hasTag("bullet") ||
            hasTag("eyewear") || hasTag("mask") || hasTag("recipe-armor") || hasTag("damaged-gear"))
            return ChecklistCat::Gear;

        // 10. World Materials, Collectibles & Currencies
        return ChecklistCat::Materials;
    }

    const char* CategoryName(ChecklistCat cat)
    {
        switch (cat)
        {
            case ChecklistCat::Gear:       return "GEAR";
            case ChecklistCat::Lore:       return "LORE";
            case ChecklistCat::MountsPets: return "MOUNTS & PETS";
            case ChecklistCat::Housing:    return "HOUSING";
            case ChecklistCat::Cooking:    return "COOKING";
            case ChecklistCat::Abyss:      return "ABYSS";
            case ChecklistCat::Ships:      return "SHIPS & WAGONS";
            case ChecklistCat::Keys:       return "KEYS";
            case ChecklistCat::AbyssGear:  return "ABYSS GEAR";
            case ChecklistCat::Materials:  return "WORLD & MATERIALS";
            default:                       return "WORLD & MATERIALS";
        }
    }

    const char* CategorySubtitle(ChecklistCat cat)
    {
        switch (cat)
        {
            case ChecklistCat::Gear:       return "Weapons, armor, shields, accessories and gear sets.";
            case ChecklistCat::Lore:       return "Recipes, books, letters, notices and treasure maps.";
            case ChecklistCat::MountsPets: return "Mounts, adoptable pets, equipment and feed.";
            case ChecklistCat::Housing:    return "Furniture, lamps, decorations, dyes and blueprints.";
            case ChecklistCat::Cooking:    return "Every dish, potion, elixir, recipe and dye you can cook.";
            case ChecklistCat::Abyss:      return "Abyss artifacts, seals, relics and ancient challenges.";
            case ChecklistCat::Ships:      return "Sails, cannons, figureheads, wagons, parts and plans.";
            case ChecklistCat::Keys:       return "Keys, keepsakes, tokens and treasure discoveries.";
            case ChecklistCat::AbyssGear:  return "Abyssal gear, reactor cores, Kuku cores and blueprints.";
            case ChecklistCat::Materials:  return "Ores, herbs, fish, insects, trophies and trade goods.";
            default:                       return "Items across Pywel.";
        }
    }

    int SubCategoryCount(ChecklistCat cat)
    {
        switch (cat)
        {
            case ChecklistCat::Gear:       return 5; // Armor, Weapons, Shields, Accessories, Damaged
            case ChecklistCat::Lore:       return 5; // Recipes, Books, Letters, Posters, Maps
            case ChecklistCat::MountsPets: return 4; // Mounts, Pets, Equipment, Feed
            case ChecklistCat::Housing:    return 4; // Furniture, Decoration, Lighting & Dyes, Blueprints
            case ChecklistCat::Cooking:    return 5; // Dishes, Drinks, Elixirs & Potions, Cooking Recipes, Dyes
            case ChecklistCat::Abyss:      return 5; // Artifacts, Sealed Artifacts, Relics, Abyss Islands, Deep Abyss
            case ChecklistCat::Ships:      return 3; // Ship Parts, Wagons & Ammo, Blueprints
            case ChecklistCat::Keys:       return 3; // Keys, Tokens & Keepsakes, Treasures
            case ChecklistCat::AbyssGear:  return 3; // Abyss Equipment, Reactor Cores, Blueprints
            case ChecklistCat::Materials:  return 4; // Ores & Wood, Herbs & Crops, Fish & Insects, Trade & Trophies
            default:                       return 1;
        }
    }

    const char* SubCategoryName(ChecklistCat cat, int sub)
    {
        switch (cat)
        {
            case ChecklistCat::Gear: {
                static const char* k[] = { "Armor", "Weapons", "Shields", "Accessories", "Damaged" };
                return (sub >= 0 && sub < 5) ? k[sub] : k[0];
            }
            case ChecklistCat::Lore: {
                static const char* k[] = { "Recipes", "Books", "Letters & Notes", "Posters", "Treasure Maps" };
                return (sub >= 0 && sub < 5) ? k[sub] : k[0];
            }
            case ChecklistCat::MountsPets: {
                static const char* k[] = { "Mounts", "Pets", "Equipment", "Feed" };
                return (sub >= 0 && sub < 4) ? k[sub] : k[0];
            }
            case ChecklistCat::Housing: {
                static const char* k[] = { "Furniture", "Decorations", "Lighting & Dyes", "Blueprints" };
                return (sub >= 0 && sub < 4) ? k[sub] : k[0];
            }
            case ChecklistCat::Cooking: {
                static const char* k[] = { "Dishes", "Drinks", "Elixirs & Potions", "Cooking Recipes", "Dyes" };
                return (sub >= 0 && sub < 5) ? k[sub] : k[0];
            }
            case ChecklistCat::Abyss: {
                static const char* k[] = { "Abyss Artifacts", "Sealed Artifacts", "Abyss Relics", "Abyss Islands", "Deep Abyss" };
                return (sub >= 0 && sub < 5) ? k[sub] : k[0];
            }
            case ChecklistCat::Ships: {
                static const char* k[] = { "Ship Parts", "Wagons & Cannons", "Vehicle Plans" };
                return (sub >= 0 && sub < 3) ? k[sub] : k[0];
            }
            case ChecklistCat::Keys: {
                static const char* k[] = { "Keys", "Tokens & Keepsakes", "Treasures" };
                return (sub >= 0 && sub < 3) ? k[sub] : k[0];
            }
            case ChecklistCat::AbyssGear: {
                static const char* k[] = { "Abyss Gear", "Reactor Cores", "Abyss Blueprints" };
                return (sub >= 0 && sub < 3) ? k[sub] : k[0];
            }
            case ChecklistCat::Materials: {
                static const char* k[] = { "Ore, Stone & Wood", "Herbs & Crops", "Fish & Insects", "Trade & Trophies" };
                return (sub >= 0 && sub < 4) ? k[sub] : k[0];
            }
            default: return "All";
        }
    }

    bool IsProtectedKeyItem(const Item& it)
    {
        return it.HasTag("key-item") || it.HasTag("key") ||
               it.HasTag("quest-item") || it.HasTag("quest");
    }

    bool IsLegendaryGoldenBug(const Item& it)
    {
        if (it.key == 1004845u || it.key == 1004846u || it.key == 1004847u)
            return true;
        return it.stringKey == "Item_Golden_Butterfly" ||
               it.stringKey == "Item_Golden_Jewel_Beetle" ||
               it.stringKey == "Item_Golden_Rhinoceros_Beetle";
    }

    int SubCategoryOf(const Item& it)
    {
        const ChecklistCat cat = CategoryOf(it);
        switch (cat)
        {
            case ChecklistCat::Gear:
                if (it.HasTag("damaged-gear")) return 4;
                if (it.HasTag("shield")) return 2;
                if (it.HasTag("accessory") || it.HasTag("earring") || it.HasTag("necklace") || it.HasTag("ring") || it.HasTag("eyewear")) return 3;
                if (it.HasTag("weapon") || it.HasTag("ammo") || it.HasTag("ammo-bundle") || it.HasTag("arrow") || it.HasTag("bullet")) return 1;
                return 0;
            case ChecklistCat::Lore:
                if (it.HasTag("treasure-map")) return 4;
                if (it.HasTag("recipe-book") || it.HasTag("recipe-furniture") ||
                    it.HasTag("recipe-armor") || it.HasTag("recipe")) return 0;
                if (it.HasTag("poster") || it.HasTag("skill-poster")) return 3;
                if (it.HasTag("book") || it.HasTag("skill-book")) return 1;
                return 2;
            case ChecklistCat::MountsPets:
                if (it.HasTag("mount-feed")) return 3;
                if (it.HasTag("mount-gear") || it.HasTag("pet-gear") || it.HasTag("mount-utility")) return 2;
                return 0;
            case ChecklistCat::Housing:
                if (it.HasTag("recipe-furniture")) return 3;
                if (it.HasTag("lamp") || it.HasTag("dye") || it.HasTag("flower-pot")) return 2;
                if (it.HasTag("decoration") || it.HasTag("painting") || it.HasTag("ornament")) return 1;
                return 0;
            case ChecklistCat::Cooking:
                if (it.HasTag("dye")) return 4;
                if (it.HasTag("recipe-food") || it.HasTag("recipe-potion")) return 3;
                if (it.HasTag("elixir") || it.HasTag("potion")) return 2;
                if (it.HasTag("drink")) return 1;
                return 0;
            case ChecklistCat::Abyss:
                if (it.HasTag("sealed-artifact")) return 1;
                if (it.HasTag("artifact")) return 0;
                return 2;
            case ChecklistCat::Ships:
                if (it.HasTag("recipe-vehicle")) return 2;
                if (it.HasTag("cannonball") || it.klass.find("Wagon") != std::string::npos || it.stringKey.find("wagon") != std::string::npos) return 1;
                return 0;
            case ChecklistCat::Keys:
                if (it.HasTag("treasure")) return 2;
                if (it.HasTag("keepsake")) return 1;
                return 0;
            case ChecklistCat::AbyssGear:
                if (it.HasTag("recipe-abyss-gear")) return 2;
                if (it.HasTag("kuku-core") || it.HasTag("kuku-power-core")) return 1;
                return 0;
            case ChecklistCat::Materials:
                if (it.HasTag("fish") || it.HasTag("seafood") || it.HasTag("insect") ||
                    it.HasTag("amphibian") || IsLegendaryGoldenBug(it)) return 2;
                if (it.HasTag("herb") || it.HasTag("fruit") || it.HasTag("vegetable") || it.HasTag("seed") || it.HasTag("grain")) return 1;
                if (it.HasTag("ore") || it.HasTag("stone") || it.HasTag("wood")) return 0;
                return 3;
            default:
                return 0;
        }
    }

    static std::wstring ChecklistPath()
    {
        return Paths::ProfileFile(L"CrimsonQoL.checklist.tsv");
    }

    static std::wstring CrimsonQoLOwnedPath()
    {
        wchar_t buf[MAX_PATH] = {};
        const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
        if (!n || n >= MAX_PATH) return std::wstring();
        std::wstring d(buf);
        if (d.back() != L'\\') d += L'\\';
        return d + L"CrimsonQoL\\CrimsonQoL.owned.tsv";
    }

    static int ParseOwnedTsv(const std::wstring& path, bool mergeExisting, bool forceOverwrite, bool applyHeaders = true)
    {
        FILE* f = _wfopen(path.c_str(), L"rb");
        if (!f) return -1;

        char line[512];
        int imported = 0;
        while (fgets(line, sizeof line, f))
        {
            size_t len = strlen(line);
            while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) line[--len] = 0;
            if (!len) continue;
            if (strncmp(line, "#TRACKED\t", 9) == 0)
            {
                if (applyHeaders)
                    g_trackedKey = static_cast<uint32_t>(strtoul(line + 9, nullptr, 10));
                continue;
            }
            if (strncmp(line, "#NO_LEGACY_IMPORT\t1", 19) == 0)
            {
                if (applyHeaders)
                    g_blockLegacyImport = true;
                continue;
            }
            if (line[0] == '#' || strncmp(line, "key\t", 4) == 0) continue;

            char* p1 = strchr(line, '\t');
            if (!p1) continue;
            *p1++ = 0;
            char* p2 = strchr(p1, '\t');
            if (!p2) continue;
            *p2++ = 0;
            char* p3 = strchr(p2, '\t');
            if (p3) *p3++ = 0;
            char* p4 = p3 ? strchr(p3, '\t') : nullptr;
            if (p4) *p4++ = 0;

            const uint32_t key = static_cast<uint32_t>(strtoul(line, nullptr, 10));
            if (!key) continue;
            const bool    seen     = atoi(p1) != 0;
            const int     rawMan   = atoi(p2);
            const int     manual   = (rawMan == 0 || rawMan == 1) ? rawMan : -1;
            const int64_t found    = p3 ? _strtoi64(p3, nullptr, 10) : 0;
            const bool    deferred = p4 ? (atoi(p4) != 0) : false;

            auto it = g_states.find(key);
            if (it == g_states.end())
            {
                CheckEntryState st;
                st.seen     = seen;
                st.manual   = manual;
                st.found    = found;
                st.deferred = deferred && !st.IsOwned();
                if (st.seen || st.manual != -1 || st.found || st.deferred)
                {
                    g_states.emplace(key, st);
                    ++imported;
                }
            }
            else if (mergeExisting)
            {
                bool changed = false;
                if (seen && !it->second.seen) { it->second.seen = true; changed = true; }
                if (forceOverwrite && manual != -1 && it->second.manual == -1)
                {
                    it->second.manual = manual;
                    changed = true;
                }
                if (found > 0 && (it->second.found == 0 || found < it->second.found))
                {
                    it->second.found = found;
                    changed = true;
                }
                if (it->second.IsOwned() && it->second.deferred)
                {
                    it->second.deferred = false;
                    changed = true;
                }
                else if (forceOverwrite && deferred && !it->second.IsOwned() && !it->second.deferred)
                {
                    it->second.deferred = true;
                    changed = true;
                }
                if (changed) ++imported;
            }
        }
        fclose(f);
        return imported;
    }

    void Load(bool importLegacyCollection)
    {
        const bool allowLegacy = importLegacyCollection &&
                                 Paths::IsDefaultProfileName(Paths::ActiveProfile().c_str());
        {
            std::lock_guard<std::mutex> glk(g_goalMu);
            g_goalNeedsPinned.clear();
            g_goalNeedsRoute.clear();
            g_goalNeeds.clear();
        }
        bool saveNow = false;
        {
            std::lock_guard<std::mutex> lk(g_mu);
            g_states.clear();
            g_discoveries.clear();
            g_sessionDiscoveries.store(0, std::memory_order_relaxed);
            g_baselineDone = false;
            g_trackedKey = 0;
            g_blockLegacyImport = !allowLegacy;
            g_dirty = false;
            g_dirtySince = 0;
            g_importedCount = 0;

            const std::wstring ownPath = ChecklistPath();
            const int loaded = ParseOwnedTsv(ownPath, true, true);
            if (loaded >= 0)
            {
                if (g_states.empty() && !g_trackedKey && !g_blockLegacyImport)
                {
                    // Recover seamlessly if an earlier version left an empty header-only file.
                    const int imp = ParseOwnedTsv(CrimsonQoLOwnedPath(), false, true, false);
                    if (imp > 0)
                    {
                        g_importedCount = imp;
                        g_dirty = true;
                        g_dirtySince = GetTickCount();
                        saveNow = true;
                        LOG("[checklist] recovered %d entries from CrimsonQoL.owned.tsv", imp);
                    }
                }
                else
                {
                    LOG("[checklist] loaded %d tracked entries from CrimsonQoL.checklist.tsv", static_cast<int>(g_states.size()));
                }
            }
            else if (!g_blockLegacyImport)
            {
                const int imp = ParseOwnedTsv(CrimsonQoLOwnedPath(), false, true, false);
                if (imp > 0)
                {
                    g_importedCount = imp;
                    g_dirty = true;
                    g_dirtySince = GetTickCount();
                    saveNow = true;
                    LOG("[checklist] imported %d entries from CrimsonQoL.owned.tsv", imp);
                }
            }
            BumpVersionLocked();
        }
        if (saveNow) Save(true);
    }

    int ImportCrimsonQoL(bool mergeExisting)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        const int imp = ParseOwnedTsv(CrimsonQoLOwnedPath(), mergeExisting, true, false);
        if (imp > 0)
        {
            g_importedCount = imp;
            g_dirty = true;
            g_dirtySince = GetTickCount();
            BumpVersionLocked();
            LOG("[checklist] imported/merged %d entries from CrimsonQoL.owned.tsv", imp);
        }
        return imp < 0 ? 0 : imp;
    }

    static bool WriteFileLocked()
    {
        Paths::EnsureProfileDir();
        const std::wstring path = ChecklistPath();
        const std::wstring tmp  = path + L".tmp";
        FILE* f = _wfopen(tmp.c_str(), L"wb");
        if (!f) return false;

        fputs("# CrimsonQoL Checklist progression\n", f);
        if (g_blockLegacyImport) fputs("#NO_LEGACY_IMPORT\t1\n", f);
        fprintf(f, "#TRACKED\t%u\n", g_trackedKey);
        fputs("key\tseen\tmanual\tfound\tdeferred\n", f);
        for (const auto& kv : g_states)
        {
            const CheckEntryState& s = kv.second;
            if (!s.seen && s.manual == -1 && s.found == 0 && !s.deferred) continue;
            fprintf(f, "%u\t%d\t%d\t%lld\t%d\n", kv.first, s.seen ? 1 : 0, s.manual,
                    static_cast<long long>(s.found), s.deferred ? 1 : 0);
        }
        fclose(f);
        if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
        {
            DeleteFileW(tmp.c_str());
            return false;
        }
        g_dirty = false;
        return true;
    }

    bool Save(bool force)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (!force && !g_dirty) return true;
        if (g_states.empty() && g_trackedKey == 0 && !g_dirty && !force) return true;
        return WriteFileLocked();
    }

    void SaveIfDirty(bool force)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (!g_dirty) return;
        const DWORD now = GetTickCount();
        if (!force && (now - g_dirtySince) < 2500) return;
        WriteFileLocked();
    }

    namespace
    {
        std::mutex                              g_bagMu;
        std::unordered_map<uint32_t, long long> g_bagCounts;        // carried bag + storages/chests
        std::unordered_map<uint32_t, long long> g_carriedBagCounts; // carried bag bucket only

        void FillCountMap(const uint16_t* rows, const long long* qty, int count,
                          std::unordered_map<uint32_t, long long>& dst)
        {
            std::unordered_map<uint32_t, long long> next;
            if (rows && qty && count > 0)
            {
                next.reserve(static_cast<size_t>(count));
                for (int i = 0; i < count; ++i)
                {
                    if (qty[i] <= 0) continue;
                    const Item* it = ItemDb::ByRow(rows[i]);
                    if (!it || !it->key) continue;
                    next[it->key] += qty[i];
                }
            }
            std::lock_guard<std::mutex> lk(g_bagMu);
            dst.swap(next);
        }
    }

    void ObserveInventoryCounts(const uint16_t* rows, const long long* qty, int count)
    {
        if (!ItemDb::Loaded()) return;
        FillCountMap(rows, qty, count, g_bagCounts);
    }

    void ObserveCarriedBagCounts(const uint16_t* rows, const long long* qty, int count)
    {
        if (!ItemDb::Loaded()) return;
        FillCountMap(rows, qty, count, g_carriedBagCounts);
    }

    long long BagCount(uint32_t key)
    {
        if (!key) return 0;
        std::lock_guard<std::mutex> lk(g_bagMu);
        const auto it = g_bagCounts.find(key);
        return (it != g_bagCounts.end()) ? it->second : 0;
    }

    long long BagOnlyCount(uint32_t key)
    {
        if (!key) return 0;
        std::lock_guard<std::mutex> lk(g_bagMu);
        const auto it = g_carriedBagCounts.find(key);
        return (it != g_carriedBagCounts.end()) ? it->second : 0;
    }

    std::vector<BagItemSnapshot> BagSnapshot()
    {
        std::vector<BagItemSnapshot> out;
        std::lock_guard<std::mutex> lk(g_bagMu);
        out.reserve(g_bagCounts.size());
        for (const auto& kv : g_bagCounts)
        {
            if (kv.second <= 0) continue;
            const auto bit = g_carriedBagCounts.find(kv.first);
            const long long bagOnly = (bit != g_carriedBagCounts.end()) ? bit->second : 0;
            out.push_back({ kv.first, kv.second, bagOnly, std::max(0LL, kv.second - bagOnly) });
        }
        return out;
    }

    long long TagCount(const std::string& tagSpec,
                       long long* outBagOnly,
                       std::vector<std::pair<uint32_t, long long>>* outExamples)
    {
        if (outBagOnly) *outBagOnly = 0;
        if (outExamples) outExamples->clear();
        if (tagSpec.empty() || !ItemDb::Loaded()) return 0;

        std::vector<std::string> tokens;
        size_t pos = 0;
        while (pos < tagSpec.size())
        {
            while (pos < tagSpec.size() && (tagSpec[pos] == ' ' || tagSpec[pos] == '|')) ++pos;
            if (pos >= tagSpec.size()) break;
            size_t end = pos;
            while (end < tagSpec.size() && tagSpec[end] != ' ' && tagSpec[end] != '|') ++end;
            tokens.emplace_back(tagSpec.substr(pos, end - pos));
            pos = end;
        }
        if (tokens.empty()) return 0;

        std::lock_guard<std::mutex> lk(g_bagMu);
        long long total = 0;
        long long bagTotal = 0;
        for (const auto& kv : g_bagCounts)
        {
            if (kv.second <= 0) continue;
            const Item* it = ItemDb::Find(kv.first);
            if (!it) continue;
            bool match = false;
            for (const std::string& tok : tokens)
            {
                if (it->HasTag(tok)) { match = true; break; }
            }
            if (!match) continue;
            total += kv.second;
            const auto bit = g_carriedBagCounts.find(kv.first);
            if (bit != g_carriedBagCounts.end()) bagTotal += bit->second;
            if (outExamples) outExamples->emplace_back(kv.first, kv.second);
        }
        if (outBagOnly) *outBagOnly = bagTotal;
        if (outExamples && outExamples->size() > 1)
        {
            std::sort(outExamples->begin(), outExamples->end(), [](const auto& a, const auto& b) {
                return a.second > b.second;
            });
        }
        return total;
    }

    void ObserveInventoryRows(const uint16_t* rows, int count)
    {
        if (!rows || count <= 0 || !ItemDb::Loaded()) return;
        const int64_t nowSec = static_cast<int64_t>(time(nullptr));
        bool anyNew = false;

        std::lock_guard<std::mutex> lk(g_mu);
        for (int i = 0; i < count; ++i)
        {
            const Item* it = ItemDb::ByRow(rows[i]);
            if (!it || !it->key) continue;
            CheckEntryState& st = g_states[it->key];
            const bool wasOwned = st.IsOwned();
            if (!st.seen)
            {
                st.seen = true;
                if (st.found == 0) st.found = nowSec;
                if (st.deferred && st.IsOwned()) st.deferred = false;
                anyNew = true;
                if (g_baselineDone && !wasOwned)
                {
                    ++g_sessionDiscoveries;
                    if (g_discoveries.size() < 32)
                        g_discoveries.push_back(it->key);
                }
            }
            else if (st.deferred && st.IsOwned())
            {
                st.deferred = false;
                anyNew = true;
            }
        }
        g_baselineDone = true;
        if (anyNew)
        {
            g_dirty = true;
            g_dirtySince = GetTickCount();
            BumpVersionLocked();
        }
    }

    int ObserveOwnedKeys(const uint32_t* keys, int count)
    {
        if (!keys || count <= 0) return 0;
        const int64_t nowSec = static_cast<int64_t>(time(nullptr));
        bool anyDirty = false;
        int  newlyOwned = 0;

        std::lock_guard<std::mutex> lk(g_mu);
        for (int i = 0; i < count; ++i)
        {
            const uint32_t key = keys[i];
            if (!key) continue;
            CheckEntryState& st = g_states[key];
            const bool wasOwned = st.IsOwned();
            if (!st.seen)
            {
                st.seen = true;
                if (st.found == 0) st.found = nowSec;
                if (st.deferred && st.IsOwned()) st.deferred = false;
                anyDirty = true;
                if (!wasOwned && st.IsOwned())
                    ++newlyOwned;
            }
            else if (st.deferred && st.IsOwned())
            {
                st.deferred = false;
                anyDirty = true;
            }
        }
        if (anyDirty)
        {
            g_dirty = true;
            g_dirtySince = GetTickCount();
            BumpVersionLocked();
        }
        return newlyOwned;
    }

    bool IsOwned(uint32_t key)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        const auto it = g_states.find(key);
        return it != g_states.end() && it->second.IsOwned();
    }

    bool IsMissing(uint32_t key)
    {
        return !IsOwned(key);
    }

    bool IsDeferred(uint32_t key)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        const auto it = g_states.find(key);
        return it != g_states.end() && it->second.deferred && !it->second.IsOwned();
    }

    bool IsNearestEligible(uint32_t key)
    {
        if (!key) return false;
        std::lock_guard<std::mutex> lk(g_mu);
        const auto it = g_states.find(key);
        if (it == g_states.end()) return true;
        return !it->second.IsOwned() && !it->second.deferred;
    }

    int DeferredCount()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        int count = 0;
        for (const auto& kv : g_states)
        {
            if (kv.second.deferred && !kv.second.IsOwned())
                ++count;
        }
        return count;
    }

    CheckEntryState StateOf(uint32_t key)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        const auto it = g_states.find(key);
        return it != g_states.end() ? it->second : CheckEntryState{};
    }

    void SetManual(uint32_t key, int manual)
    {
        if (!key) return;
        const int norm = (manual == 0 || manual == 1) ? manual : -1;
        std::lock_guard<std::mutex> lk(g_mu);
        CheckEntryState& st = g_states[key];
        const bool clearDef = (st.deferred && (norm == 1 || (norm == -1 && st.seen)));
        if (st.manual == norm && !clearDef) return;
        st.manual = norm;
        if (norm == 1 && st.found == 0) st.found = static_cast<int64_t>(time(nullptr));
        if (st.IsOwned() && st.deferred) st.deferred = false;
        g_dirty = true;
        g_dirtySince = GetTickCount();
        BumpVersionLocked();
    }

    void CycleManual(uint32_t key)
    {
        if (!key) return;
        std::lock_guard<std::mutex> lk(g_mu);
        CheckEntryState& st = g_states[key];
        if (st.manual == -1) st.manual = 1;
        else if (st.manual == 1) st.manual = 0;
        else st.manual = -1;
        if (st.manual == 1 && st.found == 0) st.found = static_cast<int64_t>(time(nullptr));
        if (st.IsOwned() && st.deferred) st.deferred = false;
        g_dirty = true;
        g_dirtySince = GetTickCount();
        BumpVersionLocked();
    }

    void SetDeferred(uint32_t key, bool deferred)
    {
        if (!key) return;
        std::lock_guard<std::mutex> lk(g_mu);
        auto it = g_states.find(key);
        if (deferred)
        {
            if (it != g_states.end() && it->second.IsOwned())
            {
                if (!it->second.deferred) return;
                it->second.deferred = false;
            }
            else
            {
                CheckEntryState& st = g_states[key];
                if (st.deferred) return;
                st.deferred = true;
                if (g_trackedKey == key) g_trackedKey = 0;
            }
        }
        else
        {
            if (it == g_states.end() || !it->second.deferred) return;
            it->second.deferred = false;
        }
        g_dirty = true;
        g_dirtySince = GetTickCount();
        BumpVersionLocked();
    }

    int ClearAllDeferred()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        int cleared = 0;
        for (auto& kv : g_states)
        {
            if (kv.second.deferred)
            {
                kv.second.deferred = false;
                ++cleared;
            }
        }
        if (cleared > 0)
        {
            g_dirty = true;
            g_dirtySince = GetTickCount();
            BumpVersionLocked();
        }
        return cleared;
    }

    ChecklistStats ComputeStats()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureStatsLocked();
        return g_cachedStats;
    }

    void ComputeSubStats(ChecklistCat cat, int* totals, int* owned)
    {
        const int n = SubCategoryCount(cat);
        const int ci = static_cast<int>(cat);
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureStatsLocked();
        for (int i = 0; i < n; ++i)
        {
            totals[i] = g_cachedSubTotal[ci][i];
            owned[i]  = g_cachedSubOwned[ci][i];
        }
    }

    std::vector<std::pair<uint32_t, int64_t>> RecentHistory(int maxCount)
    {
        std::vector<std::pair<uint32_t, int64_t>> out;
        {
            std::lock_guard<std::mutex> lk(g_mu);
            out.reserve(g_states.size());
            for (const auto& kv : g_states)
                if (kv.second.IsOwned()) out.emplace_back(kv.first, kv.second.found);
        }
        auto cmp = [](const auto& a, const auto& b) {
            if (a.second != b.second) return a.second > b.second;
            return a.first > b.first;
        };
        if (maxCount > 0 && static_cast<int>(out.size()) > maxCount)
        {
            std::partial_sort(out.begin(), out.begin() + maxCount, out.end(), cmp);
            out.resize(maxCount);
        }
        else
        {
            std::sort(out.begin(), out.end(), cmp);
            if (maxCount <= 0) out.clear();
        }
        return out;
    }

    uint32_t TrackedKey()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        return g_trackedKey;
    }

    void SetTrackedKey(uint32_t key)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_trackedKey == key) return;
        g_trackedKey = key;
        g_dirty = true;
        g_dirtySince = GetTickCount();
        BumpVersionLocked();
    }

    std::vector<uint32_t> ConsumeDiscoveries()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        std::vector<uint32_t> out;
        out.swap(g_discoveries);
        return out;
    }

    int ImportedLastCount()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        return g_importedCount;
    }

    static std::unordered_map<uint32_t, std::string> g_sources;
    static bool                                      g_sourcesLoaded = false;

    const std::string& SourcesOf(uint32_t key)
    {
        static const std::string kEmpty;
        if (!key) return kEmpty;
        std::lock_guard<std::mutex> lk(g_mu);
        if (!g_sourcesLoaded)
        {
            g_sourcesLoaded = true;
            std::string text;
            bool fromFile = false;
            if (Paths::ReadDataText(L"CrimsonQoL.itemsources.tsv", L"ML_ITEMSOURCES_TSV", text, &fromFile))
            {
                g_sources.reserve(4096);
                size_t pos = 0;
                bool header = true;
                while (pos < text.size())
                {
                    size_t eol = text.find('\n', pos);
                    if (eol == std::string::npos) eol = text.size();
                    size_t lineLen = eol - pos;
                    if (lineLen > 0 && text[pos + lineLen - 1] == '\r') --lineLen;
                    if (lineLen > 0)
                    {
                        if (header && text.compare(pos, 4, "key\t") == 0)
                        {
                            header = false;
                        }
                        else
                        {
                            header = false;
                            const char* line = text.data() + pos;
                            const char* tab = static_cast<const char*>(std::memchr(line, '\t', lineLen));
                            if (tab)
                            {
                                const uint32_t ik = static_cast<uint32_t>(std::strtoul(line, nullptr, 10));
                                const size_t sStart = static_cast<size_t>((tab + 1) - line);
                                if (ik && sStart < lineLen)
                                    g_sources.emplace(ik, std::string(line + sStart, lineLen - sStart));
                            }
                        }
                    }
                    pos = (eol < text.size()) ? (eol + 1) : eol;
                }
                LOG("[checklist] loaded obtainment sources for %d items (%s)",
                    static_cast<int>(g_sources.size()), fromFile ? "file" : "embedded");
            }
        }
        const auto it = g_sources.find(key);
        return (it != g_sources.end()) ? it->second : kEmpty;
    }

    std::string CanonicalCoordSource(const std::string& raw)
    {
        if (raw.empty()) return {};
        if (_stricmp(raw.c_str(), "world") == 0 || _stricmp(raw.c_str(), "Mundo") == 0) return "world";
        if (_stricmp(raw.c_str(), "shop") == 0 || _stricmp(raw.c_str(), "Loja") == 0) return "shop";
        if (_stricmp(raw.c_str(), "chest") == 0 || _stricmp(raw.c_str(), "Bau") == 0 ||
            _stricmp(raw.c_str(), "Ba\xC3\xBA") == 0) return "chest";
        if (_stricmp(raw.c_str(), "expedition") == 0 || _stricmp(raw.c_str(), "Expedicao") == 0 ||
            _stricmp(raw.c_str(), "Expedi\xC3\xA7\xC3\xA3o") == 0) return "expedition";
        if (_stricmp(raw.c_str(), "recover") == 0 || _stricmp(raw.c_str(), "Recuperar") == 0) return "recover";
        if (_stricmp(raw.c_str(), "blacksmith") == 0 || _stricmp(raw.c_str(), "Ferreiro") == 0 ||
            _strnicmp(raw.c_str(), "Forge", 5) == 0 || _strnicmp(raw.c_str(), "Forja", 5) == 0) return "blacksmith";
        if (_stricmp(raw.c_str(), "research") == 0 || _stricmp(raw.c_str(), "Pesquisa") == 0) return "research";
        if (_stricmp(raw.c_str(), "map") == 0 || _stricmp(raw.c_str(), "Mapa") == 0) return "map";
        if (_stricmp(raw.c_str(), "quest") == 0 || _stricmp(raw.c_str(), "Missao") == 0) return "quest";
        return raw;
    }

    const char* CoordSourceLabelKey(const std::string& src)
    {
        const std::string c = CanonicalCoordSource(src);
        if (c == "world")      return "World";
        if (c == "shop")       return "Shop / Vendor";
        if (c == "chest")      return "Chest";
        if (c == "expedition") return "Expedition";
        if (c == "recover")    return "Recover";
        if (c == "blacksmith") return "Blacksmith";
        if (c == "research")   return "Research";
        if (c == "map")        return "Map";
        if (c == "quest")      return "Quest";
        return src.c_str();
    }

    bool ParseItemCoordLine(const std::string& line, uint32_t* outKey, ItemCoord* outCoord)
    {
        if (line.empty() || line.compare(0, 4, "key\t") == 0) return false;
        std::vector<std::string> cols;
        cols.reserve(10);
        size_t pos = 0;
        while (pos <= line.size())
        {
            const size_t tab = line.find('\t', pos);
            if (tab == std::string::npos)
            {
                cols.push_back(line.substr(pos));
                break;
            }
            cols.push_back(line.substr(pos, tab - pos));
            pos = tab + 1;
        }
        if (cols.size() < 5) return false;

        char* endKey = nullptr;
        const uint32_t ik = static_cast<uint32_t>(std::strtoul(cols[0].c_str(), &endKey, 10));
        if (!ik || endKey == cols[0].c_str()) return false;

        ItemCoord c;
        c.source = CanonicalCoordSource(cols[1]);

        // Detect 10-column v2 schema: key source layer x y z y_trusted region_id region_en ref_id
        // vs legacy 5-column schema:  key source x y z
        const bool isV2 = (cols.size() >= 6) &&
                          (_stricmp(cols[2].c_str(), "pywel") == 0 ||
                           _stricmp(cols[2].c_str(), "abyss") == 0);
        if (isV2)
        {
            c.layer = (_stricmp(cols[2].c_str(), "abyss") == 0) ? CoordLayer::Abyss : CoordLayer::Pywel;
            c.x = std::strtof(cols[3].c_str(), nullptr);
            c.y = std::strtof(cols[4].c_str(), nullptr);
            c.z = std::strtof(cols[5].c_str(), nullptr);
            c.yTrusted = (cols.size() >= 7 && !cols[6].empty()) ? (std::atoi(cols[6].c_str()) != 0) : false;
            c.regionId = (cols.size() >= 8 && !cols[7].empty()) ? static_cast<uint32_t>(std::strtoul(cols[7].c_str(), nullptr, 10)) : 0u;
            if (cols.size() >= 9) c.regionEn = cols[8];
            if (cols.size() >= 10) c.refId = cols[9];
        }
        else
        {
            c.layer = CoordLayer::Pywel;
            c.x = std::strtof(cols[2].c_str(), nullptr);
            c.y = std::strtof(cols[3].c_str(), nullptr);
            c.z = std::strtof(cols[4].c_str(), nullptr);
            c.yTrusted = false;
        }

        if (outKey) *outKey = ik;
        if (outCoord) *outCoord = std::move(c);
        return true;
    }

    namespace
    {
        std::unordered_map<uint32_t, ItemCoord> g_coords;
        std::vector<CoordEntry>                 g_coordsList;
        bool                                    g_coordsLoaded = false;

        void EnsureCoordsLocked()
        {
            if (g_coordsLoaded) return;
            g_coordsLoaded = true;
            std::string text;
            bool fromFile = false;
            if (!Paths::ReadDataText(L"CrimsonQoL.itemcoords.tsv", L"ML_ITEMCOORDS_TSV", text, &fromFile))
                return;

            g_coords.reserve(4096);
            g_coordsList.reserve(4096);
            size_t pos = 0;
            bool header = true;
            while (pos < text.size())
            {
                size_t eol = text.find('\n', pos);
                if (eol == std::string::npos) eol = text.size();
                size_t lineLen = eol - pos;
                if (lineLen > 0 && text[pos + lineLen - 1] == '\r') --lineLen;
                if (lineLen > 0)
                {
                    if (header && text.compare(pos, 4, "key\t") == 0)
                    {
                        header = false;
                    }
                    else
                    {
                        header = false;
                        std::string row(text.data() + pos, lineLen);
                        uint32_t ik = 0;
                        ItemCoord c;
                        if (ParseItemCoordLine(row, &ik, &c))
                        {
                            if (g_coords.emplace(ik, c).second)
                            {
                                CoordEntry ce;
                                ce.key      = ik;
                                ce.source   = c.source;
                                ce.x        = c.x;
                                ce.y        = c.y;
                                ce.z        = c.z;
                                ce.layer    = c.layer;
                                ce.yTrusted = c.yTrusted;
                                ce.regionId = c.regionId;
                                ce.regionEn = c.regionEn;
                                ce.refId    = c.refId;
                                g_coordsList.push_back(std::move(ce));
                            }
                        }
                    }
                }
                pos = (eol < text.size()) ? (eol + 1) : eol;
            }
            LOG("[checklist] loaded world coords for %d items (%s)",
                static_cast<int>(g_coords.size()), fromFile ? "file" : "embedded");
        }
    }

    const std::string& PtBrName(uint32_t key)
    {
        static const std::string kEmpty;
        if (!key) return kEmpty;
        std::lock_guard<std::mutex> lk(g_mu);
        EnsurePtBrLocked();
        const auto it = g_ptbr.find(key);
        return (it != g_ptbr.end()) ? it->second.name : kEmpty;
    }

    const std::string& PtBrDesc(uint32_t key)
    {
        static const std::string kEmpty;
        if (!key) return kEmpty;
        std::lock_guard<std::mutex> lk(g_mu);
        EnsurePtBrLocked();
        const auto it = g_ptbr.find(key);
        return (it != g_ptbr.end()) ? it->second.desc : kEmpty;
    }

    bool CoordsOf(uint32_t key, ItemCoord* out)
    {
        if (!key) return false;
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureCoordsLocked();
        const auto it = g_coords.find(key);
        if (it == g_coords.end()) return false;
        if (out) *out = it->second;
        return true;
    }

    void FillGridSnapshot(GridSnapshot& out)
    {
        const uint64_t curVer = Version();
        if (out.version == curVer && out.coordsLoaded) return;
        std::lock_guard<std::mutex> lk(g_mu);
        const uint64_t lockedVer = g_version.load(std::memory_order_acquire);
        if (out.version != lockedVer)
        {
            out.states = g_states;
            out.trackedKey = g_trackedKey;
            out.version = lockedVer;
        }
        if (!out.coordsLoaded)
        {
            EnsureCoordsLocked();
            out.coords = g_coords;
            out.coordsLoaded = true;
        }
    }

    std::vector<CoordEntry> AllCoords()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureCoordsLocked();
        return g_coordsList;
    }

    std::vector<StationCoord> ListCoordsBySource(const char* srcSubstr)
    {
        std::vector<StationCoord> out;
        if (!srcSubstr || !srcSubstr[0]) return out;
        const std::string target = CanonicalCoordSource(srcSubstr);
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureCoordsLocked();
        for (const auto& kv : g_coords)
        {
            if (_stricmp(kv.second.source.c_str(), target.c_str()) == 0 ||
                _stricmp(kv.second.source.c_str(), srcSubstr) == 0 ||
                strstr(kv.second.source.c_str(), target.c_str()) != nullptr ||
                strstr(kv.second.source.c_str(), srcSubstr) != nullptr)
            {
                // Dedup points sitting within ~8m so overlapping shop lists render cleanly
                bool dup = false;
                for (const StationCoord& ex : out)
                {
                    const float dx = ex.x - kv.second.x, dz = ex.z - kv.second.z;
                    if (dx * dx + dz * dz < 64.0f) { dup = true; break; }
                }
                if (!dup)
                    out.push_back({ kv.first, kv.second.x, kv.second.y, kv.second.z, kv.second.source });
            }
        }
        return out;
    }

    bool FindNearestBySource(const char* srcSubstr, float px, float pz, StationCoord* out)
    {
        if (!srcSubstr || !srcSubstr[0]) return false;
        const std::string target = CanonicalCoordSource(srcSubstr);
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureCoordsLocked();
        bool found = false;
        uint32_t bestKey = 0;
        const ItemCoord* bestCoord = nullptr;
        float bestD2 = 1e24f;
        for (const auto& kv : g_coords)
        {
            if (_stricmp(kv.second.source.c_str(), target.c_str()) == 0 ||
                _stricmp(kv.second.source.c_str(), srcSubstr) == 0 ||
                strstr(kv.second.source.c_str(), target.c_str()) != nullptr ||
                strstr(kv.second.source.c_str(), srcSubstr) != nullptr)
            {
                const float dx = kv.second.x - px, dz = kv.second.z - pz;
                const float d2 = dx * dx + dz * dz;
                if (!found || d2 < bestD2)
                {
                    found = true;
                    bestD2 = d2;
                    bestKey = kv.first;
                    bestCoord = &kv.second;
                }
            }
        }
        if (!found) return false;
        if (out && bestCoord) *out = { bestKey, bestCoord->x, bestCoord->y, bestCoord->z, bestCoord->source };
        return true;
    }

    namespace
    {
        std::vector<ItemSetEntry>                   g_sets;
        std::unordered_map<std::string, size_t>     g_setsByKey;
        bool                                        g_setsLoaded = false;

        std::vector<MountEntry>                     g_mounts;
        std::unordered_map<uint32_t, size_t>        g_mountsByKey;
        bool                                        g_mountsLoaded = false;

        std::vector<PetEntry>                       g_pets;
        std::unordered_map<uint32_t, size_t>        g_petsByKey;
        bool                                        g_petsLoaded = false;

        std::vector<AbyssLocationEntry>             g_abyssLocs;
        std::unordered_map<uint32_t, size_t>        g_abyssLocsByKey;
        std::unordered_set<uint32_t>                g_abyssNexusKids;
        std::unordered_set<uint32_t>                g_abyssTxKids;
        std::unordered_set<uint32_t>                g_abyssLiveLearnedKids;
        bool                                        g_abyssLocsLoaded = false;

        std::unordered_map<std::string, std::string> g_questPtBr;
        bool                                         g_questPtBrLoaded = false;

        template <typename Fn>
        void ForEachTsvRow(const wchar_t* filename, const wchar_t* resName, const char* hdrPrefix, Fn&& fn)
        {
            std::string text;
            bool fromFile = false;
            if (!Paths::ReadDataText(filename, resName, text, &fromFile))
                return;
            std::vector<std::string> cols;
            cols.reserve(16);
            size_t pos = 0;
            bool header = true;
            while (pos < text.size())
            {
                size_t eol = text.find('\n', pos);
                if (eol == std::string::npos) eol = text.size();
                size_t lineLen = eol - pos;
                if (lineLen > 0 && text[pos + lineLen - 1] == '\r') --lineLen;
                if (lineLen > 0)
                {
                    if (header && hdrPrefix && text.compare(pos, std::strlen(hdrPrefix), hdrPrefix) == 0)
                    {
                        header = false;
                    }
                    else
                    {
                        header = false;
                        cols.clear();
                        size_t s = pos;
                        const size_t end = pos + lineLen;
                        while (s <= end)
                        {
                            const size_t t = text.find('\t', s);
                            if (t == std::string::npos || t >= end)
                            {
                                cols.emplace_back(text.data() + s, end - s);
                                break;
                            }
                            cols.emplace_back(text.data() + s, t - s);
                            s = t + 1;
                        }
                        fn(cols);
                    }
                }
                pos = (eol < text.size()) ? (eol + 1) : eol;
            }
        }

        void EnsureSetsLocked()
        {
            if (g_setsLoaded) return;
            g_setsLoaded = true;
            ForEachTsvRow(L"CrimsonQoL.itemsets.tsv", L"ML_ITEMSETS_TSV", "set_key\t", [](const std::vector<std::string>& cols) {
                if (cols.size() < 3 || cols[0].empty()) return;
                ItemSetEntry e;
                e.setKey   = cols[0];
                e.namePtBr = cols[1];
                size_t p = 0;
                const std::string& csv = cols[2];
                while (p < csv.size())
                {
                    size_t c = csv.find(',', p);
                    if (c == std::string::npos) c = csv.size();
                    const uint32_t k = static_cast<uint32_t>(std::strtoul(csv.substr(p, c - p).c_str(), nullptr, 10));
                    if (k) e.itemKeys.push_back(k);
                    p = (c < csv.size()) ? (c + 1) : c;
                }
                if (cols.size() >= 4) e.effectPtBr = cols[3];
                if (!e.itemKeys.empty())
                {
                    g_setsByKey[e.setKey] = g_sets.size();
                    g_sets.push_back(std::move(e));
                }
            });
            LOG("[checklist] loaded %d armor sets", static_cast<int>(g_sets.size()));
        }

        void EnsureMountsLocked()
        {
            if (g_mountsLoaded) return;
            g_mountsLoaded = true;
            ForEachTsvRow(L"CrimsonQoL.mounts.tsv", L"ML_MOUNTS_TSV", "synth_key\t", [](const std::vector<std::string>& cols) {
                if (cols.size() < 7) return;
                MountEntry m;
                m.synthKey    = static_cast<uint32_t>(std::strtoul(cols[0].c_str(), nullptr, 10));
                m.charKey     = static_cast<uint32_t>(std::strtoul(cols[1].c_str(), nullptr, 10));
                if (!m.synthKey) return;
                m.familyPtBr  = cols[2];
                m.namePtBr    = cols[3];
                m.descPtBr    = UnescapeNewlines(cols[4].data(), cols[4].size());
                m.statsLine   = cols[5];
                m.howToObtain = cols[6];
                if (cols.size() >= 8)  m.trustItems = cols[7];
                if (cols.size() >= 10) m.coordName  = cols[9];
                if (cols.size() >= 13 && !cols[10].empty() && !cols[12].empty())
                {
                    m.x = std::strtof(cols[10].c_str(), nullptr);
                    m.y = std::strtof(cols[11].c_str(), nullptr);
                    m.z = std::strtof(cols[12].c_str(), nullptr);
                    m.hasCoord = true;
                }
                g_mountsByKey[m.synthKey] = g_mounts.size();
                g_mounts.push_back(std::move(m));
            });
            LOG("[checklist] loaded %d mounts", static_cast<int>(g_mounts.size()));
        }

        void EnsurePetsLocked()
        {
            if (g_petsLoaded) return;
            g_petsLoaded = true;
            ForEachTsvRow(L"CrimsonQoL.pets.tsv", L"ML_PETS_TSV", "synth_key\t", [](const std::vector<std::string>& cols) {
                if (cols.size() < 10) return;
                PetEntry p;
                p.synthKey       = static_cast<uint32_t>(std::strtoul(cols[0].c_str(), nullptr, 10));
                p.petKey         = static_cast<uint32_t>(std::strtoul(cols[1].c_str(), nullptr, 10));
                if (!p.synthKey) return;
                p.category       = cols[2];
                p.namePtBr       = cols[3];
                p.regionPtBr     = cols[4];
                p.descPtBr       = UnescapeNewlines(cols[5].data(), cols[5].size());
                p.favFoodPtBr    = cols[6];
                p.trustItemsPtBr = cols[7];
                p.tipPtBr        = cols[8];
                p.howToObtain    = cols[9];
                if (cols.size() >= 12) p.coordName = cols[11];
                if (cols.size() >= 15 && !cols[12].empty() && !cols[14].empty())
                {
                    p.x = std::strtof(cols[12].c_str(), nullptr);
                    p.y = std::strtof(cols[13].c_str(), nullptr);
                    p.z = std::strtof(cols[14].c_str(), nullptr);
                    p.hasCoord = true;
                }
                g_petsByKey[p.synthKey] = g_pets.size();
                g_pets.push_back(std::move(p));
            });
            LOG("[checklist] loaded %d ownable pets", static_cast<int>(g_pets.size()));
        }

        void EnsureAbyssLocationsLocked()
        {
            if (g_abyssLocsLoaded) return;
            g_abyssLocsLoaded = true;
            ForEachTsvRow(L"CrimsonQoL.abyss_locations.tsv", L"ML_ABYSS_LOCATIONS_TSV", "synth_key\t", [](const std::vector<std::string>& cols) {
                if (cols.size() < 13) return;
                AbyssLocationEntry e;
                e.synthKey       = static_cast<uint32_t>(std::strtoul(cols[0].c_str(), nullptr, 10));
                e.regionId       = static_cast<uint32_t>(std::strtoul(cols[1].c_str(), nullptr, 10));
                e.tier           = std::atoi(cols[2].c_str());
                e.knowledgeId    = static_cast<uint32_t>(std::strtoul(cols[3].c_str(), nullptr, 10));
                if (!e.synthKey || !e.regionId) return;
                e.internalName   = cols[4];
                e.nameEn         = cols[5];
                e.namePtBr       = cols[6];
                e.hasGate        = (cols[7] == "1");
                e.hasTransmitter = (cols[8] == "1");
                e.hasCoord       = (cols[12] == "1") && !cols[9].empty() && !cols[11].empty();
                if (e.hasCoord)
                {
                    e.x = std::strtof(cols[9].c_str(), nullptr);
                    e.y = std::strtof(cols[10].c_str(), nullptr);
                    e.z = std::strtof(cols[11].c_str(), nullptr);
                }
                if (cols.size() >= 14 && !cols[13].empty())
                    e.nexusKnowledgeId = static_cast<uint32_t>(std::strtoul(cols[13].c_str(), nullptr, 10));
                if (cols.size() >= 15 && !cols[14].empty())
                    e.txKnowledgeId    = static_cast<uint32_t>(std::strtoul(cols[14].c_str(), nullptr, 10));
                if (cols.size() >= 16) e.objectiveEn   = cols[15];
                if (cols.size() >= 17) e.objectivePtBr = cols[16];
                if (cols.size() >= 18) e.hintEn        = cols[17];
                if (cols.size() >= 19) e.hintPtBr      = cols[18];
                if (e.nexusKnowledgeId) g_abyssNexusKids.insert(e.nexusKnowledgeId);
                if (e.txKnowledgeId)    g_abyssTxKids.insert(e.txKnowledgeId);
                g_abyssLocsByKey[e.synthKey] = g_abyssLocs.size();
                g_abyssLocs.push_back(std::move(e));
            });
            LOG("[checklist] loaded %d abyss locations", static_cast<int>(g_abyssLocs.size()));
        }

        void EnsureQuestPtBrLocked()
        {
            if (g_questPtBrLoaded) return;
            g_questPtBrLoaded = true;
            g_questPtBr.reserve(12288);
            ForEachTsvRow(L"CrimsonQoL.questptbr.tsv", L"ML_QUESTPTBR_TSV", "en\t", [](const std::vector<std::string>& cols) {
                if (cols.size() < 2 || cols[0].empty() || cols[1].empty()) return;
                g_questPtBr.emplace(cols[0], cols[1]);
            });
            LOG("[checklist] loaded PT-BR quest localization for %d entries", static_cast<int>(g_questPtBr.size()));
        }
    }

    const std::vector<ItemSetEntry>& ItemSets()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureSetsLocked();
        return g_sets;
    }

    const ItemSetEntry* FindSet(const std::string& setKey)
    {
        if (setKey.empty()) return nullptr;
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureSetsLocked();
        const auto it = g_setsByKey.find(setKey);
        return (it != g_setsByKey.end()) ? &g_sets[it->second] : nullptr;
    }

    const std::vector<MountEntry>& Mounts()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureMountsLocked();
        return g_mounts;
    }

    const MountEntry* FindMount(uint32_t synthKey)
    {
        if (!synthKey) return nullptr;
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureMountsLocked();
        const auto it = g_mountsByKey.find(synthKey);
        return (it != g_mountsByKey.end()) ? &g_mounts[it->second] : nullptr;
    }

    bool IsLegendaryMount(const MountEntry& mount)
    {
        switch (mount.charKey)
        {
        case 31377:   // Royler
        case 31378:   // Rokade
        case 31379:   // Camora
        case 1000799: // Blackstar
        case 1003912: // Javali de Presa de Rocha (Rock Tusk Warthog)
        case 1003915: // Ibex Alpino da Geada (Icicle Edge Alpine Ibex)
        case 1003917: // Urso Branco da Geada (White Bear)
        case 1003918: // Presa Prateada (Silver Fang)
        case 1003919: // Cervo Branco (Snowwhite Deer)
        case 1004530: // Arraia-Manta Rosa (Pink Manta Ray)
        case 1004531: // Tubarao Dourado (Golden Shark)
        case 1004536: // Golfinho-rosa (Pink Dolphin)
            return true;
        default:
            return false;
        }
    }

    const std::vector<PetEntry>& Pets()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        EnsurePetsLocked();
        return g_pets;
    }

    const PetEntry* FindPet(uint32_t synthKey)
    {
        if (!synthKey) return nullptr;
        std::lock_guard<std::mutex> lk(g_mu);
        EnsurePetsLocked();
        const auto it = g_petsByKey.find(synthKey);
        return (it != g_petsByKey.end()) ? &g_pets[it->second] : nullptr;
    }

    const std::vector<AbyssLocationEntry>& AbyssLocations()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureAbyssLocationsLocked();
        return g_abyssLocs;
    }

    const AbyssLocationEntry* FindAbyssLocation(uint32_t synthKey)
    {
        if (!synthKey) return nullptr;
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureAbyssLocationsLocked();
        const auto it = g_abyssLocsByKey.find(synthKey);
        return (it != g_abyssLocsByKey.end()) ? &g_abyssLocs[it->second] : nullptr;
    }

    void SyncAbyssLiveKnowledge(const uint32_t* learnedKeys, size_t count)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureAbyssLocationsLocked();
        g_abyssLiveLearnedKids.clear();
        if (!learnedKeys || count == 0) return;
        for (size_t i = 0; i < count; ++i)
        {
            const uint32_t k = learnedKeys[i];
            if (!k) continue;
            if (g_abyssNexusKids.count(k) != 0 || g_abyssTxKids.count(k) != 0 ||
                k == 1006806u || k == 1007021u || k == 1007026u)
                g_abyssLiveLearnedKids.insert(k);
        }
    }

    void ClearAbyssLiveState()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_abyssLiveLearnedKids.clear();
    }

    bool IsAbyssNexusCompleted(uint32_t nexusKnowledgeId)
    {
        if (!nexusKnowledgeId) return false;
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureAbyssLocationsLocked();
        return g_abyssNexusKids.count(nexusKnowledgeId) != 0 &&
               g_abyssLiveLearnedKids.count(nexusKnowledgeId) != 0;
    }

    bool IsAbyssTransmitterActive(uint32_t txKnowledgeId)
    {
        if (!txKnowledgeId) return false;
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureAbyssLocationsLocked();
        return g_abyssTxKids.count(txKnowledgeId) != 0 &&
               g_abyssLiveLearnedKids.count(txKnowledgeId) != 0;
    }

    bool IsAbyssKnowledgeLearned(uint32_t knowledgeId)
    {
        if (!knowledgeId) return false;
        std::lock_guard<std::mutex> lk(g_mu);
        return g_abyssLiveLearnedKids.count(knowledgeId) != 0;
    }

    std::string QuestPtBrName(const std::string& enName)
    {
        if (enName.empty()) return enName;
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureQuestPtBrLocked();
        const auto it = g_questPtBr.find(enName);
        return (it != g_questPtBr.end()) ? it->second : enName;
    }

    std::string TranslateQuestListPtBr(const std::string& rawBody)
    {
        if (rawBody.empty()) return rawBody;
        std::lock_guard<std::mutex> lk(g_mu);
        EnsureQuestPtBrLocked();
        if (g_questPtBr.empty()) return rawBody;

        if (const auto fullIt = g_questPtBr.find(rawBody); fullIt != g_questPtBr.end())
            return fullIt->second;

        std::vector<std::string> raw;
        for (size_t p = 0; p < rawBody.size(); )
        {
            size_t c = rawBody.find(", ", p);
            if (c == std::string::npos) c = rawBody.size();
            raw.push_back(rawBody.substr(p, c - p));
            p = (c < rawBody.size()) ? (c + 2) : c;
        }

        auto isEllipsisCount = [](const std::string& s) {
            if (s.size() < 2 || s[0] != '+') return false;
            for (size_t i = 1; i < s.size(); ++i)
                if (s[i] < '0' || s[i] > '9') return false;
            return true;
        };

        std::vector<std::string> toks;
        toks.reserve(raw.size());
        for (size_t i = 0; i < raw.size(); )
        {
            if (i + 1 < raw.size() && !isEllipsisCount(raw[i + 1]))
            {
                const std::string cand = raw[i] + ", " + raw[i + 1];
                const size_t sep = cand.find(" - ");
                const std::string rhs = (sep != std::string::npos) ? cand.substr(sep + 3) : cand;
                if (raw[i + 1].find(" - ") == std::string::npos && g_questPtBr.find(rhs) != g_questPtBr.end())
                {
                    toks.push_back(cand);
                    i += 2;
                    continue;
                }
                if (raw[i].find(" - ") == std::string::npos && raw[i + 1].find(" - ") != std::string::npos)
                {
                    toks.push_back(cand);
                    i += 2;
                    continue;
                }
            }
            toks.push_back(raw[i]);
            ++i;
        }

        auto trPart = [&](const std::string& s) -> const std::string& {
            const auto it = g_questPtBr.find(s);
            return (it != g_questPtBr.end()) ? it->second : s;
        };

        std::string out;
        out.reserve(rawBody.size() + 32);
        for (size_t i = 0; i < toks.size(); ++i)
        {
            if (i > 0) out += ", ";
            const std::string& tok = toks[i];
            const size_t dash = tok.find(" - ");
            if (dash != std::string::npos)
            {
                out += trPart(tok.substr(0, dash));
                out += " - ";
                out += trPart(tok.substr(dash + 3));
            }
            else
            {
                out += trPart(tok);
            }
        }
        return out;
    }

    void Preload()
    {
        // Trigger SourcesOf initialization outside or cleanly before locking g_mu, or share g_mu cleanly
        SourcesOf(1);
        ItemStats::Load();
        std::lock_guard<std::mutex> lk(g_mu);
        EnsurePtBrLocked();
        EnsureCoordsLocked();
        EnsureSetsLocked();
        EnsureMountsLocked();
        EnsurePetsLocked();
        EnsureQuestPtBrLocked();
        EnsureCatalogLocked();
    }

    void SetGoalNeeds(const std::vector<GoalNeedEntry>& needs, GoalNeedSource source)
    {
        std::lock_guard<std::mutex> lk(g_goalMu);
        if (source == GoalNeedSource::CraftRoute)
            g_goalNeedsRoute = needs;
        else
            g_goalNeedsPinned = needs;
        RebuildMergedGoalNeedsLocked();
    }

    std::vector<GoalNeedEntry> GoalNeedsSnapshot()
    {
        std::lock_guard<std::mutex> lk(g_goalMu);
        return g_goalNeeds;
    }

    bool MatchesActiveGoalNeed(const Item& item, int* outHave, int* outNeed)
    {
        if (outHave) *outHave = 0;
        if (outNeed) *outNeed = 0;
        GoalNeedEntry matched{};
        bool found = false;
        {
            std::lock_guard<std::mutex> lk(g_goalMu);
            if (g_goalNeeds.empty()) return false;
            for (const GoalNeedEntry& e : g_goalNeeds)
            {
                if (e.need <= 0) continue;
                if (e.key && (e.key == item.key || (item.twin && e.key == item.twin)))
                {
                    matched = e;
                    found = true;
                    break;
                }
                if (!e.tagSpec.empty())
                {
                    size_t pos = 0;
                    while (pos < e.tagSpec.size())
                    {
                        while (pos < e.tagSpec.size() && (e.tagSpec[pos] == ' ' || e.tagSpec[pos] == '|')) ++pos;
                        if (pos >= e.tagSpec.size()) break;
                        size_t end = pos;
                        while (end < e.tagSpec.size() && e.tagSpec[end] != ' ' && e.tagSpec[end] != '|') ++end;
                        if (item.HasTag(e.tagSpec.substr(pos, end - pos)))
                        {
                            matched = e;
                            found = true;
                            break;
                        }
                        pos = end;
                    }
                    if (found) break;
                }
            }
        }
        if (!found) return false;
        const long long have = matched.key
            ? BagCount(matched.key)
            : TagCount(matched.tagSpec, nullptr, nullptr);
        const int haveClamped = static_cast<int>(std::min<long long>(have, 1000000LL));
        if (outHave) *outHave = haveClamped;
        if (outNeed) *outNeed = matched.need;
        return true;
    }

    int SessionDiscoveryCount()
    {
        return g_sessionDiscoveries.load(std::memory_order_relaxed);
    }
}

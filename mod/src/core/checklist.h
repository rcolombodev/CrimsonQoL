#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ml
{
    struct Item;

    enum class ChecklistCat
    {
        Gear = 0,
        Lore,
        MountsPets,
        Housing,
        Cooking,
        Abyss,
        Ships,
        Keys,
        AbyssGear,
        Materials,
        Count
    };

    struct CheckEntryState
    {
        bool    seen     = false;
        int     manual   = -1;    // -1 = auto (owned when seen), 1 = force owned, 0 = force missing
        int64_t found    = 0;     // Unix timestamp when first obtained
        bool    deferred = false; // temporary hide/defer from Nearest & active unobtained guidance

        bool IsOwned() const { return manual == 1 || (manual == -1 && seen); }
    };

    struct ChecklistStats
    {
        int total   = 0;
        int owned   = 0;
        int missing = 0;
        int catTotal[static_cast<int>(ChecklistCat::Count)] = {};
        int catOwned[static_cast<int>(ChecklistCat::Count)] = {};
    };

    struct CachedItemMeta
    {
        const Item*  item = nullptr;
        ChecklistCat cat  = ChecklistCat::Materials;
        int          sub  = 0;
        std::string  loName;
        std::string  loPtBrName; // pre-lowercased + accent-folded for instant zero-alloc search
        std::string  loKey;
        std::string  loClass;
        std::string  loTags;
    };

    // Persistent progression checklist backed by ItemDb + live inventory scans +
    // optional first-run import from CrimsonQoL.owned.tsv.
    namespace Checklist
    {
        uint64_t Version();
        void     Preload(); // eager background preload of catalog, sources, PT-BR strings, coords, sets, mounts & pets
        const std::vector<CachedItemMeta>& Catalog();
        bool     IsHiddenDevItem(const Item& it);
        bool     IsCatalogReady();
        bool     IsInCatalog(uint32_t key);
        // Evaluates Collection UI source filtering: originFilter (0=All, 1..8=source groups,
        // 9="No source listed") combined with optional hideNoSourceItems toggle.
        // Selecting originFilter == 9 explicitly overrides hideNoSourceItems.
        bool     PassesSourceFilter(const std::string& src, int originFilter, bool hideNoSourceItems);
        ChecklistCat CategoryOf(const Item& it);
        const char*  CategoryName(ChecklistCat cat);
        const char*  CategorySubtitle(ChecklistCat cat);

        int          SubCategoryCount(ChecklistCat cat);
        const char*  SubCategoryName(ChecklistCat cat, int sub);
        int          SubCategoryOf(const Item& it);

        // True for progression/mechanic key items (key-item, key, quest, quest-item)
        // that must remain in the backpack even when a matching gear/misc subcategory
        // is stored into Personal Storage.
        bool         IsProtectedKeyItem(const Item& it);
        // True for the 3 legendary golden bugs (Golden Butterfly / Golden Jewel Beetle /
        // Golden Rhinoceros Beetle) whose shipped item rows lack the insect tag.
        bool         IsLegendaryGoldenBug(const Item& it);
        void         ComputeSubStats(ChecklistCat cat, int* totals, int* owned);
        std::vector<std::pair<uint32_t, int64_t>> RecentHistory(int maxCount = 80);

        void Load(bool importLegacyCollection = true);
        bool Save(bool force = false);
        void SaveIfDirty(bool force = false);

        // Imports marks from %LOCALAPPDATA%\CrimsonQoL\CrimsonQoL.owned.tsv.
        // When mergeExisting is false, only fills keys not already marked. Returns imported count.
        int ImportCrimsonQoL(bool mergeExisting);

        // Marks live inventory item rows as seen=true automatically. Safe from worker thread.
        void ObserveInventoryRows(const uint16_t* rows, int count);
        // Strictly additive: marks arbitrary keys (including synthetic mount/pet keys)
        // as seen=true without ever unchecking existing or manually marked entries.
        // Returns the count of keys that transitioned from unowned to owned.
        int  ObserveOwnedKeys(const uint32_t* keys, int count);
        void ObserveInventoryCounts(const uint16_t* rows, const long long* qty, int count);
        void ObserveCarriedBagCounts(const uint16_t* rows, const long long* qty, int count);
        long long BagCount(uint32_t key);     // Total across carried bag + storages/chests
        long long BagOnlyCount(uint32_t key); // Carried bag only
        struct BagItemSnapshot
        {
            uint32_t  key = 0;
            long long total = 0;
            long long bagOnly = 0;
            long long inStorage = 0;
        };
        std::vector<BagItemSnapshot> BagSnapshot();
        long long TagCount(const std::string& tagSpec,
                           long long* outBagOnly = nullptr,
                           std::vector<std::pair<uint32_t, long long>>* outExamples = nullptr);

        bool IsOwned(uint32_t key);
        bool IsMissing(uint32_t key);
        bool IsDeferred(uint32_t key);
        bool IsNearestEligible(uint32_t key);
        int  DeferredCount();
        CheckEntryState StateOf(uint32_t key);

        // Cycles manual override (-1 -> 1 -> 0 -> -1) or sets it explicitly.
        void SetManual(uint32_t key, int manual);
        void CycleManual(uint32_t key);
        // Temporarily hides/defers an unobtained item from Nearest selection,
        // HUD/compass/route guidance, and the default active unobtained view.
        // Auto-clears when the item is obtained (live or manual).
        void SetDeferred(uint32_t key, bool deferred);
        // Unhides all currently hidden/deferred items at once. Returns count cleared.
        int  ClearAllDeferred();

        ChecklistStats ComputeStats();

        // Optional tracked item key highlighted on Radar & Checklist.
        uint32_t TrackedKey();
        void     SetTrackedKey(uint32_t key);

        enum class CoordLayer : uint8_t
        {
            Pywel = 0,
            Abyss = 1,
        };

        struct ItemCoord
        {
            std::string source;
            float       x = 0.0f;
            float       y = 0.0f;
            float       z = 0.0f;
            CoordLayer  layer = CoordLayer::Pywel;
            bool        yTrusted = false;
            uint32_t    regionId = 0;
            std::string regionEn;
            std::string refId;

            bool IsAbyss() const { return layer == CoordLayer::Abyss; }
        };

        struct GridSnapshot
        {
            uint64_t version = 0;
            uint32_t trackedKey = 0;
            bool     coordsLoaded = false;
            std::unordered_map<uint32_t, CheckEntryState> states;
            std::unordered_map<uint32_t, ItemCoord>       coords;
        };
        // Refreshes out under a single lock only when Checklist::Version() changes
        // (or coordinates haven't been loaded yet).
        void FillGridSnapshot(GridSnapshot& out);

        struct ItemSetEntry
        {
            std::string setKey;
            std::string namePtBr;
            std::vector<uint32_t> itemKeys;
            std::string effectPtBr;
        };

        struct MountEntry
        {
            uint32_t    synthKey = 0;
            uint32_t    charKey  = 0;
            std::string familyPtBr;
            std::string namePtBr;
            std::string descPtBr;
            std::string statsLine;
            std::string howToObtain;
            std::string trustItems;
            std::string coordName;
            float x = 0.0f;
            float y = 0.0f;
            float z = 0.0f;
            bool  hasCoord = false;
        };

        struct PetEntry
        {
            uint32_t    synthKey = 0;
            uint32_t    petKey   = 0;
            std::string category; // "dog", "cat", "bird", "other"
            std::string namePtBr;
            std::string regionPtBr;
            std::string descPtBr;
            std::string favFoodPtBr;
            std::string trustItemsPtBr;
            std::string tipPtBr;
            std::string howToObtain;
            std::string coordName;
            float x = 0.0f;
            float y = 0.0f;
            float z = 0.0f;
            bool  hasCoord = false;
        };

        struct AbyssLocationEntry
        {
            uint32_t    synthKey    = 0; // 0x85000000u | regionId
            uint32_t    regionId    = 0;
            int         tier        = 0; // 0 = Abyss Islands (Abyss_Lv1 + Riddle Square), 1 = Deep Abyss (Abyss_Lv2)
            uint32_t    knowledgeId = 0;
            std::string internalName;
            std::string nameEn;
            std::string namePtBr;
            bool        hasGate        = false;
            bool        hasTransmitter = false;
            float       x = 0.0f;
            float       y = 0.0f;
            float       z = 0.0f;
            bool        hasCoord = false;
            uint32_t    nexusKnowledgeId = 0;
            uint32_t    txKnowledgeId    = 0;
            std::string objectiveEn;
            std::string objectivePtBr;
            std::string hintEn;
            std::string hintPtBr;
        };

        // Pipe-separated obtainment lines loaded from MasterLooter.itemsources.tsv (empty if none).
        const std::string& SourcesOf(uint32_t key);

        // Official PT-BR name & description loaded lazily from MasterLooter.itemptbr.tsv.
        const std::string& PtBrName(uint32_t key);
        const std::string& PtBrDesc(uint32_t key);

        // Official PT-BR quest & quest-group localization loaded lazily from MasterLooter.questptbr.tsv.
        std::string QuestPtBrName(const std::string& enName);
        std::string TranslateQuestListPtBr(const std::string& rawBody);

        // Static world coordinate loaded lazily from MasterLooter.itemcoords.tsv.
        std::string CanonicalCoordSource(const std::string& raw);
        const char* CoordSourceLabelKey(const std::string& src);
        bool ParseItemCoordLine(const std::string& line, uint32_t* outKey, ItemCoord* outCoord);
        bool CoordsOf(uint32_t key, ItemCoord* out);
        struct CoordEntry
        {
            uint32_t    key = 0;
            std::string source;
            float       x = 0.0f, y = 0.0f, z = 0.0f;
            CoordLayer  layer = CoordLayer::Pywel;
            bool        yTrusted = false;
            uint32_t    regionId = 0;
            std::string regionEn;
            std::string refId;
        };
        std::vector<CoordEntry> AllCoords();
        struct StationCoord
        {
            uint32_t    key = 0;
            float       x = 0.0f, y = 0.0f, z = 0.0f;
            std::string source;
        };
        std::vector<StationCoord> ListCoordsBySource(const char* srcSubstr);
        bool FindNearestBySource(const char* srcSubstr, float px, float pz, StationCoord* out);

        // Official Armor Sets, Mounts, and Ownable Pets loaded lazily from embedded TSVs.
        const std::vector<ItemSetEntry>& ItemSets();
        const ItemSetEntry*              FindSet(const std::string& setKey);
        const std::vector<MountEntry>&   Mounts();
        const MountEntry*                FindMount(uint32_t synthKey);
        bool                             IsLegendaryMount(const MountEntry& mount);
        const std::vector<PetEntry>&     Pets();
        const PetEntry*                  FindPet(uint32_t synthKey);
        const std::vector<AbyssLocationEntry>& AbyssLocations();
        const AbyssLocationEntry*              FindAbyssLocation(uint32_t synthKey);
        void SyncAbyssLiveKnowledge(const uint32_t* learnedKeys, size_t count);
        void ClearAbyssLiveState();
        bool IsAbyssNexusCompleted(uint32_t nexusKnowledgeId);
        bool IsAbyssTransmitterActive(uint32_t txKnowledgeId);
        bool IsAbyssKnowledgeLearned(uint32_t knowledgeId);

        inline constexpr int      kBossRushStageCount = 10;
        inline constexpr uint32_t kBossRushMaskAll    = (1u << kBossRushStageCount) - 1u;
        inline int CountBossRushDone(uint32_t mask)
        {
            mask &= kBossRushMaskAll;
            int n = 0;
            for (int i = 0; i < kBossRushStageCount; ++i)
                if (mask & (1u << i)) ++n;
            return n;
        }

        // Newly discovered item keys observed after the initial bag snapshot.
        std::vector<uint32_t> ConsumeDiscoveries();

        // Thread-safe active goal ingredient targets synced between UI/Goals and Loot Engine.
        enum class GoalNeedSource : uint8_t
        {
            Goals      = 0,
            CraftRoute = 1,
        };
        struct GoalNeedEntry
        {
            uint32_t    key = 0;
            std::string tagSpec;
            int         need = 0;
        };
        void SetGoalNeeds(const std::vector<GoalNeedEntry>& needs,
                          GoalNeedSource source = GoalNeedSource::Goals);
        std::vector<GoalNeedEntry> GoalNeedsSnapshot();
        bool MatchesActiveGoalNeed(const Item& item, int* outHave = nullptr, int* outNeed = nullptr);
        int  SessionDiscoveryCount();

        int ImportedLastCount();
    }
}

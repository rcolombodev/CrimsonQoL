#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "checklist.h"
#include "mappins.h"

namespace ml::RadarCache
{
    inline constexpr float kCellMeters = 50.0f;

    inline int32_t QuantizeCoord(float v)
    {
        return static_cast<int32_t>(std::floor(v / kCellMeters));
    }

    inline int64_t CellKey(int32_t cx, int32_t cz)
    {
        return (static_cast<int64_t>(cx) << 32) | static_cast<uint32_t>(cz);
    }

    enum class MarkerSource : uint8_t
    {
        StaticCoord = 0,
        LiveNearby  = 1,
        UserPin     = 2,
        RouteTarget = 3,
    };

    struct StaticNode
    {
        uint32_t              key = 0;
        float                 x = 0.0f, y = 0.0f, z = 0.0f;
        int                   tier = 0;
        int                   category = -1; // ChecklistCat index or -1
        bool                  isChest = false;
        bool                  isAcquire = true;
        Checklist::CoordLayer layer = Checklist::CoordLayer::Pywel;
        bool                  yTrusted = false;
        std::string           source;
        std::string           regionEn;
        std::string           name;
    };

    struct StaticQuery
    {
        float    px = 0.0f;
        float    pz = 0.0f;
        float    radius = 55.0f;
        uint32_t categoryMask = (1u << 10) - 1u;
        uint32_t rarityMask = 0x3Fu;
        int      minTier = 0;
        bool     hideOwned = true;
        bool     hideOpenedChests = true;
        bool     acquireOnly = true;
        bool     hideDeferred = true;
        uint8_t  layerMask = MapOverlayUtil::kLayerBitAll;
    };

    struct LiveInput
    {
        uint32_t    eid = 0;
        uint32_t    itemKey = 0;
        PinKind     kind = PinKind::Custom;
        float       x = 0.0f, y = 0.0f, z = 0.0f;
        float       dist = 0.0f;
        int         tier = 0;
        int         category = -1;
        bool        lootable = false;
        bool        missing = false;
        bool        isChest = false;
        bool        isGoalNeed = false;
        bool        isCorpse = false;
        bool        retired = false;
        const char* name = "";
    };

    struct RouteTargetInput
    {
        bool        active = false;
        uint32_t    itemKey = 0;
        float       x = 0.0f, y = 0.0f, z = 0.0f;
        bool        isStation = false;
        const char* label = "";
    };

    struct RadarMarker
    {
        MarkerSource source = MarkerSource::StaticCoord;
        PinKind      kind = PinKind::Custom;
        uint32_t     pinId = 0;
        uint32_t     itemKey = 0;
        float        x = 0.0f, y = 0.0f, z = 0.0f;
        float        dx = 0.0f, dz = 0.0f;
        float        dist = 0.0f; // horizontal XZ distance in meters
        int          tier = 0;
        int          category = -1;
        bool         isChest = false;
        bool         isMissing = false;
        bool         isGoalNeed = false;
        bool         isRouteTarget = false;
        bool         isFollowed = false;
        bool         isLootable = false;
        Checklist::CoordLayer layer = Checklist::CoordLayer::Pywel;
        bool         yTrusted = true;
        char         name[64] = "";
        char         sourceTag[32] = "";
        char         regionEn[64] = "";
    };

    struct CacheStats
    {
        uint64_t indexGeneration = 0;
        size_t   indexedNodes = 0;
        size_t   cellCount = 0;
        uint64_t cellQueryRebuilds = 0;
        uint64_t cacheHits = 0;
        int32_t  cachedCellX = 0;
        int32_t  cachedCellZ = 0;
    };

    class SpatialIndex
    {
    public:
        using OwnedFn       = std::function<bool(uint32_t)>;
        using OpenedChestFn = std::function<bool(float, float, float)>;
        using GoalNeedFn    = std::function<bool(uint32_t)>;
        using DeferredFn    = std::function<bool(uint32_t)>;

        // Builds the quantized 50m spatial hash grid from explicit coordinates (great for tests).
        void RebuildFromCoords(const std::vector<Checklist::CoordEntry>& coords);

        // Lazily loads from Checklist::AllCoords() once.
        void EnsureLoaded();

        // Returns cached static nodes in the quantized cell neighborhood around (q.px, q.pz).
        // Recomputes only when quantized cell, checklist/opened-chest version, or filter options change.
        const std::vector<StaticNode>& QueryStatic(const StaticQuery& q,
                                                   uint64_t checklistVer,
                                                   uint64_t openedChestsVer,
                                                   const OwnedFn& isOwnedFn = {},
                                                   const OpenedChestFn& isOpenedFn = {},
                                                   const DeferredFn& isDeferredFn = {});

        // Finds the closest matching static node within maxRadius (XZ) around (q.px, q.pz)
        // using the 50m spatial hash grid (pruning cells farther than current best distance).
        bool FindNearestStatic(const StaticQuery& q,
                               float maxRadius,
                               uint64_t checklistVer,
                               uint64_t openedChestsVer,
                               StaticNode* outNode,
                               float* outDist = nullptr,
                               const OwnedFn& isOwnedFn = {},
                               const OpenedChestFn& isOpenedFn = {},
                               const DeferredFn& isDeferredFn = {}) const;

        // Combines cached static markers, live nearby entities, user MapPins, and the active CraftRoute target.
        void BuildCombinedSnapshot(bool hasPos, float px, float py, float pz,
                                   const RadarOptions& opt,
                                   const LiveInput* nearby, int nearbyCount,
                                   const std::vector<MapPin>& pins,
                                   const RouteTargetInput& routeTarget,
                                   uint64_t checklistVer,
                                   uint64_t openedChestsVer,
                                   std::vector<RadarMarker>& outMarkers,
                                   const OwnedFn& isOwnedFn = {},
                                   const OpenedChestFn& isOpenedFn = {},
                                   const GoalNeedFn& isGoalNeedFn = {},
                                   const DeferredFn& isDeferredFn = {});

        CacheStats Stats() const;

    private:
        struct CachedQueryKey
        {
            bool     valid = false;
            int32_t  cellX = 0, cellZ = 0;
            float    radius = 0.0f;
            uint32_t categoryMask = 0;
            uint32_t rarityMask = 0;
            int      minTier = 0;
            bool     hideOwned = true;
            bool     hideOpenedChests = true;
            bool     acquireOnly = true;
            bool     hideDeferred = true;
            uint8_t  layerMask = MapOverlayUtil::kLayerBitAll;
            uint64_t checklistVer = 0;
            uint64_t openedChestsVer = 0;
            uint64_t indexGen = 0;

            bool Matches(const StaticQuery& q, int32_t cx, int32_t cz,
                         uint64_t cVer, uint64_t oVer, uint64_t idxGen) const;
        };

        struct QuerySlot
        {
            CachedQueryKey          key{};
            std::vector<StaticNode> nodes;
            uint64_t                lastUsed = 0;
        };
        static constexpr size_t kQuerySlots = 4;

        std::unordered_map<int64_t, std::vector<StaticNode>> m_cells;
        size_t   m_indexedNodes = 0;
        uint64_t m_indexGen = 0;
        bool     m_loadedFromChecklist = false;

        QuerySlot               m_slots[kQuerySlots]{};
        uint64_t                m_queryTick = 0;
        uint64_t                m_cellQueryRebuilds = 0;
        uint64_t                m_cacheHits = 0;
        int32_t                 m_lastCachedCellX = 0;
        int32_t                 m_lastCachedCellZ = 0;
    };

    // Returns true for items excluded from Missing nearby / SpatialIndex / Next missing nearby:
    // housing-only camp fixtures and instant-use permanent bag/document tokens.
    bool IsExcludedFromMissingNearby(const Item& it);

    // Single shared UI-thread 50x50m spatial index (reused by HUD radar/compass, WorldMap, and Overview).
    SpatialIndex& SharedCache();
    SpatialIndex& HudCache();
    SpatialIndex& WorldMapCache();
}

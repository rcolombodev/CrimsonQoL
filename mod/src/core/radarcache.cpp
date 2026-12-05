#include "radarcache.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "itemdb.h"
#include "openedchests.h"

namespace ml::RadarCache
{
    namespace
    {
        bool IsAcquireSource(const std::string& src)
        {
            return src != "Ferreiro" && src != "Recuperar";
        }

        void CopyStr(char* dst, size_t cap, const char* src)
        {
            if (!cap) return;
            if (!src) { dst[0] = 0; return; }
            std::snprintf(dst, cap, "%s", src);
        }

        bool DefaultOwned(uint32_t key)
        {
            return Checklist::IsOwned(key);
        }

        bool DefaultOpened(float x, float y, float z)
        {
            return OpenedChests::IsOpened(x, y, z);
        }

        bool DefaultGoalNeed(uint32_t key)
        {
            if (!key) return false;
            const Item* it = ItemDb::Find(key);
            return it ? Checklist::MatchesActiveGoalNeed(*it) : false;
        }
    }

    bool SpatialIndex::CachedQueryKey::Matches(const StaticQuery& q, int32_t cx, int32_t cz,
                                               uint64_t cVer, uint64_t oVer, uint64_t idxGen) const
    {
        return valid &&
               cellX == cx && cellZ == cz &&
               std::fabs(radius - q.radius) < 0.01f &&
               categoryMask == q.categoryMask &&
               rarityMask == q.rarityMask &&
               minTier == q.minTier &&
               hideOwned == q.hideOwned &&
               hideOpenedChests == q.hideOpenedChests &&
               acquireOnly == q.acquireOnly &&
               checklistVer == cVer &&
               openedChestsVer == oVer &&
               indexGen == idxGen;
    }

    void SpatialIndex::RebuildFromCoords(const std::vector<Checklist::CoordEntry>& coords)
    {
        m_cells.clear();
        m_indexedNodes = 0;
        m_cachedKey.valid = false;
        m_cachedNodes.clear();

        for (const Checklist::CoordEntry& ce : coords)
        {
            if (!ce.key || !std::isfinite(ce.x) || !std::isfinite(ce.z)) continue;
            StaticNode sn{};
            sn.key = ce.key;
            sn.x = ce.x;
            sn.y = ce.y;
            sn.z = ce.z;
            sn.source = ce.source;
            sn.isAcquire = IsAcquireSource(ce.source);
            sn.isChest = (ce.source == "Bau");

            if (const Item* it = ItemDb::Find(ce.key))
            {
                sn.tier = std::clamp(it->tier, 0, 5);
                sn.category = static_cast<int>(Checklist::CategoryOf(*it));
                const std::string& pt = Checklist::PtBrName(ce.key);
                sn.name = !pt.empty() ? pt : it->name;
                if (!sn.isChest && (it->klass == "chest" || it->klass == "container" || it->klass == "storage"))
                    sn.isChest = true;
            }
            else
            {
                const std::string& pt = Checklist::PtBrName(ce.key);
                if (!pt.empty()) sn.name = pt;
                else
                {
                    char buf[32];
                    std::snprintf(buf, sizeof buf, "#%u", ce.key);
                    sn.name = buf;
                }
            }

            const int64_t ck = CellKey(QuantizeCoord(sn.x), QuantizeCoord(sn.z));
            m_cells[ck].push_back(std::move(sn));
            ++m_indexedNodes;
        }
        ++m_indexGen;
    }

    void SpatialIndex::EnsureLoaded()
    {
        if (m_loadedFromChecklist) return;
        m_loadedFromChecklist = true;
        RebuildFromCoords(Checklist::AllCoords());
    }

    const std::vector<StaticNode>& SpatialIndex::QueryStatic(const StaticQuery& q,
                                                             uint64_t checklistVer,
                                                             uint64_t openedChestsVer,
                                                             const OwnedFn& isOwnedFn,
                                                             const OpenedChestFn& isOpenedFn)
    {
        const int32_t cx = QuantizeCoord(q.px);
        const int32_t cz = QuantizeCoord(q.pz);
        if (m_cachedKey.Matches(q, cx, cz, checklistVer, openedChestsVer, m_indexGen))
        {
            ++m_cacheHits;
            return m_cachedNodes;
        }

        const OwnedFn& ownedCheck = isOwnedFn ? isOwnedFn : OwnedFn(DefaultOwned);
        const OpenedChestFn& openedCheck = isOpenedFn ? isOpenedFn : OpenedChestFn(DefaultOpened);

        // Expand around the center of the current quantized cell by half-diagonal
        // of the cell so moving anywhere inside (cx, cz) never misses edge nodes.
        const float cellCenterX = (static_cast<float>(cx) + 0.5f) * kCellMeters;
        const float cellCenterZ = (static_cast<float>(cz) + 0.5f) * kCellMeters;
        const float queryRadius = std::max(0.0f, q.radius) + kCellMeters * 0.75f;
        const float queryR2 = queryRadius * queryRadius;
        const int32_t cellSpan = static_cast<int32_t>(std::ceil(queryRadius / kCellMeters));

        m_cachedNodes.clear();
        for (int32_t ix = cx - cellSpan; ix <= cx + cellSpan; ++ix)
        {
            for (int32_t iz = cz - cellSpan; iz <= cz + cellSpan; ++iz)
            {
                const auto it = m_cells.find(CellKey(ix, iz));
                if (it == m_cells.end()) continue;
                for (const StaticNode& sn : it->second)
                {
                    if (q.acquireOnly && !sn.isAcquire) continue;
                    const float dx = sn.x - cellCenterX;
                    const float dz = sn.z - cellCenterZ;
                    if (dx * dx + dz * dz > queryR2) continue;

                    if (sn.category >= 0 && sn.category < static_cast<int>(ChecklistCat::Count))
                    {
                        if ((q.categoryMask & (1u << sn.category)) == 0) continue;
                    }
                    const int clampedTier = std::clamp(sn.tier, 0, 5);
                    if ((q.rarityMask & (1u << clampedTier)) == 0) continue;
                    if (q.minTier > 0 && sn.tier < q.minTier) continue;

                    if (q.hideOwned && ownedCheck(sn.key)) continue;
                    if (q.hideOpenedChests && sn.isChest && openedCheck(sn.x, sn.y, sn.z)) continue;

                    m_cachedNodes.push_back(sn);
                }
            }
        }

        m_cachedKey.valid = true;
        m_cachedKey.cellX = cx;
        m_cachedKey.cellZ = cz;
        m_cachedKey.radius = q.radius;
        m_cachedKey.categoryMask = q.categoryMask;
        m_cachedKey.rarityMask = q.rarityMask;
        m_cachedKey.minTier = q.minTier;
        m_cachedKey.hideOwned = q.hideOwned;
        m_cachedKey.hideOpenedChests = q.hideOpenedChests;
        m_cachedKey.acquireOnly = q.acquireOnly;
        m_cachedKey.checklistVer = checklistVer;
        m_cachedKey.openedChestsVer = openedChestsVer;
        m_cachedKey.indexGen = m_indexGen;
        ++m_cellQueryRebuilds;
        return m_cachedNodes;
    }

    void SpatialIndex::BuildCombinedSnapshot(bool hasPos, float px, float py, float pz,
                                             const RadarOptions& opt,
                                             const LiveInput* nearby, int nearbyCount,
                                             const std::vector<MapPin>& pins,
                                             const RouteTargetInput& routeTarget,
                                             uint64_t checklistVer,
                                             uint64_t openedChestsVer,
                                             std::vector<RadarMarker>& outMarkers,
                                             const OwnedFn& isOwnedFn,
                                             const OpenedChestFn& isOpenedFn,
                                             const GoalNeedFn& isGoalNeedFn)
    {
        (void)py;
        outMarkers.clear();

        const OwnedFn& ownedCheck = isOwnedFn ? isOwnedFn : OwnedFn(DefaultOwned);
        const OpenedChestFn& openedCheck = isOpenedFn ? isOpenedFn : OpenedChestFn(DefaultOpened);
        const GoalNeedFn& goalCheck = isGoalNeedFn ? isGoalNeedFn : GoalNeedFn(DefaultGoalNeed);

        const float range = std::clamp(opt.hudRange, 15.0f, 300.0f);

        auto matchesFilters = [&](int category, int tier) -> bool {
            if (category >= 0 && category < static_cast<int>(ChecklistCat::Count))
            {
                if ((opt.mapItemCategoryMask & (1u << category)) == 0) return false;
            }
            const int clampedTier = std::clamp(tier, 0, 5);
            if ((opt.mapRarityMask & (1u << clampedTier)) == 0) return false;
            if (opt.mapMinTier > 0 && tier < opt.mapMinTier) return false;
            return true;
        };

        // 1) Static coordinates from quantized spatial cache (zero linear scan of itemcoords.tsv).
        if (hasPos && opt.radarShowStatic)
        {
            StaticQuery sq{};
            sq.px = px;
            sq.pz = pz;
            sq.radius = range;
            sq.categoryMask = opt.mapItemCategoryMask;
            sq.rarityMask = opt.mapRarityMask;
            sq.minTier = opt.mapMinTier;
            sq.hideOwned = true;
            sq.hideOpenedChests = true;
            sq.acquireOnly = true;

            const std::vector<StaticNode>& statics = QueryStatic(sq, checklistVer, openedChestsVer, ownedCheck, openedCheck);
            outMarkers.reserve(statics.size() + static_cast<size_t>(std::max(0, nearbyCount)) + pins.size() + 1);
            for (const StaticNode& sn : statics)
            {
                const float dx = sn.x - px;
                const float dz = sn.z - pz;
                const float dist = std::hypot(dx, dz);
                if (dist > range) continue;

                RadarMarker m{};
                m.source = MarkerSource::StaticCoord;
                m.kind = sn.isChest ? PinKind::Chest : PinKind::Collectible;
                m.itemKey = sn.key;
                m.x = sn.x; m.y = sn.y; m.z = sn.z;
                m.dx = dx; m.dz = dz; m.dist = dist;
                m.tier = sn.tier;
                m.category = sn.category;
                m.isChest = sn.isChest;
                m.isMissing = true;
                m.isGoalNeed = goalCheck(sn.key);
                CopyStr(m.name, sizeof m.name, sn.name.c_str());
                CopyStr(m.sourceTag, sizeof m.sourceTag, sn.source.c_str());
                outMarkers.push_back(m);
            }
        }

        // Helper to detect an existing marker at nearly the same coordinate/key to avoid visual clutter.
        auto findMatchingMarker = [&](uint32_t key, float x, float z, bool chest) -> RadarMarker* {
            for (RadarMarker& m : outMarkers)
            {
                if (key && m.itemKey == key)
                {
                    const float dx = m.x - x, dz = m.z - z;
                    if (dx * dx + dz * dz <= 36.0f) return &m;
                }
                if (chest && m.isChest)
                {
                    const float dx = m.x - x, dz = m.z - z;
                    if (dx * dx + dz * dz <= 25.0f) return &m;
                }
            }
            return nullptr;
        };

        // 2) Live nearby entities from loot::CopyNearby.
        if (hasPos && nearby && nearbyCount > 0)
        {
            for (int i = 0; i < nearbyCount; ++i)
            {
                const LiveInput& ln = nearby[i];
                if (ln.isChest && openedCheck(ln.x, ln.y, ln.z)) continue;
                const float dx = ln.x - px;
                const float dz = ln.z - pz;
                const float dist = std::hypot(dx, dz);
                if (dist > range) continue;
                const bool ownedItem = (ln.itemKey != 0 && ownedCheck(ln.itemKey));
                if (!ln.lootable && !ln.isChest && !ln.missing && ownedItem) continue;
                if (ln.itemKey && !ln.isGoalNeed && !ln.isChest && !ln.lootable && !matchesFilters(ln.category, ln.tier))
                    continue;

                if (RadarMarker* existing = findMatchingMarker(ln.itemKey, ln.x, ln.z, ln.isChest))
                {
                    existing->source = MarkerSource::LiveNearby;
                    existing->x = ln.x; existing->y = ln.y; existing->z = ln.z;
                    existing->dx = dx; existing->dz = dz; existing->dist = dist;
                    existing->isLootable = existing->isLootable || ln.lootable;
                    existing->isGoalNeed = existing->isGoalNeed || ln.isGoalNeed || goalCheck(ln.itemKey);
                    existing->isMissing = existing->isMissing || ln.missing;
                    continue;
                }

                RadarMarker m{};
                m.source = MarkerSource::LiveNearby;
                m.kind = ln.kind;
                m.itemKey = ln.itemKey;
                m.x = ln.x; m.y = ln.y; m.z = ln.z;
                m.dx = dx; m.dz = dz; m.dist = dist;
                m.tier = ln.tier;
                m.category = ln.category;
                m.isChest = ln.isChest;
                m.isMissing = ln.missing;
                m.isGoalNeed = ln.isGoalNeed || goalCheck(ln.itemKey);
                m.isLootable = ln.lootable;
                CopyStr(m.name, sizeof m.name, ln.name);
                outMarkers.push_back(m);
            }
        }

        // 3) User & auto pins from MapPins::Snapshot().
        if (hasPos)
        {
            for (const MapPin& pin : pins)
            {
                const bool followed = (opt.followedPin != 0 && opt.followedPin == pin.id);
                if (!followed && pin.itemKey != 0 && ownedCheck(pin.itemKey)) continue;
                if (!followed && pin.kind == PinKind::Chest && openedCheck(pin.x, pin.y, pin.z)) continue;

                const float dx = pin.x - px;
                const float dz = pin.z - pz;
                const float dist = std::hypot(dx, dz);
                if (!followed && dist > range) continue;

                int tier = 0;
                int cat = -1;
                if (pin.itemKey)
                {
                    if (const Item* it = ItemDb::Find(pin.itemKey))
                    {
                        tier = std::clamp(it->tier, 0, 5);
                        cat = static_cast<int>(Checklist::CategoryOf(*it));
                        if (!followed && !matchesFilters(cat, tier)) continue;
                    }
                }

                if (RadarMarker* existing = findMatchingMarker(pin.itemKey, pin.x, pin.z, pin.kind == PinKind::Chest))
                {
                    existing->pinId = pin.id;
                    existing->isFollowed = existing->isFollowed || followed;
                    if (followed) existing->kind = pin.kind;
                    continue;
                }

                RadarMarker m{};
                m.source = MarkerSource::UserPin;
                m.kind = pin.kind;
                m.pinId = pin.id;
                m.itemKey = pin.itemKey;
                m.x = pin.x; m.y = pin.y; m.z = pin.z;
                m.dx = dx; m.dz = dz; m.dist = dist;
                m.tier = tier;
                m.category = cat;
                m.isChest = (pin.kind == PinKind::Chest);
                m.isMissing = (pin.itemKey != 0 && !ownedCheck(pin.itemKey));
                m.isGoalNeed = goalCheck(pin.itemKey);
                m.isFollowed = followed;
                CopyStr(m.name, sizeof m.name, pin.name);
                outMarkers.push_back(m);
            }
        }

        // 4) Active CraftingRouteTracker (Auto-GPS Phase 2A) target — always included for radar rim & compass.
        if (hasPos && routeTarget.active)
        {
            const float dx = routeTarget.x - px;
            const float dz = routeTarget.z - pz;
            const float dist = std::hypot(dx, dz);

            bool merged = false;
            for (RadarMarker& m : outMarkers)
            {
                const float mdx = m.x - routeTarget.x;
                const float mdz = m.z - routeTarget.z;
                if ((routeTarget.itemKey && m.itemKey == routeTarget.itemKey && (mdx * mdx + mdz * mdz) <= 64.0f) ||
                    (mdx * mdx + mdz * mdz) <= 9.0f)
                {
                    m.isRouteTarget = true;
                    merged = true;
                    break;
                }
            }
            if (!merged)
            {
                RadarMarker m{};
                m.source = MarkerSource::RouteTarget;
                m.kind = PinKind::Collectible;
                m.itemKey = routeTarget.itemKey;
                m.x = routeTarget.x; m.y = routeTarget.y; m.z = routeTarget.z;
                m.dx = dx; m.dz = dz; m.dist = dist;
                if (routeTarget.itemKey)
                {
                    if (const Item* it = ItemDb::Find(routeTarget.itemKey))
                    {
                        m.tier = std::clamp(it->tier, 0, 5);
                        m.category = static_cast<int>(Checklist::CategoryOf(*it));
                    }
                }
                m.isGoalNeed = !routeTarget.isStation;
                m.isRouteTarget = true;
                CopyStr(m.name, sizeof m.name, routeTarget.label);
                outMarkers.push_back(m);
            }
        }

        // Priority sort: route/followed first, then goals, then nearest.
        std::stable_sort(outMarkers.begin(), outMarkers.end(), [](const RadarMarker& a, const RadarMarker& b) {
            if (a.isRouteTarget != b.isRouteTarget) return a.isRouteTarget;
            if (a.isFollowed != b.isFollowed) return a.isFollowed;
            if (a.isGoalNeed != b.isGoalNeed) return a.isGoalNeed;
            return a.dist < b.dist;
        });
    }

    CacheStats SpatialIndex::Stats() const
    {
        CacheStats s{};
        s.indexGeneration = m_indexGen;
        s.indexedNodes = m_indexedNodes;
        s.cellCount = m_cells.size();
        s.cellQueryRebuilds = m_cellQueryRebuilds;
        s.cacheHits = m_cacheHits;
        s.cachedCellX = m_cachedKey.cellX;
        s.cachedCellZ = m_cachedKey.cellZ;
        return s;
    }

    SpatialIndex& HudCache()
    {
        static SpatialIndex s_hud;
        return s_hud;
    }

    SpatialIndex& WorldMapCache()
    {
        static SpatialIndex s_map;
        return s_map;
    }
}

#include "radarcache.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "itemdb.h"
#include "locpack.h"
#include "openedchests.h"
#include "text.h"

namespace ml::RadarCache
{
    namespace
    {
        bool IsAcquireSource(const std::string& src)
        {
            return src != "blacksmith" && src != "recover" &&
                   src != "Ferreiro" && src != "Recuperar";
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

        bool DefaultDeferred(uint32_t key)
        {
            return Checklist::IsDeferred(key);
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
               hideDeferred == q.hideDeferred &&
               layerMask == q.layerMask &&
               checklistVer == cVer &&
               openedChestsVer == oVer &&
               indexGen == idxGen;
    }

    bool IsExcludedFromMissingNearby(const Item& it)
    {
        if (it.HasTag("housing-only"))
            return true;
        if ((it.klass == "bag" || it.klass == "document") && it.HasTag("use-immediately"))
            return true;
        return false;
    }

    void SpatialIndex::RebuildFromCoords(const std::vector<Checklist::CoordEntry>& coords)
    {
        m_cells.clear();
        m_indexedNodes = 0;
        for (QuerySlot& slot : m_slots)
        {
            slot.key.valid = false;
            slot.nodes.clear();
            slot.lastUsed = 0;
        }

        for (const Checklist::CoordEntry& ce : coords)
        {
            if (!ce.key || !std::isfinite(ce.x) || !std::isfinite(ce.z)) continue;
            StaticNode sn{};
            sn.key = ce.key;
            sn.x = ce.x;
            sn.y = ce.y;
            sn.z = ce.z;
            sn.source = Checklist::CanonicalCoordSource(ce.source);
            sn.isAcquire = IsAcquireSource(sn.source);
            sn.isChest = (sn.source == "chest");
            sn.layer = ce.layer;
            sn.yTrusted = ce.yTrusted;
            sn.regionEn = ce.regionEn;

            const char* lang = Text::Language();
            const bool isPt = (lang && _strnicmp(lang, "pt", 2) == 0);
            const std::string locName = LocPack::CopyItemName(ce.key);
            if (const Item* it = ItemDb::Find(ce.key))
            {
                // Skip housing-only fixtures and instant-use permanent bag/document tokens
                // (e.g. FarmSlot_Expansion_2/3, Inventory_Expansion_*, instant documents)
                // which are not world collectibles or are consumed immediately on grant.
                if (IsExcludedFromMissingNearby(*it))
                    continue;
                sn.tier = std::clamp(it->tier, 0, 5);
                sn.category = static_cast<int>(Checklist::CategoryOf(*it));
                if (!locName.empty())
                {
                    sn.name = locName;
                }
                else if (isPt)
                {
                    const std::string& pt = Checklist::PtBrName(ce.key);
                    sn.name = !pt.empty() ? pt : it->name;
                }
                else
                {
                    sn.name = it->name;
                }
                if (!sn.isChest && (it->klass == "chest" || it->klass == "container" || it->klass == "storage"))
                    sn.isChest = true;
            }
            else
            {
                bool setName = false;
                if (!locName.empty())
                {
                    sn.name = locName;
                    setName = true;
                }
                else if (isPt)
                {
                    const std::string& pt = Checklist::PtBrName(ce.key);
                    if (!pt.empty()) { sn.name = pt; setName = true; }
                }
                if (!setName)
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
                                                             const OpenedChestFn& isOpenedFn,
                                                             const DeferredFn& isDeferredFn)
    {
        const int32_t cx = QuantizeCoord(q.px);
        const int32_t cz = QuantizeCoord(q.pz);
        ++m_queryTick;
        for (QuerySlot& slot : m_slots)
        {
            if (slot.key.Matches(q, cx, cz, checklistVer, openedChestsVer, m_indexGen))
            {
                slot.lastUsed = m_queryTick;
                m_lastCachedCellX = cx;
                m_lastCachedCellZ = cz;
                ++m_cacheHits;
                return slot.nodes;
            }
        }

        const OwnedFn& ownedCheck = isOwnedFn ? isOwnedFn : OwnedFn(DefaultOwned);
        const OpenedChestFn& openedCheck = isOpenedFn ? isOpenedFn : OpenedChestFn(DefaultOpened);
        const DeferredFn& deferredCheck = isDeferredFn ? isDeferredFn : DeferredFn(DefaultDeferred);

        size_t targetIdx = 0;
        for (size_t i = 0; i < kQuerySlots; ++i)
        {
            if (!m_slots[i].key.valid) { targetIdx = i; break; }
            if (m_slots[i].lastUsed < m_slots[targetIdx].lastUsed) targetIdx = i;
        }
        QuerySlot& target = m_slots[targetIdx];

        // Expand around the center of the current quantized cell by half-diagonal
        // of the cell so moving anywhere inside (cx, cz) never misses edge nodes.
        const float cellCenterX = (static_cast<float>(cx) + 0.5f) * kCellMeters;
        const float cellCenterZ = (static_cast<float>(cz) + 0.5f) * kCellMeters;
        const float queryRadius = std::max(0.0f, q.radius) + kCellMeters * 0.75f;
        const float queryR2 = queryRadius * queryRadius;
        const int32_t cellSpan = static_cast<int32_t>(std::ceil(queryRadius / kCellMeters));

        target.nodes.clear();
        for (int32_t ix = cx - cellSpan; ix <= cx + cellSpan; ++ix)
        {
            for (int32_t iz = cz - cellSpan; iz <= cz + cellSpan; ++iz)
            {
                const auto it = m_cells.find(CellKey(ix, iz));
                if (it == m_cells.end()) continue;
                for (const StaticNode& sn : it->second)
                {
                    if (q.acquireOnly && !sn.isAcquire) continue;
                    if (!MapOverlayUtil::MatchesLayerMask(sn.layer == Checklist::CoordLayer::Abyss, q.layerMask)) continue;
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
                    if (q.hideDeferred && deferredCheck(sn.key)) continue;
                    if (q.hideOpenedChests && sn.isChest && openedCheck(sn.x, sn.y, sn.z)) continue;

                    target.nodes.push_back(sn);
                }
            }
        }

        target.key.valid = true;
        target.key.cellX = cx;
        target.key.cellZ = cz;
        target.key.radius = q.radius;
        target.key.categoryMask = q.categoryMask;
        target.key.rarityMask = q.rarityMask;
        target.key.minTier = q.minTier;
        target.key.hideOwned = q.hideOwned;
        target.key.hideOpenedChests = q.hideOpenedChests;
        target.key.acquireOnly = q.acquireOnly;
        target.key.hideDeferred = q.hideDeferred;
        target.key.layerMask = q.layerMask;
        target.key.checklistVer = checklistVer;
        target.key.openedChestsVer = openedChestsVer;
        target.key.indexGen = m_indexGen;
        target.lastUsed = m_queryTick;
        m_lastCachedCellX = cx;
        m_lastCachedCellZ = cz;
        ++m_cellQueryRebuilds;
        return target.nodes;
    }

    bool SpatialIndex::FindNearestStatic(const StaticQuery& q,
                                         float maxRadius,
                                         uint64_t checklistVer,
                                         uint64_t openedChestsVer,
                                         StaticNode* outNode,
                                         float* outDist,
                                         const OwnedFn& isOwnedFn,
                                         const OpenedChestFn& isOpenedFn,
                                         const DeferredFn& isDeferredFn) const
    {
        (void)checklistVer;
        (void)openedChestsVer;
        if (m_cells.empty()) return false;

        const OwnedFn& ownedCheck = isOwnedFn ? isOwnedFn : OwnedFn(DefaultOwned);
        const OpenedChestFn& openedCheck = isOpenedFn ? isOpenedFn : OpenedChestFn(DefaultOpened);
        const DeferredFn& deferredCheck = isDeferredFn ? isDeferredFn : DeferredFn(DefaultDeferred);

        bool found = false;
        float bestD2 = (maxRadius > 0.0f) ? (maxRadius * maxRadius) : 1e24f;
        StaticNode bestNode{};

        for (const auto& kv : m_cells)
        {
            const int32_t cx = static_cast<int32_t>(kv.first >> 32);
            const int32_t cz = static_cast<int32_t>(static_cast<uint32_t>(kv.first));
            const float minX = static_cast<float>(cx) * kCellMeters;
            const float maxX = minX + kCellMeters;
            const float minZ = static_cast<float>(cz) * kCellMeters;
            const float maxZ = minZ + kCellMeters;
            const float cdx = (q.px < minX) ? (minX - q.px) : ((q.px > maxX) ? (q.px - maxX) : 0.0f);
            const float cdz = (q.pz < minZ) ? (minZ - q.pz) : ((q.pz > maxZ) ? (q.pz - maxZ) : 0.0f);
            if (cdx * cdx + cdz * cdz > bestD2) continue;

            for (const StaticNode& sn : kv.second)
            {
                if (q.acquireOnly && !sn.isAcquire) continue;
                if (!MapOverlayUtil::MatchesLayerMask(sn.layer == Checklist::CoordLayer::Abyss, q.layerMask)) continue;
                if (sn.category >= 0 && sn.category < static_cast<int>(ChecklistCat::Count))
                {
                    if ((q.categoryMask & (1u << sn.category)) == 0) continue;
                }
                const int clampedTier = std::clamp(sn.tier, 0, 5);
                if ((q.rarityMask & (1u << clampedTier)) == 0) continue;
                if (q.minTier > 0 && sn.tier < q.minTier) continue;

                const float dx = sn.x - q.px;
                const float dz = sn.z - q.pz;
                const float d2 = dx * dx + dz * dz;
                if (d2 >= bestD2) continue;

                if (q.hideOwned && ownedCheck(sn.key)) continue;
                if (q.hideDeferred && deferredCheck(sn.key)) continue;
                if (q.hideOpenedChests && sn.isChest && openedCheck(sn.x, sn.y, sn.z)) continue;

                found = true;
                bestD2 = d2;
                bestNode = sn;
            }
        }
        if (!found) return false;
        if (outNode) *outNode = std::move(bestNode);
        if (outDist) *outDist = std::sqrt(bestD2);
        return true;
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
                                             const GoalNeedFn& isGoalNeedFn,
                                             const DeferredFn& isDeferredFn)
    {
        outMarkers.clear();

        const OwnedFn& ownedCheck = isOwnedFn ? isOwnedFn : OwnedFn(DefaultOwned);
        const OpenedChestFn& openedCheck = isOpenedFn ? isOpenedFn : OpenedChestFn(DefaultOpened);
        const GoalNeedFn& goalCheck = isGoalNeedFn ? isGoalNeedFn : GoalNeedFn(DefaultGoalNeed);
        const DeferredFn& deferredCheck = isDeferredFn ? isDeferredFn : DeferredFn(DefaultDeferred);

        const float range = std::clamp(opt.hudRange, 15.0f, 300.0f);

        auto matchesFilters = [&](int category, int tier) -> bool {
            if (category >= 0 && category < static_cast<int>(ChecklistCat::Count))
            {
                if ((opt.mapItemCategoryMask & (1u << category)) == 0) return false;
            }
            const int clampedTier = std::clamp(tier, 0, 5);
            if ((opt.mapRarityMask & (1u << clampedTier)) == 0) return false;
            return true;
        };

        const uint8_t layerMask = MapOverlayUtil::ResolveLayerMask(opt.mapLayerFilter, hasPos, py);

        // 1) Static coordinates from quantized spatial cache (zero linear scan of itemcoords.tsv).
        if (hasPos && opt.radarShowStatic)
        {
            StaticQuery sq{};
            sq.px = px;
            sq.pz = pz;
            sq.radius = range;
            sq.categoryMask = opt.mapItemCategoryMask;
            sq.rarityMask = opt.mapRarityMask;
            sq.hideOwned = true;
            sq.hideOpenedChests = true;
            sq.acquireOnly = true;
            sq.hideDeferred = true;
            sq.layerMask = layerMask;

            const std::vector<StaticNode>& statics = QueryStatic(sq, checklistVer, openedChestsVer, ownedCheck, openedCheck, deferredCheck);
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
                m.layer = sn.layer;
                m.yTrusted = sn.yTrusted;
                CopyStr(m.name, sizeof m.name, sn.name.c_str());
                CopyStr(m.sourceTag, sizeof m.sourceTag, sn.source.c_str());
                CopyStr(m.regionEn, sizeof m.regionEn, sn.regionEn.c_str());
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
                if (ln.isCorpse && (!ln.lootable || ln.retired)) continue;
                if (ln.isChest && openedCheck(ln.x, ln.y, ln.z)) continue;
                const float dx = ln.x - px;
                const float dz = ln.z - pz;
                const float dist = std::hypot(dx, dz);
                if (dist > range) continue;
                const bool ownedItem = (ln.itemKey != 0 && ownedCheck(ln.itemKey));
                const bool deferredItem = (ln.itemKey != 0 && deferredCheck(ln.itemKey));
                if (deferredItem && !ln.lootable && !ln.isChest && !ln.isGoalNeed) continue;
                if (!ln.lootable && !ln.isChest && !ln.missing && !ln.isGoalNeed)
                {
                    if (ln.retired || ln.itemKey == 0 || ownedItem) continue;
                }
                if (ln.missing && deferredItem && !ln.lootable && !ln.isChest && !ln.isGoalNeed) continue;
                if (ln.itemKey && !ln.isGoalNeed && !ln.isChest && !ln.lootable && !matchesFilters(ln.category, ln.tier))
                    continue;

                if (RadarMarker* existing = findMatchingMarker(ln.itemKey, ln.x, ln.z, ln.isChest))
                {
                    existing->source = MarkerSource::LiveNearby;
                    existing->x = ln.x; existing->y = ln.y; existing->z = ln.z;
                    existing->dx = dx; existing->dz = dz; existing->dist = dist;
                    existing->isLootable = existing->isLootable || ln.lootable;
                    existing->isGoalNeed = existing->isGoalNeed || ln.isGoalNeed || goalCheck(ln.itemKey);
                    existing->isMissing = existing->isMissing || (ln.missing && !deferredItem);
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
                m.isMissing = ln.missing && !deferredItem;
                m.isGoalNeed = ln.isGoalNeed || goalCheck(ln.itemKey);
                m.isLootable = ln.lootable;
                m.layer = (ln.y >= MapOverlayUtil::kAbyssAltitudeThreshold)
                    ? Checklist::CoordLayer::Abyss : Checklist::CoordLayer::Pywel;
                m.yTrusted = true;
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
                if (!followed && pin.itemKey != 0 && deferredCheck(pin.itemKey)) continue;
                if (!followed && pin.kind == PinKind::Chest && openedCheck(pin.x, pin.y, pin.z)) continue;
                Checklist::ItemCoord pinCoord{};
                const bool hasPinCoord = (pin.itemKey != 0 && Checklist::CoordsOf(pin.itemKey, &pinCoord));
                const bool pinAbyss = MapOverlayUtil::IsPinInAbyss(hasPinCoord, pinCoord.IsAbyss(), pin.y);
                if (!followed && pin.kind != PinKind::Custom && !MapOverlayUtil::MatchesLayerMask(pinAbyss, layerMask))
                    continue;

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
                m.layer = pinAbyss ? Checklist::CoordLayer::Abyss : Checklist::CoordLayer::Pywel;
                m.yTrusted = true;
                CopyStr(m.name, sizeof m.name, pin.name);
                outMarkers.push_back(m);
            }
        }

        // 4) Active CraftingRouteTracker (Auto-GPS Phase 2A) target — always included for radar rim & compass.
        if (hasPos && routeTarget.active &&
            (routeTarget.isStation || !routeTarget.itemKey || !deferredCheck(routeTarget.itemKey)))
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
        s.cachedCellX = m_lastCachedCellX;
        s.cachedCellZ = m_lastCachedCellZ;
        return s;
    }

    SpatialIndex& SharedCache()
    {
        static SpatialIndex s_shared;
        return s_shared;
    }

    SpatialIndex& HudCache()
    {
        return SharedCache();
    }

    SpatialIndex& WorldMapCache()
    {
        return SharedCache();
    }
}

#include "core/craftroute.h"

#include <Windows.h>
#include <cmath>

#include "core/checklist.h"
#include "core/itemdb.h"
#include "core/locpack.h"
#include "core/log.h"
#include "core/mappins.h"
#include "core/text.h"
#include "loot/engine.h"
#include "loot/events.h"

namespace ml
{
namespace CraftRoute
{
    namespace
    {
        Status   g_st;
        uint64_t g_lastVersion = ~0ull;
        bool     g_dirty = true;
        long long g_baseline = 0;
        ULONGLONG g_lastFireMs = 0;
        uint32_t g_firedKey = 0;
        float    g_firedX = 0, g_firedZ = 0;
        bool     g_fired = false;
        constexpr ULONGLONG kMinRefireMs = 1500;

        // Primitives only: __try cannot live in a function with C++ objects needing unwinding.
        bool FirePinSeh(float x, float y, float z)
        {
            __try
            {
                return ml::events::SetWorldMapPin(x, y, z, 0);
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return false;
            }
        }

        std::string NameOf(uint32_t key)
        {
            std::string loc = LocPack::CopyItemName(key);
            if (!loc.empty()) return loc;
            const char* lang = Text::Language();
            if (lang && _strnicmp(lang, "pt", 2) == 0)
            {
                const std::string& pt = Checklist::PtBrName(key);
                if (!pt.empty()) return pt;
            }
            if (const Item* it = ItemDb::Find(key)) return it->name;
            return std::string();
        }

        bool Locate(uint32_t key, bool hasPos, float px, float pz, Target* out)
        {
            std::vector<Target> cands;
            // 1) live objects the scanner sees right now
            {
                static ml::loot::Nearby rows[ml::loot::kNearbyRows];
                const int n = ml::loot::CopyNearby(rows, ml::loot::kNearbyRows);
                for (int i = 0; i < n; ++i)
                    if (rows[i].itemKey == key) cands.push_back({ key, rows[i].x, rows[i].y, rows[i].z });
            }
            // 2) pins already placed for the item
            if (cands.empty())
                for (const MapPin& mp : MapPins::Snapshot())
                    if (mp.itemKey == key) cands.push_back({ key, mp.x, mp.y, mp.z });
            // 3) static database coordinate
            if (cands.empty())
            {
                Checklist::ItemCoord c;
                if (Checklist::CoordsOf(key, &c)) cands.push_back({ key, c.x, c.y, c.z });
            }
            const int i = PickNearest(cands, hasPos, px, pz);
            if (i < 0) return false;
            *out = cands[i];
            return true;
        }

        void PushGoalNeeds()
        {
            std::vector<Checklist::GoalNeedEntry> needs;
            for (const CraftGraph::RawNeed& r : g_st.raw)
            {
                Checklist::GoalNeedEntry e;
                e.key = r.key; e.tagSpec = r.tagSpec; e.need = static_cast<int>(r.need);
                needs.push_back(std::move(e));
            }
            Checklist::SetGoalNeeds(needs, Checklist::GoalNeedSource::CraftRoute);
        }

        void Fire(uint32_t key, float x, float y, float z, bool force)
        {
            const ULONGLONG now = GetTickCount64();
            const bool same = g_fired && g_firedKey == key && std::fabs(g_firedX - x) < 1.0f && std::fabs(g_firedZ - z) < 1.0f;
            if (same && !force) return;
            if (now - g_lastFireMs < kMinRefireMs && g_fired && !force) return;
            FirePinSeh(x, y, z);
            g_lastFireMs = now; g_fired = true; g_firedKey = key; g_firedX = x; g_firedZ = z;
        }

        void Recompute(bool hasPos, float px, float py, float pz)
        {
            (void)py;
            const CraftGraph::Result res = CraftGraph::BuildLive(g_st.productKey, g_st.quantity);
            g_st.raw = res.raw;
            g_st.totalMissing = res.totalMissing;
            g_st.hasTarget = false;
            g_st.noLocation = false;
            g_st.targetKey = 0;
            g_st.targetLabel.clear();

            if (Checklist::BagCount(g_st.productKey) >= g_baseline + g_st.quantity)
            {
                g_st.phase = Phase::Done;
                return;
            }
            PushGoalNeeds();

            if (res.Ready() || !res.hasRecipe)
            {
                g_st.phase = Phase::Crafting;
                for (const std::string& station : res.stations)
                {
                    Checklist::StationCoord sc;
                    if (Checklist::FindNearestBySource(station.c_str(), hasPos ? px : 0.0f, hasPos ? pz : 0.0f, &sc))
                    {
                        g_st.hasTarget = true; g_st.targetKey = sc.key;
                        g_st.targetLabel = station;
                        g_st.tx = sc.x; g_st.ty = sc.y; g_st.tz = sc.z;
                        break;
                    }
                }
                return;
            }

            g_st.phase = Phase::Collecting;
            std::vector<Target> cands;
            for (const CraftGraph::RawNeed& r : g_st.raw)
            {
                if (!r.key) continue; // generic category tags have no single place
                Target t;
                if (Locate(r.key, hasPos, px, pz, &t)) cands.push_back(t);
            }
            const int i = PickNearest(cands, hasPos, px, pz);
            if (i < 0) { g_st.noLocation = true; return; }
            g_st.hasTarget = true;
            g_st.targetKey = cands[i].key;
            g_st.targetLabel = NameOf(cands[i].key);
            g_st.tx = cands[i].x; g_st.ty = cands[i].y; g_st.tz = cands[i].z;
        }
    }

    bool Start(uint32_t productKey, int quantity)
    {
        if (!productKey) return false;
        const CraftGraph::Result probe = CraftGraph::BuildLive(productKey, 1);
        if (!probe.hasRecipe) return false;
        g_st = Status{};
        g_st.active = true;
        g_st.productKey = productKey;
        g_st.quantity = quantity < 1 ? 1 : quantity;
        g_st.phase = Phase::Collecting;
        g_baseline = Checklist::BagCount(productKey);
        g_lastVersion = ~0ull;
        g_dirty = true;
        g_fired = false;
        return true;
    }

    void Stop()
    {
        if (g_st.active) Checklist::SetGoalNeeds({}, Checklist::GoalNeedSource::CraftRoute);
        g_st = Status{};
        g_fired = false;
    }

    bool Active() { return g_st.active; }
    uint32_t ProductKey() { return g_st.active ? g_st.productKey : 0; }

    void NoteLoot(uint32_t itemKey, long long count)
    {
        if (!g_st.active || count <= 0) return;
        for (const CraftGraph::RawNeed& r : g_st.raw)
            if (r.key == itemKey) { g_dirty = true; return; }
        if (itemKey == g_st.productKey) g_dirty = true;
    }

    void Tick(bool hasPos, float px, float py, float pz)
    {
        if (!g_st.active) return;
        const uint64_t ver = Checklist::Version();
        const bool changed = g_dirty || ver != g_lastVersion;
        if (changed)
        {
            g_dirty = false;
            g_lastVersion = ver;
            Recompute(hasPos, px, py, pz);
            if (g_st.phase == Phase::Done)
            {
                Stop();
                g_st.phase = Phase::Done; // keep the "done" state visible to the UI for one read
                return;
            }
        }
        else if (g_st.hasTarget && g_st.phase == Phase::Collecting && hasPos)
        {
            // Re-pick the nearest source as the player moves (cheap: throttled).
            static ULONGLONG s_lastRepick = 0;
            const ULONGLONG now = GetTickCount64();
            if (now - s_lastRepick > 2500) { s_lastRepick = now; Recompute(hasPos, px, py, pz); }
        }
        if (g_st.hasTarget) Fire(g_st.targetKey, g_st.tx, g_st.ty, g_st.tz, changed && !g_fired);
    }

    Status GetStatus() { return g_st; }
}
}

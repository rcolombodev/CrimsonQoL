#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/craftgraph.h"

namespace ml
{
    // Phase 2A: Auto-GPS for a recursive craft. Collects the raw materials the
    // CraftGraph says are missing (nearest first), then sends the player to the
    // nearest crafting station. Advances by itself when loot arrives (the
    // hkItemLogPush ring, forwarded by the menu's ticker drain) or when
    // Checklist::Version() changes.
    //
    // UI-thread only (Start/Stop/NoteLoot/Tick/GetStatus). The map pin itself is
    // queued for the game thread by events::SetWorldMapPin.
    namespace CraftRoute
    {
        enum class Phase { Idle, Collecting, Crafting, Done };

        struct Target
        {
            uint32_t key = 0;
            float    x = 0, y = 0, z = 0;
        };

        // Pure: index of the target closest (XZ) to the player; ties go to the lowest key,
        // then the lowest index. -1 when empty. Without a known position the first wins.
        inline int PickNearest(const std::vector<Target>& t, bool hasPos, float px, float pz)
        {
            int best = -1;
            float bestD = 0.0f;
            for (int i = 0; i < static_cast<int>(t.size()); ++i)
            {
                const float dx = hasPos ? t[i].x - px : 0.0f, dz = hasPos ? t[i].z - pz : 0.0f;
                const float d = dx * dx + dz * dz;
                if (best < 0 || d < bestD || (d == bestD && t[i].key < t[best].key))
                {
                    best = i; bestD = d;
                }
            }
            return best;
        }

        struct Status
        {
            bool        active = false;
            Phase       phase = Phase::Idle;
            uint32_t    productKey = 0;
            int         quantity = 1;
            long long   totalMissing = 0;
            bool        hasTarget = false;
            uint32_t    targetKey = 0;
            std::string targetLabel; // raw material name or station
            float       tx = 0, ty = 0, tz = 0;
            bool        noLocation = false; // missing items exist but none has a known place
            std::vector<CraftGraph::RawNeed> raw;
        };

        bool   Start(uint32_t productKey, int quantity); // false when the item has no recipe
        void   Stop();
        bool   Active();
        uint32_t ProductKey();
        void   NoteLoot(uint32_t itemKey, long long count); // from the loot ring
        void   Tick(bool hasPos, float px, float py, float pz);
        Status GetStatus();
    }
}

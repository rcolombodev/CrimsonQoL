#pragma once
#include <Windows.h>
#include <cctype>
#include <cstdint>
#include <cstring>

// Pure, header-only guard helpers shared between the runtime loot engine and
// ml_tests so unit tests exercise the exact production predicates.
namespace ml::loot::guards
{
    inline constexpr DWORD kCorpseRetryCooldownMs = 2000;
    inline constexpr int   kCorpseMaxTries        = 3;
    inline constexpr float kCorpseCloserDeltaM    = 2.0f;

    inline bool ContainsCI(const char* hay, const char* needle)
    {
        if (!hay || !needle || !*needle) return false;
        const size_t nlen = std::strlen(needle);
        for (const char* p = hay; *p; ++p)
        {
            size_t i = 0;
            while (i < nlen && p[i] &&
                   std::tolower(static_cast<unsigned char>(p[i])) ==
                   std::tolower(static_cast<unsigned char>(needle[i])))
            {
                ++i;
            }
            if (i == nlen) return true;
        }
        return false;
    }

    // Whether a mod-initiated corpse search may run for `curDist` at `now`.
    // Confirmed searches (hand search Seen or confirmed server payout) always
    // stay blocked. Unconfirmed retries respect the cooldown and hard cap
    // (`kCorpseMaxTries`), and require either significantly closer approach
    // (`curDist + 2.0f < prevDist`) or a new explicit F11 burst press
    // (`curBurstId != 0 && curBurstId != prevBurstId`, at most once per burst).
    inline bool CanRetryCorpseSearch(bool confirmedSearched,
                                     bool hasAttempt,
                                     DWORD prevWhen,
                                     float prevDist,
                                     int tries,
                                     DWORD now,
                                     float curDist,
                                     bool burst,
                                     uint32_t prevBurstId = 0,
                                     uint32_t curBurstId = 0)
    {
        if (confirmedSearched) return false;
        if (!hasAttempt) return true;
        if (now - prevWhen < kCorpseRetryCooldownMs) return false;
        if (tries >= kCorpseMaxTries) return false;
        if (curDist + kCorpseCloserDeltaM < prevDist) return true;
        if (burst && curBurstId != 0 && curBurstId != prevBurstId) return true;
        return false;
    }

    // Prefabs that legitimately lack an itemKey under /00_common/item/ folder
    // rows: loose coin piles and gold bars.
    inline bool IsCoinOrGoldBarPickup(const char* prefab, const char* name)
    {
        return ContainsCI(prefab, "coin") || ContainsCI(prefab, "goldbar") ||
               ContainsCI(name, "gold bar");
    }

    // Runtime exclusion for developer/item spawner prefabs verified absent
    // from legitimate loot/gather rows in MasterLooter.nodes.tsv.
    inline bool IsExcludedSpawnerPrefab(const char* node)
    {
        if (!node || !node[0]) return false;
        if (ContainsCI(node, "poop_spawn")) return true;
        return ContainsCI(node, "/99_develop/") &&
               (ContainsCI(node, "_spawner") || ContainsCI(node, "spawner"));
    }

    // Runtime exclusion for temple/dungeon mechanism prefabs verified absent
    // from MasterLooter.nodes.tsv / items.tsv / creatures.tsv, plus specific
    // non-loot gimmick prefixes confirmed in live logs. Targeted tokens only
    // (never bare "temple", "dungeon", "pillar", "static", "echo", "hanglamp",
    // "warehouse", "storage", "_spawn_", "hanger", or "breakable_").
    inline bool IsExcludedMechanismPrefab(const char* node)
    {
        if (!node || !node[0]) return false;
        return ContainsCI(node, "fall_pillar") ||
               ContainsCI(node, "shadowtemplepipe") ||
               ContainsCI(node, "pointcontrol_") ||
               ContainsCI(node, "gimmick_dungeon_break_floor") ||
               ContainsCI(node, "gimmick_hanglamp_") ||
               ContainsCI(node, "gimmick_basecamp_warehouse_box") ||
               ContainsCI(node, "gimmick_jail_metal_spawn_") ||
               ContainsCI(node, "gimmick_breakable_in_dpf_hanger_");
    }

    // Hand-only quest-lock prefabs that must never be auto-looted or picked up
    // by a pet (taking them as loose loot skips their quest interaction state).
    inline bool IsHandOnlyQuestLockPrefab(const char* node)
    {
        if (!node || !node[0]) return false;
        return ContainsCI(node, "equip_openclose") ||
               ContainsCI(node, "reeddevil");
    }

    // Scenery/action-point/housing fixtures that never fill when armed or
    // gathered, gated strictly on untagged + unidentified objects.
    inline bool IsUntypedSceneryFixture(const char* node, bool hasTaggedType, bool identified)
    {
        if (!node || !node[0] || hasTaggedType || identified) return false;
        return ContainsCI(node, "levelactionpoint") ||
               ContainsCI(node, "cd_basecamp_desk_") ||
               ContainsCI(node, "_house_module_") ||
               ContainsCI(node, "gimmick_cdfx_housing_");
    }

    // Whether a folder-sourced pickup row with empty itemKey should be blocked
    // when TakeUnknownItems is off.
    inline bool ShouldBlockFolderEmptyKeyPickup(bool fromFolder,
                                                bool itemKeyEmpty,
                                                bool takeUnknownItems,
                                                const char* prefab,
                                                const char* name)
    {
        if (!fromFolder || !itemKeyEmpty || takeUnknownItems) return false;
        return !IsCoinOrGoldBarPickup(prefab, name);
    }

    // Only real container/chest nodes may enter g_knownChests. A loose pickup
    // item whose DB class happens to be "container" (e.g. decorative bottle)
    // must never be recorded as a chest.
    inline bool ShouldRecordKnownChest(bool isNodeChest, bool isNodePickup)
    {
        return isNodeChest && !isNodePickup;
    }

    // Auto-marking a known chest as opened requires the pick-up parser path
    // (`chest == true`), a player/mod sender, and either a recent mod open
    // mark or gather/open mode (0x05) — never loose pickup mode (0x00).
    inline bool ShouldAutoMarkOpenedChest(bool isChestCall,
                                          bool isPlayerOrMod,
                                          bool openedRecentlyByMod,
                                          uint8_t pickupMode)
    {
        return isChestCall && isPlayerOrMod && (openedRecentlyByMod || pickupMode == 0x05);
    }

    // Unidentified cat2 == 0x05 catch guard (cat2 == 0x09 is left unchanged).
    inline bool IsCatchAllowedForCat2(uint8_t cat2, bool hasSpecies)
    {
        if (cat2 == 0x05) return hasSpecies;
        return true;
    }

    // Validates a ClientGimmickActorComponent pointer on both unstripped builds
    // (via RTTI name substring) and RTTI-stripped builds such as v2.07.03 (via
    // the cached ClientGimmickActorComponent vtable from game::CompByClass).
    // Fails closed if comp is null or if RTTI is absent and no vtable is cached.
    inline bool IsValidGimmickComponent(uintptr_t comp,
                                        uintptr_t cachedVtable,
                                        uintptr_t observedVtable,
                                        const char* rttiShort)
    {
        if (!comp) return false;
        if (rttiShort != nullptr)
            return std::strstr(rttiShort, "GimmickActorComponent") != nullptr;
        return cachedVtable != 0 && observedVtable != 0 && observedVtable == cachedVtable;
    }

    // Breakable burlap sacks (herb, potato, sweet potato, cereal, plain sacks).
    // Excludes explosive gunpowder sacks and carryable job baggage (gimmick_sack_02).
    inline bool IsBreakableSackPrefab(const char* node)
    {
        if (!node || !node[0]) return false;
        static constexpr const char* kWords[] = {
            "gimmick_breakable_sack_", "gimmick_breakable_ex_dpf_sack_",
            "gimmick_breakable_ex_dpf_herbsack_", "gimmick_breakable_ex_dpf_potatosack_",
            "gimmick_breakable_ex_dpf_sweetpotatosack_", "gimmick_breakable_shops_cerealsack_"
        };
        for (const char* w : kWords)
            if (ContainsCI(node, w)) return true;
        return false;
    }

    // Strict allow-list for genuine unopened treasure/reward chests.
    // Replaces the broad kind=="container" check (575 rows in MasterLooter.nodes.tsv)
    // so ambient/breakable/interior/food/housing props (e.g. gimmick_breakable_baggage_*,
    // gimmick_ex_dpf_straw_*, gimmick_tableset_food_*, gimmick_collection_prop_*,
    // gimmick_in_dff_chest_*, barrels/crates/sacks/pots) never auto-pin as Chest / Container,
    // while preserving genuine treasure boxes (including gimmick_item_dropset_treasurebox_01
    // despite pickup=1), donation reward weapon boxes, and uncatalogued world chest prefabs.
    inline bool IsRealTreasureChestPrefab(const char* prefab, bool isBreakable)
    {
        if (!prefab || !prefab[0] || isBreakable) return false;
        const char* slash = std::strrchr(prefab, '/');
        const char* bslash = std::strrchr(prefab, '\\');
        const char* baseStart = prefab;
        if (slash && slash + 1 > baseStart) baseStart = slash + 1;
        if (bslash && bslash + 1 > baseStart) baseStart = bslash + 1;

        char base[192] = {};
        size_t len = 0;
        for (const char* p = baseStart; *p && len + 1 < sizeof base; ++p)
        {
            const unsigned char ch = static_cast<unsigned char>(*p);
            base[len++] = (ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch - 'A' + 'a') : static_cast<char>(ch);
        }
        base[len] = 0;
        if (len > 7 && std::strcmp(base + len - 7, ".prefab") == 0)
        {
            len -= 7;
            base[len] = 0;
        }
        if (len == 0) return false;

        // Hard exclusions: chest lids, breakables, housing collectibles (pinned as Missing items
        // when unowned instead of generic Chest dots), interior/ambient props, and treasure maps.
        static constexpr const char* kDeny[] = {
            "_cover", "breakable_", "collection_prop_", "in_dff_", "in_dpw_",
            "in_dpfo_", "ex_dpf_", "tableset_", "treasuremap", "treasure_map", "treasureburied"
        };
        for (const char* d : kDeny)
            if (std::strstr(base, d) != nullptr) return false;

        // Strict positive allow-list for true treasure/reward chests.
        static constexpr const char* kAllowSubstr[] = {
            "treasurebox", "treasure_box", "treasurechest", "treasure_chest",
            "strongbox", "coffer", "lockbox", "box_donation_reward"
        };
        for (const char* a : kAllowSubstr)
            if (std::strstr(base, a) != nullptr) return true;

        if (len >= 6 && std::strncmp(base, "chest_", 6) == 0)
            return true;

        // Match "_chest" only at a token boundary (end, '_', or digit) so words like "chestnut" never match.
        const char* search = base;
        while (const char* hit = std::strstr(search, "_chest"))
        {
            const char nxt = hit[6];
            if (nxt == '\0' || nxt == '_' || (nxt >= '0' && nxt <= '9'))
                return true;
            search = hit + 1;
        }
        return false;
    }

    struct AutoPinInput
    {
        bool        isRealChest      = false; // strict treasure-chest allow-list result
        bool        isBreakable      = false; // nodeType && nodeType->breaks
        bool        isMissingItem    = false; // itemKey != 0 && Checklist::IsMissing(itemKey)
        bool        worldDropOrChest = false; // !isWorn && !isLiving && !isCorpse && (isChest || item || (!gather && loot))
        bool        isWorn           = false;
        bool        isLiving         = false;
        bool        isCorpse         = false;
        bool        parentIsLiving   = false;
        bool        hasParent        = false; // parent != 0
        bool        wasOnMe          = false;
        bool        isOpened         = false; // isContainer && OpenedChests::IsOpened(...)
        bool        banned           = false;
        float       distance         = 0.0f;
        float       minRange         = 0.35f;
        const char* prefab           = nullptr; // optional prefab path/name; when set, enforces strict chest allow-list
    };

    // Pure eligibility predicate for automatic world-map pinning during loot scans.
    // Prevents road trails from moving NPCs/wagons/cargo, worn gear, corpses, and
    // ambient/breakable clutter while still pinning genuine unopened chests and loose ground drops.
    inline bool ShouldAutoPinWorldEntity(const AutoPinInput& in)
    {
        if (in.banned || in.isWorn || in.isLiving || in.isCorpse || in.parentIsLiving || in.wasOnMe)
            return false;
        if (in.distance < in.minRange)
            return false;
        const bool isBreakable = in.isBreakable || (in.prefab && ContainsCI(in.prefab, "breakable_"));
        const bool realChest = in.prefab ? IsRealTreasureChestPrefab(in.prefab, isBreakable) : in.isRealChest;
        const bool eligibleChest = realChest && !isBreakable && !in.isOpened;
        const bool eligibleMissing = in.isMissingItem && in.worldDropOrChest && !in.hasParent && !isBreakable;
        return eligibleChest || eligibleMissing;
    }
}

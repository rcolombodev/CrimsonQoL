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
}

#pragma once
#include <Windows.h>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <unordered_map>

// Pure, header-only guard helpers shared between the runtime loot engine and
// ml_tests so unit tests exercise the exact production predicates.
namespace ml::loot::guards
{
    inline constexpr DWORD kCorpseRetryCooldownMs  = 2000;
    inline constexpr DWORD kCorpseDeathSettleMs    = 1000;
    inline constexpr int   kCorpseMaxTries         = 3;
    inline constexpr float kCorpseCloserDeltaM     = 2.0f;
    inline constexpr float kCorpseSameSpotSlackM   = 0.5f;
    inline constexpr float kCorpseServerMaxRangeM  = 10.0f;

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

    inline bool StartsWithCI(const char* hay, const char* prefix)
    {
        if (!hay || !prefix || !*prefix) return false;
        while (*prefix)
        {
            if (!*hay) return false;
            if (std::tolower(static_cast<unsigned char>(*hay)) !=
                std::tolower(static_cast<unsigned char>(*prefix)))
                return false;
            ++hay;
            ++prefix;
        }
        return true;
    }

    inline bool EndsWithCI(const char* hay, const char* suffix)
    {
        if (!hay || !suffix || !*suffix) return false;
        const size_t hlen = std::strlen(hay);
        const size_t slen = std::strlen(suffix);
        if (slen > hlen) return false;
        return StartsWithCI(hay + (hlen - slen), suffix);
    }

    inline bool EqualsCI(const char* a, const char* b)
    {
        if (!a || !b) return false;
        while (*a && *b)
        {
            if (std::tolower(static_cast<unsigned char>(*a)) !=
                std::tolower(static_cast<unsigned char>(*b)))
                return false;
            ++a;
            ++b;
        }
        return *a == '\0' && *b == '\0';
    }

    // Hold the first non-burst corpse search briefly after dead==1 is first
    // observed so the death animation finishes and Dead_Loot arms on the server.
    // Explicit F11 burst presses bypass the settle window.
    inline bool IsCorpseDeathSettled(DWORD now,
                                     DWORD deadSinceMs,
                                     bool burst,
                                     DWORD settleMs = kCorpseDeathSettleMs)
    {
        if (burst || settleMs == 0) return true;
        if (deadSinceMs == 0) return false;
        return (now - deadSinceMs) >= settleMs;
    }

    // Whether a mod-initiated corpse search may run for `curDist` at `now`.
    // Confirmed searches (hand search Seen or confirmed server payout) always
    // stay blocked. Unconfirmed retries respect the cooldown and hard cap
    // (`kCorpseMaxTries`), and allow retrying when the player moved closer,
    // stayed in/near melee kill range (`curDist <= prevDist + 0.5f`), or
    // pressed a new explicit F11 burst (`curBurstId != 0 && curBurstId != prevBurstId`).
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
        // Never spend a corpse search attempt when clearly outside the server's
        // interaction range, or high CorpseRange presets burn all 3 attempts
        // while approaching from 15..75 m before the player can actually loot it.
        if (curDist > kCorpseServerMaxRangeM) return false;
        if (!hasAttempt) return true;
        if (now - prevWhen < kCorpseRetryCooldownMs) return false;
        if (tries >= kCorpseMaxTries) return false;
        if (curDist + kCorpseCloserDeltaM < prevDist) return true;
        if (curDist <= prevDist + kCorpseSameSpotSlackM) return true;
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
        if (ContainsCI(node, "poop_spawn") ||
            ContainsCI(node, "domestic_insect_mercenary_spawner_01") ||
            ContainsCI(node, "gimmick_ship_crew_mercenary_spawner_01"))
            return true;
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
               ContainsCI(node, "gimmick_insectstorage_0001_cover") ||
               ContainsCI(node, "gimmick_jail_metal_spawn_") ||
               ContainsCI(node, "gimmick_breakable_in_dpf_hanger_") ||
               ContainsCI(node, "gimmick_bigship_storage_door_0001") ||
               ContainsCI(node, "gimmick_bigship_storage_door_set_0001") ||
               ContainsCI(node, "gimmick_slidingame_door_01_cover_l") ||
               ContainsCI(node, "gimmick_slidingame_door_01_cover_r") ||
               ContainsCI(node, "cd_decals_umbra_") ||
               ContainsCI(node, "gimmick_hexe_potspider_") ||
               ContainsCI(node, "gimmick_hexe_soldier_") ||
               ContainsCI(node, "gimmick_temple_enforce_laser_");
    }

    // Hand-only quest-lock prefabs that must never be auto-looted or picked up
    // by a pet (taking them as loose loot skips their quest interaction state).
    inline bool IsHandOnlyQuestLockPrefab(const char* node)
    {
        if (!node || !node[0]) return false;
        return ContainsCI(node, "equip_openclose") ||
               ContainsCI(node, "reeddevil");
    }

    // Whether a /00_common/equip/ (gimmick_equip_*) entity may bypass OffLimits
    // as a loose ground pickup. Protects stationary/interactive quest racks,
    // equipment stands, parented props, gather fixtures, and named/quest/special
    // pieces at any cat2, while allowing ordinary unparented ground drops.
    inline bool IsSafeUnwornEquipPickup(const char* node,
                                        bool equipStrict,
                                        bool hasItem,
                                        bool isGather,
                                        uint32_t parentEid,
                                        uint8_t cat2,
                                        bool hasDb,
                                        bool isNamedOrQuest)
    {
        if (equipStrict) return false;
        if (!hasItem || isGather) return false;
        if (parentEid != 0) return false;
        if (cat2 == 0x11) return false;
        if (!hasDb || isNamedOrQuest) return false;
        if (IsHandOnlyQuestLockPrefab(node)) return false;
        if (node && node[0])
        {
            static constexpr const char* kUnsafeTokens[] = {
                "_stand", "_rack", "displaystand", "weaponstand",
                "armorstand", "armourstand", "pedestal",
                "gimmick_equip_gimmick_", "gimmick_equip_rocket_",
            };
            for (const char* tok : kUnsafeTokens)
                if (ContainsCI(node, tok)) return false;
        }
        return true;
    }

    // Explicit non-lootable / explosive / empty-yield props verified in
    // MasterLooter.nodes.tsv that must never be armed, broken, or auto-picked.
    inline bool IsExcludedNonLootPropPrefab(const char* node)
    {
        if (!node || !node[0]) return false;
        if (ContainsCI(node, "gimmick_sack_02") ||
            ContainsCI(node, "gimmick_enhanced_gunpowdersack_") ||
            ContainsCI(node, "gimmick_breakable_baggage_") ||
            ContainsCI(node, "gimmick_breakable_trollbag_") ||
            ContainsCI(node, "gimmick_in_dpfo_bag_") ||
            ContainsCI(node, "gimmick_item_collectbundle_") ||
            ContainsCI(node, "gimmick_ocean_chest_0001") ||
            ContainsCI(node, "gimmick_in_dff_chest_06_index0002") ||
            ContainsCI(node, "gimmick_in_dff_chest_06_index0003"))
            return true;
        // gimmick_item_trade_flour_01 has empty yield (tag-sourced pickup=1),
        // while _02 and _03 yield Trade_Flour_01 and remain lootable.
        if (ContainsCI(node, "gimmick_item_trade_flour_01"))
            return true;
        // Empty-yield prop nodes verified in CrimsonQoL.nodes.tsv (yield column empty);
        // preserves gimmick_item_tool_helm_0001 and gimmick_item_tool_shield_0001 (real yields).
        if (ContainsCI(node, "gimmick_item_tool_book_0001") ||
            ContainsCI(node, "gimmick_item_tool_bookstand_0001") ||
            ContainsCI(node, "gimmick_item_paper_empty"))
            return true;
        return false;
    }

    // Protects outdoor/world/town/roadside decorative stone & metal braziers
    // (12 light/furniture items lacking housing-only/gimmick tags, plus 2 big
    // wooden braziers for defense-in-depth) from auto-loot even when Furniture,
    // Collector Mode, or "Loot only missing collection items" is enabled.
    // Preserves blueprints/recipes (class recipe-furniture / tag recipe),
    // candles, lanterns, torches, keepsakes, and manual player interaction.
    inline bool IsProtectedOutdoorBrazierItem(const char* stringKey, const char* klass, bool isRecipe)
    {
        if (!stringKey || !stringKey[0] || isRecipe) return false;
        if (!EqualsCI(klass, "light")) return false;
        return StartsWithCI(stringKey, "Item_lamp_brazier_") ||
               StartsWithCI(stringKey, "Item_lamp_firepot_") ||
               StartsWithCI(stringKey, "Item_lamp_dungeon_firepot_") ||
               StartsWithCI(stringKey, "Item_cd_in_dpf_bigbazier_");
    }

    // Protects untagged placed interior housing furniture & cabin decorations
    // (e.g. Captain's Bed of Dignity, Shoreline Memories Table, Rowboat Bookshelf,
    // and Seahorse/Ship interior ornaments lacking housing-only/gimmick tags)
    // from auto-loot even when Furniture is enabled. Strictly preserves blueprints/recipes.
    inline bool IsProtectedPlacedHousingItem(const char* stringKey, const char* klass, bool isRecipe)
    {
        if (!stringKey || !stringKey[0] || isRecipe) return false;
        if (StartsWithCI(stringKey, "Recipe_")) return false;
        if (klass && ContainsCI(klass, "recipe")) return false;
        const bool housingClass =
            EqualsCI(klass, "furniture") ||
            EqualsCI(klass, "ornament") ||
            EqualsCI(klass, "storage") ||
            EqualsCI(klass, "flower-pot") ||
            EqualsCI(klass, "cooking-facility") ||
            EqualsCI(klass, "light");
        if (!housingClass) return false;
        return StartsWithCI(stringKey, "Item_in_dff_") ||
               StartsWithCI(stringKey, "Item_in_dpf_") ||
               StartsWithCI(stringKey, "Item_in_dpw_") ||
               StartsWithCI(stringKey, "Item_in_dpfo_") ||
               StartsWithCI(stringKey, "Item_gimmick_in_dff_") ||
               StartsWithCI(stringKey, "Item_gimmick_in_dpf_") ||
               StartsWithCI(stringKey, "Item_gimmick_in_dpw_") ||
               StartsWithCI(stringKey, "Item_gimmick_in_dpfo_") ||
               EndsWithCI(stringKey, "_housing") ||
               ContainsCI(stringKey, "_housing_index");
    }

    // Prefab-level exclusion for outdoor decorative stone & metal braziers so
    // they are never armed or auto-looted even when identified. Verified 0
    // false positives across MasterLooter.nodes.tsv; excludes recipe prefabs.
    inline bool IsExcludedOutdoorBrazierPrefab(const char* node)
    {
        if (!node || !node[0]) return false;
        if (ContainsCI(node, "recipe")) return false;
        return ContainsCI(node, "lamp_brazier_") ||
               ContainsCI(node, "lamp_firepot_") ||
               ContainsCI(node, "lamp_dungeon_firepot_") ||
               ContainsCI(node, "dpf_bigbazier_") ||
               ContainsCI(node, "bigbrazier") ||
               ContainsCI(node, "firebowl") ||
               ContainsCI(node, "fire_bowl") ||
               ContainsCI(node, "gimmick_brazier") ||
               ContainsCI(node, "_brazier_");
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

    // Unconditional exclusion for placed camp structures and interactive world
    // fixtures (tents, camp flags, campfires, cooking pots/chains, wells, beds,
    // and interior side tables including the game's `sidettable` typo). Sending
    // synthetic arm/gather events to these structures can crash the game (e.g.
    // gimmick_tent_graymane_05_lv5 -> 0xC0000005 at CrimsonDesert.exe+0x9552C6D).
    // Preserves recipe/blueprint prefabs.
    inline bool IsExcludedCampOrSceneryPrefab(const char* node)
    {
        if (!node || !node[0]) return false;
        if (ContainsCI(node, "recipe")) return false;
        static constexpr const char* kTokens[] = {
            "gimmick_tent_", "tent_graymane_", "/tent/",
            "gimmick_cd_flag_", "cd_flag_", "gimmick_flag_",
            "gimmick_campfire", "gimmick_craft_cook_campfire_", "campfire_pot",
            "cookingpot", "cookingchain", "cook_chain",
            "gimmick_well_", "/well/",
            "gimmick_in_dff_bed_", "gimmick_bed_", "in_dff_ocean_bed_", "in_dff_bed_",
            "gimmick_breakable_in_dff_chair_", "gimmick_breakable_in_dff_table_",
            "gimmick_breakable_in_dff_sidettable_", "gimmick_breakable_in_dff_sidetable_",
            "gimmick_in_dff_sidettable_", "gimmick_in_dff_sidetable_",
            "chimney_fireplace", "gimmick_seotda_", "gimmick_minigame_",
            "gimmick_beastjail_", "gimmick_pot_cookpot_", "gimmick_pivotactor",
            "npctable", "gimmick_window_open_", "gimmick_chain_",
        };
        for (const char* tok : kTokens)
            if (ContainsCI(node, tok)) return true;
        return false;
    }

    // Tightens blind auto-arming on untyped (`!hasNodeType`) interior/camp
    // furniture & scenery fixtures that only waste arm calls or risk triggering
    // unsafe synthetic gathers. Never blocks catalogued nodes (`hasNodeType`),
    // identified items, recipes, or normal breakable containers/gathering nodes.
    inline bool IsUntypedNonArmableFixture(const char* node, bool hasNodeType)
    {
        if (!node || !node[0] || hasNodeType) return false;
        if (IsExcludedCampOrSceneryPrefab(node)) return true;
        if (ContainsCI(node, "recipe") || ContainsCI(node, "treasure") ||
            ContainsCI(node, "dropset") || ContainsCI(node, "collect_"))
            return false;
        static constexpr const char* kTokens[] = {
            "chair", "sidetable", "sidettable", "_table_", "_table.",
            "bench_", "stool_", "campfire", "cooking", "_flag_", "banner_",
            "_tent_", "_bed_", "cabinet", "wardrobe", "bookshelf", "shelf_",
            "_desk_", "counter_",
        };
        for (const char* tok : kTokens)
            if (ContainsCI(node, tok)) return true;
        return false;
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

    // Breakable burlap sacks & confirmed yielding breakable cereal containers.
    // Excludes explosive gunpowder sacks, carryable job baggage (gimmick_sack_02),
    // and empty-yield baggage/trollbag/dpfo_bag props. Never blindly matches
    // broad *_bag_* or *_pouch_* tokens.
    inline bool IsBreakableSackPrefab(const char* node)
    {
        if (!node || !node[0]) return false;
        if (IsExcludedNonLootPropPrefab(node)) return false;
        if (ContainsCI(node, "gunpowder") || ContainsCI(node, "explos") || ContainsCI(node, "bomb"))
            return false;

        static constexpr const char* kWords[] = {
            "gimmick_breakable_sack_", "gimmick_breakable_ex_dpf_sack_",
            "gimmick_breakable_ex_dpf_herbsack_", "gimmick_breakable_ex_dpf_potatosack_",
            "gimmick_breakable_ex_dpf_sweetpotatosack_", "gimmick_breakable_shops_cerealsack_",
            "gimmick_shops_cerealbasket_", "gimmick_shops_cerealbox_",
            "gimmick_item_common_cerealstall_"
        };
        for (const char* w : kWords)
            if (ContainsCI(node, w)) return true;

        // Regional breakable sack/cereal variants (e.g. Chapter 9 prefabs absent
        // from MasterLooter.nodes.tsv) under gimmick_breakable_*.
        if (ContainsCI(node, "gimmick_breakable_"))
        {
            static constexpr const char* kRegionalTokens[] = {
                "_sack_", "_sack.", "_herbsack", "_potatosack", "_sweetpotatosack",
                "_cerealsack", "_floursack", "_grainsack", "_feedsack",
                "_cerealbasket", "_cerealbox"
            };
            for (const char* tok : kRegionalTokens)
                if (ContainsCI(node, tok)) return true;
            const size_t nlen = std::strlen(node);
            if (nlen >= 5 && ContainsCI(node + nlen - 5, "_sack"))
                return true;
        }
        return false;
    }

    // Breakable wickerbasket containers that carry explicit table yields
    // (e.g. gimmick_in_dpfo_wickerbasket_07_mushroom_01 -> Pyogo/Songyi Mushroom).
    // Requires `breaks == true` and `hasYields == true` so empty or non-breaking
    // decorative baskets are never touched.
    inline bool IsBreakableYieldingWickerBasketPrefab(const char* node, bool breaks, bool hasYields)
    {
        if (!node || !node[0] || !breaks || !hasYields) return false;
        if (IsExcludedNonLootPropPrefab(node)) return false;
        return ContainsCI(node, "wickerbasket");
    }

    // Catalogued breakable containers with empty yields (e.g.
    // gimmick_in_dpfo_clothesbasket_01/02, gimmick_in_dpfo_wickerbasket_01)
    // never fill when armed. Preserves yielding breakable wickerbaskets and
    // non-breakable containers.
    inline bool IsEmptyYieldBreakableContainer(bool hasNodeType, bool breaks, bool hasYields)
    {
        return hasNodeType && breaks && !hasYields;
    }

    // Donation reward coin boxes (gimmick_box_donation_reward_coin_01..03) are
    // catalogued as breaks=1 with empty yields, yet arming them fills and lets
    // the player/mod take the reward coin. Keep them eligible in [arm].
    inline bool IsDonationRewardCoinBox(const char* prefab)
    {
        return ContainsCI(prefab, "gimmick_box_donation_reward_coin_");
    }

    // Per-entity cooldown for consecutive uncounted Action::Take misses.
    // Bounded at kEidRefusalMaxEntries; never cools down by itemRow and never
    // triggers a global bag-full state.
    inline constexpr int    kEidRefusalMaxMisses  = 2;
    inline constexpr DWORD  kEidRefusalCooldownMs = 120000;
    inline constexpr size_t kEidRefusalMaxEntries = 512;

    struct EidRefusalCooldown
    {
        struct Entry
        {
            int   misses  = 0;
            DWORD coolAt  = 0;
            bool  cooling = false;
        };

        std::unordered_map<uint32_t, Entry> entries;

        void Clear() { entries.clear(); }

        void Prune(DWORD now)
        {
            for (auto it = entries.begin(); it != entries.end();)
            {
                if (it->second.cooling && (now - it->second.coolAt) >= kEidRefusalCooldownMs)
                    it = entries.erase(it);
                else
                    ++it;
            }
        }

        // Returns true ONLY on the transition into cooldown (so callers log once).
        bool RecordMiss(uint32_t eid, DWORD now, int maxMisses = kEidRefusalMaxMisses)
        {
            if (eid == 0) return false;
            Prune(now);
            const int threshold = maxMisses < 1 ? 1 : maxMisses;
            auto it = entries.find(eid);
            if (it == entries.end())
            {
                if (entries.size() >= kEidRefusalMaxEntries)
                {
                    auto victim = entries.end();
                    for (auto e = entries.begin(); e != entries.end(); ++e)
                    {
                        if (!e->second.cooling) { victim = e; break; }
                    }
                    if (victim == entries.end()) victim = entries.begin();
                    entries.erase(victim);
                }
                const bool enter = threshold <= 1;
                entries[eid] = { 1, enter ? now : 0, enter };
                return enter;
            }
            if (it->second.cooling) return false;
            if (++it->second.misses >= threshold)
            {
                it->second.cooling = true;
                it->second.coolAt = now;
                return true;
            }
            return false;
        }

        bool IsCoolingDown(uint32_t eid, DWORD now) const
        {
            if (eid == 0) return false;
            auto it = entries.find(eid);
            if (it == entries.end() || !it->second.cooling) return false;
            return (now - it->second.coolAt) < kEidRefusalCooldownMs;
        }
    };

    inline constexpr uint32_t kSellErrStoreClosed     = 0xB917AEF6u;
    inline constexpr uint32_t kSellErrMerchantRefused = 0xC6D6D00Au;
    inline constexpr DWORD    kAutoSellSettleMs       = 400;
    inline constexpr DWORD    kAutoSellExpireMs       = 25000;

    inline const char* SellErrorName(uint32_t err)
    {
        if (err == kSellErrStoreClosed)     return "store-closed";
        if (err == kSellErrMerchantRefused) return "merchant-refused-item (e.g. trade-good on regular NPC)";
        if (err == 0x73353994u)             return "eErrNoInvalidInventory";
        return nullptr;
    }

    // Validate variable-length SellItemReq packet header.
    // Layout (verified against CallSell & MatchesSellParser div-by-14):
    //   +0 u16 id, +2 u8 0, +3 u16 bodyLen, +5 u8 4, +6 u32 playerEid,
    //   +10 u32 npcEid, +14 u16 arg3, +16 entries[N] (14 bytes each: u32 key, u16 slot, u64 qty).
    inline bool ValidateSellReqLayout(uint16_t total, uint16_t bodyLen, uint32_t& outEntryCount)
    {
        outEntryCount = 0;
        if (total < 16 || bodyLen + 5 != total || bodyLen < 11) return false;
        const uint32_t entryBytes = static_cast<uint32_t>(bodyLen - 11);
        if (entryBytes < 14 || (entryBytes % 14) != 0) return false;
        outEntryCount = entryBytes / 14;
        return true;
    }

    inline int64_t ComputeEffectiveMaxStack(int itemMaxStack, int64_t observedInBag)
    {
        const int64_t dbCap = itemMaxStack > 0 ? static_cast<int64_t>(itemMaxStack) : 0;
        return dbCap > observedInBag ? dbCap : observedInBag;
    }

    inline int64_t ComputeEffectiveKeepCount(int keepCountCfg, bool keepOneStack, int64_t effectiveMaxStack)
    {
        int64_t target = keepCountCfg > 0 ? static_cast<int64_t>(keepCountCfg) : 0;
        if (keepOneStack && effectiveMaxStack > target) target = effectiveMaxStack;
        return target;
    }

    struct AutoSellTriggerState
    {
        unsigned long lastTrigger = 0;
        uint32_t      soldNpc     = 0;
    };

    enum class AutoSellTriggerAction : uint8_t
    {
        Ignore = 0,
        WaitSettle = 1,
        Expired = 2,
        ResetAndReady = 3,
        Ready = 4
    };

    inline AutoSellTriggerAction EvaluateAutoSellTrigger(
        AutoSellTriggerState& st, unsigned long triggerAt, uint32_t npcEid, DWORD now)
    {
        if (!triggerAt || !npcEid) return AutoSellTriggerAction::Ignore;
        if (triggerAt != st.lastTrigger || npcEid != st.soldNpc)
        {
            const int32_t signedAge = static_cast<int32_t>(now - static_cast<DWORD>(triggerAt));
            if (signedAge < 0) return AutoSellTriggerAction::WaitSettle;
            const DWORD age = static_cast<DWORD>(signedAge);
            if (age < kAutoSellSettleMs) return AutoSellTriggerAction::WaitSettle;
            st.lastTrigger = triggerAt;
            st.soldNpc = npcEid;
            if (age > kAutoSellExpireMs) return AutoSellTriggerAction::Expired;
            return AutoSellTriggerAction::ResetAndReady;
        }
        return AutoSellTriggerAction::Ready;
    }

    inline constexpr uint32_t kProtectedItemKeyGoldBar        = 53u;
    inline constexpr uint32_t kProtectedItemKeyMysteriousGift = 1002155u;

    // Explicit protection for high-value / special item IDs (#53 Gold Bar,
    // #1002155 Mysterious Gift), currency/key-item rows that lack
    // no-discard/no-sell/quest tags in the shipped TSV (e.g. 3 kuku-currency
    // and 7 key-item rows), and Bonds unique 100% / Witch pool rewards
    // (conservatively protected if Bonds catalog has not loaded yet on boot).
    inline bool IsProtectedSpecialItem(std::string_view klass, bool hasKeyItemTag, uint32_t itemKey = 0,
                                       bool isProtectedBondItem = false, bool bondsCatalogReady = true)
    {
        if (itemKey == kProtectedItemKeyGoldBar || itemKey == kProtectedItemKeyMysteriousGift)
            return true;
        if (klass == "kuku-currency" || hasKeyItemTag)
            return true;
        if (itemKey != 0 && (!bondsCatalogReady || isProtectedBondItem))
            return true;
        return false;
    }

    // Keep-at-least-1-copy target set for Auto-Sell. Kept separate from
    // Rules::IsUnstackableGear so SkipCarriedGear and unrelated UI filters stay unchanged.
    inline bool IsAutoSellKeepOneTarget(bool isUnstackableGear, std::string_view klass, bool isStackable, bool hasToolTag = false)
    {
        if (isStackable) return false;
        return isUnstackableGear || klass == "tool" || hasToolTag;
    }

    // Furniture is excluded from automatic duplicate selling until house
    // registration state is readable; sell furniture only via explicit category.
    // Tools are also excluded from automatic dupHit to stay conservative.
    inline bool IsAutoSellDuplicateCandidate(bool isUnstackableGear, std::string_view klass, bool isStackable, bool hasToolTag = false)
    {
        if (isStackable || klass == "furniture" || klass == "tool" || hasToolTag) return false;
        return isUnstackableGear;
    }

    struct AutoSellDecisionInput
    {
        bool    isLocked         = false;
        bool    isCoolingDown    = false;
        bool    isTriedSlot      = false;
        bool    isProtected      = false; // NeverDestroy, tag always, item override keep, goal override
        bool    isKeepOneTarget  = false; // gear or unstackable tool
        bool    isDupCandidate   = false; // gear excluding furniture and tool
        bool    autoSellKeepOne  = true;
        bool    autoSellDup      = false;
        bool    mode2ManualOnly  = false; // true when mirroring only the manually sold item key
        bool    manualSellMatch  = false; // true when item key == captured manualSellKey
        bool    typeTierHit      = false;
        int     preservedCopies  = 0;     // copies already guaranteed preserved (locked, protected, etc.)
        int64_t entryCount       = 1;     // units currently in this slot
        int64_t keepMinCount     = 0;     // effective Keep N / Keep 1 stack minimum for this tid (0 = off)
        int64_t preservedCount   = 0;     // units already guaranteed preserved across slots of this tid
    };

    struct AutoSellDecision
    {
        bool        sell           = false;
        bool        countPreserved = false;
        int64_t     sellQty        = 0;
        int64_t     preservedDelta = 0;
        const char* why            = "";
    };

    inline AutoSellDecision EvaluateAutoSellSlot(const AutoSellDecisionInput& in)
    {
        AutoSellDecision out{};
        if (in.isTriedSlot) return out;
        if (in.isLocked || in.isCoolingDown || in.isProtected || in.entryCount <= 0)
        {
            out.countPreserved = in.isKeepOneTarget;
            out.preservedDelta = (in.entryCount > 0) ? in.entryCount : 0;
            return out;
        }
        const int nextCopy = in.isKeepOneTarget ? (in.preservedCopies + 1) : 0;
        const int64_t keepOneMin = (in.isKeepOneTarget && in.autoSellKeepOne) ? 1 : 0;
        // Numeric floor (autoSellKeepCount / keepMinCount) applies to stackables, not unstackable gear/tools.
        const int64_t requiredKeep = in.isKeepOneTarget
            ? keepOneMin
            : ((in.keepMinCount > keepOneMin) ? in.keepMinCount : keepOneMin);
        const int64_t effectivePreserved =
            (in.isKeepOneTarget && in.preservedCopies > in.preservedCount)
                ? static_cast<int64_t>(in.preservedCopies)
                : in.preservedCount;

        if (in.mode2ManualOnly)
        {
            if (!in.manualSellMatch)
            {
                out.countPreserved = in.isKeepOneTarget;
                out.preservedDelta = in.entryCount;
                return out;
            }
        }
        else
        {
            const bool dupHit = in.autoSellDup && in.isDupCandidate && (nextCopy > 1);
            if (!dupHit && !in.typeTierHit)
            {
                out.countPreserved = in.isKeepOneTarget;
                out.preservedDelta = in.entryCount;
                return out;
            }
        }

        if (requiredKeep > 0 && effectivePreserved < requiredKeep)
        {
            const int64_t needMore = requiredKeep - effectivePreserved;
            const int64_t preserveNow = (in.entryCount < needMore) ? in.entryCount : needMore;
            out.preservedDelta = preserveNow;
            out.sellQty = in.entryCount - preserveNow;
            if (out.sellQty <= 0)
            {
                out.sellQty = 0;
                out.countPreserved = in.isKeepOneTarget || preserveNow > 0;
                return out;
            }
        }
        else
        {
            out.sellQty = in.entryCount;
        }

        out.sell = true;
        if (in.mode2ManualOnly)
        {
            out.why = "manual-match";
        }
        else
        {
            const bool dupHit = in.autoSellDup && in.isDupCandidate && (nextCopy > 1);
            out.why = dupHit ? "duplicate" : "type/tier";
        }
        return out;
    }

    inline int ResolveEffectiveAutoSellMode(int configuredMode, bool openStoreResolved)
    {
        if (configuredMode < 0 || configuredMode > 3) return 0;
        if (configuredMode == 1 && !openStoreResolved) return 2;
        return configuredMode;
    }

    struct StoreModeSwitchStatus
    {
        bool storeOpen = false;
        bool modeChanged = false;
        int  openedEffectiveMode = -1;
        int  currentEffectiveMode = 0;
    };

    inline StoreModeSwitchStatus EvaluateOpenStoreModeSwitch(
        uint32_t activeStoreEid, int openedEffectiveMode,
        int currentConfiguredMode, bool openStoreResolved)
    {
        StoreModeSwitchStatus st{};
        st.storeOpen = (activeStoreEid != 0);
        st.openedEffectiveMode = openedEffectiveMode;
        st.currentEffectiveMode = ResolveEffectiveAutoSellMode(currentConfiguredMode, openStoreResolved);
        if (st.storeOpen && openedEffectiveMode >= 0 && st.currentEffectiveMode != openedEffectiveMode)
            st.modeChanged = true;
        return st;
    }

    struct AutoSellSummaryItem
    {
        uint32_t  itemKey = 0;
        char      name[48] = "";
        uint64_t  sentQty = 0;
        uint64_t  confirmedQty = 0;
        int       sentStacks = 0;
        int       confirmedStacks = 0;
        int       refusedStacks = 0;
        long long unitListCopper = -1; // Item::value (list price in copper, -1 when unknown)
    };

    struct AutoSellSummary
    {
        static constexpr int kMaxItems = 12;

        bool          hasData = false;
        uint32_t      npcEid = 0;
        int           effectiveMode = 0;
        DWORD         startedAtMs = 0;
        DWORD         updatedAtMs = 0;
        bool          storeClosedEarly = false;

        int           sentStacks = 0;
        uint64_t      sentUnits = 0;
        int           sendFailedStacks = 0;

        int           confirmedStacks = 0;
        uint64_t      confirmedUnits = 0;

        int           refusedStacks = 0;
        uint32_t      lastRefusalErr = 0;

        // Estimated list value in copper (sum of Item::value * qty for items with
        // positive Item::value). Item::value is iteminfo price_list, NOT the exact
        // merchant buyback payout; UI/log always label this as an estimate.
        long long     sentEstListCopper = 0;
        long long     confirmedEstListCopper = 0;
        int           unpricedSentStacks = 0;
        int           unpricedConfirmedStacks = 0;

        int           itemCount = 0;
        int           overflowItems = 0;
        AutoSellSummaryItem items[kMaxItems] = {};
    };

    inline void CopySummaryName(char* dst, size_t dstSize, const char* src)
    {
        if (!dst || dstSize == 0) return;
        if (!src) { dst[0] = '\0'; return; }
        size_t i = 0;
        while (i + 1 < dstSize && src[i] != '\0')
        {
            dst[i] = src[i];
            ++i;
        }
        dst[i] = '\0';
    }

    inline AutoSellSummaryItem* FindOrAddSummaryItem(
        AutoSellSummary& sum, uint32_t itemKey, const char* name, long long unitListCopper, bool allowAdd)
    {
        for (int i = 0; i < sum.itemCount; ++i)
        {
            if (itemKey != 0 && sum.items[i].itemKey == itemKey)
            {
                if (sum.items[i].name[0] == '\0' && name && name[0] != '\0')
                    CopySummaryName(sum.items[i].name, sizeof(sum.items[i].name), name);
                if (sum.items[i].unitListCopper < 0 && unitListCopper > 0)
                    sum.items[i].unitListCopper = unitListCopper;
                return &sum.items[i];
            }
        }
        if (!allowAdd || itemKey == 0) return nullptr;
        if (sum.itemCount < AutoSellSummary::kMaxItems)
        {
            AutoSellSummaryItem& slot = sum.items[sum.itemCount++];
            slot = {};
            slot.itemKey = itemKey;
            CopySummaryName(slot.name, sizeof(slot.name), name);
            slot.unitListCopper = unitListCopper;
            return &slot;
        }
        ++sum.overflowItems;
        return nullptr;
    }

    inline void AutoSellSummaryBegin(AutoSellSummary& sum, uint32_t npcEid, int effectiveMode, DWORD now)
    {
        sum = {};
        sum.hasData = true;
        sum.npcEid = npcEid;
        sum.effectiveMode = effectiveMode;
        sum.startedAtMs = now;
        sum.updatedAtMs = now;
    }

    inline void AutoSellSummaryRecordSent(
        AutoSellSummary& sum, uint32_t itemKey, const char* name,
        uint64_t qty, long long unitListCopper, DWORD now)
    {
        sum.hasData = true;
        if (!sum.startedAtMs) sum.startedAtMs = now;
        sum.updatedAtMs = now;
        ++sum.sentStacks;
        sum.sentUnits += qty;
        if (unitListCopper > 0 && qty > 0)
            sum.sentEstListCopper += unitListCopper * static_cast<long long>(qty);
        else
            ++sum.unpricedSentStacks;

        if (AutoSellSummaryItem* row = FindOrAddSummaryItem(sum, itemKey, name, unitListCopper, true))
        {
            ++row->sentStacks;
            row->sentQty += qty;
        }
    }

    inline void AutoSellSummaryRecordSendFailed(AutoSellSummary& sum, DWORD now)
    {
        sum.hasData = true;
        if (!sum.startedAtMs) sum.startedAtMs = now;
        sum.updatedAtMs = now;
        ++sum.sendFailedStacks;
    }

    inline bool AutoSellSummaryRecordConfirmed(
        AutoSellSummary& sum, uint32_t npcEid, uint32_t itemKey,
        uint64_t qty, long long unitListCopper, DWORD now)
    {
        if (!sum.hasData) return false;
        if (sum.npcEid != 0 && npcEid != 0 && sum.npcEid != npcEid) return false;
        sum.updatedAtMs = now;
        ++sum.confirmedStacks;
        sum.confirmedUnits += qty;

        AutoSellSummaryItem* row = FindOrAddSummaryItem(sum, itemKey, nullptr, unitListCopper, false);
        const long long effUnit = (unitListCopper > 0)
            ? unitListCopper
            : ((row && row->unitListCopper > 0) ? row->unitListCopper : -1);
        if (effUnit > 0 && qty > 0)
            sum.confirmedEstListCopper += effUnit * static_cast<long long>(qty);
        else
            ++sum.unpricedConfirmedStacks;

        if (row)
        {
            ++row->confirmedStacks;
            row->confirmedQty += qty;
        }
        return true;
    }

    inline bool AutoSellSummaryRecordRefusal(
        AutoSellSummary& sum, uint32_t npcEid, uint32_t itemKey, uint32_t err, DWORD now)
    {
        if (!sum.hasData) return false;
        if (sum.npcEid != 0 && npcEid != 0 && sum.npcEid != npcEid) return false;
        sum.updatedAtMs = now;
        if (err == kSellErrStoreClosed)
        {
            sum.storeClosedEarly = true;
            return true;
        }
        ++sum.refusedStacks;
        sum.lastRefusalErr = err;
        if (AutoSellSummaryItem* row = FindOrAddSummaryItem(sum, itemKey, nullptr, -1, false))
            ++row->refusedStacks;
        return true;
    }

    inline void AutoSellSummaryMarkStoreClosed(AutoSellSummary& sum, DWORD now)
    {
        if (!sum.hasData) return;
        sum.storeClosedEarly = true;
        sum.updatedAtMs = now;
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
        // Respawning interior camp boxes under /interior/dff/ are not one-time world treasure chests.
        if (ContainsCI(prefab, "/interior/dff/") || ContainsCI(prefab, "\\interior\\dff\\"))
            return false;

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
            "in_dpfo_", "ex_dpf_", "tableset_", "treasuremap", "treasure_map", "treasureburied",
            "gimmick_ocean_chest_0001", "gimmick_box_chest_"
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

    // Identifies TrocTrProcessLootingDeadDropOnceTimer's parser (size 7, 0x07EA
    // on v2.07.03) when RTTI is stripped, distinguishing it from unrelated
    // size-7 descriptors such as 0x0821 (which sets a 0xFFFF sentinel and calls
    // invHolder).
    inline bool IsCorpseSearchParserLogString(const char* s)
    {
        if (!s || !*s) return false;
        return std::strstr(s, "processLootingDrop") != nullptr ||
               std::strstr(s, "Deadbody") != nullptr;
    }

    template <typename ReadStringFn>
    inline bool MatchesCorpseSearchParserCode(const uint8_t* code,
                                              size_t len,
                                              uintptr_t fnAddr,
                                              ReadStringFn&& readStringAt)
    {
        if (!code || len < 7) return false;
        bool readsTargetAt3 = false;
        for (size_t i = 0; i + 3 <= len; ++i)
        {
            if (code[i] == 0x8B && code[i + 1] >= 0x40 && code[i + 1] <= 0x7F && code[i + 2] == 0x03)
            {
                readsTargetAt3 = true;
                break;
            }
        }
        if (!readsTargetAt3) return false;

        for (size_t i = 0; i + 7 <= len; ++i)
        {
            if ((code[i] == 0x48 || code[i] == 0x4C) && code[i + 1] == 0x8D &&
                (code[i + 2] & 0xC7) == 0x05)
            {
                int32_t rel = 0;
                std::memcpy(&rel, code + i + 3, sizeof(rel));
                const uintptr_t target = fnAddr + i + 7 + static_cast<intptr_t>(rel);
                char strBuf[128] = {};
                if (readStringAt(target, strBuf, sizeof(strBuf)) &&
                    IsCorpseSearchParserLogString(strBuf))
                {
                    return true;
                }
            }
        }
        return false;
    }
}

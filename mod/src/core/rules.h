#pragma once
#include <string>

#include "itemdb.h"
#include "settings.h"

namespace ml::Rules
{
    struct Verdict
    {
        bool        loot   = true;
        const char* rule   = "default"; // which rule decided
        std::string detail;             // the class, tag or key it matched
    };

    // Order: item override, tag never, protected tags (memory-fragment, gimmick,
    // housing-only),
    // tag always, quest/no-sell/dev filters, value floor, class rule, then loot.
    Verdict Decide(const Item& item, const Config& cfg);

    // The class rule alone, for something that has a class and no item: a
    // creature the game gives no item of its own is judged by the class the
    // creature table gives it.
    Verdict DecideClass(const std::string& klass, const Config& cfg);

    // Whether the player set Always on this very item (or its pack twin) or
    // on one of its tags, so that the Always outranks a kind switch such as
    // Furniture or Plants. loot is true only then. Never true for an item
    // carrying a protected tag (memory-fragment, gimmick unless a material,
    // housing-only), the quest tag, the dev class, or the quest equipment
    // pair: those stay refused by the switch whatever the Always says. A
    // class rule never lifts a switch, since 1 there is only a ticked box
    // and Loot all ticks every one.
    Verdict ExplicitAlways(const Item& item, const Config& cfg);

    // Whether SkipCarriedGear judges this item: a weapon, a piece of armour,
    // an accessory or damaged gear that does not stack. The classes are the
    // menu's Weapons and armor, Damaged gear and Accessories groups.
    bool IsUnstackableGear(const Item& item);

    struct OnlyMissingContext
    {
        bool onlyMissingMode = false; // RadarOptions::autoLootOnlyMissing
        bool catalogReady    = false; // Checklist::IsCatalogReady()
        bool inCatalog       = false; // Checklist::IsInCatalog(item.key)
        bool isMissing       = false; // Checklist::IsMissing(item.key)
        bool allowGoals      = false; // RadarOptions::autoLootGoals
        bool isGoalNeed      = false; // Checklist::MatchesActiveGoalNeed(item) && have < need
    };

    // Fail-closed hard safety guard check: explicit Never rules, dev items, quest
    // items/equipment, and protected tags (memory-fragment, housing-only, non-material gimmick).
    bool IsHardSafetyRefused(const Item& item, const Verdict& baseVerdict);

    // Evaluates item rules with optional exclusive "Loot only missing collection items" mode.
    // When ctx.onlyMissingMode && ctx.catalogReady:
    // - Hard safety guards (quests, dev, protected tags, explicit Never) always stay refused.
    // - Currency items follow the normal Currency rule (and missing catalog currency is also looted).
    // - Missing catalog items (item.key != 0 && inCatalog && isMissing) are allowed regardless of category/class/floor switches.
    // - Active pinned Goal ingredients (allowGoals && isGoalNeed) are allowed regardless of category/class/floor switches.
    // - Already-owned/learned items and items outside the Checklist catalog are skipped.
    Verdict DecideWithCollectionFilter(const Item& item, const Config& cfg, const OnlyMissingContext& ctx);
}

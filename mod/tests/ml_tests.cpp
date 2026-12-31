// Checks that need no game: the break verdict's timing, the protected-tag
// rule against the shipped item table, and how [NotVeins] lines load.
//
//   ninja -C build ml_tests && build\ml_tests.exe
//
// Exit code 0 when every check passes. Settings::Load refreshes the settings
// copy under LOCALAPPDATA, so the test points LOCALAPPDATA at a folder of its
// own before anything reads it, and the player's real copy is never touched.
#include <Windows.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "core/checklist.h"
#include "core/craftgraph.h"
#include "core/craftroute.h"
#include "core/creaturedb.h"
#include "core/itemdb.h"
#include "core/itemstats.h"
#include "core/farmstats.h"
#include "core/locpack.h"
#include "core/mappins.h"
#include "core/nodedb.h"
#include "core/openedchests.h"
#include "core/radarcache.h"
#include "core/recipes.h"
#include "core/paths.h"
#include "core/rules.h"
#include "core/settings.h"
#include "core/text.h"
#include "gui/pamt_dds.h"
#include "loot/auditguards.h"
#include "loot/bonds.h"
#include "loot/breakjudge.h"
#include "loot/bucketcap.h"
#include "loot/compat_resolve.h"
#include "loot/discardlayout.h"
#include "loot/engine.h"
#include "loot/game.h"
#include "loot/knowledge_aliases.h"
#include "loot/mem.h"
#include "loot/roster_aliases.h"
#include "loot/scanretry.h"
#include "loot/trade.h"
#include "loot/respawn.h"

using namespace ml;
using loot::BreakVerdict;
using loot::JudgeBreak;
using loot::NextScanRetryMs;
using loot::IsRespawnOf;
using loot::DiscardSpotOffset;

static int g_failed = 0, g_passed = 0;

static void Check(bool ok, const char* what)
{
    if (ok) { ++g_passed; return; }
    ++g_failed;
    printf("FAIL  %s\n", what);
}

static bool Prot(const Rules::Verdict& v) { return v.rule && strcmp(v.rule, "protected") == 0; }

static void BreakTiming()
{
    // LuxDragon, 28 October 2026, rock_b_0011 eid B01000D0, times from the
    // queue: the old clock judged it at +1634, the break ran at +1712 and the
    // drop landed at +1768.
    const uint32_t q = 1000000;
    Check(JudgeBreak(q + 1634, q, 0, false) == BreakVerdict::Wait, "a queued break that has not run yet is not judged");
    Check(JudgeBreak(q + 1740, q, q + 1712, false) == BreakVerdict::Wait, "28 ms after the break ran is too soon to judge");
    Check(JudgeBreak(q + 1768, q, q + 1712, true) == BreakVerdict::Vein, "the drop at +1768 makes it a vein");
    Check(JudgeBreak(q + 3211, q, q + 1712, false) == BreakVerdict::Wait, "1499 ms after the run is still inside the window");
    Check(JudgeBreak(q + 3212, q, q + 1712, false) == BreakVerdict::NotVein, "1500 ms of silence after the run is not a vein");
    Check(JudgeBreak(q + 9999, q, 0, false) == BreakVerdict::Wait, "a break still queued at 9999 ms is waited on");
    Check(JudgeBreak(q + 10000, q, 0, false) == BreakVerdict::NeverRan, "a break that never ran in 10 s teaches nothing");
    Check(JudgeBreak(q + 10000, q, 0, true) == BreakVerdict::Vein, "a drop with no recorded run still counts");
    Check(JudgeBreak(q + 2000, q, q - 50, false) == BreakVerdict::Wait, "a run time from an earlier break of the same entity is ignored");
    // GetTickCount wraps every 49.7 days.
    const uint32_t w = 0xFFFFFF00u;
    Check(JudgeBreak(w + 1549, w, w + 50, false) == BreakVerdict::Wait, "wrap: 1499 ms after the run is still waited on");
    Check(JudgeBreak(w + 1550, w, w + 50, false) == BreakVerdict::NotVein, "wrap: judged across the tick counter wrapping");
}

static void DiscardLayout()
{
    // Demon9886, issue #248: items dropped out of the bag went straight back
    // in. The spot is where 2.03.00 put it and where 1.0.0.3840 puts it now.
    Check(DiscardSpotOffset(230) == 0x11, "a 230-byte discard body has its spot at +0x11");
    Check(DiscardSpotOffset(234) == 0xD1, "a 234-byte discard body has its spot at +0xD1");
    Check(DiscardSpotOffset(234) + 12 <= 5u + 234u, "the 3840 spot ends inside the packet");
    Check(DiscardSpotOffset(0) == 0 && DiscardSpotOffset(229) == 0 && DiscardSpotOffset(240) == 0,
          "a body length nobody has read gives no spot");

    // thricereckless-SS, issue #252: every body search on 3840 was left
    // unjudged because the context had moved from +0x250. The bytes are the
    // drop routine's own, +0x2FB30A9 and +0x2FB2D6F on 1.0.0.3850.
    const uint8_t ctxLoad[] = { 0xB9, 0x60, 0x02, 0x00, 0x00, 0x48, 0x8D, 0x95, 0xA0, 0x00, 0x00, 0x00,
                                0x48, 0x8B, 0x75, 0x80, 0x48, 0x8B, 0x0C, 0x31 };
    const uint8_t worldByte[] = { 0xB9, 0xFB, 0x01, 0x00, 0x00, 0x48, 0x8B, 0x1D, 0xF5, 0xE1, 0x43, 0x04,
                                  0x80, 0x3C, 0x01, 0x00, 0x48, 0x0F, 0x45, 0x1D };
    Check(loot::ContextOffsetIn(ctxLoad, sizeof ctxLoad) == 0x260, "the 3840 drop routine loads its context at +0x260");
    Check(loot::ContextOffsetIn(worldByte, sizeof worldByte) == 0, "the world-root byte test is not taken for the context");
    std::vector<uint8_t> both(worldByte, worldByte + sizeof worldByte);
    both.insert(both.end(), ctxLoad, ctxLoad + sizeof ctxLoad);
    Check(loot::ContextOffsetIn(both.data(), both.size()) == 0x260, "the context is found past the world-root byte");
    Check(loot::ContextOffsetIn(ctxLoad, sizeof ctxLoad - 1) == 0, "a load cut off by the end of the code is not read");

    // v2.07.03: drop routine passes TLS context offset 0x260 to a helper after gs:[0x58].
    const uint8_t ctxLoad20703[] = {
        0x65, 0x48, 0x8B, 0x04, 0x25, 0x58, 0x00, 0x00, 0x00,
        0x4C, 0x03, 0x38, 0xBA, 0x10, 0x00, 0x00, 0x00,
        0xB9, 0x60, 0x02, 0x00, 0x00, 0x41, 0x80, 0x3F, 0x00,
        0x74, 0x07, 0xE8, 0x7B, 0x17, 0x94, 0x04
    };
    Check(loot::ContextOffsetIn(ctxLoad20703, sizeof ctxLoad20703) == 0x260, "the v2.07.03 drop routine loads its context at +0x260");
    Check(loot::ContextOffsetIn(ctxLoad20703, sizeof ctxLoad20703 - 5) == 0, "v2.07.03 load without helper call is rejected");
}

static void ScanRetry()
{
    // SoulCaliburSK, bug 1166149: one fault used to leave looting off until a
    // restart. The wait after a fault never runs past five minutes now.
    Check(NextScanRetryMs(0, 0) == 5000, "the first fault waits 5 s");
    Check(NextScanRetryMs(5000, 6000) == 10000, "a second fault soon after doubles the wait");
    Check(NextScanRetryMs(160000, 170000) == 300000, "the wait stops at 5 minutes");
    Check(NextScanRetryMs(300000, 310000) == 300000, "and stays there while faults keep coming");
    Check(NextScanRetryMs(300000, 600000) == 5000, "ten clean minutes put it back to 5 s");
    uint32_t w = 0, total = 0;
    for (int i = 0; i < 40; ++i) { w = NextScanRetryMs(w, w + 1); total += w; }
    Check(w == 300000 && total < 40u * 300000u, "forty faults in a row never wait longer than 5 minutes each");
}

static void Respawns()
{
    // omegadragonr2, issue #232: at the Hernand teleport rat B010016A was
    // caught at 26.861 and B0100252 turned up on the same spot 3.4 s later,
    // then a new one every 0.6 s. The replacement is left alone.
    const uint32_t caught = 26861, next = 30268;
    Check(IsRespawnOf(0xB0100252, next, next, 0xB010016A, caught, 0.0f), "a rat listed on the caught one's spot after the catch is a respawn");
    Check(IsRespawnOf(0xB0100259, 30884, 30884, 0xB0100252, next - 1, 1.0f), "and so is the next one 0.6 s later");
    Check(IsRespawnOf(0xB0100252, caught, caught + 600, 0xB010016A, caught, 0.0f), "one listed in the same pass as the catch counts too");
    Check(!IsRespawnOf(0xB0100252, caught - 600, next, 0xB010016A, caught, 0.0f), "a creature listed before the catch was already there");
    Check(!IsRespawnOf(0xB010016A, next, next, 0xB010016A, caught, 0.0f), "the caught creature is not its own respawn");
    Check(!IsRespawnOf(0xB0100252, next, next, 0xB010016A, caught, 4.0f * 4.0f), "4 m away is a different creature");
    Check(!IsRespawnOf(0xB0100252, caught + 20001, caught + 20001, 0xB010016A, caught, 0.0f), "twenty seconds on, the catch no longer counts");
    const uint32_t w = 0xFFFFF000u;
    Check(IsRespawnOf(1, w + 0x2000, w + 0x2000, 2, w, 0.0f), "judged across the tick counter wrapping");
    Check(!IsRespawnOf(1, w - 1, w + 0x2000, 2, w, 0.0f), "and a creature listed before a catch near the wrap is still old");
}

// Issue #235. The sea creatures the game lets you ride are marked in the
// shipped creature table and nothing else is, so a registered manta ray or a
// wild shark is never caught while the small fish still are.
static void SeaMounts()
{
    Check(CreatureDb::Load(), "the creature table loads");
    const char* mounts[] = { "Animal_MantaRay_Wild_1", "Animal_Giant_MantaRay_Wild_1", "Animal_pink_MantaRay_Wild_1",
                             "Animal_EagleRay_Wild_1", "Animal_LightningRay_Wild_1", "Animal_Shark_Wild_1",
                             "Animal_hammerhead_shark_Wild_1", "Animal_Giant_Shark_Wild_1", "Animal_gold_Shark_Wild_1",
                             "Animal_Orca_Wild_1", "Animal_Dolphin_Wild_1", "Animal_Pink_Dolphin_Wild_1",
                             "Animal_OceanSunfish_Wild_1", "Animal_Big_Sturgeon_Wild_1", "Animal_PaddleFish_Wild_39101",
                             "Animal_SevenGill_Wild_39102" };
    int marked = 0;
    for (const char* k : mounts)
    {
        const Creature* cr = CreatureDb::ByKey(k);
        Check(cr && cr->mount, k);
        if (cr && cr->mount) ++marked;
    }
    Check(marked == 16, "all sixteen sea mounts are marked");
    // Small fish stay catchable, and the striped marlin, which carries no ride
    // interaction, is left to the switches. The cat carries Shark_Ride in its
    // record and is not a fish, so it is not marked either.
    const char* notMounts[] = { "Animal_Insect_Lobster", "Animal_Normal_Mackerel_Wild_1", "Animal_Middle_Red_Seabream_Wild_1",
                                "Animal_Middle_Pikefish_Wild_1", "Animal_Electric_Eel_Wild_35234", "Animal_ClownFish_Wild_1",
                                "Animal_VeryBig_Marlin_Wild_1", "Animal_Tricolor_Cat_Domestic" };
    for (const char* k : notMounts)
    {
        const Creature* cr = CreatureDb::ByKey(k);
        Check(cr && !cr->mount, k);
    }
}

static void ProtectedTags()
{
    Check(ItemDb::Load(), "the item table loads");
    const Config cfg;   // defaults, no tag or item rules

    const Item* tw = ItemDb::ByStringKey("Item_gimmick_tumbleweed_0001");
    Check(tw != nullptr, "Item_gimmick_tumbleweed_0001 is in the table");
    if (tw)
    {
        Check(tw->HasTag("gimmick") && tw->HasTag("material"), "the Tumbleweed carries both gimmick and material");
        const Rules::Verdict v = Rules::Decide(*tw, cfg);
        Check(!Prot(v), "the Tumbleweed is not refused as protected");
        Check(v.loot, "the Tumbleweed is looted on default settings");
        Config never = cfg;
        never.tagRule["material"] = -1;
        Check(!Rules::Decide(*tw, never).loot, "a never on material still refuses the Tumbleweed");
    }

    int gimmick = 0, letThrough = 0, protectedGimmick = 0;
    for (const Item& it : ItemDb::All())
    {
        if (!it.HasTag("gimmick")) continue;
        ++gimmick;
        const Rules::Verdict v = Rules::Decide(it, cfg);
        if (Prot(v)) ++protectedGimmick;
        else if (it.stringKey != "Item_gimmick_tumbleweed_0001") ++letThrough;
    }
    printf("      %d gimmick items, %d protected\n", gimmick, protectedGimmick);
    Check(gimmick > 400, "the table holds the gimmick items");
    Check(letThrough == 0, "no gimmick item other than the Tumbleweed loses its protection");

    Config always = cfg;
    always.tagRule["gimmick"] = 1;
    const Item* core = nullptr;
    for (const Item& it : ItemDb::All())
        if (it.HasTag("gimmick") && !it.HasTag("material") && !it.HasTag("memory-fragment") && !it.HasTag("housing-only") &&
            !loot::guards::IsProtectedPlacedHousingItem(it.stringKey.c_str(), it.klass.c_str(), it.HasTag("recipe")) &&
            !loot::guards::IsProtectedOutdoorBrazierItem(it.stringKey.c_str(), it.klass.c_str(), it.HasTag("recipe")))
        { core = &it; break; }
    if (core) printf("      gimmick part used: %s\n", core->stringKey.c_str());
    Check(core && Prot(Rules::Decide(*core, cfg)), "a gimmick part without material stays protected");
    Check(core && !Prot(Rules::Decide(*core, always)), "an always on gimmick still lifts the protection");
}

// sherlucky1, Nexus posts tab, issue #129: SkipCarriedGear judges weapons,
// armour, bows, accessories and damaged gear that do not stack, and nothing else.
static void CarriedGearKinds()
{
    Check(ItemDb::Load(), "the item table loads");
    const Item* sword = ItemDb::ByStringKey("Taoria_OneHandSword");
    const Item* bow = ItemDb::ByStringKey("Robinhood_OneHandBow");
    const Item* ring = ItemDb::ByStringKey("Legendary_Titan_Ring");
    const Item* mail = ItemDb::ByStringKey("Luksa_ChainMail_Armor");
    const Item* bag = ItemDb::ByStringKey("Inventory_Expansion_1");
    const Item* copper = ItemDb::ByStringKey("Money_Copper");
    const Item* porridge = ItemDb::ByStringKey("Vegetable_Porridge");
    Check(sword && Rules::IsUnstackableGear(*sword), "a Tauria Curved Sword is gear the switch judges");
    Check(bow && Rules::IsUnstackableGear(*bow), "a bow is gear the switch judges");
    Check(ring && Rules::IsUnstackableGear(*ring), "a ring is gear the switch judges");
    Check(mail && Rules::IsUnstackableGear(*mail), "damaged chain mail is gear the switch judges");
    Check(bag && !Rules::IsUnstackableGear(*bag), "a bag stacks and is left to the other rules");
    Check(copper && !Rules::IsUnstackableGear(*copper), "money is not gear");
    Check(porridge && !Rules::IsUnstackableGear(*porridge), "food is not gear");
    Check(!Config{}.skipCarriedGear, "SkipCarriedGear is off by default");
}

// erikem007, Nexus bugs tab, issue #242: the chimney quest asks for the Broom
// to be taken by hand, and the Greymane camp cooking quest stalled on a looted
// Clear Soup recipe. Neither carries the game's quest tag, so the override
// table gives them one and the Quest items switch keeps the mod off them.
static void QuestStepItems()
{
    Check(ItemDb::Load(), "the item table loads");
    Config cfg;
    const Item* broom = ItemDb::ByStringKey("Equip_Broom");
    const Item* recipe = ItemDb::ByStringKey("Recipe_Meat_Porridge");
    const Item* sturdy = ItemDb::ByStringKey("Equip_Sturdy_Broom");
    const Item* skewers = ItemDb::ByStringKey("Recipe_Meat_Sanjeok");
    Check(broom && broom->HasTag("quest") && broom->klass == "tool", "the Broom carries the quest tag and stays a tool");
    Check(recipe && recipe->HasTag("quest") && recipe->klass == "recipe-food", "Recipe: Clear Soup carries the quest tag and stays a cooking recipe");
    Check(broom && std::strcmp(Rules::Decide(*broom, cfg).rule, "quest item") == 0, "the Broom is refused as a quest item by default");
    Check(recipe && std::strcmp(Rules::Decide(*recipe, cfg).rule, "quest item") == 0, "Recipe: Clear Soup is refused as a quest item by default");
    Check(sturdy && Rules::Decide(*sturdy, cfg).loot, "the Sturdy Broom is still taken");
    Check(skewers && Rules::Decide(*skewers, cfg).loot, "another cooking recipe is still taken");
    Config off; off.skipQuestItems = false;
    Check(broom && Rules::Decide(*broom, off).loot, "with Quest items off the Broom is taken again");
    Config lifted; if (broom) lifted.itemRule[broom->key] = 1;
    Check(broom && Rules::Decide(*broom, lifted).loot, "an Always on the Broom lifts it");
}

// Sov, Discord, 1 October 2026, issue #95: a floor on food by how much it
// heals, so the 400 health dishes come in and the 120 ones stay behind.
static void FoodHealthFloor()
{
    Check(ItemDb::Load(), "the item table loads");
    Check(ItemDb::HealCount() > 250, "the table carries a health value for the dishes");
    const Item* hearty = ItemDb::ByStringKey("Gungjung_Tteokbokki_XLarge");
    const Item* porridge = ItemDb::ByStringKey("Vegetable_Porridge");
    const Item* choc = ItemDb::ByStringKey("Item_Chocolate");
    const Item* copper = ItemDb::ByStringKey("Money_Copper");
    Check(hearty && hearty->heal == 860, "Hearty Pan-Fried Rice Cakes heal 860");
    Check(porridge && porridge->heal == 200, "Vegetable Porridge heals 200");
    Check(choc && choc->heal == 0, "Chocolate heals by a percentage and carries no health value");
    Check(copper && copper->heal == 0, "copper carries no health value");
    if (!hearty || !porridge || !choc || !copper) return;

    Config off;
    Check(off.minFoodHealth == 0, "MinFoodHealth is off by default");
    Check(Rules::Decide(*porridge, off).loot, "with the floor off the porridge is taken as before");

    Config cfg;
    cfg.minFoodHealth = 300;
    const Rules::Verdict low = Rules::Decide(*porridge, cfg);
    Check(!low.loot && strcmp(low.rule, "below health floor") == 0, "a 300 floor leaves the 200 porridge");
    Check(low.detail == "200 health, floor 300", "the refusal names the dish's health and the floor");
    Check(Rules::Decide(*hearty, cfg).loot, "a 300 floor takes the 860 rice cakes");
    Check(Rules::Decide(*choc, cfg).loot, "food with no health value is not judged by the floor");

    Config copperFloor = cfg;
    copperFloor.minValueCopper = 1000;
    Check(Rules::Decide(*hearty, copperFloor).loot, "the health floor replaces the copper floor for a dish");
    Check(!Rules::Decide(*choc, copperFloor).loot, "the copper floor still judges food with no health value");

    // Issue #243: the floor compares the list price, and the refusal says so.
    const Item* shield = ItemDb::ByStringKey("Old_Wood_OneHandShield");
    Check(shield && shield->value == 151, "the Bekker Shield lists at 151 copper");
    if (shield)
    {
        Config listFloor;
        listFloor.minValueCopper = 200;
        const Rules::Verdict cheap = Rules::Decide(*shield, listFloor);
        Check(!cheap.loot && strcmp(cheap.rule, "below value floor") == 0, "a 200 floor leaves the 151 shield");
        Check(cheap.detail == "list price 151 copper", "the refusal names the list price");
        listFloor.classFloor[shield->klass] = 300;
        Check(Rules::Decide(*shield, listFloor).detail == "list price 151 copper, shield floor 300", "a class floor is named after the list price");
    }

    Config skipped = cfg;
    skipped.classRule[hearty->klass] = 0;
    Check(!Rules::Decide(*hearty, skipped).loot, "a skipped class still refuses a dish over the floor");
    Config always = cfg;
    always.itemRule[porridge->key] = 1;
    Check(Rules::Decide(*porridge, always).loot, "an item Always still takes a dish under the floor");
}

// LuxDragon, 9 November 2026: an Always on flower pots did nothing with
// Furniture off. stinkfire, bug 1172278: shop tables are housing-only and must
// never be taken, whatever the player sets.
static void AlwaysOverSwitch()
{
    const Config cfg;
    const Item* pot = ItemDb::ByStringKey("Collection_Prop_FlowerPot_0005");
    Check(pot && pot->HasTag("furniture"), "the Red Rose Flower Pot is in the table and tagged furniture");
    if (pot)
    {
        Check(!Rules::ExplicitAlways(*pot, cfg).loot, "no rule set: the Furniture switch still decides a pot");
        Config item = cfg; item.itemRule[pot->key] = 1;
        const Rules::Verdict a = Rules::ExplicitAlways(*pot, item);
        Check(a.loot && strcmp(a.rule, "item override") == 0, "an item Always on the pot lifts the switch");
        Config tag = cfg; tag.tagRule["flower-pot"] = 1;
        Check(Rules::ExplicitAlways(*pot, tag).loot, "a tag Always on flower-pot lifts the switch");
        Config cls = cfg; cls.classRule["flower-pot"] = 1;
        Check(!Rules::ExplicitAlways(*pot, cls).loot, "a ticked class does not lift the switch");
        Config veto = tag; veto.tagRule["collectible"] = -1;
        Check(!Rules::ExplicitAlways(*pot, veto).loot, "a never on another of its tags wins over the Always");
        Config never = cfg; never.itemRule[pot->key] = -1;
        Check(!Rules::ExplicitAlways(*pot, never).loot, "an item Never is not an Always");
    }
    static const char* fixtures[] = {
        "Item_cd_in_dff_standing_table_02_housing", "Item_Background_Breakable_Wood_176",
        "Item_Background_Breakable_Wood_259", "Item_gimmick_wood_bench_0001", "Item_me_00_str_sawmill_000_0001",
    };
    for (const char* key : fixtures)
    {
        const Item* it = ItemDb::ByStringKey(key);
        Check(it != nullptr, key);
        if (!it) continue;
        Config c = cfg;
        c.itemRule[it->key] = 1;
        c.tagRule["furniture"] = 1;
        c.tagRule["housing-only"] = 1;
        Check(!Rules::ExplicitAlways(*it, c).loot, "a housing-only shop fixture never lifts a switch, even with Always on it and its tags");
    }
    // Population: Always on the furniture tag, how many furnishings lift the
    // switch and how many stay behind it.
    Config fur = cfg; fur.tagRule["furniture"] = 1;
    int furn = 0, lifted = 0, held = 0, quest = 0;
    for (const Item& it : ItemDb::All())
    {
        const bool ok = Rules::ExplicitAlways(it, fur).loot;
        if (it.HasTag("quest") && ok) ++quest;
        if (!it.HasTag("furniture")) { Check(!ok, "an Always on furniture lifts nothing outside the tag"); continue; }
        ++furn;
        if (ok) ++lifted;
        else ++held;
        if (ok && it.HasTag("housing-only")) Check(false, it.stringKey.c_str());
    }
    printf("      Always on furniture: %d of %d furnishings lift the switch, %d stay behind it\n", lifted, furn, held);
    Check(quest == 0, "no quest item ever lifts a switch");
}

// Game 2.05.00: 8,379 rows, our 7,068 base rows in place and the 1,311
// DLC-only items after them, where the shipped table gives them no row. The
// live table is laid out the same way here, with one base row unreadable.
static void LiveRows()
{
    std::vector<std::string> keys;
    std::vector<const Item*> dlc;
    for (const Item& it : ItemDb::All())
    {
        if (it.row < 0) { dlc.push_back(&it); continue; }
        if (keys.size() <= static_cast<size_t>(it.row)) keys.resize(it.row + 1);
        keys[it.row] = it.stringKey;
    }
    const size_t base = keys.size();
    printf("      %zu base rows, %zu DLC-only items\n", base, dlc.size());
    Check(base == 7073 && dlc.size() == 1311, "the shipped table has 7,073 base rows and 1,311 DLC-only items");
    const Item* hidden = ItemDb::ByRow(5);
    keys[5].clear();
    Check(ItemDb::ByRow(static_cast<int>(base)) == nullptr, "before the live rows, the first DLC row names nothing");
    // Simulate a lazy first probe that only saw base rows + first 100 DLC rows.
    std::vector<std::string> partialKeys = keys;
    for (size_t i = 0; i < 100 && i < dlc.size(); ++i) partialKeys.push_back(dlc[i]->stringKey);
    const ItemDb::LiveRows lrPartial = ItemDb::SetLiveRows(partialKeys);
    Check(lrPartial.readable == 7172 && lrPartial.byKey == 100, "lazy first probe maps the first 100 DLC rows");
    Check(ItemDb::ByRow(static_cast<int>(base + 500)) == nullptr, "unbuilt DLC row 500 is still null before refresh or on-demand bind");
    // On-demand single-row bind resolves a lazily-built DLC row immediately.
    const Item* bound500 = ItemDb::BindLiveRow(static_cast<int>(base + 500), dlc[500]->stringKey.c_str());
    Check(bound500 == dlc[500] && ItemDb::ByRow(static_cast<int>(base + 500)) == dlc[500] &&
          ItemDb::GameRow(*dlc[500]) == static_cast<int>(base + 500),
          "BindLiveRow resolves a lazily-built DLC row on demand without full rescan");
    // Subsequent monotonic full probe merges all 1,311 DLC rows without dropping earlier bindings.
    for (const Item* it : dlc) keys.push_back(it->stringKey);
    const ItemDb::LiveRows lr = ItemDb::SetLiveRows(keys);
    Check(lr.readable == 8383 && lr.sameRow == 7072 && lr.byKey == 1311 && lr.unknown == 0 && lr.added > 0,
          "monotonic SetLiveRows refresh maps every remaining DLC row by key");
    // A smaller/stale probe must never invalidate already-resolved DLC rows.
    const ItemDb::LiveRows lrStale = ItemDb::SetLiveRows(partialKeys);
    Check(lrStale.added == 0, "stale smaller SetLiveRows probe adds nothing and does not regress live rows");
    bool all = true;
    for (size_t i = 0; i < dlc.size(); ++i)
    {
        const int row = static_cast<int>(base + i);
        if (ItemDb::ByRow(row) != dlc[i] || ItemDb::GameRow(*dlc[i]) != row) all = false;
    }
    Check(all, "every DLC item is named by its live row, and its live row is what gets sent back");
    Check(hidden && ItemDb::ByRow(5) == hidden && ItemDb::GameRow(*hidden) == 5, "an unreadable row keeps the shipped mapping");
    Check(!ItemDb::IsRowLiveVerified(5) && !ItemDb::AllRowsLiveVerified(base + dlc.size()),
          "unreadable row 5 is marked shipped-fallback, not live-verified");

    // Stale shipped fallback must be overwritten when a real live key arrives,
    // while a subsequent empty/stale probe must never regress that live-verified slot.
    const Item* alt = ItemDb::ByRow(6);
    Check(alt && alt != hidden, "row 6 provides a distinct item for stale-fallback overwrite check");
    {
        std::vector<std::string> overwriteKeys = keys;
        overwriteKeys[5] = alt->stringKey;
        overwriteKeys[6].clear(); // avoid duplicate key in row 6 so rowOf[alt] stays at 5
        const int snapsBefore = ItemDb::LiveSnapshotCount();
        const ItemDb::LiveRows lrOver = ItemDb::SetLiveRows(overwriteKeys);
        Check(lrOver.added > 0 && ItemDb::IsRowLiveVerified(5) && ItemDb::ByRow(5) == alt &&
              ItemDb::GameRow(*alt) == 5 && ItemDb::GameRow(*hidden) == -1 &&
              ItemDb::LiveSnapshotCount() == snapsBefore + 1,
              "SetLiveRows overwrites a shipped fallback when a real live key arrives");

        const int snapsAfterOver = ItemDb::LiveSnapshotCount();
        // Empty/stale probe on row 5 (with row 6 also empty) must not regress row 5 or allocate a snapshot.
        std::vector<std::string> emptyRow5 = keys;
        emptyRow5[6].clear();
        const ItemDb::LiveRows lrEmptyStale = ItemDb::SetLiveRows(emptyRow5);
        Check(lrEmptyStale.added == 0 && ItemDb::IsRowLiveVerified(5) && ItemDb::ByRow(5) == alt &&
              ItemDb::LiveSnapshotCount() == snapsAfterOver,
              "empty/stale probe never regresses a live-verified row and allocates no snapshot");

        // BindLiveRow must skip allocating a snapshot when row is already live-verified to the same key.
        const Item* sameBind = ItemDb::BindLiveRow(5, alt->stringKey.c_str());
        Check(sameBind == alt && ItemDb::LiveSnapshotCount() == snapsAfterOver,
              "BindLiveRow skips snapshot allocation when row is already live-verified to the same key");

        // Unknown live key supersedes an existing row cleanly (never stays stuck on stale item).
        std::vector<std::string> unknownKeys = keys;
        unknownKeys[5] = "DLC_Synthetic_Unknown_Item_PhaseA";
        const ItemDb::LiveRows lrUnk = ItemDb::SetLiveRows(unknownKeys);
        Check(lrUnk.unknown == 1 && ItemDb::IsRowLiveVerified(5) && ItemDb::ByRow(5) == nullptr,
              "unknown live key supersedes prior mapping instead of leaving stale fallback");

        // Restore row 5 and row 6 to their true live keys so every slot is live-verified and later tests see clean state.
        std::vector<std::string> restoredKeys = keys;
        restoredKeys[5] = hidden->stringKey;
        restoredKeys[6] = alt->stringKey;
        const ItemDb::LiveRows lrRestore = ItemDb::SetLiveRows(restoredKeys);
        Check(lrRestore.added > 0 && ItemDb::ByRow(5) == hidden && ItemDb::GameRow(*hidden) == 5 &&
              ItemDb::ByRow(6) == alt && ItemDb::GameRow(*alt) == 6 &&
              ItemDb::AllRowsLiveVerified(base + dlc.size()),
              "live refresh restores disagreed row and marks all slots live-verified");
    }

    const Item* copper = ItemDb::ByStringKey("Money_Copper");
    Check(copper && ItemDb::ByRow(copper->row) == copper && ItemDb::GameRow(*copper) == copper->row, "a base item keeps its row");
    Check(ItemDb::ByRow(static_cast<int>(base + dlc.size())) == nullptr, "a row past the table names nothing");
}

static bool WriteText(const std::wstring& path, const char* text)
{
    FILE* f = _wfopen(path.c_str(), L"wb");
    if (!f) return false;
    fputs(text, f);
    fclose(f);
    return true;
}

static void NotVeins()
{
    const std::wstring ini = Paths::File(L"CrimsonQoL.ini");
    Check(WriteText(ini,
        "[CrimsonQoL]\r\nConfigVersion=9\r\n\r\n"
        "[NotVeins]\r\n"
        "object/gimmick/mine/gimmick_mine_copperstone_place_01.prefab=1\r\n"
        "object/gimmick/mine/rock_b_0011.prefab=2\r\n"
        "object/gimmick/mine/rock_b_0012.prefab=0\r\n"), "the test ini is written");
    Settings::Load();
    const Config c = Settings::Snapshot();
    Check(!c.notVeins.count("object/gimmick/mine/gimmick_mine_copperstone_place_01.prefab"),
          "a =1 line from an older build is forgotten, so copper gets another break");
    Check(c.notVeins.count("object/gimmick/mine/rock_b_0011.prefab") == 1, "a =2 line is kept");
    Check(!c.notVeins.count("object/gimmick/mine/rock_b_0012.prefab"), "a =0 line is ignored");
    Check(!c.pauseAtHome, "PauseAtHome is off when the ini does not name it");
    Check(WriteText(ini, "[CrimsonQoL]\r\nConfigVersion=9\r\nPauseAtHome=1\r\n"), "the second test ini is written");
    Settings::Load();
    Check(Settings::Snapshot().pauseAtHome, "PauseAtHome=1 in the ini turns it on");
    Check(!Settings::Snapshot().pauseMounted, "PauseWhenMounted is off when the ini does not name it");
    Check(WriteText(ini, "[CrimsonQoL]\r\nConfigVersion=9\r\nPauseWhenMounted=1\r\n"), "the third test ini is written");
    Settings::Load();
    Check(Settings::Snapshot().pauseMounted, "PauseWhenMounted=1 in the ini turns it on");
    Check(!Settings::Snapshot().dropRefusedChests, "DropRefusedChests is off when the ini does not name it");
    Check(WriteText(ini, "[CrimsonQoL]\r\nConfigVersion=9\r\nDropRefusedChests=1\r\n"), "the DropRefusedChests test ini is written");
    Settings::Load();
    Check(Settings::Snapshot().dropRefusedChests, "DropRefusedChests=1 in the ini turns it on");
    Check(!Settings::Snapshot().dropRefused, "DropRefusedChests=1 leaves Drop refused loot from bodies off");
    Check(Settings::Snapshot().minFoodHealth == 0, "MinFoodHealth is 0 when the ini does not name it");
    Check(WriteText(ini, "[CrimsonQoL]\r\nConfigVersion=9\r\nMinFoodHealth=300\r\n"), "the MinFoodHealth test ini is written");
    Settings::Load();
    Check(Settings::Snapshot().minFoodHealth == 300, "MinFoodHealth=300 in the ini sets the floor");
    Check(WriteText(ini, "[CrimsonQoL]\r\nConfigVersion=9\r\nMinFoodHealth=-5\r\n"), "the negative MinFoodHealth test ini is written");
    Settings::Load();
    Check(Settings::Snapshot().minFoodHealth == 0, "a negative MinFoodHealth reads as off");
    Check(!Settings::Snapshot().hideItemLog, "HideItemLog is off when the ini does not name it");
    Check(WriteText(ini, "[CrimsonQoL]\r\nConfigVersion=9\r\nHideItemLog=1\r\n"), "the HideItemLog test ini is written");
    Settings::Load();
    Check(Settings::Snapshot().hideItemLog, "HideItemLog=1 in the ini turns it on");
    Check(WriteText(ini, "[CrimsonQoL]\r\nConfigVersion=9\r\n\r\n[Items]\r\nHideItemLog=1\r\n"), "the misplaced HideItemLog ini is written");
    Settings::Load();
    Check(!Settings::Snapshot().hideItemLog, "HideItemLog outside [CrimsonQoL] does nothing");
    Check(!Settings::Snapshot().skipCarriedGear, "SkipCarriedGear is off when the ini does not name it");
    Check(WriteText(ini, "[CrimsonQoL]\r\nConfigVersion=9\r\nSkipCarriedGear=1\r\n"), "the SkipCarriedGear test ini is written");
    Settings::Load();
    Check(Settings::Snapshot().skipCarriedGear, "SkipCarriedGear=1 in the ini turns it on");
    Check(!Settings::Snapshot().logFolder && !Settings::PeekLogFolder(), "LogFolder is off when the ini does not name it");
    Check(WriteText(ini, "[CrimsonQoL]\r\nConfigVersion=9\r\nLogFolder=1\r\n"), "the LogFolder test ini is written");
    Check(Settings::PeekLogFolder(), "the early peek reads LogFolder=1 before any load");
    Settings::Load();
    Check(Settings::Snapshot().logFolder, "LogFolder=1 in the ini turns it on");
    Check(WriteText(ini, "[CrimsonQoL]\r\nConfigVersion=9\r\n\r\n[Items]\r\nLogFolder=1\r\n"), "the misplaced LogFolder ini is written");
    Check(!Settings::PeekLogFolder(), "the early peek ignores LogFolder outside [CrimsonQoL], as Load does");

    // Legacy [MasterLooter] INI fallback & precedence tests
    Check(WriteText(ini,
        "[MasterLooter]\r\nConfigVersion=9\r\nPauseAtHome=1\r\nMinFoodHealth=250\r\n"
        "SkipCarriedGear=1\r\nLogFolder=1\r\n"), "the legacy-only [MasterLooter] ini is written");
    Check(Settings::PeekLogFolder(), "PeekLogFolder reads LogFolder=1 from legacy [MasterLooter]");
    Settings::Load();
    Check(Settings::Snapshot().pauseAtHome, "legacy-only [MasterLooter] loads PauseAtHome=1");
    Check(Settings::Snapshot().minFoodHealth == 250, "legacy-only [MasterLooter] loads MinFoodHealth=250");
    Check(Settings::Snapshot().skipCarriedGear, "legacy-only [MasterLooter] loads SkipCarriedGear=1");
    Check(Settings::Snapshot().logFolder, "legacy-only [MasterLooter] loads LogFolder=1");

    // Both sections present with [MasterLooter] AFTER [CrimsonQoL]: [CrimsonQoL] must win
    // on shared keys while legacy-only keys are still loaded.
    Check(WriteText(ini,
        "[CrimsonQoL]\r\nConfigVersion=9\r\nPauseAtHome=1\r\nMinFoodHealth=450\r\nLogFolder=1\r\n\r\n"
        "[MasterLooter]\r\nConfigVersion=9\r\nPauseAtHome=0\r\nMinFoodHealth=100\r\nLogFolder=0\r\n"
        "SkipCarriedGear=1\r\nHideItemLog=1\r\n"), "the mixed [CrimsonQoL]+[MasterLooter] ini is written");
    Check(Settings::PeekLogFolder(), "PeekLogFolder prefers [CrimsonQoL] over trailing [MasterLooter]");
    Settings::Load();
    Check(Settings::Snapshot().pauseAtHome, "[CrimsonQoL] PauseAtHome=1 beats trailing [MasterLooter] PauseAtHome=0");
    Check(Settings::Snapshot().minFoodHealth == 450, "[CrimsonQoL] MinFoodHealth=450 beats trailing [MasterLooter] 100");
    Check(Settings::Snapshot().logFolder, "[CrimsonQoL] LogFolder=1 beats trailing [MasterLooter] LogFolder=0");
    Check(Settings::Snapshot().skipCarriedGear, "legacy-only SkipCarriedGear=1 still loads alongside [CrimsonQoL]");
    Check(Settings::Snapshot().hideItemLog, "legacy-only HideItemLog=1 still loads alongside [CrimsonQoL]");

    // Saving migrates the file cleanly to [CrimsonQoL] with no [MasterLooter] duplicate.
    Settings::Claim();
    Settings::Save();
    {
        std::string saved;
        FILE* sf = _wfopen(ini.c_str(), L"rb");
        if (sf) { char buf[4096]; size_t n; while ((n = fread(buf, 1, sizeof buf, sf)) > 0) saved.append(buf, n); fclose(sf); }
        Check(saved.find("[CrimsonQoL]\n") != std::string::npos, "Save writes [CrimsonQoL] header");
        Check(saved.find("[MasterLooter]") == std::string::npos, "Save leaves no stale [MasterLooter] header");
        Check(saved.find("MinFoodHealth=450\n") != std::string::npos, "Save preserves [CrimsonQoL] MinFoodHealth=450");
    }

    DeleteFileW(ini.c_str());
}

static void ClassMultipliers()
{
    const std::wstring ini = Paths::File(L"CrimsonQoL.ini");
    Check(WriteText(ini, "[CrimsonQoL]\r\nConfigVersion=9\r\n"), "the multiplier-free ini is written");
    Settings::Load();
    Check(Settings::Snapshot().classMult.empty(), "no class is multiplied when the ini names none");
    Check(WriteText(ini,
        "[CrimsonQoL]\r\nConfigVersion=9\r\n\r\n"
        "[ClassMultipliers]\r\n"
        "ore=3\r\n"
        "stone=1\r\n"
        "jewel=50\r\n"
        "herb=0\r\n"), "the multiplier ini is written");
    Settings::Load();
    Config c = Settings::Snapshot();
    Check(c.classMult.count("ore") && c.classMult["ore"] == 3, "ore=3 loads as x3");
    Check(!c.classMult.count("stone"), "x1 is the same as off and is not kept");
    Check(c.classMult.count("jewel") && c.classMult["jewel"] == 10, "a multiplier above 10 is held at 10");
    Check(!c.classMult.count("herb"), "x0 is not a multiplier");

    // A preset is the whole config written out, so it shows what the ini
    // writer puts under [ClassMultipliers] and that the reader takes it back.
    Check(Settings::SavePreset("multtest"), "the preset is written");
    {
        std::lock_guard<std::recursive_mutex> lk(Settings::Mutex());
        Settings::Get().classMult.clear();
    }
    Check(Settings::LoadPreset("multtest"), "the preset loads back");
    c = Settings::Snapshot();
    Check(c.classMult.size() == 2 && c.classMult["ore"] == 3 && c.classMult["jewel"] == 10,
          "the multipliers survive a write and a read");
    Settings::DeletePreset("multtest");
    DeleteFileW(ini.c_str());
}

// LlexX, posts tab, 15 November 2026: the mod gathered a Greymane Dwelling
// Tent whatever the filter said. The node table has no row for the prefab, so
// the item table's placed_prefab column is what names it. Game 1.0.0.3840
// cleared the housing-only flag on nine DLC pieces, the Oak Barrel Stool,
// Captain's Bed of Dignity and three Ancient Runic Stone Sconces among them,
// so 572 became 563.
static void PlacedHousing()
{
    const Config cfg;
    Check(ItemDb::PlacedCount() == 563, "every housing-only item names the prefab it is placed as");
    const Item* tent = ItemDb::ByPlacedPrefab("gimmick_tent_graymane_01");
    Check(tent && tent->stringKey == "tent_graymane_01", "gimmick_tent_graymane_01 is the Greymane Dwelling Tent");
    if (tent)
    {
        Check(tent->HasTag("furniture"), "the tent answers to the Furniture switch");
        Check(Prot(Rules::Decide(*tent, cfg)), "the tent is protected as housing-only by default");
        Config item = cfg; item.itemRule[tent->key] = 1;
        Check(Rules::Decide(*tent, item).loot, "an item Always on the tent still takes it");
    }
    Check(!ItemDb::ByPlacedPrefab("gimmick_tent_bandit_01"), "a bandit camp tent places no item");
    Check(!ItemDb::ByPlacedPrefab(""), "an empty prefab names nothing");
}

static void ChecklistAndPins(const std::wstring& appdata)
{
    const std::wstring ccDir = appdata + L"\\CrimsonQoL";
    CreateDirectoryW(ccDir.c_str(), nullptr);
    DeleteFileW((ccDir + L"\\CrimsonQoL.checklist.tsv").c_str());
    DeleteFileW((ccDir + L"\\CrimsonQoL.pins.tsv").c_str());

    const auto& all = ItemDb::All();
    Check(all.size() >= 3, "ItemDb has items for checklist tests");
    if (all.size() < 3) return;

    const Item& itemA = all[0];
    const Item& itemB = all[1];
    const Item& itemC = all[2];

    // Write a mock CrimsonQoL.owned.tsv to test first-run import.
    {
        FILE* f = _wfopen((ccDir + L"\\CrimsonQoL.owned.tsv").c_str(), L"wb");
        Check(f != nullptr, "create mock CrimsonQoL.owned.tsv");
        if (f)
        {
            fprintf(f, "# CrimsonQoL owned\n");
            fprintf(f, "%u\t1\t-1\t1700000000\n", itemA.key);
            fprintf(f, "%u\t0\t1\t0\n", itemB.key);
            fclose(f);
        }
    }

    Checklist::Load();
    Check(Checklist::ImportedLastCount() == 2, "auto-imported 2 marks from CrimsonQoL");
    Check(Checklist::IsOwned(itemA.key), "imported seen item reads owned");
    Check(Checklist::IsOwned(itemB.key), "imported manual=1 item reads owned");
    Check(Checklist::IsMissing(itemC.key), "unseen item reads missing");

    // Observe inventory row for itemC and check automatic acquisition.
    const uint16_t rowC = static_cast<uint16_t>(itemC.row);
    Checklist::ObserveInventoryRows(&rowC, 1);
    Check(Checklist::IsOwned(itemC.key), "ObserveInventoryRows marks item owned");
    Check(Checklist::StateOf(itemC.key).seen, "ObserveInventoryRows sets seen flag");
    Check(Checklist::ConsumeDiscoveries().empty(), "initial bag scan does not fire discovery toast");

    if (all.size() >= 4)
    {
        const Item& itemD = all[3];
        const uint16_t rowD = static_cast<uint16_t>(itemD.row);
        Checklist::ObserveInventoryRows(&rowD, 1);
        const auto disc = Checklist::ConsumeDiscoveries();
        Check(disc.size() == 1 && disc[0] == itemD.key, "subsequent new bag item queues discovery toast");
    }

    // Tri-state manual cycle on itemC (-1 -> 1 -> 0 -> -1).
    Checklist::CycleManual(itemC.key);
    Check(Checklist::StateOf(itemC.key).manual == 1 && Checklist::IsOwned(itemC.key), "CycleManual auto -> manual owned");
    Checklist::CycleManual(itemC.key);
    Check(Checklist::StateOf(itemC.key).manual == 0 && Checklist::IsMissing(itemC.key), "CycleManual manual owned -> manual missing");
    Checklist::CycleManual(itemC.key);
    Check(Checklist::StateOf(itemC.key).manual == -1 && Checklist::IsOwned(itemC.key), "CycleManual manual missing -> auto");

    Checklist::SetTrackedKey(itemA.key);
    Check(Checklist::Save(true), "Checklist::Save succeeds");

    Checklist::Load();
    Check(Checklist::IsOwned(itemA.key) && Checklist::IsOwned(itemC.key), "Checklist::Load restores persisted ownership");
    Check(Checklist::TrackedKey() == itemA.key, "Checklist::Load restores tracked key");

    const uint64_t vBefore = Checklist::Version();
    const auto& catalog = Checklist::Catalog();
    int hiddenDev = 0;
    for (const Item& it : ItemDb::All())
        if (Checklist::IsHiddenDevItem(it)) ++hiddenDev;
    Check(static_cast<int>(catalog.size()) == ItemDb::Count() - hiddenDev,
          "Checklist::Catalog excludes confirmed dev/QA/cut placeholders from player totals");
    const ChecklistStats st = Checklist::ComputeStats();
    Check(st.total == static_cast<int>(catalog.size()) && st.owned >= 3, "Checklist stats report visible catalog totals");
    Check(static_cast<int>(ChecklistCat::Count) == 10, "Checklist defines all 10 collections");
    Check(Checklist::SubCategoryCount(ChecklistCat::Gear) == 5,
          "Gear defines Armor, Weapons, Shields, Accessories, Damaged");
    Check(std::strcmp(Checklist::SubCategoryName(ChecklistCat::Gear, 4), "Damaged") == 0,
          "Gear subcategory 4 is Damaged");
    if (const Item* dmgArmor = ItemDb::Find(2112018))
        Check(Checklist::CategoryOf(*dmgArmor) == ChecklistCat::Gear &&
              Checklist::SubCategoryOf(*dmgArmor) == 4,
              "damaged-gear armor routes to Damaged subcategory");
    if (const Item* dmgAcc = ItemDb::Find(1006835))
        Check(Checklist::CategoryOf(*dmgAcc) == ChecklistCat::Gear &&
              Checklist::SubCategoryOf(*dmgAcc) == 4,
              "damaged-gear accessory routes to Damaged subcategory");
    int subTot[8] = {}, subOwn[8] = {};
    Checklist::ComputeSubStats(ChecklistCat::Gear, subTot, subOwn);
    int gearSum = 0;
    for (int i = 0; i < Checklist::SubCategoryCount(ChecklistCat::Gear); ++i) gearSum += subTot[i];
    Check(gearSum == st.catTotal[static_cast<int>(ChecklistCat::Gear)], "Gear subcategories sum to Gear total");
    Check(subTot[4] > 0, "Damaged subcategory holds damaged-gear items");
    Check(!Checklist::RecentHistory(10).empty(), "RecentHistory returns owned items");

    // Cache invalidation check: SetManual must bump Version() and update ComputeStats() immediately.
    Checklist::SetManual(itemC.key, 0);
    Check(Checklist::Version() > vBefore, "SetManual bumps Checklist::Version");
    Check(Checklist::ComputeStats().owned == st.owned - 1, "ComputeStats reflects cache invalidation");
    Checklist::SetManual(itemC.key, 1);
    Check(Checklist::ComputeStats().owned == st.owned, "ComputeStats restores count after re-marking");
    Check(!Checklist::SourcesOf(2111089).empty() && !Checklist::SourcesOf(2111024).empty(),
          "Checklist::SourcesOf loads real item obtainment sources");
    Check(Checklist::PtBrName(1) == "Cobre" && !Checklist::PtBrDesc(1).empty(),
          "Checklist::PtBrName and PtBrDesc load official crimsondesert.gg PT-BR data");
    Check(Checklist::QuestPtBrName("Ashen Steps") == "Passos cinzentos" &&
          Checklist::QuestPtBrName("Where the Wind Guides You") == "Para onde o vento guia",
          "Checklist::QuestPtBrName translates official PT-BR quest names");
    Check(Checklist::TranslateQuestListPtBr("Ashen Steps - Where the Wind Guides You") ==
          "Passos cinzentos - Para onde o vento guia",
          "Checklist::TranslateQuestListPtBr translates quest group and sub-quest names");
    Check(Checklist::TranslateQuestListPtBr("Chama do Wyvern - Balthazar, the Wyvernflame") ==
          "Chama do Wyvern - Balthazar, o l\xC3\xAD" "der das Chamas do Wyvern",
          "Checklist::TranslateQuestListPtBr preserves commas inside quest titles");
    Check(Checklist::TranslateQuestListPtBr("Unknown Group - Unknown Quest") ==
          "Unknown Group - Unknown Quest",
          "Checklist::TranslateQuestListPtBr falls back to English when missing");
    Check(!Checklist::SourcesOf(53).empty() && Checklist::SourcesOf(53).find("Craft:") != std::string::npos,
          "Checklist::SourcesOf includes canonical English obtainment details");
    const size_t posShop53 = Checklist::SourcesOf(53).find("Shop:");
    const size_t posCraft53 = Checklist::SourcesOf(53).find("Craft:");
    Check(posShop53 != std::string::npos && posCraft53 != std::string::npos,
          "SourcesOf includes direct and crafting acquisition methods");
    Check(Checklist::SubCategoryCount(ChecklistCat::MountsPets) == 4,
          "MountsPets defines Mounts, Pets, Equipment, Feed");
    Check(Checklist::SubCategoryCount(ChecklistCat::Abyss) == 5,
          "Abyss defines Artifacts, Sealed, Relics, Abyss Islands, Deep Abyss");
    Check(std::strcmp(Checklist::SubCategoryName(ChecklistCat::Abyss, 3), "Abyss Islands") == 0 &&
          std::strcmp(Checklist::SubCategoryName(ChecklistCat::Abyss, 4), "Deep Abyss") == 0,
          "Abyss subcategory names for Option B split");
    {
        const auto& als = Checklist::AbyssLocations();
        int t0 = 0, t1 = 0, withCoords = 0;
        bool allValid = true;
        bool allCoordsInAbyss = true;
        bool has52002 = false, has52004 = false, has52316 = false;
        float x52002 = 0.0f, y52002 = 0.0f, z52002 = 0.0f;
        float x52004 = 0.0f, y52004 = 0.0f, z52004 = 0.0f;
        bool missing52305 = false, missing52310 = false, missing52311 = false;
        std::unordered_set<uint32_t> seenKeys;
        for (const auto& al : als)
        {
            if (al.tier == 0) ++t0;
            else if (al.tier == 1) ++t1;
            else allValid = false;
            if (al.hasCoord)
            {
                ++withCoords;
                if (al.y <= 1500.0f) allCoordsInAbyss = false;
            }
            if (al.regionId == 52002)
            {
                has52002 = (al.tier == 0 && al.hasCoord);
                x52002 = al.x; y52002 = al.y; z52002 = al.z;
            }
            if (al.regionId == 52004)
            {
                has52004 = (al.tier == 0 && al.knowledgeId == 1007026 && al.hasCoord && al.y > 1500.0f);
                x52004 = al.x; y52004 = al.y; z52004 = al.z;
            }
            if (al.regionId == 52316) has52316 = (al.tier == 1 && al.hasCoord);
            if (al.regionId == 52305) missing52305 = !al.hasCoord;
            if (al.regionId == 52310) missing52310 = !al.hasCoord;
            if (al.regionId == 52311) missing52311 = !al.hasCoord;
            if ((al.synthKey & 0xFF000000u) != 0x85000000u || al.knowledgeId == 0 || !seenKeys.insert(al.synthKey).second)
                allValid = false;
        }
        // Keep 49 entries (40 islands + 9 deep): the 8 orphaned Knowledge_AbyssRuins_AbyssIsland_*
        // keys (1001172, 1001173, 1001174, 1001193, 1001194, 1001772, 1001934, 1001947) have no
        // regioninfo, factionnode, or dropsetinfo entry and are intentionally excluded.
        Check(allValid && als.size() == 49 && t0 == 40 && t1 == 9 && withCoords == 46,
              "Checklist::AbyssLocations loads 49 unique entries (40 islands, 9 deep, 46 with coords)");
        Check(allCoordsInAbyss,
              "Checklist::AbyssLocations all 46 coord entries are in Abyss layer (y > 1500)");
        Check(has52002 && has52316,
              "Checklist::AbyssLocations filled entries 52002 (Islands) and 52316 (Deep) have coords");
        Check(has52004,
              "Checklist::AbyssLocations includes dlc_01 52004 (Garden of Trials) with coord in Abyss layer");
        // 52004 (Node_Garden_of_Trials, 1001312) deliberately shares the entrance portal coord
        // (-10583.0, 1802.0, -3781.0) with 52002 (Node_Abyssone_0002, 1000004) in dlc_01 factionnode.
        Check(has52002 && has52004 &&
                  std::fabs(x52002 - (-10583.0f)) < 0.1f && std::fabs(y52002 - 1802.0f) < 0.1f && std::fabs(z52002 - (-3781.0f)) < 0.1f &&
                  std::fabs(x52004 - x52002) < 0.1f && std::fabs(y52004 - y52002) < 0.1f && std::fabs(z52004 - z52002) < 0.1f,
              "Checklist::AbyssLocations 52004 deliberately shares (-10583, 1802, -3781) entrance portal with 52002");
        Check(missing52305 && missing52310 && missing52311,
              "Checklist::AbyssLocations keeps 52305, 52310, and 52311 without coords");

        int withNexus = 0, withTx = 0, withObjEn = 0, withObjPt = 0, withHintEn = 0, withHintPt = 0;
        bool cleanText = true;
        bool spot52001 = false, spot52004 = false, spot52079 = false, spot52312 = false, spot52301 = false, spot52316 = false;
        uint32_t synth52001 = 0;
        auto hasBadMarkup = [](const std::string& s) {
            if (s.find('\n') != std::string::npos || s.find('\r') != std::string::npos || s.find('\t') != std::string::npos)
                return true;
            std::string low = s;
            for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return low.find("<br") != std::string::npos;
        };
        for (const auto& al : als)
        {
            if (al.nexusKnowledgeId > 0) ++withNexus;
            if (al.txKnowledgeId > 0) ++withTx;
            if (!al.objectiveEn.empty()) ++withObjEn;
            if (!al.objectivePtBr.empty()) ++withObjPt;
            if (!al.hintEn.empty()) ++withHintEn;
            if (!al.hintPtBr.empty()) ++withHintPt;
            if (hasBadMarkup(al.objectiveEn) || hasBadMarkup(al.objectivePtBr) ||
                hasBadMarkup(al.hintEn) || hasBadMarkup(al.hintPtBr))
                cleanText = false;

            if (al.regionId == 52001)
            {
                synth52001 = al.synthKey;
                spot52001 = (al.nexusKnowledgeId == 1001155u && al.txKnowledgeId == 1003559u &&
                             !al.objectiveEn.empty() && !al.objectivePtBr.empty() &&
                             !al.hintEn.empty() && !al.hintPtBr.empty());
            }
            if (al.regionId == 52004)
            {
                spot52004 = (al.nexusKnowledgeId == 1007021u && al.txKnowledgeId == 0u &&
                             !al.objectiveEn.empty() && !al.objectivePtBr.empty() &&
                             !al.hintEn.empty() && !al.hintPtBr.empty());
            }
            if (al.regionId == 52079)
            {
                spot52079 = (al.nexusKnowledgeId == 1001195u && al.txKnowledgeId == 1001962u &&
                             al.hintPtBr.find("presente.Ele") == std::string::npos &&
                             al.hintPtBr.find("presente. Ele") != std::string::npos);
            }
            if (al.regionId == 52312)
            {
                spot52312 = (al.nexusKnowledgeId == 0u && al.txKnowledgeId == 0u &&
                             !al.objectiveEn.empty() && !al.objectivePtBr.empty() &&
                             !al.hintEn.empty() && !al.hintPtBr.empty());
            }
            if (al.regionId == 52301)
            {
                spot52301 = (al.nexusKnowledgeId == 0u && al.txKnowledgeId == 0u &&
                             al.objectiveEn.empty() && al.objectivePtBr.empty() &&
                             !al.hintEn.empty() && !al.hintPtBr.empty());
            }
            if (al.regionId == 52316)
            {
                spot52316 = (al.nexusKnowledgeId == 0u && al.txKnowledgeId == 0u &&
                             al.objectiveEn.empty() && al.objectivePtBr.empty() &&
                             !al.hintEn.empty() && !al.hintPtBr.empty());
            }
        }
        Check(withNexus == 40 && withTx == 39 && withObjEn == 44 && withObjPt == 44 && withHintEn == 49 && withHintPt == 49,
              "Checklist::AbyssLocations metadata counts match (40 nexus, 39 tx, 44 objectives, 49 hints)");
        Check(spot52001 && spot52004 && spot52079 && spot52312 && spot52301 && spot52316,
              "Checklist::AbyssLocations spot-checks pass for 52001, 52004, 52079, 52312, 52301, and 52316");
        Check(cleanText,
              "Checklist::AbyssLocations hints and objectives contain no <br, newline, or tab characters");

        // Runtime Nexus/Transmitter live status: learning nexus_kid/tx_kid sets flags without altering IsOwned(),
        // and ClearAbyssLiveState() resets state cleanly on save transitions.
        Checklist::ClearAbyssLiveState();
        const bool ownedBefore = (synth52001 != 0) && Checklist::IsOwned(synth52001);
        Check(!Checklist::IsAbyssNexusCompleted(1001155u) && !Checklist::IsAbyssTransmitterActive(1003559u),
              "Abyss live status starts cleared before SyncAbyssLiveKnowledge");
        const uint32_t liveKids[] = { 1001155u, 1003559u, 9999999u };
        Checklist::SyncAbyssLiveKnowledge(liveKids, 3);
        Check(Checklist::IsAbyssNexusCompleted(1001155u) && Checklist::IsAbyssTransmitterActive(1003559u) &&
              !Checklist::IsAbyssNexusCompleted(1007021u) && !Checklist::IsAbyssTransmitterActive(0u),
              "SyncAbyssLiveKnowledge marks learned Nexus and Transmitter flags accurately");
        Check(synth52001 != 0 && Checklist::IsOwned(synth52001) == ownedBefore,
              "SyncAbyssLiveKnowledge does not alter Collection IsOwned() for the Abyss node");
        Checklist::ClearAbyssLiveState();
        Check(!Checklist::IsAbyssNexusCompleted(1001155u) && !Checklist::IsAbyssTransmitterActive(1003559u),
              "ClearAbyssLiveState resets Nexus and Transmitter flags on save switch");
    }
    Check(Checklist::SubCategoryCount(ChecklistCat::Cooking) == 5,
          "Cooking defines Dishes, Drinks, Elixirs, Recipes, Dyes");
    int cookTot[8] = {}, cookOwn[8] = {};
    Checklist::ComputeSubStats(ChecklistCat::Cooking, cookTot, cookOwn);
    Check(cookTot[3] >= 100, "Food and potion recipes included in Cooking -> Cooking Recipes");
    Check(cookTot[4] == 60, "All 60 dyes included in Cooking -> Dyes");
    Check(Checklist::ItemSets().size() == 121, "Checklist::ItemSets loads all 121 armor sets");
    {
        bool foundOdeck = false, foundAzure = false;
        for (const auto& s : Checklist::ItemSets())
        {
            if (s.setKey == "m0001-00-orcumer-0002") foundOdeck = (s.effectPtBr == "Imunidade a zumbido");
            if (s.setKey == "phw-00-0218")          foundAzure = (s.effectPtBr == "Imunidade a zumbido");
        }
        Check(foundOdeck && foundAzure, "ItemSets backfill sets Daze Immunity for Odeck and Sunken Azuretide");
    }
    for (uint32_t dashKey = 1000000u; dashKey <= 1000004u; ++dashKey)
        Check(Checklist::PtBrDesc(dashKey).empty(), "itemptbr placeholder dash normalized to empty");
    Check(Checklist::Mounts().size() == 58, "Checklist::Mounts loads all 58 mounts");
    {
        int legCount = 0;
        for (const auto& m : Checklist::Mounts())
            if (Checklist::IsLegendaryMount(m)) ++legCount;
        Check(legCount == 12, "Checklist::IsLegendaryMount identifies all 12 legendary mounts");
        const Checklist::MountEntry* royler = Checklist::FindMount(2164292241u);
        const Checklist::MountEntry* rokade = Checklist::FindMount(2164292242u);
        const Checklist::MountEntry* camora = Checklist::FindMount(2164292243u);
        const Checklist::MountEntry* warthog = Checklist::FindMount(2165264776u);
        const Checklist::MountEntry* ibex = Checklist::FindMount(2165264779u);
        const Checklist::MountEntry* pinkRay = Checklist::FindMount(2165265394u);
        const Checklist::MountEntry* goldShark = Checklist::FindMount(2165265395u);
        const Checklist::MountEntry* pinkDolphin = Checklist::FindMount(2165265400u);
        const Checklist::MountEntry* brianto = Checklist::FindMount(2165262036u);
        Check(royler && Checklist::IsLegendaryMount(*royler), "Royler is a legendary mount");
        Check(rokade && Checklist::IsLegendaryMount(*rokade), "Rokade is a legendary mount");
        Check(camora && Checklist::IsLegendaryMount(*camora), "Camora is a legendary mount");
        Check(warthog && Checklist::IsLegendaryMount(*warthog), "Javali de Presa de Rocha is a legendary mount");
        Check(ibex && Checklist::IsLegendaryMount(*ibex), "Ibex Alpino da Geada is a legendary mount");
        Check(pinkRay && Checklist::IsLegendaryMount(*pinkRay), "Arraia-Manta Rosa is a legendary mount");
        Check(goldShark && Checklist::IsLegendaryMount(*goldShark), "Tubarao Dourado is a legendary mount");
        Check(pinkDolphin && Checklist::IsLegendaryMount(*pinkDolphin), "Golfinho-rosa is a legendary mount");
        Check(brianto && !Checklist::IsLegendaryMount(*brianto), "Brianto is a normal mount");
    }
    Check(Checklist::Pets().size() == 114, "Checklist::Pets loads all 114 ownable pets");
    if (const Item* wildRat = ItemDb::ByStringKey("Animal_Rat"))
        Check(Checklist::CategoryOf(*wildRat) != ChecklistCat::MountsPets, "Wild animals excluded from MountsPets");
    if (const auto* pet0 = Checklist::Pets().empty() ? nullptr : &Checklist::Pets().front())
        Check(!pet0->tipPtBr.empty(), "Pets include official PT-BR tips");
    if (const auto* brownDog = Checklist::FindPet(2182038448u))
        Check(!brownDog->favFoodPtBr.empty() && !brownDog->trustItemsPtBr.empty(), "Pets backfill Brown Dog food/trust from characterinfo");
    if (const auto* ashenCat = Checklist::FindPet(2182038415u))
        Check(!ashenCat->favFoodPtBr.empty() && !ashenCat->trustItemsPtBr.empty(), "Pets backfill Ashen Cat food/trust from characterinfo");
    Checklist::ItemCoord testCoord;
    Check(Checklist::CoordsOf(1, &testCoord) && testCoord.x < -100.0f && !testCoord.source.empty(),
          "Checklist::CoordsOf loads static world coordinates");

    // MapPins CRUD, dedup, follow, options, and persistence.
    MapPins::Load();
    const uint32_t p1 = MapPins::AddPin(100.0f, 10.0f, 200.0f, PinKind::Chest, 0, "Gold Chest", "Behind rock", 5.0f);
    Check(p1 != 0, "AddPin creates chest pin");
    const uint32_t dup = MapPins::AddPin(102.0f, 10.0f, 201.0f, PinKind::Chest, 0, "Gold Chest Dup", "", 5.0f);
    Check(dup == p1, "AddPin deduplicates within radius");
    const uint32_t p2 = MapPins::AddPin(150.0f, 12.0f, 260.0f, PinKind::Custom, itemC.key, "Campfire", "Spawn");
    Check(p2 != 0 && p2 != p1, "AddPin adds second distinct pin");

    MapPins::FollowPin(p2);
    RadarOptions ro = MapPins::GetOptions();
    ro.hudRange = 95.0f;
    ro.autoPinChests = false;
    ro.listStyle = 1;
    ro.noSpoilers = true;
    ro.toastCorner = 2;
    MapPins::SetOptions(ro);
    Check(MapPins::Save(true), "MapPins::Save succeeds");

    MapPins::Load();
    Check(MapPins::Snapshot().size() == 2, "MapPins::Load restores 2 pins");
    Check(MapPins::GetOptions().followedPin == p2, "MapPins::Load restores followedPin");
    Check(MapPins::GetOptions().hudRange == 95.0f && !MapPins::GetOptions().autoPinChests, "MapPins::Load restores radar options");
    Check(MapPins::GetOptions().listStyle == 1 && MapPins::GetOptions().noSpoilers && MapPins::GetOptions().toastCorner == 2,
          "MapPins::Load restores CrimsonQoL companion UI options");

    MapPins::ClearAutoPins();
    Check(MapPins::Snapshot().size() == 1, "ClearAutoPins removes non-custom pins");
    Check(MapPins::RemovePin(p2) && MapPins::Snapshot().empty(), "RemovePin deletes remaining pin");
}

static void TransformSyncWorld()
{
    using namespace ml;
    uint8_t buf[0x48] = {};
    auto putF = [&](size_t off, float v) { std::memcpy(buf + off, &v, 4); };
    auto putI16 = [&](size_t off, int16_t v) { std::memcpy(buf + off, &v, 2); };

    // Case 1: Demeniss player at (-1056.0, 652.8, -2387.8) + parentSectorX=-8 (-8000m) => (-9056.0, 652.8, -2387.8)
    putF(0x00, -1056.0f); putF(0x04, 652.8f); putF(0x08, -2387.8f);
    putI16(0x0C, 0); putI16(0x0E, 0);
    putF(0x1C, 1.0f); putF(0x20, 1.0f); putF(0x24, 1.0f);
    putF(0x28, 0.0f); putF(0x2C, 0.0f); putF(0x30, 0.0f); putF(0x34, 1.0f);
    putF(0x38, 0.0f); putF(0x3C, 0.0f); putF(0x40, 0.0f);
    putI16(0x44, -8); putI16(0x46, 0);

    game::Vec3 wp{};
    Check(game::TransformSyncWorldPosFromBytes(buf, &wp), "TransformSyncWorldPosFromBytes parses Demeniss sector block");
    Check(std::fabs(wp.x - (-9056.0f)) < 0.05f && std::fabs(wp.y - 652.8f) < 0.05f && std::fabs(wp.z - (-2387.8f)) < 0.05f,
          "TransformSyncWorldPosFromBytes resolves exact global (-9056, 652.8, -2387.8)");

    // Case 2: Non-identity 90-degree Y rotation + sector offsets on both local and parent
    std::memset(buf, 0, sizeof buf);
    putF(0x00, 10.0f); putF(0x04, 5.0f); putF(0x08, 0.0f);
    putI16(0x0C, 1); putI16(0x0E, 0); // local = (1010, 5, 0)
    putF(0x1C, 1.0f); putF(0x20, 1.0f); putF(0x24, 1.0f);
    const float s = 0.70710678f; // +90 deg around +Y => (1010, 5, 0) -> (0, 5, -1010)
    putF(0x28, 0.0f); putF(0x2C, s); putF(0x30, 0.0f); putF(0x34, s);
    putF(0x38, -50.0f); putF(0x3C, 100.0f); putF(0x40, -20.0f);
    putI16(0x44, -9); putI16(0x46, -2); // parent = (-9050, 100, -2020) => world = (-9050, 105, -3030)
    Check(game::TransformSyncWorldPosFromBytes(buf, &wp), "TransformSyncWorldPosFromBytes handles rotated parent quat");
    Check(std::fabs(wp.x - (-9050.0f)) < 0.2f && std::fabs(wp.y - 105.0f) < 0.2f && std::fabs(wp.z - (-3030.0f)) < 0.2f,
          "TransformSyncWorldPosFromBytes matches rotated parent world coordinates");

    // Case 3: Zeroed buffer (uninitialized transform / invalid quat) must reject
    uint8_t zbuf[0x48] = {};
    Check(!game::TransformSyncWorldPosFromBytes(zbuf, &wp), "TransformSyncWorldPosFromBytes rejects zero quaternion block");

    // Case 4: Quaternion -> Yaw extraction (North=0, East=+pi/2, West=-pi/2, South=+-pi)
    float yaw = 999.0f;
    Check(game::QuaternionToYawRad(0.0f, 0.0f, 0.0f, 1.0f, &yaw) && std::fabs(yaw) < 1e-5f,
          "QuaternionToYawRad: identity quaternion faces North (0 rad)");
    Check(game::QuaternionToYawRad(0.0f, s, 0.0f, s, &yaw) && std::fabs(yaw - 1.5707963f) < 1e-4f,
          "QuaternionToYawRad: +90 deg Y rotation faces East (+pi/2 rad)");
    Check(game::QuaternionToYawRad(0.0f, -s, 0.0f, s, &yaw) && std::fabs(yaw + 1.5707963f) < 1e-4f,
          "QuaternionToYawRad: -90 deg Y rotation faces West (-pi/2 rad)");
    Check(game::QuaternionToYawRad(0.0f, 1.0f, 0.0f, 0.0f, &yaw) && std::fabs(std::fabs(yaw) - 3.1415926f) < 1e-4f,
          "QuaternionToYawRad: 180 deg Y rotation faces South (+-pi rad)");
    // Unnormalized within [0.25, 2.25] norm^2 still normalizes cleanly
    Check(game::QuaternionToYawRad(0.0f, s * 1.2f, 0.0f, s * 1.2f, &yaw) && std::fabs(yaw - 1.5707963f) < 1e-4f,
          "QuaternionToYawRad: normalizes slightly scaled quaternion");
    Check(!game::QuaternionToYawRad(0.0f, 0.0f, 0.0f, 0.0f, &yaw),
          "QuaternionToYawRad: rejects zero quaternion");
    // Combined TransformSyncWorldPosFromBytes position + Yaw extraction (using Case 2 buf)
    yaw = 0.0f;
    Check(game::TransformSyncWorldPosFromBytes(buf, &wp, &yaw) && std::fabs(yaw - 1.5707963f) < 1e-4f,
          "TransformSyncWorldPosFromBytes extracts Yaw alongside world position");

    // Case 5: Full 0x58-byte Transform block (local quat at +0x00 + TransformSync at +0x10)
    uint8_t buf58[0x58] = {};
    auto putF58 = [&](size_t off, float v) { std::memcpy(buf58 + off, &v, 4); };
    std::memcpy(buf58 + 0x10, buf, 0x48); // parent quat = +90 deg Y
    putF58(0x00, 0.0f); putF58(0x04, s); putF58(0x08, 0.0f); putF58(0x0C, s); // local = +90 deg Y => total 180 deg
    yaw = 0.0f;
    Check(game::TransformSyncWorldPosAndYawFromBytes(buf58, &wp, &yaw) && std::fabs(std::fabs(yaw) - 3.1415926f) < 1e-4f,
          "TransformSyncWorldPosAndYawFromBytes composes parent * local (+90 + +90 = +-pi)");
    putF58(0x00, 0.0f); putF58(0x04, -s); putF58(0x08, 0.0f); putF58(0x0C, s); // local = -90 deg Y => total 0 deg
    yaw = 99.0f;
    Check(game::TransformSyncWorldPosAndYawFromBytes(buf58, &wp, &yaw) && std::fabs(yaw) < 1e-4f,
          "TransformSyncWorldPosAndYawFromBytes composes parent * local (+90 + -90 = 0)");

    // Case 6: CameraVecToYawRad & RelativeBearingRad (12h=0, 3h=+pi/2, 9h=-pi/2, 6h=+-pi)
    float camYaw = 999.0f;
    Check(game::CameraVecToYawRad(0.0f, 1.0f, &camYaw) && std::fabs(camYaw) < 1e-5f,
          "CameraVecToYawRad: +Z forward yields 0 rad (North)");
    Check(game::CameraVecToYawRad(1.0f, 0.0f, &camYaw) && std::fabs(camYaw - 1.5707963f) < 1e-4f,
          "CameraVecToYawRad: +X forward yields +pi/2 rad (East)");
    Check(game::CameraVecToYawRad(-1.0f, 0.0f, &camYaw) && std::fabs(camYaw + 1.5707963f) < 1e-4f,
          "CameraVecToYawRad: -X forward yields -pi/2 rad (West)");
    Check(game::CameraVecToYawRad(0.0f, -1.0f, &camYaw) && std::fabs(std::fabs(camYaw) - 3.1415926f) < 1e-4f,
          "CameraVecToYawRad: -Z forward yields +-pi rad (South)");
    Check(!game::CameraVecToYawRad(0.0f, 0.0f, &camYaw),
          "CameraVecToYawRad: rejects zero direction vector");

    Check(std::fabs(game::RelativeBearingRad(0.0f, 0.0f, 0.0f, 100.0f, 0.0f)) < 1e-4f,
          "RelativeBearingRad: North target while facing North -> 0 (12h)");
    Check(std::fabs(game::RelativeBearingRad(0.0f, 0.0f, 100.0f, 0.0f, 0.0f) - 1.5707963f) < 1e-4f,
          "RelativeBearingRad: East target while facing North -> +pi/2 (3h)");
    Check(std::fabs(game::RelativeBearingRad(0.0f, 0.0f, 100.0f, 0.0f, 1.5707963f)) < 1e-4f,
          "RelativeBearingRad: East target while facing East -> 0 (12h)");
    Check(std::fabs(game::RelativeBearingRad(0.0f, 0.0f, 0.0f, 100.0f, 1.5707963f) + 1.5707963f) < 1e-4f,
          "RelativeBearingRad: North target while facing East -> -pi/2 (9h)");
    Check(std::fabs(std::fabs(game::RelativeBearingRad(0.0f, 0.0f, 0.0f, 100.0f, 3.1415926f)) - 3.1415926f) < 1e-4f,
          "RelativeBearingRad: North target while facing South -> +-pi (6h)");
    // Wrap-around across +-pi boundary: camera at -170 deg, target at +170 deg => -20 deg left
    const float degToRad = 0.017453292519943295f;
    const float target170 = 170.0f * degToRad;
    const float camMinus170 = -170.0f * degToRad;
    const float relWrap = game::RelativeBearingRad(0.0f, 0.0f, std::sin(target170) * 50.0f, std::cos(target170) * 50.0f, camMinus170);
    Check(std::fabs(relWrap - (-20.0f * degToRad)) < 1e-4f,
          "RelativeBearingRad: wraps smoothly across +-pi boundary (-170 cam to +170 target = -20 deg)");
}

static void SessionGatingTests()
{
    loot::Status ok{};
    ok.started = true;
    ok.resolved = true;
    ok.actorManager = true;
    ok.playerFound = true;
    ok.routeKnown = true;
    ok.inventoryReady = true;
    ok.hasPos = true;
    ok.playerX = 1234.5f;
    ok.playerY = 100.0f;
    ok.playerZ = -567.25f;
    ok.lastWorldPosAtMs = 10000;

    Check(loot::HasValidWorldCoords(ok), "HasValidWorldCoords: accepts finite non-zero X/Z");
    Check(loot::IsPlayableSessionActive(ok, true, true, 10200),
          "IsPlayableSessionActive: allows active gameplay session with fresh heartbeat");
    Check(loot::IsPlayableSessionActive(ok, true, true, 10500),
          "IsPlayableSessionActive: allows boundary 500ms heartbeat");
    Check(!loot::IsPlayableSessionActive(ok, true, true, 10501),
          "IsPlayableSessionActive: blocks stale >500ms heartbeat (loading/menu transition)");
    Check(!loot::IsPlayableSessionActive(ok, false, true, 10100),
          "IsPlayableSessionActive: blocks before dataReady");
    Check(!loot::IsPlayableSessionActive(ok, true, false, 10100),
          "IsPlayableSessionActive: blocks when checklist catalog not loaded");

    // Wraparound across GetTickCount() 32-bit rollover
    loot::Status wrap = ok;
    wrap.lastWorldPosAtMs = 0xFFFFFF00u;
    Check(loot::IsPlayableSessionActive(wrap, true, true, 100u),
          "IsPlayableSessionActive: handles 32-bit GetTickCount wraparound cleanly");

    // Portal / character select room at (0, 1000, 0)
    loot::Status portal = ok;
    portal.playerX = 0.0f;
    portal.playerY = 1000.0f;
    portal.playerZ = 0.0f;
    Check(!loot::HasValidWorldCoords(portal),
          "HasValidWorldCoords: rejects (0, 1000, 0) portal/char-select coordinates");
    Check(!loot::IsPlayableSessionActive(portal, true, true, 10100),
          "IsPlayableSessionActive: blocks (0, 1000, 0) portal/char-select coordinates");

    // Main menu / unloaded world
    loot::Status mainMenu = ok;
    mainMenu.actorManager = false;
    mainMenu.playerFound = false;
    Check(!loot::IsPlayableSessionActive(mainMenu, true, true, 10100),
          "IsPlayableSessionActive: blocks main menu when actorManager/playerFound are false");

    // Missing inventory initialization or route
    loot::Status noInv = ok;
    noInv.inventoryReady = false;
    Check(!loot::IsPlayableSessionActive(noInv, true, true, 10100),
          "IsPlayableSessionActive: blocks when inventory/session is not initialized");
    loot::Status noRoute = ok;
    noRoute.routeKnown = false;
    Check(!loot::IsPlayableSessionActive(noRoute, true, true, 10100),
          "IsPlayableSessionActive: blocks when player route is not known");
}

static void Phase2BRadarAndChests(const std::wstring& appdata)
{
    const std::wstring ccDir = appdata + L"\\CrimsonQoL";
    CreateDirectoryW(ccDir.c_str(), nullptr);
    DeleteFileW((ccDir + L"\\CrimsonQoL.opened_chests.tsv").c_str());

    // 1) OpenedChests persistence, deduplication, elevation separation, unmark, and clear
    OpenedChests::Load();
    Check(OpenedChests::Count() == 0, "OpenedChests starts empty when file is missing");
    const uint64_t ov0 = OpenedChests::Version();
    Check(OpenedChests::MarkOpened(100.0f, 50.0f, 200.0f, 1, "Gold Chest", 4.5f),
          "OpenedChests::MarkOpened records new chest coordinate");
    Check(OpenedChests::Version() > ov0, "OpenedChests::MarkOpened bumps Version");
    Check(!OpenedChests::MarkOpened(101.5f, 50.2f, 201.0f, 1, "Gold Chest Dup", 4.5f),
          "OpenedChests::MarkOpened deduplicates nearby chest within radius");
    Check(OpenedChests::MarkOpened(100.0f, 65.0f, 200.0f, 1, "Upper Floor Chest", 4.5f),
          "OpenedChests::MarkOpened keeps chests separated vertically (>6m)");
    Check(OpenedChests::IsOpened(101.0f, 50.0f, 201.0f, 4.5f),
          "OpenedChests::IsOpened detects matching coordinate");
    Check(!OpenedChests::IsOpened(130.0f, 50.0f, 200.0f, 4.5f),
          "OpenedChests::IsOpened returns false for distant coordinate");
    Check(OpenedChests::Save(true), "OpenedChests::Save writes TSV");

    OpenedChests::Load();
    Check(OpenedChests::Count() == 2, "OpenedChests::Load restores 2 persisted chest coordinates");
    Check(OpenedChests::IsOpened(100.5f, 50.0f, 200.5f, 4.5f),
          "OpenedChests::Load preserves exact chest coordinates");
    Check(OpenedChests::UnmarkNearest(100.0f, 65.0f, 200.0f, 5.0f) && OpenedChests::Count() == 1,
          "OpenedChests::UnmarkNearest removes targeted chest");

    // 2) Spatial RadarCache quantized cell caching, Checklist::Version() & OpenedChests::Version() invalidation
    RadarCache::SpatialIndex idx;
    const auto& all = ItemDb::All();
    Check(all.size() >= 3, "ItemDb ready for RadarCache tests");
    if (all.size() < 3) return;
    const uint32_t kNearItem = all[0].key;
    const uint32_t kChestItem = all[1].key;
    const uint32_t kFarItem = all[2].key;

    std::vector<Checklist::CoordEntry> coords = {
        { kNearItem,  "Mundo", 15.0f, 10.0f, 20.0f },   // cell (0, 0)
        { kChestItem, "Bau",   100.0f, 50.0f, 200.0f }, // cell (2, 4) — matches opened chest above!
        { kFarItem,   "Mundo", 420.0f, 10.0f, 420.0f }, // cell (8, 8)
    };
    idx.RebuildFromCoords(coords);
    Check(idx.Stats().indexedNodes == 3 && idx.Stats().cellCount == 3,
          "RadarCache indexes coordinates into quantized 50m cells");

    std::unordered_set<uint32_t> ownedSet;
    auto ownedFn = [&](uint32_t k) { return ownedSet.count(k) != 0; };
    auto openedFn = [&](float x, float y, float z) { return OpenedChests::IsOpened(x, y, z); };
    uint64_t mockChkVer = 1;

    RadarCache::StaticQuery q{};
    q.px = 10.0f; q.pz = 10.0f; q.radius = 55.0f; // inside cell (0, 0)
    const auto& res1 = idx.QueryStatic(q, mockChkVer, OpenedChests::Version(), ownedFn, openedFn);
    Check(res1.size() == 1 && res1[0].key == kNearItem,
          "RadarCache::QueryStatic returns only local cell neighborhood");
    Check(idx.Stats().cellQueryRebuilds == 1 && idx.Stats().cacheHits == 0,
          "RadarCache initial query performs 1 cell rebuild");

    // Move within the same 50m cell (0, 0) -> MUST be a cache hit (0 extra rebuilds)
    q.px = 42.0f; q.pz = 44.0f;
    const auto& res2 = idx.QueryStatic(q, mockChkVer, OpenedChests::Version(), ownedFn, openedFn);
    Check(res2.size() == 1 && idx.Stats().cellQueryRebuilds == 1 && idx.Stats().cacheHits == 1,
          "RadarCache moving within same 50m cell hits cache with zero rebuild");

    // Mark item owned & bump Checklist::Version() -> cache invalidates and hides owned item
    ownedSet.insert(kNearItem);
    ++mockChkVer;
    const auto& res3 = idx.QueryStatic(q, mockChkVer, OpenedChests::Version(), ownedFn, openedFn);
    Check(res3.empty() && idx.Stats().cellQueryRebuilds == 2,
          "RadarCache invalidates on Checklist::Version() bump and hides owned items");

    // Query near chest cell (2, 4): opened chest is hidden while OpenedChests marks it,
    // and reappears immediately when OpenedChests::ClearAll() bumps OpenedChests::Version().
    q.px = 105.0f; q.pz = 205.0f;
    const auto& resChestHidden = idx.QueryStatic(q, mockChkVer, OpenedChests::Version(), ownedFn, openedFn);
    Check(resChestHidden.empty(), "RadarCache hides opened chest at persisted coordinate");
    OpenedChests::ClearAll();
    const auto& resChestShown = idx.QueryStatic(q, mockChkVer, OpenedChests::Version(), ownedFn, openedFn);
    Check(resChestShown.size() == 1 && resChestShown[0].key == kChestItem && resChestShown[0].isChest,
          "RadarCache invalidates on OpenedChests::Version() bump when chest is cleared");

    // 3) Combined Snapshot: Static + Live Nearby + User Pins + Active CraftRoute + Goal highlight
    ownedSet.clear();
    ++mockChkVer;
    RadarOptions ro{};
    ro.hudRange = 60.0f;
    ro.radarShowStatic = true;
    ro.mapItemCategoryMask = (1u << 10) - 1u;
    ro.mapRarityMask = 0x3Fu;

    RadarCache::LiveInput live[1]{};
    live[0].eid = 0xB0000001u;
    live[0].itemKey = 0;
    live[0].kind = PinKind::Resource;
    live[0].x = 25.0f; live[0].y = 10.0f; live[0].z = 18.0f;
    live[0].dist = 17.0f;
    live[0].isGoalNeed = true;
    live[0].name = "Live Ore Vein";

    MapPin customPin{};
    customPin.id = 77;
    customPin.x = 30.0f; customPin.y = 10.0f; customPin.z = 15.0f;
    customPin.kind = PinKind::Custom;
    std::snprintf(customPin.name, sizeof customPin.name, "Custom Marker");
    ro.followedPin = 77;

    RadarCache::RouteTargetInput route{};
    route.active = true;
    route.itemKey = kFarItem;
    route.x = 420.0f; route.y = 10.0f; route.z = 420.0f;
    route.label = "Auto-GPS Target";

    std::vector<RadarCache::RadarMarker> combined;
    idx.BuildCombinedSnapshot(true, 10.0f, 10.0f, 10.0f, ro, live, 1, { customPin }, route,
                              mockChkVer, OpenedChests::Version(), combined, ownedFn, openedFn,
                              [&](uint32_t k) { return k == kNearItem; });
    Check(combined.size() == 4, "Combined snapshot merges Static, Live, Pin, and CraftRoute target");
    bool hasRoute = false, hasGoalStatic = false, hasFollowed = false, hasLive = false;
    for (const auto& m : combined)
    {
        if (m.source == RadarCache::MarkerSource::RouteTarget && m.isRouteTarget) hasRoute = true;
        if (m.source == RadarCache::MarkerSource::StaticCoord && m.itemKey == kNearItem && m.isGoalNeed) hasGoalStatic = true;
        if (m.source == RadarCache::MarkerSource::UserPin && m.pinId == 77 && m.isFollowed) hasFollowed = true;
        if (m.source == RadarCache::MarkerSource::LiveNearby && m.isGoalNeed) hasLive = true;
    }
    Check(hasRoute && hasGoalStatic && hasFollowed && hasLive,
          "Combined snapshot preserves source kinds, goal flags, followed pin, and Auto-GPS target");

    // 3b) Searched/retired corpses & itemKey==0 non-lootable rows dropped; unsearched corpses & chests preserved
    {
        RadarCache::LiveInput corpseMix[6]{};
        // 0: searched/retired human corpse (itemKey=0, lootable=false) -> DROP
        corpseMix[0].eid = 0x1001; corpseMix[0].itemKey = 0; corpseMix[0].kind = PinKind::Custom;
        corpseMix[0].x = 12.0f; corpseMix[0].z = 12.0f; corpseMix[0].lootable = false;
        corpseMix[0].isCorpse = true; corpseMix[0].retired = true; corpseMix[0].name = "Searched Bandit";
        // 1: retired ambient entry with itemKey=0 -> DROP
        corpseMix[1].eid = 0x1002; corpseMix[1].itemKey = 0; corpseMix[1].kind = PinKind::Custom;
        corpseMix[1].x = 13.0f; corpseMix[1].z = 12.0f; corpseMix[1].lootable = false;
        corpseMix[1].retired = true; corpseMix[1].name = "Retired Prop";
        // 2: searched beast carcass with catch itemKey!=0 -> DROP
        corpseMix[2].eid = 0x1003; corpseMix[2].itemKey = kNearItem; corpseMix[2].kind = PinKind::Custom;
        corpseMix[2].x = 14.0f; corpseMix[2].z = 12.0f; corpseMix[2].lootable = false;
        corpseMix[2].isCorpse = true; corpseMix[2].missing = true; corpseMix[2].name = "Searched Wolf";
        // 3: unsearched, still-lootable corpse -> KEEP
        corpseMix[3].eid = 0x1004; corpseMix[3].itemKey = 0; corpseMix[3].kind = PinKind::Custom;
        corpseMix[3].x = 15.0f; corpseMix[3].z = 12.0f; corpseMix[3].lootable = true;
        corpseMix[3].isCorpse = true; corpseMix[3].retired = false; corpseMix[3].name = "Fresh Corpse";
        // 4: unopened live chest -> KEEP
        corpseMix[4].eid = 0x1005; corpseMix[4].itemKey = 0; corpseMix[4].kind = PinKind::Chest;
        corpseMix[4].x = 16.0f; corpseMix[4].z = 12.0f; corpseMix[4].lootable = false;
        corpseMix[4].isChest = true; corpseMix[4].name = "Live Chest";
        // 5: unflagged non-lootable itemKey==0 corpse row (legacy caller) -> DROP
        corpseMix[5].eid = 0x1006; corpseMix[5].itemKey = 0; corpseMix[5].kind = PinKind::Custom;
        corpseMix[5].x = 17.0f; corpseMix[5].z = 12.0f; corpseMix[5].lootable = false;
        corpseMix[5].name = "Legacy Searched Corpse";

        std::vector<RadarCache::RadarMarker> filtered;
        RadarCache::RouteTargetInput noRoute{};
        idx.BuildCombinedSnapshot(true, 10.0f, 10.0f, 10.0f, ro, corpseMix, 6, { customPin }, noRoute,
                                  mockChkVer, OpenedChests::Version(), filtered, ownedFn, openedFn);
        bool sawSearched = false, sawFreshCorpse = false, sawLiveChest = false, sawPin = false;
        for (const auto& m : filtered)
        {
            if (std::strcmp(m.name, "Searched Bandit") == 0 ||
                std::strcmp(m.name, "Retired Prop") == 0 ||
                std::strcmp(m.name, "Searched Wolf") == 0 ||
                std::strcmp(m.name, "Legacy Searched Corpse") == 0)
                sawSearched = true;
            if (std::strcmp(m.name, "Fresh Corpse") == 0) sawFreshCorpse = true;
            if (std::strcmp(m.name, "Live Chest") == 0) sawLiveChest = true;
            if (m.source == RadarCache::MarkerSource::UserPin && m.pinId == 77) sawPin = true;
        }
        Check(!sawSearched, "RadarCache: drops searched/retired corpses and non-lootable itemKey==0 entries");
        Check(sawFreshCorpse && sawLiveChest && sawPin,
              "RadarCache: preserves unsearched lootable corpses, unopened chests, and followed pins");
    }

    // 4) Shared 50x50m SpatialIndex unification (HudCache == WorldMapCache == SharedCache) & FindNearestStatic
    Check(&RadarCache::HudCache() == &RadarCache::WorldMapCache() &&
          &RadarCache::HudCache() == &RadarCache::SharedCache(),
          "HudCache and WorldMapCache share a single SpatialIndex instance");
    {
        RadarCache::SpatialIndex& shared = RadarCache::HudCache();
        shared.RebuildFromCoords(coords);
        Check(RadarCache::WorldMapCache().Stats().indexedNodes == 3,
              "WorldMapCache sees nodes indexed through HudCache immediately");

        RadarCache::StaticQuery qHud{};
        qHud.px = 10.0f; qHud.pz = 10.0f; qHud.radius = 55.0f; qHud.acquireOnly = true;
        RadarCache::StaticQuery qMap{};
        qMap.px = 10.0f; qMap.pz = 10.0f; qMap.radius = 500.0f; qMap.acquireOnly = false;

        const uint64_t r0 = shared.Stats().cellQueryRebuilds;
        const auto& hud1 = RadarCache::HudCache().QueryStatic(qHud, mockChkVer, OpenedChests::Version(), ownedFn, openedFn);
        const auto& map1 = RadarCache::WorldMapCache().QueryStatic(qMap, mockChkVer, OpenedChests::Version(), ownedFn, openedFn);
        Check(hud1.size() == 1 && map1.size() == 2,
              "Shared SpatialIndex serves distinct HUD and WorldMap query scopes accurately");
        Check(shared.Stats().cellQueryRebuilds == r0 + 2,
              "Shared SpatialIndex built 2 distinct query cache slots");

        const uint64_t h0 = shared.Stats().cacheHits;
        RadarCache::HudCache().QueryStatic(qHud, mockChkVer, OpenedChests::Version(), ownedFn, openedFn);
        RadarCache::WorldMapCache().QueryStatic(qMap, mockChkVer, OpenedChests::Version(), ownedFn, openedFn);
        Check(shared.Stats().cacheHits == h0 + 2 && shared.Stats().cellQueryRebuilds == r0 + 2,
              "Shared SpatialIndex caches HUD and WorldMap queries concurrently without cross-eviction");

        RadarCache::StaticNode nearest{};
        float nearDist = 0.0f;
        RadarCache::StaticQuery qNear{};
        qNear.px = 120.0f; qNear.pz = 210.0f; qNear.acquireOnly = true;
        Check(shared.FindNearestStatic(qNear, 0.0f, mockChkVer, OpenedChests::Version(), &nearest, &nearDist, ownedFn, openedFn) &&
              nearest.key == kChestItem && nearDist < 25.0f,
              "SpatialIndex::FindNearestStatic locates closest matching item via 50m grid");
    }

    // 5) Checklist::SetGoalNeeds merging between Goals and CraftRoute
    {
        const Item& itemX = all[0];
        const Item& itemY = all[1];
        const Item& itemZ = all[2];
        Checklist::SetGoalNeeds({ { itemX.key, "", 4 }, { itemY.key, "", 2 } }, Checklist::GoalNeedSource::Goals);
        Checklist::SetGoalNeeds({ { itemY.key, "", 6 }, { itemZ.key, "", 3 } }, Checklist::GoalNeedSource::CraftRoute);

        const auto merged = Checklist::GoalNeedsSnapshot();
        int needX = 0, needY = 0, needZ = 0;
        for (const auto& e : merged)
        {
            if (e.key == itemX.key) needX = e.need;
            if (e.key == itemY.key) needY = e.need;
            if (e.key == itemZ.key) needZ = e.need;
        }
        Check(merged.size() == 3 && needX == 4 && needY == 6 && needZ == 3,
              "SetGoalNeeds merges Goals and CraftRoute targets without overwriting");

        int have = 0, need = 0;
        Check(Checklist::MatchesActiveGoalNeed(itemX, &have, &need) && need == 4,
              "MatchesActiveGoalNeed still matches Goals item while CraftRoute is active");
        Check(Checklist::MatchesActiveGoalNeed(itemZ, &have, &need) && need == 3,
              "MatchesActiveGoalNeed matches CraftRoute item while Goals are active");

        // Stopping CraftRoute clears only CraftRoute needs and preserves Goals
        Checklist::SetGoalNeeds({}, Checklist::GoalNeedSource::CraftRoute);
        const auto afterRouteStop = Checklist::GoalNeedsSnapshot();
        Check(afterRouteStop.size() == 2 &&
              Checklist::MatchesActiveGoalNeed(itemX, &have, &need) && need == 4 &&
              Checklist::MatchesActiveGoalNeed(itemY, &have, &need) && need == 2 &&
              !Checklist::MatchesActiveGoalNeed(itemZ),
              "Clearing CraftRoute goal needs preserves pinned Goals targets");

        Checklist::SetGoalNeeds({}, Checklist::GoalNeedSource::Goals);
        Check(Checklist::GoalNeedsSnapshot().empty(),
              "Clearing Goals goal needs leaves active needs empty");
    }

    // RadarOptions #OPT11 persistence
    ro.radarRotateWithPlayer = false;
    ro.topCompass = true;
    ro.radarShowStatic = false;
    MapPins::SetOptions(ro);
    Check(MapPins::Save(true), "MapPins::Save persists #OPT11 radar options");
    MapPins::Load();
    const RadarOptions roLoaded = MapPins::GetOptions();
    Check(!roLoaded.radarRotateWithPlayer && roLoaded.topCompass && !roLoaded.radarShowStatic,
          "MapPins::Load restores #OPT11 tactical radar & compass options");
    DeleteFileW((ccDir + L"\\CrimsonQoL.opened_chests.tsv").c_str());
}

// ---- Sprint 1B: recipe index, profit scanner, set tracker, farm metrics ------------------------------
static Recipes::Ingredient RIng(uint32_t key, int need, const char* tag = "")
{
    Recipes::Ingredient i; i.key = key; i.need = need; i.tagSpec = tag; return i;
}

static void RecipeProfit()
{
    // Evaluate: product 1000, ingredients 2x100 + 1x50 => cost 250, profit 750; stock 5 and 3 => 2 crafts
    Recipes::Parsed r;
    r.ings = { RIng(10, 2), RIng(11, 1) };
    const std::unordered_map<uint32_t, long long> price = { { 10, 100 }, { 11, 50 }, { 20, 200 } };
    const std::unordered_map<uint32_t, long long> stock = { { 10, 5 }, { 11, 3 } };
    auto have = [&](const Recipes::Ingredient& i) -> long long { auto it = stock.find(i.key); return it == stock.end() ? 0 : it->second; };
    auto val  = [&](uint32_t k) -> long long { auto it = price.find(k); return it == price.end() ? -1 : it->second; };
    Recipes::Evaluation ev = Recipes::Evaluate(r, 1000, have, val);
    Check(ev.hasIngredients && ev.costPerUnit == 250 && ev.profitPerUnit == 750, "Evaluate: profit/unit = product - sum(ingredients)");
    Check(ev.craftable == 2, "Evaluate: craftable count is limited by the scarcest ingredient");
    Check(!ev.partialCost, "Evaluate: fully priced recipe has no partial-cost flag");

    Recipes::Parsed tagged; tagged.ings = { RIng(10, 1), RIng(0, 1, "meat") };
    ev = Recipes::Evaluate(tagged, 500, have, val);
    Check(ev.partialCost && ev.costPerUnit == 100 && ev.craftable == 0, "Evaluate: generic tag ingredient marks cost partial and blocks crafting without stock");
    Check(Recipes::Evaluate(Recipes::Parsed{}, 100, have, val).hasIngredients == false, "Evaluate: empty recipe is ignored");

    std::vector<Recipes::Entry> entries(4);
    entries[0].key = 1; entries[0].parsed = { r };
    Recipes::Parsed loss; loss.ings = { RIng(20, 1) };
    entries[1].key = 2; entries[1].parsed = { loss };
    Recipes::Parsed cheapOk; cheapOk.ings = { RIng(10, 1) };            // craftable, profit 400 on a 500 product
    Recipes::Parsed richNo;  richNo.ings = { RIng(20, 1), RIng(99, 1) };  // not craftable, profit 500-200=300... but 99 unknown
    entries[2].key = 3; entries[2].parsed = { richNo, cheapOk };
    entries[3].key = 4; // no recipe parsed: must not appear
    const std::unordered_map<uint32_t, long long> products = { { 1, 1000 }, { 2, 100 }, { 3, 500 }, { 4, 10 } };
    auto prod = [&](uint32_t k) -> long long { return products.at(k); };
    const auto rows = Recipes::ComputeProfitRows(entries, prod, have, val);
    Check(rows.size() == 3, "ComputeProfitRows: entries without ingredients are skipped");
    Check(rows.size() == 3 && rows[0].key == 1 && rows[0].profitPerUnit == 750 && rows[0].craftableCount == 2 && rows[0].profitTotal == 1500,
          "ComputeProfitRows: best row has per-unit and total profit");
    Check(rows.size() == 3 && rows[1].key == 3 && rows[1].craftableCount == 5 && rows[1].profitPerUnit == 400,
          "ComputeProfitRows: a craftable recipe wins over a more profitable one that cannot be made");
    Check(rows.size() == 3 && rows[2].key == 2 && rows[2].profitPerUnit == -100 && rows[2].profitTotal == 0,
          "ComputeProfitRows: loss-making recipe sorts last with zero total");

    // Parsing the shipped recipe strings
    Text::Load("en");
    const auto parsedEn = Recipes::Parse("Forja / Bigorna (Meat x2, Unknown Thing x3) ; Panela Kuku (Fish)");
    Check(parsedEn.size() == 2 && parsedEn[0].station == "Forge / Anvil" && parsedEn[0].ings.size() == 2, "Parse: splits alternatives and ingredients (en)");
    Text::Load("pt-br");
    const auto parsed = Recipes::Parse("Forja / Bigorna (Meat x2, Unknown Thing x3) ; Panela Kuku (Fish)");
    Check(parsed.size() == 2 && parsed[0].station == "Forja / Bigorna" && parsed[0].ings.size() == 2, "Parse: splits alternatives and ingredients (pt-br)");
    Check(parsed.size() == 2 && parsed[0].ings[0].need == 2 && parsed[0].ings[0].tagSpec == "meat", "Parse: reads 'xN' and maps generic ingredients to tags");
    Check(parsed.size() == 2 && parsed[0].ings[1].key == 0 && parsed[0].ings[1].need == 3, "Parse: unknown ingredient keeps its quantity without a key");
    Text::Load("");
}

static void RecipeIndexAndScan()
{
    ItemDb::Load();
    Checklist::Load(false);
    Checklist::Preload();
    Recipes::BuildIndex();
    Check(Recipes::IndexReady(), "recipe index is ready after BuildIndex");
    const auto& entries = Recipes::Entries();
    Check(!entries.empty(), "recipe index holds the shipped recipes");
    if (entries.empty()) return;
    bool allParsed = true;
    for (const auto& e : entries) if (e.parsed.empty() || e.recipes.empty() || Recipes::Find(e.key) != &e) { allParsed = false; break; }
    Check(allParsed, "every index entry is parsed and findable by product key");

    const auto& s1 = Recipes::ProfitScan();
    const uint64_t g1 = Recipes::ScanGeneration();
    Recipes::ProfitScan(); Recipes::ProfitFor(entries[0].key);
    Check(Recipes::ScanGeneration() == g1, "ProfitScan is memoized while Checklist::Version() is unchanged");
    bool sorted = true;
    for (size_t i = 1; i < s1.size(); ++i) if (s1[i - 1].profitPerUnit < s1[i].profitPerUnit) sorted = false;
    Check(sorted, "ProfitScan is ordered from highest to lowest profit");
    Checklist::CycleManual(entries[0].key); // bumps Checklist::Version()
    Recipes::ProfitScan();
    Check(Recipes::ScanGeneration() == g1 + 1, "ProfitScan recomputes once after Checklist::Version() changes");
    Checklist::SetManual(entries[0].key, -1);
}

static void SetTrackerTests()
{
    // The shipped sets load and every piece resolves to an item
    ItemDb::Load();
    Checklist::Preload();
    const auto& sets = Checklist::ItemSets();
    Check(!sets.empty(), "item sets are loaded from CrimsonQoL.itemsets.tsv");
    bool ok = !sets.empty();
    for (const auto& s : sets) if (s.itemKeys.empty()) { ok = false; break; }
    Check(ok, "every shipped set has pieces");
}

static void FarmRates()
{
    FarmStats::Rates r = FarmStats::Compute(0, 5000, 10, 1000);
    Check(!r.ratesValid && r.elapsedSec == 0, "farm rates: no session yet");
    r = FarmStats::Compute(1000, 1000, 5, 500);
    Check(!r.ratesValid && r.itemsPerHour == 0, "farm rates: zero elapsed time never divides by zero");
    r = FarmStats::Compute(1000, 4000, 5, 500);
    Check(!r.ratesValid, "farm rates: first seconds are not extrapolated");
    r = FarmStats::Compute(0xFFFFFC00u, 0x00000000u + 1800000u - 1024u, 50, 7200);
    Check(r.elapsedSec == 1800, "farm rates: tick-count wraparound is handled");
    r = FarmStats::Compute(1000, 1000 + 1800 * 1000, 50, 7200);
    Check(r.ratesValid && r.itemsPerHour == 100 && r.copperPerHour == 14400, "farm rates: items/hour and copper/hour over 30 minutes");
}
static void CraftGraphTests()
{
    using Recipes::Parsed;
    auto mk = [](const char* st, std::vector<Recipes::Ingredient> ings) { Parsed p; p.station = st; p.ings = std::move(ings); return p; };
    std::unordered_map<uint32_t, std::vector<Parsed>> db;
    db[1] = { mk("Forge", { RIng(2, 2), RIng(3, 1) }) };              // 1 = 2x(2) + 1x(3)
    db[2] = { mk("Bench", { RIng(4, 3) }) };                           // 2 = 3x(4)
    const Recipes::Ingredient tagIng = RIng(0, 1, "meat");
    const CraftGraph::RecipesFn rf = [&](uint32_t k) -> const std::vector<Parsed>* { auto it = db.find(k); return it == db.end() ? nullptr : &it->second; };
    std::unordered_map<uint32_t, long long> stock;
    const CraftGraph::HaveFn hv = [&](const Recipes::Ingredient& i) -> long long { auto it = stock.find(i.key); return it == stock.end() ? 0 : it->second; };

    CraftGraph::Result r = CraftGraph::Build(1, 1, rf, hv);
    Check(r.hasRecipe && !r.Ready(), "CraftGraph: recipe found, not ready with empty bag");
    long long m4 = 0, m3 = 0;
    for (const auto& n : r.raw) { if (n.key == 4) m4 = n.missing; if (n.key == 3) m3 = n.missing; }
    Check(m4 == 6 && m3 == 1 && r.totalMissing == 7, "CraftGraph: nested raw materials are consolidated (6x4 + 1x3)");
    Check(r.stations.size() == 2 && r.stations[0] == "Forge" && r.stations[1] == "Bench", "CraftGraph: stations root first, unique");

    stock[2] = 2; stock[3] = 1;
    r = CraftGraph::Build(1, 1, rf, hv);
    Check(r.Ready() && r.raw.empty(), "CraftGraph: intermediate stock replaces its subtree");
    stock.clear();
    stock[2] = 1; stock[4] = 3;
    r = CraftGraph::Build(1, 1, rf, hv);
    Check(r.totalMissing == 1 && r.raw.size() == 1 && r.raw[0].key == 3, "CraftGraph: partial intermediate uses raw stock (1x(2) from 3x(4))");
    stock.clear();

    // Cycle: 10 needs 11, 11 needs 10 -> cut, no infinite recursion.
    db[10] = { mk("A", { RIng(11, 1) }) };
    db[11] = { mk("B", { RIng(10, 1), RIng(5, 1) }) };
    r = CraftGraph::Build(10, 1, rf, hv);
    Check(r.cycleHit, "CraftGraph: cycle detected and cut");
    bool has10 = false, has5 = false;
    for (const auto& n : r.raw) { if (n.key == 10) has10 = true; if (n.key == 5) has5 = true; }
    Check(has10 && has5, "CraftGraph: cut item counts as raw material");

    // Deterministic alternative choice: fewest missing wins, tie -> lowest index.
    db[20] = { mk("X", { RIng(7, 5) }), mk("Y", { RIng(8, 1) }) };
    r = CraftGraph::Build(20, 1, rf, hv);
    Check(r.root.recipeIndex == 1 && r.stations.size() == 1 && r.stations[0] == "Y", "CraftGraph: fewest-missing alternative chosen");
    stock[7] = 5;
    r = CraftGraph::Build(20, 1, rf, hv);
    Check(r.root.recipeIndex == 0 && r.Ready(), "CraftGraph: stock flips the alternative");
    stock.clear();
    db[21] = { mk("X", { RIng(7, 1) }), mk("Y", { RIng(8, 1) }) };
    Check(CraftGraph::Build(21, 1, rf, hv).root.recipeIndex == 0, "CraftGraph: ties go to the lowest index");

    // Shared stock is not double counted: 30 = 31 + 32, both need item 9 (have 1).
    db[30] = { mk("S", { RIng(31, 1), RIng(32, 1) }) };
    db[31] = { mk("S", { RIng(9, 1) }) };
    db[32] = { mk("S", { RIng(9, 1) }) };
    stock[9] = 1;
    r = CraftGraph::Build(30, 1, rf, hv);
    Check(r.totalMissing == 1, "CraftGraph: shared stock is consumed once across the tree");
    stock.clear();

    Check(!CraftGraph::Build(999, 1, rf, hv).hasRecipe, "CraftGraph: item without recipe");
    db[40] = { mk("T", { tagIng }) };
    r = CraftGraph::Build(40, 2, rf, hv);
    Check(r.raw.size() == 1 && r.raw[0].tagSpec == "meat" && r.raw[0].missing == 2, "CraftGraph: tag ingredient scales with quantity");

    // Route target selection
    std::vector<CraftRoute::Target> t = { { 5, 100, 0, 0 }, { 3, 10, 0, 0 }, { 2, -10, 0, 0 } };
    Check(CraftRoute::PickNearest(t, true, 0, 0) == 2, "CraftRoute: equal distance tie goes to lowest key");
    Check(CraftRoute::PickNearest(t, true, 90, 0) == 0, "CraftRoute: nearest target wins");
    Check(CraftRoute::PickNearest(t, false, 0, 0) == 2 || CraftRoute::PickNearest(t, false, 0, 0) == 2, "CraftRoute: no position falls back to lowest key");
    Check(CraftRoute::PickNearest({}, true, 0, 0) == -1, "CraftRoute: empty list");

    // BuildLive resolves localized/catalog root item names and leaves unknown keys empty for "?" fallback.
    Recipes::BuildIndex();
    uint32_t liveKey = 0;
    std::string liveCatalogName;
    for (const Item& it : ItemDb::All())
    {
        if (!it.key || it.name.empty()) continue;
        if (Recipes::Find(it.key)) { liveKey = it.key; liveCatalogName = it.name; break; }
    }
    Check(liveKey != 0, "CraftGraph::BuildLive: catalog contains a craftable item");
    if (liveKey != 0)
    {
        const CraftGraph::Result live = CraftGraph::BuildLive(liveKey, 1);
        Check(live.hasRecipe && !live.root.name.empty() && live.root.name != "?",
              "CraftGraph::BuildLive: populates root.name instead of empty/?");
        const std::string locName = LocPack::CopyItemName(liveKey);
        const char* curLang = Text::Language();
        const std::string ptName = (curLang && _strnicmp(curLang, "pt", 2) == 0) ? Checklist::PtBrName(liveKey) : std::string();
        const std::string expected = !locName.empty() ? locName : (!ptName.empty() ? ptName : liveCatalogName);
        Check(live.root.name == expected, "CraftGraph::BuildLive: root.name matches resolved catalog/localized name");
    }
    const CraftGraph::Result unknown = CraftGraph::BuildLive(0xFFFFFFFFu, 1);
    Check(!unknown.hasRecipe && unknown.root.name.empty(),
          "CraftGraph::BuildLive: unknown key leaves root.name empty for fallback");
}

static void ItemStatsTests()
{
    // Synthetic TSV line parser checks
    {
        const char* syn = "777001\t12\t4\t100\t35\t3\tATK +12; DEF +4; CritRate Lv+1; Reinforce: ATK +2 (max 50)\t"
                          "+1: ATK +15, DEF +6, CritRate Lv+1; +5: ATK +25, DEF +10, CritRate Lv+2\t"
                          "Shadow Strike | Blood Pact | Quick Step\t"
                          "Golpe Sombrio | Pacto de Sangue | Passo R\xC3\xA1pido";
        ItemCombatStats parsed;
        Check(ItemStats::ParseTsvLine(syn, strlen(syn), parsed), "ItemStats: synthetic TSV row parses cleanly");
        Check(parsed.key == 777001 && parsed.atk == 12 && parsed.def == 4 && parsed.endurance == 100 &&
              parsed.reqLevel == 35 && parsed.sockets == 3,
              "ItemStats: base numeric fields match TSV columns");
        Check(parsed.baseBonuses.size() == 4 && parsed.baseBonuses[2] == "CritRate Lv+1" &&
              parsed.baseBonuses[3] == "Reinforce: ATK +2 (max 50)",
              "ItemStats: base_stats splits by '; '");
        Check(parsed.enchantLevels.size() == 2 && parsed.MaxEnchantLevel() == 5,
              "ItemStats: enchant_stats parses non-contiguous levels (+1, +5)");
        const ItemEnchantLevel* e1 = parsed.FindEnchantLevel(1);
        const ItemEnchantLevel* e5 = parsed.FindEnchantLevel(5);
        Check(e1 && e1->hasAtk && e1->atk == 15 && e1->hasDef && e1->def == 6 &&
              e1->bonuses.size() == 1 && e1->bonuses[0] == "CritRate Lv+1",
              "ItemStats: +1 extracts ATK, DEF, and secondary bonuses");
        Check(e5 && e5->hasAtk && e5->atk == 25 && e5->hasDef && e5->def == 10 &&
              e5->bonuses.size() == 1 && e5->bonuses[0] == "CritRate Lv+2",
              "ItemStats: +5 extracts ATK, DEF, and upgraded secondary bonuses");
        Check(parsed.EffectiveAtk(0) == 12 && parsed.EffectiveAtk(5) == 25 &&
              parsed.EffectiveDef(0) == 4 && parsed.EffectiveDef(5) == 10,
              "ItemStats: EffectiveAtk/EffectiveDef resolve base and enchant levels");
        Check(parsed.skillsEn.size() == 3 && parsed.skillsEn[0] == "Shadow Strike" &&
              parsed.skillsEn[1] == "Blood Pact" && parsed.skillsEn[2] == "Quick Step",
              "ItemStats: skills_en splits on ' | '");
        Check(parsed.skillsPtBr.size() == 3 && parsed.skillsPtBr[0] == "Golpe Sombrio" &&
              parsed.skillsPtBr[2] == "Passo R\xC3\xA1pido",
              "ItemStats: skills_ptbr splits on ' | '");
    }

    // Shipped CrimsonQoL.itemstats.tsv load and O(1) lookup checks
    Check(ItemStats::Load() && ItemStats::Loaded() && ItemStats::Count() > 4000,
          "ItemStats: shipped CrimsonQoL.itemstats.tsv loads");
    Check(ItemStats::Find(999999999u) == nullptr, "ItemStats: missing key returns nullptr");

    const ItemCombatStats* wpn = ItemStats::Find(241002);
    Check(wpn && wpn->atk == 15 && wpn->def == 0 && wpn->sockets == 5 && wpn->MaxEnchantLevel() == 10,
          "ItemStats: item 241002 has ATK 15, 5 sockets, +10 max enchant");
    if (wpn)
    {
        Check(wpn->EffectiveAtk(1) == 17 && wpn->EffectiveAtk(10) == 40,
              "ItemStats: item 241002 scales ATK to 17 (+1) and 40 (+10)");
        const ItemEnchantLevel* e10 = wpn->FindEnchantLevel(10);
        Check(e10 && !e10->hasDef && e10->bonuses.size() == 1 && e10->bonuses[0] == "CritRate Lv+2",
              "ItemStats: item 241002 +10 updates CritRate Lv+2");
    }

    const ItemCombatStats* dual = ItemStats::Find(1001101);
    Check(dual && dual->atk == 3 && dual->def == 3 && dual->EffectiveAtk(10) == 7 && dual->EffectiveDef(10) == 5,
          "ItemStats: item 1001101 extracts both ATK and DEF per enchant level");
    if (dual)
    {
        Text::Load("en");
        const auto& enSkills = ItemStats::ActiveSkills(*dual);
        Check(enSkills.size() == 2 && enSkills[0] == "Spirit: +0.1 every 1 sec" && enSkills[1] == "Crossroads ([Skill 5])",
              "ItemStats: English mode selects skills_en split by ' | '");

        Text::Load("pt-br");
        const auto& ptSkills = ItemStats::ActiveSkills(*dual);
        Check(ptSkills.size() == 2 && ptSkills[0] == "Esp\xC3\xADrito: Recupere 0.1 a cada 1s" &&
              ptSkills[1] == "Encruzilhada da Vida ([Hab. 5])",
              "ItemStats: pt-br mode selects skills_ptbr split by ' | '");
        Text::Load("");
    }

    const ItemCombatStats* boots = ItemStats::Find(1000269);
    if (boots)
    {
        const ItemEnchantLevel* b3 = boots->FindEnchantLevel(3);
        Check(b3 && !b3->hasAtk && !b3->hasDef && b3->bonuses.size() == 1 && b3->bonuses[0] == "MoveSpeed Lv+3",
              "ItemStats: non-ATK/DEF enchant level (+3 MoveSpeed Lv+3) parses cleanly");
    }

    const ItemCombatStats* dur = ItemStats::Find(1002862);
    Check(dur && dur->atk == 10 && dur->endurance == 100,
          "ItemStats: item 1002862 preserves endurance=100");

    // Wave A: u32-wrap fixes and dlc_01 coverage
    Check(ItemStats::Count() == 4563, "ItemStats: 4563 rows loaded (4183 base + 380 dlc_01)");
    const ItemCombatStats* clam = ItemStats::Find(1000518);
    Check(clam && clam->skillsEn.size() == 2 && clam->skillsEn[1] == "Lightning Resistance Lv 3",
          "ItemStats: signed-level buffinfo resistance fixed on 1000518 (Lv 3)");
    const ItemCombatStats* scholCloak = ItemStats::Find(1000337);
    Check(scholCloak && scholCloak->skillsEn.size() == 2 &&
          scholCloak->skillsEn[1] == "Stamina Cost -2% -> Stamina Cost -10% (+10)",
          "ItemStats: buffinfo[1000015] signed-level cloak fixed on 1000337");
    const ItemCombatStats* vigor1 = ItemStats::Find(1002747);
    Check(vigor1 && vigor1->skillsEn.size() == 1 && vigor1->skillsEn[0] == "Stamina Regen +2%",
          "ItemStats: buffinfo[1000141] signed-level crystal fixed on 1002747");
    const ItemCombatStats* res1 = ItemStats::Find(1002497);
    Check(res1 && res1->skillsEn.size() == 1 && res1->skillsEn[0] == "Lightning Resistance Lv 1",
          "ItemStats: skill level fixed on 1002497 (no 4294967.3 wrap)");
    const ItemCombatStats* trust2 = ItemStats::Find(1002521);
    Check(trust2 && trust2->skillsEn.size() == 1 && trust2->skillsEn[0] == "+2 Trust Gain",
          "ItemStats: Trust Gain fixed on 1002521 (no 1288490.19 wrap)");
    const ItemCombatStats* dlcGear = ItemStats::Find(1004392);
    Check(dlcGear && dlcGear->atk == 9 && dlcGear->def == 1 && dlcGear->skillsEn.size() == 2 &&
          dlcGear->skillsEn[0] == "Lightning Resistance Lv 1" && dlcGear->skillsEn[1] == "Master's Dignity",
          "ItemStats: dlc_01 gear row 1004392 loaded with clean skills");
    {
        FILE* f = std::fopen("mod/data/CrimsonQoL.itemstats.tsv", "rb");
        if (!f) f = std::fopen("data/CrimsonQoL.itemstats.tsv", "rb");
        std::string content;
        if (f)
        {
            std::fseek(f, 0, SEEK_END);
            long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            if (sz > 0)
            {
                content.resize(static_cast<size_t>(sz));
                std::fread(content.data(), 1, content.size(), f);
            }
            std::fclose(f);
        }
        Check(!content.empty() && content.find("4294967") == std::string::npos && content.find("1288490") == std::string::npos,
              "ItemStats: zero 4294967/1288490 u32-wrap overflow artifacts in shipped TSV");
    }
}

static void BucketCapacityTests()
{
    // Clamping and pure calculation
    Check(loot::ClampBagMaxSlots(0) == 0 && loot::ClampBagMaxSlots(-5) == 0, "BucketCap: bag 0/negative keeps vanilla");
    Check(loot::ClampBagMaxSlots(120) == 240 && loot::ClampBagMaxSlots(1460) == 1460 && loot::ClampBagMaxSlots(3000) == 1460,
          "BucketCap: bag clamps to 240..1460");
    Check(loot::ClampStorageMaxSlots(0) == 0 && loot::ClampStorageMaxSlots(-1) == 0, "BucketCap: storage 0/negative keeps vanilla");
    Check(loot::ClampStorageMaxSlots(40) == 100 && loot::ClampStorageMaxSlots(1460) == 1460 && loot::ClampStorageMaxSlots(2000) == 1460,
          "BucketCap: storage clamps to 100..1460");

    // Vanilla (0) and std::max preservation
    Check(loot::ComputeConfiguredBucketCap(240, true, 0, 1460) == 240, "BucketCap: bagMaxSlots=0 leaves bag cap untouched");
    Check(loot::ComputeConfiguredBucketCap(100, false, 1460, 0) == 100, "BucketCap: storageMaxSlots=0 leaves storage cap untouched");
    Check(loot::ComputeConfiguredBucketCap(900, true, 500, 1460) == 900, "BucketCap: std::max never shrinks higher existing bag cap");
    Check(loot::ComputeConfiguredBucketCap(800, false, 1460, 400) == 800, "BucketCap: std::max never shrinks higher existing storage cap");

    // Fixed-size game exceptions: Collectibles Chest (958) and Bird Feed (50)
    Check(loot::ComputeConfiguredBucketCap(958, false, 1460, 1460) == 958, "BucketCap: preserves 958 Collectibles Chest");
    Check(loot::ComputeConfiguredBucketCap(50, false, 1460, 1460) == 50, "BucketCap: preserves 50 Bird Feed");
    // Bucket 0 (backpack) does not treat 50 as Bird Feed exception
    Check(loot::ComputeConfiguredBucketCap(50, true, 1460, 1460) == 1460, "BucketCap: bag at 50 expands to 1460");

    // InventoryInfo expandable storage allow-list (includes CampWareHouse; excludes Quest, Bank, Kuku, Fixed chests, etc.)
    Check(loot::IsExpandableStorageTypeName("CampWareHouse") &&
          loot::IsExpandableStorageTypeName("WareHouse") &&
          loot::IsExpandableStorageTypeName("Housing_Dresser") &&
          loot::IsExpandableStorageTypeName("Housing_Refrigerator") &&
          loot::IsExpandableStorageTypeName("Housing_Symbol") &&
          loot::IsExpandableStorageTypeName("Housing_GatheredMaterials") &&
          loot::IsExpandableStorageTypeName("XamacaWareHouse") &&
          loot::IsExpandableStorageTypeName("SpagnolaWareHouse") &&
          loot::IsExpandableStorageTypeName("DragnarWareHouse") &&
          loot::IsExpandableStorageTypeName("xamacawarehouse"),
          "BucketCap: allow-lists confirmed camp, base, housing, and dlc_01 island storage chests");
    Check(!loot::IsExpandableStorageTypeName("Quest") &&
          !loot::IsExpandableStorageTypeName("Bank") &&
          !loot::IsExpandableStorageTypeName("CampStraw") &&
          !loot::IsExpandableStorageTypeName("Kuku") &&
          !loot::IsExpandableStorageTypeName("Housing_Collecting") &&
          !loot::IsExpandableStorageTypeName("BirdFeed") &&
          !loot::IsExpandableStorageTypeName("Character") &&
          !loot::IsExpandableStorageTypeName("Money") &&
          !loot::IsExpandableStorageTypeName("InvisibleInventory") &&
          !loot::IsExpandableStorageTypeName("Equipment"),
          "BucketCap: rejects quest, bank, camp straw, kuku, fixed-size, and non-storage buckets");
    {
        loot::BucketCapPolicy dlcPol{};
        dlcPol.bagType = 1;
        dlcPol.AddStorageType(8);  // WareHouse
        dlcPol.AddStorageType(14); // Housing_Dresser
        dlcPol.AddStorageType(15); // Housing_Refrigerator
        dlcPol.AddStorageType(16); // Housing_Symbol
        dlcPol.AddStorageType(18); // Housing_GatheredMaterials
        dlcPol.AddStorageType(22); // XamacaWareHouse (dlc_01)
        dlcPol.AddStorageType(23); // SpagnolaWareHouse (dlc_01)
        dlcPol.AddStorageType(24); // DragnarWareHouse (dlc_01)
        Check(dlcPol.storageTypeCount == 8 &&
              loot::ClassifyBucketForCap(9, 22, dlcPol) == loot::BucketCapRole::Storage &&
              loot::ClassifyBucketForCap(10, 23, dlcPol) == loot::BucketCapRole::Storage &&
              loot::ClassifyBucketForCap(11, 24, dlcPol) == loot::BucketCapRole::Storage,
              "BucketCap: BucketCapPolicy classifies all 3 dlc_01 warehouses (keys 22/23/24) as Storage");
    }

    // In-memory Holder (+0x18 bucket array, +0x20 count) and Bucket (+0x08 slotN, +0x14 cap, +0x18 expands)
    struct MockBucket
    {
        uint8_t raw[0x30]{};
        void Set(uint16_t slotN, uint16_t type, uint16_t used, uint16_t cap, uint16_t expands)
        {
            std::memcpy(raw + sig::kOff_Bucket_SlotN, &slotN, sizeof slotN);
            std::memcpy(raw + sig::kOff_Bucket_Type, &type, sizeof type);
            std::memcpy(raw + sig::kOff_Bucket_Used, &used, sizeof used);
            std::memcpy(raw + sig::kOff_Bucket_Cap, &cap, sizeof cap);
            std::memcpy(raw + sig::kOff_Bucket_Expands, &expands, sizeof expands);
        }
        uint16_t Cap() const { uint16_t v = 0; std::memcpy(&v, raw + sig::kOff_Bucket_Cap, sizeof v); return v; }
        uint16_t Expands() const { uint16_t v = 0; std::memcpy(&v, raw + sig::kOff_Bucket_Expands, sizeof v); return v; }
    };

    // Resolved InventoryInfo policy: only Bag (bk0/type 1) and confirmed storage chests expand.
    loot::BucketCapPolicy pol{};
    pol.bagType = 1;
    pol.AddStorageType(7);  // CampWareHouse
    pol.AddStorageType(8);  // WareHouse
    pol.AddStorageType(14); // Housing_Dresser
    pol.AddStorageType(15); // Housing_Refrigerator
    pol.AddStorageType(16); // Housing_Symbol
    pol.AddStorageType(18); // Housing_GatheredMaterials

    MockBucket bks[8];
    bks[0].Set(300,  1,  12, 240, 5);   // Bucket 0: Backpack (Character) with lazy slotN=300
    bks[1].Set(100,  4,  5,  60,  0);   // Bucket 1: Quest bucket -> MUST stay untouched
    bks[2].Set(100,  7,  8,  100, 1);   // Bucket 2: CampWareHouse -> expands
    bks[3].Set(100,  8,  20, 100, 2);   // Bucket 3: WareHouse (Personal Storage) -> expands
    bks[4].Set(1460, 17, 15, 958, 0);   // Bucket 4: Housing_Collecting (fixed 958) -> untouched
    bks[5].Set(1460, 19, 3,  50,  0);   // Bucket 5: BirdFeed (fixed 50) -> untouched
    bks[6].Set(400,  14, 0,  400, 1);   // Bucket 6: Housing_Dresser -> expands
    bks[7].Set(100,  99, 4,  40,  0);   // Bucket 7: Equipment/unknown bucket -> MUST stay untouched

    void* ptrs[8] = {
        bks[0].raw, bks[1].raw, bks[2].raw, bks[3].raw,
        bks[4].raw, bks[5].raw, bks[6].raw, bks[7].raw
    };
    uint8_t holder[0x30]{};
    uintptr_t barr = reinterpret_cast<uintptr_t>(ptrs);
    uint32_t bn = 8;
    std::memcpy(holder + sig::kOff_Inv_Buckets, &barr, sizeof barr);
    std::memcpy(holder + sig::kOff_Inv_BucketN, &bn, sizeof bn);

    loot::BucketCapSummary summary{};
    const int changed = loot::ApplyConfiguredBucketCapsWithConfig(holder, 1460, 1460, nullptr, &summary, &pol);
    Check(changed == 4, "BucketCap: updates only bag and confirmed storage chests (skips quest/equip/fixed)");
    Check(bks[0].Cap() == 1460 && bks[0].Expands() == 5, "BucketCap: bag cap=1460 past slotN=300 and expands(+0x18)=5 preserved");
    Check(bks[1].Cap() == 60   && bks[1].Expands() == 0, "BucketCap: Quest bucket untouched");
    Check(bks[2].Cap() == 1460 && bks[2].Expands() == 1, "BucketCap: CampWareHouse cap=1460 past slotN=100 and expands(+0x18)=1 preserved");
    Check(bks[3].Cap() == 1460 && bks[3].Expands() == 2, "BucketCap: WareHouse cap=1460 past slotN=100 and expands(+0x18)=2 preserved");
    Check(bks[4].Cap() == 958  && bks[4].Expands() == 0, "BucketCap: 958 Collectibles Chest preserved and expands untouched");
    Check(bks[5].Cap() == 50   && bks[5].Expands() == 0, "BucketCap: 50 Bird Feed preserved and expands untouched");
    Check(bks[6].Cap() == 1460 && bks[6].Expands() == 1, "BucketCap: Housing_Dresser cap=1460 past slotN=400 and expands preserved");
    Check(bks[7].Cap() == 40   && bks[7].Expands() == 0, "BucketCap: equipment/unknown bucket untouched");
    Check(summary.bag.present && summary.bag.oldCap == 240 && summary.bag.newCap == 1460 && summary.bag.slotN == 300,
          "BucketCap: summary records bk[0] old->new and slotN");
    Check(summary.storage.present && summary.storage.oldCap == 100 && summary.storage.newCap == 1460 && summary.storage.slotN == 100,
          "BucketCap: summary records first matched storage bucket old->new and slotN");
    Check(summary.entryCount == 8, "BucketCap: summary records audit entries for all 8 buckets");

    // Unresolved InventoryInfo policy (policyTypes == 0): MUST NOT expand bucket 3
    // (t3 PearlCharacter) or any storage bucket until InventoryInfo resolves real types.
    // Only bucket 0 with Character type (t1) may expand.
    {
        MockBucket fb[7];
        fb[0].Set(300, 1,  0, 240, 2); // bk[0] Character bag -> expands
        fb[1].Set(100, 4,  0, 60,  0); // bk[1] Quest -> untouched
        fb[2].Set(100, 7,  0, 100, 0); // bk[2] CampWareHouse -> untouched
        fb[3].Set(100, 3,  0, 100, 0); // bk[3] PearlCharacter (NOT storage!) -> MUST stay 100
        fb[4].Set(100, 12, 0, 80,  0); // bk[4] secondary -> untouched
        fb[5].Set(100, 5,  0, 100, 0); // bk[5] other -> untouched
        fb[6].Set(100, 8,  0, 100, 1); // bk[6] WareHouse -> deferred while policyTypes==0
        void* fbPtrs[7] = {
            fb[0].raw, fb[1].raw, fb[2].raw, fb[3].raw, fb[4].raw, fb[5].raw, fb[6].raw
        };
        uint8_t fbHolder[0x30]{};
        uintptr_t fbArr = reinterpret_cast<uintptr_t>(fbPtrs);
        uint32_t fbN = 7;
        std::memcpy(fbHolder + sig::kOff_Inv_Buckets, &fbArr, sizeof fbArr);
        std::memcpy(fbHolder + sig::kOff_Inv_BucketN, &fbN, sizeof fbN);

        loot::BucketCapSummary fbSummary{};
        const int fbChanged = loot::ApplyConfiguredBucketCapsWithConfig(fbHolder, 1460, 1460, nullptr, &fbSummary);
        Check(fbChanged == 1 && fb[0].Cap() == 1460 && fb[0].Expands() == 2 &&
              fb[1].Cap() == 60 && fb[2].Cap() == 100 && fb[3].Cap() == 100 &&
              fb[4].Cap() == 80 && fb[5].Cap() == 100 && fb[6].Cap() == 100 &&
              !fbSummary.storage.present && fbSummary.entries[3].role == loot::BucketCapRole::Skip &&
              !fbSummary.entries[3].changed,
              "BucketCap: policyTypes==0 expands only bk[0](t1) and skips bk[3](t3 PearlCharacter) + unresolved storage");

        // Once policyTypes==6 resolves on the same holder, bk[2](t7 CampWareHouse) and
        // bk[6](t8 WareHouse) expand while bk[3](t3 PearlCharacter) remains untouched at 100.
        loot::BucketCapSummary resolvedSummary{};
        const int resChanged = loot::ApplyConfiguredBucketCapsWithConfig(fbHolder, 1460, 1460, nullptr, &resolvedSummary, &pol);
        Check(resChanged == 2 &&
              fb[2].Cap() == 1460 && fb[2].Expands() == 0 &&
              fb[6].Cap() == 1460 && fb[6].Expands() == 1 &&
              fb[3].Cap() == 100 && fb[3].Expands() == 0 &&
              resolvedSummary.storage.present && resolvedSummary.storage.oldCap == 100 &&
              resolvedSummary.storage.newCap == 1460 && !resolvedSummary.entries[3].changed,
              "BucketCap: policyTypes==6 expands bk[2](t7 CampWareHouse) and bk[6](t8 WareHouse) while keeping bk[3](t3 PearlCharacter) at 100");

        // Unresolved policyTypes==0 with wrong bucket 0 type (non-Character t3): must NOT bump bk[0].
        MockBucket wrongBag0;
        wrongBag0.Set(100, 3, 0, 100, 0);
        void* wrongPtrs[1] = { wrongBag0.raw };
        uint8_t wrongHolder[0x30]{};
        uintptr_t wrongArr = reinterpret_cast<uintptr_t>(wrongPtrs);
        uint32_t wrongN = 1;
        std::memcpy(wrongHolder + sig::kOff_Inv_Buckets, &wrongArr, sizeof wrongArr);
        std::memcpy(wrongHolder + sig::kOff_Inv_BucketN, &wrongN, sizeof wrongN);
        Check(loot::ApplyConfiguredBucketCapsWithConfig(wrongHolder, 1460, 1460) == 0 && wrongBag0.Cap() == 100,
              "BucketCap: policyTypes==0 does not bump bk[0] when its type is not Character (t1)");
    }

    // ApplyConfiguredSingleBucketCapWithPolicy (hkApplyInventoryExpand path)
    MockBucket singleBag300, singleChest100, singleQuest60, singleCamp100, singlePearl100, singleWrongBag0;
    singleBag300.Set(300, 1, 0, 300, 7);
    singleChest100.Set(100, 8, 0, 100, 3);
    singleQuest60.Set(100, 4, 0, 60, 0);
    singleCamp100.Set(100, 7, 0, 100, 1);
    singlePearl100.Set(100, 3, 0, 100, 0);
    singleWrongBag0.Set(100, 3, 0, 100, 0);

    // Unresolved policyTypes==0 single-bucket expand checks
    const loot::BucketCapPolicy unresolvedPol{};
    Check(!loot::ApplyConfiguredSingleBucketCapWithPolicy(singlePearl100.raw, 3, unresolvedPol, 1460, 1460) &&
          singlePearl100.Cap() == 100 && singlePearl100.Expands() == 0,
          "BucketCap: single ApplyInventoryExpand (policyTypes==0) leaves bk[3](t3 PearlCharacter) untouched");
    Check(!loot::ApplyConfiguredSingleBucketCapWithPolicy(singleChest100.raw, 6, unresolvedPol, 1460, 1460) &&
          singleChest100.Cap() == 100 && singleChest100.Expands() == 3,
          "BucketCap: single ApplyInventoryExpand (policyTypes==0) defers bk[6](t8 WareHouse) until policy resolves");
    Check(!loot::ApplyConfiguredSingleBucketCapWithPolicy(singleWrongBag0.raw, 0, unresolvedPol, 1460, 1460) &&
          singleWrongBag0.Cap() == 100,
          "BucketCap: single ApplyInventoryExpand (policyTypes==0) rejects non-Character bk[0]");

    // Resolved policyTypes==5 single-bucket expand checks
    Check(!loot::ApplyConfiguredSingleBucketCapWithPolicy(singlePearl100.raw, 3, pol, 1460, 1460) &&
          singlePearl100.Cap() == 100 && singlePearl100.Expands() == 0,
          "BucketCap: single ApplyInventoryExpand (policyTypes==5) leaves bk[3](t3 PearlCharacter) untouched");
    Check(loot::ApplyConfiguredSingleBucketCapWithPolicy(singleBag300.raw, 0, pol, 3000, 1460) &&
          singleBag300.Cap() == 1460 && singleBag300.Expands() == 7,
          "BucketCap: single bag (slotN=300) expands to kMaxNativeSlotCap=1460 and preserves +0x18");
    Check(loot::ApplyConfiguredSingleBucketCapWithPolicy(singleChest100.raw, 6, pol, 1460, 1200) &&
          singleChest100.Cap() == 1200 && singleChest100.Expands() == 3,
          "BucketCap: single WareHouse (slotN=100) expands to 1200 and preserves +0x18");
    Check(!loot::ApplyConfiguredSingleBucketCapWithPolicy(singleQuest60.raw, 1, pol, 1460, 1460) &&
          singleQuest60.Cap() == 60 && singleQuest60.Expands() == 0,
          "BucketCap: single ApplyInventoryExpand leaves Quest bucket untouched");
    Check(loot::ApplyConfiguredSingleBucketCapWithPolicy(singleCamp100.raw, 2, pol, 1460, 1460) &&
          singleCamp100.Cap() == 1460 && singleCamp100.Expands() == 1,
          "BucketCap: single ApplyInventoryExpand expands CampWareHouse bucket and preserves +0x18");
    Check(!loot::ApplyConfiguredSingleBucketCapWithPolicy(singleBag300.raw, 0, pol, 0, 0),
          "BucketCap: bagMaxSlots=0 / storageMaxSlots=0 performs no write");

    // Null / invalid holder safety
    Check(loot::ApplyConfiguredBucketCapsWithConfig(nullptr, 1460, 1460) == 0, "BucketCap: null holder returns 0");
}

static void StorageKeyItemProtectionTests()
{
    ItemDb::Load();
    int keyItemCount = 0;
    int keyItemWithArmorTag = 0;
    int keyTagCount = 0;
    int questTagCount = 0;
    int nonKeyCatQuestCount = 0;
    bool allKeyItemOk = true;
    bool allKeyOk = true;
    bool allQuestOk = true;
    for (const Item& it : ItemDb::All())
    {
        if (it.HasTag("key-item"))
        {
            ++keyItemCount;
            if (it.HasTag("armor") || it.HasTag("helm") || it.HasTag("equipment")) ++keyItemWithArmorTag;
            if (!Checklist::IsProtectedKeyItem(it)) allKeyItemOk = false;
        }
        if (it.HasTag("key"))
        {
            ++keyTagCount;
            if (!Checklist::IsProtectedKeyItem(it)) allKeyOk = false;
        }
        if (it.HasTag("quest") || it.HasTag("quest-item"))
        {
            ++questTagCount;
            if (Checklist::CategoryOf(it) != ChecklistCat::Keys) ++nonKeyCatQuestCount;
            if (!Checklist::IsProtectedKeyItem(it)) allQuestOk = false;
        }
    }
    Check(allKeyItemOk && keyItemCount == 7 && keyItemWithArmorTag == 7,
          "StorageKey: all 7 armor/equipment-tagged key-item progression items are protected");
    Check(allKeyOk && keyTagCount > 0,
          "StorageKey: all key-tag items stay protected");
    Check(allQuestOk && questTagCount > 0 && nonKeyCatQuestCount > 0,
          "StorageKey: all quest/quest-item items (including non-Keys categories) stay protected");

    const Item* sword = ItemDb::ByStringKey("Taoria_OneHandSword");
    const Item* bow = ItemDb::ByStringKey("Robinhood_OneHandBow");
    const Item* ring = ItemDb::ByStringKey("Legendary_Titan_Ring");
    const Item* porridge = ItemDb::ByStringKey("Vegetable_Porridge");
    Check(sword && !Checklist::IsProtectedKeyItem(*sword), "StorageKey: normal sword is transferable");
    Check(bow && !Checklist::IsProtectedKeyItem(*bow), "StorageKey: normal bow is transferable");
    Check(ring && !Checklist::IsProtectedKeyItem(*ring), "StorageKey: normal ring is transferable");
    Check(porridge && !Checklist::IsProtectedKeyItem(*porridge), "StorageKey: normal dish is transferable");
}

static void StorageVisibilityTests()
{
    // Open chest stays visible even if +0xBA focus drops while scrolling backpack
    Check(game::IsWarehouseVisibleNow(true, true, 1, 1, 0),
          "StorageVis: open via lifecycle + visible flags shows overlay");
    Check(game::IsWarehouseVisibleNow(true, true, 1, 0, 0),
          "StorageVis: remains visible while lifecycle open and B9=1");
    // Closing via OnClose (slot 20) immediately hides overlay even before B9/BD clear
    Check(!game::IsWarehouseVisibleNow(false, true, 1, 1, 0),
          "StorageVis: lifecycle close hides overlay immediately");
    // Hiding via SetVisibility (+0xBE=1) hides overlay even if lifecycle flag lingered
    Check(!game::IsWarehouseVisibleNow(true, true, 1, 1, 1),
          "StorageVis: hiddenBE=1 forces overlay hidden");
    // Injected while already open (pre-lifecycle): requires B9!=0, BD!=0, BE==0
    Check(game::IsWarehouseVisibleNow(false, false, 1, 1, 0),
          "StorageVis: pre-lifecycle open detected when B9=1 BD=1 BE=0");
    Check(!game::IsWarehouseVisibleNow(false, false, 1, 0, 0),
          "StorageVis: pre-lifecycle hidden when BD=0 (even with B9=1)");
    Check(!game::IsWarehouseVisibleNow(false, false, 1, 1, 1),
          "StorageVis: pre-lifecycle hidden when BE=1");
}

static void LocPackTests()
{
    Check(std::strcmp(LocPack::MapLangCode("en"), "eng") == 0, "LocPack: en -> eng");
    Check(std::strcmp(LocPack::MapLangCode("pt-br"), "por-br") == 0, "LocPack: pt-br -> por-br");
    Check(std::strcmp(LocPack::MapLangCode("es"), "spa-es") == 0, "LocPack: es -> spa-es");
    Check(std::strcmp(LocPack::MapLangCode("es-419"), "spa-mx") == 0, "LocPack: es-419 -> spa-mx");
    Check(std::strcmp(LocPack::MapLangCode("zh-cn"), "zho-cn") == 0, "LocPack: zh-cn -> zho-cn");
    Check(std::strcmp(LocPack::MapLangCode("zh-tw"), "zho-tw") == 0, "LocPack: zh-tw -> zho-tw");
    Check(LocPack::MapLangCode("bg") == nullptr, "LocPack: bg unmapped");
    Check(LocPack::MapLangCode("nl") == nullptr, "LocPack: nl unmapped");

    Check(LocPack::Load("en"), "LocPack: load eng pack");
    Check(LocPack::CopyEnemyName("Defensor Calphadeano") == "Calphadean Defender",
          "LocPack: Defensor Calphadeano -> Calphadean Defender");
    Check(LocPack::TranslateEnemyList("Bandido Sanguinário (4%), Defensor Calphadeano (4%)").find("Calphadean Defender (4%)") != std::string::npos,
          "LocPack: TranslateEnemyList translates enemy keeping rate");
    Check(LocPack::SetName("m0001-00-bliss-redknight-0001") == "Cursed Soul",
          "LocPack: SetName eng Cursed Soul");
    Check(LocPack::SetEffect("m0001-00-so-phm-23004") ==
          "Lightning Resistance Lv 1 | Fire Resistance Lv 3 | Stamina Cost -2% -> Stamina Cost -6% (+10)",
          "LocPack: SetEffect eng m0001-00-so-phm-23004 includes cloak passives");
    Check(LocPack::SetEffect("phm-00-0039-3") ==
          "Ice Resistance Lv 3 | Stamina Cost -4% -> Stamina Cost -8% (+10)",
          "LocPack: SetEffect eng cloak-passive set phm-00-0039-3");
    Check(LocPack::SetEffect("m0001-00-so-pgm-42008") ==
          "Wolf Tracker Disguise | Track Prey ([Skill 5])" &&
          LocPack::SetEffect("m0001-00-so-pgm-42008").find("{Key:") == std::string::npos,
          "LocPack: SetEffect eng m0001-00-so-pgm-42008 has no {Key: leak");
    Check(LocPack::SetEffect("phw-00-0215") ==
          "Swim Speed 2% | 2% chance to disarm enemies on hit",
          "LocPack: SetEffect eng DLC set phw-00-0215");
    Check(LocPack::SetEffect("m0001-00-orcumer-0003").empty() &&
          LocPack::SetEffect("name-fluttering-radiance-plate").empty(),
          "LocPack: truly empty sets remain blank");
    const auto* m = LocPack::FindMount(2165263305u);
    Check(m && m->name == "Calphadean Scout's Horse", "LocPack: Mount 2165263305 eng name");
    const auto* p = LocPack::FindPet(2181068081u);
    Check(p && p->name == "Forest Rabbit" && p->region == "Pywel", "LocPack: Pet 2181068081 eng name & region");

    // Unmapped language must fall back to eng, never leak PT-BR.
    Check(LocPack::Load("bg"), "LocPack: bg falls back to eng pack");
    Check(LocPack::CopyEnemyName("Defensor Calphadeano") == "Calphadean Defender",
          "LocPack: bg resolves enemy in English");
    Check(LocPack::SetName("m0001-00-bliss-redknight-0001") == "Cursed Soul",
          "LocPack: bg resolves set in English");

    // PT-BR loads por-br pack directly.
    Check(LocPack::Load("pt-br"), "LocPack: load por-br pack");
    Check(LocPack::SetName("m0001-00-bliss-redknight-0001") == "Alma Amaldi\xC3\xA7oada",
          "LocPack: pt-br SetName Alma Amaldiçoada");
    Check(LocPack::SetEffect("m0001-00-so-pgm-42008") ==
          "Disfarce de Rastreador de Lobos | Rastreamento de Presa ([Hab. 5])" &&
          LocPack::SetEffect("m0001-00-so-pgm-42008").find("{Key:") == std::string::npos,
          "LocPack: SetEffect pt-br m0001-00-so-pgm-42008 has no {Key: leak");

    // N: Gift / Trust / Steal / Drop multi-word NPCs in PT-BR, region suffix, comma epithets, unknown & C fallback
    Check(LocPack::TranslateNpcList("Arman the Shepherd, Arturus the Protector, Bear Beater Habiv, Brandon") ==
          "Arman, o Pastor, Arturus, o Protetor, Khabib, o Arremessador de Urso, Brandon",
          "LocPack: pt-br TranslateNpcList multi-word NPCs & Brandon passthrough");
    Check(LocPack::TranslateNpcList("Balder's Family (Duchy of Hernand, 20%)") ==
          "Fam\xC3\xADlia de Balder (Hernand, 20%)",
          "LocPack: pt-br TranslateNpcList Trust NPC + parenthetical region");
    Check(LocPack::TranslateNpcList("Boris, o Bebum (4%), Unknown Stranger XYZ, +12 enemies") ==
          "Boris, o Bebum (4%), Unknown Stranger XYZ, +12 inimigos",
          "LocPack: pt-br TranslateNpcList preserves PT comma epithet, unknown fallback, and plural count");
    Check(LocPack::TranslateNpcList("Defensor Calphadeano (4%)") == "Defensor Calphadeano (4%)",
          "LocPack: pt-br TranslateNpcList C fallback preserves PT-BR creature");

    // V: Shop / Recover vendor + parenthetical shop title, Brandon vs Brendan disambiguation, em-dash, Store_* fallback
    Check(LocPack::TranslateShopList("Elise (Tariv Tailor's Shop), Brendan (Woodcutters' Shop), +14 shops") ==
          "Elaijah (Alfaiataria de Tariv), Brandon (Loja de Lenhador), +14 lojas",
          "LocPack: pt-br TranslateShopList translates vendor, shop title, Brendan->Brandon, and +N shops");
    Check(LocPack::TranslateShopList("Hernand Barber Shop, Store_StonewardPort_BlackMarket") ==
          "Barbearia de Hernand, Store_StonewardPort_BlackMarket",
          "LocPack: pt-br TranslateShopList translates standalone shop title and leaves Store_* verbatim");
    Check(LocPack::TranslateShopList("Trade Manager \xE2\x80\x94 City of Pailune (Trading Stall \xE2\x80\x94 City of Pailune)") ==
          "Gerente Comercial \xE2\x80\x94 Cidade de Pailune (Posto Comercial de Rua \xE2\x80\x94 Cidade de Pailune)",
          "LocPack: pt-br TranslateShopList translates Trade Manager / Trading Stall + region");

    // R: Regions separated from Q quest-title collisions
    Check(LocPack::TranslateRegion("The Eldertree") == "A \xC3\x81rvore Ancestral",
          "LocPack: pt-br TranslateRegion The Eldertree avoids Q quest collision");
    Check(LocPack::TranslateRegion("Lioncrest Manor") == "Mans\xC3\xA3o Leobrasa",
          "LocPack: pt-br TranslateRegion Lioncrest Manor avoids Q quest collision");
    Check(LocPack::TranslateRegion("City of Pailune") == "Cidade de Pailune" &&
          LocPack::TranslateRegion("Abyss Nexus") == "Nexo do Abismo",
          "LocPack: pt-br TranslateRegion City of Pailune and Abyss Nexus");

    // Batch 3 M: / P: parity in PT-BR
    {
        const auto* mWyv = LocPack::FindMount(2165265097u); // 1004233 Wyvern
        const auto* mBlk = LocPack::FindMount(2165261663u); // 1000799 Blackstar
        const auto* mBal = LocPack::FindMount(2165262905u); // 1002041 Balão
        const auto* mSel = LocPack::FindMount(2165264953u); // 1004089 Foca-Malhada
        const auto* mTig = LocPack::FindMount(2165261941u); // 1001077 Tigre
        Check(mWyv && !mWyv->desc.empty() && mWyv->desc != "Mon_Wyvern",
              "LocPack: pt-br Mount 1004233 Wyvern bio synced (not Mon_Wyvern)");
        Check(mBlk && !mBlk->desc.empty() && mBlk->desc != "Mon_Animal_Dragon",
              "LocPack: pt-br Mount 1000799 Blackstar bio synced (not Mon_Animal_Dragon)");
        Check(mBal && !mBal->desc.empty() && mBal->desc != "Vehicle",
              "LocPack: pt-br Mount 1002041 Balao bio synced (not Vehicle)");
        Check(mSel && !mSel->trust.empty() && mSel->trust.find("_Tier") == std::string::npos &&
              mSel->trust.find("Abalone Gigante") != std::string::npos,
              "LocPack: pt-br Mount 1004089 Foca-Malhada trust synced without _Tier tokens");
        Check(mTig && mTig->trust.find("Carne de ave") != std::string::npos,
              "LocPack: pt-br Mount 1001077 Tigre full trust synced");
        const auto* pDal = LocPack::FindPet(2182042388u); // 1004308 DLC pet
        const auto* pShp = LocPack::FindPet(2182042920u); // 1004840 DLC pet
        const auto* pPom = LocPack::FindPet(2181070437u); // 32357 Pompom
        const auto* pAra = LocPack::FindPet(2182041996u); // 1003916 Arara-Azul-Grande
        Check(pDal && pDal->name == "D\xC3\xA1lmata filhote", "LocPack: pt-br DLC pet 1004308 present");
        Check(pShp && pShp->name == "Carneiro Dourado", "LocPack: pt-br DLC pet 1004840 present");
        Check(pPom && pPom->name == "Pompom", "LocPack: pt-br pet 32357 Pompom synced");
        Check(pAra && pAra->name == "Arara-Azul-Grande", "LocPack: pt-br pet 1003916 Arara-Azul-Grande synced");
    }

    // EN mode passthrough, C fallback, and Batch 3 M:/P: parity in EN
    Check(LocPack::Load("en"), "LocPack: reload eng pack for EN parity checks");
    Check(LocPack::TranslateNpcList("Arman the Shepherd, Arturus the Protector, Bear Beater Habiv, Brandon") ==
          "Arman the Shepherd, Arturus the Protector, Bear Beater Habiv, Brandon",
          "LocPack: eng TranslateNpcList EN passthrough");
    Check(LocPack::TranslateNpcList("Defensor Calphadeano (4%)") == "Calphadean Defender (4%)",
          "LocPack: eng TranslateNpcList C fallback translates PT-BR creature to EN");
    Check(LocPack::TranslateShopList("Elise (Tariv Tailor's Shop), Brendan (Woodcutters' Shop), +14 shops") ==
          "Elise (Tariv Tailor's Shop), Brendan (Woodcutters' Shop), +14 shops",
          "LocPack: eng TranslateShopList EN passthrough");
    Check(LocPack::TranslateRegion("The Eldertree") == "The Eldertree",
          "LocPack: eng TranslateRegion EN passthrough");
    {
        const auto* mWyv = LocPack::FindMount(2165265097u);
        const auto* mBlk = LocPack::FindMount(2165261663u);
        const auto* mBal = LocPack::FindMount(2165262905u);
        const auto* mSel = LocPack::FindMount(2165264953u);
        Check(mWyv && mWyv->desc.find("outlaws of the skies") != std::string::npos,
              "LocPack: eng Mount 1004233 Wyvern bio from knowledge.paloc");
        Check(mBlk && mBlk->desc.find("boundary between the sky") != std::string::npos,
              "LocPack: eng Mount 1000799 Blackstar bio from knowledge.paloc");
        Check(mBal && mBal->name == "Cloudcart" && mBal->desc.find("prototype") != std::string::npos,
              "LocPack: eng Mount 1002041 Cloudcart bio from knowledge.paloc");
        Check(mSel && mSel->name == "Spotted Seal" && mSel->trust.find("Giant Abalone") != std::string::npos &&
              mSel->trust.find("_Tier") == std::string::npos,
              "LocPack: eng Mount 1004089 Spotted Seal trust synced without _Tier tokens");
        const auto* pDal = LocPack::FindPet(2182042388u);
        const auto* pShp = LocPack::FindPet(2182042920u);
        const auto* pPom = LocPack::FindPet(2181070437u);
        const auto* pAra = LocPack::FindPet(2182041996u);
        Check(pDal && pDal->name == "Baby Dalmatian" && !pDal->desc.empty(),
              "LocPack: eng DLC pet 1004308 Baby Dalmatian synced");
        Check(pShp && pShp->name == "Golden Sheep" && !pShp->desc.empty(),
              "LocPack: eng DLC pet 1004840 Golden Sheep synced");
        Check(pPom && pPom->name == "Choppy", "LocPack: eng pet 32357 Choppy synced");
        Check(pAra && pAra->name == "Hyacinth Macaw", "LocPack: eng pet 1003916 Hyacinth Macaw synced");
    }

    // CrimsonQoL.pt-br.txt integrity: no duplicate/malformed lines + new CrimsonQoL brand keys present
    {
        std::string ptRaw;
        Check(Paths::ReadDataText(L"CrimsonQoL.pt-br.txt", L"ML_LANG_PT_BR", ptRaw, nullptr) && !ptRaw.empty(),
              "LocPack: CrimsonQoL.pt-br.txt readable");
        std::unordered_set<std::string> seen;
        size_t dups = 0, broken = 0;
        size_t pos = 0;
        while (pos < ptRaw.size())
        {
            size_t eol = ptRaw.find('\n', pos);
            if (eol == std::string::npos) eol = ptRaw.size();
            std::string line = ptRaw.substr(pos, eol - pos);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            pos = (eol < ptRaw.size()) ? (eol + 1) : eol;
            if (line.empty() || line[0] == '#') continue;
            const size_t tab = line.find('\t');
            if (tab == std::string::npos || tab == 0) { ++broken; continue; }
            if (!seen.insert(line.substr(0, tab)).second) ++dups;
        }
        Check(dups == 0 && broken == 0, "LocPack: CrimsonQoL.pt-br.txt has 0 duplicate and 0 broken keys");
        Check(seen.count("CrimsonQoL: sent %d item(s) to sell: %s") == 1 &&
              seen.count("Replaces every setting and every class, tag and item rule with what the preset holds, and writes it to CrimsonQoL.ini. Nothing of the current settings is kept, so back them up first if you want them.") == 1,
              "LocPack: CrimsonQoL.pt-br.txt includes newly added CrimsonQoL UI chrome keys");
    }

    // Raw source card PT-BR / EN runtime localization (Craft:, Expedition:, Research:, Chest/Box:, etc.)
    {
        const std::string prevLang = Text::Language() ? Text::Language() : "";

        // EN mode: passthrough unchanged
        Text::Load("");
        LocPack::Load("en");
        Check(Recipes::TranslateCraftBody("Alchemy Cauldron (Brimstone x3, Mercury x3, Silver Ore x10) ; Alchemy Cauldron (Golden Apple x1, Gold Ore x3)") ==
              "Alchemy Cauldron (Brimstone x3, Mercury x3, Silver Ore x10) ; Alchemy Cauldron (Golden Apple x1, Gold Ore x3)",
              "SourceCard: EN Craft passthrough");
        Check(Recipes::TranslateNodeMissionList("Bordig Ruins (Bordig Ruins Excavation)") ==
              "Bordig Ruins (Bordig Ruins Excavation)",
              "SourceCard: EN Expedition passthrough");
        Check(Recipes::TranslateItemListBody("Multipurpose Wooden Box (3%)", true) ==
              "Multipurpose Wooden Box (3%)",
              "SourceCard: EN Chest/Box passthrough");
        Check(Recipes::TranslateItemListBody("Gilded Naval Cannon", false) ==
              "Gilded Naval Cannon",
              "SourceCard: EN Recipe teaches passthrough");

        // PT-BR mode: labels, Craft ingredients, stations, generic tags, collisions, unknown, Blueprint, Expedition/Research, Chest/Box, Recipe teaches, World gather
        Check(Text::Load("pt-br") && LocPack::Load("pt-br"),
              "SourceCard: load pt-br Text + LocPack");
        Check(std::string(TR("Expedition")) == "Expedi\xC3\xA7\xC3\xA3o" &&
              std::string(TR("Research")) == "Pesquisa" &&
              std::string(TR("World drop")) == "Ch\xC3\xA3o do mundo" &&
              std::string(TR("Chest / Box")) == "Ba\xC3\xBA / Caixa" &&
              std::string(TR("World object")) == "Objeto no mundo" &&
              std::string(TR("World gather")) == "Coleta no mundo" &&
              std::string(TR("Recipe teaches")) == "Receita ensina",
              "SourceCard: PT-BR TR() source labels");

        // Single & multi-ingredient with xN + multiple variants + station intact
        const std::string craft53 = Recipes::TranslateCraftBody(
            "Alchemy Cauldron (Brimstone x3, Mercury x3, Silver Ore x10) ; Alchemy Cauldron (Golden Apple x1, Gold Ore x3)");
        Check(craft53.find("Caldeir\xC3\xA3o de Alquimia (") == 0 &&
              craft53.find("Enxofre x3") != std::string::npos &&
              craft53.find("Merc\xC3\xBArio x3") != std::string::npos &&
              craft53.find("Min\xC3\xA9rio de prata x10") != std::string::npos &&
              craft53.find(" ; Caldeir\xC3\xA3o de Alquimia (") != std::string::npos &&
              craft53.find("Ma\xC3\xA7\xC3\xA3 dourada x1") != std::string::npos &&
              craft53.find("Min\xC3\xA9rio de Ouro x3") != std::string::npos,
              "SourceCard: PT-BR Craft multi-variant & xN ingredients with station intact");

        // Single ingredient
        Check(Recipes::TranslateCraftBody("Enchanting Table (Small Bone x1)") ==
              "Mesa de Encantamento (Osso Pequeno x1)",
              "SourceCard: PT-BR Craft single ingredient");

        // Generic category tag fallback + unknown + ambiguous collision kept verbatim
        Check(Recipes::TranslateCraftBody("Cooking Pot (Meat x2, TotallyUnknownItemXYZ x1, Fluttering Radiance Plate Boots x1)") ==
              "Panela de Cozinha (Carne x2, TotallyUnknownItemXYZ x1, Fluttering Radiance Plate Boots x1)",
              "SourceCard: PT-BR Craft generic tag, unknown, and collided name handling");

        // 1006322 / 1006323 Blueprint-only Craft entries (no parens, no crash)
        const std::string bp1 = Recipes::TranslateCraftBody("Blueprint: Striped Tent Carousel");
        const std::string bp2 = Recipes::TranslateCraftBody("Blueprint: Tricolor Ferris Wheel");
        Check(bp1.find("Projeto: ") == 0 && bp2.find("Projeto: ") == 0,
              "SourceCard: PT-BR Craft 1006322/1006323 Blueprint entries safe");

        // Expedition / Research node region translated, mission kept verbatim
        Check(Recipes::TranslateNodeMissionList("The Delesyian Institute (Foreboding Shadow)").find("(Foreboding Shadow)") != std::string::npos &&
              Recipes::TranslateNodeMissionList("Bordig Ruins (Bordig Ruins Excavation)").find("(Bordig Ruins Excavation)") != std::string::npos,
              "SourceCard: PT-BR Expedition/Research preserves mission suffix");
        Check(Recipes::TranslateNodeMissionList("City of Pailune (Test Mission)") ==
              "Cidade de Pailune (Test Mission)",
              "SourceCard: PT-BR Expedition/Research translates region via LocPack::TranslateRegion");

        // Chest/Box item translated + percentage preserved
        Check(Recipes::TranslateItemListBody("Multipurpose Wooden Box (3%)", true).find("(3%)") != std::string::npos &&
              Recipes::TranslateItemListBody("Engraved Wooden Box (1%)", true).find("Engraved Wooden Box") == std::string::npos,
              "SourceCard: PT-BR Chest/Box translates item and preserves drop %");

        // Recipe teaches & World gather
        Check(Recipes::TranslateItemListBody("Gilded Naval Cannon", false) != "Gilded Naval Cannon" &&
              Recipes::TranslateItemListBody("Razor Clam", false) != "Razor Clam",
              "SourceCard: PT-BR Recipe teaches and World gather translate unambiguous items");

        // Restore previous language / pack
        Text::Load(prevLang.c_str());
        LocPack::Load(prevLang.empty() ? "en" : prevLang.c_str());
    }
}

static void CompatResolveTests(const std::wstring& appdata)
{
    // 1. Warehouse2 disp32 decoder: real v2.07.03 byte snippets
    const uint8_t updV20703[] = {
        0x48, 0x83, 0xEC, 0x28, 0x80, 0xB9, 0xF1, 0x03, 0x00, 0x00, 0x00, 0x74, 0x3C
    };
    const uint8_t openV20703[] = {
        0x80, 0xBF, 0xEE, 0x03, 0x00, 0x00, 0x00, 0x74, 0x33,
        0x80, 0xBF, 0xF9, 0x03, 0x00, 0x00, 0x04, 0x75, 0x08
    };
    const uint8_t baseOpenV20703[] = {
        0x80, 0xBB, 0xEE, 0x03, 0x00, 0x00, 0x00, 0x74, 0x08,
        0x80, 0xBB, 0xF9, 0x03, 0x00, 0x00, 0x05, 0x75, 0x08,
        0x40, 0x38, 0xB7, 0xF1, 0x03, 0x00, 0x00, 0x0F, 0x84, 0x80, 0x06, 0x00, 0x00,
        0x48, 0x8B, 0x97, 0x00, 0x04, 0x00, 0x00, 0x48, 0x83, 0xFA, 0xFF, 0x74, 0x28,
        0x45, 0x0F, 0xB7, 0x40, 0x30, 0x0F, 0xB7, 0x97, 0xEA, 0x03, 0x00, 0x00, 0x48, 0x8B, 0x89, 0x10, 0x01, 0x00, 0x00,
        0x66, 0x89, 0x87, 0xE8, 0x03, 0x00, 0x00, 0x48, 0x8B, 0x41, 0x28, 0x48, 0x89, 0x87, 0x00, 0x04, 0x00, 0x00
    };
    compat::Wh2Offsets wh{};
    Check(compat::ExtractWarehouse2Offsets(updV20703, sizeof updV20703,
                                           openV20703, sizeof openV20703,
                                           baseOpenV20703, sizeof baseOpenV20703, &wh) &&
          wh.valid &&
          wh.invKey == 0x3E8 && wh.reqInvKey == 0x3EA && wh.init3FE == 0x3EE &&
          wh.active401 == 0x3F1 && wh.mode409 == 0x3F9 && wh.dstContainerKey == 0x400,
          "compat: Warehouse2 disp32 decoder matches v2.07.03 offsets");

    // Shifted +0x10 variant (0x3F8..0x410)
    std::vector<uint8_t> updShift(updV20703, updV20703 + sizeof updV20703);
    std::vector<uint8_t> openShift(openV20703, openV20703 + sizeof openV20703);
    std::vector<uint8_t> baseShift(baseOpenV20703, baseOpenV20703 + sizeof baseOpenV20703);
    auto patchD32 = [](std::vector<uint8_t>& v, uint32_t oldV, uint32_t newV) {
        for (size_t i = 0; i + 4 <= v.size(); ++i)
        {
            uint32_t cur = 0; memcpy(&cur, v.data() + i, 4);
            if (cur == oldV) memcpy(v.data() + i, &newV, 4);
        }
    };
    const uint32_t pairs[][2] = {
        {0x3E8, 0x3F8}, {0x3EA, 0x3FA}, {0x3EE, 0x3FE}, {0x3F1, 0x401}, {0x3F9, 0x409}, {0x400, 0x410}
    };
    for (const auto& pr : pairs) { patchD32(updShift, pr[0], pr[1]); patchD32(openShift, pr[0], pr[1]); patchD32(baseShift, pr[0], pr[1]); }
    compat::Wh2Offsets whS{};
    Check(compat::ExtractWarehouse2Offsets(updShift.data(), updShift.size(),
                                           openShift.data(), openShift.size(),
                                           baseShift.data(), baseShift.size(), &whS) &&
          whS.valid &&
          whS.invKey == 0x3F8 && whS.reqInvKey == 0x3FA && whS.init3FE == 0x3FE &&
          whS.active401 == 0x401 && whS.mode409 == 0x409 && whS.dstContainerKey == 0x410,
          "compat: Warehouse2 disp32 decoder handles +0x10 shifted variant");

    // Garbage rejection
    const uint8_t junk[32] = { 0x90, 0xCC, 0x55, 0x48, 0x89, 0xE5, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06 };
    compat::Wh2Offsets whBad{};
    Check(!compat::ExtractWarehouse2Offsets(junk, sizeof junk, junk, sizeof junk, junk, sizeof junk, &whBad) &&
          !whBad.valid,
          "compat: Warehouse2 disp32 decoder rejects garbage bytes");

    // 2. BucketMoveRule stride decoder
    const uint8_t leaShlStandalone[] = { 0x4C, 0x8D, 0x24, 0x40, 0x49, 0xC1, 0xE4, 0x04 };
    unsigned stride = 0;
    Check(compat::ExtractBucketMoveRuleStride(leaShlStandalone, sizeof leaShlStandalone, &stride) && stride == 0x30,
          "compat: BucketMoveRule stride lea+shl -> 0x30");

    const uint8_t leaShlAnchored[] = {
        0x39, 0x41, 0x40, 0x77, 0x09, 0x4C, 0x8B, 0x25, 0x07, 0x67, 0x4B, 0x06, 0xEB, 0x0C,
        0x4C, 0x8D, 0x24, 0x40, 0x49, 0xC1, 0xE4, 0x04, 0x4C, 0x03, 0x61, 0x38
    };
    stride = 0;
    Check(compat::ExtractBucketMoveRuleStride(leaShlAnchored, sizeof leaShlAnchored, &stride) && stride == 0x30,
          "compat: BucketMoveRule stride anchored real bytes -> 0x30");

    const uint8_t imulImm8[] = { 0x4C, 0x6B, 0xE0, 0x40 };
    stride = 0;
    Check(compat::ExtractBucketMoveRuleStride(imulImm8, sizeof imulImm8, &stride) && stride == 0x40,
          "compat: BucketMoveRule stride imul imm8 -> 0x40");

    const uint8_t imulImm32[] = { 0x4C, 0x69, 0xE0, 0x80, 0x00, 0x00, 0x00 };
    stride = 0;
    Check(compat::ExtractBucketMoveRuleStride(imulImm32, sizeof imulImm32, &stride) && stride == 0x80,
          "compat: BucketMoveRule stride imul imm32 -> 0x80");

    const uint8_t badStrideOutOfRange[] = { 0x4C, 0x6B, 0xE0, 0x08 };
    const uint8_t badStrideNonMult8[] = { 0x4C, 0x6B, 0xE0, 0x14 };
    Check(!compat::ExtractBucketMoveRuleStride(junk, sizeof junk, &stride) &&
          !compat::ExtractBucketMoveRuleStride(badStrideOutOfRange, sizeof badStrideOutOfRange, &stride) &&
          !compat::ExtractBucketMoveRuleStride(badStrideNonMult8, sizeof badStrideNonMult8, &stride),
          "compat: BucketMoveRule stride rejects invalid/out-of-range/non-mult-8 bytes");

    // 3. UTF-16 label stub parser + synthetic PE FindConditionByLabel + slot-5 global
    const uint8_t stubSample[] = { 0x48, 0x8D, 0x05, 0x10, 0x00, 0x00, 0x00, 0xC3 };
    uint64_t stubTarget = 0;
    Check(compat::DecodeUtf16LabelStubAt(stubSample, sizeof stubSample, 0x1000, &stubTarget) && stubTarget == 0x1017,
          "compat: DecodeUtf16LabelStubAt resolves rip+disp32");
    Check(!compat::DecodeUtf16LabelStubAt(junk, sizeof junk, 0x1000, &stubTarget),
          "compat: DecodeUtf16LabelStubAt rejects non-stub bytes");

    // Build minimal synthetic PE64 image: .text (RVA 0x1000), .rdata (0x2000), .data (0x3000)
    std::vector<uint8_t> pe(0x4000, 0);
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(pe.data());
    dos->e_magic = IMAGE_DOS_SIGNATURE;
    dos->e_lfanew = 0x80;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(pe.data() + 0x80);
    nt->Signature = IMAGE_NT_SIGNATURE;
    nt->FileHeader.NumberOfSections = 3;
    nt->FileHeader.SizeOfOptionalHeader = sizeof(IMAGE_OPTIONAL_HEADER64);
    nt->FileHeader.TimeDateStamp = 0x12345678;
    nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR64_MAGIC;
    nt->OptionalHeader.ImageBase = 0x140000000ULL;
    nt->OptionalHeader.SizeOfImage = 0x4000;
    auto* secs = IMAGE_FIRST_SECTION(nt);
    auto initSec = [&](int i, const char* nm, uint32_t rva, uint32_t ch) {
        memcpy(secs[i].Name, nm, strlen(nm));
        secs[i].VirtualAddress = rva;
        secs[i].Misc.VirtualSize = 0x1000;
        secs[i].PointerToRawData = rva;
        secs[i].SizeOfRawData = 0x1000;
        secs[i].Characteristics = ch;
    };
    initSec(0, ".text",  0x1000, IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ);
    initSec(1, ".rdata", 0x2000, IMAGE_SCN_MEM_READ);
    initSec(2, ".data",  0x3000, IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE);

    // UTF-16 "HasInteraction()\0" at RVA 0x2100
    const char* lbl = "HasInteraction()";
    for (size_t i = 0; lbl[i]; ++i) pe[0x2100 + i * 2] = static_cast<uint8_t>(lbl[i]);
    // Stub at RVA 0x1020: lea rax, [rip+disp -> 0x2100]; ret
    pe[0x1020] = 0x48; pe[0x1021] = 0x8D; pe[0x1022] = 0x05;
    const int32_t stubDisp = 0x2100 - (0x1020 + 7);
    memcpy(pe.data() + 0x1023, &stubDisp, 4);
    pe[0x1027] = 0xC3;
    // Target cond fn at RVA 0x1080, slot-5 fn at RVA 0x10A0 referencing writable global 0x3040
    pe[0x1080] = 0xC3;
    const uint8_t s5Code[] = { 0x40, 0x53, 0x0F, 0xB7, 0x51, 0x18, 0x48, 0x8B, 0x0D, 0, 0, 0, 0 };
    memcpy(pe.data() + 0x10A0, s5Code, sizeof s5Code);
    const int32_t gDisp = 0x3040 - (0x10A0 + 2 + 11);
    memcpy(pe.data() + 0x10A0 + 9, &gDisp, 4);
    // Vtable in .rdata: labelSlot at 0x2240 (so slot-5 is 0x2218, slot+1 is 0x2248)
    auto putVa = [&](uint32_t off, uint64_t rva) {
        const uint64_t va = 0x140000000ULL + rva;
        memcpy(pe.data() + off, &va, 8);
    };
    putVa(0x2218, 0x10A0); // slot - 5
    putVa(0x2238, 0x1080); // slot - 1
    putVa(0x2240, 0x1020); // labelSlot -> stub
    putVa(0x2248, 0x1080); // slot + 1 -> target cond fn

    compat::ReadOnlyPeImage synth;
    Check(synth.LoadFromMemory(pe), "compat: synthetic PE64 parses cleanly");
    uint64_t cFn = 0, cSlot = 0, cIg = 0;
    Check(synth.FindConditionByLabelInImage(lbl, &cFn, &cSlot) && cFn == 0x1080 && cSlot == 0x2240,
          "compat: FindConditionByLabelInImage resolves unique stub and slot");
    Check(synth.InteractionGlobalFromHasSlotInImage(cSlot, &cIg) && cIg == 0x3040,
          "compat: InteractionGlobalFromHasSlotInImage reads slot-5 writable global");

    // 4. offsets_cache PE header validation & invalidation
    compat::PeInfo pinfo;
    Check(compat::ParsePeHeader(pe.data(), pe.size(), &pinfo) &&
          pinfo.timeDateStamp == 0x12345678 && pinfo.sizeOfImage == 0x4000 && pinfo.sections.size() == 3,
          "compat: ParsePeHeader reads TimeDateStamp, SizeOfImage, and sections");
    Check(!compat::ParsePeHeader(junk, 16, &pinfo),
          "compat: ParsePeHeader rejects truncated/invalid buffer");

    const std::wstring cachePath = appdata + L"\\test_offsets_cache.ini";
    std::unordered_map<std::string, uintptr_t> rvas = { { "worldmap_update", 0x10087A0 }, { "warehouse2_vt", 0x5C49E78 } };
    std::unordered_map<std::string, uintptr_t> loaded;
    std::string detail;
    Check(compat::WriteCacheFile(cachePath.c_str(), 0x6B2386B5, 0x13C1F000, "AABBCCDD11223344", rvas),
          "compat: WriteCacheFile writes cache");
    Check(compat::LoadAndValidateCacheFile(cachePath.c_str(), 0x6B2386B5, 0x13C1F000, "AABBCCDD11223344",
                                           0x14000000, &loaded, &detail) == compat::CacheStatus::Matched &&
          loaded.size() == 2 && loaded["worldmap_update"] == 0x10087A0,
          "compat: offsets_cache matches identical TDS/SOI/SHA");
    Check(compat::LoadAndValidateCacheFile(cachePath.c_str(), 0x6B2386B6, 0x13C1F000, "AABBCCDD11223344",
                                           0x14000000, &loaded, &detail) == compat::CacheStatus::ExeChanged &&
          loaded.empty() && GetFileAttributesW(cachePath.c_str()) == INVALID_FILE_ATTRIBUTES,
          "compat: offsets_cache invalidates and deletes file when TimeDateStamp changes");
    Check(compat::WriteCacheFile(cachePath.c_str(), 0x6B2386B5, 0x13C1F000, "AABBCCDD11223344", rvas),
          "compat: WriteCacheFile rewrites cache for SOI test");
    Check(compat::LoadAndValidateCacheFile(cachePath.c_str(), 0x6B2386B5, 0x13C20000, "AABBCCDD11223344",
                                           0x14000000, &loaded, &detail) == compat::CacheStatus::ExeChanged &&
          loaded.empty() && GetFileAttributesW(cachePath.c_str()) == INVALID_FILE_ATTRIBUTES,
          "compat: offsets_cache invalidates and deletes file when SizeOfImage changes");
}

static void AuditRegressionTests()
{
    using namespace loot::guards;

    // (a) Default corpse range lowered to 8.0f; corpse retry & F11 vs confirmed g_searched.
    {
        Config defCfg;
        Check(defCfg.corpseRange == 8.0f, "Audit: default CorpseRange is 8.0 m");

        Check(CanRetryCorpseSearch(false, false, 0, 0.0f, 0, 1000, 7.5f, false),
              "Audit: first corpse search allowed");
        Check(!CanRetryCorpseSearch(false, true, 1000, 7.5f, 1, 2500, 2.0f, false),
              "Audit: corpse search blocked inside 2000 ms cooldown");
        Check(!CanRetryCorpseSearch(false, true, 1000, 7.5f, 1, 2500, 2.0f, true),
              "Audit: F11 respects 2000 ms cooldown");
        Check(!CanRetryCorpseSearch(false, true, 1000, 7.5f, 1, 4000, 9.0f, false),
              "Audit: corpse search does not retry when player walked away (> prevDist + 0.5m)");
        Check(CanRetryCorpseSearch(false, true, 1000, 7.5f, 1, 4000, 6.0f, false),
              "Audit: corpse search retries after cooldown when staying closer than prevDist + 0.5m");
        Check(CanRetryCorpseSearch(false, true, 1000, 7.5f, 1, 4000, 5.0f, false),
              "Audit: corpse search retries when player moves > 2 m closer");
        Check(!CanRetryCorpseSearch(false, true, 1000, 7.5f, 3, 4000, 1.0f, false),
              "Audit: normal corpse search stops at kCorpseMaxTries (3)");
        Check(!CanRetryCorpseSearch(false, true, 1000, 7.5f, 3, 4000, 1.0f, true, 1, 2),
              "Audit: F11 respects hard cap kCorpseMaxTries (3)");
        Check(CanRetryCorpseSearch(false, true, 1000, 7.5f, 1, 4000, 7.5f, true, 1, 1),
              "Audit: corpse search retries after 2000 ms cooldown while standing in range");
        Check(!CanRetryCorpseSearch(false, true, 1000, 7.5f, 1, 4000, 9.0f, true, 1, 1),
              "Audit: same F11 burst does not retry while moving away");
        Check(CanRetryCorpseSearch(false, true, 1000, 7.5f, 1, 4000, 5.0f, true, 1, 1),
              "Audit: same F11 burst retries when player moves > 2 m closer");
        Check(CanRetryCorpseSearch(false, true, 1000, 7.5f, 1, 4000, 9.0f, true, 1, 2),
              "Audit: new explicit F11 burst retries unconfirmed corpse even further than prevDist + 0.5m");
        Check(!CanRetryCorpseSearch(false, true, 4000, 7.5f, 2, 7000, 9.0f, true, 2, 2),
              "Audit: second F11 burst does not repeat when moved away");
        Check(CanRetryCorpseSearch(false, true, 1000, 7.5f, 1, 4000, 7.5f, true, 0, 1),
              "Audit: explicit F11 burst can retry an unconfirmed auto-loot corpse attempt");
        Check(!CanRetryCorpseSearch(true, true, 1000, 7.5f, 1, 9000, 1.0f, true, 1, 2),
              "Audit: F11 never retries a confirmed searched corpse");
        Check(!CanRetryCorpseSearch(false, false, 0, 0.0f, 0, 1000, 18.0f, false),
              "Audit: corpse search does not burn attempt outside server range (>10m)");
        Check(!CanRetryCorpseSearch(false, false, 0, 0.0f, 0, 1000, 11.5f, true, 0, 1),
              "Audit: F11 corpse search does not burn attempt outside server range (>10m)");
        Check(CanRetryCorpseSearch(false, false, 0, 0.0f, 0, 1000, 9.5f, false),
              "Audit: corpse search starts once inside server interaction reach (<=10m)");

        // Melee kill retry deadlock regression (prevDist = 1.5 m)
        Check(!CanRetryCorpseSearch(false, true, 1000, 1.5f, 1, 2500, 1.5f, false),
              "Melee corpse: blocked inside 2000 ms cooldown at 1.5 m");
        Check(CanRetryCorpseSearch(false, true, 1000, 1.5f, 1, 3000, 1.5f, false),
              "Melee corpse: retries after 2000 ms cooldown at same 1.5 m distance");
        Check(CanRetryCorpseSearch(false, true, 1000, 1.5f, 1, 3000, 1.8f, false),
              "Melee corpse: retries after 2000 ms cooldown with small 0.3 m drift (1.8 m <= 2.0 m)");
        Check(!CanRetryCorpseSearch(false, true, 1000, 1.5f, 1, 3000, 2.5f, false),
              "Melee corpse: blocked when walked past +0.5 m slack (2.5 m > 2.0 m)");
        Check(!CanRetryCorpseSearch(false, true, 1000, 1.5f, 3, 5000, 1.5f, false),
              "Melee corpse: stops at kCorpseMaxTries (3)");
        Check(!CanRetryCorpseSearch(false, true, 1000, 1.5f, 1, 3000, 10.5f, false),
              "Melee corpse: blocked beyond kCorpseServerMaxRangeM (10 m)");

        // Death-settle window helper
        Check(!IsCorpseDeathSettled(1500, 0, false),
              "Corpse settle: unset deadSinceMs blocks non-burst first search");
        Check(IsCorpseDeathSettled(1500, 0, true),
              "Corpse settle: explicit F11 burst bypasses unset deadSinceMs");
        Check(!IsCorpseDeathSettled(1000, 1000, false),
              "Corpse settle: blocked at 0 ms after death");
        Check(!IsCorpseDeathSettled(1999, 1000, false),
              "Corpse settle: blocked at 999 ms after death");
        Check(IsCorpseDeathSettled(1999, 1000, true),
              "Corpse settle: explicit F11 burst bypasses 1000 ms settle delay");
        Check(IsCorpseDeathSettled(2000, 1000, false),
              "Corpse settle: allowed at 1000 ms after death");
        Check(IsCorpseDeathSettled(3500, 1000, false),
              "Corpse settle: allowed well after death settle window");
        Check(!IsCorpseDeathSettled(500u, 0xFFFFFF00u, false),
              "Corpse settle: DWORD wraparound still enforces 1000 ms delay");
        Check(IsCorpseDeathSettled(1000u, 0xFFFFFF00u, false),
              "Corpse settle: DWORD wraparound settles once >= 1000 ms elapsed");

        // Catalog pin gating (never fall back to player standing position)
        Check(MapOverlayUtil::ResolveCatalogPinMode(true, 0, false) == MapOverlayUtil::CatalogPinMode::CanPin,
              "CatalogPin: real coordinates allow pinning");
        Check(MapOverlayUtil::ResolveCatalogPinMode(true, 1, false) == MapOverlayUtil::CatalogPinMode::CanPin,
              "CatalogPin: real coordinates with existing pin stay CanPin");
        Check(MapOverlayUtil::ResolveCatalogPinMode(false, 1, true) == MapOverlayUtil::CatalogPinMode::CanRemoveOnly,
              "CatalogPin: existing pin can still be removed when spoilers hide coords");
        Check(MapOverlayUtil::ResolveCatalogPinMode(false, 1, false) == MapOverlayUtil::CatalogPinMode::CanRemoveOnly,
              "CatalogPin: existing pin can still be removed when no coords exist");
        Check(MapOverlayUtil::ResolveCatalogPinMode(false, 0, true) == MapOverlayUtil::CatalogPinMode::BlockedBySpoilers,
              "CatalogPin: hidden catalog coords return BlockedBySpoilers");
        Check(MapOverlayUtil::ResolveCatalogPinMode(false, 0, false) == MapOverlayUtil::CatalogPinMode::BlockedNoCoords,
              "CatalogPin: missing catalog coords return BlockedNoCoords");
    }

    // (a2) gimmick_equip_ unwornEquip safety guard
    {
        Check(IsSafeUnwornEquipPickup("/00_common/equip/gimmick_equip_onehandsword.prefab",
                                      false, true, false, 0, 0x19, true, false),
              "Audit: allows ordinary unparented ground-dropped gimmick_equip_ weapon");
        Check(!IsSafeUnwornEquipPickup("/00_common/equip/gimmick_equip_onehandsword.prefab",
                                       false, true, false, 0x12345678u, 0x19, true, false),
              "Audit: rejects parented gimmick_equip_ (rack/stand/NPC)");
        Check(!IsSafeUnwornEquipPickup("/00_common/equip/gimmick_equip_onehandsword.prefab",
                                       false, false, true, 0, 0x00, true, false),
              "Audit: rejects gather/non-item gimmick_equip_ prop");
        Check(!IsSafeUnwornEquipPickup("/00_common/equip/gimmick_equip_onehandsword.prefab",
                                       false, true, false, 0, 0x00, true, true),
              "Audit: rejects named/special/quest gimmick_equip_ at any cat2");
        Check(!IsSafeUnwornEquipPickup("/00_common/equip/gimmick_equip_openclose_helm.prefab",
                                       false, true, false, 0, 0x19, true, false),
              "Audit: rejects hand-only quest-lock equip_openclose prefab");
        Check(!IsSafeUnwornEquipPickup("/00_common/equip/gimmick_equip_weaponstand_01.prefab",
                                       false, true, false, 0, 0x19, true, false),
              "Audit: rejects stationary weaponstand gimmick_equip_ prefab");
        Check(!IsSafeUnwornEquipPickup("/00_common/equip/gimmick_equip_rocket_helm.prefab",
                                       false, true, false, 0, 0x19, true, false),
              "Audit: rejects gimmick_equip_rocket_ prop");
    }

    // (b) Spawner / scenery / folder empty-key / cat 0x05 filters & untyped arm backoff.
    {
        Check(IsExcludedSpawnerPrefab("/object/cd_gimmick/99_develop/pet_mercenary_spawner_01.prefab"),
              "Audit: excludes /99_develop/ pet_mercenary_spawner_01");
        Check(!IsExcludedSpawnerPrefab("/object/cd_gimmick/99_develop/gimmick_item_manure_01.prefab"),
              "Audit: keeps manure in /99_develop/ allowed");
        Check(IsExcludedSpawnerPrefab("gimmick_item_poop_spawn_0001.prefab"),
              "Audit: excludes poop_spawn prefab");
        Check(IsExcludedSpawnerPrefab("/object/cd_gimmick/00_common/treasurebox/domestic_insect_mercenary_spawner_01.prefab"),
              "Audit: excludes domestic_insect_mercenary_spawner_01");
        Check(IsExcludedSpawnerPrefab("DOMESTIC_INSECT_MERCENARY_SPAWNER_01.prefab"),
              "Audit: excludes domestic_insect_mercenary_spawner_01 (case-insensitive)");
        Check(!IsExcludedSpawnerPrefab("gimmick_collect_herb_01.prefab"),
              "Audit: does not exclude normal herb prefab");

        Check(IsUntypedSceneryFixture("levelactionpoint_01.prefab", false, false),
              "Audit: blocks untyped levelactionpoint");
        Check(IsUntypedSceneryFixture("cd_basecamp_desk_01.prefab", false, false),
              "Audit: blocks untyped cd_basecamp_desk_");
        Check(IsUntypedSceneryFixture("cd_graymane_kliff_house_module_01.prefab", false, false),
              "Audit: blocks untyped _house_module_");
        Check(IsUntypedSceneryFixture("gimmick_cdfx_housing_shield_01a.prefab", false, false),
              "Audit: blocks untyped gimmick_cdfx_housing_");
        Check(!IsUntypedSceneryFixture("cd_basecamp_desk_01.prefab", true, false),
              "Audit: does not block tagged scenery");
        Check(!IsUntypedSceneryFixture("cd_basecamp_desk_01.prefab", false, true),
              "Audit: does not block identified item");

        // Temple / dungeon mechanism exclusions (targeted tokens only).
        Check(IsExcludedMechanismPrefab("cd_gimmick_temple_fall_pillar_01_static_her_i1.prefab"),
              "Audit: excludes cd_gimmick_temple_fall_pillar_01_static_her_i1");
        Check(IsExcludedMechanismPrefab("gimmick_temple_fall_pillar_01_echo.prefab"),
              "Audit: excludes gimmick_temple_fall_pillar_01_echo");
        Check(IsExcludedMechanismPrefab("shadowtemplepipe_0001_phase00_00/pointcontrol_63_shadowtemplepipe_0001_phase00_00_generated__.prefab"),
              "Audit: excludes shadowtemplepipe pointcontrol generated prefab");
        Check(IsExcludedMechanismPrefab("gimmick_dungeon_break_floor_01.prefab"),
              "Audit: excludes gimmick_dungeon_break_floor");
        Check(!IsExcludedMechanismPrefab("gimmick_boss_landspider_bismuth_pillar_0001.prefab"),
              "Audit: keeps tagged ore pillar allowed");
        Check(!IsExcludedMechanismPrefab("gimmick_collect_iron_ore_01.prefab"),
              "Audit: keeps ordinary ore allowed");
        Check(!IsExcludedMechanismPrefab("gimmick_collect_herb_01.prefab"),
              "Audit: keeps ordinary herb allowed");
        Check(!IsExcludedMechanismPrefab("gimmick_in_dpw_picture_07_grace.prefab"),
              "Audit: keeps collectible echo picture allowed");
        Check(!IsExcludedMechanismPrefab("gimmick_item_basic_onehand_battle.prefab"),
              "Audit: keeps ordinary loot prefab allowed");
        Check(IsExcludedMechanismPrefab("/object/cd_gimmick/00_common/lamp/gimmick_hanglamp_01_pororin_on.prefab"),
              "Audit: excludes gimmick_hanglamp_01_pororin_on");
        Check(IsExcludedMechanismPrefab("/object/cd_gimmick/00_common/lamp/GIMMICK_HANGLAMP_01_on_chain.prefab"),
              "Audit: excludes gimmick_hanglamp_01_on_chain (case-insensitive)");
        Check(IsExcludedMechanismPrefab("/object/cd_gimmick/00_common/box/Gimmick_Basecamp_Warehouse_Box.prefab"),
              "Audit: excludes gimmick_basecamp_warehouse_box (case-insensitive)");
        Check(IsExcludedMechanismPrefab("/object/cd_gimmick/00_common/treasurebox/gimmick_insectstorage_0001_cover.prefab"),
              "Audit: excludes gimmick_insectstorage_0001_cover");
        Check(!IsRealTreasureChestPrefab("/object/cd_gimmick/00_common/treasurebox/gimmick_insectstorage_0001_cover.prefab", false),
              "Audit: gimmick_insectstorage_0001_cover is never a treasure chest");
        Check(!IsExcludedSpawnerPrefab("/object/cd_gimmick/00_common/cart/gimmick_cart_grain_01.prefab") &&
              !IsExcludedMechanismPrefab("/object/cd_gimmick/00_common/cart/gimmick_cart_grain_01.prefab") &&
              !IsRealTreasureChestPrefab("/object/cd_gimmick/00_common/cart/gimmick_cart_grain_01.prefab", false),
              "Audit: gimmick_cart_grain_01 stays out of spawner/mechanism/chest lists (handled as Camp Wagon placed housing)");
        const Item* campWagon = ItemDb::ByPlacedPrefab("gimmick_cart_grain_01");
        Check(campWagon != nullptr && campWagon->HasTag("housing-only"),
              "Audit: gimmick_cart_grain_01 resolves via ByPlacedPrefab to housing-only Camp Wagon");
        Check(!IsExcludedSpawnerPrefab("/object/cd_gimmick/00_common/treasurebox/gimmick_item_dropset_treasurebox_01.prefab") &&
              !IsExcludedMechanismPrefab("/object/cd_gimmick/00_common/treasurebox/gimmick_item_dropset_treasurebox_01.prefab") &&
              IsRealTreasureChestPrefab("/object/cd_gimmick/00_common/treasurebox/gimmick_item_dropset_treasurebox_01.prefab", false),
              "Audit: real treasurebox_01 remains unblocked and recognized as a treasure chest");
        Check(IsExcludedMechanismPrefab("/object/cd_gimmick/00_common/gimmick_jail_metal_spawn_01_docking_wagon_00.prefab"),
              "Audit: excludes gimmick_jail_metal_spawn_01_docking_wagon_00");
        Check(IsExcludedMechanismPrefab("/object/cd_gimmick/breakable/GIMMICK_BREAKABLE_IN_DPF_HANGER_03.prefab"),
              "Audit: excludes gimmick_breakable_in_dpf_hanger_03 (case-insensitive)");
        Check(!IsExcludedMechanismPrefab("Item_kusunsla_hanglamp_01_off"),
              "Audit: keeps Item_kusunsla_hanglamp_01_off allowed");
        Check(!IsExcludedMechanismPrefab("/object/cd_gimmick/breakable/gimmick_breakable_sack_01.prefab"),
              "Audit: keeps gimmick_breakable_sack_01 allowed");
        Check(!IsExcludedMechanismPrefab("/object/cd_gimmick/00_common/collect/mine/gimmick_mine_ironstone_place_01.prefab"),
              "Audit: keeps gimmick_mine_ironstone_place_01 allowed");
        Check(!IsExcludedMechanismPrefab("/object/cd_gimmick/00_common/interior/gimmick_shops_cerealbox_01.prefab"),
              "Audit: keeps gimmick_shops_cerealbox_01 allowed");
        Check(IsExcludedMechanismPrefab("cd_decals_umbra_01.prefab"),
              "Audit: excludes cd_decals_umbra_");
        Check(IsExcludedMechanismPrefab("gimmick_hexe_potspider_01.prefab"),
              "Audit: excludes gimmick_hexe_potspider_");
        Check(IsExcludedMechanismPrefab("gimmick_hexe_soldier_01.prefab"),
              "Audit: excludes gimmick_hexe_soldier_");
        Check(IsExcludedMechanismPrefab("gimmick_temple_enforce_laser_01.prefab"),
              "Audit: excludes gimmick_temple_enforce_laser_");
        Check(!IsExcludedMechanismPrefab("gimmick_gemstone_lamp_0002.prefab"),
              "Audit: keeps gimmick_gemstone_lamp_0002 allowed");

        // Shared hand-only quest-lock helper used by both auto-loot and pet guard.
        Check(IsHandOnlyQuestLockPrefab("gimmick_equip_openclose_helm.prefab"),
              "Audit: quest-lock matches equip_openclose helm");
        Check(IsHandOnlyQuestLockPrefab("gimmick_equip_openclose_cloak.prefab"),
              "Audit: quest-lock matches equip_openclose cloak");
        Check(IsHandOnlyQuestLockPrefab("gimmick_reeddevil_scarecrow_01.prefab"),
              "Audit: quest-lock matches reeddevil");
        Check(!IsHandOnlyQuestLockPrefab("gimmick_equip_onehandsword.prefab"),
              "Audit: quest-lock does not match ordinary equip");
        Check(!IsHandOnlyQuestLockPrefab("gimmick_item_basic_equip.prefab"),
              "Audit: quest-lock does not match ordinary loot gear");

        Check(ShouldBlockFolderEmptyKeyPickup(true, true, false, "gimmick_item_poop_spawn_0001", "Item poop spawner"),
              "Audit: folder empty-key non-coin blocked when TakeUnknownItems=0");
        Check(!ShouldBlockFolderEmptyKeyPickup(true, true, false, "gimmick_item_common_coin_0001", "Item common coin"),
              "Audit: folder empty-key coin allowed when TakeUnknownItems=0");
        Check(!ShouldBlockFolderEmptyKeyPickup(true, true, false, "gimmick_item_common_goldbar_0001", "Crude Gold Bar"),
              "Audit: folder empty-key gold bar allowed when TakeUnknownItems=0");
        Check(!ShouldBlockFolderEmptyKeyPickup(true, true, true, "gimmick_item_basic_onehand_battle", "Item basic autopickup"),
              "Audit: folder empty-key allowed when TakeUnknownItems=1");

        Check(!IsCatchAllowedForCat2(0x05, false), "Audit: unidentified cat2=0x05 catch refused");
        Check(IsCatchAllowedForCat2(0x05, true), "Audit: identified cat2=0x05 catch allowed");
        Check(IsCatchAllowedForCat2(0x09, false), "Audit: cat2=0x09 catch behavior unchanged");

        // Verify CrimsonQoL.nodes.tsv no longer lists gimmick_item_poop_spawn_0001.
        std::string nodesText;
        FILE* nf = std::fopen("mod/data/CrimsonQoL.nodes.tsv", "rb");
        if (!nf) nf = std::fopen("../data/CrimsonQoL.nodes.tsv", "rb");
        if (nf)
        {
            char buf[4096];
            size_t nr = 0;
            while ((nr = std::fread(buf, 1, sizeof buf, nf)) > 0) nodesText.append(buf, nr);
            std::fclose(nf);
            Check(nodesText.find("gimmick_item_poop_spawn_0001") == std::string::npos,
                  "Audit: CrimsonQoL.nodes.tsv excludes gimmick_item_poop_spawn_0001");
        }
    }

    // (c) Collection_Prop_Bottle_0051 (pickup/vouched with DB class container) never marked chest.
    {
        Check(!ShouldRecordKnownChest(false, true), "Audit: pickup/vouched bottle not recorded as known chest");
        Check(!ShouldRecordKnownChest(true, true), "Audit: node marked pickup not recorded as known chest");
        Check(ShouldRecordKnownChest(true, false), "Audit: real container node recorded as known chest");

        Check(!ShouldAutoMarkOpenedChest(false, true, false, 0x05),
              "Audit: non-chest parse never auto-marks opened chest");
        Check(!ShouldAutoMarkOpenedChest(true, true, false, 0x00),
              "Audit: loose pickup (mode 0x00) never auto-marks opened chest");
        Check(ShouldAutoMarkOpenedChest(true, true, false, 0x05),
              "Audit: hand-opened container (mode 0x05) auto-marks opened chest");
        Check(ShouldAutoMarkOpenedChest(true, true, true, 0x00),
              "Audit: mod-opened container mark auto-marks opened chest");
    }

    // (d) Bucket cap skips non-player holder and defers while player holder is unknown.
    {
        struct MockBucket { uint8_t raw[0x30]{}; };
        struct MockActor
        {
            uint8_t raw[0x70]{};
            void SetEid(uint32_t eid)
            {
                std::memcpy(raw + sig::kOff_Ent_Eid, &eid, sizeof eid);
            }
        };
        struct MockHolder
        {
            uint8_t raw[0x30]{};
            void SetOwner(void* actor)
            {
                const uintptr_t p = reinterpret_cast<uintptr_t>(actor);
                std::memcpy(raw + loot::kOff_Inv_Owner, &p, sizeof p);
            }
            void SetBuckets(uintptr_t* arr, uint32_t count)
            {
                const uintptr_t p = reinterpret_cast<uintptr_t>(arr);
                std::memcpy(raw + sig::kOff_Inv_Buckets, &p, sizeof p);
                std::memcpy(raw + sig::kOff_Inv_BucketN, &count, sizeof count);
            }
        };
        MockActor clientActor{}, serverActor{}, npcActor{};
        clientActor.SetEid(0xA0001234u);
        serverActor.SetEid(0xA0001234u);
        npcActor.SetEid(0xB0005678u);

        MockBucket pBag{}, sBag{}, npcBag{};
        uintptr_t pArr[1] = { reinterpret_cast<uintptr_t>(pBag.raw) };
        uintptr_t sArr[1] = { reinterpret_cast<uintptr_t>(sBag.raw) };
        uintptr_t nArr[1] = { reinterpret_cast<uintptr_t>(npcBag.raw) };
        MockHolder playerHolder{}, serverPlayerHolder{}, npcHolder{};
        playerHolder.SetOwner(&clientActor);
        playerHolder.SetBuckets(pArr, 1);
        serverPlayerHolder.SetOwner(&serverActor);
        serverPlayerHolder.SetBuckets(sArr, 1);
        npcHolder.SetOwner(&npcActor);
        npcHolder.SetBuckets(nArr, 1);

        Check(!loot::ShouldApplyCapToHolder(&npcHolder, nullptr),
              "Audit: defers cap application while playerHolder is null");
        Check(!loot::ShouldApplyCapToHolder(&npcHolder, &playerHolder),
              "Audit: skips cap application for non-player holder");
        Check(loot::ShouldApplyCapToHolder(&playerHolder, &playerHolder),
              "Audit: allows cap application for player holder");
        Check(loot::HolderOwnsBucket(&playerHolder, &pBag),
              "Audit: HolderOwnsBucket recognizes player bucket");
        Check(!loot::HolderOwnsBucket(&playerHolder, &npcBag),
              "Audit: HolderOwnsBucket rejects NPC vendor bucket");

        // Dual client + local-server player holders (engine.cpp:5299-5300).
        loot::PlayerHolderSet holders{};
        Check(!holders.MatchesOrAdoptServer(&playerHolder),
              "Audit: PlayerHolderSet defers client holder before SetClient");
        Check(!holders.MatchesOrAdoptServer(&serverPlayerHolder),
              "Audit: PlayerHolderSet defers server holder before SetClient");
        Check(!holders.MatchesOrAdoptServer(&npcHolder),
              "Audit: PlayerHolderSet skips NPC holder before SetClient");

        holders.SetClient(&playerHolder);
        bool adopted = false;
        Check(holders.MatchesOrAdoptServer(&playerHolder, &adopted) && !adopted,
              "Audit: PlayerHolderSet accepts client holder without adopting");
        Check(!holders.MatchesOrAdoptServer(&npcHolder, &adopted) && !adopted,
              "Audit: PlayerHolderSet skips unrelated NPC holder");
        Check(holders.AnyOwnsBucket(&pBag) && !holders.AnyOwnsBucket(&npcBag),
              "Audit: PlayerHolderSet recognizes client bucket and rejects NPC bucket");

        Check(holders.MatchesOrAdoptServer(&serverPlayerHolder, &adopted) && adopted,
              "Audit: PlayerHolderSet adopts matching-owner server player holder");
        Check(holders.Server() == &serverPlayerHolder,
              "Audit: PlayerHolderSet caches adopted server player holder");
        Check(holders.MatchesOrAdoptServer(&serverPlayerHolder, &adopted) && !adopted,
              "Audit: PlayerHolderSet accepts cached server player holder directly");
        Check(holders.AnyOwnsBucket(&sBag),
              "Audit: PlayerHolderSet recognizes server player bucket");
        Check(loot::ShouldApplyCapToHolder(&playerHolder, &playerHolder, &serverPlayerHolder) &&
              loot::ShouldApplyCapToHolder(&serverPlayerHolder, &playerHolder, &serverPlayerHolder) &&
              !loot::ShouldApplyCapToHolder(&npcHolder, &playerHolder, &serverPlayerHolder),
              "Audit: ShouldApplyCapToHolder accepts both player holders and skips NPC");

        // ForgetHolder() -> SetKnownPlayerHolder(nullptr) -> Clear().
        holders.Clear();
        Check(holders.Client() == nullptr && holders.Server() == nullptr && holders.OwnerEid() == 0,
              "Audit: PlayerHolderSet::Clear resets client, server, and ownerEid");
        Check(!holders.MatchesOrAdoptServer(&playerHolder) &&
              !holders.MatchesOrAdoptServer(&serverPlayerHolder) &&
              !holders.AnyOwnsBucket(&pBag) && !holders.AnyOwnsBucket(&sBag),
              "Audit: PlayerHolderSet::Clear rejects both holders and buckets until re-resolved");

        // Explicit SetServer path (BagParse / HandDropParse) + owner-change invalidation.
        MockHolder noOwnerClient{}, noOwnerServer{};
        noOwnerClient.SetBuckets(pArr, 1);
        noOwnerServer.SetBuckets(sArr, 1);
        holders.SetClient(&noOwnerClient, 0xA0001234u);
        holders.SetServer(&noOwnerServer);
        Check(holders.MatchesOrAdoptServer(&noOwnerClient) &&
              holders.MatchesOrAdoptServer(&noOwnerServer) &&
              !holders.MatchesOrAdoptServer(&npcHolder),
              "Audit: explicit SetServer accepts both holders while skipping NPC");
        holders.SetClient(&npcHolder); // different owner EID clears stale server holder
        Check(holders.Server() == nullptr && !holders.MatchesOrAdoptServer(&noOwnerServer),
              "Audit: owner change clears previous server player holder");
    }

    // Stripped-RTTI ClientGimmickActorComponent vtable validation helper
    {
        const uintptr_t fakeComp = 0x100000;
        const uintptr_t cachedVt = 0x145BA3A38ull;
        const uintptr_t otherVt  = 0x145B7C248ull;
        Check(!loot::guards::IsValidGimmickComponent(0, cachedVt, cachedVt, nullptr),
              "Audit: IsValidGimmickComponent rejects null component");
        Check(loot::guards::IsValidGimmickComponent(fakeComp, cachedVt, cachedVt, nullptr),
              "Audit: IsValidGimmickComponent accepts cached vtable when RTTI is stripped");
        Check(!loot::guards::IsValidGimmickComponent(fakeComp, cachedVt, otherVt, nullptr),
              "Audit: IsValidGimmickComponent rejects mismatched vtable when RTTI is stripped");
        Check(!loot::guards::IsValidGimmickComponent(fakeComp, cachedVt, 0, nullptr),
              "Audit: IsValidGimmickComponent rejects zero observed vtable when RTTI is stripped");
        Check(!loot::guards::IsValidGimmickComponent(fakeComp, 0, cachedVt, nullptr),
              "Audit: IsValidGimmickComponent fails closed when both RTTI and cached vtable are absent");
        Check(loot::guards::IsValidGimmickComponent(fakeComp, 0, otherVt, "ClientGimmickActorComponent"),
              "Audit: IsValidGimmickComponent accepts unstripped RTTI match without cached vtable");
        Check(loot::guards::IsValidGimmickComponent(fakeComp, cachedVt, otherVt, "CustomGimmickActorComponent"),
              "Audit: IsValidGimmickComponent accepts unstripped RTTI subclass match");
        Check(!loot::guards::IsValidGimmickComponent(fakeComp, cachedVt, cachedVt, "MovementExpansion"),
              "Audit: IsValidGimmickComponent rejects non-gimmick RTTI even if vtable slot collided");
    }

    // Breakable sack prefab matcher, OffLimits non-loot props, and Chapter 9 regional prefabs
    {
        Check(loot::guards::IsBreakableSackPrefab("/object/cd_gimmick/breakable/gimmick_breakable_ex_dpf_herbsack_02.prefab"),
              "Audit: BreakableSack matches gimmick_breakable_ex_dpf_herbsack_02");
        Check(loot::guards::IsBreakableSackPrefab("/object/cd_gimmick/breakable/gimmick_breakable_sack_13.prefab"),
              "Audit: BreakableSack matches gimmick_breakable_sack_13");
        Check(loot::guards::IsBreakableSackPrefab("/object/cd_gimmick/breakable/gimmick_breakable_shops_cerealsack_01.prefab"),
              "Audit: BreakableSack matches gimmick_breakable_shops_cerealsack_01");
        Check(loot::guards::IsBreakableSackPrefab("/object/cd_gimmick/00_common/interior/gimmick_shops_cerealbasket_01.prefab"),
              "Audit: BreakableSack matches yielding gimmick_shops_cerealbasket_01");
        Check(loot::guards::IsBreakableSackPrefab("/object/cd_gimmick/00_common/gimmick_shops_cerealbox_01.prefab"),
              "Audit: BreakableSack matches yielding gimmick_shops_cerealbox_01");
        Check(loot::guards::IsBreakableSackPrefab("/object/cd_gimmick/00_common/item/gimmick_item_common_cerealstall_0001.prefab"),
              "Audit: BreakableSack matches yielding gimmick_item_common_cerealstall_0001");
        // Uncatalogued Chapter 9 / regional breakable sack variants (works without NodeType*)
        Check(loot::guards::IsBreakableSackPrefab("/object/cd_gimmick/breakable/gimmick_breakable_ex_ch9_floursack_01.prefab") &&
              loot::guards::IsBreakableSackPrefab("/object/cd_gimmick/breakable/gimmick_breakable_ch9_grainsack_02.prefab") &&
              loot::guards::IsBreakableSackPrefab("/object/cd_gimmick/breakable/gimmick_breakable_camp_feedsack_01.prefab") &&
              loot::guards::IsBreakableSackPrefab("/object/cd_gimmick/breakable/gimmick_breakable_ex_ch9_sack_04.prefab"),
              "Audit: BreakableSack matches uncatalogued regional flour/grain/feed/sack variants");
        // Excluded unsafe / empty-yield props
        Check(!loot::guards::IsBreakableSackPrefab("/object/cd_gimmick/00_common/exterior/gimmick_sack_02.prefab") &&
              loot::guards::IsExcludedNonLootPropPrefab("/object/cd_gimmick/00_common/exterior/gimmick_sack_02.prefab"),
              "Audit: excludes carryable job-baggage gimmick_sack_02");
        Check(!loot::guards::IsBreakableSackPrefab("/object/cd_gimmick/breakable/gimmick_enhanced_gunpowdersack_0001.prefab") &&
              loot::guards::IsExcludedNonLootPropPrefab("/object/cd_gimmick/breakable/gimmick_enhanced_gunpowdersack_0001.prefab"),
              "Audit: excludes explosive gimmick_enhanced_gunpowdersack_0001");
        Check(!loot::guards::IsBreakableSackPrefab("/object/cd_gimmick/breakable/gimmick_breakable_baggage_01.prefab") &&
              loot::guards::IsExcludedNonLootPropPrefab("/object/cd_gimmick/breakable/gimmick_breakable_baggage_01.prefab"),
              "Audit: excludes empty-yield gimmick_breakable_baggage_01");
        Check(!loot::guards::IsBreakableSackPrefab("/object/cd_gimmick/breakable/gimmick_breakable_trollbag_01.prefab") &&
              loot::guards::IsExcludedNonLootPropPrefab("/object/cd_gimmick/breakable/gimmick_breakable_trollbag_01.prefab"),
              "Audit: excludes empty-yield gimmick_breakable_trollbag_01");
        Check(!loot::guards::IsBreakableSackPrefab("/object/cd_gimmick/gimmick_in_dpfo_bag_01.prefab") &&
              loot::guards::IsExcludedNonLootPropPrefab("/object/cd_gimmick/gimmick_in_dpfo_bag_01.prefab"),
              "Audit: excludes empty-yield gimmick_in_dpfo_bag_01");
        Check(loot::guards::IsExcludedNonLootPropPrefab("/object/cd_gimmick/gimmick_item_trade_flour_01.prefab") &&
              !loot::guards::IsExcludedNonLootPropPrefab("/object/cd_gimmick/gimmick_item_trade_flour_02.prefab") &&
              !loot::guards::IsExcludedNonLootPropPrefab("/object/cd_gimmick/gimmick_item_trade_flour_03.prefab"),
              "Audit: excludes empty-yield trade_flour_01 while keeping yielding _02/_03 lootable");
        Check(loot::guards::IsExcludedNonLootPropPrefab("/object/cd_gimmick/gimmick_item_collectbundle_0001.prefab") &&
              !loot::guards::IsExcludedNonLootPropPrefab("/object/cd_gimmick/gimmick_item_common_leather_bundle_0001.prefab") &&
              !loot::guards::IsExcludedNonLootPropPrefab("/object/cd_gimmick/gimmick_item_arrowbundle_0001.prefab") &&
              !loot::guards::IsExcludedNonLootPropPrefab("/object/cd_gimmick/gimmick_item_bulletbundle_0001.prefab"),
              "Audit: excludes empty-yield collectbundle while keeping leather/arrow/bullet bundles lootable");
        Check(!loot::guards::IsBreakableSackPrefab("/object/cd_gimmick/gimmick_item_basic_horse_bag.prefab") &&
              !loot::guards::IsExcludedNonLootPropPrefab("/object/cd_gimmick/gimmick_item_basic_horse_bag.prefab"),
              "Audit: preserves yielding gimmick_item_basic_horse_bag as normal loot");
        Check(loot::guards::IsExcludedNonLootPropPrefab("/object/cd_gimmick/gimmick_item_tool_book_0001.prefab") &&
              loot::guards::IsExcludedNonLootPropPrefab("/object/cd_gimmick/gimmick_item_tool_bookstand_0001.prefab") &&
              loot::guards::IsExcludedNonLootPropPrefab("/object/cd_gimmick/gimmick_item_paper_empty.prefab") &&
              !loot::guards::IsExcludedNonLootPropPrefab("/object/cd_gimmick/gimmick_item_tool_helm_0001.prefab") &&
              !loot::guards::IsExcludedNonLootPropPrefab("/object/cd_gimmick/gimmick_item_tool_shield_0001.prefab"),
              "Audit B: excludes empty-yield book/bookstand/paper_empty props while keeping helm/shield yielding props");
        Check(loot::guards::IsProtectedPlacedHousingItem("Item_cd_statue_wooden_horse_01_housing_index0001", "furniture", false) &&
              loot::guards::IsProtectedPlacedHousingItem("Item_cd_products_farm_gate_01_housing_index0001", "furniture", false) &&
              loot::guards::IsProtectedPlacedHousingItem("Item_cd_barnia_obj_pillar_deco_02_housing_index0002", "furniture", false) &&
              loot::guards::IsProtectedPlacedHousingItem("Item_gimmick_in_dpf_carpet_0001", "furniture", false) &&
              !loot::guards::IsProtectedPlacedHousingItem("Item_common_iron_ore", "material", false),
              "Audit B: IsProtectedPlacedHousingItem catches _housing_index and Item_gimmick_in_* while allowing non-housing items");

        FILE* nf = std::fopen("mod/data/CrimsonQoL.nodes.tsv", "rb");
        if (!nf) nf = std::fopen("../data/CrimsonQoL.nodes.tsv", "rb");
        std::string nodesContent;
        if (nf)
        {
            char buf[4096];
            size_t got = 0;
            while ((got = std::fread(buf, 1, sizeof buf, nf)) > 0) nodesContent.append(buf, got);
            std::fclose(nf);
        }
        Check(nodesContent.find("gimmick_breakable_ex_dpf_herbsack_02\t") != std::string::npos &&
              nodesContent.find("gimmick_breakable_sack_13\t") != std::string::npos,
              "Audit: CrimsonQoL.nodes.tsv includes herbsack_02 and sack_13 rows");
    }
}

static void RosterSyncTests()
{
    // 1. Alias table counts & sorted invariants
    constexpr size_t kMountAliasN = sizeof(roster::kMountAliases) / sizeof(roster::kMountAliases[0]);
    constexpr size_t kPetAliasN   = sizeof(roster::kPetAliases) / sizeof(roster::kPetAliases[0]);
    Check(kMountAliasN == 165, "Roster: exactly 165 mount aliases");
    Check(kPetAliasN == 112, "Roster: exactly 112 pet aliases (106 exact + 6 Forest Rabbit coats)");
    bool mSorted = true, pSorted = true;
    for (size_t i = 1; i < kMountAliasN; ++i)
        if (roster::kMountAliases[i - 1].aliasKey >= roster::kMountAliases[i].aliasKey) mSorted = false;
    for (size_t i = 1; i < kPetAliasN; ++i)
        if (roster::kPetAliases[i - 1].aliasKey >= roster::kPetAliases[i].aliasKey) pSorted = false;
    Check(mSorted, "Roster: mount alias table strictly sorted");
    Check(pSorted, "Roster: pet alias table strictly sorted");

    auto hasMount = [](uint32_t sk) { return Checklist::FindMount(sk) != nullptr; };
    auto hasPet   = [](uint32_t sk) { return Checklist::FindPet(sk) != nullptr; };

    // 2. Mount direct hits allowed regardless of mercInfoRow (DLC & base sea turtles)
    {
        bool isMount = false;
        Check(roster::ResolveRosterSynthKey(1004531u, 6u, hasMount, hasPet, &isMount) == (0x81000000u | 1004531u) && isMount,
              "Roster: DLC mount 1004531 direct hit allowed with m=6");
        isMount = false;
        Check(roster::ResolveRosterSynthKey(32300u, 0xFFFFu, hasMount, hasPet, &isMount) == (0x81000000u | 32300u) && isMount,
              "Roster: base sea turtle 32300 direct hit allowed with m=0xFFFF");
        isMount = false;
        Check(roster::ResolveRosterSynthKey(1002041u, 5u, hasMount, hasPet, &isMount) == (0x81000000u | 1002041u) && isMount,
              "Roster: Cloudcart 1002041 direct hit allowed with m=5");
    }

    // 3. Mount aliases allowed strictly for m in {1, 2, 5}
    {
        bool isMount = false;
        Check(roster::ResolveRosterSynthKey(1001173u, 1u, hasMount, hasPet, &isMount) == (0x81000000u | 1001172u) && isMount,
              "Roster: Damiane horse 1001173 aliases to Brianto 1001172 (m=1)");
        isMount = false;
        Check(roster::ResolveRosterSynthKey(32519u, 1u, hasMount, hasPet, &isMount) == (0x81000000u | 2001u) && isMount,
              "Roster: Stefero_Wild 32519 aliases to Fryden 2001 (m=1)");
        isMount = false;
        Check(roster::ResolveRosterSynthKey(1000491u, 5u, hasMount, hasPet, &isMount) == (0x81000000u | 1003912u) && isMount,
              "Roster: Riding_Warthog_1 1000491 aliases to Rock Tusk Warthog 1003912 (m=5)");

        const uint16_t badMountRows[] = { 0u, 3u, 4u, 6u, 7u, 8u, 9u, 0xFFFFu };
        for (uint16_t badM : badMountRows)
        {
            Check(roster::ResolveRosterSynthKey(1001173u, badM, hasMount, hasPet) == 0u,
                  "Roster: mount alias rejected outside m in {1,2,5}");
        }

        // 8 explicitly excluded mount rows must be rejected even with m=1 or m=5
        const uint32_t excludedMounts[] = { 1001893u, 30271u, 1004016u, 1004017u, 1004018u, 1004019u, 1004020u, 1003748u };
        for (uint32_t ex : excludedMounts)
        {
            Check(roster::ResolveRosterSynthKey(ex, 1u, hasMount, hasPet) == 0u &&
                  roster::ResolveRosterSynthKey(ex, 5u, hasMount, hasPet) == 0u,
                  "Roster: flagged boss/battle-boar/bandit mount alias excluded");
        }
    }

    // 4. Pet direct hits & aliases allowed strictly for m == 9
    {
        bool isMount = true;
        Check(roster::ResolveRosterSynthKey(1000296u, 9u, hasMount, hasPet, &isMount) == (0x82000000u | 1000296u) && !isMount,
              "Roster: Long-Haired Cat 1000296 direct hit allowed (m=9)");
        isMount = true;
        Check(roster::ResolveRosterSynthKey(1000368u, 9u, hasMount, hasPet, &isMount) == (0x82000000u | 1000368u) && !isMount,
              "Roster: Brown Dog 1000368 direct hit allowed (m=9)");
        for (uint32_t rc = 1004055u; rc <= 1004060u; ++rc)
        {
            isMount = true;
            Check(roster::ResolveRosterSynthKey(rc, 9u, hasMount, hasPet, &isMount) == (0x82000000u | 30001u) && !isMount,
                  "Roster: Forest Rabbit coat variant aliases to 30001 (m=9)");
        }
        const uint16_t badPetRows[] = { 0u, 1u, 5u, 7u, 8u, 11u, 12u, 13u, 14u, 15u, 18u, 19u, 0xFFFFu };
        for (uint16_t badM : badPetRows)
        {
            Check(roster::ResolveRosterSynthKey(1000296u, badM, hasMount, hasPet) == 0u &&
                  roster::ResolveRosterSynthKey(1000368u, badM, hasMount, hasPet) == 0u &&
                  roster::ResolveRosterSynthKey(1004055u, badM, hasMount, hasPet) == 0u,
                  "Roster: pet direct/alias strictly rejected when m != 9");
        }
    }

    // 5. All 14 new Group A pets present in Checklist, LocPack, and CrimsonQoL.itemicons.tsv
    {
        const uint32_t groupA[14] = {
            1000368u, 1002271u, 1000369u, 1000370u, 1000371u, 1002900u, 1001855u, 1001856u,
            1000335u, 1000336u, 1000338u, 1002899u, 1001853u, 1001854u
        };
        FILE* f = std::fopen("mod/data/CrimsonQoL.itemicons.tsv", "rb");
        if (!f) f = std::fopen("../data/CrimsonQoL.itemicons.tsv", "rb");
        std::string iconsText;
        if (f)
        {
            char buf[4096];
            size_t got = 0;
            while ((got = std::fread(buf, 1, sizeof buf, f)) > 0) iconsText.append(buf, got);
            std::fclose(f);
        }
        for (uint32_t pk : groupA)
        {
            const uint32_t sk = 0x82000000u | pk;
            Check(Checklist::FindPet(sk) != nullptr, "Roster: Group A pet loaded in Checklist::Pets");
            char needle[32];
            snprintf(needle, sizeof needle, "\n%u\tcd_portrait_petimage_", sk);
            Check(iconsText.find(needle) != std::string::npos, "Roster: Group A pet present in CrimsonQoL.itemicons.tsv");
        }
        Check(LocPack::Load("en"), "Roster: LocPack eng loaded for Group A check");
        const auto* ashen = LocPack::FindPet(0x82000000u | 1000335u);
        const auto* grey  = LocPack::FindPet(0x82000000u | 1001853u);
        const auto* brown = LocPack::FindPet(0x82000000u | 1000368u);
        Check(ashen && ashen->name == "Ashen Cat", "Roster: 1000335 eng name Ashen Cat");
        Check(grey && grey->name == "Grey Cat", "Roster: 1001853 eng name Grey Cat");
        Check(brown && brown->name == "Brown Dog", "Roster: 1000368 eng name Brown Dog");
    }

    // 6. Strictly additive ownership semantics via Checklist::ObserveOwnedKeys
    {
        const uint32_t manualMount = 0x81000000u | 2005u;    // Noomont (manually checked, NOT in roster)
        const uint32_t rosterMount = 0x81000000u | 1003120u; // Herspia (in roster)
        const uint32_t rosterPet   = 0x82000000u | 1000368u; // Brown Dog (in roster)
        Checklist::SetManual(manualMount, 1);
        Check(Checklist::IsOwned(manualMount), "Roster: manually checked mount starts owned");
        const uint32_t batch[2] = { rosterMount, rosterPet };
        const int added1 = Checklist::ObserveOwnedKeys(batch, 2);
        Check(added1 == 2, "Roster: ObserveOwnedKeys marks 2 new roster entries");
        Check(Checklist::IsOwned(rosterMount) && Checklist::IsOwned(rosterPet),
              "Roster: observed mount and pet are now owned");
        Check(Checklist::IsOwned(manualMount),
              "Roster: additive-only keeps manually checked mount absent from roster");
        const int added2 = Checklist::ObserveOwnedKeys(batch, 2);
        Check(added2 == 0, "Roster: repeat ObserveOwnedKeys is idempotent");
    }

    // 7. UserManager helper decoder on real v2.07.03 +0x79CB20 machine bytes
    {
        const uint8_t helperV20703[] = {
            0x48, 0x89, 0x54, 0x24, 0x10, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0xDA,
            0xC7, 0x44, 0x24, 0x20, 0x00, 0x00, 0x00, 0x00,
            0x48, 0x8B, 0x0D, 0x74, 0xDA, 0x90, 0x06,
            0x48, 0x8B, 0x49, 0x30,
            0xE8, 0x1B, 0xB3, 0x28, 0x00
        };
        uint64_t umRva = 0;
        Check(compat::ExtractUserManagerGlobalFromHelper(helperV20703, sizeof helperV20703, 0x79CB20ull, &umRva) &&
              umRva == 0x70AA5B0ull,
              "Compat: ExtractUserManagerGlobalFromHelper decodes +0x70AA5B0 on v2.07.03 bytes");
    }
}

static void KnowledgeSyncTests()
{
    // 1. Table counts, strict sorting, and disjointness
    constexpr size_t kSingleN   = sizeof(knowledge::kSingleKnowledgeToItem) / sizeof(knowledge::kSingleKnowledgeToItem[0]);
    constexpr size_t kMultiN    = sizeof(knowledge::kMultiKnowledgeItems) / sizeof(knowledge::kMultiKnowledgeItems[0]);
    constexpr size_t kMultiKeyN = sizeof(knowledge::kMultiKnowledgeKeys) / sizeof(knowledge::kMultiKnowledgeKeys[0]);
    Check(kSingleN == 1350, "Knowledge: exactly 1350 single-key 1-to-1 items (base + dlc_01 + Visione_Chip + bank permits)");
    Check(kMultiN == 33, "Knowledge: exactly 33 multi-page ALL-required items");
    Check(kMultiKeyN == 161, "Knowledge: exactly 161 required keys across 33 multi-page items");

    bool sSorted = true;
    for (size_t i = 1; i < kSingleN; ++i)
        if (knowledge::kSingleKnowledgeToItem[i - 1].knowledgeKey >= knowledge::kSingleKnowledgeToItem[i].knowledgeKey)
            sSorted = false;
    Check(sSorted, "Knowledge: single-key table strictly sorted by knowledgeKey");

    bool mSorted = true;
    size_t multiSum = 0;
    for (size_t i = 0; i < kMultiN; ++i)
    {
        if (i > 0 && knowledge::kMultiKnowledgeItems[i - 1].itemKey >= knowledge::kMultiKnowledgeItems[i].itemKey)
            mSorted = false;
        multiSum += knowledge::kMultiKnowledgeItems[i].count;
    }
    Check(mSorted && multiSum == kMultiKeyN, "Knowledge: multi-key table strictly sorted and contiguous");

    // 2. All 5 colliding keys (including 1006904) are strictly excluded
    {
        const uint32_t colliding[5] = { 1002741u, 1002333u, 1003098u, 1000532u, 1006904u };
        for (uint32_t ck : colliding)
            Check(knowledge::LookupSingleItemKey(ck) == 0u, "Knowledge: colliding key absent from single table");
        const auto res = knowledge::ResolveLearnedKnowledgeItemKeys(colliding, 5);
        Check(res.empty(), "Knowledge: all 5 colliding keys (incl. 1006904) resolve to 0 items");
    }

    // 3. Knowledge_Collection_Prop_* keys are strictly excluded
    {
        const uint32_t props[3] = { 1000212u, 1000239u, 1000335u };
        for (uint32_t pk : props)
            Check(knowledge::LookupSingleItemKey(pk) == 0u, "Knowledge: Knowledge_Collection_Prop_* absent from single table");
        const auto res = knowledge::ResolveLearnedKnowledgeItemKeys(props, 3);
        Check(res.empty(), "Knowledge: Knowledge_Collection_Prop_* keys resolve to 0 items");
    }

    // 4. Valid single-key mappings across recipe/book/poster/abyss-gear/keepsake
    {
        Check(knowledge::LookupSingleItemKey(15009u)   == 80003u,   "Knowledge: recipe-food 15009 -> 80003 (Recipe_FruitTea)");
        Check(knowledge::LookupSingleItemKey(1003840u) == 1002712u, "Knowledge: recipe-abyss-gear 1003840 -> 1002712");
        Check(knowledge::LookupSingleItemKey(1000129u) == 1001066u, "Knowledge: book 1000129 -> 1001066 (Ziane_Diary)");
        Check(knowledge::LookupSingleItemKey(1003534u) == 1002141u, "Knowledge: poster 1003534 -> 1002141 (NoticePaper_Her_LostCow)");
        Check(knowledge::LookupSingleItemKey(1000346u) == 1002526u, "Knowledge: keepsake 1000346 -> 1002526 (Memo_Serkis_Piece_1)");
        Check(knowledge::LookupSingleItemKey(1005872u) == 1005709u, "Knowledge: dlc_01 recipe-food 1005872 -> 1005709 (Recipe_Parboiled_Seafood)");
        Check(knowledge::LookupSingleItemKey(1000698u) == 1001762u, "Knowledge: bank permit 1000698 -> 1001762 (License_Operation_HernandBank)");
        Check(knowledge::LookupSingleItemKey(1005384u) == 1004546u, "Knowledge: bank permit 1005384 -> 1004546 (License_Operation_CopperPaperBank)");
        Check(knowledge::LookupSingleItemKey(1005707u) == 1005384u, "Knowledge: book_folktales_CassiusMorten 1005707 -> 1005384 unaffected by bank permit knowledgeKey 1005384");
    }

    // 5. Multi-reward ALL-required rule (partial vs complete)
    {
        // Scholarstone_Book_I (1004393): requires 1005101 + 1005102
        const uint32_t partialBook[1]  = { 1005101u };
        const uint32_t completeBook[2] = { 1005102u, 1005101u };
        Check(knowledge::ResolveLearnedKnowledgeItemKeys(partialBook, 1).empty(),
              "Knowledge: multi-page book partial keys do not match");
        const auto fullBook = knowledge::ResolveLearnedKnowledgeItemKeys(completeBook, 2);
        Check(fullBook.size() == 1 && fullBook[0] == 1004393u,
              "Knowledge: multi-page book complete keys match 1004393");

        // Recipe_Book_OneHandWeapon_IV (1002089): requires 1000724 + 1003076
        const uint32_t partialRec[1]  = { 1000724u };
        const uint32_t completeRec[2] = { 1000724u, 1003076u };
        Check(knowledge::ResolveLearnedKnowledgeItemKeys(partialRec, 1).empty(),
              "Knowledge: multi-reward recipe book partial keys do not match");
        const auto fullRec = knowledge::ResolveLearnedKnowledgeItemKeys(completeRec, 2);
        Check(fullRec.size() == 1 && fullRec[0] == 1002089u,
              "Knowledge: multi-reward recipe book complete keys match 1002089");

        // CraftingRecipe_Kuku_Pot_Backpack_Book (1002129): 8 non-colliding keys (1003098 excluded)
        const uint32_t partialKuku[8] = {
            1000426u, 1003034u, 1003094u, 1003095u, 1003096u, 1003097u, 1003270u, 1003098u // missing 1003271
        };
        const uint32_t completeKuku[8] = {
            1000426u, 1003034u, 1003094u, 1003095u, 1003096u, 1003097u, 1003270u, 1003271u
        };
        Check(knowledge::ResolveLearnedKnowledgeItemKeys(partialKuku, 8).empty(),
              "Knowledge: 1002129 requires all 8 non-colliding keys (colliding 1003098 does not substitute)");
        const auto fullKuku = knowledge::ResolveLearnedKnowledgeItemKeys(completeKuku, 8);
        Check(fullKuku.size() == 1 && fullKuku[0] == 1002129u,
              "Knowledge: 1002129 matches when all 8 non-colliding keys are learned");

        // Recipe_Book_LeatherArmor_IV (1000433): requires 1001190 + 1003356 (regression)
        const uint32_t partialLeather[1]  = { 1001190u };
        const uint32_t completeLeather[2] = { 1001190u, 1003356u };
        Check(knowledge::ResolveLearnedKnowledgeItemKeys(partialLeather, 1).empty(),
              "Knowledge: 1000433 (Recipe_Book_LeatherArmor_IV) partial key does not match");
        const auto fullLeather = knowledge::ResolveLearnedKnowledgeItemKeys(completeLeather, 2);
        Check(fullLeather.size() == 1 && fullLeather[0] == 1000433u,
              "Knowledge: 1000433 (Recipe_Book_LeatherArmor_IV) still maps from {1001190, 1003356}");
    }

    // 6. Pure resolver ignores 0, unknown keys, null/empty, and deduplicates output
    {
        Check(knowledge::ResolveLearnedKnowledgeItemKeys(nullptr, 5).empty(),
              "Knowledge: null input returns empty");
        const uint32_t noisy[8] = { 0u, 15009u, 999999999u, 15009u, 1000346u, 0u, 1000346u, 1002741u };
        const auto res = knowledge::ResolveLearnedKnowledgeItemKeys(noisy, 8);
        Check(res.size() == 2 && res[0] == 80003u && res[1] == 1002526u,
              "Knowledge: ignores 0/unknown/colliding and deduplicates sorted itemKeys");
    }

    // 7. DecodeManagerSetterAndClear on real v2.07.03 KnowledgeInfoManager slot[2]/slot[3] bytes
    {
        const uint8_t slot2V20703[8]  = { 0x48, 0x89, 0x0D, 0x49, 0xDB, 0x90, 0x04, 0xC3 };
        const uint8_t slot3V20703[12] = { 0x48, 0xC7, 0x05, 0x35, 0xDB, 0x90, 0x04, 0x00, 0x00, 0x00, 0x00, 0xC3 };
        uint64_t knwRva = 0;
        Check(compat::DecodeManagerSetterAndClear(slot2V20703, sizeof slot2V20703, 0x279D610ull,
                                                  slot3V20703, sizeof slot3V20703, 0x279D620ull, &knwRva) &&
              knwRva == 0x70AB160ull,
              "Compat: DecodeManagerSetterAndClear decodes +0x70AB160 on v2.07.03 bytes");

        uint8_t slot3Mismatch[12] = { 0x48, 0xC7, 0x05, 0x36, 0xDB, 0x90, 0x04, 0x00, 0x00, 0x00, 0x00, 0xC3 };
        Check(!compat::DecodeManagerSetterAndClear(slot2V20703, sizeof slot2V20703, 0x279D610ull,
                                                   slot3Mismatch, sizeof slot3Mismatch, 0x279D620ull, &knwRva),
              "Compat: DecodeManagerSetterAndClear fails closed on slot2/slot3 target mismatch");
    }

    // 8. Strictly additive Checklist::ObserveOwnedKeys integration
    {
        const uint32_t kManualMissing = 1002141u; // NoticePaper_Her_LostCow (forced missing)
        const uint32_t kAutoItem      = 1002526u; // Memo_Serkis_Piece_1
        Checklist::SetManual(kManualMissing, 0);
        const uint32_t batch[2] = { kManualMissing, kAutoItem };
        const int added1 = Checklist::ObserveOwnedKeys(batch, 2);
        Check(added1 == 1, "Knowledge: ObserveOwnedKeys counts only auto transition (not manual=0)");
        Check(!Checklist::IsOwned(kManualMissing) && Checklist::IsOwned(kAutoItem),
              "Knowledge: ObserveOwnedKeys respects manual=0 override while marking auto item owned");
        Check(Checklist::ObserveOwnedKeys(batch, 2) == 0,
              "Knowledge: repeat ObserveOwnedKeys is idempotent");
        Checklist::SetManual(kManualMissing, -1);
    }
}

static void WorldMapOverlayFixTests()
{
    // 1. Self-referential crafting tooltip segment skip (PT-BR, EN, fallback, non-self-ref, substring guard)
    {
        const std::string ptSrc =
            "Fabricar: Mesa de Encantamento (Espada dos Mortos G\xC3\xA9lidos x1, Min\xC3\xA9rio de Ferro x2) ; "
            "Mesa de Encantamento (Espada dos Mortos G\xC3\xA9lidos x1, Min\xC3\xA9rio de Ferro x3)|"
            "Local no mapa: Mundo (1 ponto, ex: -12817, -283)|"
            "Recuperar apos perder: Gorio (Skoghorn Equipment Shop)";
        const std::string ptPick = MapOverlayUtil::SelectTooltipSourceSegment(
            ptSrc, "Chillfallen Sword", "Espada dos Mortos G\xC3\xA9lidos", "Espada dos Mortos G\xC3\xA9lidos");
        Check(ptPick == "Local no mapa: Mundo (1 ponto, ex: -12817, -283)",
              "WorldMap tooltip: skips PT-BR self-referential Mesa de Encantamento to next obtainment segment");

        const std::string enSrc =
            "Craft: Enchanting Table (Chillfallen Sword x1, Iron Ore x2)|"
            "World location: World (1 spot, e.g.: -12817, -283)";
        const std::string enPick = MapOverlayUtil::SelectTooltipSourceSegment(
            enSrc, "Chillfallen Sword", "Espada dos Mortos G\xC3\xA9lidos", "Chillfallen Sword");
        Check(enPick == "World location: World (1 spot, e.g.: -12817, -283)",
              "WorldMap tooltip: skips EN self-referential Enchanting Table recipe");

        const std::string mesaOnly =
            "Fabricar: Mesa de Encantamento (Espada Rara x1, Min\xC3\xA9rio de Ferro x2)";
        const std::string fallbackPick = MapOverlayUtil::SelectTooltipSourceSegment(
            mesaOnly, "Rare Sword", "Espada Rara", "Espada Rara");
        Check(fallbackPick == mesaOnly,
              "WorldMap tooltip: falls back to segment 0 when Mesa recipe is the only segment");

        const std::string realCraft =
            "Fabricar: Forja (Min\xC3\xA9rio de Ferro x3, Madeira x1)|Loja: Ferreiro";
        const std::string craftPick = MapOverlayUtil::SelectTooltipSourceSegment(
            realCraft, "Iron Blade", "L\xC3\xA2mina de Ferro", "L\xC3\xA2mina de Ferro");
        Check(craftPick == "Fabricar: Forja (Min\xC3\xA9rio de Ferro x3, Madeira x1)",
              "WorldMap tooltip: keeps genuine non-self-referential crafting recipe");

        const std::string subGuard =
            "Craft: Forge (Iron Ring x1, Gold Ore x2)|Shop: Vendor";
        const std::string subPick = MapOverlayUtil::SelectTooltipSourceSegment(
            subGuard, "Ring", "Anel", "Ring");
        Check(subPick == "Craft: Forge (Iron Ring x1, Gold Ore x2)",
              "WorldMap tooltip: short name 'Ring' does not false-match 'Iron Ring x1'");
    }

    // 2. Screen-space dedup & per-itemKey winner selection
    {
        using C = MapOverlayUtil::MapPinCandidate;
        std::vector<C> cands = {
            // Same itemKey 13810: followed at 400m must beat closer unfollowed at 116m and 137m
            { 0, 13810, PinKind::Collectible, false, 116.0f, 300.0f, 300.0f },
            { 1, 13810, PinKind::Collectible, false, 137.0f, 340.0f, 300.0f },
            { 2, 13810, PinKind::Collectible, true,  400.0f, 500.0f, 300.0f },
            // Same itemKey 9999 (unfollowed): closest (50m) must beat 180m
            { 3, 9999,  PinKind::Collectible, false, 180.0f, 100.0f, 200.0f },
            { 4, 9999,  PinKind::Collectible, false,  50.0f, 180.0f, 200.0f },
            // Distinct real chests (itemKey == 0) far apart must NOT collapse into one
            { 5, 0,     PinKind::Chest,       false,  60.0f, 700.0f, 400.0f },
            { 6, 0,     PinKind::Chest,       false,  90.0f, 760.0f, 400.0f },
            // Overlapping road chest dots within 14px of idx 5 must collapse
            { 7, 0,     PinKind::Chest,       false,  65.0f, 706.0f, 403.0f },
            // Different PinKind (Collectible) right next to chest idx 5 must stay
            { 8, 8888,  PinKind::Collectible, false,  62.0f, 703.0f, 402.0f },
            // Followed chest right next to idx 5 must NEVER be dropped by dedup
            { 9, 0,     PinKind::Chest,       true,  120.0f, 702.0f, 401.0f },
        };
        const std::vector<size_t> sel = MapOverlayUtil::SelectWorldMapPins(cands, 14.0f, 500);
        auto hasIdx = [&](size_t idx) {
            return std::find(sel.begin(), sel.end(), idx) != sel.end();
        };
        Check(hasIdx(2) && !hasIdx(0) && !hasIdx(1),
              "WorldMap pins: followed pin wins over closer unfollowed pins of same itemKey");
        Check(hasIdx(4) && !hasIdx(3),
              "WorldMap pins: closest unfollowed pin wins for duplicate itemKey");
        Check(hasIdx(9) && hasIdx(6),
              "WorldMap pins: distinct itemKey==0 chests far apart stay separate and followed chest survives");
        Check(!hasIdx(5) && !hasIdx(7),
              "WorldMap pins: overlapping unfollowed chests within 14px of followed chest collapse");
        Check(hasIdx(8),
              "WorldMap pins: different PinKind near a chest is not dropped by same-kind clustering");
    }

    // 3. Auto-pin eligibility predicate (guards::ShouldAutoPinWorldEntity)
    {
        using ml::loot::guards::AutoPinInput;
        using ml::loot::guards::ShouldAutoPinWorldEntity;

        AutoPinInput realChest{};
        realChest.isRealChest = true;
        realChest.worldDropOrChest = true;
        realChest.distance = 8.0f;
        Check(ShouldAutoPinWorldEntity(realChest),
              "AutoPin: allows real unopened chest");

        AutoPinInput staticParentChest = realChest;
        staticParentChest.hasParent = true;
        staticParentChest.parentIsLiving = false;
        Check(ShouldAutoPinWorldEntity(staticParentChest),
              "AutoPin: allows real chest parented to a static non-living prop");

        AutoPinInput openedChest = realChest;
        openedChest.isOpened = true;
        Check(!ShouldAutoPinWorldEntity(openedChest),
              "AutoPin: rejects already-opened chest");

        AutoPinInput breakableClutter = realChest;
        breakableClutter.isBreakable = true;
        Check(!ShouldAutoPinWorldEntity(breakableClutter),
              "AutoPin: rejects breakable barrel/crate/sack clutter");

        AutoPinInput livingParentChest = realChest;
        livingParentChest.hasParent = true;
        livingParentChest.parentIsLiving = true;
        Check(!ShouldAutoPinWorldEntity(livingParentChest),
              "AutoPin: rejects container attached to living creature/caravan");

        AutoPinInput groundDrop{};
        groundDrop.isMissingItem = true;
        groundDrop.worldDropOrChest = true;
        groundDrop.distance = 6.0f;
        Check(ShouldAutoPinWorldEntity(groundDrop),
              "AutoPin: allows unparented missing ground drop");

        AutoPinInput wornGear = groundDrop;
        wornGear.isWorn = true;
        Check(!ShouldAutoPinWorldEntity(wornGear),
              "AutoPin: rejects worn NPC/player gear");

        AutoPinInput livingEnt = groundDrop;
        livingEnt.isLiving = true;
        Check(!ShouldAutoPinWorldEntity(livingEnt),
              "AutoPin: rejects living creature");

        AutoPinInput corpseEnt = groundDrop;
        corpseEnt.isCorpse = true;
        Check(!ShouldAutoPinWorldEntity(corpseEnt),
              "AutoPin: rejects corpse");

        AutoPinInput parentedCargo = groundDrop;
        parentedCargo.hasParent = true;
        Check(!ShouldAutoPinWorldEntity(parentedCargo),
              "AutoPin: rejects moving cargo attached to a parent entity");

        AutoPinInput wasOnMe = groundDrop;
        wasOnMe.wasOnMe = true;
        Check(!ShouldAutoPinWorldEntity(wasOnMe),
              "AutoPin: rejects weapon recently on player (WasOnMe)");

        AutoPinInput tooClose = groundDrop;
        tooClose.distance = 0.20f;
        tooClose.minRange = 0.35f;
        Check(!ShouldAutoPinWorldEntity(tooClose),
              "AutoPin: rejects entity within cfg.minRange (on player body)");

        // 4. Strict treasure-chest allow-list (IsRealTreasureChestPrefab + ShouldAutoPinWorldEntity)
        using ml::loot::guards::IsRealTreasureChestPrefab;
        auto chestWithPrefab = [&](const char* prefab, bool isBreakable = false) {
            AutoPinInput in{};
            in.isRealChest = true;
            in.isBreakable = isBreakable;
            in.worldDropOrChest = true;
            in.distance = 10.0f;
            in.prefab = prefab;
            return ShouldAutoPinWorldEntity(in);
        };

        // Reported town/road junk props must all be rejected
        Check(!chestWithPrefab("/object/cd_gimmick/00_common/breakable/gimmick_breakable_baggage_01.prefab"),
              "AutoPin allow-list: rejects Breakable baggage node");
        Check(!chestWithPrefab("/object/cd_gimmick/00_common/ex/gimmick_ex_dpf_straw_06.prefab"),
              "AutoPin allow-list: rejects Background straw node");
        Check(!chestWithPrefab("/object/cd_gimmick/00_common/tableset/gimmick_tableset_food_02.prefab"),
              "AutoPin allow-list: rejects Tableset food node");
        Check(!chestWithPrefab("gimmick_breakable_sack_02"),
              "AutoPin allow-list: rejects Breakable sack even when breaks=0");
        Check(!chestWithPrefab("gimmick_box_barrel_01"),
              "AutoPin allow-list: rejects ambient barrel");
        Check(!chestWithPrefab("gimmick_box_close_02"),
              "AutoPin allow-list: rejects generic box_close crate");
        Check(!chestWithPrefab("/object/cd_gimmick/00_common/interior/dff/gimmick_in_dff_chest_07.prefab"),
              "AutoPin allow-list: rejects interior decorative in_dff_chest");
        Check(!chestWithPrefab("/object/cd_gimmick/00_common/interior/dff/gimmick_in_dff_chest_07_cover.prefab"),
              "AutoPin allow-list: rejects chest _cover lid sub-entity");
        Check(!chestWithPrefab("gimmick_collection_prop_chest_0001"),
              "AutoPin allow-list: rejects housing collection_prop_chest (handled as Missing collectible)");
        Check(!chestWithPrefab("gimmick_chestnut_tree_01"),
              "AutoPin allow-list: rejects chestnut substring false positive");
        Check(!chestWithPrefab("TreasureMap_TreasureBuried"),
              "AutoPin allow-list: rejects treasure map item");
        Check(!chestWithPrefab(""),
              "AutoPin allow-list: rejects empty/unnamed prefab");

        // Genuine unopened treasure/reward chests must be accepted
        Check(chestWithPrefab("gimmick_item_dropset_treasurebox_01"),
              "AutoPin allow-list: accepts gimmick_item_dropset_treasurebox_01");
        Check(chestWithPrefab("gimmick_box_donation_reward_weapon_01"),
              "AutoPin allow-list: accepts gimmick_box_donation_reward_weapon_01");
        Check(chestWithPrefab("/object/cd_gimmick/00_common/gimmick_treasure_chest_01.prefab"),
              "AutoPin allow-list: accepts uncatalogued world treasure_chest prefab");
        Check(chestWithPrefab("/object/cd_gimmick/00_common/gimmick_chest_01.prefab"),
              "AutoPin allow-list: accepts uncatalogued world _chest prefab");
        Check(chestWithPrefab("gimmick_strongbox_01"),
              "AutoPin allow-list: accepts strongbox prefab");
        Check(!IsRealTreasureChestPrefab("gimmick_box_donation_reward_coin_01", true),
              "AutoPin allow-list: rejects breakable reward box when breaks=1");
    }
}

static void FeatureBlockQ1Q2Q3Tests(const std::wstring& appdata)
{
    (void)appdata;
    // === Q1: Exclusive "Loot only missing collection items" pure decision logic ===
    {
        Config cfg;
        cfg.classRule["furniture"] = 0; // class turned off
        cfg.minValueCopper = 50000;     // high copper floor
        cfg.classRule["currency"] = 1;

        Item normalMissing{};
        normalMissing.key = 1001499;
        normalMissing.stringKey = "Brown_TwoHandled_Jar";
        normalMissing.name = "Brown Two-Handled Jar";
        normalMissing.klass = "furniture";
        normalMissing.value = 10;

        Item learnedRecipe{};
        learnedRecipe.key = 1003001;
        learnedRecipe.stringKey = "Recipe_Sample";
        learnedRecipe.name = "Sample Recipe";
        learnedRecipe.klass = "recipe";
        learnedRecipe.value = 100000;

        Rules::OnlyMissingContext ctx{};
        ctx.onlyMissingMode = true;
        ctx.catalogReady = true;
        ctx.inCatalog = true;
        ctx.isMissing = true;
        Check(Rules::DecideWithCollectionFilter(normalMissing, cfg, ctx).loot,
              "Q1: onlyMissingMode loots missing catalog item even when class is off and below value floor");

        ctx.isMissing = false;
        const Rules::Verdict ownedV = Rules::DecideWithCollectionFilter(learnedRecipe, cfg, ctx);
        Check(!ownedV.loot && std::strcmp(ownedV.rule, "already in collection") == 0,
              "Q1: onlyMissingMode skips already-owned / learned recipe item");

        // Active Pinned Goal ingredient allowed when autoLootGoals is on, skipped when off
        ctx.allowGoals = true;
        ctx.isGoalNeed = true;
        Check(Rules::DecideWithCollectionFilter(learnedRecipe, cfg, ctx).loot,
              "Q1: onlyMissingMode allows active Pinned Goal ingredient when autoLootGoals is on");
        ctx.allowGoals = false;
        Check(!Rules::DecideWithCollectionFilter(learnedRecipe, cfg, ctx).loot,
              "Q1: onlyMissingMode skips goal ingredient when autoLootGoals is off");

        // Item outside catalog (key==0 or not in catalog) is skipped
        ctx.inCatalog = false;
        ctx.isMissing = true;
        ctx.isGoalNeed = false;
        const Rules::Verdict uncatV = Rules::DecideWithCollectionFilter(normalMissing, cfg, ctx);
        Check(!uncatV.loot && std::strcmp(uncatV.rule, "not in collection catalog") == 0,
              "Q1: onlyMissingMode skips items outside Checklist catalog");

        // Currency follows normal Currency class rule when owned
        Item copper{};
        copper.key = 1;
        copper.stringKey = "Money_Copper";
        copper.name = "Copper";
        copper.klass = "currency";
        copper.value = 1;
        ctx.inCatalog = true;
        ctx.isMissing = false;
        cfg.minValueCopper = 0;
        Check(Rules::DecideWithCollectionFilter(copper, cfg, ctx).loot,
              "Q1: owned currency still follows enabled Currency class rule");
        cfg.classRule["currency"] = 0;
        Check(!Rules::DecideWithCollectionFilter(copper, cfg, ctx).loot,
              "Q1: owned currency is skipped when Currency class rule is off");

        // Hard safety guards must NEVER be overridden by onlyMissingMode
        ctx.inCatalog = true;
        ctx.isMissing = true;
        ctx.allowGoals = true;
        ctx.isGoalNeed = true;

        Item questIt = normalMissing;
        questIt.tags = " quest ";
        Check(!Rules::DecideWithCollectionFilter(questIt, cfg, ctx).loot,
              "Q1: hard safety refuses quest item even if missing");

        Item devIt = normalMissing;
        devIt.klass = "dev";
        Check(!Rules::DecideWithCollectionFilter(devIt, cfg, ctx).loot,
              "Q1: hard safety refuses dev item even if missing");

        Item protIt = normalMissing;
        protIt.tags = " housing-only ";
        Check(!Rules::DecideWithCollectionFilter(protIt, cfg, ctx).loot,
              "Q1: hard safety refuses protected housing-only item even if missing");

        Config neverCfg = cfg;
        neverCfg.itemRule[normalMissing.key] = -1;
        Check(!Rules::DecideWithCollectionFilter(normalMissing, neverCfg, ctx).loot,
              "Q1: hard safety refuses explicit item Never override");

        Config tagNeverCfg = cfg;
        Item herbIt = normalMissing;
        herbIt.tags = " herb ";
        tagNeverCfg.tagRule["herb"] = -1;
        Check(!Rules::DecideWithCollectionFilter(herbIt, tagNeverCfg, ctx).loot,
              "Q1: hard safety refuses explicit tag Never rule");

        // Catalog not ready safely falls back to normal Rules::Decide
        Rules::OnlyMissingContext notReady{};
        notReady.onlyMissingMode = true;
        notReady.catalogReady = false;
        notReady.inCatalog = false;
        notReady.isMissing = false;
        Config allowCfg;
        Check(Rules::DecideWithCollectionFilter(learnedRecipe, allowCfg, notReady).loot,
              "Q1: falls back to Rules::Decide when Checklist catalog is not ready");
    }

    // === Q2: Confirmed dev exclusion + legitimate dev exceptions + no-source filter ===
    {
        Check(Checklist::IsCatalogReady(), "Q2: Checklist catalog is ready");
        Check(static_cast<int>(Checklist::Catalog().size()) == 8267,
              "Q2: Checklist catalog denominator is 8267 after excluding 117 confirmed dev/QA/cut items");

        // Confirmed dev/QA/cut items excluded
        Check(!Checklist::IsInCatalog(1002710), "Q2: excludes Dev_QA0 profiling placeholder");
        Check(!Checklist::IsInCatalog(1006180), "Q2: excludes dev_ocean_qa1 TEMP placeholder");
        Check(!Checklist::IsInCatalog(250999),  "Q2: excludes blank-name dev test axe");
        Check(!Checklist::IsInCatalog(1006828), "Q2: excludes internal Empty_Helm dummy");
        Check(!Checklist::IsInCatalog(410011),  "Q2: excludes internal boss clone weapon");
        Check(!Checklist::IsInCatalog(1006632), "Q2: excludes internal Weddingattire dummy");

        // Legitimate obtainable player items mistakenly tagged class=="dev" kept
        Check(Checklist::IsInCatalog(1001725), "Q2: keeps legitimate Trade_Cheese_PackedInVehicle");
        Check(Checklist::IsInCatalog(19994),   "Q2: keeps legitimate Abyss_InfiniteStat_Sp3");
        Check(Checklist::IsInCatalog(1005447), "Q2: keeps legitimate Test_OneHandSpeargun (Harpoon Gun)");

        // Persisted checklist rows for excluded dev keys are never deleted on save/reload
        Checklist::SetManual(1006828, 1);
        Check(Checklist::Save(true), "Q2: Checklist::Save preserves excluded dev key row");
        Checklist::Load(false);
        Check(Checklist::StateOf(1006828).manual == 1,
              "Q2: persisted owned row for excluded dev item is retained on disk");
        Checklist::SetManual(1006828, -1);
        Checklist::Save(true);

        // No-source filter interaction (including mode 9 override)
        const std::string emptySrc;
        const std::string shopSrc = "Loja: Ugmon (Hernand Trade Manager)";
        const std::string questSrc = "Missao: A Wider World";
        Check(Checklist::PassesSourceFilter(emptySrc, 0, false),
              "Q2: all-sources with hideNoSource=false shows items without source");
        Check(!Checklist::PassesSourceFilter(emptySrc, 0, true),
              "Q2: all-sources with hideNoSource=true hides items without source");
        Check(Checklist::PassesSourceFilter(shopSrc, 0, true),
              "Q2: all-sources with hideNoSource=true keeps sourced items");
        Check(Checklist::PassesSourceFilter(emptySrc, 9, true),
              "Q2: mode 9 ('No source listed') overrides hideNoSource=true and shows unsourced items");
        Check(!Checklist::PassesSourceFilter(shopSrc, 9, true),
              "Q2: mode 9 ('No source listed') still excludes sourced items");
        Check(Checklist::PassesSourceFilter(shopSrc, 1, true) && !Checklist::PassesSourceFilter(questSrc, 1, true),
              "Q2: mode 1 ('Shops') matches shop sources and rejects quest sources");
    }

    // === Q3: Storage panel clamping, default fallback, and #OPT12 persistence ===
    {
        // Default fallback on 1280x720
        const auto def720 = MapOverlayUtil::ComputeStoragePanelRect(1280.0f, 720.0f, 1.0f, -1.0f, -1.0f, -1.0f, -1.0f);
        Check(def720.w >= 160.0f && def720.h >= 180.0f &&
              def720.x >= 8.0f && def720.y >= 8.0f &&
              def720.x + def720.w <= 1280.0f - 8.0f + 0.01f &&
              def720.y + def720.h <= 720.0f - 8.0f + 0.01f,
              "Q3: default fallback on 1280x720 stays fully on-screen with usable size");

        // Off-screen and invalid saved coordinates clamp cleanly on 1280x720
        const auto off720 = MapOverlayUtil::ComputeStoragePanelRect(1280.0f, 720.0f, 1.0f, 1.5f, 2.0f, 0.01f, 5.0f);
        Check(off720.w >= 160.0f && off720.w <= 1280.0f - 16.0f &&
              off720.h >= 180.0f && off720.h <= 720.0f - 16.0f &&
              off720.x >= 8.0f && off720.x + off720.w <= 1280.0f - 8.0f + 0.01f &&
              off720.y >= 8.0f && off720.y + off720.h <= 720.0f - 8.0f + 0.01f,
              "Q3: off-screen/tiny/oversized saved geometry clamps inside 1280x720 viewport");

        // NaN inputs fall back cleanly to default formula
        const float qnan = std::numeric_limits<float>::quiet_NaN();
        const auto nanRect = MapOverlayUtil::ComputeStoragePanelRect(1920.0f, 1080.0f, 1.0f, qnan, qnan, qnan, qnan);
        const auto def1080 = MapOverlayUtil::ComputeStoragePanelRect(1920.0f, 1080.0f, 1.0f, -1.0f, -1.0f, -1.0f, -1.0f);
        Check(std::fabs(nanRect.x - def1080.x) < 0.01f && std::fabs(nanRect.y - def1080.y) < 0.01f &&
              std::fabs(nanRect.w - def1080.w) < 0.01f && std::fabs(nanRect.h - def1080.h) < 0.01f,
              "Q3: NaN saved geometry falls back identically to default formula");

        // Round-trip normalize -> compute
        float nx = 0, ny = 0, nw = 0, nh = 0;
        MapOverlayUtil::NormalizeStoragePanelRect(1920.0f, 1080.0f, 400.0f, 200.0f, 320.0f, 480.0f, nx, ny, nw, nh);
        const auto rt = MapOverlayUtil::ComputeStoragePanelRect(1920.0f, 1080.0f, 1.0f, nx, ny, nw, nh);
        Check(std::fabs(rt.x - 400.0f) < 0.5f && std::fabs(rt.y - 200.0f) < 0.5f &&
              std::fabs(rt.w - 320.0f) < 0.5f && std::fabs(rt.h - 480.0f) < 0.5f,
              "Q3: NormalizeStoragePanelRect -> ComputeStoragePanelRect round-trips accurately");

        // Persistence round-trip via MapPins (#OPT12)
        RadarOptions orig = MapPins::GetOptions();
        RadarOptions modOpt = orig;
        modOpt.autoLootOnlyMissing = true;
        modOpt.hideNoSourceItems   = true;
        modOpt.storagePosX         = 0.25f;
        modOpt.storagePosY         = 0.15f;
        modOpt.storageSizeW        = 0.20f;
        modOpt.storageSizeH        = 0.45f;
        MapPins::SetOptions(modOpt);
        Check(MapPins::Save(true), "Q3/Q1/Q2: MapPins::Save writes #OPT12 cleanly");
        MapPins::Load();
        const RadarOptions loaded = MapPins::GetOptions();
        Check(loaded.autoLootOnlyMissing && loaded.hideNoSourceItems &&
              std::fabs(loaded.storagePosX - 0.25f) < 0.001f &&
              std::fabs(loaded.storagePosY - 0.15f) < 0.001f &&
              std::fabs(loaded.storageSizeW - 0.20f) < 0.001f &&
              std::fabs(loaded.storageSizeH - 0.45f) < 0.001f,
              "Q3/Q1/Q2: MapPins::Load restores #OPT12 options and storage geometry");

        // Reset restores sentinel -1.0f values cleanly
        modOpt.storagePosX = modOpt.storagePosY = modOpt.storageSizeW = modOpt.storageSizeH = -1.0f;
        modOpt.autoLootOnlyMissing = false;
        modOpt.hideNoSourceItems = false;
        MapPins::SetOptions(modOpt);
        MapPins::Save(true);
        MapPins::Load();
        const RadarOptions resetLoaded = MapPins::GetOptions();
        Check(!resetLoaded.autoLootOnlyMissing && !resetLoaded.hideNoSourceItems &&
              resetLoaded.storagePosX < 0.0f && resetLoaded.storagePosY < 0.0f &&
              resetLoaded.storageSizeW < 0.0f && resetLoaded.storageSizeH < 0.0f,
              "Q3: reset sentinel -1.0f persists cleanly across Save/Load");
        MapPins::SetOptions(orig);
        MapPins::Save(true);
    }
}

static void V1673Tests(const std::wstring& /*appdata*/)
{
    printf("\n[v1.6.73] DLC blueprints, Personal Storage bugs/insects, outdoor braziers, World Map auto-pins toggle\n");

    // 1. All 18 row == -1 DLC Abyss Blueprints resolve cleanly via Knowledge_Recipe_* fallback
    {
        static constexpr uint32_t kDlcBlueprints[18] = {
            1006090u, 1006091u, 1006092u, 1006093u, 1006094u, 1006095u,
            1006096u, 1006097u, 1006098u, 1006099u, 1006100u, 1006101u,
            1006102u, 1006103u, 1006104u, 1006105u, 1006106u, 1006107u,
        };
        int resolved = 0;
        for (uint32_t k : kDlcBlueprints)
        {
            const Item* it = ItemDb::Find(k);
            if (!it || it->row != -1 || Checklist::IsHiddenDevItem(*it)) continue;
            const std::string knowName = "Knowledge_" + it->stringKey;
            const char* itemKeyStr = ml::knowledge::ResolveRecipeKnowledgeStringKey(knowName.c_str());
            if (!itemKeyStr) continue;
            const Item* byStr = ItemDb::ByStringKey(itemKeyStr);
            if (byStr && byStr->key == k && ml::knowledge::IsRecipeKnowledgeTargetClass(byStr->klass.c_str()))
                ++resolved;
        }
        Check(resolved == 18, "v1.6.73: all 18 row==-1 DLC Abyss Blueprints resolve cleanly via Knowledge_Recipe_*");
        Check(ml::knowledge::ResolveRecipeKnowledgeStringKey("Knowledge_Collection_Prop_Chair_01") == nullptr,
              "v1.6.73: Knowledge_Collection_Prop_* never matches recipe knowledge fallback");
        Check(ml::knowledge::ResolveRecipeKnowledgeStringKey("Knowledge_Permit_Her_Furniture") == nullptr,
              "v1.6.73: non-Recipe Knowledge_* keys never match recipe knowledge fallback");
    }

    // 2. Personal Storage: 3 legendary golden bugs + 4 DLC insects route to World & Materials > Fish & Insects
    {
        static constexpr uint32_t kGoldenBugs[3] = { 1004845u, 1004846u, 1004847u };
        int goldenOk = 0;
        for (uint32_t k : kGoldenBugs)
        {
            const Item* it = ItemDb::Find(k);
            if (it && Checklist::IsLegendaryGoldenBug(*it) &&
                Checklist::CategoryOf(*it) == ChecklistCat::Materials &&
                Checklist::SubCategoryOf(*it) == 2)
                ++goldenOk;
        }
        Check(goldenOk == 3, "v1.6.73: all 3 legendary golden bugs route to World & Materials > Fish & Insects");

        static constexpr uint32_t kDlcInsects[4] = { 1006478u, 1006190u, 1006479u, 1006480u };
        int dlcInsectsOk = 0;
        for (uint32_t k : kDlcInsects)
        {
            const Item* it = ItemDb::Find(k);
            if (!it) continue;
            const int liveRow = ItemDb::GameRow(*it);
            if (liveRow >= 0 && ItemDb::ByRow(liveRow) == it &&
                Checklist::CategoryOf(*it) == ChecklistCat::Materials &&
                Checklist::SubCategoryOf(*it) == 2)
                ++dlcInsectsOk;
        }
        Check(dlcInsectsOk == 4, "v1.6.73: all 4 DLC insects resolve via live rows and route to Fish & Insects");
    }

    // 3. Outdoor decorative stone & metal braziers protected from auto-loot
    {
        static constexpr uint32_t kProtectedBraziers[12] = {
            1004623u, 1004624u, 1004625u, 1004626u, 1004627u, 1004628u, // 6 base metal braziers
            1006417u, 1006418u, 1007020u, 1006431u, 1006432u, 1006433u, // 6 DLC stone braziers
        };
        Config cfg;
        cfg.lootFurniture = true;
        cfg.tagRule["furniture"] = 1;
        cfg.tagRule["light"] = 1;
        Rules::OnlyMissingContext missCtx;
        missCtx.onlyMissingMode = true;
        missCtx.catalogReady    = true;
        missCtx.inCatalog       = true;
        missCtx.isMissing       = true;
        missCtx.allowGoals      = true;
        missCtx.isGoalNeed      = true;

        int blockedAll = 0;
        for (uint32_t k : kProtectedBraziers)
        {
            const Item* it = ItemDb::Find(k);
            if (!it) continue;
            const Rules::Verdict d = Rules::Decide(*it, cfg);
            const Rules::Verdict a = Rules::ExplicitAlways(*it, cfg);
            const Rules::Verdict m = Rules::DecideWithCollectionFilter(*it, cfg, missCtx);
            const bool hard = Rules::IsHardSafetyRefused(*it, d);
            if (!d.loot && !a.loot && !m.loot && hard)
                ++blockedAll;
        }
        Check(blockedAll == 12, "v1.6.73: all 12 stone & metal braziers blocked under Furniture, Tag Always, and Only-Missing");

        Check(ml::loot::guards::IsExcludedOutdoorBrazierPrefab("/00_common/item/gimmick_item_lamp_brazier_02_on.prefab"),
              "v1.6.73: outdoor brazier prefab is excluded");
        Check(ml::loot::guards::IsExcludedOutdoorBrazierPrefab("/00_common/item/gimmick_item_lamp_dungeon_firepot_01_on.prefab"),
              "v1.6.73: dungeon stone firepot brazier prefab is excluded");
        Check(!ml::loot::guards::IsExcludedOutdoorBrazierPrefab("/00_common/item/recipe_item_lamp_firepot_01_on.prefab"),
              "v1.6.73: brazier blueprint recipe prefab is not blocked");

        // Legitimate blueprints, candles, and torches remain lootable
        const Item* bpBrazier = ItemDb::Find(1004645u); // Blueprint: Tripod Brazier
        const Item* candle    = ItemDb::Find(1001593u); // Twin Candles
        const Item* torch     = ItemDb::Find(1004629u); // Tripod Guide Torch
        Check(bpBrazier && Rules::Decide(*bpBrazier, cfg).loot && !Rules::IsHardSafetyRefused(*bpBrazier, Rules::Decide(*bpBrazier, cfg)),
              "v1.6.73: Blueprint: Tripod Brazier remains lootable");
        Check(candle && Rules::Decide(*candle, cfg).loot,
              "v1.6.73: collectible Twin Candles remains lootable when Furniture is on");
        Check(torch && Rules::Decide(*torch, cfg).loot,
              "v1.6.73: Tripod Guide Torch is not false-positived by brazier guard");
    }

    // 4. World Map auto-pins non-destructive show/hide toggle + persistence
    {
        const RadarOptions defOpt{};
        Check(defOpt.mapShowAutoPins, "v1.6.73: RadarOptions::mapShowAutoPins defaults to true");

        Check(MapOverlayUtil::ShouldShowWorldMapPin(PinKind::Chest, false, true), "auto-pin Chest visible when showAutoPins=true");
        Check(!MapOverlayUtil::ShouldShowWorldMapPin(PinKind::Chest, false, false), "auto-pin Chest hidden when showAutoPins=false");
        Check(!MapOverlayUtil::ShouldShowWorldMapPin(PinKind::Resource, false, false), "auto-pin Resource hidden when showAutoPins=false");
        Check(!MapOverlayUtil::ShouldShowWorldMapPin(PinKind::Creature, false, false), "auto-pin Creature hidden when showAutoPins=false");
        Check(!MapOverlayUtil::ShouldShowWorldMapPin(PinKind::Collectible, false, false), "auto-pin Collectible hidden when showAutoPins=false");
        Check(MapOverlayUtil::ShouldShowWorldMapPin(PinKind::Custom, false, false), "manual Custom pin stays visible when showAutoPins=false");
        Check(MapOverlayUtil::ShouldShowWorldMapPin(PinKind::Chest, true, false), "followed auto-pin stays visible when showAutoPins=false");

        const RadarOptions orig = MapPins::GetOptions();
        const uint32_t chestId  = MapPins::AddPin(111.0f, 10.0f, 222.0f, PinKind::Chest, 0, "Test Chest Pin");
        const uint32_t customId = MapPins::AddPin(133.0f, 10.0f, 244.0f, PinKind::Custom, 0, "Test Custom Pin");

        RadarOptions hidden = orig;
        hidden.mapShowAutoPins = false;
        MapPins::SetOptions(hidden);
        Check(MapPins::Save(true), "v1.6.73: MapPins::Save persists mapShowAutoPins=false");
        MapPins::Load();
        const RadarOptions afterHide = MapPins::GetOptions();
        MapPin foundChest{}, foundCustom{};
        Check(!afterHide.mapShowAutoPins, "v1.6.73: MapPins::Load restores mapShowAutoPins=false");
        Check(MapPins::FindPin(chestId, &foundChest) && MapPins::FindPin(customId, &foundCustom),
              "v1.6.73: hiding auto-pins does NOT delete saved auto-pins or custom pins from disk");

        // Destructive ClearAutoPins still deletes Chest pin while keeping Custom pin
        MapPins::ClearAutoPins();
        Check(!MapPins::FindPin(chestId, &foundChest) && MapPins::FindPin(customId, &foundCustom),
              "v1.6.73: ClearAutoPins still deletes auto-pins while keeping Custom pins");

        MapPins::RemovePin(customId);
        MapPins::SetOptions(orig);
        MapPins::Save(true);
    }

    // 5. dlc_01 unhandled gimmick prefab exclusions (spawner, mechanisms, non-loot chests)
    {
        using namespace ml::loot::guards;
        Check(IsExcludedSpawnerPrefab("/object/cd_gimmick/00_common/ships/gimmick_ship_crew_mercenary_spawner_01.prefab"),
              "v1.6.73: excludes gimmick_ship_crew_mercenary_spawner_01");
        Check(IsExcludedMechanismPrefab("/object/cd_gimmick/00_common/ships/gimmick_bigship_storage_door_0001.prefab"),
              "v1.6.73: excludes gimmick_bigship_storage_door_0001");
        Check(IsExcludedMechanismPrefab("/object/cd_gimmick/00_common/ships/gimmick_bigship_storage_door_set_0001.prefab"),
              "v1.6.73: excludes gimmick_bigship_storage_door_set_0001");
        Check(IsExcludedMechanismPrefab("/object/cd_gimmick/00_common/gimmick_slidingame_door_01_cover_l.prefab"),
              "v1.6.73: excludes gimmick_slidingame_door_01_cover_l");
        Check(IsExcludedMechanismPrefab("/object/cd_gimmick/00_common/gimmick_slidingame_door_01_cover_r.prefab"),
              "v1.6.73: excludes gimmick_slidingame_door_01_cover_r");
        Check(IsExcludedNonLootPropPrefab("/object/cd_gimmick/00_common/gimmick_ocean_chest_0001.prefab"),
              "v1.6.73: excludes gimmick_ocean_chest_0001 as non-loot prop");
        Check(IsExcludedNonLootPropPrefab("/object/cd_gimmick/00_common/interior/dff/gimmick_in_dff_chest_06_index0002.prefab"),
              "v1.6.73: excludes gimmick_in_dff_chest_06_index0002 as non-loot prop");
        Check(IsExcludedNonLootPropPrefab("/object/cd_gimmick/00_common/interior/dff/gimmick_in_dff_chest_06_index0003.prefab"),
              "v1.6.73: excludes gimmick_in_dff_chest_06_index0003 as non-loot prop");
        Check(!IsRealTreasureChestPrefab("/object/cd_gimmick/00_common/gimmick_ocean_chest_0001.prefab", false),
              "v1.6.73: IsRealTreasureChestPrefab rejects gimmick_ocean_chest_0001 even when isBreakable=false");
        Check(!IsRealTreasureChestPrefab("/object/cd_gimmick/00_common/interior/dff/gimmick_in_dff_chest_06_index0002.prefab", false),
              "v1.6.73: IsRealTreasureChestPrefab rejects gimmick_in_dff_chest_06_index0002");
        Check(IsRealTreasureChestPrefab("/object/cd_gimmick/00_common/treasurebox/gimmick_treasurebox_01.prefab", false),
              "v1.6.73: IsRealTreasureChestPrefab still allows genuine treasure boxes");
        Check(!IsRealTreasureChestPrefab("/object/cd_gimmick/00_common/interior/dff/gimmick_box_chest_02.prefab", false),
              "IsRealTreasureChestPrefab rejects respawning interior camp gimmick_box_chest_02");
        Check(!IsRealTreasureChestPrefab("/object/cd_gimmick/00_common/interior/dff/gimmick_box_chest_02_cover.prefab", false),
              "IsRealTreasureChestPrefab rejects gimmick_box_chest_02_cover");
        Check(!IsRealTreasureChestPrefab("/object/cd_gimmick/00_common/interior/dff/gimmick_box_chest_shelter_01.prefab", false),
              "IsRealTreasureChestPrefab rejects gimmick_box_chest_shelter_01");
        Check(IsRealTreasureChestPrefab("/object/cd_gimmick/00_common/item/gimmick_item_dropset_treasurebox_01.prefab", false),
              "IsRealTreasureChestPrefab still allows one-time dropset treasurebox_01");

        char cleanBuf[128] = {};
        NodeDb::CleanPrefabDisplayName("/object/cd_gimmick/00_common/interior/dff/gimmick_box_chest_02.prefab", cleanBuf, sizeof cleanBuf);
        Check(std::strcmp(cleanBuf, "Chest 02") == 0,
              "CleanPrefabDisplayName collapses gimmick_box_chest_02 raw path to 'Chest 02'");
        NodeDb::CleanPrefabDisplayName("/object/cd_gimmick/00_common/interior/dff/gimmick_box_chest_shelter_01.prefab", cleanBuf, sizeof cleanBuf);
        Check(std::strcmp(cleanBuf, "Chest") == 0,
              "CleanPrefabDisplayName collapses gimmick_box_chest_shelter_01 raw path to 'Chest'");
        NodeDb::CleanPrefabDisplayName("Solas Plate Gloves", cleanBuf, sizeof cleanBuf);
        Check(std::strcmp(cleanBuf, "Solas Plate Gloves") == 0,
              "CleanPrefabDisplayName leaves normal item display names unchanged");
        NodeDb::CleanPrefabDisplayName("Treasure Chest", cleanBuf, sizeof cleanBuf);
        Check(std::strcmp(cleanBuf, "Treasure Chest") == 0,
              "CleanPrefabDisplayName leaves normal 'Treasure Chest' label unchanged");
    }

    // 6. Strict UTF-8 Roman-numeral table key validation (5 Goblin_Merchant_Fabric_*_Ⅲ/Ⅳ/Ⅵ iteminfo rows)
    {
        struct RomanRow { uint32_t key; const char* utf8Key; };
        static constexpr RomanRow kRomanRows[5] = {
            { 1000186u, "Goblin_Merchant_Fabric_Armor_\xE2\x85\xA2" }, // Ⅲ
            { 1000283u, "Goblin_Merchant_Fabric_Cloak_\xE2\x85\xA3" }, // Ⅳ
            { 1000189u, "Goblin_Merchant_Fabric_Armor_\xE2\x85\xA5" }, // Ⅵ
            { 1000284u, "Goblin_Merchant_Fabric_Cloak_\xE2\x85\xA5" }, // Ⅵ
            { 1000187u, "Goblin_Merchant_Fabric_Armor_\xE2\x85\xA3" }, // Ⅳ
        };
        char out[128] = {};
        int matched = 0;
        for (const RomanRow& rr : kRomanRows)
        {
            if (mem::ValidateTableKeyCString(rr.utf8Key, out, sizeof out) &&
                std::strcmp(out, rr.utf8Key) == 0)
            {
                const Item* it = ItemDb::ByStringKey(out);
                if (it && it->key == rr.key) ++matched;
            }
        }
        Check(matched == 5, "v1.6.73: ValidateTableKeyCString accepts all 5 UTF-8 Roman-numeral Goblin_Merchant_Fabric keys and matches ItemDb");
        Check(mem::ValidateTableKeyCString("Arrow", out, sizeof out) && std::strcmp(out, "Arrow") == 0,
              "v1.6.73: ValidateTableKeyCString accepts standard printable ASCII key");
        // Reject invalid/random >= 0x80 bytes, non-Roman UTF-8, truncated sequences, and control bytes
        Check(!mem::ValidateTableKeyCString("", out, sizeof out),
              "v1.6.73: ValidateTableKeyCString rejects empty string");
        Check(!mem::ValidateTableKeyCString("Bad\x80Key", out, sizeof out),
              "v1.6.73: ValidateTableKeyCString rejects lone 0x80 byte");
        Check(!mem::ValidateTableKeyCString("Bad\xFFKey", out, sizeof out),
              "v1.6.73: ValidateTableKeyCString rejects random 0xFF byte");
        Check(!mem::ValidateTableKeyCString("Bad\xC3\xA9Key", out, sizeof out),
              "v1.6.73: ValidateTableKeyCString rejects non-Roman 2-byte UTF-8");
        Check(!mem::ValidateTableKeyCString("Bad\xE2\x85\x9F", out, sizeof out),
              "v1.6.73: ValidateTableKeyCString rejects byte below U+2160 Roman range");
        Check(!mem::ValidateTableKeyCString("Bad\xE2\x85\xC0", out, sizeof out),
              "v1.6.73: ValidateTableKeyCString rejects byte above U+217F Roman range");
        Check(!mem::ValidateTableKeyCString("Bad\xE2\x85", out, sizeof out),
              "v1.6.73: ValidateTableKeyCString rejects truncated 3-byte UTF-8 sequence");
        Check(!mem::ValidateTableKeyCString("Bad\x01Key", out, sizeof out),
              "v1.6.73: ValidateTableKeyCString rejects control byte");
        char tiny[6] = {};
        Check(!mem::ValidateTableKeyCString("ABC\xE2\x85\xA2", tiny, sizeof tiny),
              "v1.6.73: ValidateTableKeyCString rejects mid-UTF-8 buffer truncation");
    }
}

static void PamtDdsLz4Tests()
{
    printf("\n[PAMT/LZ4 DDS] raw LZ4 block decoder & 128+LZ4 DDS header assembly\n");
    using namespace ml::gui::pamt;

    // 1. Clean raw LZ4 round-trip: literals + non-overlapping match + overlapping RLE + final literals
    const uint8_t lz4Good[] = {
        0x42, 'A', 'B', 'C', 'D', 0x04, 0x00, // "ABCD" + "ABCDAB" (10)
        0x16, 'Z', 0x01, 0x00,                 // "Z" + "ZZZZZZZZZZ" (11)
        0x20, '!', '?'                         // "!?" (2) -> total 23
    };
    const char expected23[] = "ABCDABCDABZZZZZZZZZZZ!?";
    uint8_t outBuf[32] = {};
    Check(DecompressLz4Block(lz4Good, sizeof lz4Good, outBuf, 23) &&
          std::memcmp(outBuf, expected23, 23) == 0,
          "PAMT/LZ4: decodes literals, non-overlapping match, and overlapping RLE cleanly");

    // 2. Exact output size check (reject under-sized and over-sized dstLen)
    Check(!DecompressLz4Block(lz4Good, sizeof lz4Good, outBuf, 22),
          "PAMT/LZ4: rejects under-sized output buffer");
    Check(!DecompressLz4Block(lz4Good, sizeof lz4Good, outBuf, 24),
          "PAMT/LZ4: rejects over-sized expected output size");

    // 3. Truncated input rejection
    const uint8_t truncLitExt[]  = { 0xF0, 0xFF };
    const uint8_t truncLitBody[] = { 0x40, 'A', 'B' };
    const uint8_t truncOffset[]  = { 0x10, 'A', 0x01 };
    const uint8_t truncMatchEx[] = { 0x1F, 'A', 0x01, 0x00, 0xFF };
    Check(!DecompressLz4Block(truncLitExt,  sizeof truncLitExt,  outBuf, 32), "PAMT/LZ4: rejects truncated literal length extension");
    Check(!DecompressLz4Block(truncLitBody, sizeof truncLitBody, outBuf, 4),  "PAMT/LZ4: rejects truncated literal body");
    Check(!DecompressLz4Block(truncOffset,  sizeof truncOffset,  outBuf, 8),  "PAMT/LZ4: rejects truncated 1-byte match offset");
    Check(!DecompressLz4Block(truncMatchEx, sizeof truncMatchEx, outBuf, 32), "PAMT/LZ4: rejects truncated match length extension");

    // 4. Invalid match-offset rejection (offset == 0 and offset > di)
    const uint8_t badOffZero[] = { 0x10, 'A', 0x00, 0x00 };
    const uint8_t badOffPast[] = { 0x20, 'A', 'B', 0x05, 0x00 };
    Check(!DecompressLz4Block(badOffZero, sizeof badOffZero, outBuf, 5), "PAMT/LZ4: rejects zero match offset");
    Check(!DecompressLz4Block(badOffPast, sizeof badOffPast, outBuf, 6), "PAMT/LZ4: rejects match offset beyond emitted output");

    // Helper to build a valid DDS header (DXT5)
    auto makeDxt5Header = [](uint32_t w, uint32_t h, uint32_t pol) {
        std::vector<uint8_t> hdr(kDdsHeaderSize, 0);
        std::memcpy(hdr.data(), "DDS ", 4);
        const uint32_t dwSize = 124u;
        const uint32_t fourCC = 0x35545844u; // DXT5
        std::memcpy(hdr.data() + 4,  &dwSize, 4);
        std::memcpy(hdr.data() + 12, &h,      4);
        std::memcpy(hdr.data() + 16, &w,      4);
        std::memcpy(hdr.data() + 20, &pol,    4);
        std::memcpy(hdr.data() + 84, &fourCC, 4);
        return hdr;
    };

    // 5. compSize == origSize passthrough (uncompressed 256x256 DXT5)
    {
        std::vector<uint8_t> raw = makeDxt5Header(256, 256, 65536);
        raw.resize(kDdsHeaderSize + 65536, 0x5Au);
        std::vector<uint8_t> assembled;
        Check(AssemblePamtDdsPayload(1, static_cast<uint32_t>(raw.size()), static_cast<uint32_t>(raw.size()),
                                     raw.data(), raw.size(), assembled) &&
              assembled == raw,
              "PAMT/LZ4: compSize == origSize passthrough preserves bytes identically");
    }

    // 6. 512x512 DXT5 128+LZ4 assembly (itemicon_gachaimage_recipepaper_01/_00/_treasurebos_00 layout)
    {
        constexpr uint32_t kPayload = 262144u;
        constexpr uint32_t kOrig    = kDdsHeaderSize + kPayload; // 262,272
        std::vector<uint8_t> hdr = makeDxt5Header(512, 512, kPayload);
        std::vector<uint8_t> comp = hdr;
        // 16 literal bytes + match(offset=16, len=262128) => exactly 262,144 bytes
        comp.push_back(0xFF); // litLen = 15+, matchLen = 15+4+...
        comp.push_back(1);    // litLen = 16
        for (uint8_t b = 0; b < 16; ++b) comp.push_back(static_cast<uint8_t>(0xA0u + b));
        comp.push_back(16);   // offset low = 16
        comp.push_back(0);    // offset high = 0
        uint32_t rem = (kPayload - 16u) - 19u; // 262,109
        while (rem >= 255u) { comp.push_back(255u); rem -= 255u; }
        comp.push_back(static_cast<uint8_t>(rem));

        std::vector<uint8_t> assembled;
        Check(AssemblePamtDdsPayload(1, static_cast<uint32_t>(comp.size()), kOrig,
                                     comp.data(), comp.size(), assembled),
              "PAMT/LZ4: 512x512 DXT5 128+LZ4 payload assembles cleanly");
        Check(assembled.size() == kOrig && std::memcmp(assembled.data(), hdr.data(), kDdsHeaderSize) == 0,
              "PAMT/LZ4: preserves 128-byte DDS header verbatim");
        bool bodyOk = (assembled.size() == kOrig);
        for (size_t i = 0; i < kPayload && bodyOk; ++i)
            if (assembled[kDdsHeaderSize + i] != static_cast<uint8_t>(0xA0u + (i & 15u))) bodyOk = false;
        Check(bodyOk, "PAMT/LZ4: decompressed 262,144-byte DXT5 body matches expected blocks");

        // Unexpected compType with compSize < origSize must fail cleanly
        Check(!AssemblePamtDdsPayload(2, static_cast<uint32_t>(comp.size()), kOrig,
                                      comp.data(), comp.size(), assembled) && assembled.empty(),
              "PAMT/LZ4: rejects unexpected compType != 1 when compSize < origSize");

        // Mismatched dwPitchOrLinearSize or bad magic rejected
        std::vector<uint8_t> badPol = comp;
        const uint32_t wrongPol = 65536u;
        std::memcpy(badPol.data() + 20, &wrongPol, 4);
        Check(!AssemblePamtDdsPayload(1, static_cast<uint32_t>(badPol.size()), kOrig,
                                      badPol.data(), badPol.size(), assembled),
              "PAMT/LZ4: rejects mismatched dwPitchOrLinearSize in DDS header");
        std::vector<uint8_t> badMagic = comp;
        badMagic[0] = 'X';
        Check(!AssemblePamtDdsPayload(1, static_cast<uint32_t>(badMagic.size()), kOrig,
                                      badMagic.data(), badMagic.size(), assembled),
              "PAMT/LZ4: rejects invalid DDS magic");
    }
}

static void V170ProfilesAndModesTests(const std::wstring& appdata)
{
    printf("\n[v1.7.0] Named Playthrough Profiles, ConfigVersion=10 Modes, Global UI Split, 5-entry .cqol Compat\n");

    const std::wstring ccDir = appdata + L"\\CrimsonQoL";
    CreateDirectoryW(ccDir.c_str(), nullptr);

    auto writeTextW = [](const std::wstring& p, const std::string& s) -> bool {
        FILE* f = _wfopen(p.c_str(), L"wb");
        if (!f) return false;
        const bool ok = s.empty() || fwrite(s.data(), 1, s.size(), f) == s.size();
        fclose(f);
        return ok;
    };

    // 1. Paths profile sanitization, "Default" root, named profile subfolder, CRUD, and empty LOCALAPPDATA fallback
    {
        Check(Paths::CleanProfileName("").empty(), "Paths: empty profile name rejected");
        Check(Paths::CleanProfileName("   ").empty(), "Paths: whitespace-only profile name rejected");
        Check(Paths::CleanProfileName("..").empty(), "Paths: '..' traversal rejected");
        Check(Paths::CleanProfileName("../evil").empty(), "Paths: '../evil' traversal rejected");
        Check(Paths::CleanProfileName("..\\evil").empty(), "Paths: '..\\evil' traversal rejected");
        Check(Paths::CleanProfileName("a..b").empty(), "Paths: interior '..' rejected");
        Check(Paths::CleanProfileName("foo/bar").empty(), "Paths: forward slash rejected");
        Check(Paths::CleanProfileName("foo\\bar").empty(), "Paths: backslash rejected");
        Check(Paths::CleanProfileName("bad:name").empty(), "Paths: colon rejected");
        Check(Paths::CleanProfileName("bad*name").empty(), "Paths: asterisk rejected");
        Check(Paths::CleanProfileName("bad?name").empty(), "Paths: question mark rejected");
        Check(Paths::CleanProfileName("bad<name>").empty(), "Paths: angle brackets rejected");
        Check(Paths::CleanProfileName("bad|name").empty(), "Paths: pipe rejected");
        Check(Paths::CleanProfileName("trailing.").empty(), "Paths: trailing dot rejected");
        Check(Paths::CleanProfileName("CON").empty(), "Paths: reserved DOS device name CON rejected");
        Check(Paths::CleanProfileName("  default  ") == "Default", "Paths: 'default' normalizes to 'Default'");
        Check(Paths::CleanProfileName("  Kliff NG+ 2  ") == "Kliff NG+ 2", "Paths: trims spaces on valid profile name");

        Paths::DeleteProfile("AlphaRun");
        Paths::DeleteProfile("BetaRun");
        Paths::DeleteProfile("BetaRenamed");

        Check(Paths::SetActiveProfile("../evil") == "Default", "Paths: SetActiveProfile falls back to Default on invalid input");
        Check(Paths::ActiveProfile() == "Default", "Paths: ActiveProfile returns Default");
        Check(Paths::ProfileDir() == Paths::DataDir() && !Paths::DataDir().empty(),
              "Paths: Default profile maps directly to root DataDir()");

        Check(!Paths::CreateProfile("Default") && !Paths::CreateProfile("default"),
              "Paths: CreateProfile refuses Default collision");
        Check(!Paths::RenameProfile("Default", "Other"), "Paths: RenameProfile disallows renaming Default");
        Check(!Paths::DeleteProfile("Default"), "Paths: DeleteProfile disallows deleting Default");

        Check(Paths::CreateProfile("AlphaRun"), "Paths: CreateProfile creates AlphaRun");
        Check(!Paths::CreateProfile("AlphaRun"), "Paths: CreateProfile refuses duplicate collision");
        Check(Paths::SetActiveProfile("AlphaRun") == "AlphaRun", "Paths: SetActiveProfile switches to AlphaRun");
        Check(Paths::ProfileDir() == Paths::DataDir() + L"profiles\\AlphaRun\\",
              "Paths: named profile resolves to DataDir()\\profiles\\<name>\\");

        // Write a marker file inside AlphaRun and duplicate to BetaRun
        Check(writeTextW(Paths::ProfileFile(L"CrimsonQoL.goals.tsv"), "#hud=1\n1001593\t2\n"),
              "Paths: write goals.tsv inside AlphaRun");
        Check(Paths::DuplicateProfile("AlphaRun", "BetaRun"), "Paths: DuplicateProfile copies AlphaRun -> BetaRun");
        Check(!Paths::DuplicateProfile("AlphaRun", "BetaRun"), "Paths: DuplicateProfile refuses overwriting existing BetaRun");
        Check(!Paths::DuplicateProfile("AlphaRun", "Default"), "Paths: DuplicateProfile refuses overwriting Default");

        const auto listed = Paths::ListProfiles();
        Check(listed.size() >= 3 && listed[0] == "Default" &&
              std::find(listed.begin(), listed.end(), "AlphaRun") != listed.end() &&
              std::find(listed.begin(), listed.end(), "BetaRun") != listed.end(),
              "Paths: ListProfiles puts Default first followed by sorted valid profiles");

        Check(Paths::SetActiveProfile("BetaRun") == "BetaRun", "Paths: switch to BetaRun");
        Check(GetFileAttributesW(Paths::ProfileFile(L"CrimsonQoL.goals.tsv").c_str()) != INVALID_FILE_ATTRIBUTES,
              "Paths: DuplicateProfile copied goals.tsv into BetaRun");
        Check(Paths::RenameProfile("BetaRun", "BetaRenamed") && Paths::ActiveProfile() == "BetaRenamed",
              "Paths: RenameProfile renames active profile and updates ActiveProfile()");

        // Deleting the active non-Default profile must switch cleanly back to Default first
        Check(Paths::DeleteProfile("BetaRenamed"), "Paths: DeleteProfile deletes active BetaRenamed");
        Check(Paths::ActiveProfile() == "Default", "Paths: deleting active profile switches back to Default");
        Check(!Paths::ProfileExists("BetaRenamed"), "Paths: deleted profile folder is gone");
        Check(Paths::DeleteProfile("AlphaRun"), "Paths: clean up AlphaRun");

        // Empty LOCALAPPDATA fallback
        SetEnvironmentVariableW(L"LOCALAPPDATA", nullptr);
        Paths::RefreshDataDir();
        Check(Paths::DataDir().empty(), "Paths: DataDir() is empty when LOCALAPPDATA is unset");
        Paths::SetActiveProfile("Default");
        Check(Paths::ProfileDir() == Paths::Dir(),
              "Paths: Default ProfileDir falls back to Paths::Dir() when LOCALAPPDATA is empty");
        Paths::SetActiveProfile("NoAppDataRun");
        Check(Paths::ProfileDir() == Paths::Dir() + L"CrimsonQoL.profiles\\NoAppDataRun\\",
              "Paths: named ProfileDir falls back to Dir()\\CrimsonQoL.profiles\\<name>\\ when LOCALAPPDATA is empty");

        // Restore LOCALAPPDATA
        SetEnvironmentVariableW(L"LOCALAPPDATA", appdata.c_str());
        Paths::RefreshDataDir();
        Paths::SetActiveProfile("Default");
        Check(!Paths::DataDir().empty() && Paths::ProfileDir() == Paths::DataDir(),
              "Paths: DataDir() and Default ProfileDir restored cleanly");
    }

    // 2. Settings ConfigVersion=10 migration & AppMode (TrackerOnly, TrackerAndLoot, Full, Custom)
    {
        const std::wstring iniPath  = Settings::Path();
        const std::wstring copyPath = Settings::CopyPath();
        const std::wstring legacyCopyPath = Paths::DataDir() + L"CrimsonQoL.ini";

        // 2a. Fresh install (no CrimsonQoL.ini in Dir() or DataDir()) -> TrackerOnly
        DeleteFileW(iniPath.c_str());
        if (!copyPath.empty()) DeleteFileW(copyPath.c_str());
        DeleteFileW(legacyCopyPath.c_str());
        Settings::Load();
        Config fresh = Settings::Snapshot();
        Check(fresh.configVersion == 10, "v10 fresh install: ConfigVersion=10");
        Check(!fresh.enabled && fresh.keyToggle == 0 && fresh.keyBurst == 0 &&
              fresh.bagMaxSlots == 0 && fresh.storageMaxSlots == 0 && fresh.oreBonus == 0 &&
              !fresh.petFilter && !fresh.stopPetLooting && !fresh.stopPetBodies &&
              !fresh.petLootToStorage && !fresh.hideItemLog &&
              !fresh.autoArm && !fresh.armContainers && !fresh.gatherVeins && !fresh.breakOre &&
              !fresh.showHud && !fresh.notifyBagFull && !fresh.notifyAutoStore &&
              !fresh.firstRunModeBannerDismissed,
              "v10 fresh install: all TrackerOnly fields off and FirstRunModeBannerDismissed=0");
        Check(Settings::DetectMode(fresh) == AppMode::TrackerOnly,
              "v10 fresh install: DetectMode() == AppMode::TrackerOnly");

        // 2b. Legacy ConfigVersion=9 (Enabled=1 / omitted legacy defaults) -> preserved + bumped to 10
        Check(writeTextW(iniPath, "[CrimsonQoL]\r\nConfigVersion=9\r\nEnabled=1\r\n"),
              "write legacy v9 Enabled=1 ini");
        Settings::Load();
        Config upg = Settings::Snapshot();
        Check(upg.configVersion == 10, "v9 -> v10 upgrade: ConfigVersion bumped to 10");
        Check(upg.enabled && upg.bagMaxSlots == 1460 && upg.storageMaxSlots == 1460 &&
              upg.keyToggle == 0x79 && upg.keyBurst == 0x7A &&
              upg.autoArm && upg.gatherVeins && upg.breakOre &&
              upg.firstRunModeBannerDismissed,
              "v9 -> v10 upgrade: legacy v9 settings preserved and FirstRunModeBannerDismissed=1");
        Check(Settings::DetectMode(upg) == AppMode::Full,
              "v9 -> v10 upgrade: legacy default config detected as AppMode::Full");

        // 2c. Minimal hand-written v9 tracker-only INI -> stays TrackerOnly + migrates cleanly to 10
        Check(writeTextW(iniPath,
                         "[CrimsonQoL]\r\nConfigVersion=9\r\nEnabled=0\r\nKeyToggle=0\r\nKeyBurst=0\r\nBagMaxSlots=0\r\nStorageMaxSlots=0\r\n"),
              "write minimal hand-written v9 tracker-only ini");
        Settings::Load();
        Config minTracker = Settings::Snapshot();
        Check(minTracker.configVersion == 10 && !minTracker.enabled &&
              minTracker.keyToggle == 0 && minTracker.keyBurst == 0 &&
              minTracker.bagMaxSlots == 0 && minTracker.storageMaxSlots == 0,
              "minimal v9 tracker-only ini: migrates to v10 without flipping anything on");
        Check(Settings::DetectMode(minTracker) == AppMode::TrackerOnly,
              "minimal v9 tracker-only ini: DetectMode() == AppMode::TrackerOnly");

        // 2d. ApplyMode / DetectMode transitions + custom keybind preservation + Custom detection
        Settings::ApplyMode(AppMode::TrackerAndLoot);
        Config lootCfg = Settings::Snapshot();
        Check(Settings::DetectMode(lootCfg) == AppMode::TrackerAndLoot &&
              lootCfg.enabled && lootCfg.keyToggle == 0x79 && lootCfg.keyBurst == 0x7A &&
              lootCfg.bagMaxSlots == 0 && lootCfg.storageMaxSlots == 0 &&
              lootCfg.firstRunModeBannerDismissed,
              "ApplyMode(TrackerAndLoot): sets loot switches with vanilla 0 slot caps");

        // Custom non-zero keybind preserved when switching between TrackerAndLoot and Full
        {
            std::lock_guard<std::recursive_mutex> lk(Settings::Mutex());
            Settings::Get().keyToggle = 0x77; // VK_F8
        }
        Settings::ApplyMode(AppMode::Full);
        Config fullCfg = Settings::Snapshot();
        Check(Settings::DetectMode(fullCfg) == AppMode::Full &&
              fullCfg.enabled && fullCfg.keyToggle == 0x77 && fullCfg.keyBurst == 0x7A &&
              fullCfg.bagMaxSlots == 1460 && fullCfg.storageMaxSlots == 1460,
              "ApplyMode(Full): sets 1460 caps and preserves custom non-zero KeyToggle");

        // Custom mode detected when settings deviate from the 3 presets
        fullCfg.bagMaxSlots = 600;
        Check(Settings::DetectMode(fullCfg) == AppMode::Custom,
              "DetectMode: custom BagMaxSlots=600 detected as AppMode::Custom");
        Config pausedAuto = Settings::Snapshot();
        pausedAuto.enabled = false; // Enabled=0 while KeyToggle/BagMaxSlots remain non-zero
        Check(Settings::DetectMode(pausedAuto) == AppMode::Custom,
              "DetectMode: Enabled=0 with active keybinds/caps detected as AppMode::Custom");

        Settings::ApplyMode(AppMode::TrackerOnly);
        Check(Settings::DetectMode() == AppMode::TrackerOnly &&
              Settings::Snapshot().keyToggle == 0 && Settings::Snapshot().bagMaxSlots == 0,
              "ApplyMode(TrackerOnly): cleanly returns from Full to TrackerOnly");

        // Verify PT-BR translations load cleanly for key v1.7.0 UI strings
        Text::Load("pt-br");
        Check(strcmp(TR("Mode · Tracker"), "Modo · Rastreador") == 0 &&
              strcmp(TR("Mode · Loot"), "Modo · Saque") == 0 &&
              strcmp(TR("Mode · Full"), "Modo · Completo") == 0 &&
              strcmp(TR("Mode · Custom"), "Modo · Personalizado") == 0 &&
              strcmp(TR("Playthrough Profiles"), "Perfis de Progresso") == 0 &&
              strcmp(TR("Started in Tracker-Only Mode"), "Iniciado no Modo Somente Rastreador") == 0,
              "v1.7.0 PT-BR localization resolves Top Bar, Settings, and Banner strings cleanly");
        Text::Load("");
    }

    // 3. MapPins::Load() missing-file g_version bump + global g_opts split (CrimsonQoL.ui.tsv + fallback)
    {
        Paths::SetActiveProfile("Default");
        Paths::DeleteProfile("PinsSwitchProf");
        DeleteFileW((ccDir + L"\\CrimsonQoL.ui.tsv").c_str());
        DeleteFileW((ccDir + L"\\CrimsonQoL.pins.tsv").c_str());

        // One-time fallback read of g_opts from legacy root CrimsonQoL.pins.tsv when ui.tsv does not exist
        Check(writeTextW(ccDir + L"\\CrimsonQoL.pins.tsv",
                         "# MasterLooter Map Pins\n"
                         "#OPT6\t1.15\t4\t1.02\t0.98\n"
                         "#OPT12\t1\t1\t0.2000\t0.1000\t0.3000\t0.4000\t0\n"
                         "id\tx\ty\tz\tkind\titemKey\tcreated\tname\tnote\n"
                         "1\t12.00\t5.00\t24.00\t0\t0\t1700000000\tDefaultPin\tRoot\n"),
              "write legacy root CrimsonQoL.pins.tsv with #OPT6 and #OPT12");
        MapPins::Load();
        const RadarOptions fbOpt = MapPins::GetOptions();
        Check(std::fabs(fbOpt.menuScale - 1.15f) < 0.01f && fbOpt.menuPalette == 4 &&
              fbOpt.autoLootOnlyMissing && fbOpt.hideNoSourceItems && !fbOpt.mapShowAutoPins &&
              MapPins::Snapshot().size() == 1,
              "MapPins: one-time fallback reads global g_opts from root pins.tsv when ui.tsv is missing");
        Check(MapPins::Save(true) &&
              GetFileAttributesW((ccDir + L"\\CrimsonQoL.ui.tsv").c_str()) != INVALID_FILE_ATTRIBUTES,
              "MapPins: Save writes global CrimsonQoL.ui.tsv at root");

        // Switch to a brand-new profile with NO pins.tsv: g_version MUST bump and g_opts MUST stay intact
        Check(Paths::CreateProfile("PinsSwitchProf"), "create PinsSwitchProf");
        Paths::SetActiveProfile("PinsSwitchProf");
        const uint64_t verBeforeMissingLoad = MapPins::Version();
        MapPins::Load();
        const uint64_t verAfterMissingLoad = MapPins::Version();
        const RadarOptions profOpt = MapPins::GetOptions();
        Check(verAfterMissingLoad > verBeforeMissingLoad,
              "MapPins::Load unconditionally bumps g_version even when profile pins.tsv is missing");
        Check(MapPins::Snapshot().empty() && profOpt.followedPin == 0,
              "MapPins::Load clears pins and followedPin on empty profile");
        Check(std::fabs(profOpt.menuScale - 1.15f) < 0.01f && profOpt.menuPalette == 4 &&
              profOpt.autoLootOnlyMissing && profOpt.hideNoSourceItems,
              "MapPins::Load preserves global UI options across profile switch");

        // Saving pins on non-Default profile must NOT overwrite Default's root pins.tsv
        Check(MapPins::AddPin(500.0f, 20.0f, 600.0f, PinKind::Custom, 0, "ProfBPin", "") != 0,
              "add pin to PinsSwitchProf");
        Check(MapPins::Save(true), "save PinsSwitchProf pins");

        Paths::SetActiveProfile("Default");
        MapPins::Load();
        const auto defPins = MapPins::Snapshot();
        Check(defPins.size() == 1 && strcmp(defPins[0].name, "DefaultPin") == 0,
              "saving pins on non-Default profile leaves Default's root CrimsonQoL.pins.tsv intact");

        // Restore clean default RadarOptions
        MapPins::SetOptions(RadarOptions{});
        MapPins::Save(true);
        Paths::DeleteProfile("PinsSwitchProf");
    }

    // 4. Checklist::Load(false) resets sessionDiscoveries/goalNeeds and blocks legacy owned.tsv for non-Default
    {
        const auto& all = ItemDb::All();
        if (all.size() >= 5)
        {
            const Item& legacyItem = all[0];
            const Item& liveItem   = all[3];

            Paths::SetActiveProfile("Default");
            Paths::DeleteProfile("CleanChecklistProf");
            DeleteFileW((ccDir + L"\\CrimsonQoL.checklist.tsv").c_str());

            // Mock legacy root CrimsonQoL.owned.tsv
            Check(writeTextW(ccDir + L"\\CrimsonQoL.owned.tsv",
                             std::to_string(legacyItem.key) + "\t1\t-1\t1700000000\n"),
                  "write mock root CrimsonQoL.owned.tsv");

            // Load Default, establish baseline, then trigger a discovery so SessionDiscoveryCount() > 0
            Checklist::Load(true);
            Check(Checklist::IsOwned(legacyItem.key), "Default profile imports legacy owned.tsv when checklist.tsv absent");
            const uint16_t baseRow = static_cast<uint16_t>(ItemDb::GameRow(legacyItem) >= 0 ? ItemDb::GameRow(legacyItem) : 0);
            const uint16_t liveRow = static_cast<uint16_t>(ItemDb::GameRow(liveItem) >= 0 ? ItemDb::GameRow(liveItem) : 1);
            Checklist::ObserveInventoryRows(&baseRow, 1); // completes baseline
            Checklist::ObserveInventoryRows(&liveRow, 1); // post-baseline discovery increments g_sessionDiscoveries
            Checklist::SetGoalNeeds({ { liveItem.key, "", 3 } }, Checklist::GoalNeedSource::Goals);
            Check(Checklist::SessionDiscoveryCount() >= 1 && !Checklist::GoalNeedsSnapshot().empty(),
                  "session discoveries and goal needs active before profile switch");

            // Switch to fresh non-Default profile: must NOT import legacy owned.tsv (even if true is passed!),
            // and must reset g_sessionDiscoveries and g_goalNeeds*
            Check(Paths::CreateProfile("CleanChecklistProf"), "create CleanChecklistProf");
            Paths::SetActiveProfile("CleanChecklistProf");
            Checklist::Load(false);
            Check(!Checklist::IsOwned(legacyItem.key) && Checklist::ImportedLastCount() == 0,
                  "Checklist::Load(false) on non-Default profile blocks legacy owned.tsv import");
            Check(Checklist::SessionDiscoveryCount() == 0 && Checklist::GoalNeedsSnapshot().empty(),
                  "Checklist::Load(false) resets g_sessionDiscoveries and g_goalNeeds");

            Checklist::Load(true);
            Check(!Checklist::IsOwned(legacyItem.key) && Checklist::ImportedLastCount() == 0,
                  "Checklist::Load(true) also blocks legacy owned.tsv when ActiveProfile != Default");

            Paths::DeleteProfile("CleanChecklistProf");
            Paths::SetActiveProfile("Default");
            DeleteFileW((ccDir + L"\\CrimsonQoL.owned.tsv").c_str());
        }
    }

    // 5. .cqol portable backup: 6-entry round-trip (with opened_chests.tsv) + 5-entry legacy backward compatibility
    {
        Paths::DeleteProfile("BackupProf");
        Check(Paths::CreateProfile("BackupProf"), "create BackupProf");
        Paths::SetActiveProfile("BackupProf");
        Settings::Claim(); // enable live INI writes inside test temp workspace

        Checklist::Load(false);
        MapPins::Load();
        OpenedChests::Load();

        const auto& all = ItemDb::All();
        const uint32_t testKey = all.empty() ? 1001593u : all[0].key;
        Checklist::SetManual(testKey, 1);
        Checklist::Save(true);
        MapPins::AddPin(42.0f, 10.0f, 84.0f, PinKind::Custom, testKey, "BackupPin", "");
        MapPins::Save(true);
        OpenedChests::MarkOpened(333.0f, 15.0f, 444.0f, testKey, "ExportedChest");
        OpenedChests::Save(true);

        const std::wstring cqol6Path = ccDir + L"\\test_v170_6entry.cqol";
        Check(Settings::ExportPortableBackup(cqol6Path.c_str()), "ExportPortableBackup writes 6-entry .cqol");

        // Clear chests & checklist in BackupProf, then re-import 6-entry bundle
        OpenedChests::ClearAll();
        OpenedChests::Save(true);
        Checklist::SetManual(testKey, -1);
        Checklist::Save(true);
        Check(Settings::ImportPortableBackup(cqol6Path.c_str()), "ImportPortableBackup restores 6-entry .cqol");
        Checklist::Load(false);
        OpenedChests::Load();
        Check(Checklist::IsOwned(testKey) && OpenedChests::IsOpened(333.0f, 15.0f, 444.0f) &&
              Paths::ActiveProfile() == "BackupProf",
              "6-entry .cqol restores checklist and opened_chests into active profile while keeping ActiveProfile");

        // Build a legacy 5-entry CQOLBK1 bundle (missing CrimsonQoL.opened_chests.tsv)
        const std::wstring cqol5Path = ccDir + L"\\test_legacy_5entry.cqol";
        {
            FILE* f = _wfopen(cqol5Path.c_str(), L"wb");
            Check(f != nullptr, "create legacy 5-entry .cqol file");
            if (f)
            {
                const char magic[8] = { 'C','Q','O','L','B','K','1','\0' };
                fwrite(magic, 1, 8, f);
                auto putU32 = [&](uint32_t v) {
                    const uint8_t b[4] = {
                        static_cast<uint8_t>(v & 0xFFu),
                        static_cast<uint8_t>((v >> 8) & 0xFFu),
                        static_cast<uint8_t>((v >> 16) & 0xFFu),
                        static_cast<uint8_t>((v >> 24) & 0xFFu)
                    };
                    fwrite(b, 1, 4, f);
                };
                auto putU64 = [&](uint64_t v) {
                    uint8_t b[8];
                    for (int i = 0; i < 8; ++i) b[i] = static_cast<uint8_t>((v >> (i * 8)) & 0xFFu);
                    fwrite(b, 1, 8, f);
                };
                auto putEntry = [&](const std::string& name, const std::string& data) {
                    const uint8_t n = static_cast<uint8_t>(name.size());
                    fwrite(&n, 1, 1, f);
                    fwrite(name.data(), 1, name.size(), f);
                    putU64(static_cast<uint64_t>(data.size()));
                    if (!data.empty()) fwrite(data.data(), 1, data.size(), f);
                };
                putU32(5u); // legacy 5-entry count
                putEntry("CrimsonQoL.ini", "[CrimsonQoL]\nConfigVersion=9\nEnabled=0\nKeyToggle=0\nKeyBurst=0\nBagMaxSlots=0\nStorageMaxSlots=0\n");
                putEntry("CrimsonQoL.checklist.tsv",
                         "# MasterLooter Checklist progression\n#NO_LEGACY_IMPORT\t1\nkey\tseen\tmanual\tfound\n" +
                         std::to_string(testKey) + "\t1\t-1\t1700000000\n");
                putEntry("CrimsonQoL.pins.tsv", "# MasterLooter Map Pins\nid\tx\ty\tz\tkind\titemKey\tcreated\tname\tnote\n");
                putEntry("CrimsonQoL.goals.tsv", "#hud=1\n");
                putEntry("CrimsonQoL.routes.tsv", "");
                fclose(f);
            }
        }
        Check(Settings::ImportPortableBackup(cqol5Path.c_str()),
              "ImportPortableBackup accepts legacy 5-entry .cqol missing opened_chests.tsv");
        Checklist::Load(false);
        OpenedChests::Load();
        Check(Checklist::IsOwned(testKey) && OpenedChests::Count() == 0 &&
              Settings::DetectMode() == AppMode::TrackerOnly,
              "legacy 5-entry .cqol restores checklist/settings cleanly and clears opened_chests");

        // Cleanup temporary test artifacts
        DeleteFileW(cqol6Path.c_str());
        DeleteFileW(cqol5Path.c_str());
        Paths::DeleteProfile("BackupProf");
        Paths::SetActiveProfile("Default");
        DeleteFileW(Settings::Path().c_str());
        DeleteFileW((ccDir + L"\\CrimsonQoL.ini").c_str());
        DeleteFileW((ccDir + L"\\CrimsonQoL.ini.backup").c_str());
        DeleteFileW((ccDir + L"\\CrimsonQoL.ui.tsv").c_str());
    }
}

static void IniBackupMirrorTests(const std::wstring& appdata)
{
    auto writeTextW = [](const std::wstring& path, const std::string& body) -> bool {
        FILE* f = _wfopen(path.c_str(), L"wb");
        if (!f) return false;
        const bool ok = fwrite(body.data(), 1, body.size(), f) == body.size();
        fclose(f);
        return ok;
    };
    auto readTextW = [](const std::wstring& path, std::string& out) -> bool {
        out.clear();
        FILE* f = _wfopen(path.c_str(), L"rb");
        if (!f) return false;
        char buf[4096];
        size_t n = 0;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
        fclose(f);
        return true;
    };
    auto existsW = [](const std::wstring& path) -> bool {
        return !path.empty() && GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
    };

    SetEnvironmentVariableW(L"LOCALAPPDATA", appdata.c_str());
    Paths::RefreshDataDir();

    const std::wstring iniPath    = Settings::Path();
    const std::wstring backupPath = Paths::DataDir() + L"CrimsonQoL.ini.backup";
    const std::wstring legacyPath = Paths::DataDir() + L"CrimsonQoL.ini";

    // 1. CopyPath() resolves to CrimsonQoL.ini.backup when DataDir differs from plugin dir,
    //    and returns empty when both resolve to the same dir or LOCALAPPDATA is unset.
    Check(Settings::CopyPath() == backupPath && Settings::CopyPath() != iniPath,
          "IniMirror: CopyPath() resolves to DataDir()\\CrimsonQoL.ini.backup");
    Check(Settings::ResolveCopyPath(Paths::Dir(), Paths::Dir()).empty(),
          "IniMirror: ResolveCopyPath() is empty when dataDir == pluginDir");
    {
        std::wstring altSame = Paths::Dir();
        for (wchar_t& ch : altSame)
        {
            if (ch == L'\\') ch = L'/';
            else if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
        }
        while (altSame.size() > 3 && altSame.back() == L'/') altSame.pop_back();
        Check(Settings::ResolveCopyPath(altSame, Paths::Dir()).empty(),
              "IniMirror: ResolveCopyPath() is empty for case/slash-normalized same dir");
    }
    SetEnvironmentVariableW(L"LOCALAPPDATA", nullptr);
    Paths::RefreshDataDir();
    Check(Settings::CopyPath().empty(),
          "IniMirror: CopyPath() is empty when LOCALAPPDATA is unset");
    SetEnvironmentVariableW(L"LOCALAPPDATA", appdata.c_str());
    Paths::RefreshDataDir();
    Check(Settings::CopyPath() == backupPath,
          "IniMirror: CopyPath() restored after restoring LOCALAPPDATA");

    // 2. Primary missing -> restores from CrimsonQoL.ini.backup
    DeleteFileW(iniPath.c_str());
    DeleteFileW(backupPath.c_str());
    DeleteFileW(legacyPath.c_str());
    Check(writeTextW(backupPath,
                     "[CrimsonQoL]\r\nConfigVersion=10\r\nEnabled=1\r\nLogFolder=1\r\nScanRange=23.5\r\nBagMaxSlots=1460\r\nStorageMaxSlots=1460\r\n"),
          "IniMirror: wrote backup mirror for restore test");
    Check(Settings::PeekLogFolder(),
          "IniMirror: PeekLogFolder() reads CrimsonQoL.ini.backup when primary is missing");
    Settings::Load();
    {
        Config restored = Settings::Snapshot();
        Check(Settings::RestoredFromCopy() && restored.enabled && restored.logFolder &&
              restored.bagMaxSlots == 1460 && std::fabs(restored.scanRange - 23.5f) < 0.01f,
              "IniMirror: Settings::Load() restores from CrimsonQoL.ini.backup when primary is missing");
    }
    Settings::Claim();
    Check(existsW(iniPath), "IniMirror: Claim() writes restored config back to primary CrimsonQoL.ini");

    // 3. Primary empty/whitespace -> PeekLogFolder() falls back to backup mirror and hot-reload skips corruption
    Check(writeTextW(iniPath, "   \r\n\t\n"), "IniMirror: wrote whitespace-only primary ini");
    Check(Settings::PeekLogFolder(),
          "IniMirror: PeekLogFolder() falls back to CrimsonQoL.ini.backup when primary is whitespace-only");
    Settings::Load();
    Check(std::fabs(Settings::Snapshot().scanRange - 23.5f) < 0.01f,
          "IniMirror: Load() keeps current settings when primary is empty during runtime reload");

    // 4. Legacy fallback: primary missing & .ini.backup missing (and whitespace-only) -> restores from DataDir()\CrimsonQoL.ini
    DeleteFileW(iniPath.c_str());
    DeleteFileW(backupPath.c_str());
    Check(writeTextW(legacyPath,
                     "[CrimsonQoL]\r\nConfigVersion=10\r\nEnabled=1\r\nLogFolder=1\r\nScanRange=19.0\r\n"),
          "IniMirror: wrote legacy DataDir()\\CrimsonQoL.ini");
    Check(Settings::PeekLogFolder(),
          "IniMirror: PeekLogFolder() falls back to legacy DataDir()\\CrimsonQoL.ini");
    Check(writeTextW(backupPath, "  \r\n"), "IniMirror: wrote whitespace-only backup to verify legacy fallthrough");
    Check(Settings::PeekLogFolder(),
          "IniMirror: PeekLogFolder() falls through whitespace-only .ini.backup to legacy copy");
    Settings::Load();
    {
        Config leg = Settings::Snapshot();
        Check(Settings::RestoredFromCopy() && leg.enabled && leg.logFolder &&
              std::fabs(leg.scanRange - 19.0f) < 0.01f,
              "IniMirror: Settings::Load() restores from legacy DataDir()\\CrimsonQoL.ini");
    }
    Settings::Claim();
    {
        std::string priText, bakText;
        Check(existsW(iniPath) && readTextW(iniPath, priText) && priText.find("ScanRange=19") != std::string::npos,
              "IniMirror: Claim() restores primary CrimsonQoL.ini from legacy copy");
        Check(existsW(backupPath) && readTextW(backupPath, bakText) && bakText == priText,
              "IniMirror: Claim() writes matching CrimsonQoL.ini.backup");
        Check(!existsW(legacyPath),
              "IniMirror: Claim() removes stale legacy DataDir()\\CrimsonQoL.ini after writing .ini.backup");
    }

    // 5. Save() and RefreshCopy() write .ini.backup, clean stale legacy copy, and never delete primary
    Check(writeTextW(legacyPath, "[CrimsonQoL]\r\nConfigVersion=10\r\nScanRange=12.0\r\n"),
          "IniMirror: re-created stale legacy copy before Save()");
    Settings::Save();
    {
        std::string priText, bakText;
        Check(existsW(iniPath) && readTextW(iniPath, priText) && !priText.empty(),
              "IniMirror: Save() keeps primary CrimsonQoL.ini intact");
        Check(existsW(backupPath) && readTextW(backupPath, bakText) && bakText == priText,
              "IniMirror: Save() mirrors exact bytes to CrimsonQoL.ini.backup");
        Check(!existsW(legacyPath),
              "IniMirror: Save() removes stale legacy DataDir()\\CrimsonQoL.ini");
    }

    Check(writeTextW(legacyPath, "[CrimsonQoL]\r\nConfigVersion=10\r\nScanRange=12.0\r\n"),
          "IniMirror: re-created stale legacy copy before Load()/RefreshCopy()");
    Settings::Load();
    Check(existsW(iniPath) && existsW(backupPath) && !existsW(legacyPath),
          "IniMirror: RefreshCopy() removes stale legacy copy while keeping primary and .ini.backup");

    // When LOCALAPPDATA is unset, Save() must still keep primary intact and never delete it
    SetEnvironmentVariableW(L"LOCALAPPDATA", nullptr);
    Paths::RefreshDataDir();
    Check(Settings::CopyPath().empty(), "IniMirror: CopyPath() disabled when LOCALAPPDATA unset");
    Settings::Save();
    {
        std::string priText;
        Check(existsW(iniPath) && readTextW(iniPath, priText) && !priText.empty(),
              "IniMirror: Save() never deletes primary CrimsonQoL.ini when LOCALAPPDATA is empty");
    }

    // Restore LOCALAPPDATA and clean temporary test files
    SetEnvironmentVariableW(L"LOCALAPPDATA", appdata.c_str());
    Paths::RefreshDataDir();
    DeleteFileW(iniPath.c_str());
    DeleteFileW(backupPath.c_str());
    DeleteFileW(legacyPath.c_str());
}

static void P0StabilityAndGuardTests()
{
    using namespace ml::loot;
    using namespace ml::loot::guards;

    // 1. Camp / tent / flag / campfire / cooking chain / well / bed / sidettable exclusions
    Check(IsExcludedCampOrSceneryPrefab("/object/cd_gimmick/00_common/tent/gimmick_tent_graymane_05_lv5.prefab"),
          "P0Camp: blocks gimmick_tent_graymane_05_lv5");
    Check(IsExcludedCampOrSceneryPrefab("gimmick_tent_graymane_01.prefab"),
          "P0Camp: blocks gimmick_tent_graymane_01");
    Check(IsExcludedCampOrSceneryPrefab("gimmick_cd_flag_graymane_stand_03_0001.prefab"),
          "P0Camp: blocks gimmick_cd_flag_*");
    Check(IsExcludedCampOrSceneryPrefab("gimmick_flag_camp_01.prefab"),
          "P0Camp: blocks gimmick_flag_*");
    Check(IsExcludedCampOrSceneryPrefab("gimmick_campfire_01.prefab"),
          "P0Camp: blocks gimmick_campfire*");
    Check(IsExcludedCampOrSceneryPrefab("gimmick_craft_cook_campfire_01.prefab"),
          "P0Camp: blocks gimmick_craft_cook_campfire_*");
    Check(IsExcludedCampOrSceneryPrefab("gimmick_campfire_pot_01.prefab"),
          "P0Camp: blocks campfire_pot");
    Check(IsExcludedCampOrSceneryPrefab("gimmick_cookingchain_01.prefab"),
          "P0Camp: blocks cookingchain");
    Check(IsExcludedCampOrSceneryPrefab("gimmick_well_bucket_01.prefab"),
          "P0Camp: blocks gimmick_well_*");
    Check(IsExcludedCampOrSceneryPrefab("/object/cd_gimmick/00_common/well/gimmick_bucket_01.prefab"),
          "P0Camp: blocks /well/ path");
    Check(IsExcludedCampOrSceneryPrefab("gimmick_in_dff_bed_01.prefab"),
          "P0Camp: blocks gimmick_in_dff_bed_*");
    Check(IsExcludedCampOrSceneryPrefab("gimmick_breakable_in_dff_sidettable_01.prefab"),
          "P0Camp: blocks gimmick_breakable_in_dff_sidettable_ (game typo)");
    Check(IsExcludedCampOrSceneryPrefab("gimmick_breakable_in_dff_sidetable_01.prefab"),
          "P0Camp: blocks gimmick_breakable_in_dff_sidetable_");
    Check(IsExcludedCampOrSceneryPrefab("/object/00_common/gimmick/str/gimmick_module_a_chimney_fireplace_0015.prefab"),
          "P1Camp: blocks gimmick_module_a_chimney_fireplace_*");
    Check(IsExcludedCampOrSceneryPrefab("/object/cd_gimmick/00_common/pipe/gimmick_chimney_fireplace_exit_0001.prefab"),
          "P1Camp: blocks gimmick_chimney_fireplace_exit_*");
    Check(IsExcludedCampOrSceneryPrefab("/object/cd_gimmick/00_common/interior/gimmick_seotda_table_01.prefab"),
          "P1Camp: blocks gimmick_seotda_table_01");
    Check(IsExcludedCampOrSceneryPrefab("/object/cd_gimmick/00_common/card/gimmick_minigame_seotda_coin_set_01.prefab"),
          "P1Camp: blocks gimmick_minigame_*");
    Check(IsExcludedCampOrSceneryPrefab("/object/cd_gimmick/00_common/jail/gimmick_beastjail_wolf_01.prefab"),
          "P1Camp: blocks gimmick_beastjail_*");
    Check(IsExcludedCampOrSceneryPrefab("gimmick_pot_cookpot_02.prefab"),
          "P1Camp: blocks gimmick_pot_cookpot_*");
    Check(IsExcludedCampOrSceneryPrefab("gimmick_pivotactor.prefab"),
          "P1Camp: blocks gimmick_pivotactor");
    Check(IsExcludedCampOrSceneryPrefab("cd_preset_shop_npctable_inn_01.prefab"),
          "P1Camp: blocks cd_preset_shop_npctable_inn_*");
    Check(IsExcludedCampOrSceneryPrefab("cd_preset_shop_npctable_blacksmith_01.prefab"),
          "P1Camp: blocks cd_preset_shop_npctable_blacksmith_*");
    Check(IsExcludedCampOrSceneryPrefab("gimmick_window_open_single_01.prefab"),
          "P1Camp: blocks gimmick_window_open_*");
    Check(IsExcludedCampOrSceneryPrefab("gimmick_chain_50cm.prefab"),
          "P1Camp: blocks gimmick_chain_*");

    // Empty-yield breakable containers skipped in [arm] while yielding mushroom wickerbaskets remain allowed
    Check(IsEmptyYieldBreakableContainer(true, true, false),
          "P1Arm: skips catalogued breakable container with empty yields (clothesbasket/wickerbasket_01)");
    Check(!IsEmptyYieldBreakableContainer(true, true, true),
          "P1Arm: preserves yielding breakable mushroom wickerbasket");
    Check(!IsEmptyYieldBreakableContainer(true, false, false),
          "P1Arm: does not treat non-breakable container as empty-yield breakable");
    Check(!IsEmptyYieldBreakableContainer(false, true, false),
          "P1Arm: does not match untyped node without nodeType");
    Check(IsDonationRewardCoinBox("gimmick_box_donation_reward_coin_01"),
          "P1Arm: IsDonationRewardCoinBox matches coin_01");
    Check(IsDonationRewardCoinBox("gimmick_box_donation_reward_coin_02"),
          "P1Arm: IsDonationRewardCoinBox matches coin_02");
    Check(IsDonationRewardCoinBox("GIMMICK_BOX_DONATION_REWARD_COIN_03.prefab"),
          "P1Arm: IsDonationRewardCoinBox matches coin_03 case-insensitively");
    Check(!IsDonationRewardCoinBox("gimmick_box_chest_0001"),
          "P1Arm: IsDonationRewardCoinBox rejects gimmick_box_chest_0001");
    Check(!IsDonationRewardCoinBox("gimmick_pot_0010"),
          "P1Arm: IsDonationRewardCoinBox rejects gimmick_pot_0010");

    // Per-eid [bag] refusal cooldown
    {
        EidRefusalCooldown cd;
        Check(!cd.RecordMiss(0x1001u, 1000) && !cd.IsCoolingDown(0x1001u, 1000),
              "P2Bag: 1 miss does not cool down eid");
        Check(cd.RecordMiss(0x1001u, 2000) && cd.IsCoolingDown(0x1001u, 2000),
              "P2Bag: 2nd miss enters 120s cooldown");
        Check(!cd.RecordMiss(0x1001u, 3000),
              "P2Bag: further miss while cooling down does not re-trigger");
        Check(!cd.IsCoolingDown(0x2002u, 3000),
              "P2Bag: unrelated eid is unaffected");
        Check(cd.IsCoolingDown(0x1001u, 2000 + kEidRefusalCooldownMs - 1),
              "P2Bag: cooldown stays active before 120s elapses");
        Check(!cd.IsCoolingDown(0x1001u, 2000 + kEidRefusalCooldownMs),
              "P2Bag: cooldown expires at 120s");
        cd.Clear();
        Check(!cd.IsCoolingDown(0x1001u, 2000),
              "P2Bag: Clear removes active cooldown entries");
    }

    // Preserve recipes and normal loot/gather/breakable prefabs
    Check(!IsExcludedCampOrSceneryPrefab("Recipe_Paper_HousingObject_Tent_Graymane"),
          "P0Camp: preserves tent recipe/blueprint");
    Check(!IsExcludedCampOrSceneryPrefab("gimmick_breakable_shops_cerealsack_05.prefab"),
          "P0Camp: preserves breakable cereal sack");
    Check(!IsExcludedCampOrSceneryPrefab("gimmick_breakable_box_01.prefab"),
          "P0Camp: preserves breakable box");
    Check(!IsExcludedCampOrSceneryPrefab("gimmick_item_dropset_food_0006.prefab"),
          "P0Camp: preserves dropset food box");
    Check(!IsExcludedCampOrSceneryPrefab("gimmick_collect_her_rock_b_0005.prefab"),
          "P0Camp: preserves ore vein");
    Check(!IsExcludedCampOrSceneryPrefab("gimmick_herb_silverleaf_01.prefab"),
          "P0Camp: preserves herb node");
    Check(!IsExcludedCampOrSceneryPrefab("gimmick_item_trade_cheese_01.prefab"),
          "P0Camp: preserves trade cheese");

    // Untyped auto-arm tightening
    Check(IsUntypedNonArmableFixture("gimmick_in_dff_chair_01.prefab", false),
          "P0Arm: blocks untyped chair from blind arming");
    Check(IsUntypedNonArmableFixture("gimmick_in_dff_table_02.prefab", false),
          "P0Arm: blocks untyped table from blind arming");
    Check(IsUntypedNonArmableFixture("gimmick_camp_banner_01.prefab", false),
          "P0Arm: blocks untyped banner from blind arming");
    Check(!IsUntypedNonArmableFixture("gimmick_in_dff_chair_01.prefab", true),
          "P0Arm: never blocks catalogued nodeType");
    Check(!IsUntypedNonArmableFixture("gimmick_breakable_box_01.prefab", false),
          "P0Arm: preserves untyped breakable box");
    Check(!IsUntypedNonArmableFixture("gimmick_breakable_barrel_02.prefab", false),
          "P0Arm: preserves untyped breakable barrel");
    Check(!IsUntypedNonArmableFixture("gimmick_collect_ore_iron_01.prefab", false),
          "P0Arm: preserves untyped collect_ ore node");

    // 2. ApplyInventoryExpand cap-restore math (maxCap >= 1460, maxCap < 1460, normal delta, corrupt expands)
    {
        // Case A: maxCap >= 1460 -> without restore, expands (+0x18) underflows to ~64136!
        uint16_t rawCap = 1460, rawReq = 0, rawExp = 0;
        SimulateGameApplyInventoryExpand(rawCap, rawReq, rawExp, 50, 1460, 10);
        Check(rawExp > kMaxPlausibleExpands && rawExp == static_cast<uint16_t>(60 - 1460),
              "P0Expand: unguarded maxCap=1460 reproduces uint16 +0x18 underflow");

        // With VanillaBucketCapCache + PlanVanillaCapRestoreForExpand -> exact vanilla +0x18!
        VanillaBucketCapCache cache;
        constexpr uintptr_t kBk = 0x20001000ull;
        uint16_t cap = 50, req = 0, exp = 0;
        cache.RecordIfMissing(kBk, cap);
        cap = 1460; // QoL inflated +0x14

        uint16_t saved = 0;
        const bool hasSaved = cache.Find(kBk, &saved);
        const ExpandRestorePlan plan = PlanVanillaCapRestoreForExpand(cap, exp, hasSaved, saved);
        Check(plan.shouldRestore && plan.restoreCap == 50 && !plan.corruptExpands,
              "P0Expand: maxCap>=1460 plans restore to vanillaCap=50");
        if (plan.shouldRestore) cap = plan.restoreCap;
        SimulateGameApplyInventoryExpand(cap, req, exp, 50, 1460, 10);
        Check(cap == 60 && req == 10 && exp == 10,
              "P0Expand: maxCap>=1460 preserves exact vanilla cap=60 req=10 expands=10");
        cache.Set(kBk, cap);
        cap = ComputeConfiguredBucketCapForRole(cap, BucketCapRole::Bag, 1460, 0);
        Check(cap == 1460, "P0Expand: maxCap>=1460 re-applies target cap=1460");

        // Second delta (+20) after cache updated to 60
        Check(cache.Find(kBk, &saved) && saved == 60, "P0Expand: cache tracks updated vanillaCap=60");
        const ExpandRestorePlan plan2 = PlanVanillaCapRestoreForExpand(cap, exp, true, saved);
        Check(plan2.shouldRestore && plan2.restoreCap == 60, "P0Expand: second delta restores to 60");
        cap = plan2.restoreCap;
        SimulateGameApplyInventoryExpand(cap, req, exp, 50, 1460, 20);
        Check(cap == 80 && req == 30 && exp == 30,
              "P0Expand: sequential delta keeps cap=80 req=30 expands=30");
    }
    {
        // Case B: maxCap < 1460 (e.g. 240) -> without restore, expansion is silently dropped from +0x18!
        uint16_t rawCap = 1460, rawReq = 0, rawExp = 0;
        SimulateGameApplyInventoryExpand(rawCap, rawReq, rawExp, 50, 240, 10);
        Check(rawExp == 0 && rawReq == 10,
              "P0Expand: unguarded maxCap<1460 reproduces silent +0x18 drop");

        // With restore -> exact vanilla cap=60, req=10, expands=10, then clamped cleanly at 240
        VanillaBucketCapCache cache;
        constexpr uintptr_t kBk = 0x20002000ull;
        uint16_t cap = 50, req = 0, exp = 0;
        cache.RecordIfMissing(kBk, cap);
        cap = 1460;

        uint16_t saved = 0;
        const bool hasSaved = cache.Find(kBk, &saved);
        const ExpandRestorePlan plan = PlanVanillaCapRestoreForExpand(cap, exp, hasSaved, saved);
        Check(plan.shouldRestore && plan.restoreCap == 50, "P0Expand: maxCap<1460 plans restore to 50");
        cap = plan.restoreCap;
        SimulateGameApplyInventoryExpand(cap, req, exp, 50, 240, 10);
        Check(cap == 60 && req == 10 && exp == 10,
              "P0Expand: maxCap<1460 preserves vanilla cap=60 req=10 expands=10");
        cache.Set(kBk, cap);
        cap = ComputeConfiguredBucketCapForRole(cap, BucketCapRole::Bag, 1460, 0);
        Check(cap == 1460, "P0Expand: maxCap<1460 re-applies target cap=1460");

        // Clamp delta exceeding maxCap=240
        const bool hasSaved2 = cache.Find(kBk, &saved);
        Check(hasSaved2 && saved == 60, "P0Expand: cache tracks vanillaCap=60");
        cap = PlanVanillaCapRestoreForExpand(cap, exp, hasSaved2, saved).restoreCap;
        SimulateGameApplyInventoryExpand(cap, req, exp, 50, 240, 300);
        Check(cap == 240 && req == 310 && exp == 190,
              "P0Expand: maxCap=240 clamps vanilla delta cleanly (expands=190, cap=240)");
    }
    {
        // Case C: Already-corrupted expands (> 4096) flagged once and never mutated
        VanillaBucketCapCache cache;
        constexpr uintptr_t kBk = 0x20003000ull;
        const ExpandRestorePlan plan = PlanVanillaCapRestoreForExpand(1460, 64136, false, 0, true, 50);
        Check(plan.corruptExpands && !plan.shouldRestore,
              "P0Expand: detects corrupted expands=64136 without guessing restore from corrupted value");
        Check(cache.MarkCorruptWarned(kBk) && !cache.MarkCorruptWarned(kBk),
              "P0Expand: logs corruption warning exactly once per bucket");
    }
    {
        // Case D: ServerExpandInvItem (0x142FB6000) Morrow repro — bx == 0 & InventoryInfo.maxCap != cap(1460)
        // triggers eErrNoInvalidCount (298648703 / 0x11CD047F) when unguarded!
        uint16_t rawCap = 1460, rawReq = 150, rawExp = 150;
        const uint32_t rawErr = SimulateGameServerExpandInvItem(rawCap, rawReq, rawExp, 50, 600, 10);
        Check(rawErr == kErrNoInvalidCount && rawCap == 1460 && rawExp == 150,
              "P0ServerExpand: unguarded inflated cap=1460 reproduces eErrNoInvalidCount (298648703)");

        // Guarded below vanilla maxCap (vanilla cap=200 < maxCap=600, inflated to 1460):
        // pre-call restore -> 200, ServerExpandInvItem succeeds (err=0, cap=210, exp=160), cache updated -> 210, re-apply -> 1460
        VanillaBucketCapCache cache;
        constexpr uintptr_t kBkBelow = 0x20004000ull;
        uint16_t cap = 200, req = 150, exp = 150;
        cache.RecordIfMissing(kBkBelow, cap);
        cap = 1460;

        uint16_t saved = 0;
        const bool hasSaved = cache.Find(kBkBelow, &saved);
        const ExpandRestorePlan plan = PlanVanillaCapRestoreForExpand(cap, exp, hasSaved, saved);
        Check(plan.shouldRestore && plan.restoreCap == 200,
              "P0ServerExpand: plans restore to vanilla cap=200 before ServerExpandInvItem");
        cap = plan.restoreCap;
        const uint32_t err1 = SimulateGameServerExpandInvItem(cap, req, exp, 50, 600, 10);
        Check(err1 == 0u && cap == 210 && req == 160 && exp == 160,
              "P0ServerExpand: guarded below-maxCap succeeds (err=0, cap=210, req=160, exp=160)");
        cache.Set(kBkBelow, cap);
        cap = ComputeConfiguredBucketCapForRole(cap, BucketCapRole::Bag, 1460, 1460);
        Check(cap == 1460, "P0ServerExpand: re-applies configured cap=1460 after below-maxCap expand");

        // Guarded ALREADY AT vanilla maxCap (vanilla cap=600 == maxCap=600, inflated to 1460):
        // bx == 0, but restored cap == maxCap -> cmove clears eErrNoInvalidCount -> err == 0!
        constexpr uintptr_t kBkAtMax = 0x20004100ull;
        uint16_t maxCapBk = 600, maxReq = 550, maxExp = 550;
        cache.RecordIfMissing(kBkAtMax, maxCapBk);
        maxCapBk = 1460;
        uint16_t unguardedMax = 1460, unguardedReq = 550, unguardedExp = 550;
        Check(SimulateGameServerExpandInvItem(unguardedMax, unguardedReq, unguardedExp, 50, 600, 10) == kErrNoInvalidCount,
              "P0ServerExpand: unguarded at-vanilla-maxCap (600 inflated to 1460) fails with eErrNoInvalidCount");
        uint16_t savedMax = 0;
        Check(cache.Find(kBkAtMax, &savedMax) && savedMax == 600,
              "P0ServerExpand: cache holds vanilla cap=600 at maxCap");
        const ExpandRestorePlan planMax = PlanVanillaCapRestoreForExpand(maxCapBk, maxExp, true, savedMax);
        Check(planMax.shouldRestore && planMax.restoreCap == 600,
              "P0ServerExpand: restores at-maxCap bucket to 600 so maxCap == bucket.cap holds");
        maxCapBk = planMax.restoreCap;
        const uint32_t errMax = SimulateGameServerExpandInvItem(maxCapBk, maxReq, maxExp, 50, 600, 10);
        Check(errMax == 0u && maxCapBk == 600 && maxExp == 550,
              "P0ServerExpand: guarded at-maxCap bx==0 check passes (err=0, no logout)");
        cache.Set(kBkAtMax, maxCapBk);
        maxCapBk = ComputeConfiguredBucketCapForRole(maxCapBk, BucketCapRole::Bag, 1460, 1460);
        Check(maxCapBk == 1460, "P0ServerExpand: re-applies configured cap=1460 after at-maxCap no-op");

        // Case E: ServerApplyExpandMem (0x142FC2FD0) & HolderExpandInv (0x140B697D0) multi-bucket holder restore
        constexpr uintptr_t kBkStor = 0x20004200ull;
        uint16_t sCap = 100, sReq = 0, sExp = 0;
        cache.RecordIfMissing(kBkStor, sCap);
        sCap = 1460;
        uint16_t savedStor = 0;
        Check(cache.Find(kBkStor, &savedStor) && savedStor == 100,
              "P0HolderExpand: tracks storage bucket vanilla cap=100");
        sCap = PlanVanillaCapRestoreForExpand(sCap, sExp, true, savedStor).restoreCap;
        SimulateGameApplyInventoryExpand(sCap, sReq, sExp, 100, 1460, 20);
        Check(sCap == 120 && sReq == 20 && sExp == 20,
              "P0HolderExpand: storage expand preserves exact vanilla cap=120 req=20 exp=20 without underflow");
        cache.Set(kBkStor, sCap);
        sCap = ComputeConfiguredBucketCapForRole(sCap, BucketCapRole::Storage, 1460, 1460);
        Check(sCap == 1460, "P0HolderExpand: storage bucket re-applies target cap=1460");

        // Case E2: 6th expand path HolderExpandSlotNoLock (0x14C92A1D0, thunk 0x1424655C0)
        // delta == 0 && cap != maxCap -> eErrNoInvalidCount (298648703) without restore; succeeds with restore.
        {
            uint16_t rawCap6 = 1460, rawReq6 = 190, rawExp6 = 190;
            Check(SimulateGameHolderExpandSlotNoLock(rawCap6, rawReq6, rawExp6, 50, 240, 0) == kErrNoInvalidCount &&
                  rawCap6 == 1460 && rawExp6 == 190,
                  "P0HolderExpandSlotNoLock: unguarded delta==0 with inflated cap=1460 != maxCap=240 returns 298648703");

            constexpr uintptr_t kBk6Max = 0x20004300ull;
            uint16_t cap6 = 240, req6 = 190, exp6 = 190;
            cache.RecordIfMissing(kBk6Max, cap6);
            cap6 = 1460;
            uint16_t saved6 = 0;
            Check(cache.Find(kBk6Max, &saved6) && saved6 == 240,
                  "P0HolderExpandSlotNoLock: cache tracks vanilla cap=240 at maxCap");
            const ExpandRestorePlan plan6 = PlanVanillaCapRestoreForExpand(cap6, exp6, true, saved6);
            Check(plan6.shouldRestore && plan6.restoreCap == 240,
                  "P0HolderExpandSlotNoLock: restores inflated 1460 -> vanilla 240 before delta==0 check");
            cap6 = plan6.restoreCap;
            const uint32_t err6 = SimulateGameHolderExpandSlotNoLock(cap6, req6, exp6, 50, 240, 0);
            Check(err6 == 0u && cap6 == 240 && req6 == 190 && exp6 == 190,
                  "P0HolderExpandSlotNoLock: guarded delta==0 passes with err=0 (no eErrNoInvalidCount)");
            cache.Set(kBk6Max, cap6);
            cap6 = ComputeConfiguredBucketCapForRole(cap6, BucketCapRole::Bag, 1460, 1460);
            Check(cap6 == 1460, "P0HolderExpandSlotNoLock: re-applies configured cap=1460 after delta==0");

            constexpr uintptr_t kBk6Grow = 0x20004400ull;
            uint16_t gCap = 100, gReq = 50, gExp = 50;
            cache.RecordIfMissing(kBk6Grow, gCap);
            gCap = 1460;
            uint16_t savedGrow = 0;
            Check(cache.Find(kBk6Grow, &savedGrow) && savedGrow == 100,
                  "P0HolderExpandSlotNoLock: tracks vanilla cap=100 for delta>0 path");
            gCap = PlanVanillaCapRestoreForExpand(gCap, gExp, true, savedGrow).restoreCap;
            const uint32_t errGrow = SimulateGameHolderExpandSlotNoLock(gCap, gReq, gExp, 50, 240, 8);
            Check(errGrow == 0u && gCap == 108 && gReq == 58 && gExp == 58,
                  "P0HolderExpandSlotNoLock: guarded delta>0 applies exact vanilla +8 (cap=108 req=58 exp=58)");
            cache.Set(kBk6Grow, gCap);
            gCap = ComputeConfiguredBucketCapForRole(gCap, BucketCapRole::Bag, 1460, 1460);
            Check(gCap == 1460, "P0HolderExpandSlotNoLock: re-applies configured cap=1460 after delta>0");
        }

        // Case E3: Regression — Error 298648703 (ThePako sequence):
        // InitBuckets(50) -> inflate to 1460 (and 697) -> >20m SetKnownPlayerHolder(nullptr)
        // (g_vanillaCaps preserved) -> RecordHolderVanillaCaps(false) -> ServerExpandInvItem(+3).
        {
            const uint16_t kTargets[2] = { 1460, 697 };
            for (int ti = 0; ti < 2; ++ti)
            {
                const uint16_t targetCap = kTargets[ti];
                VanillaBucketCapCache pakoCache;
                constexpr uintptr_t kBkPako = 0x20005000ull;
                uint16_t cap = 50, req = 0, exp = 0;

                // 1. InitBuckets(50) records baseline=50
                uint16_t initBase = 0;
                Check(ComputeSafeVanillaBaseline(cap, exp, true, 50, 240, &initBase) && initBase == 50,
                      "P0Pako: InitBuckets computes safe vanilla baseline=50");
                pakoCache.Set(kBkPako, initBase);

                // 2. QoL inflates bucket->cap to targetCap (1460 or 697)
                cap = ComputeConfiguredBucketCapForRole(cap, BucketCapRole::Bag, targetCap, 0);
                Check(cap == targetCap, "P0Pako: bag inflated to configured target cap");

                // 3. Transient >20m scan pause (SetKnownPlayerHolder(nullptr) does NOT clear g_vanillaCaps)
                //    followed by RecordHolderVanillaCaps(false) on the still-inflated bucket:
                uint16_t reRec = 0;
                Check(ComputeSafeVanillaBaseline(cap, exp, true, 50, 240, &reRec) && reRec == 50,
                      "P0Pako: RecordHolderVanillaCaps derives vanilla=50 instead of inflated cap");
                pakoCache.RecordIfMissing(kBkPako, reRec);
                uint16_t saved = 0;
                Check(pakoCache.Find(kBkPako, &saved) && saved == 50,
                      "P0Pako: g_vanillaCaps remains unpoisoned (50) across >20m pause + re-record");

                // Also verify cold-cache RecordIfMissing with hasBaseSlots=false rejects cap > maxCap:
                uint16_t rejectVal = 0;
                Check(!ComputeSafeVanillaBaseline(cap, exp, false, 0, 240, &rejectVal),
                      "P0Pako: ComputeSafeVanillaBaseline refuses to record cap > maxCap when baseSlots unavailable");

                // 4. ServerExpandInvItem(+3): restore 1460/697 -> 50, expand 50 -> 53 (err=0, +0x18=3), re-apply targetCap
                const ExpandRestorePlan plan =
                    PlanVanillaCapRestoreForExpand(cap, exp, true, saved, true, 50, 240);
                Check(plan.shouldRestore && plan.restoreCap == 50 && plan.usedDerived && !plan.corruptExpands,
                      "P0Pako: pre-call restore plans 50 via authoritative derivedVanilla");
                cap = plan.restoreCap;
                const uint32_t err = SimulateGameServerExpandInvItem(cap, req, exp, 50, 240, 3);
                Check(err == 0u && cap == 53 && req == 3 && exp == 3,
                      "P0Pako: ServerExpandInvItem(+3) succeeds with err=0, cap=53, +0x18=3");

                uint16_t postBase = 0;
                Check(ComputeSafeVanillaBaseline(cap, exp, true, 50, 240, &postBase) && postBase == 53,
                      "P0Pako: post-call baseline updates to 53");
                pakoCache.Set(kBkPako, postBase);
                cap = ComputeConfiguredBucketCapForRole(cap, BucketCapRole::Bag, targetCap, 0);
                Check(cap == targetCap, "P0Pako: re-applies configured target cap after +3 expand");
            }
        }

        // Case E4: Poisoned savedVanilla (1460 / 697) fed directly into PlanVanillaCapRestoreForExpand
        // with hasBaseSlots=true, baseSlots=50, currentExpands=0, maxCap=240 -> derivedVanilla=50 MUST win!
        {
            const ExpandRestorePlan plan1460 =
                PlanVanillaCapRestoreForExpand(1460, 0, true, 1460, true, 50, 240);
            Check(plan1460.shouldRestore && plan1460.restoreCap == 50 && plan1460.usedDerived && !plan1460.corruptExpands,
                  "P0Authoritative: derivedVanilla=50 overrides poisoned savedVanilla=1460");

            const ExpandRestorePlan plan697 =
                PlanVanillaCapRestoreForExpand(697, 0, true, 697, true, 50, 240);
            Check(plan697.shouldRestore && plan697.restoreCap == 50 && plan697.usedDerived && !plan697.corruptExpands,
                  "P0Authoritative: derivedVanilla=50 overrides poisoned savedVanilla=697");

            // Fallback to savedVanilla when hasBaseSlots=false still clamps against maxCap if maxCap > 0
            const ExpandRestorePlan planFallback =
                PlanVanillaCapRestoreForExpand(1460, 0, true, 1460, false, 0, 240);
            Check(planFallback.shouldRestore && planFallback.restoreCap == 240 && !planFallback.usedDerived,
                  "P0Authoritative: fallback savedVanilla clamps against maxCap=240 when baseSlots unavailable");

            // EffectiveBucketExpands: server (+0x18) vs client SetInventoryExpand (+0x1A) vs corrupt
            Check(EffectiveBucketExpands(190, 0) == 190 &&
                  EffectiveBucketExpands(0, 190) == 190 &&
                  EffectiveBucketExpands(3, 10) == 13 &&
                  EffectiveBucketExpands(64136, 0) == 64136,
                  "P0Authoritative: EffectiveBucketExpands handles server +0x18, client +0x1A, and corrupt values");
        }

        // Case E5: Vanilla-maxed player (baseSlots=50, currentExpands=190, maxCap=240, cap=1460)
        // restores to 240 (err==0 on delta==0) AND CheckInventoryMaxSlotCount [420] returns 0 (Medium Bag 1003852),
        // while a 50-slot inflated player returns 1 (auto-expand +3).
        {
            uint16_t maxCapBk = 1460, maxReq = 190, maxExp = 190;
            const ExpandRestorePlan planMax =
                PlanVanillaCapRestoreForExpand(maxCapBk, maxExp, true, 1460, true, 50, 240);
            Check(planMax.shouldRestore && planMax.restoreCap == 240 && planMax.usedDerived,
                  "P0MaxedBag: derivedVanilla restores vanilla-maxed inflated cap 1460 -> 240");
            maxCapBk = planMax.restoreCap;
            const uint32_t errZero = SimulateGameHolderExpandSlotNoLock(maxCapBk, maxReq, maxExp, 50, 240, 0);
            Check(errZero == 0u && maxCapBk == 240 && maxExp == 190,
                  "P0MaxedBag: HolderExpandSlotNoLock(delta=0) succeeds with err=0 at restored cap=240");
            const uint32_t errItem = SimulateGameServerExpandInvItem(maxCapBk, maxReq, maxExp, 50, 240, 3);
            Check(errItem == 0u && maxCapBk == 240 && maxExp == 190,
                  "P0MaxedBag: ServerExpandInvItem(delta=3) at vanilla maxCap=240 succeeds with err=0");

            // CheckInventoryMaxSlotCount [420] read-only helper:
            // Vanilla-maxed (50 + 190 == 240) with inflated cap=1460: original sees 1460 != 240 -> 1,
            // helper overrides to 0 so player receives sellable Medium Bag (1003852).
            Check(EvaluateCheckInventoryMaxSlotCount(1, 1460, 190, 50, 240) == 0u,
                  "P0CheckMaxSlot: vanilla-maxed inflated player (50+190=240, cap=1460) returns 0 (Medium Bag)");
            // Unmaxed (50 + 0 == 50 != 240) with inflated cap=1460: returns 1 (auto-expand +3).
            Check(EvaluateCheckInventoryMaxSlotCount(1, 1460, 0, 50, 240) == 1u,
                  "P0CheckMaxSlot: 50-slot inflated player (50+0=50 != 240, cap=1460) returns 1 (auto-expand +3)");
            // Partially expanded (50 + 187 == 237 != 240) with inflated cap=1460: returns 1.
            Check(EvaluateCheckInventoryMaxSlotCount(1, 1460, 187, 50, 240) == 1u,
                  "P0CheckMaxSlot: 237-slot inflated player returns 1 (auto-expand +3)");
            // Safety fail-closed checks: orig=2, uninflated cap<=maxCap, corrupt expands -> orig unchanged.
            Check(EvaluateCheckInventoryMaxSlotCount(2, 1460, 190, 50, 240) == 2u &&
                  EvaluateCheckInventoryMaxSlotCount(0, 240, 190, 50, 240) == 0u &&
                  EvaluateCheckInventoryMaxSlotCount(1, 50, 0, 50, 240) == 1u &&
                  EvaluateCheckInventoryMaxSlotCount(1, 1460, 64136, 50, 240) == 1u,
                  "P0CheckMaxSlot: fail-closed preserves origResult for null(2), uninflated, or corrupt expands");

            // VendorExpandPrecheck read-only helper (0x143076415 -> 0x14B40D3F0):
            // 50 real slots inflated to 1460 -> reports 50 so vendor +1 bag (50+1 <= 240) succeeds.
            Check(EvaluateVendorExpandCapPrecheck(1460, 1460, 0, 50, 240) == 50u,
                  "P0VendorPrecheck: 50-slot inflated player reports derivedVanilla=50 (buy allowed)");
            // 239 real slots inflated to 1460 -> reports 239 (+1 -> 240 allowed, +2 -> 241 blocked).
            Check(EvaluateVendorExpandCapPrecheck(1460, 1460, 189, 50, 240) == 239u,
                  "P0VendorPrecheck: 239-slot inflated player reports derivedVanilla=239");
            // 240 real slots (vanilla-maxed) inflated to 1460 -> reports 240 so vendor +1 stays blocked like vanilla.
            Check(EvaluateVendorExpandCapPrecheck(1460, 1460, 190, 50, 240) == 240u,
                  "P0VendorPrecheck: vanilla-maxed inflated player reports 240 (buy blocked like vanilla)");
            // Fail-closed: uninflated cap<=maxCap, zero base/max, or corrupt expands -> origCap unchanged.
            Check(EvaluateVendorExpandCapPrecheck(240, 240, 190, 50, 240) == 240u &&
                  EvaluateVendorExpandCapPrecheck(50, 50, 0, 50, 240) == 50u &&
                  EvaluateVendorExpandCapPrecheck(1460, 1460, 64136, 50, 240) == 1460u &&
                  EvaluateVendorExpandCapPrecheck(1460, 1460, 0, 0, 240) == 1460u &&
                  EvaluateVendorExpandCapPrecheck(1460, 1460, 0, 50, 0) == 1460u,
                  "P0VendorPrecheck: fail-closed preserves origCap for uninflated, zero, or corrupt expands");
        }
    }
    {
        // Case F: P2 WouldSteal null kOff_Ent_Comps (+0x68) guard
        struct FakeEnt { uint8_t pad[0x68]; uintptr_t comps; };
        FakeEnt deadEnt{};
        deadEnt.comps = 0;
        uintptr_t dummyComps = 0x12345678ull;
        FakeEnt liveEnt{};
        liveEnt.comps = reinterpret_cast<uintptr_t>(&dummyComps);

        Check(!HasValidOwnCheckTargetComps(0),
              "P2WouldSteal: rejects null target pointer");
        Check(!HasValidOwnCheckTargetComps(reinterpret_cast<uintptr_t>(&deadEnt)),
              "P2WouldSteal: rejects target with null kOff_Ent_Comps (+0x68) before own_check");
        Check(HasValidOwnCheckTargetComps(reinterpret_cast<uintptr_t>(&liveEnt)),
              "P2WouldSteal: accepts target with valid non-null kOff_Ent_Comps (+0x68)");
    }

    // 3. Transition PendingPlayerHolderCache + stale-want adoption (rejects NPCs & wrong player EIDs)
    {
        struct FakeActor  { uint8_t pad[0x60]; uint32_t eid; };
        struct FakeBucket { uint8_t pad[0x20]; };
        struct FakeHolder { uintptr_t vtbl; FakeActor* owner; uintptr_t pad10; FakeBucket** buckets; uint32_t bucketN; };

        FakeActor  actNew{}; actNew.eid = 0xA0100067u;
        FakeActor  actMerc{}; actMerc.eid = 0xA0100004u;
        FakeActor  actNpc{}; actNpc.eid = 0xB0100012u;
        FakeBucket bkSrv{};
        FakeBucket* bkArr[1] = { &bkSrv };
        FakeHolder hSrv{ 0, &actNew, 0, bkArr, 1 };
        FakeHolder hCli{ 0, &actNew, 0, bkArr, 1 };
        FakeHolder hMerc{ 0, &actMerc, 0, bkArr, 1 };
        FakeHolder hNpc{ 0, &actNpc, 0, bkArr, 1 };

        PendingPlayerHolderCache pending;
        Check(!pending.Record(reinterpret_cast<uintptr_t>(&hNpc), actNpc.eid, 0xA0),
              "P0Holder: rejects non-player NPC holder (0xB0 tag)");
        Check(!pending.Record(reinterpret_cast<uintptr_t>(&hNpc), 0, 0xA0),
              "P0Holder: rejects zero ownerEid");
        Check(pending.Record(reinterpret_cast<uintptr_t>(&hMerc), actMerc.eid, 0xA0),
              "P0Holder: caches 0xA0-tagged companion without expanding it");
        Check(pending.Record(reinterpret_cast<uintptr_t>(&hSrv), actNew.eid, 0xA0),
              "P0Holder: caches transition server holder A0100067");

        // While active want is still A0100001, nothing matches
        Check(pending.TakeMatchingServer(0xA0100001u, reinterpret_cast<uintptr_t>(&hCli)) == 0,
              "P0Holder: does not adopt A0100067 while want is still A0100001");

        // FindHolderForBucket resolves bkSrv for A0100067 (not for A0100001)
        uint32_t bIdx = UINT32_MAX;
        Check(pending.FindHolderForBucket(&bkSrv, 0xA0100001u, &bIdx) == 0 && bIdx == UINT32_MAX,
              "P0Holder: FindHolderForBucket rejects stale want EID");
        Check(pending.FindHolderForBucket(&bkSrv, 0xA0100067u, &bIdx) == reinterpret_cast<uintptr_t>(&hSrv) && bIdx == 0,
              "P0Holder: FindHolderForBucket locates pending A0100067 server holder");

        // When client switches to A0100067, TakeMatchingServer adopts hSrv (never hCli or hMerc)
        const uintptr_t adopted = pending.TakeMatchingServer(0xA0100067u, reinterpret_cast<uintptr_t>(&hCli));
        Check(adopted == reinterpret_cast<uintptr_t>(&hSrv),
              "P0Holder: adopts cached server holder A0100067 on actor switch");
        Check(pending.TakeMatchingServer(0xA0100067u, reinterpret_cast<uintptr_t>(&hCli)) == 0,
              "P0Holder: adopted entry removed from pending cache (mercenary untouched)");
    }

    // 4. P1: Breakable yielding mushroom wickerbasket routing
    Check(IsBreakableYieldingWickerBasketPrefab(
              "/object/cd_gimmick/00_common/interior/gimmick_in_dpfo_wickerbasket_07_mushroom_01.prefab", true, true),
          "P1Wicker: routes yielding breakable mushroom wickerbasket_07");
    Check(IsBreakableYieldingWickerBasketPrefab("gimmick_in_dpfo_wickerbasket_08_mushroom_01.prefab", true, true),
          "P1Wicker: routes yielding breakable mushroom wickerbasket_08");
    Check(!IsBreakableYieldingWickerBasketPrefab("gimmick_in_dpfo_wickerbasket_07.prefab", true, false),
          "P1Wicker: skips empty breakable wickerbasket with no yields");
    Check(!IsBreakableYieldingWickerBasketPrefab("gimmick_in_dpfo_wickerbasket_09.prefab", false, true),
          "P1Wicker: skips non-breaking wickerbasket_09");
    Check(!IsBreakableYieldingWickerBasketPrefab("gimmick_breakable_box_01.prefab", true, true),
          "P1Wicker: ignores non-wickerbasket containers");
}

static void BondsV170Tests(const std::wstring& appdata)
{
    printf("\n[v1.7.0] Bonds Catalog, Gift Groups, Sparse Persistence, .cqol Compat, Search & Isolation\n");
    const std::wstring ccDir = appdata + L"\\CrimsonQoL";

    Check(ItemDb::Load(), "Bonds: ItemDb loaded");
    {
        // Phase B boot guard: before Bonds::LoadCatalog(), Auto-Sell must conservatively protect/defer
        Check(!Bonds::IsLoaded(), "v1.7.1 Phase B: Bonds::IsLoaded() is false before LoadCatalog()");
        bool deferredBoot = false;
        Check(Bonds::ShouldAutoSellProtectBondItem(50001u, &deferredBoot) && deferredBoot,
              "v1.7.1 Phase B: ShouldAutoSellProtectBondItem conservatively defers before LoadCatalog()");
        Check(ml::loot::guards::IsProtectedSpecialItem("arrow", false, 50001u, false, Bonds::IsLoaded()),
              "v1.7.1 Phase B: ml::loot::guards::IsProtectedSpecialItem blocks Auto-Sell while Bonds catalog is unloaded");
    }
    Check(Bonds::LoadCatalog(), "Bonds: LoadCatalog succeeds");
    Check(Bonds::IsLoaded(), "v1.7.1 Phase B: Bonds::IsLoaded() is true after LoadCatalog()");

    // 1. Exact catalog counts
    const auto& all = Bonds::All();
    const auto& syns = Bonds::Synergies();
    const auto& sks = Bonds::Skills();
    Check(static_cast<int>(all.size()) == 666, "Bonds: 666 total deduplicated unique named NPCs");
    Check(Bonds::ActionableTotalCount() == 303, "Bonds: 303 actionable NPCs");
    Check(Bonds::WorkerTotalCount() == 277, "Bonds: 277 workers (Varis 164020 excluded)");
    Check(Bonds::NotableTotalCount() == 32, "Bonds: 32 notables");
    Check(Bonds::HybridTotalCount() == 7, "Bonds: 7 hybrids");
    Check(Bonds::CheatOnlyTotalCount() == 46, "Bonds: 46 cheat-only recruitables (Uriel/Grano cleared)");
    Check(static_cast<int>(syns.size()) == 153, "Bonds: 153 synergy pairs");
    Check(static_cast<int>(sks.size()) == 57, "Bonds: 57 management skills");

    int synFriendly = 0, synHostile = 0;
    for (const auto& s : syns)
    {
        if (s.relation == 0) ++synFriendly;
        else if (s.relation == 1) ++synHostile;
    }
    Check(synFriendly == 32 && synHostile == 121, "Bonds: 32 Friendly + 121 Hostile pairs");

    int marHuman = 0, marWitch = 0, giftMapped = 0, unresolvedGroups = 0;
    bool rawGrpOrHexLeak = false;
    for (const auto& npc : all)
    {
        if (npc.marriageable == 1) ++marHuman;
        else if (npc.marriageable == 2) ++marWitch;
        if (!npc.gifts.empty()) ++giftMapped;
        for (const auto& g : npc.gifts)
        {
            if (g.isGroup)
            {
                if (!Bonds::HasGiftGroupLabel(g.key)) ++unresolvedGroups;
            }
            const std::string en = Bonds::GiftDisplayName(g, false);
            const std::string pt = Bonds::GiftDisplayName(g, true);
            if (en.find("grp:") != std::string::npos || pt.find("grp:") != std::string::npos ||
                en.find("0x") != std::string::npos || pt.find("0x") != std::string::npos)
                rawGrpOrHexLeak = true;
        }
    }
    Check(marHuman == 176 && marWitch == 4 && (marHuman + marWitch) == 180,
          "Bonds: 180 marriageable (176 Human + 4 Elemental Witches)");
    Check(giftMapped == 595, "Bonds: 595 gift-mapped NPCs (Boris 200010154 Trust gifts restored; HasRomanceUi==false)");
    Check(Bonds::GiftGroupTableCount() == 64 && unresolvedGroups == 0 && !rawGrpOrHexLeak,
          "Bonds: all 64 gift groups resolved with zero raw grp:/0x leaks");

    // Verify all 7 Orcs with bs[24]==1 are strictly marriageable == 0
    const uint32_t kOrcKeys[] = { 450u, 516u, 519u, 4914u, 1001168u, 1003527u, 1004033u };
    bool allOrcsExcluded = true;
    for (uint32_t ok : kOrcKeys)
    {
        const auto* p = Bonds::Find(ok);
        if (!p || p->marriageable != 0) allOrcsExcluded = false;
    }
    Check(allOrcsExcluded, "Bonds: all 7 Orcs (Valgash/Garkhan/Renee/etc.) excluded from marriageable");

    // Verify Grey-0 portrait & synthetic key
    const auto* grey0 = Bonds::Find(1000006u);
    Check(grey0 != nullptr &&
          grey0->portrait == "cd_portraitimage_nhm_unique_robot_worker_1" &&
          grey0->PortraitIconKey() == (0x84000000u | 1000006u),
          "Bonds: 1000006 Grey-0 portrait and 0x84000000u key verified");

    // 2. Sparse persistence round-trip + Checklist::ComputeStats() invariance
    Paths::DeleteProfile("BondsTestProf");
    Check(Paths::CreateProfile("BondsTestProf"), "Bonds: create BondsTestProf");
    Paths::SetActiveProfile("BondsTestProf");
    Settings::Claim();
    Checklist::Load(false);
    const ChecklistStats statsBefore = Checklist::ComputeStats();
    Bonds::Load();
    Check(Bonds::RecruitedActionableCount() == 0, "Bonds: fresh profile starts at 0 recruited");

    Bonds::BondUserState st1;
    st1.status    = Bonds::kStatusCompleted;
    st1.relState  = Bonds::kRelSpouse;
    st1.trustLive = 87;
    st1.flags     = Bonds::kFlagFavorite | Bonds::kFlagRomanceOverride;
    st1.source    = Bonds::kSourceLive;
    st1.updatedAt = 1766000123LL;
    st1.note      = "Line1\tTabbed\r\nLine2\\Backslash\\end";
    Bonds::SetUserState(439u, st1);          // Lauren (Hybrid, actionable)
    Bonds::SetStatus(441u, Bonds::kStatusRecruited); // Rhett (Synergy-Only, must NOT increment actionable counter)
    Check(Bonds::RecruitedActionableCount() == 1,
          "Bonds: RecruitedActionableCount counts actionable Lauren and excludes synergy-only Rhett");
    Check(Bonds::Save(true), "Bonds: sparse save succeeds");

    // Verify # bonds_v1 header on disk
    {
        FILE* f = _wfopen(Paths::ProfileFile(L"CrimsonQoL.bonds.tsv").c_str(), L"rb");
        char hdr[64] = {};
        if (f) { std::fgets(hdr, sizeof hdr, f); std::fclose(f); }
        Check(std::strncmp(hdr, "# bonds_v1", 10) == 0, "Bonds: file starts with # bonds_v1 header");
    }

    // Reload from disk and verify exact round-trip
    Bonds::Load();
    const auto reloaded = Bonds::StateOf(439u);
    Check(reloaded.status == Bonds::kStatusCompleted &&
          reloaded.relState == Bonds::kRelSpouse &&
          reloaded.trustLive == 87 &&
          reloaded.flags == (Bonds::kFlagFavorite | Bonds::kFlagRomanceOverride) &&
          reloaded.source == Bonds::kSourceLive &&
          reloaded.updatedAt == 1766000123LL &&
          reloaded.note == "Line1\tTabbed\r\nLine2\\Backslash\\end",
          "Bonds: sparse TSV round-trip preserves status/rel_state/trust_live/flags/source/escaped note");

    const ChecklistStats statsAfter = Checklist::ComputeStats();
    Check(statsBefore.total == statsAfter.total &&
          statsBefore.owned == statsAfter.owned &&
          statsBefore.missing == statsAfter.missing,
          "Bonds: mutating Bonds state leaves Checklist::ComputeStats() invariant");

    // 3. Search, sub-tabs, chips, and hybrid deduplication in All
    {
        Bonds::BondFilter fAll;
        fAll.subTab = Bonds::BondSubTab::All;
        const auto resAll = Bonds::QueryNpcs(fAll);
        std::unordered_set<uint32_t> seenAll;
        int matthiasHits = 0;
        for (const auto* n : resAll)
        {
            seenAll.insert(n->charKey);
            if (n->charKey == 50901u) ++matthiasHits;
        }
        Check(static_cast<int>(resAll.size()) == 665 &&
              seenAll.size() == 665u && matthiasHits == 0,
              "Bonds: All sub-tab defaults to showCheatOnly=true, 665 NPCs (unrecruited 50901 Matthias strictly hidden)");

        Bonds::BondFilter fHyb;
        fHyb.subTab = Bonds::BondSubTab::All;
        fHyb.onlyHybrids = true;
        Check(static_cast<int>(Bonds::QueryNpcs(fHyb).size()) == 6,
              "Bonds: onlyHybrids filter returns 6 while unrecruited 50901 Matthias is hidden (7 total)");

        Bonds::BondFilter fMar;
        fMar.subTab = Bonds::BondSubTab::All;
        fMar.onlyMarriageable = true;
        Check(!Bonds::QueryNpcs(fMar).empty(), "Bonds: onlyMarriageable filter returns human/witch NPCs");

        Bonds::BondFilter fFav;
        fFav.subTab = Bonds::BondSubTab::All;
        fFav.onlyFavorites = true;
        const auto resFav = Bonds::QueryNpcs(fFav);
        Check(resFav.size() == 1 && resFav[0]->charKey == 439u, "Bonds: onlyFavorites returns Lauren");

        // Accent-folded search (Portuguese diacritics & gift group search in PT-BR mode)
        Bonds::BondFilter fAccent;
        fAccent.subTab = Bonds::BondSubTab::All;
        fAccent.ptBr = true;
        fAccent.query = "Culinaria"; // folds to match "Culinária"
        Check(!Bonds::QueryNpcs(fAccent).empty(), "Bonds: accent-folded search 'Culinaria' matches PT-BR 'Culinária'");

        Bonds::BondFilter fGift;
        fGift.subTab = Bonds::BondSubTab::All;
        fGift.ptBr = true;
        fGift.query = "Calices"; // folds to match "Cálices" gift group
        Check(!Bonds::QueryNpcs(fGift).empty(), "Bonds: accent-folded search 'Calices' matches gift group 'Cálices'");

        Bonds::BondFilter fSynFr;
        fSynFr.subTab = Bonds::BondSubTab::Synergies;
        fSynFr.synergyRelFilter = 1;
        Check(static_cast<int>(Bonds::QuerySynergies(fSynFr).size()) == 32, "Bonds: Synergies Friendly filter = 32");
        fSynFr.synergyRelFilter = 2;
        Check(static_cast<int>(Bonds::QuerySynergies(fSynFr).size()) == 121, "Bonds: Synergies Hostile filter = 121");
    }

    // 4. .cqol backwards-compatibility matrix: 7-entry full + 6-entry pre-bonds + 5-entry legacy
    {
        const std::wstring cqol7 = ccDir + L"\\test_v170_7entry_bonds.cqol";
        Check(Settings::ExportPortableBackup(cqol7.c_str()), "Bonds .cqol: ExportPortableBackup writes 7-entry bundle");

        Bonds::ClearAll();
        Check(Bonds::StateOf(439u).IsDefault(), "Bonds .cqol: ClearAll clears bonds before 7-entry import");
        Check(Settings::ImportPortableBackup(cqol7.c_str()), "Bonds .cqol: ImportPortableBackup restores 7-entry bundle");
        Bonds::Load();
        Check(Bonds::StateOf(439u).status == Bonds::kStatusCompleted &&
              Bonds::StateOf(439u).note == "Line1\tTabbed\r\nLine2\\Backslash\\end",
              "Bonds .cqol: 7-entry import restores CrimsonQoL.bonds.tsv cleanly");

        // Synthesize a 6-entry pre-bonds .cqol (has opened_chests.tsv, lacks bonds.tsv)
        const std::wstring cqol6 = ccDir + L"\\test_v170_6entry_prebonds.cqol";
        {
            FILE* f = _wfopen(cqol6.c_str(), L"wb");
            Check(f != nullptr, "Bonds .cqol: create 6-entry pre-bonds bundle");
            if (f)
            {
                const char magic[8] = { 'C','Q','O','L','B','K','1','\0' };
                std::fwrite(magic, 1, 8, f);
                auto putU32 = [&](uint32_t v) {
                    const uint8_t b[4] = {
                        static_cast<uint8_t>(v & 0xFFu), static_cast<uint8_t>((v >> 8) & 0xFFu),
                        static_cast<uint8_t>((v >> 16) & 0xFFu), static_cast<uint8_t>((v >> 24) & 0xFFu)
                    };
                    std::fwrite(b, 1, 4, f);
                };
                auto putU64 = [&](uint64_t v) {
                    uint8_t b[8];
                    for (int i = 0; i < 8; ++i) b[i] = static_cast<uint8_t>((v >> (i * 8)) & 0xFFu);
                    std::fwrite(b, 1, 8, f);
                };
                auto putEntry = [&](const std::string& name, const std::string& data) {
                    const uint8_t n = static_cast<uint8_t>(name.size());
                    std::fwrite(&n, 1, 1, f);
                    std::fwrite(name.data(), 1, name.size(), f);
                    putU64(static_cast<uint64_t>(data.size()));
                    if (!data.empty()) std::fwrite(data.data(), 1, data.size(), f);
                };
                putU32(6u);
                putEntry("CrimsonQoL.ini", "[CrimsonQoL]\nConfigVersion=10\nEnabled=0\n");
                putEntry("CrimsonQoL.checklist.tsv", "# MasterLooter Checklist progression\n#NO_LEGACY_IMPORT\t1\nkey\tseen\tmanual\tfound\n");
                putEntry("CrimsonQoL.pins.tsv", "");
                putEntry("CrimsonQoL.opened_chests.tsv", "# MasterLooter Opened Chests\nx\ty\tz\tkey\tname\n10.0\t2.0\t20.0\t0\tPreBondsChest\n");
                putEntry("CrimsonQoL.goals.tsv", "");
                putEntry("CrimsonQoL.routes.tsv", "");
                std::fclose(f);
            }
        }
        Check(Settings::ImportPortableBackup(cqol6.c_str()),
              "Bonds .cqol: ImportPortableBackup accepts 6-entry pre-bonds bundle missing CrimsonQoL.bonds.tsv");
        OpenedChests::Load();
        Bonds::Load();
        Check(OpenedChests::IsOpened(10.0f, 2.0f, 20.0f) && Bonds::StateOf(439u).IsDefault(),
              "Bonds .cqol: 6-entry import preserves opened_chests and cleanly clears missing bonds.tsv");

        DeleteFileW(cqol7.c_str());
        DeleteFileW(cqol6.c_str());
    }

    Paths::SetActiveProfile("Default");
    Paths::DeleteProfile("BondsTestProf");
}

static void V170LiveFixTests()
{
    // 1. Regression test for v2.07.03 corpse-looting descriptor parser matcher:
    //    real 0x07EA (TrocTrProcessLootingDeadDropOnceTimer) must match, while
    //    unrelated size-7 descriptor 0x0821 (with B8 FF FF 00 00 sentinel) must be rejected.
    {
        // Synthetic code matching 0x07EA (+0x30A67E0): reads u32 at [rax+0x03] and
        // loads RIP-relative log string referencing Deadbody / processLootingDrop.
        const uintptr_t kFnAddr = 0x1430A67E0ull;
        const uintptr_t kDeadbodyStrAddr = 0x1460EDA00ull;
        const uintptr_t kLootingDropStrAddr = 0x1460EDA88ull;

        std::vector<uint8_t> code07EA(0x30, 0x90);
        // +0x00: 49 8B 40 18 (mov rax, [r8+0x18])
        code07EA[0] = 0x49; code07EA[1] = 0x8B; code07EA[2] = 0x40; code07EA[3] = 0x18;
        // +0x04: 8B 48 03 (mov ecx, [rax+0x03])
        code07EA[4] = 0x8B; code07EA[5] = 0x48; code07EA[6] = 0x03;
        // +0x10: 48 8D 05 <rel32> -> kDeadbodyStrAddr
        code07EA[0x10] = 0x48; code07EA[0x11] = 0x8D; code07EA[0x12] = 0x05;
        const int32_t relDead = static_cast<int32_t>(kDeadbodyStrAddr - (kFnAddr + 0x10 + 7));
        std::memcpy(code07EA.data() + 0x13, &relDead, sizeof(relDead));

        auto mockRead = [&](uintptr_t addr, char* out, size_t cap) -> bool {
            if (addr == kDeadbodyStrAddr)
            {
                std::snprintf(out, cap, "Actor[%%lld/%%lld/%%S] Deadbody not found");
                return true;
            }
            if (addr == kLootingDropStrAddr)
            {
                std::snprintf(out, cap, "Actor[%%lld/%%lld/%%S]processLootingDrop failed");
                return true;
            }
            return false;
        };

        Check(ml::loot::guards::MatchesCorpseSearchParserCode(code07EA.data(), code07EA.size(), kFnAddr, mockRead),
              "Corpse desc matcher: real 0x07EA parser with [rax+3] + Deadbody LEA matches");

        // Also verify matching via processLootingDrop string alone
        const int32_t relDrop = static_cast<int32_t>(kLootingDropStrAddr - (kFnAddr + 0x10 + 7));
        std::memcpy(code07EA.data() + 0x13, &relDrop, sizeof(relDrop));
        Check(ml::loot::guards::MatchesCorpseSearchParserCode(code07EA.data(), code07EA.size(), kFnAddr, mockRead),
              "Corpse desc matcher: 0x07EA parser with processLootingDrop LEA matches");

        // Real 0x0821 (+0x30AB890) snippet: has B8 FF FF 00 00 + 8B 55 03, NO Deadbody/processLootingDrop
        const uint8_t code0821[] = {
            0x49, 0x8B, 0x68, 0x18,       // mov rbp, [r8+0x18]
            0xB8, 0xFF, 0xFF, 0x00, 0x00, // mov eax, 0xFFFF
            0x66, 0x89, 0x44, 0x24, 0x60, // mov [rsp+0x60], ax
            0x8B, 0x55, 0x03,             // mov edx, [rbp+0x03]
            0x48, 0x8D, 0x05, 0x7C, 0xE8, 0xC6, 0x02, // lea rax, [unrelated rdata]
            0xC3
        };
        Check(!ml::loot::guards::MatchesCorpseSearchParserCode(code0821, sizeof(code0821), 0x1430AB890ull, mockRead),
              "Corpse desc matcher: rejects false-positive 0x0821 size-7 descriptor");

        // Reject when target read at +0x03 is absent even if string matches
        std::vector<uint8_t> noReadAt3 = code07EA;
        noReadAt3[4] = 0x90; noReadAt3[5] = 0x90; noReadAt3[6] = 0x90;
        Check(!ml::loot::guards::MatchesCorpseSearchParserCode(noReadAt3.data(), noReadAt3.size(), kFnAddr, mockRead),
              "Corpse desc matcher: rejects parser that does not read target u32 at +0x03");
    }

    // 2. Bonds localized PT-BR alphabetical sorting (accent-folded; Edelyn & Oldren)
    {
        Check(Bonds::LoadCatalog(), "Bonds live fixes: catalog loaded");

        Bonds::BondFilter fPt;
        fPt.subTab = Bonds::BondSubTab::All;
        fPt.ptBr   = true;
        fPt.showCheatOnly = true;
        const auto ptList = Bonds::QueryNpcs(fPt);
        Check(ptList.size() == 665u,
              "Bonds PT-BR sort: All Named list (incl. cheat-only) has 665 NPCs while unrecruited 50901 Matthias is hidden (666 total)");

        bool ptSorted = true;
        int idxEdelynPt = -1, idxOldrenPt = -1, idxAbbessPt = -1, idxAdrianPt = -1, idxAldenPt = -1, idxAlexiusPt = -1;
        for (size_t i = 0; i < ptList.size(); ++i)
        {
            if (i > 0 && ptList[i - 1]->sortKeyPtBr > ptList[i]->sortKeyPtBr)
                ptSorted = false;
            const uint32_t ck = ptList[i]->charKey;
            if (ck == 1002092u) idxEdelynPt = static_cast<int>(i);
            else if (ck == 1002280u) idxOldrenPt = static_cast<int>(i);
            else if (ptList[i]->nameEn == "Abbess Marina") idxAbbessPt = static_cast<int>(i);
            else if (ptList[i]->nameEn == "Adrian Alfonso") idxAdrianPt = static_cast<int>(i);
            else if (ptList[i]->nameEn == "Alden") idxAldenPt = static_cast<int>(i);
            else if (ptList[i]->nameEn == "Alexius") idxAlexiusPt = static_cast<int>(i);
        }
        Check(ptSorted, "Bonds PT-BR sort: all 666 NPCs strictly ordered by accent-folded PT-BR display name");
        Check(idxEdelynPt > idxAdrianPt && idxAbbessPt >= 0 && idxAdrianPt > idxAbbessPt,
              "Bonds PT-BR sort: Edelyn (EN Adeline) sorts under E, NOT between Abadessa Marina and Adrian Alfonso");
        Check(idxOldrenPt > idxAlexiusPt && idxAldenPt >= 0 && idxAlexiusPt > idxAldenPt,
              "Bonds PT-BR sort: Oldren (EN Aldwin) sorts under O, NOT between Alden and Alexius");

        // Verify EN mode sorts by EN display name (Adeline and Aldwin under A)
        Bonds::BondFilter fEn;
        fEn.subTab = Bonds::BondSubTab::All;
        fEn.ptBr   = false;
        fEn.showCheatOnly = true;
        const auto enList = Bonds::QueryNpcs(fEn);
        bool enSorted = true;
        int idxAdelineEn = -1, idxAdrianEn = -1, idxAldwinEn = -1, idxAlexiusEn = -1;
        for (size_t i = 0; i < enList.size(); ++i)
        {
            if (i > 0 && enList[i - 1]->sortKeyEn > enList[i]->sortKeyEn)
                enSorted = false;
            if (enList[i]->charKey == 1002092u) idxAdelineEn = static_cast<int>(i);
            else if (enList[i]->nameEn == "Adrian Alfonso") idxAdrianEn = static_cast<int>(i);
            else if (enList[i]->charKey == 1002280u) idxAldwinEn = static_cast<int>(i);
            else if (enList[i]->nameEn == "Alexius") idxAlexiusEn = static_cast<int>(i);
        }
        Check(enSorted && idxAdelineEn >= 0 && idxAdelineEn < idxAdrianEn &&
              idxAldwinEn >= 0 && idxAldwinEn < idxAlexiusEn,
              "Bonds EN sort: Adeline and Aldwin sort under A in EN mode");

        // Verify Synergies sort: Friendly before Hostile, alphabetically by PT-BR npcA/npcB
        Bonds::BondFilter fSyn;
        fSyn.subTab = Bonds::BondSubTab::Synergies;
        fSyn.ptBr   = true;
        const auto synPt = Bonds::QuerySynergies(fSyn);
        bool synOrdered = !synPt.empty();
        for (size_t i = 1; i < synPt.size(); ++i)
        {
            if (synPt[i - 1]->relation > synPt[i]->relation) { synOrdered = false; break; }
            if (synPt[i - 1]->relation == synPt[i]->relation)
            {
                const auto* a0 = Bonds::Find(synPt[i - 1]->npcA);
                const auto* a1 = Bonds::Find(synPt[i]->npcA);
                if (a0 && a1 && a0->sortKeyPtBr > a1->sortKeyPtBr) { synOrdered = false; break; }
            }
        }
        Check(synOrdered, "Bonds Synergies PT-BR sort: Friendly before Hostile and alphabetically ordered");
    }

    // 3. Full PT-BR coverage for every distinct facility_hint across all 57 skill rows
    {
        const auto& skills = Bonds::Skills();
        Check(skills.size() == 57u, "Bonds facility_hint: 57 skills loaded");
        std::unordered_set<std::string> distinctHints;
        int missing = 0;
        int untranslated = 0;
        for (const auto& sk : skills)
        {
            if (sk.facilityHint.empty()) { ++missing; continue; }
            distinctHints.insert(sk.facilityHint);
            if (!Bonds::HasFacilityHintLabel(sk.facilityHint)) ++missing;
            const char* pt = Bonds::FacilityHintLabel(sk.facilityHint, true);
            if (!pt || !*pt || sk.facilityHint == pt) ++untranslated;
        }
        Check(distinctHints.size() == 21u && Bonds::FacilityHintTableCount() == 21,
              "Bonds facility_hint: all 21 distinct facility hints cataloged");
        Check(missing == 0 && untranslated == 0,
              "Bonds facility_hint: 100% PT-BR translation coverage with zero English leaks across all 57 skills");
        Check(strcmp(Bonds::FacilityHintLabel("Clothier (Weaver)", true), "Alfaiataria (Tecelão)") == 0 &&
              strcmp(Bonds::FacilityHintLabel("Sawmill (Carpenter) / Clothier (Tailor)", true),
                     "Serraria (Carpinteiro) / Alfaiataria (Alfaiate)") == 0 &&
              strcmp(Bonds::FacilityHintLabel("Clothier (Weaver)", false), "Clothier (Weaver)") == 0,
              "Bonds facility_hint: spot-checked PT-BR and EN returns match expected labels");
    }

    // 4. Singular/plural PT-BR keys and zero duplicate keys in CrimsonQoL.pt-br.txt
    {
        Text::Load("pt-br");
        Check(strcmp(TR("Employable"), "Contratáveis") == 0 &&
              strcmp(TR("Employable#singular"), "Contratável") == 0 &&
              strcmp(TR("Recruited"), "Recrutados") == 0 &&
              strcmp(TR("Recruited#singular"), "Recrutado") == 0 &&
              strcmp(TR("Friendly"), "Amigáveis") == 0 &&
              strcmp(TR("Friendly#singular"), "Amigável") == 0 &&
              strcmp(TR("Hostile"), "Hostis") == 0 &&
              strcmp(TR("Hostile#singular"), "Hostil") == 0,
              "Bonds PT-BR singular/plural keys resolve accurately without collisions");
        Text::Load("");

        std::string ptRaw;
        bool fromFile = false;
        Check(Paths::ReadDataText(L"CrimsonQoL.pt-br.txt", L"ML_LANG_PT_BR", ptRaw, &fromFile),
              "CrimsonQoL.pt-br.txt readable for duplicate-key audit");
        std::unordered_set<std::string> seenKeys;
        int dupCount = 0;
        size_t pos = 0;
        while (pos < ptRaw.size())
        {
            size_t eol = ptRaw.find('\n', pos);
            if (eol == std::string::npos) eol = ptRaw.size();
            std::string line = ptRaw.substr(pos, eol - pos);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            pos = (eol < ptRaw.size()) ? (eol + 1) : ptRaw.size();
            if (line.empty() || line[0] == '#') continue;
            const size_t tab = line.find('\t');
            const std::string key = (tab == std::string::npos) ? line : line.substr(0, tab);
            if (!seenKeys.insert(key).second) ++dupCount;
        }
        Check(dupCount == 0 && seenKeys.size() > 1300u,
              "CrimsonQoL.pt-br.txt has zero duplicate keys");
    }
}

static void BondsPhase2LiveSyncTests()
{
    // 1. Pure binary layout extractors: positive match + negative rejections
    {
        auto writeU32 = [](uint8_t* p, uint32_t v) {
            p[0] = static_cast<uint8_t>(v & 0xFFu);
            p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
            p[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
            p[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
        };

        const uint64_t chrTableRva = 0x070AB110ull;
        const uint64_t gfRva = 0x01A70322ull;
        const uint64_t gaRva = 0x01A7048Aull;

        uint8_t gfBuf[0x80] = {};
        // +0x00: mov rax, [rcx+0x68]; mov rdi, [rax+0x140]
        gfBuf[0] = 0x48; gfBuf[1] = 0x8B; gfBuf[2] = 0x41; gfBuf[3] = 0x68;
        gfBuf[4] = 0x48; gfBuf[5] = 0x8B; gfBuf[6] = 0xB8; writeU32(gfBuf + 7, 0x140u);
        // +0x18: mov rcx, [rip+disp32] -> chrTableRva
        gfBuf[0x18] = 0x48; gfBuf[0x19] = 0x8B; gfBuf[0x1A] = 0x0D;
        writeU32(gfBuf + 0x1B, static_cast<uint32_t>(chrTableRva - (gfRva + 0x18 + 7)));
        // +0x66: mov rbx, [rax+0x08]
        gfBuf[0x66] = 0x48; gfBuf[0x67] = 0x8B; gfBuf[0x68] = 0x58; gfBuf[0x69] = 0x08;

        uint8_t gaBuf[0x90] = {};
        gaBuf[0] = 0x48; gaBuf[1] = 0x8B; gaBuf[2] = 0x41; gaBuf[3] = 0x68;
        gaBuf[4] = 0x48; gaBuf[5] = 0x8B; gaBuf[6] = 0xB0; writeU32(gaBuf + 7, 0x140u);
        gaBuf[0x17] = 0x48; gaBuf[0x18] = 0x8B; gaBuf[0x19] = 0x0D;
        writeU32(gaBuf + 0x1A, static_cast<uint32_t>(chrTableRva - (gaRva + 0x17 + 7)));
        gaBuf[0x7F] = 0x48; gaBuf[0x80] = 0x8B; gaBuf[0x81] = 0x58; gaBuf[0x82] = 0x08;

        uint8_t faBuf[0x40] = {};
        // shl rdi, 5; add rdi, [r11+0x38]
        faBuf[0x10] = 0x48; faBuf[0x11] = 0xC1; faBuf[0x12] = 0xE7; faBuf[0x13] = 0x05;
        faBuf[0x14] = 0x49; faBuf[0x15] = 0x03; faBuf[0x16] = 0x7B; faBuf[0x17] = 0x38;

        uint8_t svPre[0x20] = {};
        // lea r15, [rsi+0x18]
        svPre[0x04] = 0x4C; svPre[0x05] = 0x8D; svPre[0x06] = 0x7E; svPre[0x07] = 0x18;

        uint8_t svLoop[0x40] = {};
        const uint8_t svPat[] = { 0x48, 0x8B, 0x78, 0x08, 0x8B, 0x40, 0x10, 0x48, 0x6B, 0xF0, 0x78, 0x48, 0x03, 0xF7, 0x48, 0x3B, 0xFE };
        memcpy(svLoop, svPat, sizeof svPat);
        svLoop[0x2D] = 0x0F; svLoop[0x2E] = 0xB7; svLoop[0x2F] = 0x57; svLoop[0x30] = 0x64;

        compat::BondsLiveLayout out{};
        Check(compat::ExtractFriendlyOffsetsFromCode(gfBuf, sizeof gfBuf, gfRva,
                                                     gaBuf, sizeof gaBuf, gaRva,
                                                     faBuf, sizeof faBuf,
                                                     svPre, sizeof svPre,
                                                     svLoop, sizeof svLoop,
                                                     chrTableRva, &out) &&
              out.friendlyValid &&
              out.friendlyMgrOff == 0x140u &&
              out.friendlyMapOff == 0x18u &&
              out.affinityVecOff == 0x38u &&
              out.friendlyEntryStride == 0x78u &&
              out.friendlyEntryExpOff == 0x08u &&
              out.friendlyEntryRowOff == 0x64u,
              "Bonds Phase 2: ExtractFriendlyOffsetsFromCode positive match extracts all offsets");

        // Negative 1: wrong characterinfo global RVA rejected
        compat::BondsLiveLayout bad{};
        Check(!compat::ExtractFriendlyOffsetsFromCode(gfBuf, sizeof gfBuf, gfRva,
                                                      gaBuf, sizeof gaBuf, gaRva,
                                                      faBuf, sizeof faBuf,
                                                      svPre, sizeof svPre,
                                                      svLoop, sizeof svLoop,
                                                      chrTableRva + 0x100u, &bad) && !bad.friendlyValid,
              "Bonds Phase 2: ExtractFriendlyOffsetsFromCode rejects mismatched characterinfo RVA");

        // Negative 2: GetAffinity FriendlyMgr offset disagrees with GetFriendly
        uint8_t gaBad[0x90] = {};
        memcpy(gaBad, gaBuf, sizeof gaBuf);
        writeU32(gaBad + 7, 0x148u);
        bad = {};
        Check(!compat::ExtractFriendlyOffsetsFromCode(gfBuf, sizeof gfBuf, gfRva,
                                                      gaBad, sizeof gaBad, gaRva,
                                                      faBuf, sizeof faBuf,
                                                      svPre, sizeof svPre,
                                                      svLoop, sizeof svLoop,
                                                      chrTableRva, &bad) && !bad.friendlyValid,
              "Bonds Phase 2: ExtractFriendlyOffsetsFromCode rejects disagreed FriendlyManager offset");

        // Marital extractor positive + negative checks
        uint8_t imPre[0x20] = {};
        imPre[0] = 0x48; imPre[1] = 0x8B; imPre[2] = 0x41; imPre[3] = 0x68;
        imPre[4] = 0x48; imPre[5] = 0x8B; imPre[6] = 0xB8; writeU32(imPre + 7, 0x168u);

        uint8_t imLoop[0x50] = {};
        imLoop[0] = 0x4C; imLoop[1] = 0x8B; imLoop[2] = 0x87; writeU32(imLoop + 3, 0x2B0u);
        imLoop[7] = 0x44; imLoop[8] = 0x8B; imLoop[9] = 0x8F; writeU32(imLoop + 10, 0x2B8u);
        imLoop[0x0E] = 0x49; imLoop[0x0F] = 0xC1; imLoop[0x10] = 0xE1; imLoop[0x11] = 0x04;
        imLoop[0x21] = 0x48; imLoop[0x22] = 0x6B; imLoop[0x23] = 0xD1; imLoop[0x24] = 0x38;
        imLoop[0x3C] = 0x80; imLoop[0x3D] = 0x78; imLoop[0x3E] = 0x0E; imLoop[0x3F] = 0x02;

        uint8_t fmPre[0x20] = {};
        fmPre[0] = 0x48; fmPre[1] = 0x8B; fmPre[2] = 0x41; fmPre[3] = 0x68;
        fmPre[0x0A] = 0x4C; fmPre[0x0B] = 0x8B; fmPre[0x0C] = 0x98; writeU32(fmPre + 0x0D, 0x168u);

        uint8_t fmLoop[0x40] = {};
        fmLoop[0] = 0x41; fmLoop[1] = 0x39; fmLoop[2] = 0x83; writeU32(fmLoop + 3, 0x2B8u);
        fmLoop[0x0D] = 0x49; fmLoop[0x0E] = 0x03; fmLoop[0x0F] = 0x8B; writeU32(fmLoop + 0x10, 0x2B0u);
        fmLoop[0x1A] = 0x48; fmLoop[0x1B] = 0x6B; fmLoop[0x1C] = 0xD1; fmLoop[0x1D] = 0x38;
        fmLoop[0x27] = 0x66; fmLoop[0x28] = 0x44; fmLoop[0x29] = 0x3B; fmLoop[0x2A] = 0x40; fmLoop[0x2B] = 0x0C;

        Check(compat::ExtractMaritalOffsetsFromCode(imPre, sizeof imPre, imLoop, sizeof imLoop,
                                                    fmPre, sizeof fmPre, fmLoop, sizeof fmLoop, &out) &&
              out.maritalValid &&
              out.fieldMgrOff == 0x168u &&
              out.maritalVecPtrOff == 0x2B0u &&
              out.maritalVecCountOff == 0x2B8u &&
              out.maritalEntryStride == 0x38u &&
              out.maritalCharRowOff == 0x0Cu &&
              out.maritalStateOff == 0x0Eu,
              "Bonds Phase 2: ExtractMaritalOffsetsFromCode positive match extracts all offsets");

        // Negative: mismatched stride rejected
        uint8_t fmBadLoop[0x40] = {};
        memcpy(fmBadLoop, fmLoop, sizeof fmLoop);
        fmBadLoop[0x1D] = 0x40;
        bad = {};
        Check(!compat::ExtractMaritalOffsetsFromCode(imPre, sizeof imPre, imLoop, sizeof imLoop,
                                                     fmPre, sizeof fmPre, fmBadLoop, sizeof fmBadLoop, &bad) && !bad.maritalValid,
              "Bonds Phase 2: ExtractMaritalOffsetsFromCode rejects stride mismatch");
    }

    // 2. Pure clamping, marital priority merge, and non-destructive EffectiveStatus/EffectiveRelState
    {
        Check(Bonds::ClampLiveScore(-500) == -100 &&
              Bonds::ClampLiveScore(-100) == -100 &&
              Bonds::ClampLiveScore(0) == 0 &&
              Bonds::ClampLiveScore(67) == 67 &&
              Bonds::ClampLiveScore(100) == 100 &&
              Bonds::ClampLiveScore(9999) == 100,
              "Bonds Phase 2: ClampLiveScore bounds [-100, 100]");

        Check(Bonds::MergeMaritalState(Bonds::kRelNone, Bonds::kRelDivorced) == Bonds::kRelDivorced &&
              Bonds::MergeMaritalState(Bonds::kRelDivorced, Bonds::kRelCourting) == Bonds::kRelCourting &&
              Bonds::MergeMaritalState(Bonds::kRelCourting, Bonds::kRelSpouse) == Bonds::kRelSpouse &&
              Bonds::MergeMaritalState(Bonds::kRelSpouse, Bonds::kRelCourting) == Bonds::kRelSpouse &&
              Bonds::MergeMaritalState(Bonds::kRelCourting, 99u) == Bonds::kRelCourting,
              "Bonds Phase 2: MergeMaritalState prioritizes Spouse > Courting > Divorced > Single");

        Bonds::BondUserState manual{};
        Bonds::BondLiveState live{};
        live.synced = true;
        live.liveKnown = true;
        live.hasLiveFriendly = true;
        live.liveFriendly = 45;
        Check(Bonds::EffectiveStatus(manual, live) == Bonds::kStatusMet,
              "Bonds Phase 2: unset manual status enriched to Met by live known");

        live.liveRecruited = true;
        Check(Bonds::EffectiveStatus(manual, live) == Bonds::kStatusRecruited,
              "Bonds Phase 2: unset manual status enriched to Recruited by live worker");

        // Explicit manual overrides are strictly preserved
        manual.status = Bonds::kStatusCompleted;
        Check(Bonds::EffectiveStatus(manual, live) == Bonds::kStatusCompleted,
              "Bonds Phase 2: manual Completed status preserved over live Recruited");
        manual.status = Bonds::kStatusMet;
        Check(Bonds::EffectiveStatus(manual, live) == Bonds::kStatusMet,
              "Bonds Phase 2: manual Met override preserved over live Recruited");

        // Marital merge preserves manual override and switches DisplayScore to Romance Affinity when Dating/Married
        Bonds::BondUserState relManual{};
        live.hasLiveMarriage = true;
        live.liveMarriageState = Bonds::kRelSpouse;
        live.hasLiveAffinity = true;
        live.liveAffinity = 88;
        Check(Bonds::EffectiveRelState(relManual, live) == Bonds::kRelSpouse &&
              live.IsUsingRomanceAffinity() && live.DisplayScore() == 88,
              "Bonds Phase 2: unset relState enriched to Spouse and DisplayScore prefers Romance Affinity");

        relManual.relState = Bonds::kRelDivorced;
        Check(Bonds::EffectiveRelState(relManual, live) == Bonds::kRelDivorced,
              "Bonds Phase 2: explicit manual relState override preserved over live Spouse");
    }

    // 3. End-to-end live snapshot apply, key matching, manual preservation, and clean unload reset
    {
        Check(Bonds::LoadCatalog(), "Bonds Phase 2: catalog loaded");
        Bonds::ClearAll();
        Bonds::ClearLiveState(Bonds::LiveSyncStatus::WaitingSave);

        // Set manual note + favorite + override on 439 (Lauren), keep 409 (Ryan) unset
        Bonds::SetNote(439u, "Keep my manual note intact");
        Bonds::SetFlag(439u, Bonds::kFlagFavorite, true);
        Bonds::SetStatus(439u, Bonds::kStatusCompleted);
        const int beforeRec = Bonds::RecruitedActionableCount();
        Check(beforeRec == 1, "Bonds Phase 2: baseline recruited count = 1 (manual Lauren)");

        Bonds::BondLiveState ryanLive{};
        ryanLive.synced = true;
        ryanLive.liveKnown = true;
        ryanLive.hasLiveFriendly = true;
        ryanLive.liveFriendly = 55;
        ryanLive.liveRecruited = true;

        Bonds::BondLiveState laurenLive{};
        laurenLive.synced = true;
        laurenLive.liveKnown = true;
        laurenLive.hasLiveFriendly = true;
        laurenLive.liveFriendly = 100;
        laurenLive.hasLiveMarriage = true;
        laurenLive.liveMarriageState = Bonds::kRelCourting;

        Bonds::BondLiveSnapshot sum{};
        sum.status = Bonds::LiveSyncStatus::Active;
        sum.matchedCount = 2;
        sum.friendlyCount = 2;
        sum.nonZeroCount = 2;
        sum.recruitedCount = 1;
        sum.marriageCount = 1;
        Bonds::ApplyLiveSnapshot(Bonds::LiveSyncStatus::Active,
                                 { { 409u, ryanLive }, { 439u, laurenLive } }, sum);

        // Ryan (409) matched by charKey -> counted in RecruitedActionableCount & recruit filter,
        // while manual BondUserState stays untouched/default!
        Check(Bonds::LiveSummary().status == Bonds::LiveSyncStatus::Active &&
              Bonds::LiveSummary().matchedCount == 2 &&
              Bonds::LiveStateOf(409u).liveFriendly == 55 &&
              Bonds::LiveStateOf(409u).liveRecruited &&
              Bonds::StateOf(409u).IsDefault(),
              "Bonds Phase 2: ApplyLiveSnapshot matches Ryan(409) without mutating manual BondUserState");
        Check(Bonds::RecruitedActionableCount() == 2,
              "Bonds Phase 2: live recruited Ryan(409) increments RecruitedActionableCount to 2");

        Bonds::BondFilter fRec;
        fRec.subTab = Bonds::BondSubTab::All;
        fRec.recruitFilter = 1;
        const auto recList = Bonds::QueryNpcs(fRec);
        bool saw409 = false, saw439 = false;
        for (const auto* n : recList)
        {
            if (n->charKey == 409u) saw409 = true;
            if (n->charKey == 439u) saw439 = true;
        }
        Check(!saw409 && saw439, "Bonds Phase 2: QueryNpcs Recruited filter includes manual(439) and excludes comrade(409) [v1.7.1]");

        // Manual note, favorite, and override on 439 strictly preserved
        const auto st439 = Bonds::StateOf(439u);
        Check(st439.status == Bonds::kStatusCompleted &&
              (st439.flags & Bonds::kFlagFavorite) != 0 &&
              st439.note == "Keep my manual note intact",
              "Bonds Phase 2: manual note, favorite, and status override strictly preserved after live sync");

        // Unload/profile switch reset clears live data without touching manual data
        Bonds::ClearLiveState(Bonds::LiveSyncStatus::WaitingSave);
        Check(Bonds::LiveSummary().status == Bonds::LiveSyncStatus::WaitingSave &&
              Bonds::LiveSummary().matchedCount == 0 &&
              !Bonds::LiveStateOf(409u).synced &&
              Bonds::RecruitedActionableCount() == 1 &&
              Bonds::StateOf(439u).note == "Keep my manual note intact",
              "Bonds Phase 2: ClearLiveState cleanly resets live data on unload while keeping manual state intact");

        Bonds::ClearAll();
    }

    // 4. Phase 2 PT-BR localization keys
    {
        Text::Load("pt-br");
        Check(strcmp(TR("Live"), "Ao vivo") == 0 &&
              strcmp(TR("Live: active"), "Ao vivo: ativo") == 0 &&
              strcmp(TR("Live: waiting for save"), "Ao vivo: aguardando save") == 0 &&
              strcmp(TR("Live: unavailable"), "Ao vivo: indisponível") == 0 &&
              strcmp(TR("Affinity / Trust"), "Afinidade / Confiança") == 0 &&
              strcmp(TR("Romance Affinity"), "Afinidade de Romance") == 0,
              "Bonds Phase 2: all new PT-BR live-sync keys resolve accurately");
        Text::Load("");
    }
}

static void BondsOption3Tests()
{
    printf("\n[v1.7.0] Bonds Option 3: Expanded Named NPCs, Regions, Cheat-Only, Trust Rewards & Spoiler Masking\n");
    Check(Bonds::LoadCatalog(), "Bonds Option 3: catalog loaded");
    Bonds::ClearAll();
    Bonds::ClearLiveState(Bonds::LiveSyncStatus::WaitingSave);

    // 1. Backward-compatible 15-column legacy TSV parsing + Option 3 19-column + reward TSV parsing
    {
        Bonds::BondNpc legacyNpc;
        const std::string legacyLine =
            "999001\tLegacy Hero\tHerói Legado\t3\t1\t1\titem:53:+100\tHernand\tHernand\t66002\t\t\t\t0\t";
        Check(Bonds::ParseBondLineForTest(legacyLine, legacyNpc) &&
              legacyNpc.charKey == 999001u &&
              legacyNpc.regionEn.empty() && !legacyNpc.locationSpoiler && !legacyNpc.isDlcOnly &&
              !legacyNpc.IsCheatOnly() && !legacyNpc.IsNamedNpc(),
              "Bonds Option 3: legacy 15-column bonds TSV line parses cleanly with safe defaults");

        Bonds::BondNpc extNpc;
        const std::string extLine =
            "999002\tExtended NPC\tNPC Estendido\t96\t0\t1\titem:53:+100\tGreymanes\tJubas Cinzentas\t\t\t\t\t0\t\tGreymane Camp\tAcampamento dos Jubas Cinzentas\t1\t1";
        Check(Bonds::ParseBondLineForTest(extLine, extNpc) &&
              extNpc.charKey == 999002u &&
              extNpc.IsNamedNpc() && extNpc.IsCheatOnly() &&
              extNpc.regionEn == "Greymane Camp" &&
              extNpc.regionPtBr == "Acampamento dos Jubas Cinzentas" &&
              extNpc.locationSpoiler && extNpc.isDlcOnly,
              "Bonds Option 3: extended 19-column bonds TSV line parses kRoleNamedNpc, kRoleCheatOnly, region & flags");

        Bonds::BondReward rw;
        const std::string rewLine =
            "3631\t1\t1000276\t1000088\t1\t100.0\tThe Claw\tA Garra\tMax Trust unique gift\tPresente único de Confiança Máx.";
        Check(Bonds::ParseRewardLineForTest(rewLine, rw) &&
              rw.charKey == 3631u && rw.rewardKind == Bonds::kRewardUniqueGuaranteed &&
              rw.dropsetKey == 1000276u && rw.itemKey == 1000088u && rw.qty == 1 &&
              rw.ratePct > 99.9f && rw.itemEn == "The Claw",
              "Bonds Option 3: reward TSV line parses reward_kind, dropset, item, qty, rate_pct");
    }

    // 2. Trust rewards verification: Adeline -> Saint's Necklace (archetype_pool 3.0%), Patrigio -> The Claw (unique 100%), Witches -> witch_pool
    {
        const auto& allRew = Bonds::AllRewards();
        Check(!allRew.empty(), "Bonds Option 3: CrimsonQoL.bondrewards.tsv loaded non-empty");

        // Adeline (1002092) -> Saint's Necklace (1000972, archetype_pool, 3.0%)
        const auto adelineRews = Bonds::RewardsOf(1002092u);
        bool sawSaintsNecklace = false;
        for (const auto& r : adelineRews)
        {
            if (r.itemKey == 1000972u && r.rewardKind == Bonds::kRewardArchetypePool &&
                r.ratePct >= 2.95f && r.ratePct <= 3.05f && r.itemEn == "Saint's Necklace")
                sawSaintsNecklace = true;
        }
        Check(sawSaintsNecklace, "Bonds Option 3: Adeline (1002092) carries Saint's Necklace (1000972) as archetype_pool 3.0%");

        // Patrigio (3631) -> The Claw (1000088, unique_guaranteed, 100.0%)
        const auto patRews = Bonds::RewardsOf(3631u);
        bool sawTheClaw = false;
        for (const auto& r : patRews)
        {
            if (r.itemKey == 1000088u && r.rewardKind == Bonds::kRewardUniqueGuaranteed &&
                r.ratePct >= 99.9f && r.itemEn == "The Claw")
                sawTheClaw = true;
        }
        Check(sawTheClaw, "Bonds Option 3: Patrigio (3631) carries The Claw (1000088) as unique_guaranteed 100%");

        // Other guaranteed unique NPCs: Barden Middler(620), Shakatu(4276), Gareth(1003524), Varke(1003525), Abbess Marina(200020032)
        const uint32_t kUniqueCheck[] = { 620u, 3631u, 4276u, 1003524u, 1003525u, 200020032u };
        bool allUniqueOk = true;
        for (uint32_t uk : kUniqueCheck)
        {
            const auto* n = Bonds::Find(uk);
            if (!n || !n->HasUniqueReward()) allUniqueOk = false;
        }
        Check(allUniqueOk, "Bonds Option 3: Barden Middler/Patrigio/Shakatu/Gareth/Varke/Abbess Marina carry unique_guaranteed rewards");

        // All 4 Elemental Witches carry witch_pool (reward_kind == 2)
        const uint32_t kWitches[] = { 1002938u, 1002939u, 1002940u, 1002941u };
        bool allWitchesOk = true;
        for (uint32_t wk : kWitches)
        {
            const auto* n = Bonds::Find(wk);
            if (!n || !n->HasWitchReward() || !n->locationSpoiler) allWitchesOk = false;
        }
        Check(allWitchesOk, "Bonds Option 3: all 4 Elemental Witches carry witch_pool rewards and spoiler-flagged sanctuary region");

        // Confirm zero rt!=0 knowledge/chip noise in Scholar (175229) & Wandering Mercenary (175226)
        bool noiseFree = true;
        for (const auto& r : allRew)
        {
            if (r.dropsetKey == 175226u && r.itemKey >= 1002990u && r.itemKey <= 1003040u) noiseFree = false;
            if (r.dropsetKey == 175229u && r.itemKey == 41001u) noiseFree = false;
        }
        Check(noiseFree, "Bonds Option 3: Scholar (175229) & Wandering Mercenary (175226) free of rt!=0 knowledge/chip noise");
    }

    // 3. Cheat-only classification & Show Cheat-Only default OFF (preserving already met/favorited entries)
    {
        const auto* bernor  = Bonds::Find(1000926u);
        const auto* markan  = Bonds::Find(1004253u);
        const auto* rosa    = Bonds::Find(1001779u);
        const auto* vera    = Bonds::Find(1000895u);
        const auto* natah   = Bonds::Find(1002490u);
        const auto* eli     = Bonds::Find(1003529u);
        const auto* adeline = Bonds::Find(1002092u);
        const auto* caspar  = Bonds::Find(1002090u);
        const auto* ella    = Bonds::Find(1002093u);

        Check(bernor && !bernor->IsCheatOnly() && markan && !markan->IsCheatOnly(),
              "Bonds Option 3: Bernor (1000926) and Markan (1004253) are NOT flagged cheat-only");
        Check(rosa && rosa->IsCheatOnly() && vera && vera->IsCheatOnly() &&
              natah && natah->IsCheatOnly() && eli && eli->IsCheatOnly() &&
              adeline && adeline->IsCheatOnly() && caspar && caspar->IsCheatOnly() && ella && ella->IsCheatOnly(),
              "Bonds Option 3: Adeline/Caspar/Ella + Rosa/Vera/Natah/Eli are flagged kRoleCheatOnly");

        // Default showCheatOnly = true (additive default ON); turning it OFF hides unmet/unfavorited cheat-only NPCs
        Bonds::BondFilter fDef;
        fDef.subTab = Bonds::BondSubTab::All;
        Check(fDef.showCheatOnly, "Bonds v1.7.1: BondFilter::showCheatOnly defaults to true (additive)");
        const auto onList = Bonds::QueryNpcs(fDef);
        Check(static_cast<int>(onList.size()) == 665,
              "Bonds v1.7.1: default Show Cheat-Only ON reveals 665 NPCs (unrecruited 50901 Matthias hidden)");

        Bonds::BondFilter fHide = fDef;
        fHide.showCheatOnly = false;
        const auto defList = Bonds::QueryNpcs(fHide);
        bool sawAdelineDef = false, sawBernorDef = false;
        for (const auto* n : defList)
        {
            if (n->charKey == 1002092u) sawAdelineDef = true;
            if (n->charKey == 1000926u) sawBernorDef = true;
        }
        Check(!sawAdelineDef && sawBernorDef,
              "Bonds v1.7.1: Show Cheat-Only OFF hides unmet Adeline while keeping Bernor");

        // Once met or favorited via cheats, Adeline/Rosa stay visible even with Show Cheat-Only OFF!
        Bonds::SetStatus(1002092u, Bonds::kStatusMet);
        Bonds::SetFlag(1001779u, Bonds::kFlagFavorite, true);
        const auto afterCheatList = Bonds::QueryNpcs(fHide);
        bool sawAdelineMet = false, sawRosaFav = false, sawCasparHidden = false;
        for (const auto* n : afterCheatList)
        {
            if (n->charKey == 1002092u) sawAdelineMet = true;
            if (n->charKey == 1001779u) sawRosaFav = true;
            if (n->charKey == 1002090u) sawCasparHidden = true;
        }
        Check(sawAdelineMet && sawRosaFav && !sawCasparHidden,
              "Bonds Option 3: Show Cheat-Only OFF preserves already-met Adeline & favorited Rosa while hiding unmet Caspar");

        // Legacy exclusive flag compatibility check
        Bonds::BondFilter fEx = fDef;
        fEx.showCheatOnly = true;
        fEx.onlyCheatOnly = true;
        const auto exList = Bonds::QueryNpcs(fEx);
        bool exAllCheat = !exList.empty(), exSawAdeline = false;
        for (const auto* n : exList)
        {
            if (!n->IsCheatOnly()) exAllCheat = false;
            if (n->charKey == 1002092u) exSawAdeline = true;
        }
        Check(exAllCheat && exSawAdeline &&
              static_cast<int>(exList.size()) == Bonds::CheatOnlyTotalCount() &&
              exList.size() < onList.size() && exList.size() != afterCheatList.size(),
              "Bonds Cheat-Only fix: exclusive flag still filters cheat-only NPCs for back-compat");

        Bonds::BondFilter fOff = fEx;
        fOff.showCheatOnly = false;
        fOff.onlyCheatOnly = false;
        Check(Bonds::QueryNpcs(fOff).size() == afterCheatList.size(),
              "Bonds Cheat-Only fix: turning the toggle off restores the hidden list");

        // Tab + region dropdown follow the exclusive flag
        Bonds::BondFilter fExW = fEx;
        fExW.subTab = Bonds::BondSubTab::Workers;
        for (const auto* n : Bonds::QueryNpcs(fExW))
            if (!n->IsCheatOnly()) { Check(false, "Bonds Cheat-Only fix: Workers tab exclusive list has non-cheat NPC"); break; }
        int exRegCount = 0, allRegCount = 0;
        for (const auto& ro : Bonds::RegionOptions(false, true, true)) exRegCount += ro.count;
        for (const auto& ro : Bonds::RegionOptions(false, true, false)) allRegCount += ro.count;
        Check(exRegCount > 0 && exRegCount < allRegCount,
              "Bonds Cheat-Only fix: region options restricted to cheat-only NPCs when exclusive");
        Bonds::ClearAll();
    }

    // 4. Has Trust Gift filter & Region filter
    {
        Bonds::BondFilter fUnique;
        fUnique.subTab = Bonds::BondSubTab::All;
        fUnique.trustGiftFilter = 2; // Unique 100%
        fUnique.showCheatOnly = true;
        const auto uList = Bonds::QueryNpcs(fUnique);
        bool allHaveUnique = !uList.empty();
        bool sawPatrigio = false;
        for (const auto* n : uList)
        {
            if (!n->HasUniqueReward()) allHaveUnique = false;
            if (n->charKey == 3631u) sawPatrigio = true;
        }
        Check(allHaveUnique && sawPatrigio && static_cast<int>(uList.size()) == 14,
              "Bonds Option 3: trustGiftFilter=2 (Unique 100%) returns 14 visible unique gift NPCs incl. Patrigio while unrecruited 50901 Matthias is hidden (15 total)");

        Bonds::BondFilter fWitch;
        fWitch.subTab = Bonds::BondSubTab::All;
        fWitch.trustGiftFilter = 3; // Witch Pool
        Check(static_cast<int>(Bonds::QueryNpcs(fWitch).size()) == 4,
              "Bonds Option 3: trustGiftFilter=3 (Witch Pool) returns all 4 Elemental Witches");

        Bonds::BondFilter fReg;
        fReg.subTab = Bonds::BondSubTab::All;
        fReg.regionEn = "Hernand";
        const auto hList = Bonds::QueryNpcs(fReg);
        bool allHernand = !hList.empty();
        for (const auto* n : hList)
            if (n->regionEn != "Hernand") allHernand = false;
        Check(allHernand, "Bonds Option 3: Region filter 'Hernand' returns only Hernand NPCs");
    }

    // 5. Strict Spoiler Mode masking of unmet NPCs, counts, spoiler regions, and Trust gift previews
    {
        Bonds::ClearAll();
        Bonds::ClearLiveState(Bonds::LiveSyncStatus::WaitingSave);

        const auto* ryan     = Bonds::Find(409u);     // Greymane Camp (locationSpoiler = true)
        const auto* patrigio = Bonds::Find(3631u);    // Unique reward (The Claw)
        Check(ryan && ryan->locationSpoiler && patrigio && patrigio->HasUniqueReward(),
              "Bonds Option 3 Spoiler: Ryan (Greymane Camp) has locationSpoiler and Patrigio has unique gift");

        // Favorite both while still UNMET: they stay visible as Favorites, but spoiler region & gift MUST stay masked!
        Bonds::SetFlag(409u, Bonds::kFlagFavorite, true);
        Bonds::SetFlag(3631u, Bonds::kFlagFavorite, true);

        const auto stRyanUnmet = Bonds::StateOf(409u);
        const auto lvEmpty     = Bonds::LiveStateOf(409u);
        const auto stPatUnmet  = Bonds::StateOf(3631u);
        Check(Bonds::ShouldMaskLocation(*ryan, stRyanUnmet, lvEmpty, true) &&
              !Bonds::ShouldMaskLocation(*ryan, stRyanUnmet, lvEmpty, false),
              "Bonds Option 3 Spoiler: Greymane Camp masked on unmet Ryan in Spoiler Mode");
        Check(Bonds::ShouldMaskTrustGift(*patrigio, stPatUnmet, lvEmpty, true) &&
              !Bonds::ShouldMaskTrustGift(*patrigio, stPatUnmet, lvEmpty, false),
              "Bonds Option 3 Spoiler: Trust gift preview masked on unmet Patrigio in Spoiler Mode");

        // Spoiler regions excluded from RegionOptions when all their NPCs are unmet
        const auto spRegs = Bonds::RegionOptions(true, false);
        bool sawGreymaneCamp = false;
        for (const auto& r : spRegs)
            if (r.regionEn == "Greymane Camp") sawGreymaneCamp = true;
        Check(!sawGreymaneCamp, "Bonds Option 3 Spoiler: RegionOptions hides Greymane Camp while all its NPCs are unmet");

        // trustGiftFilter in Spoiler Mode must NOT leak unmet favorited Patrigio's hidden gift
        Bonds::BondFilter fSpGift;
        fSpGift.subTab = Bonds::BondSubTab::All;
        fSpGift.spoilerMode = true;
        fSpGift.trustGiftFilter = 2;
        Check(Bonds::QueryNpcs(fSpGift).empty(),
              "Bonds Option 3 Spoiler: trustGiftFilter does not leak hidden gift of unmet favorited Patrigio");

        // Meeting Ryan & Patrigio unmasks both their location and Trust gift!
        Bonds::SetStatus(409u, Bonds::kStatusMet);
        Bonds::SetStatus(3631u, Bonds::kStatusMet);
        Check(!Bonds::ShouldMaskLocation(*ryan, Bonds::StateOf(409u), lvEmpty, true),
              "Bonds Option 3 Spoiler: meeting Ryan reveals Greymane Camp");
        Check(!Bonds::ShouldMaskTrustGift(*patrigio, Bonds::StateOf(3631u), lvEmpty, true),
              "Bonds Option 3 Spoiler: meeting Patrigio reveals The Claw Trust gift");
        Check(Bonds::QueryNpcs(fSpGift).size() == 1u && Bonds::QueryNpcs(fSpGift)[0]->charKey == 3631u,
              "Bonds Option 3 Spoiler: met Patrigio appears in Unique Trust Gift filter");

        Bonds::ClearAll();
    }

    // 6. Option 3 PT-BR localization strings
    {
        Text::Load("pt-br");
        Check(strcmp(TR("All Named"), "Todos Nomeados") == 0 &&
              strcmp(TR("Cheat-only"), "Apenas cheat") == 0 &&
              strcmp(TR("Show Cheat-Only"), "Mostrar apenas cheat") == 0 &&
              strcmp(TR("Has Trust Gift"), "Tem presente de confiança") == 0 &&
              strcmp(TR("Trust Rewards"), "Recompensas de Confiança") == 0 &&
              strcmp(TR("Reveal gift"), "Revelar presente") == 0 &&
              strcmp(TR("Unknown Location"), "Local desconhecido") == 0,
              "Bonds Option 3: all new PT-BR UI keys resolve accurately");
        Text::Load("");
    }

    // 7. v1.7.0 Stage 2: kRoleShopkeeper, IsSynergyOnly() mask, header counters, exclusive Trust/Affinity, Hide Max Trust & Shopkeepers
    {
        const auto& allNpcs = Bonds::All();
        int shopCount = 0, synOnlyCount = 0, synOnlyWithShop = 0;
        for (const auto& n : allNpcs)
        {
            if (n.IsShopkeeper()) ++shopCount;
            if (n.IsSynergyOnly()) ++synOnlyCount;
            if (n.IsSynergyOnly() && n.IsShopkeeper()) ++synOnlyWithShop;
        }
        Check(Bonds::kRoleShopkeeper == 128u && shopCount == 276,
              "Bonds Stage 2: kRoleShopkeeper (128u) matches 276/666 active store vendors");
        Check(synOnlyCount == 67 && synOnlyWithShop == 47,
              "Bonds Stage 2: IsSynergyOnly() mask ignores kRoleCheatOnly | kRoleShopkeeper (67 total, 47 shopkeepers)");

        // Unit check IsSynergyOnly() bitmask combinations
        Bonds::BondNpc probe{};
        probe.roles = Bonds::kRoleSynergyOnly;
        Check(probe.IsSynergyOnly(), "Bonds Stage 2: pure synergy-only role passes IsSynergyOnly()");
        probe.roles = static_cast<uint8_t>(Bonds::kRoleSynergyOnly | Bonds::kRoleShopkeeper);
        Check(probe.IsSynergyOnly() && probe.IsShopkeeper(), "Bonds Stage 2: synergy-only + shopkeeper passes both");
        probe.roles = static_cast<uint8_t>(Bonds::kRoleSynergyOnly | Bonds::kRoleCheatOnly | Bonds::kRoleShopkeeper);
        Check(probe.IsSynergyOnly() && probe.IsCheatOnly() && probe.IsShopkeeper(),
              "Bonds Stage 2: synergy-only + cheat-only + shopkeeper passes all three");
        probe.roles = static_cast<uint8_t>(Bonds::kRoleSynergyOnly | Bonds::kRoleEmploy);
        Check(!probe.IsSynergyOnly(), "Bonds Stage 2: synergy-only + employ is NOT synergy-only");

        // Header counters: Recruited excludes kRoleComrade; In camp combines workers+comrades; Met counts all unique met NPCs
        Bonds::ClearAll();
        Bonds::ClearLiveState(Bonds::LiveSyncStatus::WaitingSave);
        uint32_t workerKey = 0, comradeKey = 0, namedKey = 0;
        for (const auto& n : allNpcs)
        {
            if (!workerKey && n.IsWorker() && (n.roles & Bonds::kRoleComrade) == 0 && !n.IsCheatOnly())
                workerKey = n.charKey;
            if (!comradeKey && (n.roles & Bonds::kRoleComrade) != 0)
                comradeKey = n.charKey;
            if (!namedKey && !n.IsActionable() && !n.IsCheatOnly())
                namedKey = n.charKey;
        }
        Check(workerKey && comradeKey && namedKey, "Bonds Stage 2: found worker, comrade, and non-actionable named NPC");
        Bonds::SetStatus(workerKey, Bonds::kStatusRecruited);
        Bonds::SetStatus(comradeKey, Bonds::kStatusRecruited);
        Bonds::SetStatus(namedKey, Bonds::kStatusMet);
        Check(Bonds::RecruitedNonComradeCount() == 1 &&
              Bonds::RecruitedWorkerCount() == 2 &&
              Bonds::DiscoveredCount() == 3,
              "Bonds Stage 2: Recruited excludes kRoleComrade, In camp combines roster without double-count, Met counts all unique met");

        // v1.7.1: QueryNpcs with recruitFilter == 1 aligns with RecruitedNonComradeCount() (excludes kRoleComrade)
        {
            Bonds::BondFilter fRec;
            fRec.subTab = Bonds::BondSubTab::All;
            fRec.recruitFilter = 1;
            const auto recAll = Bonds::QueryNpcs(fRec);
            Check(static_cast<int>(recAll.size()) == Bonds::RecruitedNonComradeCount() &&
                  recAll.size() == 1 && recAll[0]->charKey == workerKey,
                  "Bonds v1.7.1: recruitFilter==1 (All) matches RecruitedNonComradeCount() and excludes kRoleComrade");
            fRec.subTab = Bonds::BondSubTab::Workers;
            const auto recWork = Bonds::QueryNpcs(fRec);
            Check(static_cast<int>(recWork.size()) == Bonds::RecruitedNonComradeCount() &&
                  recWork.size() == 1 && recWork[0]->charKey == workerKey,
                  "Bonds v1.7.1: recruitFilter==1 (Workers) matches RecruitedNonComradeCount() and excludes kRoleComrade");
        }

        // v1.7.1: Festival Pool (EvaluateCeremonyPool) excludes recruited workers (Boris 200010154) and Greymane Comrades
        {
            const Bonds::BondNpc* boris = nullptr;
            const Bonds::BondNpc* comrade = nullptr;
            for (const auto& n : allNpcs)
            {
                if (!boris && n.charKey == 200010154u) boris = &n;
                if (!comrade && (n.roles & Bonds::kRoleComrade) != 0 && n.marriageable == 0) comrade = &n;
            }
            Check(boris != nullptr && comrade != nullptr,
                  "Bonds v1.7.1: found Boris (200010154) and a non-marriageable kRoleComrade NPC");
            if (boris && comrade)
            {
                Bonds::BondUserState emptySt{};
                Bonds::BondUserState recSt{};
                recSt.status = Bonds::kStatusRecruited;

                Bonds::BondLiveState borisLive{};
                borisLive.synced = true;
                borisLive.liveKnown = true;
                borisLive.liveRecruited = true;
                borisLive.hasLiveFriendly = true;
                borisLive.liveFriendly = 75;
                Check(Bonds::EvaluateCeremonyPool(*boris, emptySt, borisLive) == Bonds::CeremonyPoolStatus::None,
                      "Bonds v1.7.1: Boris (liveRecruited=true, liveFriendly>=50) excluded from Festival Pool");

                Bonds::BondLiveState borisManualLive = borisLive;
                borisManualLive.liveRecruited = false;
                Check(Bonds::EvaluateCeremonyPool(*boris, recSt, borisManualLive) == Bonds::CeremonyPoolStatus::None,
                      "Bonds v1.7.1: Boris (manual Recruited, liveFriendly>=50) excluded from Festival Pool");
                Check(Bonds::EvaluateCeremonyPool(*boris, emptySt, borisManualLive) == Bonds::CeremonyPoolStatus::EligibleInPool,
                      "Bonds v1.7.1: unrecruited non-marriageable Boris at Trust 75 is EligibleInPool (decoupled from marriageable)");

                Bonds::BondLiveState comradeLive{};
                comradeLive.synced = true;
                comradeLive.liveKnown = true;
                comradeLive.hasLiveFriendly = true;
                comradeLive.liveFriendly = 80;
                Check(Bonds::EvaluateCeremonyPool(*comrade, emptySt, comradeLive) == Bonds::CeremonyPoolStatus::None,
                      "Bonds v1.7.1: kRoleComrade NPC (liveFriendly>=50, marriageable==0) excluded from Festival Pool");
            }
        }

        // v1.7.1: kCampRecruitCap and top-row counter formatter (Spoilers OFF vs ON)
        {
            char bufOff[192]{};
            char bufOn[192]{};
            Bonds::FormatTopRowCounters(bufOff, sizeof bufOff, true, "Recruited", 58, "In camp", 72, 114, "Met", 210, 814);
            Bonds::FormatTopRowCounters(bufOn, sizeof bufOn, false, "Recruited", 58, "In camp", 72, 114, "Met", 210, 814);
            Check(Bonds::kCampRecruitCap == 100 &&
                  strcmp(bufOff, "Recruited: 58/100 \xC2\xB7 In camp: 72/114 \xC2\xB7 Met: 210/814") == 0 &&
                  strcmp(bufOn,  "Recruited: 58/??? \xC2\xB7 In camp: 72/??? \xC2\xB7 Met: 210/???") == 0,
                  "Bonds v1.7.1: kCampRecruitCap==100 and top-row counter formatter match Spoilers OFF/ON specs");
        }

        // Exclusive Trust vs. Affinity meter (Trust vanishes once Affinity > 0)
        Bonds::BondLiveState lv{};
        lv.synced = true;
        lv.hasLiveFriendly = true;
        lv.liveFriendly = 100;
        Check(!lv.IsUsingRomanceAffinity() && lv.DisplayScore() == 100,
              "Bonds Stage 2: Trust 100 used before Affinity is gained");
        lv.hasLiveAffinity = true;
        lv.liveAffinity = 0;
        Check(!lv.IsUsingRomanceAffinity() && lv.DisplayScore() == 100,
              "Bonds Stage 2: Affinity 0 while single keeps Trust active");
        lv.liveAffinity = 12;
        Check(lv.IsUsingRomanceAffinity() && lv.DisplayScore() == 12,
              "Bonds Stage 2: gaining Affinity (>0) switches exclusively to Romance Affinity");

        // Hide Max Trust filter: hides >= 100 Trust, keeps < 100, unmet, and NPCs moved to Affinity
        Bonds::ClearAll();
        Bonds::BondLiveState lvMax{};
        lvMax.synced = true; lvMax.liveKnown = true; lvMax.hasLiveFriendly = true; lvMax.liveFriendly = 100;
        Bonds::BondLiveState lvMid{};
        lvMid.synced = true; lvMid.liveKnown = true; lvMid.hasLiveFriendly = true; lvMid.liveFriendly = 75;
        Bonds::BondLiveState lvRom{};
        lvRom.synced = true; lvRom.liveKnown = true; lvRom.hasLiveFriendly = true; lvRom.liveFriendly = 100;
        lvRom.hasLiveAffinity = true; lvRom.liveAffinity = 25;
        Bonds::BondLiveSnapshot snap{};
        snap.status = Bonds::LiveSyncStatus::Active;
        snap.matchedCount = 3;
        Bonds::ApplyLiveSnapshot(Bonds::LiveSyncStatus::Active,
                                 { { 3412u, lvMax }, { 3438u, lvMid }, { 628u, lvRom } }, snap);

        Bonds::BondFilter fHmt;
        fHmt.subTab = Bonds::BondSubTab::All;
        fHmt.hideMaxTrust = true;
        const auto hmtRes = Bonds::QueryNpcs(fHmt);
        bool sawMax = false, sawMid = false, sawRom = false, sawUnmet = false;
        for (const auto* n : hmtRes)
        {
            if (n->charKey == 3412u) sawMax = true;
            if (n->charKey == 3438u) sawMid = true;
            if (n->charKey == 628u)  sawRom = true;
            if (n->charKey == 441u)  sawUnmet = true;
        }
        Check(!sawMax && sawMid && sawRom && sawUnmet,
              "Bonds Stage 2: Hide Max Trust hides Trust>=100 (Alden) while keeping <100 (Alfred), Affinity (Alec), and unmet (Rhett)");

        // Shopkeepers filter + honors Spoiler Mode
        Bonds::BondFilter fShop;
        fShop.subTab = Bonds::BondSubTab::All;
        fShop.onlyShopkeepers = true;
        fShop.showCheatOnly = true;
        const auto shopRes = Bonds::QueryNpcs(fShop);
        Check(static_cast<int>(shopRes.size()) == 276,
              "Bonds Stage 2: onlyShopkeepers with Show Cheat-Only returns 276 active vendors");
        fShop.spoilerMode = true;
        fShop.showCheatOnly = false;
        const auto shopSpRes = Bonds::QueryNpcs(fShop);
        bool sawAldenSp = false, sawUnmetShopSp = false;
        for (const auto* n : shopSpRes)
        {
            if (n->charKey == 3412u) sawAldenSp = true;
            if (n->charKey == 441u)  sawUnmetShopSp = true;
        }
        Check(sawAldenSp && !sawUnmetShopSp,
              "Bonds Stage 2: onlyShopkeepers honors Spoiler Mode (keeps live-known Alden, hides unmet Rhett)");

        // New PT-BR Stage 2 keys
        Text::Load("pt-br");
        Check(strcmp(TR("In camp"), "No acampamento") == 0 &&
              strcmp(TR("Hide Max Trust"), "Ocultar Conf. Máx.") == 0 &&
              strcmp(TR("Shopkeepers"), "Mercadores") == 0 &&
              strcmp(TR("Festival 50+"), "Festival 50+") == 0,
              "Bonds Stage 2: new PT-BR localization keys resolve accurately");
        Text::Load("");

        Bonds::ClearLiveState(Bonds::LiveSyncStatus::WaitingSave);
        Bonds::ClearAll();
    }
}

static void Qol4FeaturesTests(const std::wstring& appdata)
{
    (void)appdata;

    // 1. Checklist temporary hide / defer from Nearest, unhide, persistence round-trip, and auto-clear on obtain
    {
        ItemDb::Load();
        Checklist::Load(false);
        const auto& items = ItemDb::All();
        Check(items.size() >= 3, "QoL4: ItemDb loaded for defer tests");
        // Pick 3 items guaranteed unowned (or force manual=0) so SetDeferred applies cleanly
        uint32_t kDefA = 0, kDefB = 0, kKeep = 0;
        for (const auto& it : items)
        {
            if (it.key == 0 || Checklist::IsOwned(it.key)) continue;
            if (!kDefA) kDefA = it.key;
            else if (!kDefB) kDefB = it.key;
            else if (!kKeep) { kKeep = it.key; break; }
        }
        Check(kDefA && kDefB && kKeep, "QoL4: found 3 unowned items for defer tests");
        Checklist::SetManual(kDefA, -1);
        Checklist::SetManual(kDefB, -1);
        Checklist::SetManual(kKeep, -1);
        Checklist::SetDeferred(kDefA, false);
        Checklist::SetDeferred(kDefB, false);
        Checklist::SetDeferred(kKeep, false);

        Checklist::SetTrackedKey(kDefA);
        Checklist::SetDeferred(kDefA, true);
        Check(Checklist::IsDeferred(kDefA) && !Checklist::IsNearestEligible(kDefA),
              "QoL4: deferring item marks it deferred and excludes it from Nearest eligibility");
        Check(Checklist::TrackedKey() == 0,
              "QoL4: deferring the currently tracked item clears active tracked guidance");
        Check(Checklist::DeferredCount() >= 1,
              "QoL4: DeferredCount reflects deferred items");

        // SpatialIndex FindNearestStatic skips deferred item A and picks next closest item
        RadarCache::SpatialIndex idx;
        std::vector<Checklist::CoordEntry> coords = {
            { kDefA, "Loja", 10.0f, 0.0f, 0.0f },
            { kKeep, "Bau",  30.0f, 0.0f, 0.0f },
        };
        idx.RebuildFromCoords(coords);
        RadarCache::StaticQuery sq{};
        sq.px = 0.0f; sq.pz = 0.0f; sq.radius = 200.0f;
        sq.hideOwned = true; sq.hideDeferred = true; sq.hideOpenedChests = false; sq.acquireOnly = true;
        RadarCache::StaticNode nearest{};
        Check(idx.FindNearestStatic(sq, 200.0f, Checklist::Version(), OpenedChests::Version(), &nearest) &&
              nearest.key == kKeep,
              "QoL4: SpatialIndex::FindNearestStatic skips deferred item and returns next closest");

        // BuildCombinedSnapshot excludes deferred pin unless followed and skips deferred route target
        RadarOptions rOpt{};
        rOpt.hudRange = 200.0f;
        rOpt.radarShowStatic = true;
        std::vector<MapPin> pins;
        MapPin pDef{};
        pDef.id = 99; pDef.itemKey = kDefA; pDef.kind = PinKind::Collectible;
        pDef.x = 12.0f; pDef.y = 0.0f; pDef.z = 0.0f;
        pins.push_back(pDef);
        RadarCache::RouteTargetInput rti{};
        rti.active = true; rti.itemKey = kDefA; rti.x = 12.0f; rti.y = 0.0f; rti.z = 0.0f;
        std::vector<RadarCache::RadarMarker> markers;
        idx.BuildCombinedSnapshot(true, 0.0f, 0.0f, 0.0f, rOpt, nullptr, 0, pins, rti,
                                  Checklist::Version(), OpenedChests::Version(), markers);
        bool sawDefA = false;
        for (const auto& m : markers)
            if (m.itemKey == kDefA) sawDefA = true;
        Check(!sawDefA, "QoL4: BuildCombinedSnapshot hides deferred item from static, pin, and route markers");

        // Persistence round-trip
        Check(Checklist::Save(true), "QoL4: Checklist::Save persists deferred state");
        Checklist::Load(false);
        Check(Checklist::IsDeferred(kDefA), "QoL4: deferred state survives Save/Load round-trip");

        // Unhide / re-enable
        Checklist::SetDeferred(kDefA, false);
        Check(!Checklist::IsDeferred(kDefA) && Checklist::IsNearestEligible(kDefA),
              "QoL4: unhiding restores item to Nearest eligibility");

        // Auto-clear on manual mark-obtained
        Checklist::SetDeferred(kDefB, true);
        Check(Checklist::IsDeferred(kDefB), "QoL4: item B deferred before manual obtain");
        Checklist::SetManual(kDefB, 1);
        Check(!Checklist::IsDeferred(kDefB) && Checklist::IsOwned(kDefB),
              "QoL4: manual mark-obtained auto-clears deferred state");
        Checklist::SetManual(kDefB, -1);

        // Auto-clear on live ObserveOwnedKeys
        Checklist::SetDeferred(kDefA, true);
        Check(Checklist::IsDeferred(kDefA), "QoL4: item A deferred before live obtain");
        Checklist::ObserveOwnedKeys(&kDefA, 1);
        Check(!Checklist::IsDeferred(kDefA) && Checklist::IsOwned(kDefA),
              "QoL4: live ObserveOwnedKeys auto-clears deferred state");
        Checklist::SetManual(kDefA, 0);
        Checklist::SetManual(kDefA, -1);

        // Reset all (ClearAllDeferred) clears all hidden items and persists across Save/Load
        Checklist::SetDeferred(kDefB, true);
        Checklist::SetDeferred(kKeep, true);
        Check(Checklist::DeferredCount() >= 2 && Checklist::IsDeferred(kDefB) && Checklist::IsDeferred(kKeep),
              "QoL4: both items deferred before ClearAllDeferred");
        const int clearedAll = Checklist::ClearAllDeferred();
        Check(clearedAll >= 2 && Checklist::DeferredCount() == 0 &&
              !Checklist::IsDeferred(kDefB) && !Checklist::IsDeferred(kKeep) &&
              Checklist::IsNearestEligible(kDefB) && Checklist::IsNearestEligible(kKeep),
              "QoL4: ClearAllDeferred unhides all deferred items immediately");
        Check(Checklist::ClearAllDeferred() == 0, "QoL4: second ClearAllDeferred returns 0");
        Check(Checklist::Save(true), "QoL4: Save after ClearAllDeferred succeeds");
        Checklist::Load(false);
        Check(Checklist::DeferredCount() == 0 && !Checklist::IsDeferred(kDefB) && !Checklist::IsDeferred(kKeep),
              "QoL4: ClearAllDeferred persists cleanly across Save/Load reload");
    }

    // 2. Bonds Spoiler Mode: persistence, hides Unmet, keeps Favorite/manual/live-known, masks totals & synergies
    {
        Bonds::LoadCatalog();
        Bonds::ClearAll();
        Bonds::ClearLiveState(Bonds::LiveSyncStatus::WaitingSave);

        Check(!Bonds::SpoilerMode(), "QoL4: Bonds Spoiler Mode defaults to OFF");
        const int fullTotal = Bonds::ActionableTotalCount();
        const int fullSyn   = Bonds::VisibleSynergyCount(false);
        Check(fullTotal > 10 && fullSyn > 0, "QoL4: Bonds catalog populated for spoiler tests");

        // Find one actionable NPC for Favorite, one for manual Met, one for liveKnown, and one synergy pair
        const auto& allNpcs = Bonds::All();
        uint32_t favKey = 0, metKey = 0, liveKey = 0;
        for (const auto& n : allNpcs)
        {
            if (!n.IsActionable()) continue;
            if (!favKey) favKey = n.charKey;
            else if (!metKey) metKey = n.charKey;
            else if (!liveKey) { liveKey = n.charKey; break; }
        }
        Check(favKey && metKey && liveKey, "QoL4: found 3 distinct actionable NPCs");

        Bonds::SetFlag(favKey, Bonds::kFlagFavorite, true);
        Bonds::SetStatus(metKey, Bonds::kStatusMet);
        Bonds::BondLiveState lv{};
        lv.synced = true;
        lv.liveKnown = true;
        Bonds::BondLiveSnapshot sum{};
        sum.status = Bonds::LiveSyncStatus::Active;
        sum.matchedCount = 1;
        Bonds::ApplyLiveSnapshot(Bonds::LiveSyncStatus::Active, { { liveKey, lv } }, sum);

        Bonds::SetSpoilerMode(true);
        Check(Bonds::Save(true), "QoL4: Bonds::Save persists Spoiler Mode");
        Bonds::Load();
        Check(Bonds::SpoilerMode(), "QoL4: Bonds Spoiler Mode survives Save/Load round-trip");

        Bonds::BondFilter fSp;
        fSp.subTab = Bonds::BondSubTab::All;
        fSp.spoilerMode = true;
        const auto spList = Bonds::QueryNpcs(fSp);
        bool sawFav = false, sawMet = false, sawLive = false;
        for (const auto* n : spList)
        {
            if (n->charKey == favKey) sawFav = true;
            if (n->charKey == metKey) sawMet = true;
            if (n->charKey == liveKey) sawLive = true;
        }
        Check(sawFav && sawMet && sawLive && static_cast<int>(spList.size()) == 3,
              "QoL4: Spoiler Mode keeps only Favorite, manual Met, and live-known NPCs");
        Check(Bonds::DiscoveredActionableCount() == 2 &&
              Bonds::VisibleActionableCount(true) == 3 &&
              Bonds::VisibleActionableCount(true) < fullTotal,
              "QoL4: Spoiler Mode discovered/visible counts hide unmet total denominator");

        // EffectiveSpoilerMode & ShouldShowCounts helpers + Greymane Comrade hiding under Spoiler Mode
        Check(!Bonds::EffectiveSpoilerMode(false, false) &&
              Bonds::EffectiveSpoilerMode(true, false) &&
              Bonds::EffectiveSpoilerMode(false, true) &&
              Bonds::EffectiveSpoilerMode(true, true),
              "QoL4: EffectiveSpoilerMode activates when either Bonds or global Spoilers is ON");
        Check(Bonds::ShouldShowCounts(false) && !Bonds::ShouldShowCounts(true),
              "QoL4: ShouldShowCounts hides all totals/counts when Spoiler Mode is ON");

        {
            Bonds::BondFilter fCom;
            fCom.subTab = Bonds::BondSubTab::Workers;
            fCom.workerSubFilter = 3; // Greymane Comrades
            fCom.spoilerMode = true;
            const auto comVisible = Bonds::QueryNpcs(fCom);
            bool anyUnmetComrade = false;
            for (const auto* n : comVisible)
                if (!Bonds::IsNpcVisible(n->charKey, true)) anyUnmetComrade = true;
            Check(!anyUnmetComrade && static_cast<int>(comVisible.size()) <= 3,
                  "QoL4: Spoiler Mode hides unmet Greymane Comrades");
        }

        // RecruitedWorkerCount: includes recruited workers/hybrids/comrades, excludes Notable-only and Synergy-only
        {
            uint32_t notableOnlyKey = 0, workerKey = 0;
            for (const auto& n : allNpcs)
            {
                if (!notableOnlyKey && n.IsNotable() && !n.IsWorker()) notableOnlyKey = n.charKey;
                if (!workerKey && n.IsWorker()) workerKey = n.charKey;
                if (notableOnlyKey && workerKey) break;
            }
            Check(notableOnlyKey != 0 && workerKey != 0, "QoL4: found notable-only and worker NPCs");
            Bonds::SetStatus(notableOnlyKey, Bonds::kStatusCompleted);
            Check(Bonds::RecruitedWorkerCount() == 0,
                  "QoL4: RecruitedWorkerCount excludes Notable-only NPCs marked Completed");
            Bonds::SetStatus(workerKey, Bonds::kStatusRecruited);
            Check(Bonds::RecruitedWorkerCount() == 1,
                  "QoL4: RecruitedWorkerCount counts recruited workers/comrades");
            Bonds::SetStatus(notableOnlyKey, Bonds::kStatusUnmet);
            Bonds::SetStatus(workerKey, Bonds::kStatusUnmet);
        }

        // Synergies hidden if either endpoint is unmet under Spoiler Mode
        const auto& syns = Bonds::Synergies();
        uint32_t sA = 0, sB = 0;
        for (const auto& s : syns)
        {
            if (!Bonds::IsNpcVisible(s.npcA, true) && !Bonds::IsNpcVisible(s.npcB, true))
            {
                sA = s.npcA;
                sB = s.npcB;
                break;
            }
        }
        if (sA && sB)
        {
            Bonds::SetStatus(sA, Bonds::kStatusMet);
            Bonds::BondFilter fSyn;
            fSyn.subTab = Bonds::BondSubTab::Synergies;
            fSyn.spoilerMode = true;
            auto synOut = Bonds::QuerySynergies(fSyn);
            bool leakedPair = false;
            for (const auto* s : synOut)
                if (s->npcA == sA && s->npcB == sB) leakedPair = true;
            Check(!leakedPair, "QoL4: Spoiler Mode hides synergy pair when partner is unmet");
            Check(!Bonds::IsNpcVisible(sB, true), "QoL4: drawer partner visibility predicate hides unmet NPC");

            Bonds::SetStatus(sB, Bonds::kStatusMet);
            synOut = Bonds::QuerySynergies(fSyn);
            bool sawBothMet = false;
            for (const auto* s : synOut)
                if (s->npcA == sA && s->npcB == sB) sawBothMet = true;
            Check(sawBothMet, "QoL4: Spoiler Mode reveals synergy pair once both NPCs are met");
        }
        else
        {
            Check(false, "QoL4: found an unmet synergy pair for Spoiler Mode test");
        }

        Bonds::ClearLiveState(Bonds::LiveSyncStatus::WaitingSave);
        Bonds::ClearAll();
    }

    // 3. Language-gated SecondaryName subtitle (hidden in EN, shown in PT-BR when different, search matches both)
    {
        const Bonds::BondNpc* adeline = Bonds::Find(1002092u);
        Check(adeline != nullptr, "QoL4: Adeline (1002092) exists in Bonds catalog");
        if (adeline)
        {
            Check(strcmp(Bonds::SecondaryNameForDisplay(*adeline, false), "") == 0,
                  "QoL4: SecondaryName hidden in EN mode");
            const char* subPt = Bonds::SecondaryNameForDisplay(*adeline, true);
            Check(adeline->nameEn == adeline->namePtBr ? strcmp(subPt, "") == 0
                                                       : strcmp(subPt, adeline->nameEn.c_str()) == 0,
                  "QoL4: SecondaryName shown in PT-BR mode when distinct");

            // Search is language-split: EN matches EN fields only, PT-BR matches PT-BR fields only (numeric charKey in both)
            Bonds::BondFilter fEn;
            fEn.ptBr = false;
            fEn.showCheatOnly = true;
            fEn.query = adeline->nameEn;
            const auto hitEnInEn = Bonds::QueryNpcs(fEn);
            bool foundByEnInEn = false;
            for (const auto* n : hitEnInEn)
                if (n->charKey == adeline->charKey) foundByEnInEn = true;
            fEn.query = std::to_string(adeline->charKey);
            const auto hitKeyInEn = Bonds::QueryNpcs(fEn);
            bool foundByKeyInEn = false;
            for (const auto* n : hitKeyInEn)
                if (n->charKey == adeline->charKey) foundByKeyInEn = true;
            Check(foundByEnInEn && foundByKeyInEn,
                  "Bonds v1.7.1: search matches active-language name and numeric charKey");
        }
    }

    // 4. Employed + Marriageable reminder predicate
    {
        Bonds::BondNpc npc{};
        npc.marriageable = 1;
        Bonds::BondUserState st{};
        Bonds::BondLiveState lv{};
        Check(!Bonds::ShouldShowEmployedMarriageNote(npc, st, lv),
              "QoL4: marriage note hidden when unmet and not employed");
        st.status = Bonds::kStatusRecruited;
        Check(Bonds::ShouldShowEmployedMarriageNote(npc, st, lv),
              "QoL4: marriage note shown when marriageable and manually Recruited");
        st.status = Bonds::kStatusMet;
        lv.synced = true;
        lv.liveRecruited = true;
        Check(Bonds::ShouldShowEmployedMarriageNote(npc, st, lv),
              "QoL4: marriage note shown when marriageable and liveRecruited");
        npc.marriageable = 0;
        Check(!Bonds::ShouldShowEmployedMarriageNote(npc, st, lv),
              "QoL4: marriage note hidden when NPC is not marriageable");
    }

    // 5. New PT-BR keys resolve and have zero duplicate keys in CrimsonQoL.pt-br.txt
    {
        Text::Load("pt-br");
        Check(strcmp(TR("Hidden"), "Ocultos") == 0 &&
              strcmp(TR("Hide from Nearest"), "Ocultar de Próximos") == 0 &&
              strcmp(TR("Show in Nearest"), "Mostrar em Próximos") == 0 &&
              strcmp(TR("Unhide"), "Mostrar") == 0 &&
              strcmp(TR("Spoiler Mode"), "Modo spoiler") == 0 &&
              strcmp(TR("met"), "conhecidos") == 0 &&
              strcmp(TR("Release from employment to unlock marriage."), "Dispense do emprego para liberar o casamento.") == 0,
              "QoL4: all new PT-BR localization keys resolve accurately");
        Text::Load("");
    }
}

static void Stage3V170Tests(const std::wstring& appdata)
{
    (void)appdata;
    // 1. Loot Preset exact matching & manual change clearing
    {
        Config c{};
        Settings::ApplyLootPresetToConfig(c, LootPreset::Safe);
        Check(Settings::DetectLootPreset(c) == LootPreset::Safe,
              "Stage3: Safe preset matches immediately after apply");
        {
            Config mod = c;
            mod.lootRange = 22.0f;
            Check(Settings::DetectLootPreset(mod) == LootPreset::None,
                  "Stage3: Safe preset clears when lootRange is manually edited");
        }
        {
            Config mod = c;
            mod.drawWells = true;
            Check(Settings::DetectLootPreset(mod) == LootPreset::None,
                  "Stage3: Safe preset clears when drawWells is manually toggled");
        }
        {
            Config mod = c;
            mod.catchFish = true;
            Check(Settings::DetectLootPreset(mod) == LootPreset::None,
                  "Stage3: Safe preset clears when catchFish is manually toggled");
        }

        Settings::ApplyLootPresetToConfig(c, LootPreset::Balanced);
        Check(Settings::DetectLootPreset(c) == LootPreset::Balanced,
              "Stage3: Balanced preset matches immediately after apply");
        {
            Config mod = c;
            mod.breakOre = false;
            Check(Settings::DetectLootPreset(mod) == LootPreset::None,
                  "Stage3: Balanced preset clears when breakOre is manually toggled");
        }
        {
            Config mod = c;
            mod.gatherRange = 40.0f;
            Check(Settings::DetectLootPreset(mod) == LootPreset::None,
                  "Stage3: Balanced preset clears when gatherRange is manually edited");
        }

        Config def{};
        Check(def.scansPerSec == 5,
              "Stage3: default config keeps scansPerSec == 5");
        Settings::ApplyLootPresetToConfig(c, LootPreset::FastFarm);
        Check(Settings::DetectLootPreset(c) == LootPreset::FastFarm &&
              c.gatherUnknown && c.lootContainers && c.lootDyes && !c.lootFurniture &&
              c.scansPerSec == 10,
              "Stage3: Fast Farm preset enables collect toggles except lootFurniture, sets scansPerSec == 10, and matches immediately after apply");
        {
            Config mod = c;
            mod.lootContainers = false;
            Check(Settings::DetectLootPreset(mod) == LootPreset::None,
                  "Stage3: Fast Farm preset clears when lootContainers is manually toggled");
        }
        {
            Config mod = c;
            mod.scanRange = 140.0f;
            Check(Settings::DetectLootPreset(mod) == LootPreset::None,
                  "Stage3: Fast Farm preset clears when scanRange is manually edited");
        }
        {
            Config mod = c;
            mod.lootOwned = true;
            Check(Settings::DetectLootPreset(mod) == LootPreset::None,
                  "Stage3: Fast Farm preset clears when lootOwned is manually toggled");
        }
    }

    // 1b. #10 Quick Preset reversible snapshot toggle machine
    {
        Config orig{};
        orig.scanRange = 93.0f;
        orig.lootRange = 47.0f;
        orig.catchFish = false;
        orig.drawWells = true;
        orig.lootDyes  = true;

        Config c = orig;
        LootPresetSnapshot snap{};
        Check(Settings::DetectLootPreset(c) == LootPreset::None,
              "UI3 #10: initial custom config matches no preset");

        // Custom -> Safe captures original snapshot
        auto r1 = Settings::ToggleLootPreset(c, snap, LootPreset::Safe);
        Check(r1 == LootPresetToggleResult::Applied && snap.valid &&
              Settings::DetectLootPreset(c) == LootPreset::Safe,
              "UI3 #10: Custom -> Safe applies Safe and stores original snapshot");

        // Safe -> Balanced keeps original Custom snapshot (does NOT overwrite with Safe)
        auto r2 = Settings::ToggleLootPreset(c, snap, LootPreset::Balanced);
        Check(r2 == LootPresetToggleResult::Applied && snap.valid &&
              Settings::DetectLootPreset(c) == LootPreset::Balanced,
              "UI3 #10: Safe -> Balanced switches preset while keeping original snapshot");

        // Balanced -> click Balanced again restores original Custom snapshot
        auto r3 = Settings::ToggleLootPreset(c, snap, LootPreset::Balanced);
        Check(r3 == LootPresetToggleResult::Restored && !snap.valid &&
              Settings::DetectLootPreset(c) == LootPreset::None &&
              c.scanRange == orig.scanRange && c.lootRange == orig.lootRange &&
              c.catchFish == orig.catchFish && c.drawWells == orig.drawWells &&
              c.lootDyes == orig.lootDyes,
              "UI3 #10: clicking active Balanced restores original Custom state and clears snapshot");

        // Manual edit invalidation
        (void)Settings::ToggleLootPreset(c, snap, LootPreset::FastFarm);
        Check(snap.valid, "UI3 #10: snapshot set before manual edit");
        Config beforeEdit = c;
        c.lootRange = 55.0f;
        Check(Settings::LootPresetFieldsDiffer(c, beforeEdit),
              "UI3 #10: LootPresetFieldsDiffer detects manual edit");
        Settings::ClearLootPresetSnapshot(snap);
        Check(!snap.valid, "UI3 #10: snapshot cleared after invalidation");
    }

    // 1c. #12 Rhythm / Pace factory-default reset leaves unrelated settings untouched
    {
        const Config defaults{};
        Config c{};
        c.scansPerSec   = 18;
        c.perScan       = 12;
        c.burstPerKey   = 7;
        c.retryAfterMs  = 12500;
        c.scanRange     = 111.0f;
        c.lootOwned     = true;
        c.bagMaxSlots   = 600;

        Check(Settings::ResetPaceToDefaults(c),
              "UI3 #12: ResetPaceToDefaults reports change when Rhythm differs");
        Check(c.scansPerSec  == defaults.scansPerSec &&
              c.perScan      == defaults.perScan &&
              c.burstPerKey  == defaults.burstPerKey &&
              c.retryAfterMs == defaults.retryAfterMs,
              "UI3 #12: all 4 Rhythm fields restored to default-constructed Config values");
        Check(c.scanRange == 111.0f && c.lootOwned && c.bagMaxSlots == 600,
              "UI3 #12: unrelated settings remain untouched by Rhythm reset");
        Check(!Settings::ResetPaceToDefaults(c),
              "UI3 #12: second ResetPaceToDefaults reports no change");
    }

    // 2. Map filter overlay position clamping, default fallback, and INI round-trip
    {
        const OverlayPos def1080 = Settings::ClampMapFilterOverlayPos(-1.0f, -1.0f, 1920.0f, 1080.0f, 218.0f, 260.0f, 1.0f);
        Check(def1080.x > 1600.0f && def1080.x < 1700.0f && def1080.y > 140.0f && def1080.y < 145.0f,
              "Stage3: unset map filter overlay falls back to default top-right position");

        const float qnan = std::numeric_limits<float>::quiet_NaN();
        const OverlayPos nanPos = Settings::ClampMapFilterOverlayPos(qnan, qnan, 1920.0f, 1080.0f, 218.0f, 260.0f, 1.0f);
        Check(nanPos.x == def1080.x && nanPos.y == def1080.y,
              "Stage3: NaN saved map filter overlay coords fall back cleanly to default");

        const OverlayPos clampedHi = Settings::ClampMapFilterOverlayPos(5000.0f, 3000.0f, 1280.0f, 720.0f, 218.0f, 260.0f, 1.0f);
        Check(clampedHi.x >= 8.0f && clampedHi.x <= 1280.0f - 218.0f - 8.0f + 0.01f &&
              clampedHi.y >= 8.0f && clampedHi.y <= 720.0f - 260.0f - 8.0f + 0.01f,
              "Stage3: off-screen map filter overlay coords clamp inside viewport");

        const OverlayPos valid = Settings::ClampMapFilterOverlayPos(320.5f, 190.0f, 1920.0f, 1080.0f, 218.0f, 260.0f, 1.0f);
        Check(valid.x == 320.5f && valid.y == 190.0f,
              "Stage3: in-bounds map filter overlay coords are preserved exactly");

        // INI persistence round-trip
        {
            const std::wstring iniPath = Settings::Path();
            const std::wstring copyPath = Settings::CopyPath();
            DeleteFileW(iniPath.c_str());
            DeleteFileW(copyPath.c_str());
            Settings::Load();
            Settings::Claim();
            {
                std::lock_guard<std::recursive_mutex> lk(Settings::Mutex());
                Config& wc = Settings::Get();
                wc.mapFilterOverlayVisible   = false;
                wc.mapFilterOverlayCollapsed = true;
                wc.mapFilterOverlayX         = 412.5f;
                wc.mapFilterOverlayY         = 225.0f;
            }
            Settings::Save();
            {
                std::lock_guard<std::recursive_mutex> lk(Settings::Mutex());
                Config& wc = Settings::Get();
                wc.mapFilterOverlayVisible   = true;
                wc.mapFilterOverlayCollapsed = false;
                wc.mapFilterOverlayX         = -1.0f;
                wc.mapFilterOverlayY         = -1.0f;
            }
            Settings::Load();
            const Config rt = Settings::Snapshot();
            Check(!rt.mapFilterOverlayVisible && rt.mapFilterOverlayCollapsed &&
                  rt.mapFilterOverlayX > 412.0f && rt.mapFilterOverlayX < 413.0f &&
                  rt.mapFilterOverlayY > 224.5f && rt.mapFilterOverlayY < 225.5f,
                  "Stage3: map filter overlay visibility/collapse/position survive INI Save/Load round-trip");
            DeleteFileW(iniPath.c_str());
            DeleteFileW(copyPath.c_str());
        }
    }

    // 3. Trade Outpost catalog integrity, accent-folded search, and Spoiler Mode masking
    {
        Trade::ResetForTests();
        Check(Trade::LoadCatalog(), "Stage3: Trade::LoadCatalog loads CrimsonQoL.trade.tsv cleanly");
        const auto& outposts = Trade::Outposts();
        Check(outposts.size() == 149 && Trade::OutpostCount() == 16 && Trade::WildTraderCount() == 133,
              "Stage3: all 16 TradeManager outposts and 133 wild trading stalls loaded (149 total)");
        Check(Trade::DistinctGoodCount() == 68 && Trade::DistinctSoldGoodCount() == 68 &&
              Trade::HasSeller(1001715) && Trade::HasSeller(1005098),
              "Stage3: all 68 distinct trade goods loaded and sold across outposts/wild stalls");

        bool allNamed = true;
        bool allHaveSells = true;
        for (const Trade::TradeOutpost& op : outposts)
        {
            if (op.outpostEn.empty() || op.outpostPtBr.empty() ||
                op.regionEn.empty() || op.regionPtBr.empty() ||
                op.managerEn.empty() || op.managerPtBr.empty())
                allNamed = false;
            if (op.sells.empty())
                allHaveSells = false;
            for (const Trade::TradeOffer& offer : op.sells)
            {
                const Trade::TradeGood* g = Trade::FindGood(offer.itemKey);
                if (!g || g->nameEn.empty() || g->namePtBr.empty())
                    allNamed = false;
            }
        }
        Check(allNamed && allHaveSells,
              "Stage3: every Trade Outpost and trade good has non-empty EN and PT-BR names");

        // Accent-folded EN/PT-BR search matches
        const auto hitStation = Trade::Query("estacao mecaloop", Trade::MatchFilter::Sells, false);
        Check(hitStation.size() == 1 && hitStation[0].outpost->storeKey == 5504,
              "Stage3: accent-folded PT-BR outpost search 'estacao mecaloop' matches store 5504");

        const auto hitIsland = Trade::Query("ilha dos satiros", Trade::MatchFilter::Sells, false);
        Check(hitIsland.size() == 1 && hitIsland[0].outpost->storeKey == 7951,
              "Stage3: accent-folded PT-BR region search 'ilha dos satiros' matches DLC island store 7951");

        const auto hitPepper = Trade::Query("pimenta", Trade::MatchFilter::Sells, false);
        bool found5504 = false;
        for (const auto& m : hitPepper)
            if (m.outpost->storeKey == 5504 && !m.matchedSells.empty()) found5504 = true;
        Check(found5504, "Stage3: PT-BR trade good search 'pimenta' finds store 5504 selling Packaged Black Pepper");

        const auto hitCeramica = Trade::Query("ceramica", Trade::MatchFilter::All, false);
        Check(!hitCeramica.empty(), "Stage3: accent-folded PT-BR good search 'ceramica' matches Packaged Ceramic");

        // Spoiler Mode masking & anti-leak search guard
        const Trade::TradeOutpost* op5504 = Trade::FindOutpost(5504);
        Check(op5504 != nullptr, "Stage3: FindOutpost(5504) returns Mechaloop Ironcrawler Station");
        if (op5504)
        {
            Check(Trade::DisplayOutpostName(*op5504, false, true, false) == "???" &&
                  Trade::DisplayRegionName(*op5504, false, true, false) == "???" &&
                  Trade::DisplayManagerName(*op5504, false, true, false) == "???",
                  "Stage3: Spoiler Mode masks outpost, region, and manager when undiscovered");
            Check(Trade::DisplayOutpostName(*op5504, false, true, true) == "Mechaloop Ironcrawler Station" &&
                  Trade::DisplayRegionName(*op5504, false, true, true) == "Delesyia" &&
                  Trade::DisplayManagerName(*op5504, false, true, true) == "Grond",
                  "Stage3: Spoiler Mode reveals outpost, region, and manager once discovered");
        }

        const auto leakCheck = Trade::Query("Grond", Trade::MatchFilter::All, true,
                                            [](const Trade::TradeOutpost&) { return false; });
        Check(leakCheck.empty(),
              "Stage3: Spoiler Mode blocks manager-name search from leaking undiscovered outposts");

        const auto spGoodHit = Trade::Query("Black Pepper", Trade::MatchFilter::Sells, true,
                                            [](const Trade::TradeOutpost&) { return false; });
        Check(!spGoodHit.empty() && !spGoodHit[0].discovered,
              "Stage3: Spoiler Mode still resolves trade-good matches with discovered=false so metadata stays masked");

        const auto spDiscovered = Trade::Query("Grond", Trade::MatchFilter::All, true,
                                               [](const Trade::TradeOutpost& op) { return op.storeKey == 5504; });
        Check(spDiscovered.size() == 1 && spDiscovered[0].outpost->storeKey == 5504 && spDiscovered[0].discovered,
              "Stage3: Spoiler Mode allows searching discovered Trade Managers");

        // Location filter separates major outposts from wild roadside trading stalls
        const auto onlyOutposts = Trade::Query("", Trade::MatchFilter::Sells, false, {}, Trade::LocationFilter::Outposts);
        const auto onlyWild     = Trade::Query("", Trade::MatchFilter::Sells, false, {}, Trade::LocationFilter::Wild);
        Check(onlyOutposts.size() == 16 && onlyWild.size() == 133,
              "Stage3: LocationFilter separates 16 outposts and 133 wild trading stalls");
        const auto wildChoc = Trade::Query("prickly pear chocolate", Trade::MatchFilter::Sells, false, {}, Trade::LocationFilter::Wild);
        Check(!wildChoc.empty() && wildChoc[0].outpost->isWild,
              "Stage3: Wild trading stall query finds Packaged Prickly Pear Chocolate seller");
    }

    // 4. New Stage 3 PT-BR translations resolve cleanly
    {
        Text::Load("pt-br");
        Check(strcmp(TR("Trade Outposts"), "Postos Comerciais") == 0 &&
              strcmp(TR("Show Map Filter Overlay"), "Mostrar painel de filtros no Mapa") == 0 &&
              strcmp(TR("Collapse map filter"), "Recolher filtros do mapa") == 0,
              "Stage3: new PT-BR translations resolve cleanly");
        Text::Load("");
    }
}

static void AutoPinBagAndContainerLabelTests()
{
    ItemDb::Load();

    // 1. Instant-use bag/camp upgrades (1002756, 1002779) are skipped by RebuildFromCoords,
    //    while valid collectible coordinates remain searchable by FindNearestStatic.
    {
        RadarCache::SpatialIndex idx;
        constexpr uint32_t kValidItem = 2111089;
        std::vector<Checklist::CoordEntry> coords = {
            { 1002756,    "Expedicao", -10498.0f, 450.0f, -4413.0f },
            { 1002779,    "Expedicao", -10498.0f, 450.0f, -4413.0f },
            { kValidItem, "Bau",       -10400.0f, 450.0f, -4400.0f },
        };
        idx.RebuildFromCoords(coords);
        Check(idx.Stats().indexedNodes == 1,
              "AutoPinBag: RebuildFromCoords skips instant-use bag upgrades 1002756 & 1002779");

        RadarCache::StaticQuery sq{};
        sq.px = -10493.1f; sq.pz = -4374.3f;
        sq.categoryMask = (1u << static_cast<int>(ChecklistCat::Count)) - 1u;
        sq.rarityMask = 0x3Fu;
        sq.hideOwned = false; sq.hideOpenedChests = false; sq.acquireOnly = true;
        RadarCache::StaticNode nearest{};
        Check(idx.FindNearestStatic(sq, 0.0f, Checklist::Version(), OpenedChests::Version(), &nearest) &&
              nearest.key == kValidItem,
              "AutoPinBag: FindNearestStatic skips instant-use bag upgrades and pins valid collectible");
    }

    // 2. Display-only container label cleanup via NodeDb::FormatDisplayName
    {
        char buf[96] = "";
        NodeType dff{};
        dff.prefab = "gimmick_in_dff_chest_12a";
        dff.kind = "container";
        dff.name = "In dff chest 12a";
        Check(strcmp(NodeDb::FormatDisplayName(dff, buf, sizeof buf), "Chest") == 0,
              "ContainerLabel: In dff chest 12a formats cleanly as Chest");

        NodeType noisyBarrel{};
        noisyBarrel.kind = "container";
        noisyBarrel.name = "Box barrel 01 hellhound";
        Check(strcmp(NodeDb::FormatDisplayName(noisyBarrel, buf, sizeof buf), "Container") == 0,
              "ContainerLabel: noisy non-chest container formats as Container");

        NodeType cleanChest{};
        cleanChest.kind = "container";
        cleanChest.name = "Wooden Chest";
        Check(strcmp(NodeDb::FormatDisplayName(cleanChest, buf, sizeof buf), "Wooden Chest") == 0,
              "ContainerLabel: normal container keeps clean name without node suffix");

        NodeType gatherOre{};
        gatherOre.kind = "ore";
        gatherOre.name = "Copper Ore";
        Check(strcmp(NodeDb::FormatDisplayName(gatherOre, buf, sizeof buf), "Copper Ore node") == 0,
              "ContainerLabel: non-container gather node stays intact");
    }
}

static void PlacedInteriorHousingGuardTests()
{
    ItemDb::Load();
    Config cfg{};
    cfg.lootFurniture = true;

    // 1. Untagged interior housing pieces are blocked as protected: housing-fixture even with furniture=1
    const Item* bed = ItemDb::Find(1005659);   // Captain's Bed of Dignity
    const Item* tbl = ItemDb::Find(1005662);   // Shoreline Memories Table
    const Item* bp  = ItemDb::Find(1006206);   // Blueprint: Captain's Bed of Dignity
    Check(bed != nullptr && tbl != nullptr && bp != nullptr,
          "HousingGuard: Captain's Bed, Shoreline Table, and Bed Blueprint exist in ItemDb");
    if (bed)
    {
        const auto v = Rules::Decide(*bed, cfg);
        Check(!v.loot && strcmp(v.rule, "protected") == 0 && v.detail == "housing-fixture",
              "HousingGuard: Captain's Bed of Dignity (1005659) blocked under furniture=1");
    }
    if (tbl)
    {
        const auto v = Rules::Decide(*tbl, cfg);
        Check(!v.loot && strcmp(v.rule, "protected") == 0 && v.detail == "housing-fixture",
              "HousingGuard: Shoreline Memories Table (1005662) blocked under furniture=1");
    }
    if (bp)
    {
        const auto v = Rules::Decide(*bp, cfg);
        Check(v.loot,
              "HousingGuard: Blueprint: Captain's Bed of Dignity (1006206) remains lootable");
    }

    // 2. Prefab-level guard blocks interior bed/chair/table prefabs while keeping recipes allowed
    Check(loot::guards::IsExcludedCampOrSceneryPrefab("/object/cd_gimmick/in_dff_ocean_bed_0001.prefab"),
          "HousingGuard: IsExcludedCampOrSceneryPrefab blocks in_dff_ocean_bed_0001");
    Check(loot::guards::IsExcludedCampOrSceneryPrefab("/object/cd_gimmick/gimmick_breakable_in_dff_chair_08.prefab"),
          "HousingGuard: IsExcludedCampOrSceneryPrefab blocks gimmick_breakable_in_dff_chair_08");
    Check(loot::guards::IsExcludedCampOrSceneryPrefab("/object/cd_gimmick/gimmick_breakable_in_dff_table_01.prefab"),
          "HousingGuard: IsExcludedCampOrSceneryPrefab blocks gimmick_breakable_in_dff_table_01");
    Check(!loot::guards::IsExcludedCampOrSceneryPrefab("/object/cd_gimmick/recipe_in_dff_ocean_bed_0001.prefab"),
          "HousingGuard: IsExcludedCampOrSceneryPrefab preserves recipe prefab");
}

static void Stage4V171PinCatalogTests()
{
    // 1. itemcoords.v2.tsv 10-column parsing (pywel vs abyss, y_trusted, region_id/region_en, ref_id)
    //    + legacy 5-column backward compatibility + canonical English source mapping.
    {
        uint32_t k = 0;
        Checklist::ItemCoord c{};
        Check(Checklist::ParseItemCoordLine(
                  "1\tchest\tpywel\t-10640.9\t600.6\t-3832.5\t1\t1201\tHernand Town\tref_42", &k, &c) &&
                  k == 1u && c.source == "chest" && c.layer == Checklist::CoordLayer::Pywel &&
                  !c.IsAbyss() && std::fabs(c.x - (-10640.9f)) < 0.1f && std::fabs(c.y - 600.6f) < 0.1f &&
                  std::fabs(c.z - (-3832.5f)) < 0.1f && c.yTrusted &&
                  c.regionId == 1201u && c.regionEn == "Hernand Town" && c.refId == "ref_42",
              "Stage4: ParseItemCoordLine parses 10-column pywel row");

        uint32_t kAbyss = 0;
        Checklist::ItemCoord cAbyss{};
        Check(Checklist::ParseItemCoordLine(
                  "99001\tworld\tabyss\t-2872.5\t1845.0\t-9627.0\t0\t9001\tAbyss Nexus\t", &kAbyss, &cAbyss) &&
                  kAbyss == 99001u && cAbyss.source == "world" && cAbyss.IsAbyss() && !cAbyss.yTrusted &&
                  cAbyss.regionId == 9001u && cAbyss.regionEn == "Abyss Nexus" && cAbyss.refId.empty(),
              "Stage4: ParseItemCoordLine parses 10-column abyss row with y_trusted=0");

        uint32_t kLegacy = 0;
        Checklist::ItemCoord cLegacy{};
        Check(Checklist::ParseItemCoordLine("777\tBau\t100.0\t200.0\t300.0", &kLegacy, &cLegacy) &&
                  kLegacy == 777u && cLegacy.source == "chest" && !cLegacy.IsAbyss() &&
                  std::fabs(cLegacy.y - 200.0f) < 0.1f,
              "Stage4: ParseItemCoordLine remains backward-compatible with 5-column legacy row");

        Check(Checklist::CanonicalCoordSource("Loja") == "shop" &&
                  Checklist::CanonicalCoordSource("Ferreiro") == "blacksmith" &&
                  Checklist::CanonicalCoordSource("Recuperar") == "recover" &&
                  Checklist::CanonicalCoordSource("Expedicao") == "expedition" &&
                  Checklist::CanonicalCoordSource("Pesquisa") == "research" &&
                  Checklist::CanonicalCoordSource("Mundo") == "world" &&
                  Checklist::CanonicalCoordSource("Mapa") == "map",
              "Stage4: CanonicalCoordSource normalizes all legacy PT-BR tokens to canonical English");
        Check(strcmp(Checklist::CoordSourceLabelKey("shop"), "Shop / Vendor") == 0 &&
                  strcmp(Checklist::CoordSourceLabelKey("chest"), "Chest") == 0 &&
                  strcmp(Checklist::CoordSourceLabelKey("world"), "World") == 0 &&
                  strcmp(Checklist::CoordSourceLabelKey("blacksmith"), "Blacksmith") == 0,
              "Stage4: CoordSourceLabelKey maps canonical English sources to TR() label keys");
    }

    // 2. itemsources.v2.tsv canonical English prefix parsing + zero PT-BR fallback breakage.
    {
        Check(Checklist::PassesSourceFilter("Shop: Grover (Bank)", 1, false),
              "Stage4: PassesSourceFilter matches English Shop: prefix");
        Check(Checklist::PassesSourceFilter("Chest/Box: Strongbox (100%)", 2, false),
              "Stage4: PassesSourceFilter matches English Chest/Box: prefix");
        Check(Checklist::PassesSourceFilter("Map location: Chest (1 point, e.g.: -10641, -3833)", 2, false),
              "Stage4: PassesSourceFilter matches English Map location: prefix");
        Check(Checklist::PassesSourceFilter("Drop: Punter (100%)|Steal: Beggar", 3, false),
              "Stage4: PassesSourceFilter matches English Drop:/Steal: prefixes");
        Check(Checklist::PassesSourceFilter("Quest: Trials of Kindness|Expedition: Oakenshield Manor", 4, false),
              "Stage4: PassesSourceFilter matches English Quest:/Expedition: prefixes");
        Check(Checklist::PassesSourceFilter("Craft: Alchemy Cauldron (Gold Ore x3)|Blueprint (site): Test", 5, false),
              "Stage4: PassesSourceFilter matches English Craft:/Blueprint (site): prefixes");
        Check(Checklist::PassesSourceFilter("Trust: Balder's Family|Gift: Aldric", 6, false),
              "Stage4: PassesSourceFilter matches English Trust:/Gift: prefixes");
        Check(Checklist::PassesSourceFilter("Capture/Fishing: River|World gather: Herb|Research: Camp", 7, false),
              "Stage4: PassesSourceFilter matches English Capture/Fishing:/World gather:/Research: prefixes");
        Check(Checklist::PassesSourceFilter("Recover: Lost NPC|Starting gear: Hero", 8, false),
              "Stage4: PassesSourceFilter places Recover:/Starting gear: in Other (group 8)");
        Check(Checklist::PassesSourceFilter("Loja: Vendedor|Fabricar: Forja|Missao: Teste", 1, false) &&
                  Checklist::PassesSourceFilter("Loja: Vendedor|Fabricar: Forja|Missao: Teste", 4, false) &&
                  Checklist::PassesSourceFilter("Loja: Vendedor|Fabricar: Forja|Missao: Teste", 5, false),
              "Stage4: PassesSourceFilter keeps PT-BR legacy prefix compatibility");

        const std::string picked = MapOverlayUtil::SelectTooltipSourceSegment(
            "Craft: Forge / Anvil (Iron Sword x1, Coal x2)|Chest/Box: Ancient Chest (100%)",
            "Iron Sword");
        Check(picked == "Chest/Box: Ancient Chest (100%)",
              "Stage4: SelectTooltipSourceSegment skips self-referential English Craft: segment");
    }

    // 3. Pywel vs. Abyss layer filtering & ΔY elevation formatting.
    {
        Check(MapOverlayUtil::kAbyssAltitudeThreshold == 1500.0f,
              "Stage4: kAbyssAltitudeThreshold aligned to 1500.0f");
        Check(!MapOverlayUtil::IsPlayerInAbyss(true, 1250.0f) &&
                  !MapOverlayUtil::IsPlayerInAbyss(true, 1320.0f),
              "Stage4: IsPlayerInAbyss treats 1250 m and 1320 m as Pywel");
        Check(MapOverlayUtil::IsPlayerInAbyss(true, 1500.0f) &&
                  MapOverlayUtil::IsPlayerInAbyss(true, 1781.0f),
              "Stage4: IsPlayerInAbyss treats 1500 m and 1781 m as Abyss");
        Check(MapOverlayUtil::IsPinInAbyss(true, true, 600.0f),
              "Stage4: IsPinInAbyss trusts TSV Abyss layer over lower pin altitude");
        Check(!MapOverlayUtil::IsPinInAbyss(true, false, 1800.0f),
              "Stage4: IsPinInAbyss trusts TSV Pywel layer over higher pin altitude");
        Check(!MapOverlayUtil::IsPinInAbyss(false, true, 1499.9f),
              "Stage4: IsPinInAbyss falls back to < 1500 m Pywel when no catalog coord");
        Check(MapOverlayUtil::IsPinInAbyss(false, false, 1500.0f),
              "Stage4: IsPinInAbyss falls back to >= 1500 m Abyss when no catalog coord");
        Check(MapOverlayUtil::ResolveLayerMask(0, true, 600.0f) == MapOverlayUtil::kLayerBitPywel,
              "Stage4: Auto layer filter selects Pywel below 1500 m");
        Check(MapOverlayUtil::ResolveLayerMask(0, true, 1320.0f) == MapOverlayUtil::kLayerBitPywel,
              "Stage4: Auto layer filter stays Pywel at 1320 m (< 1500 m)");
        Check(MapOverlayUtil::ResolveLayerMask(0, true, 1781.0f) == MapOverlayUtil::kLayerBitAbyss,
              "Stage4: Auto layer filter selects Abyss at 1781 m (>= 1500 m)");
        Check(MapOverlayUtil::ResolveLayerMask(0, true, 1850.0f) == MapOverlayUtil::kLayerBitAbyss,
              "Stage4: Auto layer filter selects Abyss at >= 1500 m");
        Check(MapOverlayUtil::ResolveLayerMask(1, true, 1850.0f) == MapOverlayUtil::kLayerBitPywel,
              "Stage4: Manual Pywel override stays Pywel even at 1850 m");
        Check(MapOverlayUtil::ResolveLayerMask(2, true, 600.0f) == MapOverlayUtil::kLayerBitAbyss,
              "Stage4: Manual Abyss override stays Abyss even at 600 m");
        Check(MapOverlayUtil::ResolveLayerMask(3, true, 600.0f) == MapOverlayUtil::kLayerBitAll,
              "Stage4: Manual All override enables both Pywel and Abyss");

        // SpatialIndex separates Pywel surface pins from Abyss sky pins via layerMask
        ItemDb::Load();
        const auto& all = ItemDb::All();
        if (all.size() >= 2)
        {
            RadarCache::SpatialIndex idx;
            Checklist::CoordEntry ePywel{};
            ePywel.key = all[0].key; ePywel.source = "world"; ePywel.x = 10.0f; ePywel.y = 600.0f; ePywel.z = 10.0f;
            ePywel.layer = Checklist::CoordLayer::Pywel; ePywel.yTrusted = true; ePywel.regionEn = "Hernand Town";
            Checklist::CoordEntry eAbyss{};
            eAbyss.key = all[1].key; eAbyss.source = "world"; eAbyss.x = 12.0f; eAbyss.y = 1900.0f; eAbyss.z = 12.0f;
            eAbyss.layer = Checklist::CoordLayer::Abyss; eAbyss.yTrusted = false; eAbyss.regionEn = "Abyss Nexus";
            idx.RebuildFromCoords({ ePywel, eAbyss });

            RadarCache::StaticQuery sq{};
            sq.px = 10.0f; sq.pz = 10.0f; sq.radius = 50.0f;
            sq.hideOwned = false; sq.hideDeferred = false; sq.hideOpenedChests = false; sq.acquireOnly = true;

            sq.layerMask = MapOverlayUtil::kLayerBitPywel;
            const auto& pyRes = idx.QueryStatic(sq, 1, 1);
            Check(pyRes.size() == 1 && pyRes[0].key == ePywel.key && pyRes[0].regionEn == "Hernand Town",
                  "Stage4: SpatialIndex Pywel mask hides 1900m Abyss sky pin");

            sq.layerMask = MapOverlayUtil::kLayerBitAbyss;
            const auto& abRes = idx.QueryStatic(sq, 1, 1);
            Check(abRes.size() == 1 && abRes[0].key == eAbyss.key && abRes[0].layer == Checklist::CoordLayer::Abyss,
                  "Stage4: SpatialIndex Abyss mask returns only Abyss pin");

            sq.layerMask = MapOverlayUtil::kLayerBitAll;
            const auto& allRes = idx.QueryStatic(sq, 1, 1);
            Check(allRes.size() == 2,
                  "Stage4: SpatialIndex All mask returns both Pywel and Abyss pins");
        }

        // ΔY elevation delta formatting
        Check(MapOverlayUtil::FormatElevationDelta(619.9f, 600.0f, true).empty(),
              "Stage4: FormatElevationDelta suppresses |ΔY| < 20 m");
        Check(MapOverlayUtil::FormatElevationDelta(1773.0f, 600.0f, true) == "\xE2\x96\xB2 +1173 m",
              "Stage4: FormatElevationDelta formats trusted positive ΔY with ▲");
        Check(MapOverlayUtil::FormatElevationDelta(480.0f, 600.0f, true) == "\xE2\x96\xBC -120 m",
              "Stage4: FormatElevationDelta formats trusted negative ΔY with ▼");
        Check(MapOverlayUtil::FormatElevationDelta(1773.0f, 600.0f, false) == "~\xE2\x96\xB2 +1173 m",
              "Stage4: FormatElevationDelta prefixes ~ when y_trusted == 0 (positive)");
        Check(MapOverlayUtil::FormatElevationDelta(480.0f, 600.0f, false) == "~\xE2\x96\xBC -120 m",
              "Stage4: FormatElevationDelta prefixes ~ when y_trusted == 0 (negative)");
    }

    // 4. knowledge_aliases.h Visione_Chip_* spot checks
    {
        Check(knowledge::LookupSingleItemKey(1003627u) == 1001078u,
              "Stage4: knowledge_aliases maps 1003627 -> 1001078 (Someone Living Under a Bridge)");
        Check(knowledge::LookupSingleItemKey(1000542u) == 1002595u,
              "Stage4: knowledge_aliases maps 1000542 -> 1002595 (Sword of the Cursed)");
        const uint32_t learned[2] = { 1003627u, 1000542u };
        const auto resolved = knowledge::ResolveLearnedKnowledgeItemKeys(learned, 2);
        Check(resolved.size() == 2 &&
                  std::binary_search(resolved.begin(), resolved.end(), 1001078u) &&
                  std::binary_search(resolved.begin(), resolved.end(), 1002595u),
              "Stage4: ResolveLearnedKnowledgeItemKeys resolves both Visione_Chip_* items cleanly");
    }

    // 5. Smoke check: CrimsonQoL.itemcoords.tsv loads all 3,379 rows & CrimsonQoL.pt-br.txt has no duplicate keys
    {
        const auto allCoords = Checklist::AllCoords();
        Check(allCoords.size() == 3379u,
              "Stage4: CrimsonQoL.itemcoords.tsv loads all 3,379 rows cleanly");
        size_t pywelN = 0, abyssN = 0, pywelYt1 = 0, pywelYt0 = 0, abyssYt1 = 0, abyssYt0 = 0, regionN = 0;
        for (const auto& ce : allCoords)
        {
            if (ce.layer == Checklist::CoordLayer::Abyss)
            {
                ++abyssN;
                if (ce.yTrusted) ++abyssYt1; else ++abyssYt0;
            }
            else
            {
                ++pywelN;
                if (ce.yTrusted) ++pywelYt1; else ++pywelYt0;
            }
            if (!ce.regionEn.empty()) ++regionN;
        }
        Check(pywelN == 3319u && abyssN == 60u &&
                  pywelYt1 == 580u && pywelYt0 == 2739u &&
                  abyssYt1 == 51u && abyssYt0 == 9u && regionN > 3000u,
              "Stage4: itemcoords.v2 has 3,319 Pywel (580/2739) + 60 Abyss (51/9) rows with official region_en");

        // Spot-check 9 proven Abyss items moved via deterministic 0008 rules (y_trusted=0) + Pywel controls
        Checklist::ItemCoord c{};
        Check(Checklist::CoordsOf(1003909u, &c) && c.IsAbyss() && !c.yTrusted &&
                  c.regionId == 52002u && c.regionEn == "Axiom Archive" && c.y >= 1500.0f,
              "Stage4: item 1003909 (Alustin_Journal_Book_I) is Abyss in 52002 Axiom Archive with y>=1500");
        Check(Checklist::CoordsOf(1003914u, &c) && c.IsAbyss() && !c.yTrusted &&
                  c.regionId == 52002u && c.regionEn == "Axiom Archive" && c.y >= 1500.0f,
              "Stage4: item 1003914 (Alustin_Journal_Book_VI) is Abyss in 52002 Axiom Archive with y>=1500");
        Check(Checklist::CoordsOf(1003744u, &c) && c.IsAbyss() && !c.yTrusted &&
                  c.regionId == 52113u && c.regionEn == "Disconnected Truth" && c.y >= 1500.0f,
              "Stage4: item 1003744 (Visione_Chip_Abyss_Platform_01) is Abyss in 52113 Disconnected Truth");
        Check(Checklist::CoordsOf(1003745u, &c) && c.IsAbyss() && !c.yTrusted &&
                  c.regionId == 52018u && c.regionEn == "Ether Fragment" && c.y >= 1500.0f,
              "Stage4: item 1003745 (Visione_Chip_Abyss_Platform_02) is Abyss in 52018 Ether Fragment");
        Check(Checklist::CoordsOf(1003746u, &c) && c.IsAbyss() && !c.yTrusted &&
                  c.regionId == 52175u && c.regionEn == "Loop of Life" && c.y >= 1500.0f,
              "Stage4: item 1003746 (Visione_Chip_Abyss_Platform_03) is Abyss in 52175 Loop of Life");
        Check(Checklist::CoordsOf(1004337u, &c) && !c.IsAbyss() && c.yTrusted,
              "Stage4: control item 1004337 remains Pywel (y_trusted=1)");
        Check(Checklist::CoordsOf(1002591u, &c) && !c.IsAbyss() && !c.yTrusted,
              "Stage4: control item 1002591 remains Pywel (y_trusted=0)");

        std::string ptText;
        Check(Paths::ReadDataText(L"CrimsonQoL.pt-br.txt", L"ML_LANG_PTBR", ptText, nullptr) && !ptText.empty(),
              "Stage4: CrimsonQoL.pt-br.txt readable");
        std::unordered_set<std::string> seenKeys;
        int dupCount = 0;
        size_t pos = 0;
        while (pos < ptText.size())
        {
            size_t eol = ptText.find('\n', pos);
            if (eol == std::string::npos) eol = ptText.size();
            size_t len = eol - pos;
            if (len > 0 && ptText[pos + len - 1] == '\r') --len;
            if (len > 0 && ptText[pos] != '#')
            {
                const size_t tab = ptText.find('\t', pos);
                if (tab != std::string::npos && tab < pos + len)
                {
                    std::string key(ptText.data() + pos, tab - pos);
                    if (!seenKeys.insert(std::move(key)).second) ++dupCount;
                }
            }
            pos = (eol < ptText.size()) ? (eol + 1) : eol;
        }
        Check(dupCount == 0 && seenKeys.size() >= 1570u,
              "Stage4: CrimsonQoL.pt-br.txt has 0 duplicate keys after Stage 4 append");
    }
}

int main(int argc, char** argv)
{
    if (argc >= 3 && strcmp(argv[1], "--exe") == 0)
    {
        const int wlen = MultiByteToWideChar(CP_UTF8, 0, argv[2], -1, nullptr, 0);
        std::wstring exeW(wlen > 0 ? wlen - 1 : 0, L'\0');
        if (wlen > 1) MultiByteToWideChar(CP_UTF8, 0, argv[2], -1, exeW.data(), wlen);
        return compat::RunOfflineExeProbe(exeW.c_str());
    }
    wchar_t tmp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmp);
    std::wstring appdata = std::wstring(tmp) + L"ml_tests_appdata";
    CreateDirectoryW(appdata.c_str(), nullptr);
    SetEnvironmentVariableW(L"LOCALAPPDATA", appdata.c_str());
    Paths::Init(GetModuleHandleW(nullptr));

    BreakTiming();
    ScanRetry();
    DiscardLayout();
    Respawns();
    SeaMounts();
    ProtectedTags();
    FoodHealthFloor();
    QuestStepItems();
    CarriedGearKinds();
    AlwaysOverSwitch();
    PlacedHousing();
    LiveRows();
    NotVeins();
    ClassMultipliers();
    ChecklistAndPins(appdata);
    RecipeProfit();
    RecipeIndexAndScan();
    SetTrackerTests();
    CraftGraphTests();
    FarmRates();
    ItemStatsTests();
    BucketCapacityTests();
    TransformSyncWorld();
    SessionGatingTests();
    Phase2BRadarAndChests(appdata);
    StorageKeyItemProtectionTests();
    StorageVisibilityTests();
    LocPackTests();
    CompatResolveTests(appdata);
    AuditRegressionTests();
    RosterSyncTests();
    KnowledgeSyncTests();
    WorldMapOverlayFixTests();
    FeatureBlockQ1Q2Q3Tests(appdata);
    V1673Tests(appdata);
    PamtDdsLz4Tests();
    V170ProfilesAndModesTests(appdata);
    IniBackupMirrorTests(appdata);
    P0StabilityAndGuardTests();
    BondsV170Tests(appdata);
    V170LiveFixTests();
    BondsPhase2LiveSyncTests();
    BondsOption3Tests();
    Qol4FeaturesTests(appdata);
    Stage3V170Tests(appdata);
    AutoPinBagAndContainerLabelTests();
    PlacedInteriorHousingGuardTests();
    Stage4V171PinCatalogTests();

    // v1.7.1 Bonds Overhaul targeted regression tests
    {
        Bonds::LoadCatalog();
        Bonds::ClearAll();
        Bonds::ClearLiveState(Bonds::LiveSyncStatus::WaitingSave);

        // 1. Boris (200010154): mar == 0, Trust gifts intact, no Romance UI
        const auto* boris = Bonds::Find(200010154u);
        Check(boris && boris->marriageable == 0 && boris->hasAffinity && !boris->gifts.empty() && !boris->HasRomanceUi(),
              "v1.7.1: Boris (200010154) has mar==0, Trust gifts intact, Romance UI false");

        // 2. Sylvia (1001369): Unrecruitable Witch, mar == 0, no Romance UI; 4 Elemental Witches: Unrecruitable, mar == 2
        const auto* sylvia = Bonds::Find(1001369u);
        Check(sylvia && sylvia->IsUnrecruitable() && sylvia->marriageable == 0 && !sylvia->HasRomanceUi(),
              "v1.7.1: Sylvia (1001369) is Unrecruitable with mar==0 and no Romance UI");
        for (uint32_t wk : { 1002938u, 1002939u, 1002940u, 1002941u })
        {
            const auto* w = Bonds::Find(wk);
            Check(w && w->IsUnrecruitable() && w->marriageable == 2 && w->HasRomanceUi(),
                  "v1.7.1: Elemental Witch is Unrecruitable with mar==2");
        }

        // 3. Uriel (1003651) & Grano (1000195) cleared of Cheat-Only; Varis (164020) Unrecruitable + Shopkeeper, not Worker
        const auto* uriel = Bonds::Find(1003651u);
        const auto* grano = Bonds::Find(1000195u);
        const auto* varis = Bonds::Find(164020u);
        Check(uriel && !uriel->IsCheatOnly() && uriel->roles == 3u,
              "v1.7.1: Uriel (1003651) cleared of Cheat-Only (roles==3)");
        Check(grano && !grano->IsCheatOnly() && grano->roles == 3u && !Bonds::IsGreymaneAlly(*grano),
              "v1.7.1: Grano (1000195) cleared of Cheat-Only (roles==3) and not Greymane");
        Check(varis && varis->IsUnrecruitable() && varis->IsShopkeeper() && !varis->IsWorker(),
              "v1.7.1: Varis (164020) is Unrecruitable + Shopkeeper and excluded from Workers");

        // 4. Matthias (50901) hidden in BOTH Spoiler ON and Spoiler OFF until recruited
        Check(!Bonds::IsNpcVisible(50901u, false) && !Bonds::IsNpcVisible(50901u, true),
              "v1.7.1: Matthias (50901) hidden in BOTH Spoiler OFF and ON while unrecruited");
        Bonds::SetStatus(50901u, Bonds::kStatusMet);
        Check(!Bonds::IsNpcVisible(50901u, false) && !Bonds::IsNpcVisible(50901u, true),
              "v1.7.1: Matthias (50901) stays hidden when only Met");
        Bonds::SetStatus(50901u, Bonds::kStatusRecruited);
        Check(Bonds::IsNpcVisible(50901u, false) && Bonds::IsNpcVisible(50901u, true),
              "v1.7.1: Matthias (50901) becomes visible once Recruited");
        Bonds::ClearAll();

        // 5. EvaluateCeremonyPool allows mar==0 Workers & Missable/Quest (3cb52dc) and excludes 4 Witches, Sylvia, Varis, Comrades/Greymanes
        Bonds::BondUserState emptySt{};
        Bonds::BondLiveState trust60{};
        trust60.synced = true;
        trust60.liveKnown = true;
        trust60.hasLiveFriendly = true;
        trust60.liveFriendly = 60;
        for (uint32_t okWorker : { 439u, 440u, 200010154u, 1003525u })
        {
            const auto* n = Bonds::Find(okWorker);
            Check(n && Bonds::EvaluateCeremonyPool(*n, emptySt, trust60) == Bonds::CeremonyPoolStatus::EligibleInPool,
                  "v1.7.1: EvaluateCeremonyPool marks unrecruited mar==0 Worker EligibleInPool");
        }
        {
            // 3cb52dc: Missable/Quest (former Cheat-Only) NPCs like 1002092 Adeline are eligible for Festival 50+
            const auto* adeline = Bonds::Find(1002092u);
            Check(adeline && adeline->IsCheatOnly() &&
                  Bonds::EvaluateCeremonyPool(*adeline, emptySt, trust60) == Bonds::CeremonyPoolStatus::EligibleInPool,
                  "v1.7.1: EvaluateCeremonyPool includes Missable/Quest NPC (1002092 Adeline)");
        }
        for (uint32_t exKey : { 1002938u, 1002939u, 1002940u, 1002941u, 1001369u, 164020u, 409u })
        {
            const auto* n = Bonds::Find(exKey);
            Check(n && Bonds::EvaluateCeremonyPool(*n, emptySt, trust60) == Bonds::CeremonyPoolStatus::None,
                  "v1.7.1: EvaluateCeremonyPool excludes Witch/Sylvia/Varis/Comrade");
        }

        // 6. Search language split: EN "Rosa" matches 1001779 Rosa, NOT PT-BR false positives
        {
            Bonds::BondFilter fEn;
            fEn.subTab = Bonds::BondSubTab::All;
            fEn.ptBr = false;
            fEn.query = "Rosa";
            const auto resEn = Bonds::QueryNpcs(fEn);
            bool sawRosa = false, sawFalsePos = false;
            for (const auto* n : resEn)
            {
                if (n->charKey == 1001779u) sawRosa = true;
                if (n->nameEn == "Mirella" || n->nameEn == "Patuno" || n->nameEn == "Pierre" ||
                    n->nameEn == "Tanya" || n->nameEn == "Tessie" || n->nameEn == "Theobald")
                    sawFalsePos = true;
            }
            Check(sawRosa && !sawFalsePos,
                  "v1.7.1: EN search 'Rosa' matches 1001779 Rosa without PT-BR item false positives");

            Bonds::BondFilter fPt;
            fPt.subTab = Bonds::BondSubTab::All;
            fPt.ptBr = true;
            fPt.query = "Rosa";
            const auto resPt = Bonds::QueryNpcs(fPt);
            Check(resPt.size() > resEn.size(),
                  "v1.7.1: PT-BR search 'Rosa' matches PT-BR items");
        }

        // 7. Unrecruited (recruitFilter==2) composes with Met (1) / Unmet (2) inside Workers
        {
            Bonds::SetStatus(439u, Bonds::kStatusMet);
            Bonds::SetStatus(440u, Bonds::kStatusRecruited);
            Bonds::BondFilter fWM;
            fWM.subTab = Bonds::BondSubTab::Workers;
            fWM.recruitFilter = 2;
            fWM.metFilter = 1;
            const auto wm = Bonds::QueryNpcs(fWM);
            bool saw439 = false, saw440 = false;
            for (const auto* n : wm)
            {
                if (n->charKey == 439u) saw439 = true;
                if (n->charKey == 440u) saw440 = true;
            }
            Check(saw439 && !saw440,
                  "v1.7.1: Unrecruited + Met inside Workers includes Met Lauren (439) and excludes Recruited Arlan (440)");

            Bonds::BondFilter fWU = fWM;
            fWU.metFilter = 2;
            const auto wu = Bonds::QueryNpcs(fWU);
            bool saw439u = false, saw440u = false;
            for (const auto* n : wu)
            {
                if (n->charKey == 439u) saw439u = true;
                if (n->charKey == 440u) saw440u = true;
            }
            Check(!saw439u && !saw440u && !wu.empty(),
                  "v1.7.1: Unrecruited + Unmet inside Workers excludes Met Lauren and Recruited Arlan");
            Bonds::ClearAll();
        }

        // 8. Greymane Ally grouping & non-exclusive category counts
        Check(Bonds::VisibleComradeCount(false, true) == 60,
              "v1.7.1: Comrades group contains 39 Comrades + 21 active Greymane allies = 60");

        // 9. Flashback/story-only inactive NPCs (401 Young Jian, 411 Jian, 1003988 Roy)
        {
            Bonds::BondUserState emptySt{};
            Bonds::BondLiveState trust60{};
            trust60.synced = true;
            trust60.liveKnown = true;
            trust60.hasLiveFriendly = true;
            trust60.liveFriendly = 60;
            for (uint32_t ck : { 401u, 411u, 1003988u })
            {
                const auto* n = Bonds::Find(ck);
                Check(n && n->roles == 288u &&
                      n->IsUnrecruitable() &&
                      !n->IsComradeOrGreymaneAlly() &&
                      n->IsOtherCategory() &&
                      !n->IsWorker() &&
                      Bonds::EvaluateCeremonyPool(*n, emptySt, trust60) == Bonds::CeremonyPoolStatus::None,
                      "v1.7.1: flashback/story-only inactive NPC (401/411/1003988) tagged unrecruitable in Other");
            }
            Check(Bonds::All().size() == 666u,
                  "v1.7.1: total bond catalog is 666 NPCs after 18 generic-title rows pruned");
            Bonds::BondFilter fVisAll;
            fVisAll.subTab = Bonds::BondSubTab::All;
            fVisAll.showCheatOnly = true;
            Check(Bonds::QueryNpcs(fVisAll).size() == 665u,
                  "v1.7.1: visible bond catalog is 665 NPCs with unrecruited 50901 Matthias hidden");

            // Retained vs pruned generic-title checks
            Check(Bonds::Find(1000332u) != nullptr && Bonds::Find(1002570u) != nullptr,
                  "v1.7.1: retained 1000332 Pailune Militiaman and 1002570 Varnian King");
            for (uint32_t pk : { 1000194u, 1001129u, 1003910u, 200010236u })
            {
                Check(Bonds::Find(pk) == nullptr,
                      "v1.7.1: pruned generic-title sample absent from catalog");
            }

            // Resolved region overrides & zero blank regions
            const auto* nForrex = Bonds::Find(6030u);
            const auto* nLudic  = Bonds::Find(1004469u);
            const auto* nKill   = Bonds::Find(1004473u);
            const auto* nLacey  = Bonds::Find(1003973u);
            Check(nForrex && nForrex->regionEn == "Delesyia" && nForrex->regionPtBr == "Delesyia",
                  "v1.7.1: 6030 Forrex resolves to Delesyia");
            Check(nLudic && nLudic->regionEn == "Xamaca Island" && nLudic->regionPtBr == "Ilha Xamaca",
                  "v1.7.1: 1004469 Ludic resolves to Xamaca Island / Ilha Xamaca");
            Check(nKill && nKill->regionEn == "Satyros Island" && nKill->regionPtBr == "Ilha dos Sátiros",
                  "v1.7.1: 1004473 Killiian resolves to Satyros Island / Ilha dos Sátiros");
            Check(nLacey && nLacey->regionEn == "Hernand" && nLacey->regionPtBr == "Hernand",
                  "v1.7.1: 1003973 Lacey resolves to Hernand");

            int blankRegionCount = 0;
            int unknownRegionCount = 0;
            bool badUnknownPtBr = false;
            for (const auto& npc : Bonds::All())
            {
                if (npc.regionEn.empty() || npc.regionPtBr.empty()) ++blankRegionCount;
                if (npc.regionEn == "Unknown")
                {
                    ++unknownRegionCount;
                    if (npc.regionPtBr != "Desconhecido") badUnknownPtBr = true;
                }
            }
            Check(blankRegionCount == 0 && unknownRegionCount == 25 && !badUnknownPtBr,
                  "v1.7.1: 0 blank region rows and 25 Unknown / Desconhecido fallback rows");
        }

        // 10. Phase B: itemgroupinfo expansion, Unique/Witch Auto-Sell protection, Bag x Trust matching, Skill/Rank search & filter
        {
            // 10a. All isGroup gifts resolve to non-empty ItemDb item keys
            std::unordered_set<uint32_t> distinctGroups;
            int unresolvedGroupExpand = 0;
            int invalidItemKeyInGroup = 0;
            size_t totalExpandedLinks = 0;
            for (const auto& npc : Bonds::All())
            {
                for (const auto& g : npc.gifts)
                {
                    if (!g.isGroup) continue;
                    if (!distinctGroups.insert(g.key).second) continue;
                    const auto keys = Bonds::ExpandGiftItemKeys(g);
                    if (keys.empty()) ++unresolvedGroupExpand;
                    totalExpandedLinks += keys.size();
                    for (uint32_t ik : keys)
                    {
                        if (!ItemDb::Find(ik)) ++invalidItemKeyInGroup;
                    }
                }
            }
            Check(distinctGroups.size() == 64u && unresolvedGroupExpand == 0 &&
                  invalidItemKeyInGroup == 0 && totalExpandedLinks == 2528u,
                  "v1.7.1 Phase B: all 64 itemgroupinfo gift groups expand cleanly to 2528 valid ItemDb keys");

            Bonds::BondGift directG{ false, 53u, 100 };
            const auto directExp = Bonds::ExpandGiftItemKeys(directG);
            Check(directExp.size() == 1u && directExp[0] == 53u,
                  "v1.7.1 Phase B: ExpandGiftItemKeys returns direct item key when isGroup==false");

            // 10b. Protection of all 15 unique (rewardKind==1) + 40 Witch pool (rewardKind==2, 8 dropsets / 4 Witches)
            Check(Bonds::ProtectedUniqueItemCount() == 15u && Bonds::ProtectedWitchItemCount() == 40u,
                  "v1.7.1 Phase B: protection index holds 15 unique and 40 Witch pool items");
            std::unordered_set<uint32_t> uniqueChars, witchChars, witchDropsets;
            bool allUniqueProtected = true;
            bool allWitchProtected  = true;
            for (const auto& rw : Bonds::AllRewards())
            {
                if (rw.rewardKind == Bonds::kRewardUniqueGuaranteed)
                {
                    uniqueChars.insert(rw.charKey);
                    bool def = false;
                    const bool ok = (Bonds::ProtectedBondGiftKind(rw.itemKey) == Bonds::ProtectedGiftKind::UniqueGuaranteed) &&
                                    Bonds::IsProtectedBondGift(rw.itemKey) &&
                                    Bonds::ShouldAutoSellProtectBondItem(rw.itemKey, &def) && !def &&
                                    ml::loot::guards::IsProtectedSpecialItem("material", false, rw.itemKey,
                                                                   Bonds::IsProtectedBondGift(rw.itemKey),
                                                                   Bonds::IsLoaded());
                    if (!ok) allUniqueProtected = false;
                }
                else if (rw.rewardKind == Bonds::kRewardWitchPool)
                {
                    witchChars.insert(rw.charKey);
                    witchDropsets.insert(rw.dropsetKey);
                    bool def = false;
                    const bool ok = (Bonds::ProtectedBondGiftKind(rw.itemKey) == Bonds::ProtectedGiftKind::WitchPool) &&
                                    Bonds::IsProtectedBondGift(rw.itemKey) &&
                                    Bonds::ShouldAutoSellProtectBondItem(rw.itemKey, &def) && !def &&
                                    ml::loot::guards::IsProtectedSpecialItem("abyss-gear", false, rw.itemKey,
                                                                   Bonds::IsProtectedBondGift(rw.itemKey),
                                                                   Bonds::IsLoaded());
                    if (!ok) allWitchProtected = false;
                }
            }
            Check(uniqueChars.size() == 15u && allUniqueProtected,
                  "v1.7.1 Phase B: all 15 unique 100% Bond rewards are protected in Auto-Sell");
            Check(witchChars.size() == 4u && witchDropsets.size() == 8u && allWitchProtected,
                  "v1.7.1 Phase B: all 40 Witch pool items across 8 dropsets / 4 Witches are protected in Auto-Sell");

            // Non-protected normal item vs boot-guard & preserved Phase A protections
            bool normalDef = true;
            Check(!Bonds::IsProtectedBondGift(50001u) &&
                  !Bonds::ShouldAutoSellProtectBondItem(50001u, &normalDef) && !normalDef &&
                  !ml::loot::guards::IsProtectedSpecialItem("arrow", false, 50001u, false, true),
                  "v1.7.1 Phase B: normal non-bond item (50001 Arrow) is not blocked when Bonds loaded");
            Check(ml::loot::guards::IsProtectedSpecialItem("arrow", false, 50001u, false, false),
                  "v1.7.1 Phase B: ml::loot::guards::IsProtectedSpecialItem conservatively protects when bondsCatalogReady==false");
            Check(ml::loot::guards::IsProtectedSpecialItem("material", false, 53u, false, true) &&
                  ml::loot::guards::IsProtectedSpecialItem("material", false, 1002155u, false, true) &&
                  ml::loot::guards::IsProtectedSpecialItem("kuku-currency", false, 999999u, false, true) &&
                  ml::loot::guards::IsProtectedSpecialItem("material", true, 999999u, false, true),
                  "v1.7.1 Phase B: #53, #1002155, kuku-currency, and key-item protections remain intact");

            // 10c. Inventory x Trust gain matching (direct + expanded isGroup + live Checklist bridge)
            const auto* pryce = Bonds::Find(408u); // item:53:+100, grp:17511:+20, grp:17054:+10, etc.
            Check(pryce != nullptr, "v1.7.1 Phase B: 408 Pryce found for Bag x Trust test");
            if (pryce)
            {
                size_t finePotCnt = 0, drinkCnt = 0;
                const uint32_t* finePots = Bonds::GiftGroupItemKeys(17511u, finePotCnt);
                const uint32_t* drinks   = Bonds::GiftGroupItemKeys(17054u, drinkCnt);
                Check(finePots && finePotCnt > 0 && drinks && drinkCnt > 0,
                      "v1.7.1 Phase B: group 17511 (Fine Flower Pots) and 17054 (Drinks) expand");
                if (finePots && finePotCnt > 0 && drinks && drinkCnt > 0)
                {
                    const uint32_t potKey   = finePots[0];
                    const uint32_t drinkKey = drinks[0];
                    std::vector<Bonds::BagItemQty> bag = {
                        { 50001u,   99, 99 }, // unrelated arrow
                        { drinkKey,  4,  4 }, // grp:17054 -> +10
                        { potKey,    2,  5 }, // grp:17511 -> +20
                        { 53u,       1,  1 }, // direct item:53 -> +100
                        { 1002155u,  0,  3 }, // storage-only (bagOnly==0) -> excluded
                    };
                    const auto matches = Bonds::FindBagGiftsForNpc(*pryce, bag);
                    Check(matches.size() == 3u &&
                          matches[0].itemKey == 53u && matches[0].points == 100 && !matches[0].fromGroup && matches[0].bagOnly == 1 &&
                          matches[1].itemKey == potKey && matches[1].points == 20 && matches[1].fromGroup && matches[1].bagOnly == 2 &&
                          matches[2].itemKey == drinkKey && matches[2].points == 10 && matches[2].fromGroup && matches[2].bagOnly == 4,
                          "v1.7.1 Phase B: FindBagGiftsForNpc ranks highest Trust first, expands isGroup, excludes storage-only");

                    const auto emptyMatches = Bonds::FindBagGiftsForNpc(*pryce, {});
                    Check(emptyMatches.empty(), "v1.7.1 Phase B: FindBagGiftsForNpc returns empty for empty bag");

                    // Live Checklist bridge check
                    const Item* potIt = ItemDb::Find(potKey);
                    if (potIt && potIt->row >= 0)
                    {
                        uint16_t rRow = static_cast<uint16_t>(potIt->row);
                        long long rQty = 3;
                        Checklist::ObserveInventoryCounts(&rRow, &rQty, 1);
                        Checklist::ObserveCarriedBagCounts(&rRow, &rQty, 1);
                        const auto liveMatches = Bonds::FindLiveBagGiftsForNpc(*pryce);
                        Check(!liveMatches.empty() && liveMatches[0].itemKey == potKey &&
                              liveMatches[0].points == 20 && liveMatches[0].bagOnly == 3,
                              "v1.7.1 Phase B: FindLiveBagGiftsForNpc resolves live carried bag group gift");
                        Checklist::ObserveInventoryCounts(nullptr, nullptr, 0);
                        Checklist::ObserveCarriedBagCounts(nullptr, nullptr, 0);
                    }
                }
            }

            // 10d. Skill/rank search (Roman + numeric, EN + PT-BR) and compact Rank filter hiding 0-count options
            {
                auto containsNpc = [](const std::vector<const Bonds::BondNpc*>& list, uint32_t ck) {
                    for (const auto* n : list) if (n && n->charKey == ck) return true;
                    return false;
                };
                Bonds::BondFilter f;
                f.subTab = Bonds::BondSubTab::Workers;
                f.showCheatOnly = true;

                f.ptBr = false; f.query = "Jewelcrafting III";
                Check(containsNpc(Bonds::QueryNpcs(f), 1001107u),
                      "v1.7.1 Phase B: EN search 'Jewelcrafting III' finds 1001107 Lola");
                f.ptBr = false; f.query = "Jewelcrafting 3";
                Check(containsNpc(Bonds::QueryNpcs(f), 1001107u),
                      "v1.7.1 Phase B: EN search 'Jewelcrafting 3' finds 1001107 Lola");
                f.ptBr = false; f.query = "Rank III";
                Check(containsNpc(Bonds::QueryNpcs(f), 1001107u),
                      "v1.7.1 Phase B: EN search 'Rank III' finds 1001107 Lola");
                f.ptBr = false; f.query = "Rank 3";
                Check(containsNpc(Bonds::QueryNpcs(f), 1001107u),
                      "v1.7.1 Phase B: EN search 'Rank 3' finds 1001107 Lola");

                f.ptBr = true; f.query = "Confecção de Joias III";
                Check(containsNpc(Bonds::QueryNpcs(f), 1001107u),
                      "v1.7.1 Phase B: PT-BR search 'Confecção de Joias III' finds 1001107 Lola");
                f.ptBr = true; f.query = "Confecção de Joias 3";
                Check(containsNpc(Bonds::QueryNpcs(f), 1001107u),
                      "v1.7.1 Phase B: PT-BR search 'Confecção de Joias 3' finds 1001107 Lola");
                f.ptBr = true; f.query = "Nivel 3";
                Check(containsNpc(Bonds::QueryNpcs(f), 1001107u),
                      "v1.7.1 Phase B: PT-BR search 'Nivel 3' finds 1001107 Lola");

                // Rank filter + zero-count hiding
                Bonds::BondFilter fTier;
                fTier.subTab = Bonds::BondSubTab::Workers;
                fTier.showCheatOnly = true;
                const auto workerTiers = Bonds::AvailableSkillTiers(fTier);
                bool anyZeroTier = false;
                for (const auto& kv : workerTiers)
                    if (kv.second <= 0) anyZeroTier = true;
                Check(!workerTiers.empty() && !anyZeroTier,
                      "v1.7.1 Phase B: AvailableSkillTiers hides 0-count options in Workers");

                fTier.skillTierFilter = 3;
                const auto rank3Workers = Bonds::QueryNpcs(fTier);
                bool allHaveTier3 = !rank3Workers.empty();
                for (const auto* n : rank3Workers)
                {
                    bool has3 = false;
                    for (uint32_t sk : n->skillKeys)
                        if (const auto* s = Bonds::FindSkill(sk); s && s->tier == 3) { has3 = true; break; }
                    if (!has3) { allHaveTier3 = false; break; }
                }
                Check(allHaveTier3 && containsNpc(rank3Workers, 1001107u),
                      "v1.7.1 Phase B: skillTierFilter==3 returns only Rank III workers including Lola");

                Bonds::BondFilter fOther;
                fOther.subTab = Bonds::BondSubTab::Other;
                fOther.showCheatOnly = true;
                const auto otherTiers = Bonds::AvailableSkillTiers(fOther);
                bool anyZeroOther = false;
                for (const auto& kv : otherTiers)
                    if (kv.second <= 0) anyZeroOther = true;
                Check(otherTiers.empty() && !anyZeroOther,
                      "v1.7.1 Phase B: AvailableSkillTiers returns empty (hides all) for Other category with 0 skill NPCs");
            }
        }
    }

    // CategoryOf tightening, stat-boost/heal ordering, and Bestiary itemsources prefix sanity
    {
        auto checkCat = [&](uint32_t key, ChecklistCat wantCat, int wantSub, const char* msg) {
            const Item* it = ItemDb::Find(key);
            Check(it != nullptr &&
                  Checklist::CategoryOf(*it) == wantCat &&
                  (wantSub < 0 || Checklist::SubCategoryOf(*it) == wantSub),
                  msg);
        };

        // Former Ships false positives & tightened rules
        checkCat(29506u,   ChecklistCat::Materials,  2, "CategoryOf: Food_Sailfish -> Materials/Fish & Insects");
        checkCat(1005451u, ChecklistCat::Materials,  2, "CategoryOf: Food_Red_Sailfish -> Materials/Fish & Insects");
        checkCat(1006544u, ChecklistCat::Lore,       2, "CategoryOf: Quest_WantedPaper_PirateShip_0001 -> Lore/Letters & Notes");
        checkCat(1004295u, ChecklistCat::Lore,       1, "CategoryOf: GoldLeaf Membership Pledge -> Lore/Books");
        checkCat(1002327u, ChecklistCat::Keys,       1, "CategoryOf: Visione_Chip_Shipwreck -> Keys/Tokens & Keepsakes");
        checkCat(1002315u, ChecklistCat::Keys,       1, "CategoryOf: Visione_Chip_WagonOnATree -> Keys/Tokens & Keepsakes");
        checkCat(1001725u, ChecklistCat::Materials,  3, "CategoryOf: Trade_Cheese_PackedInVehicle -> Materials/Trade & Trophies");
        checkCat(1005097u, ChecklistCat::Materials,  3, "CategoryOf: Trade_ModelShip_PackedInVehicle -> Materials/Trade & Trophies");
        checkCat(1511015u, ChecklistCat::MountsPets, 2, "CategoryOf: Wagon_HorseArmor_Armor -> MountsPets/Equipment");
        checkCat(1005665u, ChecklistCat::Housing,    1, "CategoryOf: Item_in_dpw_shiphandle_0001 -> Housing/Decorations");
        checkCat(1002256u, ChecklistCat::Housing,    1, "CategoryOf: gimmick_tool_kinetic_boat_0001 -> Housing/Decorations");
        checkCat(1005324u, ChecklistCat::Housing,    0, "CategoryOf: gimmick_cart_woodencarriage_01 -> Housing/Furniture");
        checkCat(1006287u, ChecklistCat::Housing,    0, "CategoryOf: Item_gimmick_carriagehouse_0001_housing -> Housing/Furniture");
        checkCat(1006212u, ChecklistCat::Lore,       0, "CategoryOf: Recipe_Item_Item_in_dpw_shiphandle_0001 -> Lore/Recipes");
        checkCat(1006895u, ChecklistCat::Keys,       2, "CategoryOf: Essence_Riding_Big_Player_ship_PanokSeon_I -> Keys/Treasures");

        // heal > 0 and stat-boost out of Cooking
        checkCat(1006533u, ChecklistCat::Materials,  2, "CategoryOf: Item_Rare_Collect_GiantStarfish -> Materials/Fish & Insects");
        checkCat(19994u,   ChecklistCat::Materials,  3, "CategoryOf: Abyss_InfiniteStat_Sp3 -> Materials (not Cooking)");
        checkCat(1000000u, ChecklistCat::Materials,  3, "CategoryOf: Immediate_SubLevel_Hp -> Materials (not Cooking)");

        // Genuine Ships, Gear backpacks, Housing mecha packs, and Cooking food preserved
        checkCat(1005567u, ChecklistCat::Ships,      0, "CategoryOf: WarRobot_Backpack_04 -> Ships");
        checkCat(1000692u, ChecklistCat::Ships,      1, "CategoryOf: CannonBall -> Ships/Wagons & Cannons");
        checkCat(1000063u, ChecklistCat::Ships,      1, "CategoryOf: MultiCannonBall -> Ships/Wagons & Cannons");
        checkCat(1005479u, ChecklistCat::Gear,       3, "CategoryOf: Diving_BackPack_02 -> Gear/Accessories");
        checkCat(1003635u, ChecklistCat::Housing,    0, "CategoryOf: marni_machinetank_backpack_01 -> Housing (not Cooking)");
        checkCat(1002495u, ChecklistCat::Cooking,    0, "CategoryOf: Item_BackPackChocolate -> Cooking/Dishes");
        checkCat(1000084u, ChecklistCat::Materials, -1, "CategoryOf: Item_Set_A_RestArea -> Materials (not Cooking)");
        checkCat(1002341u, ChecklistCat::Materials, -1, "CategoryOf: Item_Set_A_Enhance_RestArea -> Materials (not Cooking)");
        checkCat(1005700u, ChecklistCat::Cooking,    0, "CategoryOf: Abalone Porridge -> Cooking/Dishes");
        checkCat(1007005u, ChecklistCat::Cooking,    3, "CategoryOf: Alquimia: Elixir -> Cooking/Cooking Recipes");

        // Bestiary itemsources.tsv prefixes match English ("Drop: ", "Steal: ") and never stale PT-BR
        int dropHits = 0, stealHits = 0, stalePtHits = 0;
        for (const auto& entry : Checklist::Catalog())
        {
            if (!entry.item) continue;
            const std::string& src = Checklist::SourcesOf(entry.item->key);
            if (src.find("Drop: ") != std::string::npos) ++dropHits;
            if (src.find("Steal: ") != std::string::npos) ++stealHits;
            if (src.find("Dropa de: ") != std::string::npos ||
                src.find("Furtar: ") != std::string::npos ||
                src.find("Esfolar: ") != std::string::npos)
                ++stalePtHits;
        }
        Check(dropHits >= 1000, "Bestiary: itemsources.tsv has >= 1000 'Drop: ' entries");
        Check(stealHits >= 50,  "Bestiary: itemsources.tsv has >= 50 'Steal: ' entries");
        Check(stalePtHits == 0, "Bestiary: itemsources.tsv has 0 stale PT-BR drop/steal/skin prefixes");
    }

    // Auto-Sell Block A guards, cooldown, KeepOneCopy, tool & furniture rules
    {
        using namespace ml::loot::guards;

        // Defaults & INI flag
        const Config defCfg{};
        Check(defCfg.autoSellKeepOneCopy, "AutoSell: autoSellKeepOneCopy defaults to true");
        Check(defCfg.autoSellTypes.find("tool") == std::string::npos,
              "AutoSell: default autoSellTypes does not include tool");

        // Special protected items (kuku-currency, key-item tag, and explicit #53 / #1002155 IDs)
        Check(ml::loot::guards::IsProtectedSpecialItem("kuku-currency", false),
              "AutoSell: kuku-currency is explicitly protected");
        Check(ml::loot::guards::IsProtectedSpecialItem("misc", true),
              "AutoSell: key-item tag is explicitly protected");
        Check(!ml::loot::guards::IsProtectedSpecialItem("weapon", false),
              "AutoSell: normal weapon is not special-protected");
        Check(ml::loot::guards::IsProtectedSpecialItem("", false, 53u),
              "AutoSell: Gold Bar (#53) is explicitly protected even without helper tags");
        Check(ml::loot::guards::IsProtectedSpecialItem("misc", false, 53u),
              "AutoSell: Gold Bar (#53) is explicitly protected under arbitrary class");
        Check(ml::loot::guards::IsProtectedSpecialItem("", false, 1002155u),
              "AutoSell: Mysterious Gift (#1002155) is explicitly protected even without helper tags");
        Check(ml::loot::guards::IsProtectedSpecialItem("treasure", false, 1002155u),
              "AutoSell: Mysterious Gift (#1002155) is explicitly protected under treasure class");
        Check(!ml::loot::guards::IsProtectedSpecialItem("treasure", false, 999999u),
              "AutoSell: ordinary treasure key is not special-protected");

        // Locked slot never sold and counts as preserved copy
        {
            AutoSellDecisionInput locked{};
            locked.isLocked = true;
            locked.isKeepOneTarget = true;
            locked.isDupCandidate = true;
            locked.autoSellKeepOne = true;
            locked.autoSellDup = true;
            locked.typeTierHit = true;
            const AutoSellDecision d = EvaluateAutoSellSlot(locked);
            Check(!d.sell && d.countPreserved,
                  "AutoSell: locked gear slot is never sold and counts as preserved");
        }
        // Locked copy enables selling unlocked copy #2 while preserving locked copy
        {
            AutoSellDecisionInput unlockedWithLocked{};
            unlockedWithLocked.isLocked = false;
            unlockedWithLocked.isKeepOneTarget = true;
            unlockedWithLocked.isDupCandidate = true;
            unlockedWithLocked.autoSellKeepOne = true;
            unlockedWithLocked.autoSellDup = true;
            unlockedWithLocked.preservedCopies = 1; // from locked pre-pass
            const AutoSellDecision d = EvaluateAutoSellSlot(unlockedWithLocked);
            Check(d.sell && std::strcmp(d.why, "duplicate") == 0,
                  "AutoSell: unlocked copy sells as duplicate when a locked copy is preserved");
        }
        // Without locked copy, KeepOneCopy blocks selling copy #1 even on type/tier hit
        {
            AutoSellDecisionInput firstCopy{};
            firstCopy.isKeepOneTarget = true;
            firstCopy.isDupCandidate = true;
            firstCopy.autoSellKeepOne = true;
            firstCopy.typeTierHit = true;
            firstCopy.preservedCopies = 0;
            const AutoSellDecision d1 = EvaluateAutoSellSlot(firstCopy);
            Check(!d1.sell && d1.countPreserved,
                  "AutoSell: KeepOneCopy protects first unlocked copy from type/tier hits");

            firstCopy.preservedCopies = 1;
            const AutoSellDecision d2 = EvaluateAutoSellSlot(firstCopy);
            Check(d2.sell,
                  "AutoSell: KeepOneCopy allows selling second copy once first is preserved");
        }
        // KeepOneCopy off allows selling copy #1 and does not falsely mark it preserved
        {
            AutoSellDecisionInput noKeep{};
            noKeep.isKeepOneTarget = true;
            noKeep.isDupCandidate = true;
            noKeep.autoSellKeepOne = false;
            noKeep.typeTierHit = true;
            noKeep.preservedCopies = 0;
            const AutoSellDecision d = EvaluateAutoSellSlot(noKeep);
            Check(d.sell && !d.countPreserved,
                  "AutoSell: KeepOneCopy=false sells copy #1 without counting it as preserved");
        }

        // Unstackable tool protection (and Rules::IsUnstackableGear remains unchanged)
        Check(IsAutoSellKeepOneTarget(false, "tool", false),
              "AutoSell: unstackable tool is a KeepOneCopy target");
        Check(!IsAutoSellKeepOneTarget(false, "tool", true),
              "AutoSell: stackable tool is not a KeepOneCopy target");
        Check(!IsAutoSellDuplicateCandidate(false, "tool", false),
              "AutoSell: tool does not enter automatic dupHit");
        Check(!IsAutoSellDuplicateCandidate(true, "weapon", false, true),
              "AutoSell: tool-tagged weapon (e.g. Magic Scythe) does not enter automatic dupHit");
        Check(IsAutoSellDuplicateCandidate(true, "weapon", false, false),
              "AutoSell: ordinary unstackable weapon remains eligible for automatic dupHit");
        Check(IsAutoSellDuplicateCandidate(true, "weapon", false),
              "AutoSell: 3-arg IsAutoSellDuplicateCandidate defaults hasToolTag=false");
        if (const Item* scythe = ItemDb::Find(1001196))
        {
            Check(scythe->klass == "weapon" && scythe->HasTag("tool"),
                  "AutoSell: 1001196 Magic Scythe is weapon with tool tag");
            Check(!IsAutoSellDuplicateCandidate(
                      Rules::IsUnstackableGear(*scythe), scythe->klass,
                      scythe->HasTag("stackable"), scythe->HasTag("tool")),
                  "AutoSell: 1001196 Magic Scythe is excluded from automatic dupHit");
        }
        else
        {
            Check(false, "AutoSell: 1001196 Magic Scythe exists in ItemDb");
        }
        {
            Item toolItem{};
            toolItem.klass = "tool";
            Check(!Rules::IsUnstackableGear(toolItem),
                  "AutoSell: Rules::IsUnstackableGear stays unchanged for tool");
            AutoSellDecisionInput toolIn{};
            toolIn.isKeepOneTarget = IsAutoSellKeepOneTarget(false, "tool", false);
            toolIn.isDupCandidate  = IsAutoSellDuplicateCandidate(false, "tool", false);
            toolIn.autoSellKeepOne = true;
            toolIn.autoSellDup     = true;
            toolIn.typeTierHit     = true;
            const AutoSellDecision dt = EvaluateAutoSellSlot(toolIn);
            Check(!dt.sell && dt.countPreserved,
                  "AutoSell: first unstackable tool copy is preserved by KeepOneCopy");
        }

        // Furniture excluded from dupHit, allowed only via explicit category
        Check(!IsAutoSellDuplicateCandidate(true, "furniture", false),
              "AutoSell: furniture is blocked from automatic dupHit");
        {
            AutoSellDecisionInput furnDup{};
            furnDup.isKeepOneTarget = false;
            furnDup.isDupCandidate  = IsAutoSellDuplicateCandidate(false, "furniture", false);
            furnDup.autoSellDup     = true;
            furnDup.typeTierHit     = false;
            furnDup.preservedCopies = 1;
            const AutoSellDecision df = EvaluateAutoSellSlot(furnDup);
            Check(!df.sell,
                  "AutoSell: furniture never sells automatically as duplicate");

            furnDup.typeTierHit = true;
            const AutoSellDecision dfExplicit = EvaluateAutoSellSlot(furnDup);
            Check(dfExplicit.sell && std::strcmp(dfExplicit.why, "type/tier") == 0,
                  "AutoSell: furniture sells only when explicitly selected by category");
        }

        // Per-iid sell failure cooldown (1 miss -> 120s, ignores iid==0, store-closed constant)
        {
            Check(kSellErrStoreClosed == 0xB917AEF6u,
                  "AutoSell: kSellErrStoreClosed matches 0xB917AEF6");
            Check(kSellErrMerchantRefused == 0xC6D6D00Au && SellErrorName(kSellErrMerchantRefused) != nullptr,
                  "AutoSell: kSellErrMerchantRefused has a readable error name");
            Check(SellErrorName(kSellErrStoreClosed) != nullptr && SellErrorName(0xDEADBEEFu) == nullptr,
                  "AutoSell: SellErrorName maps known errors and returns null for unknown");
            EidRefusalCooldown sellCd;
            Check(!sellCd.RecordMiss(0u, 1000, 1) && !sellCd.IsCoolingDown(0u, 1000),
                  "AutoSell: iid==0 is ignored by EidRefusalCooldown");
            Check(sellCd.RecordMiss(0x5001u, 1000, 1) && sellCd.IsCoolingDown(0x5001u, 1000),
                  "AutoSell: 1 failed sell immediately cools down that iid");
            Check(!sellCd.IsCoolingDown(0x5002u, 1000),
                  "AutoSell: failing one iid does not cool down other slots/iids");
            Check(sellCd.IsCoolingDown(0x5001u, 1000 + kEidRefusalCooldownMs - 1),
                  "AutoSell: sell iid cooldown stays active for 120s");
            Check(!sellCd.IsCoolingDown(0x5001u, 1000 + kEidRefusalCooldownMs),
                  "AutoSell: sell iid cooldown expires after 120s");
            // Bound at 512 entries
            EidRefusalCooldown boundedCd;
            for (uint32_t k = 1; k <= static_cast<uint32_t>(kEidRefusalMaxEntries) + 10u; ++k)
                boundedCd.RecordMiss(k, 5000, 1);
            Check(boundedCd.entries.size() == kEidRefusalMaxEntries,
                  "AutoSell: sell EidRefusalCooldown is bounded at 512 entries");
        }

        // INI persistence for AutoSellKeepOneCopy
        {
            const std::wstring ini = Settings::Path();
            const bool wrote = WriteText(ini, "[CrimsonQoL]\r\nConfigVersion=9\r\nAutoSellKeepOneCopy=0\r\nAutoSellDuplicates=1\r\n");
            Check(wrote, "AutoSell: test ini with AutoSellKeepOneCopy=0 written");
            Settings::Load();
            Check(!Settings::Snapshot().autoSellKeepOneCopy && Settings::Snapshot().autoSellDuplicates,
                  "AutoSell: AutoSellKeepOneCopy=0 and AutoSellDuplicates=1 load independently");
            DeleteFileW(ini.c_str());
        }

        // Auto-Sell Block B: packet layout validation, multi-stack Keep N/stack, mode 2, trigger state, scansPerSec restore
        {
            // Defaults
            Check(!defCfg.autoSellKeepOneStack && defCfg.autoSellKeepCount == 0,
                  "AutoSell B: autoSellKeepOneStack defaults false and autoSellKeepCount defaults 0");

            // SellItemReq header/layout validation
            uint32_t entryCount = 0;
            Check(ValidateSellReqLayout(30, 25, entryCount) && entryCount == 1,
                  "AutoSell B: single-item SellItemReq (30/25) validates with count 1");
            Check(ValidateSellReqLayout(44, 39, entryCount) && entryCount == 2,
                  "AutoSell B: multi-item SellItemReq (44/39) validates with count 2");
            Check(!ValidateSellReqLayout(29, 24, entryCount) &&
                  !ValidateSellReqLayout(30, 24, entryCount) &&
                  !ValidateSellReqLayout(16, 11, entryCount) &&
                  !ValidateSellReqLayout(31, 26, entryCount),
                  "AutoSell B: malformed or zero-entry SellItemReq layouts are rejected");

            // ComputeEffectiveKeepCount
            Check(ComputeEffectiveKeepCount(0, false, 10) == 0 &&
                  ComputeEffectiveKeepCount(5, false, 10) == 5 &&
                  ComputeEffectiveKeepCount(0, true, 10) == 10 &&
                  ComputeEffectiveKeepCount(5, true, 10) == 10 &&
                  ComputeEffectiveKeepCount(15, true, 10) == 15,
                  "AutoSell B: ComputeEffectiveKeepCount takes max(keepCount, maxStack if keepOneStack)");

            // Multi-stack aggregation: 6 stacks of 10 with Keep 10 -> keeps 10, sells 50
            {
                const int64_t stacks[6] = { 10, 10, 10, 10, 10, 10 };
                int64_t preserved = 0;
                int64_t totalSold = 0;
                for (int i = 0; i < 6; ++i)
                {
                    AutoSellDecisionInput in{};
                    in.typeTierHit = true;
                    in.entryCount = stacks[i];
                    in.keepMinCount = 10;
                    in.preservedCount = preserved;
                    const AutoSellDecision d = EvaluateAutoSellSlot(in);
                    preserved += d.preservedDelta;
                    if (d.sell) totalSold += d.sellQty;
                }
                Check(preserved == 10 && totalSold == 50,
                      "AutoSell B: 6x10 with Keep 10 preserves 10 and sells 50");
            }

            // Multi-stack aggregation with 1 locked stack: locked satisfies Keep 10, other 5 sell all (50)
            {
                const int64_t stacks[6] = { 10, 10, 10, 10, 10, 10 };
                const bool locked[6] = { false, false, true, false, false, false };
                int64_t preserved = 0;
                int64_t totalSold = 0;
                for (int i = 0; i < 6; ++i)
                {
                    if (locked[i]) preserved += stacks[i];
                }
                for (int i = 0; i < 6; ++i)
                {
                    if (locked[i]) continue;
                    AutoSellDecisionInput in{};
                    in.typeTierHit = true;
                    in.entryCount = stacks[i];
                    in.keepMinCount = 10;
                    in.preservedCount = preserved;
                    const AutoSellDecision d = EvaluateAutoSellSlot(in);
                    preserved += d.preservedDelta;
                    if (d.sell) totalSold += d.sellQty;
                }
                Check(preserved == 10 && totalSold == 50,
                      "AutoSell B: 6x10 with Keep 10 and 1 locked stack sells all 5 unlocked stacks (50)");
            }

            // Partial stack sell: 2 stacks of 10 with Keep 15 -> keeps 15, sells 5
            {
                int64_t preserved = 0;
                int64_t totalSold = 0;
                AutoSellDecisionInput in{};
                in.typeTierHit = true;
                in.entryCount = 10;
                in.keepMinCount = 15;
                in.preservedCount = preserved;
                const AutoSellDecision d1 = EvaluateAutoSellSlot(in);
                preserved += d1.preservedDelta;
                if (d1.sell) totalSold += d1.sellQty;

                in.preservedCount = preserved;
                const AutoSellDecision d2 = EvaluateAutoSellSlot(in);
                preserved += d2.preservedDelta;
                if (d2.sell) totalSold += d2.sellQty;
                Check(!d1.sell && d2.sell && d2.sellQty == 5 && preserved == 15 && totalSold == 5,
                      "AutoSell B: 2x10 with Keep 15 preserves 15 and partially sells 5");
            }

            // Interaction KeepOneCopy + KeepCount: numeric floor (e.g. 99) does not apply to unstackable gear/tools;
            // only autoSellKeepOne governs them (1 copy when on, 0 when off).
            {
                Check(IsAutoSellKeepOneTarget(false, "misc", false, true),
                      "AutoSell B: hasToolTag=true makes unstackable item a KeepOneTarget");
                Check(!IsAutoSellKeepOneTarget(false, "misc", true, true),
                      "AutoSell B: stackable item with hasToolTag=true is not a KeepOneTarget");

                AutoSellDecisionInput in{};
                in.isKeepOneTarget = true;
                in.autoSellKeepOne = true;
                in.typeTierHit = true;
                in.entryCount = 1;
                in.keepMinCount = 99;
                in.preservedCount = 0;
                in.preservedCopies = 0;
                const AutoSellDecision d1 = EvaluateAutoSellSlot(in);
                in.preservedCount = 1; in.preservedCopies = 1;
                const AutoSellDecision d2 = EvaluateAutoSellSlot(in);
                Check(!d1.sell && d2.sell && d2.sellQty == 1,
                      "AutoSell B: KeepOneCopy=true + KeepCount=99 on unstackable gear preserves 1 copy and sells #2");

                AutoSellDecisionInput inOff{};
                inOff.isKeepOneTarget = true;
                inOff.autoSellKeepOne = false;
                inOff.typeTierHit = true;
                inOff.entryCount = 1;
                inOff.keepMinCount = 99;
                const AutoSellDecision dOff = EvaluateAutoSellSlot(inOff);
                Check(dOff.sell && dOff.sellQty == 1,
                      "AutoSell B: KeepOneCopy=false + KeepCount=99 on unstackable gear preserves 0 copies");

                AutoSellDecisionInput inLow{};
                inLow.isKeepOneTarget = true;
                inLow.autoSellKeepOne = true;
                inLow.typeTierHit = true;
                inLow.entryCount = 1;
                inLow.keepMinCount = 0;
                const AutoSellDecision dl = EvaluateAutoSellSlot(inLow);
                Check(!dl.sell && dl.countPreserved,
                      "AutoSell B: KeepOneCopy=true + KeepCount=0 still preserves 1 copy");
            }

            // Mode 2 sells only copies of manualSellKey (ignores autoSellTypes/MaxTier/dup)
            {
                AutoSellDecisionInput other{};
                other.mode2ManualOnly = true;
                other.manualSellMatch = false;
                other.typeTierHit = true;
                other.isDupCandidate = true;
                other.autoSellDup = true;
                other.preservedCopies = 2;
                Check(!EvaluateAutoSellSlot(other).sell,
                      "AutoSell B: mode 2 never sells non-matching item even if type/tier/dup hit");

                AutoSellDecisionInput same{};
                same.mode2ManualOnly = true;
                same.manualSellMatch = true;
                same.typeTierHit = false;
                same.entryCount = 10;
                same.keepMinCount = 10;
                same.preservedCount = 0;
                const AutoSellDecision dKeep = EvaluateAutoSellSlot(same);
                same.preservedCount = 10;
                const AutoSellDecision dSell = EvaluateAutoSellSlot(same);
                Check(!dKeep.sell && dSell.sell && dSell.sellQty == 10 && std::strcmp(dSell.why, "manual-match") == 0,
                      "AutoSell B: mode 2 sells matching copies ignoring autoSellTypes/MaxTier while honoring Keep N");

                AutoSellDecisionInput sameLocked = same;
                sameLocked.isLocked = true;
                Check(!EvaluateAutoSellSlot(sameLocked).sell,
                      "AutoSell B: mode 2 still refuses locked matching slot");

                // manualSellKey == 0 behaves as non-matching (no generic sweep)
                AutoSellDecisionInput zeroKey = other;
                zeroKey.manualSellMatch = false;
                Check(!EvaluateAutoSellSlot(zeroKey).sell,
                      "AutoSell B: mode 2 with manualSellKey==0 sells nothing");
            }

            // Trigger expiration (>25s), settle delay (<400ms), and NPC switch reset
            {
                AutoSellTriggerState st{};
                Check(EvaluateAutoSellTrigger(st, 1000, 0xB001, 1300) == AutoSellTriggerAction::WaitSettle,
                      "AutoSell B: trigger waits during 400ms settle window");
                Check(EvaluateAutoSellTrigger(st, 1000, 0xB001, 1500) == AutoSellTriggerAction::ResetAndReady,
                      "AutoSell B: trigger resets and activates after settle window");
                Check(EvaluateAutoSellTrigger(st, 1000, 0xB001, 1600) == AutoSellTriggerAction::Ready,
                      "AutoSell B: same trigger/npc stays Ready");
                Check(EvaluateAutoSellTrigger(st, 1000, 0xB002, 1700) == AutoSellTriggerAction::ResetAndReady &&
                      st.soldNpc == 0xB002,
                      "AutoSell B: switching npcEid resets trigger state even if triggerAt is unchanged");
                Check(EvaluateAutoSellTrigger(st, 2000, 0xB002, 2000 + kAutoSellExpireMs + 1) == AutoSellTriggerAction::Expired,
                      "AutoSell B: trigger older than 25000ms reports Expired");
                Check(EvaluateAutoSellTrigger(st, 3001, 0xB003, 3000) == AutoSellTriggerAction::WaitSettle,
                      "AutoSell B: triggerAt 1ms ahead of now waits instead of underflowing to Expired");
            }

            // INI persistence for AutoSellKeepOneStack and AutoSellKeepCount
            {
                const std::wstring ini = Settings::Path();
                const bool wrote = WriteText(ini, "[CrimsonQoL]\r\nConfigVersion=9\r\nAutoSellKeepOneStack=1\r\nAutoSellKeepCount=15\r\n");
                Check(wrote, "AutoSell B: test ini with KeepOneStack/KeepCount written");
                Settings::Load();
                const Config loaded = Settings::Snapshot();
                Check(loaded.autoSellKeepOneStack && loaded.autoSellKeepCount == 15,
                      "AutoSell B: AutoSellKeepOneStack=1 and AutoSellKeepCount=15 load cleanly");
                DeleteFileW(ini.c_str());
            }

            // Mode 3 (rules after 1 manual sale) + Mode 2 KeepOneCopy interaction + AutoSellMode=3 INI persistence
            {
                // Mode 3 sells other items (key != manualSell.key) matching type/tier or duplicates
                AutoSellDecisionInput m3Type{};
                m3Type.mode2ManualOnly = false;
                m3Type.manualSellMatch = false;
                m3Type.typeTierHit = true;
                m3Type.entryCount = 20;
                m3Type.keepMinCount = ComputeEffectiveKeepCount(5, true, 12); // max(5, 12) = 12
                m3Type.preservedCount = 0;
                const AutoSellDecision dType = EvaluateAutoSellSlot(m3Type);
                Check(dType.sell && dType.sellQty == 8 && dType.preservedDelta == 12 &&
                      std::strcmp(dType.why, "type/tier") == 0,
                      "AutoSell Mode 3: sells non-manual item by type/tier while honoring KeepOneStack/KeepCount");

                AutoSellDecisionInput m3Dup{};
                m3Dup.mode2ManualOnly = false;
                m3Dup.manualSellMatch = false;
                m3Dup.isKeepOneTarget = true;
                m3Dup.isDupCandidate = true;
                m3Dup.autoSellKeepOne = true;
                m3Dup.autoSellDup = true;
                m3Dup.preservedCopies = 0;
                const AutoSellDecision dDup1 = EvaluateAutoSellSlot(m3Dup);
                m3Dup.preservedCopies = 1;
                const AutoSellDecision dDup2 = EvaluateAutoSellSlot(m3Dup);
                Check(!dDup1.sell && dDup1.countPreserved && dDup2.sell &&
                      std::strcmp(dDup2.why, "duplicate") == 0,
                      "AutoSell Mode 3: sells duplicate gear after preserving 1 copy via KeepOneCopy");

                AutoSellDecisionInput m3Locked = m3Type;
                m3Locked.isLocked = true;
                Check(!EvaluateAutoSellSlot(m3Locked).sell,
                      "AutoSell Mode 3: respects IsSlotLocked");

                AutoSellDecisionInput m3Prot = m3Type;
                m3Prot.isProtected = true;
                Check(!EvaluateAutoSellSlot(m3Prot).sell,
                      "AutoSell Mode 3: respects NeverDestroy / protected items");

                // Mode 3 trigger: does not fire without manual sale (triggerAt == 0);
                // fires on valid manual sale even when manualSell.key == 0 (multi-item sale)
                AutoSellTriggerState m3St{};
                Check(EvaluateAutoSellTrigger(m3St, 0, 0xC001, 5000) == AutoSellTriggerAction::Ignore,
                      "AutoSell Mode 3: does not trigger without manual sale");
                Check(EvaluateAutoSellTrigger(m3St, 5000, 0xC001, 5500) == AutoSellTriggerAction::ResetAndReady,
                      "AutoSell Mode 3: triggers after valid manual sale even with manualSellKey==0");

                // Mode 2 KeepOneCopy interaction: preserves 1 copy when KeepOneCopy==1, sells when KeepOneCopy==0
                AutoSellDecisionInput m2Keep{};
                m2Keep.mode2ManualOnly = true;
                m2Keep.manualSellMatch = true;
                m2Keep.isKeepOneTarget = true;
                m2Keep.autoSellKeepOne = true;
                m2Keep.typeTierHit = false;
                m2Keep.preservedCopies = 0;
                const AutoSellDecision dm2Keep = EvaluateAutoSellSlot(m2Keep);
                Check(!dm2Keep.sell && dm2Keep.countPreserved,
                      "AutoSell Mode 2: KeepOneCopy=true preserves 1 remaining copy of manually sold gear/tool");

                AutoSellDecisionInput m2NoKeep = m2Keep;
                m2NoKeep.autoSellKeepOne = false;
                const AutoSellDecision dm2Sell = EvaluateAutoSellSlot(m2NoKeep);
                Check(dm2Sell.sell && dm2Sell.sellQty == 1 && std::strcmp(dm2Sell.why, "manual-match") == 0,
                      "AutoSell Mode 2: KeepOneCopy=false sells remaining copy of manually sold gear/tool");

                // INI persistence for AutoSellMode=3
                const std::wstring ini = Settings::Path();
                const bool wrote = WriteText(ini, "[CrimsonQoL]\r\nConfigVersion=9\r\nAutoSellMode=3\r\n");
                Check(wrote, "AutoSell Mode 3: test ini with AutoSellMode=3 written");
                Settings::Load();
                const Config loaded = Settings::Snapshot();
                Check(loaded.autoSellMode == 3,
                      "AutoSell Mode 3: AutoSellMode=3 loads cleanly from INI");
                DeleteFileW(ini.c_str());
            }

            // scansPerSec restore in Safe/Balanced and RestoreLootPresetSnapshot after FastFarm
            {
                Config pc{};
                pc.scansPerSec = 5;
                LootPresetSnapshot snap{};
                (void)Settings::ToggleLootPreset(pc, snap, LootPreset::FastFarm);
                Check(pc.scansPerSec == 10 && snap.scansPerSec == 5,
                      "AutoSell B: FastFarm sets scansPerSec=10 and snapshots previous scansPerSec=5");
                Settings::ApplyLootPresetToConfig(pc, LootPreset::Safe);
                Check(pc.scansPerSec == 5,
                      "AutoSell B: Safe preset restores scansPerSec to 5");
                pc.scansPerSec = 10;
                Settings::ApplyLootPresetToConfig(pc, LootPreset::Balanced);
                Check(pc.scansPerSec == 5,
                      "AutoSell B: Balanced preset restores scansPerSec to 5");
                pc.scansPerSec = 10;
                Settings::RestoreLootPresetSnapshot(pc, snap);
                Check(pc.scansPerSec == 5 && !snap.valid,
                      "AutoSell B: RestoreLootPresetSnapshot restores scansPerSec after FastFarm");
            }

            // Missing nearby / SpatialIndex exclusions: housing-only & use-immediately documents
            {
                ItemDb::Load();
                const Item* book = ItemDb::Find(1003941);
                const Item* bed = ItemDb::Find(1003972);
                const Item* table = ItemDb::Find(1005540);
                Check(book != nullptr && RadarCache::IsExcludedFromMissingNearby(*book),
                      "MissingNearby: housing-only Book 1003941 is excluded");
                Check(bed != nullptr && RadarCache::IsExcludedFromMissingNearby(*bed),
                      "MissingNearby: housing-only Lord's Bed 1003972 is excluded");
                Check(table != nullptr && RadarCache::IsExcludedFromMissingNearby(*table),
                      "MissingNearby: housing-only Slim-Legged Table 1005540 is excluded");

                Item untaggedFurniture{};
                untaggedFurniture.key = 9990001;
                untaggedFurniture.klass = "furniture";
                untaggedFurniture.tags = " furniture ";
                Check(!RadarCache::IsExcludedFromMissingNearby(untaggedFurniture),
                      "MissingNearby: furniture without housing-only tag remains allowed");

                bool checkedRealUntaggedFurniture = false;
                for (const Item& it : ItemDb::All())
                {
                    if (it.klass == "furniture" && !it.HasTag("housing-only"))
                    {
                        Check(!RadarCache::IsExcludedFromMissingNearby(it),
                              "MissingNearby: real ItemDb furniture without housing-only tag remains allowed");
                        checkedRealUntaggedFurniture = true;
                        break;
                    }
                }
                Check(checkedRealUntaggedFurniture,
                      "MissingNearby: found real untagged furniture item in ItemDb");

                const Item* doc1 = ItemDb::Find(1001762);
                const Item* doc2 = ItemDb::Find(1004546);
                Check(doc1 != nullptr && doc1->klass == "document" && doc1->HasTag("use-immediately") &&
                      RadarCache::IsExcludedFromMissingNearby(*doc1),
                      "MissingNearby: use-immediately document 1001762 is excluded");
                Check(doc2 != nullptr && doc2->klass == "document" && doc2->HasTag("use-immediately") &&
                      RadarCache::IsExcludedFromMissingNearby(*doc2),
                      "MissingNearby: use-immediately document 1004546 is excluded");

                Item abyssBox{};
                abyssBox.klass = "abyss-gear-box";
                abyssBox.tags = " use-immediately ";
                Check(!RadarCache::IsExcludedFromMissingNearby(abyssBox),
                      "MissingNearby: use-immediately abyss-gear-box remains allowed");

                Item treasure{};
                treasure.klass = "treasure";
                treasure.tags = " use-immediately ";
                Check(!RadarCache::IsExcludedFromMissingNearby(treasure),
                      "MissingNearby: use-immediately treasure remains allowed");

                Item arrow{};
                arrow.klass = "arrow";
                arrow.tags = " use-immediately ";
                Check(!RadarCache::IsExcludedFromMissingNearby(arrow),
                      "MissingNearby: use-immediately arrow remains allowed");

                RadarCache::SpatialIndex idx;
                constexpr uint32_t kValidCollectible = 2111089;
                std::vector<Checklist::CoordEntry> coords = {
                    { 1003941,          "world",     100.0f, 10.0f, 100.0f },
                    { 1003972,          "world",     102.0f, 10.0f, 100.0f },
                    { 1005540,          "world",     104.0f, 10.0f, 100.0f },
                    { 1001762,          "world",     106.0f, 10.0f, 100.0f },
                    { 1004546,          "world",     108.0f, 10.0f, 100.0f },
                    { kValidCollectible,"chest",     120.0f, 10.0f, 100.0f },
                };
                idx.RebuildFromCoords(coords);
                Check(idx.Stats().indexedNodes == 1,
                      "MissingNearby: SpatialIndex::RebuildFromCoords skips housing-only and use-immediately documents");

                RadarCache::StaticQuery sq{};
                sq.px = 100.0f; sq.pz = 100.0f;
                sq.categoryMask = (1u << static_cast<int>(ChecklistCat::Count)) - 1u;
                sq.rarityMask = 0x3Fu;
                sq.hideOwned = false; sq.hideOpenedChests = false; sq.acquireOnly = true;
                RadarCache::StaticNode nearest{};
                Check(idx.FindNearestStatic(sq, 0.0f, Checklist::Version(), OpenedChests::Version(), &nearest) &&
                      nearest.key == kValidCollectible,
                      "MissingNearby: SpatialIndex::FindNearestStatic returns valid collectible after exclusions");
            }

            // ItemDb max_stack & AutoSell ComputeEffectiveMaxStack / ComputeEffectiveKeepCount
            {
                auto checkMaxStack = [](uint32_t key, int expected, const char* msg) {
                    const Item* it = ItemDb::Find(key);
                    Check(it != nullptr && it->maxStack == expected, msg);
                };
                checkMaxStack(2200,    100, "ItemDb maxStack: 2200 Pyeonjeon_Arrow == 100");
                checkMaxStack(50001,   100, "ItemDb maxStack: 50001 Arrow == 100");
                checkMaxStack(50057,    10, "ItemDb maxStack: 50057 MultiArrow == 10");
                checkMaxStack(1000692,  50, "ItemDb maxStack: 1000692 CannonBall == 50");
                checkMaxStack(754004,   99, "ItemDb maxStack: 754004 Spider_Poison == 99");
                checkMaxStack(1002971,   5, "ItemDb maxStack: 1002971 Cog_Pack == 5");
                checkMaxStack(1004411,  10, "ItemDb maxStack: 1004411 Carpet == 10");
                checkMaxStack(75100,   999, "ItemDb maxStack: 75100 Quest_GrayBrotherMark == 999");
                checkMaxStack(1000547,   0, "ItemDb maxStack: 1000547 Cog sentinel == 0");
                // DLC-only items populated from dlc_01
                checkMaxStack(1004921,  10, "ItemDb maxStack: 1004921 DLC Multipurpose Cooking Pot == 10");
                checkMaxStack(1005663,  50, "ItemDb maxStack: 1005663 DLC Seahorse Statue == 50");
                checkMaxStack(1005493, 10000, "ItemDb maxStack: 1005493 DLC Ancient Relic == 10000");
                checkMaxStack(1006663,   1, "ItemDb maxStack: 1006663 DLC Timberham Sawmill For Lease == 1");

                // Real maxStack > observedInBag (e.g. 40+12 arrows in bag, real stack 100 -> keep 100)
                const int64_t effFromDb = ComputeEffectiveMaxStack(100, 40);
                Check(effFromDb == 100 && ComputeEffectiveKeepCount(0, true, effFromDb) == 100,
                      "AutoSell maxStack: db maxStack 100 overrides smaller observed stack 40");

                // Observed stack > db maxStack (future patch / DLC cap increase -> preserve observed)
                const int64_t effFromBagHigher = ComputeEffectiveMaxStack(100, 120);
                Check(effFromBagHigher == 120 && ComputeEffectiveKeepCount(0, true, effFromBagHigher) == 120,
                      "AutoSell maxStack: larger observed stack 120 overrides db maxStack 100");

                // Sentinel / unknown (maxStack == 0) -> fallback to observedInBag
                const int64_t effFallback = ComputeEffectiveMaxStack(0, 37);
                Check(effFallback == 37 && ComputeEffectiveKeepCount(0, true, effFallback) == 37,
                      "AutoSell maxStack: sentinel maxStack 0 falls back to observed stack 37");

                // Unstackable (maxStack == 1) with KeepOneStack preserves 1 copy, sells extras
                const int64_t effUnstack = ComputeEffectiveMaxStack(1, 1);
                const int64_t keepUnstack = ComputeEffectiveKeepCount(0, true, effUnstack);
                Check(effUnstack == 1 && keepUnstack == 1,
                      "AutoSell maxStack: unstackable maxStack 1 computes keepMinCount 1");
                AutoSellDecisionInput u1{};
                u1.isKeepOneTarget = true;
                u1.isDupCandidate  = true;
                u1.typeTierHit     = true;
                u1.entryCount      = 1;
                u1.keepMinCount    = keepUnstack;
                u1.preservedCount  = 0;
                const AutoSellDecision du1 = EvaluateAutoSellSlot(u1);
                u1.preservedCopies = 1;
                u1.preservedCount  = du1.preservedDelta;
                const AutoSellDecision du2 = EvaluateAutoSellSlot(u1);
                Check(!du1.sell && du1.preservedDelta == 1 && du2.sell && du2.sellQty == 1,
                      "AutoSell maxStack: unstackable maxStack 1 keeps 1 copy and sells second");

                // Multi-stack descending order: partial (63) + full (100) + full (100) with keepMin=1 + KeepOneStack
                // must preserve the intact 100 stack and sell 100 + 63 instead of fragmenting into 63 + 37.
                {
                    const int64_t keepTarget = ComputeEffectiveKeepCount(1, true, ComputeEffectiveMaxStack(100, 100));
                    Check(keepTarget == 100, "AutoSell multi-stack: keepMin=1 + KeepOneStack(100) == 100");
                    std::vector<int64_t> counts = { 63, 100, 100 };
                    std::vector<int> order = { 0, 1, 2 };
                    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return counts[a] > counts[b]; });
                    int64_t preserved = 0, soldTotal = 0;
                    int intactKept = 0;
                    for (int idx : order)
                    {
                        AutoSellDecisionInput in{};
                        in.typeTierHit    = true;
                        in.entryCount     = counts[idx];
                        in.keepMinCount   = keepTarget;
                        in.preservedCount = preserved;
                        const AutoSellDecision d = EvaluateAutoSellSlot(in);
                        preserved += d.preservedDelta;
                        if (d.sell) soldTotal += d.sellQty;
                        else if (counts[idx] == 100 && d.preservedDelta == 100) ++intactKept;
                    }
                    Check(intactKept == 1 && preserved == 100 && soldTotal == 163,
                          "AutoSell multi-stack: 63+100+100 preserves intact 100 stack and sells 163");
                }

                // Multi-stack 100 x4 with keepMin=1 + KeepOneStack preserves 100 and sells 300.
                {
                    const int64_t keepTarget = ComputeEffectiveKeepCount(1, true, ComputeEffectiveMaxStack(100, 100));
                    int64_t preserved = 0, soldTotal = 0;
                    for (int k = 0; k < 4; ++k)
                    {
                        AutoSellDecisionInput in{};
                        in.typeTierHit    = true;
                        in.entryCount     = 100;
                        in.keepMinCount   = keepTarget;
                        in.preservedCount = preserved;
                        const AutoSellDecision d = EvaluateAutoSellSlot(in);
                        preserved += d.preservedDelta;
                        if (d.sell) soldTotal += d.sellQty;
                    }
                    Check(preserved == 100 && soldTotal == 300,
                          "AutoSell multi-stack: 100 x4 keeps 100 and sells 300");
                }

                // Multi-batch continuity: partial slot preserved delta (37) carried into batch 2 via triedSlotKept
                // prevents over-preserving on subsequent stacks (63 + 50 + 100 with keepMin=100).
                {
                    // Batch 1 processes 63 (keeps 63) and 50 (keeps 37, sells 13 -> triedSlotKept[slot1]=37).
                    int64_t p1 = 0;
                    AutoSellDecisionInput b1a{};
                    b1a.typeTierHit = true; b1a.entryCount = 63; b1a.keepMinCount = 100; b1a.preservedCount = p1;
                    const AutoSellDecision db1a = EvaluateAutoSellSlot(b1a);
                    p1 += db1a.preservedDelta; // 63
                    AutoSellDecisionInput b1b{};
                    b1b.typeTierHit = true; b1b.entryCount = 50; b1b.keepMinCount = 100; b1b.preservedCount = p1;
                    const AutoSellDecision db1b = EvaluateAutoSellSlot(b1b); // keeps 37, sells 13
                    const int64_t triedKeptSlot1 = db1b.preservedDelta;
                    // Batch 2 pre-preserves triedKeptSlot1 (37), then sees 63 (keeps 63 -> total 100) and sells full 100.
                    int64_t p2 = triedKeptSlot1;
                    AutoSellDecisionInput b2a{};
                    b2a.typeTierHit = true; b2a.entryCount = 63; b2a.keepMinCount = 100; b2a.preservedCount = p2;
                    const AutoSellDecision db2a = EvaluateAutoSellSlot(b2a);
                    p2 += db2a.preservedDelta; // 100
                    AutoSellDecisionInput b2b{};
                    b2b.typeTierHit = true; b2b.entryCount = 100; b2b.keepMinCount = 100; b2b.preservedCount = p2;
                    const AutoSellDecision db2b = EvaluateAutoSellSlot(b2b);
                    Check(triedKeptSlot1 == 37 && !db2a.sell && db2b.sell && db2b.sellQty == 100,
                          "AutoSell multi-batch: triedSlotKept preserves partial count across batches without over-keeping");
                }

                // Multi-stack mixed partials: stackCap=100, stacks {100, 63, 33, 77, 93} (total 366),
                // Sell all + Keep 1 min item + Keep 1 full stack preserves exactly 100 and sells 266.
                {
                    const int64_t keepTarget = ComputeEffectiveKeepCount(1, true, ComputeEffectiveMaxStack(100, 100));
                    std::vector<int64_t> counts = { 100, 63, 33, 77, 93 };
                    std::vector<int> order = { 0, 1, 2, 3, 4 };
                    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return counts[a] > counts[b]; });
                    int64_t preserved = 0, soldTotal = 0;
                    for (int idx : order)
                    {
                        AutoSellDecisionInput in{};
                        in.typeTierHit    = true;
                        in.entryCount     = counts[idx];
                        in.keepMinCount   = keepTarget;
                        in.preservedCount = preserved;
                        const AutoSellDecision d = EvaluateAutoSellSlot(in);
                        preserved += d.preservedDelta;
                        if (d.sell) soldTotal += d.sellQty;
                    }
                    Check(keepTarget == 100 && preserved == 100 && soldTotal == 266,
                          "AutoSell multi-stack: {100,63,33,77,93} with Keep 1 + Keep 1 full stack keeps 100 and sells 266");
                }

                // Open-store mode switch detection
                {
                    Check(ResolveEffectiveAutoSellMode(1, true) == 1,
                          "AutoSell mode: Mode 1 stays 1 when OpenStore is resolved");
                    Check(ResolveEffectiveAutoSellMode(1, false) == 2,
                          "AutoSell mode: Mode 1 falls back to 2 when OpenStore is unresolved");
                    Check(ResolveEffectiveAutoSellMode(3, false) == 3,
                          "AutoSell mode: Mode 3 stays 3 regardless of OpenStore resolution");

                    const StoreModeSwitchStatus closed = EvaluateOpenStoreModeSwitch(0u, 1, 3, true);
                    Check(!closed.storeOpen && !closed.modeChanged,
                          "AutoSell banner: closed store never flags modeChanged");

                    const StoreModeSwitchStatus same = EvaluateOpenStoreModeSwitch(0xB0100002u, 1, 1, true);
                    Check(same.storeOpen && !same.modeChanged && same.openedEffectiveMode == 1,
                          "AutoSell banner: open store with unchanged mode does not warn");

                    const StoreModeSwitchStatus changed = EvaluateOpenStoreModeSwitch(0xB0100002u, 1, 3, true);
                    Check(changed.storeOpen && changed.modeChanged &&
                          changed.openedEffectiveMode == 1 && changed.currentEffectiveMode == 3,
                          "AutoSell banner: changing mode while store is open flags modeChanged");

                    const StoreModeSwitchStatus fallbackSame = EvaluateOpenStoreModeSwitch(0xB0100002u, 2, 1, false);
                    Check(fallbackSame.storeOpen && !fallbackSame.modeChanged,
                          "AutoSell banner: Mode 1 fallback to Mode 2 matches session opened in Mode 2");
                }

                // Post-sale structured summary accounting (sent, confirmed, refusals, store-closed, est. list value)
                {
                    AutoSellSummary sum{};
                    AutoSellSummaryBegin(sum, 0xB0100002u, 1, 1000);
                    AutoSellSummaryRecordSent(sum, 101u, "Iron Sword", 1, 150, 1010);
                    AutoSellSummaryRecordSent(sum, 202u, "Herb Bundle", 10, 25, 1020);
                    AutoSellSummaryRecordSent(sum, 303u, "Unpriced Trinket", 2, -1, 1030);
                    AutoSellSummaryRecordSendFailed(sum, 1040);

                    Check(sum.hasData && sum.sentStacks == 3 && sum.sentUnits == 13 &&
                          sum.sendFailedStacks == 1 && sum.sentEstListCopper == 400 &&
                          sum.unpricedSentStacks == 1 && sum.itemCount == 3,
                          "AutoSell summary: records sent stacks, units, failures, and est. list value");

                    // Confirm 1 Iron Sword and 10 Herb Bundles
                    Check(AutoSellSummaryRecordConfirmed(sum, 0xB0100002u, 101u, 1, 150, 1100),
                          "AutoSell summary: accepts confirmation for active merchant");
                    Check(AutoSellSummaryRecordConfirmed(sum, 0xB0100002u, 202u, 10, 25, 1110),
                          "AutoSell summary: accumulates second confirmation");
                    // Confirmation for another merchant EID is ignored
                    Check(!AutoSellSummaryRecordConfirmed(sum, 0xB0999999u, 101u, 1, 150, 1120),
                          "AutoSell summary: ignores confirmation from unrelated merchant EID");

                    // Refusal from DrainSellRefusals for slot 303 (non-store-closed)
                    Check(AutoSellSummaryRecordRefusal(sum, 0xB0100002u, 303u, 0x12345678u, 1130),
                          "AutoSell summary: records server refusal for active merchant");
                    // Store-closed refusal marks storeClosedEarly without inflating refusedStacks
                    Check(AutoSellSummaryRecordRefusal(sum, 0xB0100002u, 303u, kSellErrStoreClosed, 1140),
                          "AutoSell summary: marks storeClosedEarly on kSellErrStoreClosed");

                    Check(sum.confirmedStacks == 2 && sum.confirmedUnits == 11 &&
                          sum.confirmedEstListCopper == 400 && sum.refusedStacks == 1 &&
                          sum.lastRefusalErr == 0x12345678u && sum.storeClosedEarly &&
                          sum.items[2].refusedStacks == 1,
                          "AutoSell summary: tracks confirmed, refused, est. copper, and storeClosedEarly");
                }

                // Quick Auto-Sell presets (exclusive to TabAutoSell, no LootPreset interference)
                {
                    Config pc{};
                    pc.autoSellMode = 3;
                    pc.scanRange = 42.0f;
                    pc.lootOwned = true;
                    const LootPreset beforeLoot = Settings::DetectLootPreset(pc);

                    Settings::ApplyAutoSellPresetToConfig(pc, AutoSellPreset::Safe);
                    Check(Settings::DetectAutoSellPreset(pc) == AutoSellPreset::Safe &&
                          pc.autoSellMaxTier == 0 && !pc.autoSellDuplicates &&
                          pc.autoSellKeepOneCopy && pc.autoSellKeepOneStack &&
                          pc.autoSellKeepCount == 10 && pc.autoSellMaxBatch == 20 &&
                          pc.autoSellMode == 3 && pc.scanRange == 42.0f && pc.lootOwned &&
                          Settings::DetectLootPreset(pc) == beforeLoot,
                          "AutoSell preset Safe: sets conservative floors without touching mode or LootPreset");

                    Settings::ApplyAutoSellPresetToConfig(pc, AutoSellPreset::Balanced);
                    Check(Settings::DetectAutoSellPreset(pc) == AutoSellPreset::Balanced &&
                          pc.autoSellMaxTier == 1 && pc.autoSellDuplicates &&
                          pc.autoSellKeepOneCopy && !pc.autoSellKeepOneStack &&
                          pc.autoSellKeepCount == 5 && pc.autoSellMaxBatch == 40 &&
                          pc.autoSellMode == 3,
                          "AutoSell preset Balanced: sets T1 gear + duplicate floors");

                    // Token order/spacing invariance in DetectAutoSellPreset
                    pc.autoSellTypes = "accessory, cloak, boots, gloves, body-armor, helm, shield, weapon, damaged-gear";
                    Check(Settings::DetectAutoSellPreset(pc) == AutoSellPreset::Balanced,
                          "AutoSell preset detection is order- and whitespace-insensitive");

                    Settings::ApplyAutoSellPresetToConfig(pc, AutoSellPreset::ClearJunk);
                    Check(Settings::DetectAutoSellPreset(pc) == AutoSellPreset::ClearJunk &&
                          pc.autoSellMaxTier == 2 && pc.autoSellDuplicates &&
                          pc.autoSellKeepOneCopy && !pc.autoSellKeepOneStack &&
                          pc.autoSellKeepCount == 0 && pc.autoSellMaxBatch == 100 &&
                          pc.autoSellTypes.find("tool") == std::string::npos &&
                          pc.autoSellTypes.find("furniture") == std::string::npos &&
                          pc.autoSellTypes.find("trade-good") == std::string::npos,
                          "AutoSell preset ClearJunk: caps at T2, keeps 1 copy, excludes tools, furniture and trade-good");

                    pc.autoSellKeepCount = 3;
                    Check(Settings::DetectAutoSellPreset(pc) == AutoSellPreset::Custom,
                          "AutoSell preset detection returns Custom after manual floor edit");
                }
                {
                    // AutoSell actor selection (P0): prefer BagActor kTagPlayer over gear-holder g_meEid
                    constexpr uint8_t kPTag = ml::game::kTagPlayer;
                    Check(loot::ResolveAutoSellActorEid(0xA0100001u, 0xB0100006u, kPTag) == 0xA0100001u,
                          "AutoSell actor: prefers BagActor A0100001 over gear holder B0100006");
                    Check(loot::ResolveAutoSellActorEid(0xA0100001u, 0xB0100002u, kPTag) == 0xA0100001u,
                          "AutoSell actor: prefers BagActor A0100001 over body holder B0100002");
                    Check(loot::ResolveAutoSellActorEid(0xB0100006u, 0xA0100001u, kPTag) == 0xA0100001u,
                          "AutoSell actor: falls back to player-tagged g_meEid when BagActor is not player-tagged");
                    Check(loot::ResolveAutoSellActorEid(0xB0100006u, 0xB0100002u, kPTag) == 0u,
                          "AutoSell actor: refuses send when neither BagActor nor g_meEid is player-tagged");
                    Check(loot::ResolveAutoSellActorEid(0u, 0xB0100006u, kPTag) == 0u,
                          "AutoSell actor: refuses send when BagActor is 0 and g_meEid is gear holder");

                    // AutoSell refusal circuit breaker (P1)
                    loot::AutoSellRefusalBreaker brk{};
                    Check(!brk.RecordRefusal(loot::kSellErrInvalidInventory, false),
                          "AutoSell breaker: ignores 0x73353994 when isSelfSell is false");
                    Check(brk.RecordRefusal(loot::kSellErrInvalidInventory, true),
                          "AutoSell breaker: aborts immediately on self-sell 0x73353994 (eErrNoInvalidInventory)");

                    brk.Reset();
                    Check(!brk.RecordRefusal(0x11223344u, true),
                          "AutoSell breaker: does not abort on 1st isolated self-sell refusal");
                    Check(!brk.RecordRefusal(0x11223344u, false),
                          "AutoSell breaker: non-self-sell refusal does not increment streak");
                    Check(!brk.RecordRefusal(0x11223344u, true),
                          "AutoSell breaker: does not abort on 2nd consecutive identical refusal");
                    Check(brk.RecordRefusal(0x11223344u, true),
                          "AutoSell breaker: aborts on 3rd consecutive identical self-sell refusal");

                    brk.Reset();
                    Check(!brk.RecordRefusal(0x11223344u, true) &&
                          !brk.RecordRefusal(0x11223344u, true) &&
                          !brk.RecordRefusal(0x55667788u, true),
                          "AutoSell breaker: different error code resets consecutive streak");
                    Check(!brk.RecordRefusal(loot::guards::kSellErrStoreClosed, true),
                          "AutoSell breaker: store-closed error handled separately and does not trip streak");
                    brk.Reset();
                    Check(!brk.RecordRefusal(0x55667788u, true),
                          "AutoSell breaker: Reset() clears streak after confirmation or store reopen");
                }

                // Boss Rush (52004) checklist bitmask persistence round-trip and live knowledge sync
                {
                    const uint32_t origMask = Settings::Get().abyssBossRushMask;
                    const uint32_t testMask = (1u << 0) | (1u << 4) | (1u << 9); // Goblin, GiantShield, Death
                    Check(Checklist::CountBossRushDone(0u) == 0 &&
                          Checklist::CountBossRushDone(testMask) == 3 &&
                          Checklist::CountBossRushDone(0xFFFFFFFFu) == Checklist::kBossRushStageCount,
                          "BossRush: CountBossRushDone masks to 10 stages");

                    Settings::Get().abyssBossRushMask = testMask | 0xFC00u; // extra high bits should be masked out on save/load
                    Settings::Save();
                    Settings::Get().abyssBossRushMask = 0u;
                    Settings::Load();
                    Check(Settings::Snapshot().abyssBossRushMask == testMask,
                          "BossRush: abyssBossRushMask round-trips through Settings::Save/Load masked to 10 bits");

                    Settings::Get().abyssBossRushMask = origMask;
                    Settings::Save();

                    const uint32_t sampleKids[] = { 1006806u, 1007021u, 1007026u };
                    Checklist::SyncAbyssLiveKnowledge(sampleKids, 3);
                    Check(Checklist::IsAbyssKnowledgeLearned(1006806u) &&
                          Checklist::IsAbyssKnowledgeLearned(1007021u) &&
                          Checklist::IsAbyssKnowledgeLearned(1007026u) &&
                          !Checklist::IsAbyssKnowledgeLearned(1001172u),
                          "BossRush: SyncAbyssLiveKnowledge tracks 1006806/1007021/1007026 and ignores orphaned keys");
                    Checklist::ClearAbyssLiveState();
                }
            }
        }
    }

    printf("%d passed, %d failed\n", g_passed, g_failed);
    return g_failed ? 1 : 0;
}

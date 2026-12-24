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
#include "core/openedchests.h"
#include "core/radarcache.h"
#include "core/recipes.h"
#include "core/paths.h"
#include "core/rules.h"
#include "core/settings.h"
#include "core/text.h"
#include "loot/auditguards.h"
#include "loot/breakjudge.h"
#include "loot/bucketcap.h"
#include "loot/compat_resolve.h"
#include "loot/discardlayout.h"
#include "loot/engine.h"
#include "loot/game.h"
#include "loot/scanretry.h"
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
        if (it.HasTag("gimmick") && !it.HasTag("material") && !it.HasTag("memory-fragment") && !it.HasTag("housing-only"))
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
    Check(base == 7068 && dlc.size() == 1311, "the shipped table has 7,068 base rows and 1,311 DLC-only items");
    const Item* hidden = ItemDb::ByRow(5);
    keys[5].clear();
    for (const Item* it : dlc) keys.push_back(it->stringKey);
    Check(ItemDb::ByRow(static_cast<int>(base)) == nullptr, "before the live rows, the first DLC row names nothing");
    const ItemDb::LiveRows lr = ItemDb::SetLiveRows(keys);
    Check(lr.readable == 8378 && lr.sameRow == 7067 && lr.byKey == 1311 && lr.unknown == 0, "every readable row is found, the DLC ones by key");
    bool all = true;
    for (size_t i = 0; i < dlc.size(); ++i)
    {
        const int row = static_cast<int>(base + i);
        if (ItemDb::ByRow(row) != dlc[i] || ItemDb::GameRow(*dlc[i]) != row) all = false;
    }
    Check(all, "every DLC item is named by its live row, and its live row is what gets sent back");
    Check(hidden && ItemDb::ByRow(5) == hidden && ItemDb::GameRow(*hidden) == 5, "an unreadable row keeps the shipped mapping");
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
        "[MasterLooter]\r\nConfigVersion=9\r\n\r\n"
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
    Check(WriteText(ini, "[MasterLooter]\r\nConfigVersion=9\r\nPauseAtHome=1\r\n"), "the second test ini is written");
    Settings::Load();
    Check(Settings::Snapshot().pauseAtHome, "PauseAtHome=1 in the ini turns it on");
    Check(!Settings::Snapshot().pauseMounted, "PauseWhenMounted is off when the ini does not name it");
    Check(WriteText(ini, "[MasterLooter]\r\nConfigVersion=9\r\nPauseWhenMounted=1\r\n"), "the third test ini is written");
    Settings::Load();
    Check(Settings::Snapshot().pauseMounted, "PauseWhenMounted=1 in the ini turns it on");
    Check(!Settings::Snapshot().dropRefusedChests, "DropRefusedChests is off when the ini does not name it");
    Check(WriteText(ini, "[MasterLooter]\r\nConfigVersion=9\r\nDropRefusedChests=1\r\n"), "the DropRefusedChests test ini is written");
    Settings::Load();
    Check(Settings::Snapshot().dropRefusedChests, "DropRefusedChests=1 in the ini turns it on");
    Check(!Settings::Snapshot().dropRefused, "DropRefusedChests=1 leaves Drop refused loot from bodies off");
    Check(Settings::Snapshot().minFoodHealth == 0, "MinFoodHealth is 0 when the ini does not name it");
    Check(WriteText(ini, "[MasterLooter]\r\nConfigVersion=9\r\nMinFoodHealth=300\r\n"), "the MinFoodHealth test ini is written");
    Settings::Load();
    Check(Settings::Snapshot().minFoodHealth == 300, "MinFoodHealth=300 in the ini sets the floor");
    Check(WriteText(ini, "[MasterLooter]\r\nConfigVersion=9\r\nMinFoodHealth=-5\r\n"), "the negative MinFoodHealth test ini is written");
    Settings::Load();
    Check(Settings::Snapshot().minFoodHealth == 0, "a negative MinFoodHealth reads as off");
    Check(!Settings::Snapshot().hideItemLog, "HideItemLog is off when the ini does not name it");
    Check(WriteText(ini, "[MasterLooter]\r\nConfigVersion=9\r\nHideItemLog=1\r\n"), "the HideItemLog test ini is written");
    Settings::Load();
    Check(Settings::Snapshot().hideItemLog, "HideItemLog=1 in the ini turns it on");
    Check(WriteText(ini, "[MasterLooter]\r\nConfigVersion=9\r\n\r\n[Items]\r\nHideItemLog=1\r\n"), "the misplaced HideItemLog ini is written");
    Settings::Load();
    Check(!Settings::Snapshot().hideItemLog, "HideItemLog outside [MasterLooter] does nothing");
    Check(!Settings::Snapshot().skipCarriedGear, "SkipCarriedGear is off when the ini does not name it");
    Check(WriteText(ini, "[MasterLooter]\r\nConfigVersion=9\r\nSkipCarriedGear=1\r\n"), "the SkipCarriedGear test ini is written");
    Settings::Load();
    Check(Settings::Snapshot().skipCarriedGear, "SkipCarriedGear=1 in the ini turns it on");
    Check(!Settings::Snapshot().logFolder && !Settings::PeekLogFolder(), "LogFolder is off when the ini does not name it");
    Check(WriteText(ini, "[MasterLooter]\r\nConfigVersion=9\r\nLogFolder=1\r\n"), "the LogFolder test ini is written");
    Check(Settings::PeekLogFolder(), "the early peek reads LogFolder=1 before any load");
    Settings::Load();
    Check(Settings::Snapshot().logFolder, "LogFolder=1 in the ini turns it on");
    Check(WriteText(ini, "[MasterLooter]\r\nConfigVersion=9\r\n\r\n[Items]\r\nLogFolder=1\r\n"), "the misplaced LogFolder ini is written");
    Check(!Settings::PeekLogFolder(), "the early peek ignores LogFolder outside [MasterLooter], as Load does");
    DeleteFileW(ini.c_str());
}

static void ClassMultipliers()
{
    const std::wstring ini = Paths::File(L"CrimsonQoL.ini");
    Check(WriteText(ini, "[MasterLooter]\r\nConfigVersion=9\r\n"), "the multiplier-free ini is written");
    Settings::Load();
    Check(Settings::Snapshot().classMult.empty(), "no class is multiplied when the ini names none");
    Check(WriteText(ini,
        "[MasterLooter]\r\nConfigVersion=9\r\n\r\n"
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
    int hiddenQa = 0;
    for (const Item& it : ItemDb::All())
        if (it.stringKey.rfind("Dev_QA", 0) == 0 || it.name.rfind("[QA]", 0) == 0) ++hiddenQa;
    Check(static_cast<int>(catalog.size()) == ItemDb::Count() - hiddenQa,
          "Checklist::Catalog excludes profiling placeholders from player totals");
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
    Check(!Checklist::SourcesOf(53).empty() && Checklist::SourcesOf(53).find("Fabricar:") != std::string::npos,
          "Checklist::SourcesOf includes enriched PT-BR obtainment details");
    const size_t posShop53 = Checklist::SourcesOf(53).find("Loja:");
    const size_t posCraft53 = Checklist::SourcesOf(53).find("Fabricar:");
    Check(posShop53 != std::string::npos && posCraft53 != std::string::npos,
          "SourcesOf includes direct and crafting acquisition methods");
    Check(Checklist::SubCategoryCount(ChecklistCat::MountsPets) == 4,
          "MountsPets defines Mounts, Pets, Equipment, Feed");
    Check(Checklist::SubCategoryCount(ChecklistCat::Cooking) == 5,
          "Cooking defines Dishes, Drinks, Elixirs, Recipes, Dyes");
    int cookTot[8] = {}, cookOwn[8] = {};
    Checklist::ComputeSubStats(ChecklistCat::Cooking, cookTot, cookOwn);
    Check(cookTot[3] >= 100, "Food and potion recipes included in Cooking -> Cooking Recipes");
    Check(cookTot[4] == 60, "All 60 dyes included in Cooking -> Dyes");
    Check(Checklist::ItemSets().size() == 121, "Checklist::ItemSets loads all 121 armor sets");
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
    Check(Checklist::Pets().size() == 85, "Checklist::Pets loads all 85 ownable pets");
    if (const Item* wildRat = ItemDb::ByStringKey("Animal_Rat"))
        Check(Checklist::CategoryOf(*wildRat) != ChecklistCat::MountsPets, "Wild animals excluded from MountsPets");
    if (const auto* pet0 = Checklist::Pets().empty() ? nullptr : &Checklist::Pets().front())
        Check(!pet0->tipPtBr.empty(), "Pets include official PT-BR tips");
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
    Check(!sets.empty(), "item sets are loaded from MasterLooter.itemsets.tsv");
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

    MockBucket bks[5];
    bks[0].Set(1460, 1, 12, 240, 5);   // Bucket 0: Backpack
    bks[1].Set(1460, 3, 20, 100, 2);   // Bucket 1: Private Storage
    bks[2].Set(1460, 4, 15, 958, 0);   // Bucket 2: Collectibles Chest (fixed 958)
    bks[3].Set(1460, 5, 3,  50,  0);   // Bucket 3: Bird Feed (fixed 50)
    bks[4].Set(300,  6, 0,  100, 1);   // Bucket 4: bounded by slotN=300

    void* ptrs[5] = { bks[0].raw, bks[1].raw, bks[2].raw, bks[3].raw, bks[4].raw };
    uint8_t holder[0x30]{};
    uintptr_t barr = reinterpret_cast<uintptr_t>(ptrs);
    uint32_t bn = 5;
    std::memcpy(holder + sig::kOff_Inv_Buckets, &barr, sizeof barr);
    std::memcpy(holder + sig::kOff_Inv_BucketN, &bn, sizeof bn);

    const int changed = loot::ApplyConfiguredBucketCapsWithConfig(holder, 1460, 1460);
    Check(changed == 3, "BucketCap: updates bag, normal storage, and bounded storage (skips 958 and 50)");
    Check(bks[0].Cap() == 1460 && bks[0].Expands() == 5, "BucketCap: bag cap=1460 and expands(+0x18)=5 preserved");
    Check(bks[1].Cap() == 1460 && bks[1].Expands() == 2, "BucketCap: storage cap=1460 and expands(+0x18)=2 preserved");
    Check(bks[2].Cap() == 958  && bks[2].Expands() == 0, "BucketCap: 958 Collectibles Chest preserved and expands untouched");
    Check(bks[3].Cap() == 50   && bks[3].Expands() == 0, "BucketCap: 50 Bird Feed preserved and expands untouched");
    Check(bks[4].Cap() == 300  && bks[4].Expands() == 1, "BucketCap: never exceeds physical slotN=300, expands preserved");

    // ApplyConfiguredSingleBucketCap (ApplyInventoryExpand path)
    MockBucket singleBag, singleChest;
    singleBag.Set(1460, 1, 0, 260, 7);
    singleChest.Set(1460, 7, 0, 120, 3);
    Check(loot::ApplyConfiguredSingleBucketCap(singleBag.raw, true, 1460, 1460) &&
          singleBag.Cap() == 1460 && singleBag.Expands() == 7,
          "BucketCap: single bag bucket expands to 1460 and preserves +0x18");
    Check(loot::ApplyConfiguredSingleBucketCap(singleChest.raw, false, 1460, 1200) &&
          singleChest.Cap() == 1200 && singleChest.Expands() == 3,
          "BucketCap: single storage bucket expands to 1200 and preserves +0x18");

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
    Check(LocPack::SetEffect("m0001-00-so-phm-23004") == "Lightning Resistance Lv 1",
          "LocPack: SetEffect eng Lightning Resistance Lv 1");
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
    LocPack::Load("en");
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
        Check(!CanRetryCorpseSearch(false, true, 1000, 7.5f, 1, 4000, 6.0f, false),
              "Audit: corpse search does not retry without >= 2 m closer approach");
        Check(CanRetryCorpseSearch(false, true, 1000, 7.5f, 1, 4000, 5.0f, false),
              "Audit: corpse search retries when player moves > 2 m closer");
        Check(!CanRetryCorpseSearch(false, true, 1000, 7.5f, 3, 4000, 1.0f, false),
              "Audit: normal corpse search stops at kCorpseMaxTries (3)");
        Check(!CanRetryCorpseSearch(false, true, 1000, 7.5f, 3, 4000, 1.0f, true, 1, 2),
              "Audit: F11 respects hard cap kCorpseMaxTries (3)");
        Check(!CanRetryCorpseSearch(false, true, 1000, 7.5f, 1, 4000, 7.5f, true, 1, 1),
              "Audit: same F11 burst does not spam while standing still");
        Check(!CanRetryCorpseSearch(false, true, 1000, 7.5f, 1, 4000, 9.0f, true, 1, 1),
              "Audit: same F11 burst does not retry while moving away");
        Check(CanRetryCorpseSearch(false, true, 1000, 7.5f, 1, 4000, 5.0f, true, 1, 1),
              "Audit: same F11 burst retries when player moves > 2 m closer");
        Check(CanRetryCorpseSearch(false, true, 1000, 7.5f, 1, 4000, 7.5f, true, 1, 2),
              "Audit: new explicit F11 burst retries unconfirmed corpse once after cooldown");
        Check(!CanRetryCorpseSearch(false, true, 4000, 7.5f, 2, 7000, 7.5f, true, 2, 2),
              "Audit: second F11 burst does not repeat on same corpse while standing still");
        Check(CanRetryCorpseSearch(false, true, 1000, 7.5f, 1, 4000, 7.5f, true, 0, 1),
              "Audit: explicit F11 burst can retry an unconfirmed auto-loot corpse attempt");
        Check(!CanRetryCorpseSearch(true, true, 1000, 7.5f, 1, 9000, 1.0f, true, 1, 2),
              "Audit: F11 never retries a confirmed searched corpse");
    }

    // (b) Spawner / scenery / folder empty-key / cat 0x05 filters & untyped arm backoff.
    {
        Check(IsExcludedSpawnerPrefab("/object/cd_gimmick/99_develop/pet_mercenary_spawner_01.prefab"),
              "Audit: excludes /99_develop/ pet_mercenary_spawner_01");
        Check(!IsExcludedSpawnerPrefab("/object/cd_gimmick/99_develop/gimmick_item_manure_01.prefab"),
              "Audit: keeps manure in /99_develop/ allowed");
        Check(IsExcludedSpawnerPrefab("gimmick_item_poop_spawn_0001.prefab"),
              "Audit: excludes poop_spawn prefab");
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

        // Verify MasterLooter.nodes.tsv no longer lists gimmick_item_poop_spawn_0001.
        std::string nodesText;
        FILE* nf = std::fopen("mod/data/MasterLooter.nodes.tsv", "rb");
        if (!nf) nf = std::fopen("../data/MasterLooter.nodes.tsv", "rb");
        if (nf)
        {
            char buf[4096];
            size_t nr = 0;
            while ((nr = std::fread(buf, 1, sizeof buf, nf)) > 0) nodesText.append(buf, nr);
            std::fclose(nf);
            Check(nodesText.find("gimmick_item_poop_spawn_0001") == std::string::npos,
                  "Audit: MasterLooter.nodes.tsv excludes gimmick_item_poop_spawn_0001");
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

    printf("%d passed, %d failed\n", g_passed, g_failed);
    return g_failed ? 1 : 0;
}

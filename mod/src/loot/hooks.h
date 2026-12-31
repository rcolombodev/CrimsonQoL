#pragma once
#include <cstdint>
#include <map>
#include <string>

// MinHook detours on the game functions the engine needs: a per-frame pump on
// the game thread (drains queued sends and arms), the event queue (learns the
// player's route id), the ownership oracle (captures its context so we can ask
// it ourselves) and the node-arming dispatcher (captures its mode argument).
namespace ml::loot::hooks
{
    // Fire one named gimmick event at a node, through the game's own transition
    // driver. The node's chart decides what the event does from its current
    // state; an event it has no transition for is simply ignored, which is why
    // this is safe to aim at anything. Game thread only. Returns false when the
    // driver is unavailable or the call faulted.
    // Records that the mod just drove a break, so the ore bonus applies to that
    // vein and not to one the player mined by hand.
    void MarkOurBreak(bool on);
    // The same for a gather the mod sent, so a class multiplier applies to
    // what that node drops and to nothing the player gathers by hand.
    void MarkOurGather();
    // Hand the drop count hook the class multipliers from the ini. Cheap when
    // nothing changed, so the engine calls it once a scan pass.
    void PublishClassMultipliers(const std::map<std::string, int>& mult);
    // Whether the class multipliers went in with the drop count hook at launch.
    // They do only when the ini named at least one, so a player who never sets
    // one runs the plain hook, and the first one set needs a restart.
    bool ClassMultipliersHooked();

    // False once a drive has faulted, or before the driver hook is in.
    bool DriveReady();
    bool DriveGimmickEvent(uintptr_t gimmickComp, uint32_t eventId,
                           uint32_t instigatorEid, uintptr_t instigatorActor,
                           uint32_t targetEid, const float* pos3);

    bool Install();   // after game::ResolveAll; MinHook must be initialised
    void Remove();

    const char* PumpName();   // "movement tick", "scene sweep", "event queue" or "none"
    long  PumpTicks();
    unsigned long LastPumpAtMs();
    bool  OwnerCaptured();
    long  OwnerCalls();
    int   ArmMode();          // mode byte seen on the game's own arming calls; 0 until observed
    bool  ArmObserved();
    long  ArmCalls();
    // Bracket the mod's own call into the game's arming routine. That call
    // returns through the same detour, and without this the mod copies its own
    // arguments back out and then arms with them, which is how combo 0 quietly
    // turned into combo 1.
    void SelfArmBegin();
    void SelfArmEnd();

    // The same for the event queue. Without it the spy reports the mod's own
    // sends as traffic it overheard from the game, which is how 39 of 41
    // "captured" break events turned out to be ours.
    void SelfSendBegin();
    void SelfSendEnd();
    bool SelfSending();

    // The 4th argument of the game's latest arming call: a pointer, not an id.
    // 0 until the game has been seen arming something.
    uintptr_t ArmContext();
    // The 3rd argument of the game's latest arming call (a heap object, not scratch).
    uintptr_t ArmArg3();
    // Every arming call the game makes: owner actor, mode, 3rd argument.
    struct ArmSeen { uintptr_t owner, a3; int mode; unsigned long at; };
    int DrainArmSeen(ArmSeen* out, int max);

    // 1 = taking it would be theft, 0 = free to take, -1 = cannot tell yet.
    int WouldSteal(uintptr_t playerEnt, uintptr_t targetEnt);

    // Work out the two opaque arguments of the ownership routine from the
    // player, so the mod never has to wait for the game to run its own check.
    // Call it as soon as there is a player: cheap once armed, and it reports
    // why it could not the first time each reason applies.
    // The entity id the game itself passes as the player when it runs its own
    // take-or-steal check. 0 until it has asked once. Authoritative: the engine
    // otherwise picks the first player-tagged actor it enumerates, and a party
    // has more than one.
    uint32_t PlayerEidFromGame();

    bool EnsureOwnerArmed(uintptr_t playerEnt);

    // Lock-free loot ticker feed populated by hkItemLogPush (even when HideItemLog is off).
    struct LootLogEntry
    {
        uint16_t row = 0xFFFF;
        int64_t  count = 0;
        unsigned long atMs = 0;
    };
    int DrainLootTicker(LootLogEntry* out, int max);

    // Whether the switch that stops pets looting has anything to act on.
    // False means the condition's vtable slot was not found on this build
    // and the switch does nothing; the log says which step gave up.
    bool PetLootingHooked();
    // Looks Dead_Loot_Pet up in interactioninfo by name and keeps its row for
    // the body half of the pet switch. Call from the scan thread once the
    // tables are loaded; it does the walk once and is free after that.
    void ResolveInteractionRows();

    // Leaving refused body loot on the ground. DROP.md.
    //
    // The routine the discard request's parser hands every drop to, found as
    // the first call after GetInventoryHolder in that parser, and a detour on
    // the server's parse of the mod's own search, which runs the engine's
    // SearchParse either side of it. Both come from descriptors found by
    // class name. The pick-up request's parser is detoured too, for the
    // containers this mod opens, and runs ChestParse either side of it.
    void InstallDrop(uintptr_t discardDesc, uintptr_t searchDesc, uintptr_t pickupDesc);
    bool DropReady();
    // The per-thread context the drop routine reads out of the exe's TLS
    // block, at the offset InstallDrop reads from the routine's own code
    // (+0x250 before 1.0.0.3840, +0x260 on it). Only the game's server
    // thread has one.
    uintptr_t ThreadContext();
    unsigned ThreadContextOffset();
    // One call into the drop routine. Server thread only. False when it
    // faulted; otherwise *err is the game's answer, 0 for success. The
    // transform is the position at +0 and a rotation quaternion at +0xC.
    bool CallDrop(uintptr_t holder, uint32_t* err, uintptr_t actor, uint16_t key,
                  uint16_t slot, int64_t amount, const float* transform);

    // Merchant sell request (variable-length Req under mask 4, 0x0B11 on 4090).
    // Resolved dynamically by size 5 + parser signature (division by 14).
    void InstallSell(uintptr_t sellDesc, uint16_t sellId);
    void InstallOpenStore(uintptr_t openStoreDesc, uint16_t openStoreId);
    bool SellReady();
    uint32_t LastMerchantEid();
    uintptr_t LastMerchantSender();
    struct ManualSellInfo
    {
        unsigned long at = 0;
        uint32_t key = 0;
        uint32_t count = 0;
        uint16_t slot = 0;
        uint32_t npcEid = 0;
    };
    struct SellRefusal
    {
        uint32_t npcEid = 0;
        uint32_t itemKey = 0;
        uint16_t slot = 0;
        uint32_t err = 0;
        unsigned long at = 0;
        bool isSelfSell = false;
    };
    struct SellConfirmation
    {
        uint32_t npcEid = 0;
        uint32_t itemKey = 0;
        uint16_t slot = 0;
        uint64_t amount = 0;
        unsigned long at = 0;
    };
    void NoteActiveStoreEid(uint32_t npcEid);
    void ClearActiveStoreEid();
    uint32_t ActiveStoreEid();
    unsigned long ActiveStoreAt();
    int ActiveStoreMode();
    unsigned long LastManualSellAt();
    bool GetLastManualSell(ManualSellInfo* out);
    int DrainSellRefusals(SellRefusal* out, int max);
    int DrainSellConfirmations(SellConfirmation* out, int max);
    bool CallSell(uint32_t playerEid, uint32_t npcEid, uint32_t itemKey,
                  uint16_t slot, uint64_t amount, uint32_t* errOut);

    // Records the resolved client player inventory holder (and optional owner
    // actor EID fallback) so capacity hooks allow both client and local server
    // player holders while skipping non-player (NPC vendor / companion) holders.
    // Passing nullptr clears all tracked player holders.
    void SetKnownPlayerHolder(void* holder, uint32_t ownerEid = 0);
    // Records the local server player inventory holder resolved on the server
    // thread (e.g. from BagParse / HandDropParse via game::HolderNow).
    void SetKnownServerPlayerHolder(void* holder);
    bool NeedsServerPlayerHolder();
    bool MatchesKnownPlayerOwnerEid(uint32_t eid);

    // Applies configured native capacity caps (up to 1460) to a holder's buckets
    // (+0x18 bucket array, +0x20 count), updating only Bucket::cap (+0x14) and
    // never modifying expands (+0x18).
    void ApplyConfiguredBucketCaps(void* holderOrComponent);
    // Applies configured caps to the cached local server player holder if known
    // (used when bagMaxSlots / storageMaxSlots changes live on the game thread).
    void ApplyConfiguredBucketCapsToKnownServerHolder();
}

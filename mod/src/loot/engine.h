#pragma once
#include <Windows.h>
#include <cmath>
#include <cstdint>
#include "auditguards.h"

// The loot engine: a worker thread that reads the scene, decides what to take
// using the item database rules, and queues the game's own loot events for the
// game-thread pump. The menu reads its status and snapshots.
namespace ml::loot
{
    // The game raised its drop-on-break event for this entity. Called from the
    // event spy on the game thread; the scan reads it to tell a vein that
    // answered the break from a node that ignored it, which is the whole of the
    // bismuth chunk problem. See the break review in engine.cpp.
    void NoteBreakDrop(uint32_t eid);

    struct Status
    {
        bool  started = false, resolved = false, hooked = false, actorManager = false, playerFound = false;
        bool  sendAllowed = false, ownerOracle = false, routeKnown = false, settling = false;
        int   descriptors = 0, itemTable = 0, inventoryItems = 0, candidates = 0, lootable = 0, learned = 0;
        int   listed = 0;           // objects the Nearby list would show, before its row cap
        int   missingNearby = 0;    // objects in scan range whose item is missing from the checklist
        int   bagUsed = 0, bagSlots = 0;   // the carried bag; 0 when unreadable
        bool  bagFull = false;             // no room, or sends stopped landing
        bool  hasPos = false;
        float playerX = 0, playerY = 0, playerZ = 0;
        bool  hasYaw = false;
        float playerYaw = 0; // radians clockwise from +Z (North)
        bool  inventoryReady = false;
        DWORD lastWorldPosAtMs = 0; // GetTickCount() of last valid player TransformSyncWorldPos read
        DWORD lastPumpAtMs = 0;     // GetTickCount() of last game-thread pump tick
        uint32_t playerEid = 0;
        long  scans = 0, sent = 0, faults = 0, pumpTicks = 0;
        float lastScanMs = 0;
        const char* pump = "none";
        char  note[96] = "";
        char  hold[96] = "";     // why actions are paused right now, empty when not
    };

    inline constexpr DWORD kSessionHeartbeatMaxAgeMs = 500;
    inline constexpr uint32_t kSellErrInvalidInventory = 0x73353994u;
    inline constexpr int      kAutoSellFatalStreakThreshold = 3;

    // Resolve the player-tagged actor EID for SellItemReq (+6). Prefer the bag
    // actor (the player-tagged identity) over g_meEid, which can be a gear holder
    // (e.g. B0100006/B0100002) that has no player inventory and triggers
    // eErrNoInvalidInventory (0x73353994). Returns 0 if neither is player-tagged.
    inline uint32_t ResolveAutoSellActorEid(uint32_t bagActorEid, uint32_t meEid, uint8_t playerTag)
    {
        if (bagActorEid != 0 && static_cast<uint8_t>(bagActorEid >> 24) == playerTag)
            return bagActorEid;
        if (meEid != 0 && static_cast<uint8_t>(meEid >> 24) == playerTag)
            return meEid;
        return 0;
    }

    // Circuit breaker for Auto-Sell server refusals within a single store open.
    // Aborts immediately on eErrNoInvalidInventory (0x73353994) or after
    // kAutoSellFatalStreakThreshold consecutive self-sell refusals with the same
    // non-store-closed error code.
    struct AutoSellRefusalBreaker
    {
        uint32_t lastErr = 0;
        int      consecutive = 0;

        void Reset() { lastErr = 0; consecutive = 0; }

        bool RecordRefusal(uint32_t err, bool isSelfSell)
        {
            if (!isSelfSell || err == 0 || err == guards::kSellErrStoreClosed)
                return false;
            if (err == kSellErrInvalidInventory)
            {
                lastErr = err;
                ++consecutive;
                return true;
            }
            if (err == lastErr)
                ++consecutive;
            else
            {
                lastErr = err;
                consecutive = 1;
            }
            return consecutive >= kAutoSellFatalStreakThreshold;
        }
    };

    inline bool HasValidWorldCoords(const Status& s)
    {
        return s.hasPos &&
               std::isfinite(s.playerX) && std::isfinite(s.playerZ) &&
               (std::fabs(s.playerX) > 1e-3f || std::fabs(s.playerZ) > 1e-3f);
    }

    inline bool IsPlayableSessionActive(const Status& s, bool dataReady, bool checklistLoaded, DWORD nowMs)
    {
        if (!dataReady || !checklistLoaded) return false;
        if (!s.started || !s.resolved || !s.actorManager || !s.playerFound) return false;
        if (!s.routeKnown || !s.inventoryReady) return false;
        if (!HasValidWorldCoords(s)) return false;
        if (s.lastWorldPosAtMs == 0) return false;
        return static_cast<DWORD>(nowMs - s.lastWorldPosAtMs) <= kSessionHeartbeatMaxAgeMs;
    }

    // How many rows the Nearby list carries. The table scrolls, and a field of
    // flowers puts far more than this within range.
    inline constexpr int kNearbyRows = 96;

    struct Nearby
    {
        uint32_t eid;
        float    dist;
        char     name[48];
        char     klass[24];
        char     verdict[48];
        // The item's tags, so the rule that would change this verdict can be
        // read off the row instead of guessed at. Longest in the database is
        // 113 characters, plus the space the loader pads each end with.
        char     tags[120];
        long long value;      // copper, -1 when the database does not say
        float    x, y, z;
        uint32_t itemKey;
        int      pinKind;     // matches ml::PinKind (0=item/custom, 1=chest, 2=resource, 3=creature, 4=collectible)
        bool     loot;
        bool     checklistMissing;
        bool     worldDropOrChest;
        bool     isCorpse;
        bool     retired;
    };

    struct Recent { char text[80]; DWORD when; };

    struct TopLootRow
    {
        uint32_t  itemKey = 0;
        char      name[64] = "";
        long      count = 0;
        long long totalCopper = 0;
    };

    struct SessionStats
    {
        DWORD     startedAtMs = 0;
        long      totalItems = 0;
        long long totalValueCopper = 0;
        int       newDiscoveries = 0;
        int       topCount = 0;
        TopLootRow top[8] = {};
    };

    struct DepletedNode
    {
        float    x = 0.0f, y = 0.0f, z = 0.0f;
        uint32_t harvestedAtMs = 0;
        uint32_t estRespawnMs  = 180000;
        uint8_t  kind = 0; // 0=plant/other, 1=ore, 2=wood
        char     name[48] = "";
    };

    struct SkippedAuditRow
    {
        uint32_t itemKey = 0;
        char     name[48] = "";
        char     reason[48] = "";
        DWORD    whenMs = 0;
    };

    void Start();          // spawns the worker; safe to call once per process
    void Stop();
    void OnGameTick();     // called by the pump hook on the game thread
    // Called on the game's server thread either side of its parse of a body
    // search. Before: true when this search is one to watch, having read the
    // bag. After: what the search paid that the rules refuse goes back on the
    // ground. DROP.md.
    bool SearchParse(uintptr_t sender, uint32_t target, bool after);
    // The same either side of its parse of a pick-up request, for a container
    // this mod opened in the last ten seconds with DropRefusedChests on.
    // Every other pick-up returns false at once without a word. Issue #89.
    bool ChestParse(uintptr_t sender, uint32_t target, bool after, uint8_t mode = 0);
    // The same either side of its parse of a discard, the request a drop by
    // hand raises. Before: reads the slot and tells the scan to expect the
    // item on the ground at `at`, the world position the payload names, or
    // where the player stands when `at` is null. After:
    // says in the log whether it left the bag. The scan leaves it there.
    bool HandDropParse(uintptr_t sender, uint16_t key, uint16_t slot, long long amount, const float* at, bool after);
    // Whether a pet is reaching for something the player dropped by hand.
    // 0 no, 1 the scan recognised the entity, 2 its instance id is one a
    // discard registered, which holds before the scan has seen the object.
    // Game thread. Fills the entity id and the item's name when it can.
    int  HandDroppedForPet(uintptr_t ent, uint32_t* eid, char* name, size_t n);

    Status GetStatus();
    int  CopyNearby(Nearby* out, int max);
    int  CopyRecent(Recent* out, int max);
    long SessionCount(int action);   // per events::Action, items taken this session
    SessionStats GetSessionStats();
    void ResetSessionStats();
    guards::AutoSellSummary GetLastAutoSellSummary();
    int  CopyDepletedNodes(DepletedNode* out, int max);
    int  CopySkippedAudit(SkippedAuditRow* out, int max);

    // Ask the item rules about a bare entity, for the pet-looting condition
    // to consult before the pet reaches for anything. 2 refuse (hand-only
    // quest-lock), 1 refuse (item rules), 0 allow, -1 no identity to judge. Game thread, cheap: one component walk and one
    // table lookup, no scan state touched. Fills `name` when it can.
    int  JudgeEntityForPet(uintptr_t ent, char* name, size_t n);

    // What this entity is, in one phrase, for a log line written from a hook
    // that has nothing but a pointer. Game thread. Names the item when the
    // thing carries item data and falls back to the prefab.
    void DescribeEntity(uintptr_t ent, char* out, size_t n);

    // What the loot engine was doing, for the crash handler to print beside the
    // faulting address. Reads plain statics and takes no lock: it is called
    // from a vectored exception handler, on whatever thread has just died, and
    // a lock that thread already holds would turn a crash report into a hang.
    void DescribeEngineState(char* out, size_t n);

    void RequestBurst();             // loot everything allowed in range once
    void ForgetLearned();            // clear the learned node yields (file too)
    void SetAuto(bool on);           // same as Config.enabled, saved
    void SetLootOwned(bool on);      // same as Config.lootOwned, saved, and drops the cached verdicts

    // Playthrough profile tracking gate & sync-epoch reset.
    // While paused, additive Checklist marks, live OpenedChests auto-marks, and auto MapPins
    // are blocked while looting and live inventory bag/storage UI counts remain responsive.
    void SetTrackingPaused(bool paused);
    bool IsTrackingPaused();
    bool WasAutoPausedBySaveChange();
    void ClearSaveChangeAutoPause();
    void ResetTrackingSyncCaches();
}

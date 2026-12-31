#include "hooks.h"

#include <Windows.h>
#include <intrin.h>
#include <cstring>

#include "auditguards.h"
#include "bucketcap.h"
#include "compat_resolve.h"
#include "discardlayout.h"
#include "engine.h"
#include "farhook.h"
#include "events.h"
#include "game.h"
#include "mem.h"
#include "offsets_cache.h"
#include "signatures.h"
#include "../core/itemdb.h"
#include "../core/log.h"
#include "../core/mod.h"
#include "../core/settings.h"
#include "../core/state.h"
#include "../core/text.h"

namespace ml::loot::hooks
{
    // Unknown-arity targets are declared with eight integer arguments so any
    // stack arguments the game passes are copied through to the original.
    typedef uint64_t (*Fn8)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
    typedef void* (*FnWorldMapDtor)(void*, uint32_t);
    typedef void  (*FnWorldMapUpdate)(void*, float);
    typedef void     (*FnEnqueue)(void* q, void* ev, void* desc, uint64_t z);
    typedef uint64_t (*FnOwn)(void* ctx, void* me, void* target, void* tag, uint64_t a5, uint64_t a6);

    static Fn8       oMove = nullptr,  oArea = nullptr, oArm = nullptr;
    static Fn8       oInitBuckets = nullptr, oApplyInvExpand = nullptr, oSetInvExpand = nullptr;
    static Fn8       oServerExpandInvItem = nullptr, oServerApplyExpandMem = nullptr, oHolderExpandInv = nullptr;
    static Fn8       oHolderExpandSlotNoLock = nullptr;
    static std::atomic<uint16_t> g_bagBucketType{ 0xFFFF };
    static ml::loot::PlayerHolderSet g_playerHolders;
    static SRWLOCK g_capSkipLock = SRWLOCK_INIT;
    static uintptr_t g_capSkipped[8] = {};
    static int g_capSkippedN = 0;
    static SRWLOCK g_capStateLock = SRWLOCK_INIT;
    static ml::loot::VanillaBucketCapCache g_vanillaCaps;
    static ml::loot::PendingPlayerHolderCache g_pendingHolders;

    static void WarnIfBucketExpandsCorrupt(uintptr_t bk, uint16_t btype,
                                           uint16_t cap, uint16_t reqExp, uint16_t exp)
    {
        if (exp <= ml::loot::kMaxPlausibleExpands) return;
        bool warn = false;
        AcquireSRWLockExclusive(&g_capStateLock);
        warn = g_vanillaCaps.MarkCorruptWarned(bk);
        ReleaseSRWLockExclusive(&g_capStateLock);
        if (warn)
            LOG("[inv] WARNING: bucket %p (t%u) has corrupted expands (+0x18=%u, +0x16=%u, +0x14=%u); leaving +0x18 untouched",
                reinterpret_cast<void*>(bk), static_cast<unsigned>(btype),
                static_cast<unsigned>(exp), static_cast<unsigned>(reqExp), static_cast<unsigned>(cap));
    }

    static void RecordHolderVanillaCaps(void* holderOrComponent, bool overwriteExisting)
    {
        const uintptr_t holder = reinterpret_cast<uintptr_t>(holderOrComponent);
        if (!ml::loot::detail::PlausiblePtr(holder)) return;
        uintptr_t barr = 0;
        uint32_t bn = 0;
        if (!ml::loot::detail::SafeReadPtr(holder + ml::sig::kOff_Inv_Buckets, &barr) ||
            !ml::loot::detail::SafeRead32(holder + ml::sig::kOff_Inv_BucketN, &bn) ||
            bn == 0 || bn > 64)
            return;

        for (uint32_t i = 0; i < bn; ++i)
        {
            uintptr_t bk = 0;
            if (!ml::loot::detail::SafeReadPtr(barr + 8ull * i, &bk)) continue;
            uint16_t btype = 0xFFFF, cap = 0, reqExp = 0, exp = 0, setExp = 0;
            ml::loot::detail::SafeRead16(bk + ml::sig::kOff_Bucket_Type, &btype);
            if (!ml::loot::detail::SafeRead16(bk + ml::sig::kOff_Bucket_Cap, &cap)) continue;
            ml::loot::detail::SafeRead16(bk + ml::loot::kOff_Bucket_ReqExpands, &reqExp);
            ml::loot::detail::SafeRead16(bk + ml::sig::kOff_Bucket_Expands, &exp);
            ml::loot::detail::SafeRead16(bk + ml::loot::kOff_Bucket_SetExpands, &setExp);
            WarnIfBucketExpandsCorrupt(bk, btype, cap, reqExp, exp);

            uint16_t baseSlots = 0, maxCap = 0;
            const bool hasInvInfo = (btype != 0xFFFF) && game::LookupInvInfoCaps(btype, &baseSlots, &maxCap);
            const uint16_t effExp = ml::loot::EffectiveBucketExpands(exp, setExp);
            uint16_t safeVanilla = 0;
            if (ml::loot::ComputeSafeVanillaBaseline(cap, effExp, hasInvInfo, baseSlots, maxCap, &safeVanilla))
            {
                AcquireSRWLockExclusive(&g_capStateLock);
                if (overwriteExisting) g_vanillaCaps.Set(bk, safeVanilla);
                else                   g_vanillaCaps.RecordIfMissing(bk, safeVanilla);
                ReleaseSRWLockExclusive(&g_capStateLock);
            }
        }
    }

    static void LogCapSkippedOnce(const char* what, uintptr_t ptr,
                                  uint32_t ownerEid = 0, uint32_t wantEid = 0)
    {
        bool logIt = false;
        AcquireSRWLockExclusive(&g_capSkipLock);
        bool seen = false;
        for (int i = 0; i < g_capSkippedN; ++i)
            if (g_capSkipped[i] == ptr) { seen = true; break; }
        if (!seen && g_capSkippedN < 8)
        {
            g_capSkipped[g_capSkippedN++] = ptr;
            logIt = true;
        }
        ReleaseSRWLockExclusive(&g_capSkipLock);
        if (logIt)
        {
            if (ownerEid || wantEid)
                LOG("[cap] skipped non-player holder %p (owner=%08X, want=%08X) in %s",
                    reinterpret_cast<void*>(ptr), ownerEid, wantEid, what);
            else
                LOG("[cap] skipped non-player holder/bucket %p in %s",
                    reinterpret_cast<void*>(ptr), what);
        }
    }
    static FnWorldMapDtor oWorldMapDtor = nullptr;
    static FnWorldMapUpdate oWorldMapUpdate = nullptr;
    static FnWorldMapDtor oWarehouseDtor = nullptr;
    static FnWorldMapUpdate oWarehouseUpdate = nullptr;
    static Fn8       oWarehouseOpen = nullptr, oWarehouseClose = nullptr;
    static uintptr_t g_warehouse2Vt = 0;
    static uintptr_t g_worldMapUpdateSlot = 0;
    static uintptr_t g_warehouse2UpdateSlot = 0;
    static uintptr_t g_warehouse2OpenSlot = 0;
    static uintptr_t g_warehouse2CloseSlot = 0;
    static FnEnqueue oEnq  = nullptr;
    static FnOwn     oOwn  = nullptr;

    static const char* g_pump = "none";
    static volatile LONG g_pumpTicks = 0, g_lastPumpAt = 0;
    static volatile LONG g_ownCalls = 0, g_armCalls = 0, g_armMode = -1;
    // Set while the mod is inside the game's arming routine, so the detour can
    // tell our call from the game's. Thread local because arming runs on the
    // game thread while the scan runs on the worker.
    static thread_local int t_selfArm = 0;
    // The mod's own image, so a pointer that lives in it is never mistaken for
    // one of the game's objects.
    static uintptr_t g_selfLo = 0, g_selfHi = 0;
    static bool InSelf(uintptr_t a)
    {
        if (!g_selfLo)
        {
            MEMORY_BASIC_INFORMATION mbi{};
            if (VirtualQuery(reinterpret_cast<void*>(&g_selfLo), &mbi, sizeof mbi))
            {
                const uintptr_t base = reinterpret_cast<uintptr_t>(mbi.AllocationBase);
                const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
                const auto* nt  = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
                g_selfLo = base;
                g_selfHi = base + nt->OptionalHeader.SizeOfImage;
            }
        }
        return g_selfLo && a >= g_selfLo && a < g_selfHi;
    }
    // A pointer worth remembering from one of the game's calls.
    static bool Foreign(uint64_t a)
    {
        const uintptr_t p = static_cast<uintptr_t>(a);
        return mem::Plausible(p) && !InSelf(p);
    }

    void SelfArmBegin() { ++t_selfArm; }
    void SelfArmEnd()   { if (t_selfArm) --t_selfArm; }

    static thread_local int t_selfSend = 0;
    void SelfSendBegin() { ++t_selfSend; }
    void SelfSendEnd()   { if (t_selfSend) --t_selfSend; }
    bool SelfSending()   { return t_selfSend != 0; }
    static volatile LONG64 g_armCtx = 0, g_armA3 = 0;
    static ArmSeen g_armSeen[64]; static volatile LONG g_armSeenN = 0;
    static volatile LONG g_ownCaptured = 0;
    static void* g_ownCtx = nullptr;
    static void* g_ownTag = nullptr;
    static bool  g_enqueuePump = false;

    static void Pump()
    {
        InterlockedIncrement(&g_pumpTicks);
        InterlockedExchange(&g_lastPumpAt, static_cast<LONG>(GetTickCount()));
        events::OnGameThreadTick();
        loot::OnGameTick();
    }

    static uint64_t hkMove(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7, uint64_t a8)
    {
        const uint64_t r = oMove(a1, a2, a3, a4, a5, a6, a7, a8);
        Pump();
        return r;
    }

    // Issue #32 probe. The game's inventory delete routine, logged in and out
    // so a delete this mod sends says where it was refused. rcx is the
    static uint64_t hkArea(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7, uint64_t a8)
    {
        // Runs thousands of times a second; pump at most once every 8 ms.
        static volatile LONG s_last = 0;
        const LONG now = static_cast<LONG>(GetTickCount());
        if (now - InterlockedCompareExchange(&s_last, 0, 0) >= 8) { InterlockedExchange(&s_last, now); Pump(); }
        return oArea(a1, a2, a3, a4, a5, a6, a7, a8);
    }

    static thread_local int t_enqueueDepth = 0;
    struct ScopedEnqueueDepth
    {
        int& depth;
        explicit ScopedEnqueueDepth(int& d) : depth(d) { ++depth; }
        ~ScopedEnqueueDepth() { --depth; }
    };

    static void hkEnqueue(void* q, void* ev, void* desc, uint64_t z)
    {
        ScopedEnqueueDepth depthGuard(t_enqueueDepth);
        const bool isSelf = (t_selfSend != 0);
        // Capture ev+0x50 BEFORE oEnq: on same-lane synchronous dispatch, oEnq
        // frees `ev` before returning (and hands ownership off on async paths).
        uint32_t who = 0;
        const bool hasPlayerWho =
            mem::Read32(reinterpret_cast<uintptr_t>(ev) + 0x50, &who) &&
            (who >> 24) == game::kTagPlayer;
        // Ours is not news. Only what the game raises is worth recording.
        if (!isSelf) events::SpyEnqueue(reinterpret_cast<uintptr_t>(ev));
        oEnq(q, ev, desc, z);
        // Fallback pump ONLY when no primary tick hook (hkMove/hkArea) is
        // installed, never re-entrantly (t_enqueueDepth > 1), and never on our
        // own enqueued events. Avoids running Drain/RefreshHolder/cap hooks
        // mid-dispatch during dialogues, quest turn-ins, or area transitions.
        if (!g_enqueuePump || t_enqueueDepth > 1 || isSelf || t_selfSend != 0 || !hasPlayerWho)
            return;
        if (events::OnGameThread() || !events::SelfTested()) Pump();
    }

    static DWORD g_startedAt = GetTickCount();

    static volatile LONG g_gamePlayerEid = 0;
    uint32_t PlayerEidFromGame() { return static_cast<uint32_t>(InterlockedCompareExchange(&g_gamePlayerEid, 0, 0)); }

    static uint64_t hkOwn(void* ctx, void* me, void* target, void* tag, uint64_t a5, uint64_t a6)
    {
        const LONG n = InterlockedIncrement(&g_ownCalls);
        const uint64_t r = oOwn(ctx, me, target, tag, a5, a6);
        uint32_t eid = 0, teid = 0;
        const bool playerArg = mem::Read32(reinterpret_cast<uintptr_t>(me) + 0x60, &eid) && (eid >> 24) == game::kTagPlayer;
        // The game asks this question on behalf of the character it considers
        // the player, so this argument settles who that is. The engine picks
        // the first player-tagged actor it enumerates, which is a guess, and
        // with a party behind you it is often the wrong one.
        if (playerArg) InterlockedExchange(&g_gamePlayerEid, static_cast<LONG>(eid));
        mem::Read32(reinterpret_cast<uintptr_t>(target) + 0x60, &teid);
        // Why capture waits is worth knowing: a call with a null context or
        // tag does not count, and neither does one that is not about the
        // player until thirty have gone by.
        static int s_early = 0;
        if (!InterlockedCompareExchange(&g_ownCaptured, 0, 0) && s_early < 12)
        {
            ++s_early;
            LOG("[owner] call %ld before capture: ctx %s, tag %s, subject is %s", n,
                ctx ? "set" : "null", tag ? "set" : "null", playerArg ? "the player" : "someone else");
        }

        // Does the context the game passed match what the chain from the actor
        // gives? If it does, a later build can work the context out at load and
        // stop making everyone wait. Observation only: nothing here uses it.
        if (ctx && me)
        {
            constexpr unsigned kCtxHolder = 0x68, kCtxField = 0x120;
            const uintptr_t holder = mem::Deref(reinterpret_cast<uintptr_t>(me), kCtxHolder);
            const uintptr_t derived = holder ? mem::Deref(holder, kCtxField) : 0;
            static int s_cmp = 0;
            if (s_cmp < 6)
            {
                ++s_cmp;
                LOG("[owner] context chain check: game passed %p, actor+0x68+0x120 gives %p, %s",
                    ctx, reinterpret_cast<void*>(derived),
                    derived == reinterpret_cast<uintptr_t>(ctx) ? "MATCH" : "different");
            }
        }

        if (ctx && tag && (playerArg || n > 30))
        {
            // Follow the game's latest context: it is what the game itself is
            // using right now, so it cannot go stale on us.
            const bool changed = ctx != g_ownCtx || tag != g_ownTag;
            g_ownCtx = ctx; g_ownTag = tag;
            if (!InterlockedCompareExchange(&g_ownCaptured, 0, 0))
            {
                InterlockedExchange(&g_ownCaptured, 1);
                LOG_OK("[owner] ownership check armed after %ld call(s) and %lu ms (%s). Until now nothing could be looted.",
                       n, static_cast<unsigned long>(GetTickCount() - g_startedAt),
                       playerArg ? "player argument confirmed" : "after 30 calls, unconfirmed");
            }
            else if (changed) { static int s_chg = 0; if (s_chg < 10) { ++s_chg; LOG("[owner] oracle context changed (call %ld)", n); } }
        }
        // The game's own verdicts, for comparison with ours in the log.
        static int s_logged = 0;
        if (s_logged < 40) { ++s_logged; LOG("[owner] game asked: target %08X a5 %llu -> %s (%llu)", teid, static_cast<unsigned long long>(a5), (r & 0xFF) ? "STEAL" : "take", static_cast<unsigned long long>(r & 0xFF)); }
        return r;
    }

    // One line per distinct node-and-name pairing the game uses. The point is
    // to learn which trigger name an ore vein listens on, since the one the
    // mod reuses is only ever the last one it happened to overhear.
    static void NoteGameArm(uint64_t comp, uint64_t nameId, unsigned mode)
    {
        if (!Settings::Get().debugLog) return;
        static char s_seen[160][96];
        static int  s_n = 0;
        if (s_n >= 160) return;

        char path[192] = {};
        if (!game::NodePrefab(static_cast<uintptr_t>(comp), path, sizeof path)) return;
        // The basename is the part that identifies the node; the folder is
        // the same for everything in a family.
        const char* base = path;
        for (const char* p = path; *p; ++p) if (*p == '/' || *p == '\\') base = p + 1;

        char key[96];
        _snprintf_s(key, sizeof key, _TRUNCATE, "%.60s|%llX|%u", base,
                    static_cast<unsigned long long>(nameId), mode);
        for (int i = 0; i < s_n; ++i) if (strcmp(s_seen[i], key) == 0) return;
        _snprintf_s(s_seen[s_n++], sizeof s_seen[0], _TRUNCATE, "%s", key);
        LOG("[armname] the game armed %-46s with name %llX mode %u", base,
            static_cast<unsigned long long>(nameId), mode);
    }

    static uint64_t hkArm(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7, uint64_t a8)
    {
        // Our own call, coming back through the detour. Pass it straight
        // through: copying our arguments out and arming with them next time
        // is exactly the bug this guard exists for.
        if (t_selfArm) return oArm(a1, a2, a3, a4, a5, a6, a7, a8);

        const LONG n = InterlockedIncrement(&g_armCalls);
        InterlockedExchange(&g_armMode, static_cast<LONG>(a2 & 0xFF));
        // a4 is not an argument: the routine never reads it. It is kept only
        // because the register still holds whatever the caller last had there,
        // which has been useful for identifying who called. a3 is the one that
        // matters, a pointer to the name id being armed.
        if (Foreign(a4)) InterlockedExchange64(&g_armCtx, static_cast<LONG64>(a4));
        if (Foreign(a3)) InterlockedExchange64(&g_armA3, static_cast<LONG64>(a3));
        NoteGameArm(a1, a3, static_cast<unsigned>(a2 & 0xFF));
        if (n <= 8)
        {
            const char* cls = mem::RttiShort(static_cast<uintptr_t>(a1));
            const char* c3  = mem::Plausible(static_cast<uintptr_t>(a3)) ? mem::RttiShort(static_cast<uintptr_t>(a3)) : nullptr;
            const char* c4  = mem::Plausible(static_cast<uintptr_t>(a4)) ? mem::RttiShort(static_cast<uintptr_t>(a4)) : nullptr;
            uintptr_t owner = 0; mem::ReadPtr(static_cast<uintptr_t>(a1) + 0x08, &owner);
            LOG("[arm] game armed %s mode %u a3 %llX (%s) a4 %llX (%s) owner %llX%s (call %ld)", cls ? cls : "?", static_cast<unsigned>(a2 & 0xFF),
                static_cast<unsigned long long>(a3), c3 ? c3 : "no class", static_cast<unsigned long long>(a4), c4 ? c4 : "not an object",
                static_cast<unsigned long long>(owner), owner == static_cast<uintptr_t>(a4) ? " = a4" : "", n);
        }
        {
            const LONG k = InterlockedCompareExchange(&g_armSeenN, 0, 0);
            if (k < 64) { g_armSeen[k] = { static_cast<uintptr_t>(a4), static_cast<uintptr_t>(a3), static_cast<int>(a2 & 0xFF), GetTickCount() }; InterlockedExchange(&g_armSeenN, k + 1); }
        }
        return oArm(a1, a2, a3, a4, a5, a6, a7, a8);
    }

    // Breaking a vein means driving the game's own state machine: the swing
    // landing, then the break. The transition is what spawns the ore, so the
    // node empties itself through the game's own path and then disappears, the
    // way it does under a pickaxe.
    //
    // Most of an event record is opaque, so rather than build one the mod copies
    // one. The game fires both events at a vein the instant a pickaxe lands, and
    // the driver hook below keeps those records whole; the drive path then
    // replays one with only the node's own identity patched in. A vein mined by
    // hand teaches the mod, and until one is, a mostly empty record still drives
    // the transition correctly.
    static constexpr unsigned kRecSize = 0xE8;
    struct LearnedEvent { uint32_t id; unsigned char rec[kRecSize]; };
    static LearnedEvent g_learned[2] = {};
    static int g_learnedN = 0;

    // Only the two events the mod ever replays. Keeping everything filled the
    // table with unrelated events long before the player reached a vein.
    static bool WorthLearning(uint32_t id)
    {
        static uint32_t want[2] = {};
        if (!want[0])
        {
            want[0] = game::NameId("onattackimpulsecomplete");
            want[1] = game::NameId("onbreak");
        }
        return id == want[0] || id == want[1];
    }

    static void LearnEvent(uint32_t id, uintptr_t ev)
    {
        if (!id || !ev || !WorthLearning(id)) return;
        for (int i = 0; i < g_learnedN; ++i) if (g_learned[i].id == id) return;
        if (g_learnedN >= 2 || !mem::Readable(ev, kRecSize)) return;
        LearnedEvent& e = g_learned[g_learnedN];
        if (!mem::ReadBytes(ev, e.rec, kRecSize)) return;
        e.id = id;
        ++g_learnedN;
    }

    static const LearnedEvent* Learned(uint32_t id)
    {
        for (int i = 0; i < g_learnedN; ++i) if (g_learned[i].id == id) return &g_learned[i];
        return nullptr;
    }

    // The gimmick transition driver. Hooked to keep a trampoline the mod can
    // call, and to catch the two records worth copying on the way past.
    typedef uint64_t (__fastcall *FnStateDriver)(uintptr_t comp, uintptr_t ev,
                                                 uintptr_t instigator, uintptr_t outChanged);
    static FnStateDriver oStateDriver = nullptr;
    // Set when a drive faults. The detour stays installed and keeps calling
    // the trampoline for every other state change in the world, so the
    // trampoline is never cleared: a null there was a call through address 0
    // on the next gimmick anywhere.
    static volatile LONG g_driveOff = 0;
    bool DriveReady() { return oStateDriver && !InterlockedCompareExchange(&g_driveOff, 0, 0); }

    // Every gimmick state change in the world comes through here, and until now
    // it recorded two ids and said nothing. That is the one place a well's
    // bucket coming up full could show, because drawing water raises no event
    // through the queue at all: a manual draw six metres away produced not one
    // line, player-tagged or world-tagged.
    //
    // The ids are Jenkins hashes of lowercase names, so they cannot be read
    // back. They can be guessed at: hash a list of plausible words once and
    // report a match when one turns up. Three sightings per id, sixty-four
    // distinct ids for the session, debug log only.
    static const char* GuessStateName(uint32_t id)
    {
        // Not guesses. These are the state names the game declares, read out of
        // the .binarygimmick definitions with docs/investigations/
        // gimmick_states.py. All twelve well definitions declare Wait, Deactive,
        // Lock and Clear; eleven add GimmickOn; the winch part adds MinAngle and
        // the bucket arm adds PreGimmickOn and PreWait.
        //
        // Worth noticing what is absent. A vein has break and onbreak, and
        // breaking is how a vein ends. A well has Clear instead, and Clear is a
        // state with a way back to Wait, which is why drawing by hand leaves the
        // bucket where it is and the gather event does not.
        static const char* kWords[] = {
            // a well
            "wait", "deactive", "lock", "clear", "gimmickon",
            "minangle", "pregimmickon", "prewait",
            // a vein, for comparison in the same log
            "break", "onbreak", "gimmickoff",
        };
        static uint32_t s_hash[sizeof kWords / sizeof kWords[0]];
        static bool s_ready = false;
        if (!s_ready) { for (size_t i = 0; i < sizeof kWords / sizeof kWords[0]; ++i) s_hash[i] = game::NameId(kWords[i]); s_ready = true; }
        for (size_t i = 0; i < sizeof kWords / sizeof kWords[0]; ++i) if (s_hash[i] == id) return kWords[i];
        return nullptr;
    }

    static uint64_t __fastcall hkStateDriver(uintptr_t comp, uintptr_t ev,
                                             uintptr_t instigator, uintptr_t outChanged)
    {
        uint32_t evId = 0;
        if (ev && mem::Read32(ev, &evId)) LearnEvent(evId, ev);
        if (evId && Settings::Get().debugLog)
        {
            struct Slot { volatile LONG id; volatile LONG seen; };
            static Slot slots[64] = {};
            for (int i = 0; i < 64; ++i)
            {
                const LONG had = InterlockedCompareExchange(&slots[i].id, static_cast<LONG>(evId), 0);
                if (had != 0 && had != static_cast<LONG>(evId)) continue;
                const LONG n = InterlockedIncrement(&slots[i].seen);
                if (n <= 3)
                {
                    uint32_t target = 0; mem::Read32(ev + 0x20, &target);
                    const char* name = GuessStateName(evId);
                    LOG("[gstate] event %08X%s%s%s target %08X comp %llX sample %ld",
                        evId, name ? " (" : "", name ? name : "", name ? ")" : "",
                        target, static_cast<unsigned long long>(comp), n);
                }
                break;
            }
        }
        return oStateDriver(comp, ev, instigator, outChanged);
    }

    bool DriveGimmickEvent(uintptr_t comp, uint32_t eventId, uint32_t instigatorEid,
                           uintptr_t instigatorActor, uint32_t targetEid, const float* pos3)
    {
        if (!DriveReady() || !comp || !eventId) return false;
        if (!mem::Readable(comp, 0x400)) return false;

        // 0xE8 is the size the game's own allocator copies for one of these.
        __declspec(align(16)) unsigned char rec[kRecSize] = {};
        if (const LearnedEvent* l = Learned(eventId)) memcpy(rec, l->rec, kRecSize);

        *reinterpret_cast<uint32_t*>(rec + 0x00) = eventId;
        *reinterpret_cast<uint32_t*>(rec + 0x10) = instigatorEid;
        *reinterpret_cast<uint32_t*>(rec + 0x14) = instigatorEid;
        *reinterpret_cast<uint32_t*>(rec + 0x20) = targetEid;
        if (pos3)
        {
            *reinterpret_cast<float*>(rec + 0x30) = pos3[0];
            *reinterpret_cast<float*>(rec + 0x34) = pos3[1];
            *reinterpret_cast<float*>(rec + 0x38) = pos3[2];
        }

        // +0x08 is a 64-bit pointer to whatever the game was holding when the
        // record was captured, and that object may since have been freed. Null
        // is a case the game already handles, since its own spawn events send
        // one; a dangling pointer is a crash.
        uintptr_t ctx = 0;
        memcpy(&ctx, rec + 0x08, sizeof ctx);
        if (ctx && !mem::Readable(ctx, 0x08)) memset(rec + 0x08, 0, sizeof ctx);

        // The driver's third argument is the instigator actor, which the chart's
        // SetTargetActor uses to record who is working the node. Passing null
        // leaves it with nobody to set.
        const uintptr_t subject =
            (instigatorActor && mem::Readable(instigatorActor, 0x80)) ? instigatorActor : 0;

        // A picture of the component before we touch it, so a fault can say
        // whether the object was already dead rather than leaving it to be
        // argued about backwards from a log a day later. Issue #35.
        //
        // Taken here on purpose. Everything read is the caller's own argument
        // and memory the game owns, so there is no cross-thread read of any of
        // the engine's own bookkeeping: g_seen and the rest belong to the scan
        // worker and this runs on the game thread.
        //
        // RTTI is the strong signal. A live gimmick component names itself
        // through its vtable. A freed one has had that memory reused, so the
        // name comes back null or as something absurd, and that single line
        // separates "the pointer went stale" from "the game faulted on its own
        // business" without any further guessing.
        char shape[192] = "";
        {
            const char* rtti = mem::RttiShort(comp);
            uintptr_t vt = 0;
            const bool hasVt = mem::ReadPtr(comp, &vt);
            unsigned char head[16] = {};
            const bool readable = mem::Readable(comp, 0x400);
            const bool got = mem::ReadBytes(comp, head, sizeof head);
            int w = snprintf(shape, sizeof shape, "comp %p rtti %s vt %s+0x%llX readable %d",
                             reinterpret_cast<void*>(comp), rtti ? rtti : "(none)",
                             (hasVt && mem::InImage(vt)) ? "img" : "raw",
                             static_cast<unsigned long long>((hasVt && mem::InImage(vt)) ? mem::Rva(vt) : vt),
                             readable ? 1 : 0);
            if (got)
            {
                w += snprintf(shape + w, sizeof shape - w, " head");
                for (int i = 0; i < 8 && w < static_cast<int>(sizeof shape) - 4; ++i)
                    w += snprintf(shape + w, sizeof shape - w, " %02X", head[i]);
            }
        }

        // And the picture decides whether the call happens at all. Every good
        // drive in every log on hand, 25 of them, names
        // ClientGimmickActorComponent (or matches its cached vtable on
        // RTTI-stripped builds); riquea's two faults on 30 September 2026
        // named nothing and MovementExpansion. Catching the fault inside the
        // game's driver does not save the process, because the driver dies
        // holding its own state and the thread faults again executing address
        // 0, so a component that is not a gimmick is refused here, before
        // anything is called, and driving stays on for everything else.
        if (!game::IsGimmickComponent(comp))
        {
            static volatile LONG s_refused = 0;
            if (InterlockedIncrement(&s_refused) <= 10)
                LOG("[drive] refused event %08X at target %08X: the object is no longer a gimmick "
                    "component (%s), so it was freed after the drive was queued", eventId, targetEid, shape);
            return false;
        }

        bool changed = false;
        // Straight to the trampoline: going back through the detour would only
        // watch the mod talk to itself.
        __try
        {
            oStateDriver(comp, reinterpret_cast<uintptr_t>(rec), subject,
                         reinterpret_cast<uintptr_t>(&changed));
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            // One fault is enough: never drive again this session. The cost of
            // being wrong the other way is the game's own state machine walking
            // off a freed object, which is how issue #35 killed a process.
            //
            // Say so where the player can see it, though. Silently switching
            // off ore breaking and well drawing for the rest of a session, with
            // one line in a log nobody has open, reads as the mod quietly
            // getting worse rather than as something that went wrong once.
            LOG_ERR("[drive] exception 0x%08X driving event %08X at target %08X. Breaking ore "
                    "veins and drawing wells are off for the rest of this session; restart the "
                    "game to get them back. Everything else keeps working.",
                    GetExceptionCode(), eventId, targetEid);
            LOG_ERR("[drive] the object as it was just before the call: %s", shape);
            LOG_ERR("[drive] if the rtti above is not a gimmick component, the pointer was stale "
                    "and issue #35 is a lifetime problem. If it names one, the fault is inside "
                    "the game's own driver on a live object and #35 is something else.");
            State::Get().Notify(TR("CrimsonQoL: ore breaking is off for this session, restart to restore it"), 6000);
            InterlockedExchange(&g_driveOff, 1);
            return false;
        }
        // A few good ones for comparison, so the faulting line has something to
        // be read against instead of standing alone.
        if (Settings::Get().debugLog)
        {
            static volatile LONG s_shown = 0;
            if (InterlockedIncrement(&s_shown) <= 5)
                LOG("[drive] ok, event %08X at target %08X: %s", eventId, targetEid, shape);
        }
        return changed;
    }

    static bool Hook(const char* what, uintptr_t target, void* detour, void** original);

    // Paying the mining tool bonus the mod cannot earn.
    //
    // A vein pays more when a good tool swings at it. The mod does not swing:
    // it drives the node's own break sequence, and measurement showed that
    // makes the game walk one drop row where a real swing walks two. On a
    // refined drill, three ore by hand and one from the mod, every time. Both
    // inputs to the count were byte-identical in each case, so nothing about
    // the player or the vein was different. Only the number of rows.
    //
    //   count(rcx = instigator object, rdx = vein component, r8d = collect key)
    //     rcx null      -> 1
    //     player term    [rcx+0x68] -> +0x20 -> table at +0x3E8, keyed by key
    //     vein term      [rdx+0x68] -> +0x30 -> +0x1A0, gated on [[rdx+0x88]+1] == 7
    //     scaled by a million, rolled, returns rbx + setl + 1
    //
    // Rather than forge a swing, tell the game the vein is worth more and let
    // its own drop path spawn the difference. The mod never copies an item and
    // never writes to a save; the game spawns ore the way it always does, and
    // the mod picks it off the ground the way it always does.
    //
    // Only ever applied to a vein this mod broke, inside a short window after
    // the break, so mining by hand is untouched and a bonus cannot stack on top
    // of one the game already paid.
    //
    // Found by its own bytes, like everything else the mod hooks. It used to
    // be a fixed RVA, on the reasoning that the exe has relocations stripped
    // and no ASLR, so an RVA is an address. True within one build and useless
    // across two: the 1.0.0.2850 patch of 11 September 2026 moved the function
    // from +0xE0AD9F0 to +0xE070B60, and the bonus turned itself off with a
    // line about the game probably having been updated. kSig_DropCount had
    // been written for this function and never wired up; it still matches, in
    // exactly one place, on both builds. The pattern covers the prologue and
    // the null-instigator early-out, so matching it is the prologue check.

    using CountFn = uint32_t(__fastcall*)(uintptr_t, uintptr_t, uint32_t);
    static CountFn oCount = nullptr;

    // When the mod last drove a break. The drop resolves after the drive
    // returns, so a flag held only for the call never covers it; a timestamp
    // does. Two seconds is far longer than the gap measured between a break
    // and its count, and far shorter than a player could hand-mine in.
    static volatile LONG g_lastDriveAt = 0;
    void MarkOurBreak(bool on)
    {
        if (on) InterlockedExchange(&g_lastDriveAt, static_cast<LONG>(GetTickCount()));
    }
    static bool DrivenRecently()
    {
        const LONG at = InterlockedCompareExchange(&g_lastDriveAt, 0, 0);
        return at != 0 && (static_cast<LONG>(GetTickCount()) - at) < 2000;
    }

    static uint32_t __fastcall hkCount(uintptr_t instigator, uintptr_t vein, uint32_t key)
    {
        // No _ReturnAddress here and no <intrin.h> at the top of this file.
        // Reading the return address in this detour broke controller press and
        // hold in the game, and this file holds every hook the mod installs,
        // including the movement tick the engine is pumped from.
        uint32_t n = oCount ? oCount(instigator, vein, key) : 0;

        // Nothing atomic and nothing read on the common path: this is called
        // tens of thousands of times a second, and an atomic here alone was
        // enough to cost frames.
        const int bonus = Settings::Get().oreBonus;
        if (bonus > 0 && key != 0 && DrivenRecently())
        {
            n += static_cast<uint32_t>(bonus);
            static volatile LONG s_said = 0;
            if (InterlockedIncrement(&s_said) <= 5)
                LOG("[ore] vein the mod broke paid %u, plus %d for the tool bonus you set.",
                    n - static_cast<uint32_t>(bonus), bonus);
        }

#ifdef ML_YIELD_PROBE
        if (key != 0 || n != 1 || DrivenRecently())
        {
            static volatile LONG s_probe = 0;
            if (InterlockedIncrement(&s_probe) <= 200)
            {
                uintptr_t pA = 0, pB = 0, vA = 0, vB = 0, gateObj = 0;
                uint64_t  pTerm = 0, pCount = 0, vTerm = 0;
                uint8_t   gate = 0xFF;
                if (instigator && mem::ReadPtr(instigator + 0x68, &pA) && pA)
                {
                    mem::ReadPtr(pA + 0x20, &pB);
                    if (pB) { mem::Read64(pB + 0x3E8, &pTerm); mem::Read64(pB + 0x3F0, &pCount); }
                }
                if (vein && mem::ReadPtr(vein + 0x68, &vA) && vA)
                {
                    mem::ReadPtr(vA + 0x30, &vB);
                    if (vB) mem::Read64(vB + 0x1A0, &vTerm);
                }
                if (vein && mem::ReadPtr(vein + 0x88, &gateObj) && gateObj)
                    mem::Read8(gateObj + 1, &gate);
                LOG("[yield] %s paid %u | key %u | vein %p | player[+0x3E8]=%llu [+0x3F0]=%llu | "
                    "vein[+0x1A0]=%llu gate=%02X",
                    DrivenRecently() ? "MOD  " : "HAND ", n, key,
                    reinterpret_cast<void*>(vein),
                    static_cast<unsigned long long>(pTerm),
                    static_cast<unsigned long long>(pCount),
                    static_cast<unsigned long long>(vTerm), gate);
            }
        }
#endif
        return n;
    }

    // Class multipliers, issue #28. The count above is called once per drop
    // row that survives the game's filters, and its answer is how many times
    // the spawn loop runs for that row, so multiplying it makes the game spawn
    // more of that row's item through its own path. No take is sent twice and
    // nothing already in the world is copied.
    //
    // The count is told only the collect key, never the item, so the row has
    // to come from the caller. Read on exe 1.0.0.3663: the drop row walk
    // (+0x19B24CA) loads the row out of [r14] and the second walk (+0x233CA20)
    // out of [rdi], both callee-saved, so both still hold it when the count is
    // entered. The row's u8 at +0x60 is its kind, 0 for an item, and its u16
    // at +0x38 is then the iteminfo row: the spawn at +0x1CB0290 passes that
    // u16 to +0x3DAF10, which indexes the iteminfo global the mod already
    // reads at +0x7246370. The third caller, the probabilistic bonus list at
    // +0x25233D8, keeps its row elsewhere, and its rows carry key 0 on every
    // vein measured, so it is left alone.
    //
    // C++ cannot read a register, so the detour is a stub of three
    // instructions in front of hkCountRow: rdi into a TLS slot, r14 into r9 as
    // a fourth argument (the count takes three, and r9 is volatile), then a
    // jump. A row is believed only when its own collect key is the one the
    // count was asked about and its kind byte says item.

    static volatile LONG g_lastGatherAt = 0;
    void MarkOurGather()
    {
        InterlockedExchange(&g_lastGatherAt, static_cast<LONG>(GetTickCount()));
    }
    static bool GatheredRecently()
    {
        const LONG at = g_lastGatherAt;
        return at != 0 && (static_cast<LONG>(GetTickCount()) - at) < 2000;
    }

    static SRWLOCK g_multLock = SRWLOCK_INIT;
    static std::map<std::string, int> g_mult;
    static bool  g_multHooked = false;
    static DWORD g_rdiSlot = TLS_OUT_OF_INDEXES;
    bool ClassMultipliersHooked() { return g_multHooked; }

    static std::string DescribeMult(const std::map<std::string, int>& m)
    {
        std::string s;
        for (const auto& kv : m)
        {
            if (!s.empty()) s += ", ";
            s += kv.first; s += " x"; s += std::to_string(kv.second);
        }
        return s.empty() ? std::string("none") : s;
    }

    void PublishClassMultipliers(const std::map<std::string, int>& mult)
    {
        AcquireSRWLockShared(&g_multLock);
        const bool same = g_mult == mult;
        ReleaseSRWLockShared(&g_multLock);
        if (same) return;
        AcquireSRWLockExclusive(&g_multLock);
        g_mult = mult;
        ReleaseSRWLockExclusive(&g_multLock);
        LOG("[mult] class multipliers now %s%s", DescribeMult(mult).c_str(),
            g_multHooked ? "" : ". The drop count went in without them this launch, so they start at the next one.");
    }

    // -1 when the holder does not lead to a row for this key, -2 when it does
    // and the row is not an item, else the iteminfo row.
    static int DropRowItem(uintptr_t holder, uint32_t key, uint8_t* kindOut)
    {
        uintptr_t rd = 0;
        uint32_t k = 0;
        uint8_t kind = 0xFF;
        uint16_t row = 0xFFFF;
        if (!holder || !mem::ReadPtr(holder, &rd)) return -1;
        if (!mem::Read32(rd + 0xC, &k) || k != key) return -1;
        if (!mem::Read8(rd + 0x60, &kind)) return -1;
        *kindOut = kind;
        if (kind != 0) return -2;
        if (!mem::Read16(rd + 0x38, &row) || row == 0xFFFF) return -1;
        return row;
    }

    static uint32_t __fastcall hkCountRow(uintptr_t instigator, uintptr_t vein, uint32_t key, uintptr_t r14)
    {
        const uint32_t n = hkCount(instigator, vein, key);
        // Key 0 is the bonus list and every gimmick nobody gathers, tens of
        // thousands of calls a second, so it never reaches anything below.
        if (key == 0 || n == 0) return n;
        if (!DrivenRecently() && !GatheredRecently()) return n;

        uintptr_t rdi = 0;
        if (g_rdiSlot < 64)
            rdi = reinterpret_cast<uintptr_t*>(reinterpret_cast<uint8_t*>(NtCurrentTeb()) + 0x1480)[g_rdiSlot];
        uint8_t kind = 0xFF;
        const char* via = "row walk";
        int row = DropRowItem(r14, key, &kind);
        if (row == -1) { row = DropRowItem(rdi, key, &kind); via = "second walk"; }
        if (row == -1)
        {
            LOG("[mult] key %08X paid %u from a node the mod worked, and neither register led to its row "
                "(r14 %p, rdi %p), so it was left as it was", key, n,
                reinterpret_cast<void*>(r14), reinterpret_cast<void*>(rdi));
            return n;
        }
        if (row == -2)
        {
            LOG("[mult] key %08X paid %u from a node the mod worked, through the %s, on a row of kind %u, which "
                "is not an item, so it was left as it was", key, n, via, kind);
            return n;
        }
        const Item* it = ItemDb::ByRow(row);
        if (!it)
        {
            LOG("[mult] key %08X paid %u from a node the mod worked, iteminfo row %d, which the item table does "
                "not know, so it was left as it was", key, n, row);
            return n;
        }
        if (it->klass == "dev" || it->HasTag("quest") || it->HasTag("important"))
        {
            LOG("[mult] %s (%s) paid %u from a node the mod worked and is a quest, important or dev item, so it "
                "is never multiplied", it->Label(), it->klass.c_str(), n);
            return n;
        }
        int m = 1;
        AcquireSRWLockShared(&g_multLock);
        const auto f = g_mult.find(it->klass);
        if (f != g_mult.end()) m = f->second;
        ReleaseSRWLockShared(&g_multLock);
        if (m < 2)
        {
            LOG("[mult] %s (%s) paid %u from a node the mod worked, through the %s; that class has no multiplier",
                it->Label(), it->klass.c_str(), n, via);
            return n;
        }
        if (m > 10) m = 10;
        const uint32_t out = n * static_cast<uint32_t>(m);
        LOG("[mult] %s (%s) paid %u from a node the mod worked, x%d makes %u, through the %s",
            it->Label(), it->klass.c_str(), n, m, out, via);
        return out;
    }

    // mov gs:[TlsSlots + 8*slot], rdi ; mov r9, r14 ; jmp [rip] ; dq hkCountRow
    static void* BuildRowStub()
    {
        uint8_t* p = static_cast<uint8_t*>(VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!p) return nullptr;
        size_t i = 0;
        const DWORD slot = TlsAlloc();
        if (slot != TLS_OUT_OF_INDEXES && slot < 64)
        {
            const uint32_t off = 0x1480 + slot * 8;
            const uint8_t mov[] = { 0x65, 0x48, 0x89, 0x3C, 0x25 };
            memcpy(p + i, mov, sizeof mov); i += sizeof mov;
            memcpy(p + i, &off, sizeof off); i += sizeof off;
            g_rdiSlot = slot;
        }
        else
        {
            if (slot != TLS_OUT_OF_INDEXES) TlsFree(slot);
            LOG_ERR("[mult] no TLS slot below 64 was free, so only the drop row walk can name an item");
        }
        const uint8_t r9[]  = { 0x4D, 0x89, 0xF1 };
        const uint8_t jmp[] = { 0xFF, 0x25, 0x00, 0x00, 0x00, 0x00 };
        memcpy(p + i, r9, sizeof r9); i += sizeof r9;
        memcpy(p + i, jmp, sizeof jmp); i += sizeof jmp;
        const uint64_t to = reinterpret_cast<uint64_t>(&hkCountRow);
        memcpy(p + i, &to, sizeof to);
        DWORD old = 0;
        if (!VirtualProtect(p, 64, PAGE_EXECUTE_READ, &old))
        {
            VirtualFree(p, 0, MEM_RELEASE);
            return nullptr;
        }
        FlushInstructionCache(GetCurrentProcess(), p, 64);
        return p;
    }

    static void InstallOreBonus()
    {
        const int bonus = Settings::Get().oreBonus;
        size_t hits = 0;
        const uintptr_t at = game::FindEntry(ml::sig::kSig_DropCount, &hits);
        if (!at)
        {
            LOG_ERR("[ore] the drop count function was not found (%d candidate patterns matched), so the "
                    "tool bonus is off this session. The game has probably been updated.",
                    static_cast<int>(hits));
            return;
        }
        // Installed whether or not there is a bonus set, because hkCount reads
        // the number on every call. That makes the slider take effect without a
        // restart, and it means the log always says what the setting was, which
        // is how the first round of this went missing: the number had been typed
        // into the wrong section of the ini, the hook quietly never installed,
        // and there was nothing in the log to say so either way.
        // The class multipliers ride on the same hook, through a stub that
        // reads the caller's registers. Only when the ini names one, so a
        // player who never sets a multiplier runs exactly the hook above.
        const std::map<std::string, int> mult = Settings::Snapshot().classMult;
        void* detour = reinterpret_cast<void*>(&hkCount);
        if (!mult.empty())
        {
            if (void* stub = BuildRowStub()) { detour = stub; g_multHooked = true; }
            else LOG_ERR("[mult] the register stub could not be built, so class multipliers are off this session");
        }
        if (Hook("ore count", at, detour, reinterpret_cast<void**>(&oCount)))
        {
            LOG("[ore] tool bonus hooked at +%llX, set to +%d. A vein this mod breaks pays that much "
                "more through the game's own drop path; mining by hand is untouched.",
                static_cast<unsigned long long>(at - mem::Game().base), bonus);
            if (g_multHooked)
            {
                AcquireSRWLockExclusive(&g_multLock);
                g_mult = mult;
                ReleaseSRWLockExclusive(&g_multLock);
                LOG("[mult] class multipliers hooked on the drop count, TLS slot %lu: %s. They apply to what a "
                    "node or vein the mod worked drops in the next two seconds; nothing on the ground, in a body "
                    "or in a carcass is multiplied.", static_cast<unsigned long>(g_rdiSlot), DescribeMult(mult).c_str());
            }
        }
        else
            g_multHooked = false;
        if (mult.empty())
            LOG("[mult] no class multiplier is set, so the drop count runs without them; one set in the menu "
                "starts at the next launch.");
    }

    // Said once a session, after the first loot hook goes in, so a log shows
    // the patch closed no handle while another thread was frozen (#241).
    static void NoteFreeze()
    {
        static bool said = false;
        if (said) return;
        said = true;
        LOG("[hook] patching froze %d other threads and closed %d handles only once every thread was running again",
            farhook::LastFrozen(), farhook::LastClosed());
    }

    static bool Hook(const char* what, uintptr_t target, void* detour, void** original)
    {
        if (!target) return false;
        // Another mod's jump already sits on the entry. The ordinary install
        // would refuse it as a relative branch, and its twelve-byte patch
        // would land on the spot that mod's own trampoline jumps back to.
        // MinHook is no way out: it needs a page within 1 GB of the target and
        // there is none near this image. So the jump is redirected through a
        // relay in the image's own padding, and ours then calls theirs.
        uint8_t first = 0;
        if (mem::Read8(target, &first) && first == 0xE9 && !mem::InImage(mem::RipAt(target, 5)))
        {
            char why[96];
            if (!farhook::InstallOverJump(what, target, detour, original, why, sizeof why))
            {
                LOG_ERR("[hook] %s: could not stack on the other mod's jump: %s", what, why);
                return false;
            }
            LOG("[hook] %s hooked at +0x%llX, stacked on another mod's jump", what, static_cast<unsigned long long>(mem::Rva(target)));
            NoteFreeze();
            return true;
        }
        // Or an absolute jump, the shape CDAutoLoot's fifteen-byte patch takes
        // and this mod's own does. Install would copy it into a trampoline and
        // run it from there, which works until that mod takes its patch back
        // and leaves the trampoline jumping into memory it has freed. Swapping
        // the address alone keeps both mods in the chain the same way the
        // relative case above does.
        if (const uintptr_t theirs = farhook::AbsJumpTarget(target); theirs && !mem::InImage(theirs))
        {
            char why[96];
            if (!farhook::InstallOverAbsJump(what, target, detour, original, why, sizeof why))
            {
                LOG_ERR("[hook] %s: could not stack on the other mod's patch: %s", what, why);
                return false;
            }
            LOG("[hook] %s hooked at +0x%llX, stacked on another mod's absolute jump to %p", what,
                static_cast<unsigned long long>(mem::Rva(target)), reinterpret_cast<void*>(theirs));
            NoteFreeze();
            return true;
        }
        char why[96];
        if (!farhook::Install(what, target, detour, original, why, sizeof why))
        {
            LOG_ERR("[hook] %s: %s", what, why);
            return false;
        }
        LOG("[hook] %s hooked at +0x%llX", what, static_cast<unsigned long long>(mem::Rva(target)));
        NoteFreeze();
        return true;
    }

    static void* hkWorldMapDtor(void* self, uint32_t flags)
    {
        ml::game::ForgetWorldMap(reinterpret_cast<uintptr_t>(self));
        return oWorldMapDtor(self, flags);
    }

    static void hkWorldMapUpdate(void* self, float dt)
    {
        ml::game::ObserveWorldMap(reinterpret_cast<uintptr_t>(self));
        if (oWorldMapUpdate) oWorldMapUpdate(self, dt);
    }

    static bool PatchVtableSlot(uintptr_t vtable, unsigned slotIdx, uintptr_t expectedTarget,
                                uintptr_t hookFn, uintptr_t* outOrig, uintptr_t* outSlotAddr);

    static bool IsExecInLoadedModule(uintptr_t addr, char* modOut, size_t modOutN)
    {
        if (modOut && modOutN) modOut[0] = '\0';
        if (!mem::Plausible(addr)) return false;
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery(reinterpret_cast<const void*>(addr), &mbi, sizeof mbi)) return false;
        if (mbi.State != MEM_COMMIT) return false;
        const DWORD execMask = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        if ((mbi.Protect & execMask) == 0 || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) return false;
        HMODULE hm = nullptr;
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                reinterpret_cast<LPCSTR>(addr), &hm) || !hm)
            return false;
        if (modOut && modOutN)
        {
            char path[MAX_PATH] = {};
            if (GetModuleFileNameA(hm, path, sizeof path))
            {
                const char* base = strrchr(path, '\\');
                strncpy_s(modOut, modOutN, base ? base + 1 : path, _TRUNCATE);
            }
        }
        return true;
    }

    struct ChainedVtableMatch
    {
        uintptr_t vtable = 0;
        uintptr_t dtor = 0;
        uintptr_t liveSlotFn = 0;
        bool chained = false;
        char chainedMod[MAX_PATH] = "";
    };

    static bool ResolveVtableWithChaining(const char* tag,
                                          const char* rttiName,
                                          unsigned slotIdx,
                                          uintptr_t expectedSlotFn,
                                          const char* slot0DtorSig,
                                          ChainedVtableMatch* out,
                                          int* outRttiCount,
                                          int* outMatchCount)
    {
        if (out) *out = {};
        if (outRttiCount) *outRttiCount = 0;
        if (outMatchCount) *outMatchCount = 0;
        if (!out || !expectedSlotFn || !slot0DtorSig) return false;

        uintptr_t vtables[16] = {};
        const int rttiCount = rttiName ? mem::FindVtablesByName(rttiName, vtables, 8) : 0;
        if (outRttiCount) *outRttiCount = rttiCount;

        int matching = 0;
        uintptr_t matchedVt = 0, matchedDtor = 0;
        auto probe = [&](const uintptr_t* tbl, int count, const char* src)
        {
            for (int i = 0; i < count; ++i)
            {
                uintptr_t slotFn = 0, slot0 = 0;
                const bool hasSlot = mem::ReadPtr(tbl[i] + slotIdx * sizeof(uintptr_t), &slotFn);
                const bool hasSlot0 = mem::ReadPtr(tbl[i], &slot0);
                LOG("[%s probe] %s table %p slot0 %p slot%u %p (expected %p)",
                    tag, src, reinterpret_cast<void*>(tbl[i]), reinterpret_cast<void*>(slot0),
                    slotIdx, reinterpret_cast<void*>(slotFn), reinterpret_cast<void*>(expectedSlotFn));
                if (!hasSlot || slotFn != expectedSlotFn) continue;
                if (!hasSlot0 || !mem::InImage(slot0)) continue;
                if (!mem::MatchAt(slot0, slot0DtorSig)) continue;
                ++matching;
                matchedVt = tbl[i];
                matchedDtor = slot0;
            }
        };

        probe(vtables, rttiCount, "RTTI");
        if (matching != 1)
        {
            matching = 0;
            matchedVt = 0;
            matchedDtor = 0;
            uintptr_t slotVtables[16] = {};
            const int slotVtCount = mem::FindVtablesBySlot(slotIdx, expectedSlotFn, slotVtables, 16);
            char slotTag[24] = {};
            snprintf(slotTag, sizeof slotTag, "slot%u", slotIdx);
            probe(slotVtables, slotVtCount, slotTag);
        }

        if (matching == 1)
        {
            out->vtable = matchedVt;
            out->dtor = matchedDtor;
            out->liveSlotFn = expectedSlotFn;
            out->chained = false;
            if (outMatchCount) *outMatchCount = 1;
            return true;
        }

        // Another mod (e.g. CrimsonRoute.asi) may already have patched this vtable slot.
        // Accept the unique RTTI vtable when slot0 matches the expected dtor signature and
        // the live slot points to executable code inside a loaded module, then chain it.
        if (rttiCount == 1)
        {
            uintptr_t liveSlot = 0, slot0 = 0;
            char modName[MAX_PATH] = "";
            const bool hasSlot = mem::ReadPtr(vtables[0] + slotIdx * sizeof(uintptr_t), &liveSlot);
            const bool hasSlot0 = mem::ReadPtr(vtables[0], &slot0);
            if (hasSlot0 && mem::InImage(slot0) &&
                mem::MatchAt(slot0, slot0DtorSig) &&
                hasSlot && liveSlot != expectedSlotFn &&
                IsExecInLoadedModule(liveSlot, modName, sizeof modName))
            {
                out->vtable = vtables[0];
                out->dtor = slot0;
                out->liveSlotFn = liveSlot;
                out->chained = true;
                strncpy_s(out->chainedMod, modName[0] ? modName : "unknown", _TRUNCATE);
                if (outMatchCount) *outMatchCount = 1;
                LOG("[%s] vtable %p accepted via RTTI fallback (slot0 +0x%llX verified, slot%u %p in %s); chaining vtable slot %u",
                    tag, reinterpret_cast<void*>(out->vtable),
                    static_cast<unsigned long long>(mem::Rva(out->dtor)),
                    slotIdx, reinterpret_cast<void*>(out->liveSlotFn), out->chainedMod, slotIdx);
                return true;
            }
        }
        if (outMatchCount) *outMatchCount = matching;
        return false;
    }

    static bool ChainOrHookVtableSlot(const char* what,
                                      uintptr_t vtable,
                                      unsigned slotIdx,
                                      uintptr_t expectedGameFn,
                                      uintptr_t hookFn,
                                      uintptr_t* outOrig,
                                      uintptr_t* outSlotAddr,
                                      bool* outChained,
                                      char* modOut,
                                      size_t modOutN)
    {
        if (outChained) *outChained = false;
        if (modOut && modOutN) modOut[0] = '\0';
        uintptr_t liveSlot = 0;
        const uintptr_t slotAddr = vtable + static_cast<uintptr_t>(slotIdx) * sizeof(uintptr_t);
        if (mem::ReadPtr(slotAddr, &liveSlot) && liveSlot)
        {
            const bool exactMatch = (expectedGameFn && liveSlot == expectedGameFn);
            char modName[MAX_PATH] = "";
            const bool execOther = (!exactMatch && IsExecInLoadedModule(liveSlot, modName, sizeof modName));
            if (exactMatch || execOther)
            {
                if (PatchVtableSlot(vtable, slotIdx, liveSlot, hookFn, outOrig, outSlotAddr))
                {
                    if (execOther)
                    {
                        if (outChained) *outChained = true;
                        if (modOut && modOutN) strncpy_s(modOut, modOutN, modName[0] ? modName : "unknown", _TRUNCATE);
                        LOG("[hook] %s vtable slot %u hooked on %p (chained -> %p in %s)",
                            what, slotIdx, reinterpret_cast<void*>(vtable),
                            reinterpret_cast<void*>(*outOrig), modName[0] ? modName : "unknown");
                    }
                    else
                    {
                        LOG("[hook] %s vtable slot %u hooked on %p (orig +0x%llX)",
                            what, slotIdx, reinterpret_cast<void*>(vtable),
                            static_cast<unsigned long long>(mem::Rva(*outOrig)));
                    }
                    return true;
                }
            }
        }
        return expectedGameFn ? Hook(what, expectedGameFn, reinterpret_cast<void*>(hookFn), reinterpret_cast<void**>(outOrig)) : false;
    }

    static void InstallWorldMapState()
    {
        size_t updateHits = 0;
        uintptr_t update = 0, dtor = 0;
        int vtableCount = 0, matchingVtables = 0;
        ChainedVtableMatch vm{};

        uintptr_t cUpd = 0, cDtor = 0;
        if (offsets_cache::Get("worldmap_update", &cUpd) && offsets_cache::Get("worldmap_dtor", &cDtor))
        {
            const uintptr_t u = mem::Game().base + cUpd;
            const uintptr_t d = mem::Game().base + cDtor;
            if (mem::InImage(u) && mem::InImage(d) &&
                mem::MatchAt(u, ml::sig::kSig_WorldMapUpdate) &&
                mem::MatchAt(d, ml::sig::kSig_WorldMapScalarDtor))
            {
                update = u; dtor = d; updateHits = 1; matchingVtables = 1;
                LOG("[world map] update +0x%llX dtor +0x%llX (cache)",
                    static_cast<unsigned long long>(cUpd), static_cast<unsigned long long>(cDtor));
            }
        }

        if (!update || !dtor)
        {
            update = mem::FindUnique(ml::sig::kSig_WorldMapUpdate, &updateHits);
            if (update && updateHits == 1)
            {
                ResolveVtableWithChaining("world map", ".?AVUIGamePlayControlRootWorldMap@uiCommonScript@pa@@",
                                          36, update, ml::sig::kSig_WorldMapScalarDtor,
                                          &vm, &vtableCount, &matchingVtables);
                if (matchingVtables == 1) dtor = vm.dtor;
            }
            if (!vm.chained && update && updateHits == 1 && matchingVtables == 1 &&
                mem::MatchAt(dtor, ml::sig::kSig_WorldMapScalarDtor))
            {
                offsets_cache::Set("worldmap_update", mem::Rva(update));
                offsets_cache::Set("worldmap_dtor", mem::Rva(dtor));
                offsets_cache::Save();
            }
        }
        if (!update || updateHits != 1 || matchingVtables != 1 || !mem::MatchAt(dtor, ml::sig::kSig_WorldMapScalarDtor))
        {
            compat::SetCompatStatus("WorldMap", compat::CompatState::Fail, "vtable/sig mismatch");
            LOG("[world map] state hook not installed (update hits %llu, RTTI tables %d, matching tables %d, destructor signature mismatch)",
                static_cast<unsigned long long>(updateHits), vtableCount, matchingVtables);
            return;
        }
        if (!Hook("world map destructor", dtor, reinterpret_cast<void*>(&hkWorldMapDtor), reinterpret_cast<void**>(&oWorldMapDtor)))
        {
            compat::SetCompatStatus("WorldMap", compat::CompatState::Fail, "dtor hook failed");
            return;
        }
        if (vm.chained)
        {
            uintptr_t origSlot36 = 0;
            if (!PatchVtableSlot(vm.vtable, 36, vm.liveSlotFn,
                                 reinterpret_cast<uintptr_t>(&hkWorldMapUpdate),
                                 &origSlot36, &g_worldMapUpdateSlot))
            {
                compat::SetCompatStatus("WorldMap", compat::CompatState::Fail, "slot36 chain patch failed");
                LOG_ERR("[world map] failed to patch vtable slot 36 on %p (expected %p)",
                        reinterpret_cast<void*>(vm.vtable), reinterpret_cast<void*>(vm.liveSlotFn));
                ml::game::ClearWorldMapSnapshot();
                return;
            }
            oWorldMapUpdate = reinterpret_cast<FnWorldMapUpdate>(origSlot36);
            char d[96] = {};
            snprintf(d, sizeof d, "chained:%s vt=+0x%llX", vm.chainedMod, static_cast<unsigned long long>(mem::Rva(vm.vtable)));
            compat::SetCompatStatus("WorldMap", compat::CompatState::Fallback, d);
            LOG("[hook] world map update vtable slot 36 hooked on %p (chained -> %p in %s)",
                reinterpret_cast<void*>(vm.vtable), reinterpret_cast<void*>(origSlot36), vm.chainedMod);
        }
        else if (!Hook("world map update", update, reinterpret_cast<void*>(&hkWorldMapUpdate), reinterpret_cast<void**>(&oWorldMapUpdate)))
        {
            // Do not leave a destructor hook as the only part of a partially
            // installed pair; it is harmless, but reset the snapshot as well.
            compat::SetCompatStatus("WorldMap", compat::CompatState::Fail, "update hook failed");
            ml::game::ClearWorldMapSnapshot();
            return;
        }
        else
        {
            char d[64] = {};
            snprintf(d, sizeof d, "upd=+0x%llX dtor=+0x%llX",
                     static_cast<unsigned long long>(mem::Rva(update)),
                     static_cast<unsigned long long>(mem::Rva(dtor)));
            compat::SetCompatStatus("WorldMap", compat::CompatState::Ok, d);
        }
        LOG_OK("[world map] state snapshot enabled; reads +0xB35 and zoom +0xC78 on the game thread");
    }

    static bool PatchVtableSlot(uintptr_t vtable, unsigned slotIdx, uintptr_t expectedTarget,
                                uintptr_t hookFn, uintptr_t* outOrig, uintptr_t* outSlotAddr)
    {
        if (!vtable || !hookFn || !outOrig || !outSlotAddr) return false;
        const uintptr_t slotAddr = vtable + static_cast<uintptr_t>(slotIdx) * sizeof(uintptr_t);
        if ((slotAddr & (sizeof(LONG64) - 1)) != 0) return false;
        uintptr_t curSlot = 0;
        if (!mem::ReadPtr(slotAddr, &curSlot)) return false;
        if (expectedTarget && curSlot != expectedTarget) return false;
        DWORD oldProt = 0;
        if (!VirtualProtect(reinterpret_cast<void*>(slotAddr), sizeof(uintptr_t), PAGE_READWRITE, &oldProt))
            return false;
        const uintptr_t prev = static_cast<uintptr_t>(
            InterlockedExchange64(reinterpret_cast<volatile LONG64*>(slotAddr),
                                  static_cast<LONG64>(hookFn)));
        *outOrig = prev ? prev : curSlot;
        DWORD dummy = 0;
        VirtualProtect(reinterpret_cast<void*>(slotAddr), sizeof(uintptr_t), oldProt, &dummy);
        FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(slotAddr), sizeof(uintptr_t));
        *outSlotAddr = slotAddr;
        return true;
    }

    static void RestoreVtableSlot(uintptr_t* slotAddr, uintptr_t* origFn)
    {
        if (!slotAddr || !*slotAddr || !origFn || !*origFn) return;
        const uintptr_t addr = *slotAddr;
        const uintptr_t orig = *origFn;
        if ((addr & (sizeof(LONG64) - 1)) == 0)
        {
            DWORD oldProt = 0;
            if (VirtualProtect(reinterpret_cast<void*>(addr), sizeof(uintptr_t), PAGE_READWRITE, &oldProt))
            {
                InterlockedExchange64(reinterpret_cast<volatile LONG64*>(addr),
                                      static_cast<LONG64>(orig));
                DWORD dummy = 0;
                VirtualProtect(reinterpret_cast<void*>(addr), sizeof(uintptr_t), oldProt, &dummy);
                FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(addr), sizeof(uintptr_t));
            }
        }
        *slotAddr = 0;
        *origFn = 0;
    }

    static void* hkWarehouseDtor(void* self, uint32_t flags)
    {
        ml::game::ForgetWarehouse(reinterpret_cast<uintptr_t>(self));
        return oWarehouseDtor(self, flags);
    }

    static void hkWarehouseUpdate(void* self, float dt)
    {
        uintptr_t liveVt = 0;
        if (g_warehouse2Vt && mem::ReadPtr(reinterpret_cast<uintptr_t>(self), &liveVt) && liveVt == g_warehouse2Vt)
            ml::game::ObserveWarehouse(reinterpret_cast<uintptr_t>(self), g_warehouse2Vt);
        oWarehouseUpdate(self, dt);
    }

    static uint64_t hkWarehouseOpen(uint64_t self, uint64_t a2, uint64_t a3, uint64_t a4,
                                    uint64_t a5, uint64_t a6, uint64_t a7, uint64_t a8)
    {
        const uint64_t r = oWarehouseOpen ? oWarehouseOpen(self, a2, a3, a4, a5, a6, a7, a8) : 0;
        ml::game::NotifyWarehouseLifecycle(static_cast<uintptr_t>(self), true);
        return r;
    }

    static uint64_t hkWarehouseClose(uint64_t self, uint64_t a2, uint64_t a3, uint64_t a4,
                                     uint64_t a5, uint64_t a6, uint64_t a7, uint64_t a8)
    {
        ml::game::NotifyWarehouseLifecycle(static_cast<uintptr_t>(self), false);
        const uint64_t r = oWarehouseClose ? oWarehouseClose(self, a2, a3, a4, a5, a6, a7, a8) : 0;
        ml::game::NotifyWarehouseLifecycle(static_cast<uintptr_t>(self), false);
        return r;
    }

    static void InstallWarehouseState()
    {
        size_t updateHits = 0, openHits = 0, closeHits = 0;
        uintptr_t update = 0, dtor = 0, matchedVt = 0;
        int vtableCount = 0, matchingVtables = 0;
        ChainedVtableMatch vm{};
        const uintptr_t openSig = mem::FindUnique(ml::sig::kSig_Warehouse2Open, &openHits);
        const uintptr_t closeSig = mem::FindUnique(ml::sig::kSig_Warehouse2Close, &closeHits);

        uintptr_t cUpd = 0, cDtor = 0, cVt = 0;
        if (offsets_cache::Get("warehouse2_update", &cUpd) &&
            offsets_cache::Get("warehouse2_dtor", &cDtor) &&
            offsets_cache::Get("warehouse2_vt", &cVt))
        {
            const uintptr_t u = mem::Game().base + cUpd;
            const uintptr_t d = mem::Game().base + cDtor;
            const uintptr_t v = mem::Game().base + cVt;
            uintptr_t slot0 = 0, slot36 = 0;
            if (mem::InImage(u) && mem::InImage(d) && mem::InImage(v) &&
                mem::ReadPtr(v, &slot0) && slot0 == d &&
                mem::ReadPtr(v + 36 * sizeof(uintptr_t), &slot36) &&
                mem::MatchAt(u, ml::sig::kSig_Warehouse2Update) &&
                mem::MatchAt(d, ml::sig::kSig_Warehouse2ScalarDtor))
            {
                char modName[MAX_PATH] = "";
                if (slot36 == u || IsExecInLoadedModule(slot36, modName, sizeof modName))
                {
                    update = u; dtor = d; matchedVt = v; updateHits = 1; matchingVtables = 1;
                    vm.vtable = v; vm.dtor = d; vm.liveSlotFn = slot36;
                    vm.chained = (slot36 != u);
                    if (vm.chained) strncpy_s(vm.chainedMod, modName[0] ? modName : "unknown", _TRUNCATE);
                    LOG("[storage] update +0x%llX dtor +0x%llX vt +0x%llX (cache%s)",
                        static_cast<unsigned long long>(cUpd), static_cast<unsigned long long>(cDtor),
                        static_cast<unsigned long long>(cVt), vm.chained ? ", slot36 chained" : "");
                }
            }
        }

        if (!update || !dtor || !matchedVt)
        {
            update = mem::FindUnique(ml::sig::kSig_Warehouse2Update, &updateHits);
            if (update && updateHits == 1)
            {
                ResolveVtableWithChaining("storage", ml::sig::kRtti_Warehouse2Root,
                                          36, update, ml::sig::kSig_Warehouse2ScalarDtor,
                                          &vm, &vtableCount, &matchingVtables);
                if (matchingVtables == 1)
                {
                    dtor = vm.dtor;
                    matchedVt = vm.vtable;
                }
            }
            if (!vm.chained && update && updateHits == 1 && matchingVtables == 1 && matchedVt &&
                mem::MatchAt(dtor, ml::sig::kSig_Warehouse2ScalarDtor))
            {
                offsets_cache::Set("warehouse2_update", mem::Rva(update));
                offsets_cache::Set("warehouse2_dtor", mem::Rva(dtor));
                offsets_cache::Set("warehouse2_vt", mem::Rva(matchedVt));
                offsets_cache::Save();
            }
        }
        if (!update || updateHits != 1 || matchingVtables != 1 || !matchedVt || !mem::MatchAt(dtor, ml::sig::kSig_Warehouse2ScalarDtor))
        {
            game::SetWarehouse2Offsets({});
            compat::SetCompatStatus("Warehouse2", compat::CompatState::Fail, "vtable/sig mismatch");
            LOG("[storage] warehouse hook not installed (update hits %llu, RTTI tables %d, matching tables %d, destructor signature mismatch)",
                static_cast<unsigned long long>(updateHits), vtableCount, matchingVtables);
            return;
        }

        uintptr_t openFn = (openSig && openHits == 1) ? openSig : 0;
        if (!openFn)
        {
            uintptr_t s17 = 0;
            if (mem::ReadPtr(matchedVt + 17 * sizeof(uintptr_t), &s17) && mem::InImage(s17))
                openFn = s17;
        }
        uintptr_t closeFn = (closeSig && closeHits == 1) ? closeSig : 0;
        if (!closeFn)
        {
            uintptr_t s20 = 0;
            if (mem::ReadPtr(matchedVt + 20 * sizeof(uintptr_t), &s20) && mem::InImage(s20))
                closeFn = s20;
        }

        // Dynamically decode Warehouse2 field offsets (fail-closed if ambiguous or missing).
        compat::Wh2Offsets wh2Off{};
        uint8_t updBuf[0x100] = {}, openBuf[0x100] = {}, baseBuf[0x400] = {};
        if (openFn && mem::ReadBytes(update, updBuf, sizeof updBuf) && mem::ReadBytes(openFn, openBuf, sizeof openBuf))
        {
            std::vector<uint64_t> callees;
            compat::FindBaseOpenCalls(openBuf, sizeof openBuf, mem::Rva(openFn), &callees);
            for (uint64_t calleeRva : callees)
            {
                const uintptr_t callee = mem::Game().base + static_cast<uintptr_t>(calleeRva);
                if (!mem::InImage(callee) || !mem::ReadBytes(callee, baseBuf, sizeof baseBuf)) continue;
                if (compat::ExtractWarehouse2Offsets(updBuf, sizeof updBuf, openBuf, sizeof openBuf,
                                                     baseBuf, sizeof baseBuf, &wh2Off))
                    break;
            }
        }
        if (!wh2Off.valid)
        {
            game::SetWarehouse2Offsets({});
            compat::SetCompatStatus("Warehouse2", compat::CompatState::Fail, "offset decode failed");
            LOG_ERR("[compat] Warehouse2 offset extraction failed — disabling personal storage monitor (fail-closed)");
            return;
        }
        game::SetWarehouse2Offsets(wh2Off);
        LOG("[storage] decoded Warehouse2 offsets: inv=0x%X req=0x%X init=0x%X active=0x%X mode=0x%X dst=0x%X",
            wh2Off.invKey, wh2Off.reqInvKey, wh2Off.init3FE,
            wh2Off.active401, wh2Off.mode409, wh2Off.dstContainerKey);

        g_warehouse2Vt = matchedVt;
        if (!Hook("warehouse2 destructor", dtor, reinterpret_cast<void*>(&hkWarehouseDtor), reinterpret_cast<void**>(&oWarehouseDtor)))
        {
            game::SetWarehouse2Offsets({});
            compat::SetCompatStatus("Warehouse2", compat::CompatState::Fail, "dtor hook failed");
            return;
        }

        uintptr_t origUpdate = 0, origOpen = 0, origClose = 0;
        bool updChained = vm.chained, openChained = false, closeChained = false;
        char chMod[MAX_PATH] = "";
        bool updateHooked = ChainOrHookVtableSlot("warehouse2 update", matchedVt, 36, update,
                                                  reinterpret_cast<uintptr_t>(&hkWarehouseUpdate),
                                                  &origUpdate, &g_warehouse2UpdateSlot, &updChained, chMod, sizeof chMod);
        if (!updateHooked)
        {
            compat::SetCompatStatus("Warehouse2", compat::CompatState::Fail, "update hook failed");
            ml::game::ClearStorageSnapshot();
            return;
        }
        oWarehouseUpdate = reinterpret_cast<FnWorldMapUpdate>(origUpdate);

        bool openHooked = false;
        if (openFn)
        {
            openHooked = ChainOrHookVtableSlot("warehouse2 open", matchedVt, 17, openFn,
                                               reinterpret_cast<uintptr_t>(&hkWarehouseOpen),
                                               &origOpen, &g_warehouse2OpenSlot, &openChained, chMod, sizeof chMod);
            if (openHooked) oWarehouseOpen = reinterpret_cast<Fn8>(origOpen);
        }
        bool closeHooked = false;
        if (closeFn)
        {
            closeHooked = ChainOrHookVtableSlot("warehouse2 close", matchedVt, 20, closeFn,
                                                reinterpret_cast<uintptr_t>(&hkWarehouseClose),
                                                &origClose, &g_warehouse2CloseSlot, &closeChained, chMod, sizeof chMod);
            if (closeHooked) oWarehouseClose = reinterpret_cast<Fn8>(origClose);
        }
        const bool anyChained = updChained || openChained || closeChained;
        char d[140] = {};
        snprintf(d, sizeof d, "inv=0x%X..dst=0x%X open=%u close=%u%s",
                 wh2Off.invKey, wh2Off.dstContainerKey,
                 static_cast<unsigned>(openHooked), static_cast<unsigned>(closeHooked),
                 anyChained ? " chained" : "");
        compat::SetCompatStatus("Warehouse2", anyChained ? compat::CompatState::Fallback : compat::CompatState::Ok, d);
        LOG_OK("[storage] personal storage monitor enabled (vt %p, update +0x%llX, open=%u, close=%u%s)",
               reinterpret_cast<void*>(g_warehouse2Vt), static_cast<unsigned long long>(mem::Rva(update)),
               static_cast<unsigned>(openHooked), static_cast<unsigned>(closeHooked),
               anyChained ? ", chained" : "");
    }

    // Whether a pet may loot at all.
    //
    // The game asks a condition object, one class per condition, and the answer
    // is a single vtable slot. Nothing here is an address or an index: the
    // class is found by its RTTI name and the slot by the label the game
    // itself puts beside it, which FindCondition below does for both halves of
    // the pet-looting rule. Saying no here is the whole feature: the pet never
    // picks anything up, so nothing has to be judged or deleted afterwards,
    // which is a cleaner answer than the filter for anyone who wants it. Found
    // on 11 September 2026, after the 2.02.00 patch moved the address recorded
    // for this on the previous build.
    typedef uint64_t (*FnCondition)(void*, void*, void*, void*);

    // What a condition hands back. Zero is yes, which is the opposite of what
    // it looks like and cost a test round: the first build of this hook
    // returned zero to mean no and the pet carried on looting. HasLootItem
    // settles it, ending "test bl, bl; sete al", so it answers 1 when the
    // thing it was asked about holds nothing. Two is what every one of them
    // uses when it could not work the answer out at all.
    static constexpr uint64_t kCondNo = 1, kCondUnknown = 2;

    // A condition that takes an argument keeps it at +0x18, whatever its width:
    // a byte for checkDead(), a 16-bit interaction row for HasInteraction().
    static constexpr unsigned kOff_CondArg = 0x18;

    // The interaction context the condition is handed carries two entities,
    // and +0x828 is the thing being reached for. Settled in play on 11
    // September 2026: eight decisions in one session, every one of them read
    // from +0x828, naming real items (Gilded Shield, Carrot, Tumbleweed).
    // Both are still asked, in that order, because the second costs nothing
    // when the first answers and it is the only warning available if a patch
    // moves the pair.
    static constexpr unsigned kOff_Ctx_Entity[2] = { 0x828, 0x830 };

    // Answer for the pet before it reaches: refuse exactly what the item rules
    // refuse and let everything else through to the game. Returns true when the
    // condition should be answered no.
    static bool PetFilterRefuses(void* ctx)
    {
        const uintptr_t c = reinterpret_cast<uintptr_t>(ctx);
        if (!c) return false;
        for (int i = 0; i < 2; ++i)
        {
            uintptr_t ent = 0;
            if (!mem::ReadPtr(c + kOff_Ctx_Entity[i], &ent)) continue;
            char name[64] = "";
            const int v = ml::loot::JudgeEntityForPet(ent, name, sizeof name);
            if (v < 0) continue;
            static volatile LONG s_said = 0;
            if (InterlockedIncrement(&s_said) <= 8)
                LOG("[pet] the pet asked about %s, read from the interaction's entity at +%X: %s",
                    name[0] ? name : "something with no name", kOff_Ctx_Entity[i],
                    v == 2 ? "a hand-only quest-lock item, so the pet is told no"
                           : v ? "your rules refuse it, so the pet is told no"
                               : "your rules allow it");
            return v > 0;
        }
        return false;
    }

    // What the player drops by hand stays where it lands, and that includes
    // a pet's reach. Issue #130: meat dropped for a pet went straight back
    // into the bag, because the game lets a pet loot any loose item and hands
    // what it takes to the player's bag, and until this the hook only wrote
    // that down. The thing is known two ways: by entity once the scan has
    // claimed it, and by the instance id the discard registered, which holds
    // from the moment the drop is parsed, before the scan's next pass. Every
    // refusal is counted; a line is written at most once per 500 ms per
    // object, carrying how many refusals came in since the last one.
    static bool HandDropRefuses(void* ctx)
    {
        const uintptr_t c = reinterpret_cast<uintptr_t>(ctx);
        if (!c) return false;
        for (int i = 0; i < 2; ++i)
        {
            uintptr_t ent = 0;
            if (!mem::ReadPtr(c + kOff_Ctx_Entity[i], &ent) || !ent) continue;
            uint32_t eid = 0;
            char name[64] = "";
            const int how = ml::loot::HandDroppedForPet(ent, &eid, name, sizeof name);
            if (!how) continue;

            static SRWLOCK s_lock = SRWLOCK_INIT;
            static uint32_t s_lastEid = 0;
            static DWORD s_lastAt = 0;
            static long s_quiet = 0, s_total = 0;
            const DWORD now = GetTickCount();
            bool say = false;
            long quiet = 0, total = 0;
            AcquireSRWLockExclusive(&s_lock);
            ++s_total;
            if (eid != s_lastEid || now - s_lastAt >= 500)
            {
                say = true;
                quiet = s_quiet;
                s_quiet = 0;
                s_lastEid = eid;
                s_lastAt = now;
            }
            else
                ++s_quiet;
            total = s_total;
            ReleaseSRWLockExclusive(&s_lock);
            if (say)
                LOG("[pet] told a pet no: you dropped %08X %s by hand, known by its %s, so it stays where it lands "
                    "(%ld refusal(s) in between not written, %ld this session)",
                    eid, name[0] ? name : "something", how == 1 ? "entity" : "instance id", quiet, total);
            return true;
        }
        return false;
    }

    static FnCondition oPetLooting = nullptr, oHasInteraction = nullptr;
    static bool g_petLootingHooked = false;
    static uint64_t hkPetLooting(void* a1, void* a2, void* a3, void* a4)
    {
        const Config& cfg = Settings::Get();
        if (cfg.stopPetLooting)
        {
            static volatile LONG s_said = 0;
            if (InterlockedIncrement(&s_said) == 1)
                LOG("[pet] pet looting answered no; nothing loose on the ground is picked up while that switch is on.");
            return kCondNo;
        }
        // The filter, answered before the fact. Only for a loose item: a body
        // is asked about through HasInteraction and nothing can say what it
        // holds until it is open, so bodies stay with the old judge-what-lands
        // path. A hand drop comes first and needs no switch: it is the
        // player's own word.
        if (HandDropRefuses(a2)) return kCondNo;
        if (cfg.petFilter && PetFilterRefuses(a2)) return kCondNo;
        return oPetLooting ? oPetLooting(a1, a2, a3, a4) : kCondUnknown;
    }

    // The other half of the same table row: a pet looting a body asks whether
    // the body offers the pet's own looting interaction. The condition keeps
    // the interaction it is asking about as a 16-bit row at +0x18, so this
    // refuses that one row and hands every other question straight through.
    // Which interactions the game offers on a thing, written down once per
    // pair. Issue #57: Frostfang is taken off its rack by the mod, and the
    // quest needs the player's own interaction, the one that plays an
    // animation. Nothing in the mod can read an entity's interaction rows, but
    // the game asks this question about whatever the player is standing near
    // and hands the row in as its argument, so standing at the rack writes the
    // answer down. interactioninfo's own numbering, checked against two rows
    // this project already relies on: the pick-up family is 14 to 25, collect
    // is 28 to 34, and 456 and 457 are EquipItem_EquipWeapon and its battle
    // variant. Verbose only, and deduplicated rather than capped, so a minute
    // spent beside one object still yields one line per interaction it offers.
    static void NoteInteractionAsked(void* self, void* ctx)
    {
        if (!Settings::Get().debugLog) return;
        unsigned short row = 0;
        if (!mem::Read16(reinterpret_cast<uintptr_t>(self) + kOff_CondArg, &row)) return;

        uintptr_t ent = 0;
        for (int i = 0; i < 2 && !ent; ++i)
            mem::ReadPtr(reinterpret_cast<uintptr_t>(ctx) + kOff_Ctx_Entity[i], &ent);
        if (!ent) return;
        uint32_t eid = 0;
        if (!game::Eid(ent, &eid) || !eid) return;

        static CRITICAL_SECTION s_lock; static bool s_ready = false;
        static uint64_t s_seen[256]; static int s_seenN = 0;
        const uint64_t pair = (static_cast<uint64_t>(eid) << 16) | row;
        if (!s_ready) { InitializeCriticalSection(&s_lock); s_ready = true; }
        bool known = false;
        EnterCriticalSection(&s_lock);
        for (int i = 0; i < s_seenN; ++i) if (s_seen[i] == pair) { known = true; break; }
        if (!known && s_seenN < 256) s_seen[s_seenN++] = pair;
        LeaveCriticalSection(&s_lock);
        if (known || s_seenN >= 256) return;

        char what[240] = "";
        ml::loot::DescribeEntity(ent, what, sizeof what);
        LOG("[inter] the game asked whether %s offers interaction row %u", what, row);
    }

    // The row is a header position, and the header is reshuffled by patches,
    // so it is read by name from the game's own table rather than written down.
    // Until that has happened the hook compares against the constant.
    static volatile LONG g_deadLootPetRow = ml::sig::kInteraction_DeadLootPet;
    static volatile LONG g_interRowsDone = 0;

    // The written-down row for this build's table layout. Exe 1.0.0.3840 put
    // one row in front of Dead_Loot_Pet, so 3732's 34 names another interaction
    // there.
    static unsigned short DeadLootPetFallback()
    {
        return game::Tables3840() ? ml::sig::kInteraction_DeadLootPet3840 : ml::sig::kInteraction_DeadLootPet;
    }

    void ResolveInteractionRows()
    {
        if (g_interRowsDone) return;
        static DWORD s_last = 0;
        const DWORD now = GetTickCount();
        if (s_last && now - s_last < 10000) return;
        s_last = now;
        const int row = game::RowByKey(ml::sig::kStr_InteractionTable, ml::sig::kRowKey_DeadLootPet);
        static int s_tries = 0;
        if (row < 0 && ++s_tries < 6) return;
        InterlockedExchange(&g_interRowsDone, 1);
        if (row >= 0 && row <= 0xFFFF)
        {
            InterlockedExchange(&g_deadLootPetRow, row);
            LOG("[pet] %s is interaction row %d on this build%s", ml::sig::kRowKey_DeadLootPet, row,
                row == DeadLootPetFallback() ? ", as written down" : ", not the row written down; using the table's");
        }
        else
            LOG_ERR("[pet] %s was not found in %s; the body half of the pet switch keeps row %u, its place in the base table of %s",
                    ml::sig::kRowKey_DeadLootPet, ml::sig::kStr_InteractionTable, DeadLootPetFallback(),
                    game::Tables3840() ? "1.0.0.3840" : "1.0.0.3392 to 1.0.0.3732");
    }

    static uint64_t hkHasInteraction(void* self, void* a2, void* a3, void* a4)
    {
        NoteInteractionAsked(self, a2);
        if (Settings::Get().stopPetBodies)
        {
            unsigned short key = 0;
            if (mem::Read16(reinterpret_cast<uintptr_t>(self) + kOff_CondArg, &key) &&
                key == static_cast<unsigned short>(g_deadLootPetRow))
            {
                static volatile LONG s_said = 0;
                if (InterlockedIncrement(&s_said) == 1)
                    LOG("[pet] a body was refused the pet's own looting interaction (row %u), so bodies are left alone too.", key);
                return kCondNo;
            }
        }
        return oHasInteraction ? oHasInteraction(self, a2, a3, a4) : kCondUnknown;
    }

    // Follow one jump thunk, which is what the slot points at on this build.
    static uintptr_t ThroughThunk(uintptr_t fn)
    {
        uint8_t b[5] = {};
        if (!fn || !mem::ReadBytes(fn, b, sizeof b) || b[0] != 0xE9) return fn;
        int32_t rel = 0; memcpy(&rel, b + 1, sizeof rel);
        return fn + 5 + static_cast<intptr_t>(rel);
    }

    // Read a condition's own label out of a two-instruction stub.
    //
    // Every ConditionData class ends its vtable with a pair that belongs to it
    // alone: a stub, lea rax then ret, handing back a wide string the game uses
    // to describe the condition, and then the condition itself. The string ends
    // in the signature, "IsPetLooting()", after a sentence of Korean, which is
    // dropped here because only the signature is being matched.
    static bool LabelAt(uintptr_t fn, char* out, size_t n)
    {
        out[0] = 0;
        uint8_t b[8] = {};
        if (!mem::ReadBytes(fn, b, sizeof b)) return false;
        if (b[0] != 0x48 || b[1] != 0x8D || b[2] != 0x05 || b[7] != 0xC3) return false;
        int32_t disp = 0; memcpy(&disp, b + 3, sizeof disp);
        const uintptr_t text = fn + 7 + static_cast<intptr_t>(disp);
        size_t k = 0;
        for (size_t i = 0; i < 200 && k + 1 < n; ++i)
        {
            uint16_t c = 0;
            if (!mem::Read16(text + i * 2, &c) || !c) break;
            out[k++] = (c >= 0x20 && c < 0x7F) ? static_cast<char>(c) : '?';
        }
        out[k] = 0;
        return k > 0;
    }

    // A condition's answer is the last slot of its vtable, found through the
    // slot before it.
    //
    // Twenty of that vtable's twenty-two slots are shared. The pet condition
    // holds the same function in slot 14 as ten other conditions, CheckBattle
    // and IsEquipableItem among them, so "the one slot that differs from a
    // sibling" could never have named it: three slots differ from any sibling
    // and two of those are per-class boilerplate. What belongs to the class is
    // the last pair, and the first of the pair says so in the game's own words,
    // a stub handing back a wide string that ends in the condition's signature.
    // So find the stub whose label carries the signature and take the slot
    // after it. No index is written down, and the label goes in the log, so a
    // layout change after a game patch reports itself instead of quietly
    // hooking the wrong question.
    static bool ReadableProt(DWORD p)
    {
        if (p & (PAGE_GUARD | PAGE_NOACCESS)) return false;
        const DWORD b = p & 0xFF;
        return b == PAGE_READONLY || b == PAGE_READWRITE || b == PAGE_WRITECOPY ||
               b == PAGE_EXECUTE_READ || b == PAGE_EXECUTE_READWRITE || b == PAGE_EXECUTE_WRITECOPY;
    }

    // Fallback for builds with RTTI stripped (v2.07.03): locate a condition's
    // vtable pair strictly through its unique UTF-16 label string, its unique
    // `lea rax, [rip+disp]; ret` stub, and the unique vtable slot pointing at
    // that stub. Fails closed (returns 0) on missing or ambiguous hits.
    static uintptr_t FindConditionByLabel(const char* label, char* outLabel, size_t n, uintptr_t* outLabelSlot)
    {
        if (outLabelSlot) *outLabelSlot = 0;
        if (!label || !label[0]) return 0;
        const mem::Module& m = mem::Game();
        if (!m.base || !m.size) return 0;
        const size_t lLen = strlen(label);
        if (lLen > 64) return 0;
        uint16_t wNeedle[65] = {};
        for (size_t i = 0; i < lLen; ++i) wNeedle[i] = static_cast<uint8_t>(label[i]);
        const size_t needleBytes = (lLen + 1) * sizeof(uint16_t);

        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(m.base);
        const auto* nt  = reinterpret_cast<const IMAGE_NT_HEADERS64*>(m.base + dos->e_lfanew);
        const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);

        // 1. Collect exact UTF-16 string starts ending in `label\0` in data sections.
        uintptr_t strStarts[4] = {};
        int nStr = 0;
        for (int si = 0; si < nt->FileHeader.NumberOfSections; ++si)
        {
            if (sec[si].Characteristics & IMAGE_SCN_MEM_EXECUTE) continue;
            uintptr_t b = m.base + sec[si].VirtualAddress;
            uintptr_t e = b + sec[si].SizeOfRawData;
            if (e > m.base + m.size) e = m.base + m.size;
            for (uintptr_t rp = b; rp < e;)
            {
                MEMORY_BASIC_INFORMATION mbi{};
                if (!VirtualQuery(reinterpret_cast<LPCVOID>(rp), &mbi, sizeof mbi)) break;
                uintptr_t rEnd = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
                if (rEnd > e) rEnd = e;
                if (mbi.State == MEM_COMMIT && ReadableProt(mbi.Protect) && rEnd >= rp + needleBytes)
                {
                    const uint8_t* ptr = reinterpret_cast<const uint8_t*>(rp);
                    const size_t avail = static_cast<size_t>(rEnd - rp);
                    for (size_t i = 0; i + needleBytes <= avail; i += 2)
                    {
                        if (ptr[i] != label[0] || ptr[i + 1] != 0) continue;
                        if (memcmp(ptr + i, wNeedle, needleBytes) != 0) continue;
                        uintptr_t st = rp + i;
                        for (int k = 0; k < 256 && st >= rp + 2; ++k)
                        {
                            uint16_t prev = 0;
                            if (!mem::Read16(st - 2, &prev) || prev == 0) break;
                            st -= 2;
                        }
                        bool dup = false;
                        for (int j = 0; j < nStr; ++j) if (strStarts[j] == st) dup = true;
                        if (!dup && nStr < 4) strStarts[nStr++] = st;
                    }
                }
                if (!mbi.RegionSize) break;
                rp = rEnd;
            }
        }
        if (nStr <= 0) return 0;

        // 2. Find unique `48 8D 05 <disp32> C3` stub referencing any candidate start.
        uintptr_t stubs[4] = {};
        int nStub = 0;
        for (int si = 0; si < nt->FileHeader.NumberOfSections; ++si)
        {
            if (!(sec[si].Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
            uintptr_t b = m.base + sec[si].VirtualAddress;
            uintptr_t e = b + sec[si].SizeOfRawData;
            if (e > m.base + m.size) e = m.base + m.size;
            for (uintptr_t rp = b; rp < e;)
            {
                MEMORY_BASIC_INFORMATION mbi{};
                if (!VirtualQuery(reinterpret_cast<LPCVOID>(rp), &mbi, sizeof mbi)) break;
                uintptr_t rEnd = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
                if (rEnd > e) rEnd = e;
                if (mbi.State == MEM_COMMIT && ReadableProt(mbi.Protect) && rEnd >= rp + 8)
                {
                    const uint8_t* ptr = reinterpret_cast<const uint8_t*>(rp);
                    const size_t limit = static_cast<size_t>(rEnd - rp - 8);
                    for (size_t i = 0; i <= limit; ++i)
                    {
                        uint64_t destRva = 0;
                        if (!compat::DecodeUtf16LabelStubAt(ptr + i, rEnd - (rp + i),
                                                            mem::Rva(rp + i), &destRva))
                            continue;
                        const uintptr_t dest = m.base + static_cast<uintptr_t>(destRva);
                        for (int j = 0; j < nStr; ++j)
                        {
                            if (dest == strStarts[j] && nStub < 4)
                                stubs[nStub++] = rp + i;
                        }
                    }
                }
                if (!mbi.RegionSize) break;
                rp = rEnd;
            }
        }
        if (nStub != 1) return 0;

        // 3. Find unique 8-byte aligned vtable slot pointing at that stub.
        uintptr_t slot = 0;
        int nSlot = 0;
        for (int si = 0; si < nt->FileHeader.NumberOfSections; ++si)
        {
            if (sec[si].Characteristics & IMAGE_SCN_MEM_EXECUTE) continue;
            uintptr_t b = m.base + sec[si].VirtualAddress;
            uintptr_t e = b + sec[si].SizeOfRawData;
            if (e > m.base + m.size) e = m.base + m.size;
            for (uintptr_t rp = b; rp < e;)
            {
                MEMORY_BASIC_INFORMATION mbi{};
                if (!VirtualQuery(reinterpret_cast<LPCVOID>(rp), &mbi, sizeof mbi)) break;
                uintptr_t rEnd = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
                if (rEnd > e) rEnd = e;
                if (mbi.State == MEM_COMMIT && ReadableProt(mbi.Protect) && rEnd >= rp + 16)
                {
                    uintptr_t p = (rp + 7) & ~7ull;
                    for (; p + 8 <= rEnd; p += 8)
                    {
                        uint64_t val = 0;
                        if (!mem::Read64(p, &val) || val != stubs[0]) continue;
                        uintptr_t prevFn = 0, nextFn = 0;
                        if (!mem::ReadPtr(p - 8, &prevFn) || !mem::InImage(prevFn)) continue;
                        if (!mem::ReadPtr(p + 8, &nextFn) || !mem::InImage(nextFn)) continue;
                        slot = p;
                        ++nSlot;
                    }
                }
                if (!mbi.RegionSize) break;
                rp = rEnd;
            }
        }
        if (nSlot != 1 || !LabelAt(stubs[0], outLabel, n) || !strstr(outLabel, label)) return 0;
        uintptr_t target = 0;
        if (!mem::ReadPtr(slot + 8, &target) || !mem::InImage(target)) return 0;
        if (outLabelSlot) *outLabelSlot = slot;
        return ThroughThunk(target);
    }

    // Read the interactioninfo table global from HasInteraction's sibling slot
    // (labelSlot - 5: `movzx edx, word [rcx+0x18]; mov rcx, [rip+global]`) as a
    // fallback when InteractionInfoManager RTTI is stripped (v2.07.03).
    static uintptr_t InteractionGlobalFromHasSlot(uintptr_t labelSlot)
    {
        if (!labelSlot) return 0;
        uintptr_t fn = 0;
        if (!mem::ReadPtr(labelSlot - 5 * sizeof(uintptr_t), &fn) || !mem::InImage(fn)) return 0;
        fn = ThroughThunk(fn);
        uint8_t b[32] = {};
        if (!mem::ReadBytes(fn, b, sizeof b)) return 0;
        uint64_t gRva = 0;
        if (compat::ExtractInteractionGlobalFromCode(b, sizeof b, mem::Rva(fn), &gRva))
        {
            const uintptr_t g = mem::Game().base + static_cast<uintptr_t>(gRva);
            if (mem::InImage(g) && mem::IsWritableData(g)) return g;
        }
        return 0;
    }

    static uintptr_t FindCondition(const char* rtti, const char* label, char* outLabel, size_t n,
                                   uintptr_t* outLabelSlot = nullptr, bool* outViaLabel = nullptr)
    {
        if (outLabelSlot) *outLabelSlot = 0;
        if (outViaLabel) *outViaLabel = false;
        uintptr_t vt[8] = {};
        const int nv = mem::FindVtablesByName(rtti, vt, 8);
        if (nv > 0)
        {
            for (int v = 0; v < nv; ++v)
                for (int i = 0; i < 64; ++i)
                {
                    uintptr_t fn = 0;
                    if (!mem::ReadPtr(vt[v] + i * 8, &fn) || !mem::InImage(fn)) break;
                    if (!LabelAt(fn, outLabel, n) || !strstr(outLabel, label)) continue;
                    uintptr_t target = 0;
                    if (!mem::ReadPtr(vt[v] + (i + 1) * 8, &target) || !mem::InImage(target)) break;
                    if (outLabelSlot) *outLabelSlot = vt[v] + i * 8;
                    return ThroughThunk(target);
                }
            return 0;
        }
        const uintptr_t viaLabel = FindConditionByLabel(label, outLabel, n, outLabelSlot);
        if (viaLabel && outViaLabel) *outViaLabel = true;
        return viaLabel;
    }

    // Both halves of the row that lets a pet loot: the loose item and the body.
    // See signatures.h for the row itself. Either hook missing leaves the
    // switch half working, which is worse to explain than not working at all,
    // so it takes both or it reports that it has none.
    static void InstallPetLooting()
    {
        // Signatures and the table layout are resolved before any hook goes
        // in, so the row the body hook compares against until interactioninfo
        // has been read is this build's.
        if (!g_interRowsDone)
        {
            InterlockedExchange(&g_deadLootPetRow, DeadLootPetFallback());
            LOG("[pet] until interactioninfo is read, the body half of the pet switch refuses interaction row %u, "
                "%s's place in the %s table", DeadLootPetFallback(), ml::sig::kRowKey_DeadLootPet,
                game::Tables3840() ? "1.0.0.3840" : "1.0.0.3392 to 1.0.0.3732");
        }
        char petLabel[160] = "", hasLabel[160] = "";
        uintptr_t hasSlot = 0;
        bool petViaLabel = false, hasViaLabel = false;
        const uintptr_t pet = FindCondition(ml::sig::kRtti_CondPetLooting, ml::sig::kLabel_PetLooting,
                                            petLabel, sizeof petLabel, nullptr, &petViaLabel);
        const uintptr_t has = FindCondition(ml::sig::kRtti_CondHasInteraction, ml::sig::kLabel_HasInteraction,
                                            hasLabel, sizeof hasLabel, &hasSlot, &hasViaLabel);
        if (pet)
        {
            char d[48] = {};
            snprintf(d, sizeof d, "%s +0x%llX", petViaLabel ? "label" : "RTTI", static_cast<unsigned long long>(mem::Rva(pet)));
            compat::SetCompatStatus("IsPetLooting", petViaLabel ? compat::CompatState::Fallback : compat::CompatState::Ok, d);
        }
        else compat::SetCompatStatus("IsPetLooting", compat::CompatState::Fail, "missing");

        if (has)
        {
            char d[48] = {};
            snprintf(d, sizeof d, "%s +0x%llX", hasViaLabel ? "label" : "RTTI", static_cast<unsigned long long>(mem::Rva(has)));
            compat::SetCompatStatus("HasInteraction", hasViaLabel ? compat::CompatState::Fallback : compat::CompatState::Ok, d);
        }
        else compat::SetCompatStatus("HasInteraction", compat::CompatState::Fail, "missing");

        uintptr_t resolvedIg = 0;
        if (hasSlot)
        {
            const uintptr_t ig = InteractionGlobalFromHasSlot(hasSlot);
            if (ig)
            {
                resolvedIg = ig;
                game::SetInteractionTableGlobal(ig);
                LOG("[pet] %s global +0x%llX resolved via HasInteraction vtable",
                    ml::sig::kStr_InteractionTable, static_cast<unsigned long long>(mem::Rva(ig)));
            }
        }
        if (resolvedIg)
        {
            char d[48] = {};
            snprintf(d, sizeof d, "slot-5 +0x%llX", static_cast<unsigned long long>(mem::Rva(resolvedIg)));
            compat::SetCompatStatus("interactioninfo", compat::CompatState::Fallback, d);
        }
        else compat::SetCompatStatus("interactioninfo", compat::CompatState::Fail, "slot-5 missing");
        if (!pet || !has)
        {
            LOG_ERR("[pet] the conditions behind pet looting were not both found on this build (%s, %s), so nothing is "
                    "hooked and the switch that stops pets looting does nothing this session.",
                    pet ? "the loose-item one is there" : "the loose-item one is missing",
                    has ? "the body one is there" : "the body one is missing");
            return;
        }
        if (petViaLabel || hasViaLabel)
            LOG("[pet] resolved condition vtable(s) via UTF-16 label stub (RTTI stripped): loose-item=%s, body=%s",
                petViaLabel ? "label" : "rtti", hasViaLabel ? "label" : "rtti");
        const bool a = Hook("pet looting condition", pet, reinterpret_cast<void*>(&hkPetLooting),
                            reinterpret_cast<void**>(&oPetLooting));
        const bool b = Hook("pet body interaction", has, reinterpret_cast<void*>(&hkHasInteraction),
                            reinterpret_cast<void**>(&oHasInteraction));
        g_petLootingHooked = a && b;
        if (g_petLootingHooked)
            LOG_OK("[pet] pet looting hooked: +%llX labelled \"%s\" for loose items, +%llX labelled \"%s\" for bodies. "
                   "Stop pets taking loose items is %s, stop pets looting bodies is %s.",
                   static_cast<unsigned long long>(pet - mem::Game().base), petLabel,
                   static_cast<unsigned long long>(has - mem::Game().base), hasLabel,
                   Settings::Get().stopPetLooting ? "on" : "off", Settings::Get().stopPetBodies ? "on" : "off");
        else
            LOG_ERR("[pet] only part of pet looting could be hooked (loose items %s, bodies %s), so the switch that "
                    "stops pets looting is reported as unavailable.", a ? "yes" : "no", b ? "yes" : "no");
    }

    // The game's item log, issue #124. fraidnot and xICEMANx117 asked for a
    // way to stop the pickup lines on the right of the screen. The push takes
    // the queue and a slot holding the line; on success it moves the pointer
    // out of the slot and answers 1. Answering 0 with the slot untouched is
    // what it does itself when the queue is full: the line stays in the
    // batch, and the game deletes the whole batch straight after the loop.
    // The setting is read per call, so Reload in the menu turns it on or off
    // without a restart.
    typedef uint64_t (*FnItemLogPush)(void* queue, void* slot);
    static FnItemLogPush oItemLogPush = nullptr;
    static volatile LONG g_itemLogHidden = 0, g_itemLogShown = 0;

    static constexpr uint32_t kLootTickerCap = 64;
    static LootLogEntry g_lootRing[kLootTickerCap]{};
    static std::atomic<uint32_t> g_lootWriteIdx{0};
    static std::atomic<uint32_t> g_lootReadIdx{0};

    static void PushLootTicker(uint16_t row, int64_t count)
    {
        if (row == 0xFFFF || count <= 0) return;
        const uint32_t w = g_lootWriteIdx.load(std::memory_order_relaxed);
        const uint32_t r = g_lootReadIdx.load(std::memory_order_acquire);
        if (w - r >= kLootTickerCap) return;
        g_lootRing[w & (kLootTickerCap - 1)] = { row, count, GetTickCount() };
        g_lootWriteIdx.store(w + 1, std::memory_order_release);
    }

    int DrainLootTicker(LootLogEntry* out, int max)
    {
        if (!out || max <= 0) return 0;
        const uint32_t w = g_lootWriteIdx.load(std::memory_order_acquire);
        uint32_t r = g_lootReadIdx.load(std::memory_order_relaxed);
        int n = 0;
        while (r != w && n < max)
        {
            out[n++] = g_lootRing[r & (kLootTickerCap - 1)];
            ++r;
        }
        if (n > 0)
            g_lootReadIdx.store(r, std::memory_order_release);
        return n;
    }

    static uint64_t hkItemLogPush(void* queue, void* slot)
    {
        uintptr_t line = 0;
        uint16_t row = 0xFFFF;
        int64_t count = 0;
        if (mem::ReadPtr(reinterpret_cast<uintptr_t>(slot), &line))
        {
            mem::Read16(line + ml::sig::kOff_ItemLog_Row, &row);
            mem::Read64(line + ml::sig::kOff_ItemLog_Count, reinterpret_cast<uint64_t*>(&count));
        }
        PushLootTicker(row, count);

        if (!Settings::Get().hideItemLog)
        {
            // Counted so the first line shown after it is turned off says so.
            if (InterlockedIncrement(&g_itemLogShown) == 1 && g_itemLogHidden)
                LOG("[itemlog] HideItemLog is off now, so the game's pickup lines show again (%ld hidden before)",
                    static_cast<long>(g_itemLogHidden));
            return oItemLogPush(queue, slot);
        }
        InterlockedExchange(&g_itemLogShown, 0);
        const Item* it = (row != 0xFFFF && State::Get().dataReady.load(std::memory_order_acquire))
            ? ItemDb::ByRow(row) : nullptr;
        const long n = InterlockedIncrement(&g_itemLogHidden);
        LOG("[itemlog] hid the game's pickup line for %s x%lld (row %u, line %p), %ld hidden this session",
            it && !it->name.empty() ? it->name.c_str() : "an item the table cannot name",
            static_cast<long long>(count), static_cast<unsigned>(row), reinterpret_cast<void*>(line), n);
        return 0;
    }

    static void InstallItemLog()
    {
        size_t hits = 0;
        const uintptr_t at = mem::FindUnique(ml::sig::kSig_ItemLogPush, &hits);
        if (!at)
        {
            LOG_ERR("[itemlog] the call that adds a line to the game's item log was not found (%d matches), so "
                    "HideItemLog does nothing this session. The game has probably been updated.",
                    static_cast<int>(hits));
            return;
        }
        const uintptr_t site = at + ml::sig::kOff_ItemLogPush_Call;
        const uintptr_t callee = mem::RipAt(site, 5);
        char why[96];
        if (!mem::InImage(callee)
            || !farhook::InstallCallSite("item log push", site, reinterpret_cast<void*>(&hkItemLogPush),
                                         reinterpret_cast<void**>(&oItemLogPush), why, sizeof why))
        {
            if (!mem::InImage(callee)) snprintf(why, sizeof why, "the call goes outside the game, to %p", reinterpret_cast<void*>(callee));
            LOG_ERR("[itemlog] the item log call at +0x%llX could not be redirected: %s. HideItemLog does nothing "
                    "this session.", static_cast<unsigned long long>(mem::Rva(site)), why);
            return;
        }
        LOG_OK("[itemlog] item log call at +0x%llX redirected, its push is +0x%llX. HideItemLog is %s; money lines "
               "are not touched.", static_cast<unsigned long long>(mem::Rva(site)),
               static_cast<unsigned long long>(mem::Rva(callee)), Settings::Get().hideItemLog ? "on" : "off");
    }

    static SRWLOCK g_capAuditLock = SRWLOCK_INIT;
    static uintptr_t g_capAuditedHolders[4] = {};
    static int g_capAuditedN = 0;
    static uint8_t g_capAuditedPolicyTypes[4] = {};
    static DWORD g_capAuditLastMs = 0;

    static void ResetCapAuditState()
    {
        AcquireSRWLockExclusive(&g_capAuditLock);
        g_capAuditedN = 0;
        g_capAuditLastMs = 0;
        ReleaseSRWLockExclusive(&g_capAuditLock);
    }

    static bool ShouldLogCapAudit(void* holder, bool changed, uint8_t policyTypes)
    {
        const uintptr_t addr = reinterpret_cast<uintptr_t>(holder);
        const DWORD now = GetTickCount();
        AcquireSRWLockExclusive(&g_capAuditLock);
        int seenIdx = -1;
        for (int i = 0; i < g_capAuditedN; ++i)
            if (g_capAuditedHolders[i] == addr) { seenIdx = i; break; }
        bool allow = false;
        if (changed)
        {
            if (seenIdx >= 0)
                g_capAuditedPolicyTypes[seenIdx] = policyTypes;
            else if (g_capAuditedN < 4)
            {
                g_capAuditedHolders[g_capAuditedN] = addr;
                g_capAuditedPolicyTypes[g_capAuditedN] = policyTypes;
                ++g_capAuditedN;
            }
            allow = true;
            g_capAuditLastMs = now;
        }
        else if (seenIdx < 0)
        {
            if (g_capAuditedN < 4)
            {
                g_capAuditedHolders[g_capAuditedN] = addr;
                g_capAuditedPolicyTypes[g_capAuditedN] = policyTypes;
                ++g_capAuditedN;
            }
            if (g_capAuditLastMs == 0 || now - g_capAuditLastMs >= 1000)
            {
                allow = true;
                g_capAuditLastMs = now;
            }
        }
        else if (g_capAuditedPolicyTypes[seenIdx] != policyTypes)
        {
            g_capAuditedPolicyTypes[seenIdx] = policyTypes;
            allow = true;
            g_capAuditLastMs = now;
        }
        ReleaseSRWLockExclusive(&g_capAuditLock);
        return allow;
    }

    void SetKnownPlayerHolder(void* holder, uint32_t ownerEid)
    {
        if (!holder)
        {
            g_playerHolders.Clear();
            AcquireSRWLockExclusive(&g_capSkipLock);
            g_capSkippedN = 0;
            ReleaseSRWLockExclusive(&g_capSkipLock);
            // Keep g_vanillaCaps intact across transient >20 m ForgetHolder()
            // scan pauses so inflated buckets are never re-recorded as vanilla
            // baselines; InitBuckets overwrites entries on fresh buckets and
            // Remove() clears the cache on full teardown.
            AcquireSRWLockExclusive(&g_capStateLock);
            g_pendingHolders.Clear();
            ReleaseSRWLockExclusive(&g_capStateLock);
            ResetCapAuditState();
            return;
        }
        g_playerHolders.SetClient(holder, ownerEid);

        // If InitBuckets / SetInventoryExpand already initialized the server
        // holder for this actor before OnGameTick/InventoryRefresh switched
        // ownerEid (e.g. teleport/actor swap A0100001 -> A0100067), adopt and
        // expand it immediately once its live ownerEid still matches.
        const uint32_t resolvedEid = g_playerHolders.OwnerEid();
        if (resolvedEid != 0 && g_playerHolders.Server() == nullptr)
        {
            const uintptr_t clientAddr = reinterpret_cast<uintptr_t>(holder);
            for (int tries = 0; tries < ml::loot::PendingPlayerHolderCache::kCapacity; ++tries)
            {
                AcquireSRWLockExclusive(&g_capStateLock);
                const uintptr_t candAddr = g_pendingHolders.TakeMatchingServer(resolvedEid, clientAddr);
                ReleaseSRWLockExclusive(&g_capStateLock);
                if (!candAddr) break;
                void* const cand = reinterpret_cast<void*>(candAddr);
                if (ml::loot::ReadHolderOwnerEid(cand) != resolvedEid) continue;
                g_playerHolders.SetServer(cand);
                LOG("[cap] adopted cached server player holder %p (owner=%08X) on actor switch",
                    cand, resolvedEid);
                ApplyConfiguredBucketCaps(cand);
                break;
            }
        }
    }

    void SetKnownServerPlayerHolder(void* holder)
    {
        if (!holder) return;
        const uintptr_t prev = reinterpret_cast<uintptr_t>(g_playerHolders.Server());
        const uintptr_t next = reinterpret_cast<uintptr_t>(holder);
        if (prev == next) return;
        g_playerHolders.SetServer(holder);
        uint16_t b0Cap = 0, b0SlotN = 0;
        uintptr_t barr = 0; uint32_t bn = 0;
        char detail[128] = "";
        if (ml::loot::detail::SafeReadPtr(next + ml::sig::kOff_Inv_Buckets, &barr) &&
            ml::loot::detail::SafeRead32(next + ml::sig::kOff_Inv_BucketN, &bn) && bn > 0 && bn <= 64)
        {
            int w = 0;
            w += snprintf(detail + w, sizeof detail - w, " buckets=%u", bn);
            uintptr_t bk = 0;
            if (ml::loot::detail::SafeReadPtr(barr + 8ull * ml::sig::kInv_BagBucket, &bk) &&
                ml::loot::detail::SafeRead16(bk + ml::sig::kOff_Bucket_Cap, &b0Cap))
            {
                ml::loot::detail::SafeRead16(bk + ml::sig::kOff_Bucket_SlotN, &b0SlotN);
                w += snprintf(detail + w, sizeof detail - w, " bk[0]=%u(slotN=%u)", b0Cap, b0SlotN);
            }
        }
        LOG("[cap] recorded server player holder %p (owner=%08X)%s",
            holder, g_playerHolders.OwnerEid(), detail);
    }

    bool NeedsServerPlayerHolder()
    {
        return g_playerHolders.Client() != nullptr && g_playerHolders.Server() == nullptr;
    }

    bool MatchesKnownPlayerOwnerEid(uint32_t eid)
    {
        const uint32_t want = g_playerHolders.OwnerEid();
        return eid != 0 && want != 0 && eid == want;
    }

    void ApplyConfiguredBucketCaps(void* holderOrComponent)
    {
        if (!holderOrComponent) return;
        RecordHolderVanillaCaps(holderOrComponent, false);
        const Config& cfg = Settings::Get();
        ml::loot::BucketCapPolicy policy = game::ResolveBucketCapPolicy();
        if (policy.bagType == 0xFFFF)
        {
            const uint16_t cachedBag = g_bagBucketType.load(std::memory_order_relaxed);
            if (cachedBag != 0xFFFF) policy.bagType = cachedBag;
        }
        uint16_t bagType = 0xFFFF;
        ml::loot::BucketCapSummary summary{};
        const int changed = ml::loot::ApplyConfiguredBucketCapsWithConfig(
            holderOrComponent, cfg.bagMaxSlots, cfg.storageMaxSlots, &bagType, &summary, &policy);
        if (bagType != 0xFFFF)
            g_bagBucketType.store(bagType, std::memory_order_relaxed);
        if (ShouldLogCapAudit(holderOrComponent, changed > 0, policy.storageTypeCount))
        {
            const char* role = (holderOrComponent == g_playerHolders.Server()) ? "server"
                             : (holderOrComponent == g_playerHolders.Client()) ? "client"
                                                                               : "holder";
            char bumped[256] = "";
            char skipped[512] = "";
            int bw = 0, sw = 0;
            for (int i = 0; i < summary.entryCount; ++i)
            {
                const ml::loot::BucketCapEntry& e = summary.entries[i];
                if (e.changed)
                {
                    if (bw < static_cast<int>(sizeof bumped) - 36)
                        bw += snprintf(bumped + bw, sizeof bumped - bw, "%s%u(t%u):%u->%u",
                                       bw ? " " : "", e.idx, e.type, e.oldCap, e.newCap);
                }
                else if (sw < static_cast<int>(sizeof skipped) - 32)
                {
                    sw += snprintf(skipped + sw, sizeof skipped - sw, "%s%u(t%u,cap=%u)",
                                   sw ? " " : "", e.idx, e.type, e.oldCap);
                }
            }
            LOG("[inv] cap %s on %s %p (bagMax=%d, storageMax=%d, policyTypes=%u): bumped=[%s] skipped=[%s]",
                changed > 0 ? "updated" : "audit", role, holderOrComponent,
                cfg.bagMaxSlots, cfg.storageMaxSlots, static_cast<unsigned>(policy.storageTypeCount),
                bw ? bumped : "none", sw ? skipped : "none");
        }
    }

    void ApplyConfiguredBucketCapsToKnownServerHolder()
    {
        if (void* const server = g_playerHolders.Server())
            ApplyConfiguredBucketCaps(server);
    }

    static void ApplyConfiguredBucketCapsIfPlayer(const char* what, uint64_t a1, bool freshVanillaCaps = false)
    {
        void* const cand = reinterpret_cast<void*>(a1);
        const uint32_t ownerEid = ml::loot::ReadHolderOwnerEid(cand);
        const bool playerTagged = (ownerEid != 0) && (static_cast<uint8_t>(ownerEid >> 24) == game::kTagPlayer);

        if (!g_playerHolders.Client() && !g_playerHolders.Server())
        {
            if (playerTagged)
            {
                if (freshVanillaCaps) RecordHolderVanillaCaps(cand, true);
                AcquireSRWLockExclusive(&g_capStateLock);
                g_pendingHolders.Record(static_cast<uintptr_t>(a1), ownerEid, game::kTagPlayer);
                ReleaseSRWLockExclusive(&g_capStateLock);
            }
            return; // Defer until player holder resolves; OnGameTick/InventoryRefresh will apply.
        }
        bool adoptedServer = false;
        if (!g_playerHolders.MatchesOrAdoptServer(cand, &adoptedServer))
        {
            if (playerTagged)
            {
                if (freshVanillaCaps) RecordHolderVanillaCaps(cand, true);
                AcquireSRWLockExclusive(&g_capStateLock);
                g_pendingHolders.Record(static_cast<uintptr_t>(a1), ownerEid, game::kTagPlayer);
                ReleaseSRWLockExclusive(&g_capStateLock);
            }
            LogCapSkippedOnce(what, static_cast<uintptr_t>(a1),
                              ownerEid, g_playerHolders.OwnerEid());
            return;
        }
        if (freshVanillaCaps) RecordHolderVanillaCaps(cand, true);
        if (adoptedServer)
            LOG("[cap] recognized server player holder %p (owner=%08X) in %s",
                cand, g_playerHolders.OwnerEid(), what);
        ApplyConfiguredBucketCaps(cand);
    }

    static uint64_t hkInitBuckets(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4,
                                  uint64_t a5, uint64_t a6, uint64_t a7, uint64_t a8)
    {
        const uint64_t r = oInitBuckets(a1, a2, a3, a4, a5, a6, a7, a8);
        ApplyConfiguredBucketCapsIfPlayer("InitBuckets", a1, true);
        return r;
    }

    static uintptr_t FindBucketByTypeInHolder(void* holderOrComponent, uint16_t wantType)
    {
        const uintptr_t holder = reinterpret_cast<uintptr_t>(holderOrComponent);
        if (!ml::loot::detail::PlausiblePtr(holder)) return 0;
        uintptr_t barr = 0;
        uint32_t bn = 0;
        if (!ml::loot::detail::SafeReadPtr(holder + ml::sig::kOff_Inv_Buckets, &barr) ||
            !ml::loot::detail::SafeRead32(holder + ml::sig::kOff_Inv_BucketN, &bn) ||
            bn == 0 || bn > 64)
            return 0;
        for (uint32_t i = 0; i < bn; ++i)
        {
            uintptr_t bk = 0;
            uint16_t btype = 0xFFFF;
            if (ml::loot::detail::SafeReadPtr(barr + 8ull * i, &bk) &&
                ml::loot::detail::SafeRead16(bk + ml::sig::kOff_Bucket_Type, &btype) &&
                btype == wantType)
                return bk;
        }
        return 0;
    }

    static uint64_t hkSetInventoryExpand(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4,
                                         uint64_t a5, uint64_t a6, uint64_t a7, uint64_t a8)
    {
        // Symmetric pre-call restore: SetInventoryExpand calls ClampExpandDelta
        // internally before recomputing cap = baseSlots + expand. Restoring the
        // vanilla cap guarantees ClampExpandDelta never sees an inflated +0x14.
        const uint16_t targetType = static_cast<uint16_t>(a3 & 0xFFFFu);
        const uintptr_t targetBk = FindBucketByTypeInHolder(reinterpret_cast<void*>(a1), targetType);
        uint16_t baseSlots = 0, maxCap = 0;
        const bool hasInvInfo = (targetType != 0xFFFF) && game::LookupInvInfoCaps(targetType, &baseSlots, &maxCap);
        if (targetBk)
        {
            uint16_t curCap = 0, curReq = 0, curExp = 0, curSetExp = 0;
            if (ml::loot::detail::SafeRead16(targetBk + ml::sig::kOff_Bucket_Cap, &curCap))
            {
                ml::loot::detail::SafeRead16(targetBk + ml::loot::kOff_Bucket_ReqExpands, &curReq);
                ml::loot::detail::SafeRead16(targetBk + ml::sig::kOff_Bucket_Expands, &curExp);
                ml::loot::detail::SafeRead16(targetBk + ml::loot::kOff_Bucket_SetExpands, &curSetExp);
                WarnIfBucketExpandsCorrupt(targetBk, targetType, curCap, curReq, curExp);
                uint16_t savedVanilla = 0;
                AcquireSRWLockShared(&g_capStateLock);
                const bool hasSaved = g_vanillaCaps.Find(targetBk, &savedVanilla);
                ReleaseSRWLockShared(&g_capStateLock);
                const uint16_t effExp = ml::loot::EffectiveBucketExpands(curExp, curSetExp);
                const ml::loot::ExpandRestorePlan plan =
                    ml::loot::PlanVanillaCapRestoreForExpand(curCap, effExp, hasSaved, savedVanilla,
                                                             hasInvInfo, baseSlots, maxCap);
                if (plan.shouldRestore)
                    ml::loot::detail::SafeWrite16(targetBk + ml::sig::kOff_Bucket_Cap, plan.restoreCap);
            }
        }
        const uint64_t r = oSetInvExpand(a1, a2, a3, a4, a5, a6, a7, a8);
        if (targetBk)
        {
            uint16_t postCap = 0, postReq = 0, postExp = 0, postSetExp = 0;
            if (ml::loot::detail::SafeRead16(targetBk + ml::sig::kOff_Bucket_Cap, &postCap))
            {
                ml::loot::detail::SafeRead16(targetBk + ml::loot::kOff_Bucket_ReqExpands, &postReq);
                ml::loot::detail::SafeRead16(targetBk + ml::sig::kOff_Bucket_Expands, &postExp);
                ml::loot::detail::SafeRead16(targetBk + ml::loot::kOff_Bucket_SetExpands, &postSetExp);
                WarnIfBucketExpandsCorrupt(targetBk, targetType, postCap, postReq, postExp);
                uint16_t safePost = 0;
                if (ml::loot::ComputeSafeVanillaBaseline(postCap, ml::loot::EffectiveBucketExpands(postExp, postSetExp),
                                                         hasInvInfo, baseSlots, maxCap, &safePost))
                {
                    AcquireSRWLockExclusive(&g_capStateLock);
                    g_vanillaCaps.Set(targetBk, safePost);
                    ReleaseSRWLockExclusive(&g_capStateLock);
                }
            }
        }
        ApplyConfiguredBucketCapsIfPlayer("SetInventoryExpand", a1, false);
        return r;
    }

    static uint64_t hkApplyInventoryExpand(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4,
                                           uint64_t a5, uint64_t a6, uint64_t a7, uint64_t a8)
    {
        const uintptr_t bk = static_cast<uintptr_t>(a1);
        uint16_t preType = 0xFFFF, preCap = 0, preReq = 0, preExp = 0, preSetExp = 0;
        uint16_t baseSlots = 0, maxCap = 0;
        bool hasInvInfo = false;
        bool hasSavedVanilla = false;
        ml::loot::ExpandRestorePlan plan{};
        if (ml::loot::detail::PlausiblePtr(bk) &&
            ml::loot::detail::SafeRead16(bk + ml::sig::kOff_Bucket_Cap, &preCap))
        {
            ml::loot::detail::SafeRead16(bk + ml::sig::kOff_Bucket_Type, &preType);
            ml::loot::detail::SafeRead16(bk + ml::loot::kOff_Bucket_ReqExpands, &preReq);
            ml::loot::detail::SafeRead16(bk + ml::sig::kOff_Bucket_Expands, &preExp);
            ml::loot::detail::SafeRead16(bk + ml::loot::kOff_Bucket_SetExpands, &preSetExp);
            WarnIfBucketExpandsCorrupt(bk, preType, preCap, preReq, preExp);
            hasInvInfo = (preType != 0xFFFF) && game::LookupInvInfoCaps(preType, &baseSlots, &maxCap);
            uint16_t savedVanilla = 0;
            AcquireSRWLockShared(&g_capStateLock);
            hasSavedVanilla = g_vanillaCaps.Find(bk, &savedVanilla);
            ReleaseSRWLockShared(&g_capStateLock);
            const uint16_t effExp = ml::loot::EffectiveBucketExpands(preExp, preSetExp);
            plan = ml::loot::PlanVanillaCapRestoreForExpand(preCap, effExp, hasSavedVanilla, savedVanilla,
                                                            hasInvInfo, baseSlots, maxCap);
            if (plan.shouldRestore)
                ml::loot::detail::SafeWrite16(bk + ml::sig::kOff_Bucket_Cap, plan.restoreCap);
        }

        const uint64_t r = oApplyInvExpand(a1, a2, a3, a4, a5, a6, a7, a8);

        uint16_t postCap = 0, postReq = 0, postExp = 0, postSetExp = 0;
        uint16_t safePost = 0;
        bool hasSafePost = false;
        const bool readPost = ml::loot::detail::PlausiblePtr(bk) &&
                              ml::loot::detail::SafeRead16(bk + ml::sig::kOff_Bucket_Cap, &postCap);
        if (readPost)
        {
            ml::loot::detail::SafeRead16(bk + ml::loot::kOff_Bucket_ReqExpands, &postReq);
            ml::loot::detail::SafeRead16(bk + ml::sig::kOff_Bucket_Expands, &postExp);
            ml::loot::detail::SafeRead16(bk + ml::loot::kOff_Bucket_SetExpands, &postSetExp);
            WarnIfBucketExpandsCorrupt(bk, preType, postCap, postReq, postExp);
            hasSafePost = ml::loot::ComputeSafeVanillaBaseline(
                postCap, ml::loot::EffectiveBucketExpands(postExp, postSetExp),
                hasInvInfo, baseSlots, maxCap, &safePost);
            if (hasSafePost && (plan.shouldRestore || hasSavedVanilla))
            {
                AcquireSRWLockExclusive(&g_capStateLock);
                g_vanillaCaps.Set(bk, safePost);
                ReleaseSRWLockExclusive(&g_capStateLock);
            }
        }

        if (!g_playerHolders.Client() && !g_playerHolders.Server())
            return r; // Defer until player holder resolves.
        uint32_t bucketIdx = g_playerHolders.FindBucketIndex(reinterpret_cast<void*>(a1));
        if (bucketIdx == UINT32_MAX)
        {
            // If this bucket belongs to a cached transition server holder whose
            // ownerEid already matches the active player, adopt it now.
            const uint32_t wantEid = g_playerHolders.OwnerEid();
            if (wantEid != 0 && g_playerHolders.Server() == nullptr)
            {
                uint32_t pendingIdx = UINT32_MAX;
                AcquireSRWLockShared(&g_capStateLock);
                const uintptr_t pendingHolder =
                    g_pendingHolders.FindHolderForBucket(reinterpret_cast<void*>(a1), wantEid, &pendingIdx);
                ReleaseSRWLockShared(&g_capStateLock);
                if (pendingHolder &&
                    ml::loot::ReadHolderOwnerEid(reinterpret_cast<void*>(pendingHolder)) == wantEid)
                {
                    g_playerHolders.SetServer(reinterpret_cast<void*>(pendingHolder));
                    bucketIdx = pendingIdx;
                    LOG("[cap] adopted cached server player holder %p (owner=%08X) in ApplyInventoryExpand",
                        reinterpret_cast<void*>(pendingHolder), wantEid);
                }
            }
        }
        if (bucketIdx == UINT32_MAX)
        {
            LogCapSkippedOnce("ApplyInventoryExpand", static_cast<uintptr_t>(a1));
            return r;
        }
        if (hasSafePost)
        {
            AcquireSRWLockExclusive(&g_capStateLock);
            g_vanillaCaps.Set(bk, safePost);
            ReleaseSRWLockExclusive(&g_capStateLock);
        }
        // ApplyInventoryExpand takes a single Bucket* in rcx (a1). Apply the
        // exact same bucket policy used by ApplyConfiguredBucketCaps so
        // equipment/quest/camp/secondary buckets are never expanded.
        ml::loot::BucketCapPolicy policy = game::ResolveBucketCapPolicy();
        if (policy.bagType == 0xFFFF)
        {
            uint16_t bagType = g_bagBucketType.load(std::memory_order_relaxed);
            if (bagType == 0xFFFF)
            {
                bagType = game::InvTypeLookup(2);
                if (bagType != 0xFFFF) g_bagBucketType.store(bagType, std::memory_order_relaxed);
            }
            policy.bagType = bagType;
        }
        const Config& cfg = Settings::Get();
        ml::loot::BucketCapRole role = ml::loot::BucketCapRole::Skip;
        uint16_t btype = 0xFFFF, oldCap = 0, newCap = 0;
        if (ml::loot::ApplyConfiguredSingleBucketCapWithPolicy(
                reinterpret_cast<void*>(a1), bucketIdx, policy,
                cfg.bagMaxSlots, cfg.storageMaxSlots, &role, &btype, &oldCap, &newCap))
        {
            LOG("[inv] cap updated via ApplyInventoryExpand: bk[%u](t%u):%u->%u",
                bucketIdx, btype, oldCap, newCap);
        }
        return r;
    }

    // Shared pre/post vanilla-cap restore wrapper for holder-level inventory
    // expansion routines that inline/call ClampExpandDelta (ServerExpandInvItem
    // 0x142FB6000, ServerApplyExpandMem 0x142FC2FD0, HolderExpandInv 0x140B697D0,
    // HolderExpandSlotNoLock 0x14C92A1D0).
    // Restores any inflated player buckets on `holder` to their saved vanilla cap
    // before invoking the original so ClampExpandDelta computes the true vanilla
    // delta and `maxCap == bucket.cap` checks never trip eErrNoInvalidCount
    // (298648703), then records updated vanilla caps and re-applies configured
    // bag/storage caps.
    struct ExpandDiagEntry
    {
        uintptr_t holder   = 0;
        uint16_t  btype    = 0xFFFF;
        uint16_t  fromCap  = 0;
        uint16_t  toCap    = 0;
        bool      restored = false;
        DWORD     lastMs   = 0;
    };
    static ExpandDiagEntry g_expandDiag[8] = {};
    static int             g_expandDiagN = 0;

    static bool ShouldLogExpandDiag(uintptr_t holder, uint16_t btype,
                                    uint16_t fromCap, uint16_t toCap, bool restored)
    {
        const DWORD now = GetTickCount();
        bool allow = false;
        AcquireSRWLockExclusive(&g_capStateLock);
        int idx = -1;
        for (int i = 0; i < g_expandDiagN; ++i)
        {
            if (g_expandDiag[i].holder == holder && g_expandDiag[i].btype == btype)
            {
                idx = i;
                break;
            }
        }
        if (idx < 0)
        {
            idx = (g_expandDiagN < 8) ? g_expandDiagN++ : 0;
            g_expandDiag[idx] = { holder, btype, fromCap, toCap, restored, now };
            allow = true;
        }
        else
        {
            ExpandDiagEntry& e = g_expandDiag[idx];
            const bool changed = (e.fromCap != fromCap || e.toCap != toCap || e.restored != restored);
            if (changed || (now - e.lastMs) >= 10000)
            {
                e.fromCap = fromCap;
                e.toCap = toCap;
                e.restored = restored;
                e.lastMs = now;
                allow = true;
            }
        }
        ReleaseSRWLockExclusive(&g_capStateLock);
        return allow;
    }

    static uint64_t WrapHolderExpandCall(const char* what, Fn8 origFn,
                                         uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4,
                                         uint64_t a5, uint64_t a6, uint64_t a7, uint64_t a8)
    {
        uintptr_t trackedBk[64] = {};
        uint16_t  trackedType[64] = {};
        bool      trackedHasInvInfo[64] = {};
        uint16_t  trackedBase[64] = {};
        uint16_t  trackedMax[64] = {};
        int       trackedN = 0;

        const uintptr_t holder = static_cast<uintptr_t>(a1);
        uintptr_t barr = 0;
        uint32_t bn = 0;
        if (ml::loot::detail::PlausiblePtr(holder) &&
            ml::loot::detail::SafeReadPtr(holder + ml::sig::kOff_Inv_Buckets, &barr) &&
            ml::loot::detail::SafeRead32(holder + ml::sig::kOff_Inv_BucketN, &bn) &&
            bn > 0 && bn <= 64)
        {
            for (uint32_t i = 0; i < bn; ++i)
            {
                uintptr_t bk = 0;
                if (!ml::loot::detail::SafeReadPtr(barr + 8ull * i, &bk)) continue;
                uint16_t btype = 0xFFFF, curCap = 0, curReq = 0, curExp = 0, curSetExp = 0;
                if (!ml::loot::detail::SafeRead16(bk + ml::sig::kOff_Bucket_Cap, &curCap)) continue;
                ml::loot::detail::SafeRead16(bk + ml::sig::kOff_Bucket_Type, &btype);
                ml::loot::detail::SafeRead16(bk + ml::loot::kOff_Bucket_ReqExpands, &curReq);
                ml::loot::detail::SafeRead16(bk + ml::sig::kOff_Bucket_Expands, &curExp);
                ml::loot::detail::SafeRead16(bk + ml::loot::kOff_Bucket_SetExpands, &curSetExp);
                WarnIfBucketExpandsCorrupt(bk, btype, curCap, curReq, curExp);

                uint16_t baseSlots = 0, maxCap = 0;
                const bool hasInvInfo = (btype != 0xFFFF) && game::LookupInvInfoCaps(btype, &baseSlots, &maxCap);
                const uint16_t effExp = ml::loot::EffectiveBucketExpands(curExp, curSetExp);

                uint16_t savedVanilla = 0;
                AcquireSRWLockShared(&g_capStateLock);
                const bool hasSaved = g_vanillaCaps.Find(bk, &savedVanilla);
                ReleaseSRWLockShared(&g_capStateLock);

                const ml::loot::ExpandRestorePlan plan =
                    ml::loot::PlanVanillaCapRestoreForExpand(curCap, effExp, hasSaved, savedVanilla,
                                                             hasInvInfo, baseSlots, maxCap);
                if (plan.shouldRestore)
                {
                    ml::loot::detail::SafeWrite16(bk + ml::sig::kOff_Bucket_Cap, plan.restoreCap);
                    if (ShouldLogExpandDiag(holder, btype, curCap, plan.restoreCap, true))
                        LOG("[cap] %s pre-restore holder=%p t%u cap=%u->%u (exp=%u base=%u max=%u reason=%s)",
                            what, reinterpret_cast<void*>(holder), static_cast<unsigned>(btype),
                            static_cast<unsigned>(curCap), static_cast<unsigned>(plan.restoreCap),
                            static_cast<unsigned>(effExp), static_cast<unsigned>(baseSlots),
                            static_cast<unsigned>(maxCap), plan.usedDerived ? "derived" : "saved");
                }
                else if (hasInvInfo && maxCap > 0 && curCap > maxCap)
                {
                    if (ShouldLogExpandDiag(holder, btype, curCap, curCap, false))
                        LOG("[cap] %s inflated bucket not restored holder=%p t%u cap=%u > max=%u (exp=%u base=%u corrupt=%d hasSaved=%d saved=%u)",
                            what, reinterpret_cast<void*>(holder), static_cast<unsigned>(btype),
                            static_cast<unsigned>(curCap), static_cast<unsigned>(maxCap),
                            static_cast<unsigned>(effExp), static_cast<unsigned>(baseSlots),
                            plan.corruptExpands ? 1 : 0, hasSaved ? 1 : 0, static_cast<unsigned>(savedVanilla));
                }

                if ((plan.shouldRestore || hasSaved || hasInvInfo) && trackedN < 64)
                {
                    trackedBk[trackedN] = bk;
                    trackedType[trackedN] = btype;
                    trackedHasInvInfo[trackedN] = hasInvInfo;
                    trackedBase[trackedN] = baseSlots;
                    trackedMax[trackedN] = maxCap;
                    ++trackedN;
                }
            }
        }

        const uint64_t r = origFn(a1, a2, a3, a4, a5, a6, a7, a8);

        for (int i = 0; i < trackedN; ++i)
        {
            const uintptr_t bk = trackedBk[i];
            uint16_t postCap = 0, postReq = 0, postExp = 0, postSetExp = 0;
            if (ml::loot::detail::SafeRead16(bk + ml::sig::kOff_Bucket_Cap, &postCap))
            {
                ml::loot::detail::SafeRead16(bk + ml::loot::kOff_Bucket_ReqExpands, &postReq);
                ml::loot::detail::SafeRead16(bk + ml::sig::kOff_Bucket_Expands, &postExp);
                ml::loot::detail::SafeRead16(bk + ml::loot::kOff_Bucket_SetExpands, &postSetExp);
                WarnIfBucketExpandsCorrupt(bk, trackedType[i], postCap, postReq, postExp);
                uint16_t safePost = 0;
                if (ml::loot::ComputeSafeVanillaBaseline(
                        postCap, ml::loot::EffectiveBucketExpands(postExp, postSetExp),
                        trackedHasInvInfo[i], trackedBase[i], trackedMax[i], &safePost))
                {
                    AcquireSRWLockExclusive(&g_capStateLock);
                    g_vanillaCaps.Set(bk, safePost);
                    ReleaseSRWLockExclusive(&g_capStateLock);
                }
            }
        }

        ApplyConfiguredBucketCapsIfPlayer(what, a1, false);
        return r;
    }

    static FnCondition oCheckInvMaxSlotCount = nullptr;
    static uint64_t    g_checkMaxSlotLastLogKey = 0;

    using FnGetActorBucketCap = uint16_t (*)(void*, uint16_t);
    static FnGetActorBucketCap oGetActorBucketCap = nullptr;
    static uintptr_t           g_vendorExpandPrecheckRet = 0;
    static uint64_t            g_vendorPrecheckLastLogKey = 0;

    static void* ResolvePlayerHolderForConditionCtx(void* ctx)
    {
        const uintptr_t c = reinterpret_cast<uintptr_t>(ctx);
        if (!ml::loot::detail::PlausiblePtr(c)) return nullptr;

        for (int i = 0; i < 2; ++i)
        {
            uintptr_t actor = 0;
            if (!ml::loot::detail::SafeReadPtr(c + kOff_Ctx_Entity[i], &actor) || !actor)
                continue;

            uint32_t eid = 0;
            if (!game::Eid(actor, &eid) || eid == 0)
                continue;

            if (static_cast<uint8_t>(eid >> 24) != game::kTagPlayer)
                continue;

            if (MatchesKnownPlayerOwnerEid(eid))
            {
                if (void* const srv = g_playerHolders.Server()) return srv;
                const uintptr_t directHolder = game::HolderNow(actor);
                if (directHolder &&
                    g_playerHolders.MatchesOrAdoptServer(reinterpret_cast<void*>(directHolder)))
                    return g_playerHolders.Server() ? g_playerHolders.Server() : reinterpret_cast<void*>(directHolder);
                if (void* const cli = g_playerHolders.Client()) return cli;
            }
            else
            {
                const uintptr_t directHolder = game::HolderNow(actor);
                if (directHolder &&
                    g_playerHolders.MatchesOrAdoptServer(reinterpret_cast<void*>(directHolder)))
                    return g_playerHolders.Server() ? g_playerHolders.Server() : reinterpret_cast<void*>(directHolder);
            }
            // Slot 0 was a player entity that did not match our known player holder; do not guess via slot 1.
            if (i == 0) return nullptr;
        }
        return nullptr;
    }

    // Pure read-only hook on CheckInventoryMaxSlotCount [420] (0x1425F0A20):
    // never mutates Bucket::cap (+0x14). Calls the original first, then when a
    // known player's bucket cap is inflated above InventoryInfo->maxCap (+0x12)
    // and expands are uncorrupted, evaluates (derivedVanilla != maxCap) ? 1 : 0
    // so vanilla-maxed players (e.g. 240/240) receive the sellable Medium Bag
    // (1003852) instead of wasting the +3 auto-expand branch.
    static uint64_t hkCheckInventoryMaxSlotCount(void* self, void* ctx, void* a3, void* a4)
    {
        const uint64_t orig = oCheckInvMaxSlotCount ? oCheckInvMaxSlotCount(self, ctx, a3, a4) : kCondUnknown;
        if (orig > 1u) return orig;

        uint16_t invType = 0xFFFF;
        if (!ml::loot::detail::PlausiblePtr(reinterpret_cast<uintptr_t>(self)) ||
            !ml::loot::detail::SafeRead16(reinterpret_cast<uintptr_t>(self) + kOff_CondArg, &invType) ||
            invType == 0xFFFF)
            return orig;

        uint16_t baseSlots = 0, maxCap = 0;
        if (!game::LookupInvInfoCaps(invType, &baseSlots, &maxCap) || maxCap == 0)
            return orig;

        void* const holder = ResolvePlayerHolderForConditionCtx(ctx);
        if (!holder) return orig;

        const uintptr_t bk = FindBucketByTypeInHolder(holder, invType);
        if (!bk) return orig;

        uint16_t curCap = 0, curExp = 0, curSetExp = 0;
        if (!ml::loot::detail::SafeRead16(bk + ml::sig::kOff_Bucket_Cap, &curCap))
            return orig;
        ml::loot::detail::SafeRead16(bk + ml::sig::kOff_Bucket_Expands, &curExp);
        ml::loot::detail::SafeRead16(bk + ml::loot::kOff_Bucket_SetExpands, &curSetExp);

        const uint16_t effExp = ml::loot::EffectiveBucketExpands(curExp, curSetExp);
        const uint8_t adj = ml::loot::EvaluateCheckInventoryMaxSlotCount(
            static_cast<uint8_t>(orig), curCap, effExp, baseSlots, maxCap);
        if (adj != static_cast<uint8_t>(orig))
        {
            const uint64_t key = (static_cast<uint64_t>(invType) << 40)
                               | (static_cast<uint64_t>(curCap) << 24)
                               | (static_cast<uint64_t>(effExp) << 8)
                               | static_cast<uint64_t>(adj);
            bool doLog = false;
            AcquireSRWLockExclusive(&g_capStateLock);
            if (g_checkMaxSlotLastLogKey != key) { g_checkMaxSlotLastLogKey = key; doLog = true; }
            ReleaseSRWLockExclusive(&g_capStateLock);
            if (doLog)
                LOG("[cap] CheckInventoryMaxSlotCount t%u override: %u -> %u (cap=%u exp=%u base=%u max=%u)",
                    static_cast<unsigned>(invType), static_cast<unsigned>(orig), static_cast<unsigned>(adj),
                    static_cast<unsigned>(curCap), static_cast<unsigned>(effExp),
                    static_cast<unsigned>(baseSlots), static_cast<unsigned>(maxCap));
        }
        return adj;
    }

    // Pure read-only hook on GetActorBucketCap (0x14B40D3F0), strictly gated to
    // the single vendor BuyFromShop pre-check call site (`g_vendorExpandPrecheckRet`,
    // RVA +0x307641A). All other callers pass straight through untouched.
    // Never mutates Bucket::cap (+0x14): returns derivedVanilla = min(base+exp, maxCap)
    // only for a verified known player whose bucket cap is inflated above maxCap,
    // allowing players below 240 real slots to buy vendor bag expansions while
    // keeping vanilla-maxed players (240/240) blocked just like vanilla.
    static uint16_t hkGetActorBucketCap(void* actor, uint16_t invType)
    {
        const uint16_t origCap = oGetActorBucketCap ? oGetActorBucketCap(actor, invType) : 0;
        const uintptr_t retSite = g_vendorExpandPrecheckRet;
        if (!retSite || reinterpret_cast<uintptr_t>(_ReturnAddress()) != retSite)
            return origCap;

        uint16_t baseSlots = 0, maxCap = 0;
        if (!game::LookupInvInfoCaps(invType, &baseSlots, &maxCap) || maxCap == 0 || origCap <= maxCap)
            return origCap;

        const uintptr_t actorAddr = reinterpret_cast<uintptr_t>(actor);
        if (!ml::loot::detail::PlausiblePtr(actorAddr))
            return origCap;

        void* holder = nullptr;
        uint32_t eid = 0;
        if (game::Eid(actorAddr, &eid) && eid != 0 &&
            static_cast<uint8_t>(eid >> 24) == game::kTagPlayer)
        {
            const uintptr_t directHolder = game::HolderNow(actorAddr);
            if (directHolder &&
                g_playerHolders.MatchesOrAdoptServer(reinterpret_cast<void*>(directHolder)))
            {
                holder = reinterpret_cast<void*>(directHolder);
            }
            else if (MatchesKnownPlayerOwnerEid(eid))
            {
                holder = g_playerHolders.Server() ? g_playerHolders.Server() : g_playerHolders.Client();
            }
        }
        if (!holder)
            return origCap;

        const uintptr_t bk = FindBucketByTypeInHolder(holder, invType);
        if (!bk)
            return origCap;

        uint16_t curCap = 0, curExp = 0, curSetExp = 0;
        if (!ml::loot::detail::SafeRead16(bk + ml::sig::kOff_Bucket_Cap, &curCap))
            return origCap;
        ml::loot::detail::SafeRead16(bk + ml::sig::kOff_Bucket_Expands, &curExp);
        ml::loot::detail::SafeRead16(bk + ml::loot::kOff_Bucket_SetExpands, &curSetExp);

        const uint16_t effExp = ml::loot::EffectiveBucketExpands(curExp, curSetExp);
        const uint16_t adjCap = ml::loot::EvaluateVendorExpandCapPrecheck(
            origCap, curCap, effExp, baseSlots, maxCap);
        if (adjCap != origCap)
        {
            const uint64_t key = (static_cast<uint64_t>(invType) << 48)
                               | (static_cast<uint64_t>(origCap) << 32)
                               | (static_cast<uint64_t>(effExp) << 16)
                               | static_cast<uint64_t>(adjCap);
            bool doLog = false;
            AcquireSRWLockExclusive(&g_capStateLock);
            if (g_vendorPrecheckLastLogKey != key) { g_vendorPrecheckLastLogKey = key; doLog = true; }
            ReleaseSRWLockExclusive(&g_capStateLock);
            if (doLog)
                LOG("[cap] VendorExpandPrecheck t%u cap override: %u -> %u (exp=%u base=%u max=%u)",
                    static_cast<unsigned>(invType), static_cast<unsigned>(origCap),
                    static_cast<unsigned>(adjCap), static_cast<unsigned>(effExp),
                    static_cast<unsigned>(baseSlots), static_cast<unsigned>(maxCap));
        }
        return adjCap;
    }

    static uint64_t hkServerExpandInvItem(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4,
                                          uint64_t a5, uint64_t a6, uint64_t a7, uint64_t a8)
    {
        return WrapHolderExpandCall("ServerExpandInvItem", oServerExpandInvItem, a1, a2, a3, a4, a5, a6, a7, a8);
    }

    static uint64_t hkServerApplyExpandMem(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4,
                                           uint64_t a5, uint64_t a6, uint64_t a7, uint64_t a8)
    {
        return WrapHolderExpandCall("ServerApplyExpandMem", oServerApplyExpandMem, a1, a2, a3, a4, a5, a6, a7, a8);
    }

    static uint64_t hkHolderExpandInv(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4,
                                      uint64_t a5, uint64_t a6, uint64_t a7, uint64_t a8)
    {
        return WrapHolderExpandCall("HolderExpandInv", oHolderExpandInv, a1, a2, a3, a4, a5, a6, a7, a8);
    }

    static uint64_t hkHolderExpandSlotNoLock(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4,
                                             uint64_t a5, uint64_t a6, uint64_t a7, uint64_t a8)
    {
        return WrapHolderExpandCall("HolderExpandSlotNoLock", oHolderExpandSlotNoLock, a1, a2, a3, a4, a5, a6, a7, a8);
    }

    static void InstallCapacityHooks(const game::Fns& f)
    {
        const bool a = Hook("init buckets", f.initBuckets,
                            reinterpret_cast<void*>(&hkInitBuckets), reinterpret_cast<void**>(&oInitBuckets));
        const bool b = Hook("apply inventory expand", f.applyInvExpand,
                            reinterpret_cast<void*>(&hkApplyInventoryExpand), reinterpret_cast<void**>(&oApplyInvExpand));
        const bool c = Hook("set inventory expand", f.setInvExpand,
                            reinterpret_cast<void*>(&hkSetInventoryExpand), reinterpret_cast<void**>(&oSetInvExpand));
        const bool d = Hook("server expand inv item", f.serverExpandInvItem,
                            reinterpret_cast<void*>(&hkServerExpandInvItem), reinterpret_cast<void**>(&oServerExpandInvItem));
        const bool e = Hook("server apply expand mem", f.serverApplyExpandMem,
                            reinterpret_cast<void*>(&hkServerApplyExpandMem), reinterpret_cast<void**>(&oServerApplyExpandMem));
        const bool g = Hook("holder expand inv", f.holderExpandInv,
                            reinterpret_cast<void*>(&hkHolderExpandInv), reinterpret_cast<void**>(&oHolderExpandInv));
        const bool h = Hook("holder expand slot nolock", f.holderExpandSlotNoLock,
                            reinterpret_cast<void*>(&hkHolderExpandSlotNoLock), reinterpret_cast<void**>(&oHolderExpandSlotNoLock));
        const bool m = Hook("check inv max slot count", f.checkInvMaxSlotCount,
                            reinterpret_cast<void*>(&hkCheckInventoryMaxSlotCount), reinterpret_cast<void**>(&oCheckInvMaxSlotCount));
        g_vendorExpandPrecheckRet = f.vendorExpandPrecheckRet;
        const bool v = (f.vendorExpandPrecheckRet != 0 && f.getActorBucketCap != 0) &&
                       Hook("vendor expand precheck", f.getActorBucketCap,
                            reinterpret_cast<void*>(&hkGetActorBucketCap), reinterpret_cast<void**>(&oGetActorBucketCap));
        if (!v) g_vendorExpandPrecheckRet = 0;
        LOG("[cap] capacity hooks: InitBuckets=%s, ApplyInventoryExpand=%s, SetInventoryExpand=%s, ServerExpandInvItem=%s, ServerApplyExpandMem=%s, HolderExpandInv=%s, HolderExpandSlotNoLock=%s, CheckInvMaxSlot=%s, VendorPrecheck=%s (bagMax=%d, storageMax=%d)",
            a ? "ok" : "off", b ? "ok" : "off", c ? "ok" : "off",
            d ? "ok" : "off", e ? "ok" : "off", g ? "ok" : "off", h ? "ok" : "off",
            m ? "ok" : "off", v ? "ok" : "off",
            Settings::Get().bagMaxSlots, Settings::Get().storageMaxSlots);
    }

    bool Install()
    {
        const game::Fns& f = game::F();
        InstallWorldMapState();
        InstallWarehouseState();
        if (Hook("movement tick", f.moveUpdate, reinterpret_cast<void*>(&hkMove), reinterpret_cast<void**>(&oMove)))
            g_pump = "movement tick";
        else if (Hook("scene sweep", f.areaSweepHit, reinterpret_cast<void*>(&hkArea), reinterpret_cast<void**>(&oArea)))
            g_pump = "scene sweep";
        const bool enq = Hook("event queue", f.enqueue, reinterpret_cast<void*>(&hkEnqueue), reinterpret_cast<void**>(&oEnq));
        if (!oMove && !oArea)
        {
            if (!enq) { LOG_ERR("[hook] no game-thread pump available; looting disabled"); return false; }
            g_enqueuePump = true;
            g_pump = "event queue";
        }
        InstallOreBonus();
        InstallPetLooting();
        InstallItemLog();
        InstallCapacityHooks(f);
        // Unhooked, the routine can still be called: the mod works the context
        // out from the player and the tag from the game's code, and only loses
        // the chance to watch the game ask first. Refusing everything instead,
        // which is what an unhooked oracle meant before, stopped all looting
        // but catches for anyone running a mod that patches it.
        if (!Hook("ownership oracle", f.ownCheck, reinterpret_cast<void*>(&hkOwn), reinterpret_cast<void**>(&oOwn)) && f.ownCheck)
        {
            oOwn = reinterpret_cast<FnOwn>(f.ownCheck);
            LOG("[owner] the ownership check is not hooked, so the mod will call it directly and work out what to ask from the player.");
        }
        Hook("node arming", f.armFn, reinterpret_cast<void*>(&hkArm), reinterpret_cast<void**>(&oArm));
        Hook("gimmick driver", f.stateDriver, reinterpret_cast<void*>(&hkStateDriver), reinterpret_cast<void**>(&oStateDriver));
        return true;
    }

    void Remove()
    {
        uintptr_t origWmUpd  = reinterpret_cast<uintptr_t>(oWorldMapUpdate);
        uintptr_t origUpdate = reinterpret_cast<uintptr_t>(oWarehouseUpdate);
        uintptr_t origOpen   = reinterpret_cast<uintptr_t>(oWarehouseOpen);
        uintptr_t origClose  = reinterpret_cast<uintptr_t>(oWarehouseClose);
        RestoreVtableSlot(&g_worldMapUpdateSlot, &origWmUpd);
        RestoreVtableSlot(&g_warehouse2UpdateSlot, &origUpdate);
        RestoreVtableSlot(&g_warehouse2OpenSlot, &origOpen);
        RestoreVtableSlot(&g_warehouse2CloseSlot, &origClose);
        farhook::RemoveAll();
        ml::game::ClearWorldMapSnapshot();
        ml::game::ClearStorageSnapshot();
        oWorldMapDtor = nullptr; oWorldMapUpdate = nullptr;
        oWarehouseDtor = nullptr; oWarehouseUpdate = nullptr;
        oWarehouseOpen = nullptr; oWarehouseClose = nullptr;
        g_warehouse2Vt = 0;
        oMove = oArea = oArm = nullptr; oEnq = nullptr; oOwn = nullptr; oStateDriver = nullptr;
        oInitBuckets = oApplyInvExpand = oSetInvExpand = nullptr;
        oServerExpandInvItem = oServerApplyExpandMem = oHolderExpandInv = oHolderExpandSlotNoLock = nullptr;
        oCheckInvMaxSlotCount = nullptr;
        oGetActorBucketCap = nullptr;
        g_vendorExpandPrecheckRet = 0;
        AcquireSRWLockExclusive(&g_capStateLock);
        g_vanillaCaps.Clear();
        g_pendingHolders.Clear();
        g_expandDiagN = 0;
        g_checkMaxSlotLastLogKey = 0;
        g_vendorPrecheckLastLogKey = 0;
        ReleaseSRWLockExclusive(&g_capStateLock);
        g_bagBucketType.store(0xFFFF, std::memory_order_relaxed);
        oPetLooting = oHasInteraction = nullptr; g_petLootingHooked = false;
        g_pump = "none";
    }

    bool PetLootingHooked() { return g_petLootingHooked; }

    // --- refused body loot back on the ground (DROP.md) --------------------
    // A request's packet parser is slot 2 of its descriptor's vtable, called
    // as (descriptor, error out, packet), and the packet holds the sender at
    // +0 and the bytes at +0x18. Both parsers used here open by loading that
    // byte pointer, which is the check that slot 2 is what it should be.
    using FnParse = uint64_t (*)(void*, void*, void*, void*);
    static FnParse oSearchParse = nullptr;
    static uintptr_t g_dropFn = 0;

    // The slot as the exe file holds it. Glint Spotter swaps slot 2 of the
    // pick-up timer's vtable for its own handler and forwards to the game's,
    // so the live slot names a function in GlintSpotter.asi and nothing here
    // can be read off it. The vtable sits in a section the file carries
    // as is, so the game's pointer is the file's qword at the same RVA,
    // moved by however far the exe loaded from its preferred base.
    static uintptr_t SlotOnDisk(uintptr_t slot)
    {
        const mem::Module& g = mem::Game();
        const uintptr_t rva = slot - g.base;
        wchar_t path[MAX_PATH] = {};
        if (!GetModuleFileNameW(reinterpret_cast<HMODULE>(g.base), path, MAX_PATH)) return 0;
        HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return 0;
        auto readAt = [h](uint64_t off, void* out, DWORD n) {
            LARGE_INTEGER li; li.QuadPart = static_cast<LONGLONG>(off);
            DWORD got = 0;
            return SetFilePointerEx(h, li, nullptr, FILE_BEGIN) && ::ReadFile(h, out, n, &got, nullptr) && got == n;
        };
        uintptr_t result = 0;
        uint8_t hdr[0x1000] = {};
        if (readAt(0, hdr, sizeof hdr))
        {
            const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(hdr);
            const LONG pe = dos->e_lfanew;
            if (dos->e_magic == IMAGE_DOS_SIGNATURE && pe > 0 && pe + sizeof(IMAGE_NT_HEADERS64) <= sizeof hdr)
            {
                const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(hdr + pe);
                const auto* sec = IMAGE_FIRST_SECTION(nt);
                const unsigned n = nt->FileHeader.NumberOfSections;
                for (unsigned i = 0; i < n && reinterpret_cast<const uint8_t*>(sec + i + 1) <= hdr + sizeof hdr; ++i)
                {
                    const IMAGE_SECTION_HEADER& s = sec[i];
                    if (rva < s.VirtualAddress || rva + 8 > static_cast<uint64_t>(s.VirtualAddress) + s.SizeOfRawData) continue;
                    uint64_t q = 0;
                    if (readAt(static_cast<uint64_t>(s.PointerToRawData) + (rva - s.VirtualAddress), &q, 8) && q)
                        result = static_cast<uintptr_t>(q - nt->OptionalHeader.ImageBase + g.base);
                    break;
                }
            }
        }
        CloseHandle(h);
        return mem::InImage(result) ? result : 0;
    }

    // Since exe 1.0.0.3840 a slot can name a five-byte jmp to the body
    // rather than the body itself; the pick-up parser's does. The thunk is
    // followed while it stays inside the game, so the shape test and the
    // hook both land on the code that reads the packet.
    static uintptr_t FollowJumps(uintptr_t fn)
    {
        for (int hop = 0; hop < 4 && fn; ++hop)
        {
            uint8_t op = 0; uint32_t rel = 0;
            if (!mem::Read8(fn, &op) || op != 0xE9 || !mem::Read32(fn + 1, &rel)) break;
            const uintptr_t to = fn + 5 + static_cast<intptr_t>(static_cast<int32_t>(rel));
            if (!mem::InImage(to)) break;
            fn = to;
        }
        return fn;
    }

    static uintptr_t ParserOf(uintptr_t desc)
    {
        uintptr_t vt = 0, fn = 0;
        if (!desc || !mem::ReadPtr(desc, &vt) || !mem::ReadPtr(vt + 0x10, &fn) || !fn) return 0;
        if (!mem::InImage(fn))
        {
            char owner[MAX_PATH] = "an unknown module";
            HMODULE m = nullptr;
            if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   reinterpret_cast<LPCSTR>(fn), &m) && m)
            {
                char full[MAX_PATH] = {};
                if (GetModuleFileNameA(m, full, MAX_PATH))
                {
                    const char* slash = strrchr(full, '\\');
                    strncpy_s(owner, slash ? slash + 1 : full, _TRUNCATE);
                }
            }
            const uintptr_t disk = SlotOnDisk(vt + 0x10);
            if (!disk)
            {
                LOG_ERR("[drop] slot 2 of %s's vtable points into %s, and the exe file does not say what it held",
                        mem::RttiShort(desc) ? mem::RttiShort(desc) : "a descriptor", owner);
                return 0;
            }
            LOG("[drop] slot 2 of %s's vtable points into %s, which swapped it; the game's own is +0x%llX, read from the exe file",
                mem::RttiShort(desc) ? mem::RttiShort(desc) : "a descriptor", owner,
                static_cast<unsigned long long>(mem::Rva(disk)));
            fn = disk;
        }
        fn = FollowJumps(fn);
        for (int i = 0; i < 0x40; ++i)
        {
            uint8_t b[4] = {};
            if (!mem::Read8(fn + i, &b[0]) || !mem::Read8(fn + i + 1, &b[1]) ||
                !mem::Read8(fn + i + 2, &b[2]) || !mem::Read8(fn + i + 3, &b[3])) return 0;
            if ((b[0] == 0x49 || b[0] == 0x4D) && b[1] == 0x8B && (b[2] & 0xC7) == 0x40 && b[3] == 0x18) return fn;
        }
        LOG_ERR("[drop] slot 2 at +0x%llX does not read a packet the way a parser does",
                static_cast<unsigned long long>(mem::Rva(fn)));
        return 0;
    }

    // The discard parser does no work of its own. It asks GetInventoryHolder
    // for the sender's bag and passes everything to one routine, +0x2B64C40
    // on 2.03.00, called at +0x2A05B3F straight after the holder call at
    // +0x2A05B01. So the routine is the first direct call after the one that
    // lands on the holder function the mod already resolves.
    static uintptr_t FindDropCall(uintptr_t parser)
    {
        const uintptr_t holderFn = game::F().invHolder;
        if (!parser || !holderFn) return 0;
        uintptr_t after = 0;
        for (unsigned i = 0; i + 5 <= 0x800; ++i)
        {
            uint8_t op = 0; uint32_t rel = 0;
            if (!mem::Read8(parser + i, &op)) return 0;
            if (op != 0xE8 || !mem::Read32(parser + i + 1, &rel)) continue;
            const uintptr_t to = parser + i + 5 + static_cast<intptr_t>(static_cast<int32_t>(rel));
            if (!mem::InImage(to)) continue;
            if (!after) { if (to == holderFn) after = parser + i + 5; continue; }
            if (parser + i - after > 0x60) break;
            return to;
        }
        return 0;
    }

    // Where the drop routine reads its context in the TLS block. +0x250 until
    // 1.0.0.3840 moved it to +0x260, which left every body search unjudged
    // (issue #252); InstallDrop reads it out of the routine's code now.
    static unsigned g_ctxOff = 0x250;

    // gs:[0x58] is the thread's TLS array, and its first entry the exe's block.
    uintptr_t ThreadContext()
    {
        const uintptr_t arr = static_cast<uintptr_t>(__readgsqword(0x58));
        uintptr_t block = 0, ctx = 0;
        if (!arr || !mem::ReadPtr(arr, &block) || !mem::ReadPtr(block + g_ctxOff, &ctx)) return 0;
        return ctx;
    }
    unsigned ThreadContextOffset() { return g_ctxOff; }

    // The routine is a little over 0x5E0 bytes on 3840 and loads the context
    // 0x3B9 in. A read that fails partway leaves the default in place.
    static void FindContextOffset(uintptr_t dropFn)
    {
        uint8_t code[0x800];
        size_t n = 0;
        while (n < sizeof code && mem::Read8(dropFn + n, &code[n])) ++n;
        const unsigned off = loot::ContextOffsetIn(code, n);
        if (off)
        {
            g_ctxOff = off;
            LOG("[drop] the drop routine reads its server context at +0x%X in the thread's TLS block", off);
        }
        else
            LOG_ERR("[drop] the drop routine's context load was not found in its first %u bytes; using +0x%X, "
                    "and a body search that says no thread context means that offset is wrong on this build",
                    static_cast<unsigned>(n), g_ctxOff);
    }

    bool CallDrop(uintptr_t holder, uint32_t* err, uintptr_t actor, uint16_t key,
                  uint16_t slot, int64_t amount, const float* transform)
    {
        using FnDrop = uint32_t* (*)(uintptr_t, uint32_t*, uintptr_t, uint16_t, uint16_t, int64_t, const float*);
        if (!g_dropFn) return false;
        __try { reinterpret_cast<FnDrop>(g_dropFn)(holder, err, actor, key, slot, amount, transform); return true; }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    // The search's own payload is the id, FF, then the body's entity id.
    static uint64_t hkSearchParse(void* a, void* b, void* c, void* d)
    {
        uintptr_t sender = 0, buf = 0; uint32_t target = 0;
        const uintptr_t p = reinterpret_cast<uintptr_t>(c);
        if (p && mem::ReadPtr(p, &sender) && mem::ReadPtr(p + 0x18, &buf)) mem::Read32(buf + 3, &target);
        const bool watch = loot::SearchParse(sender, target, false);
        const uint64_t r = oSearchParse(a, b, c, d);
        if (watch) loot::SearchParse(sender, target, true);
        return r;
    }

    // A pick-up request. The payload the mod builds for a gather, events.cpp:
    // the id, FF, the mode at +3 and the target's entity id at +4. Gather is
    // mode 05, which is how the mod opens a container; ChestParse ignores any
    // target it did not mark, so the mode is not tested here. Issue #89.
    static FnParse oPickUpParse = nullptr;
    static uint64_t hkPickUpParse(void* a, void* b, void* c, void* d)
    {
        uintptr_t sender = 0, buf = 0; uint32_t target = 0; uint8_t mode = 0;
        const uintptr_t p = reinterpret_cast<uintptr_t>(c);
        if (p && mem::ReadPtr(p, &sender) && mem::ReadPtr(p + 0x18, &buf))
        {
            mem::Read8(buf + 3, &mode);
            mem::Read32(buf + 4, &target);
        }
        const bool watch = target && loot::ChestParse(sender, target, false, mode);
        const uint64_t r = oPickUpParse(a, b, c, d);
        if (watch) loot::ChestParse(sender, target, true, mode);
        return r;
    }

    // A drop by hand. The payload, DROP.md: the id, 03, the body length at
    // +3, then the inventory key, the slot, the amount and the position the
    // game is asked to put the item at. The parser refuses a packet whose
    // length field disagrees with the packet's own, and so does this. Where
    // the position sits depends on the build, discardlayout.h; a length
    // nobody has read still gets its drop recorded, with no spot.
    // --- Merchant SellItemReq (resolved dynamically by parser signature) ---
    using FnSendPacket = uint64_t (*)(void*, uint32_t*, uint32_t, const void*, uint16_t, uint8_t, uint16_t);
    static FnParse      oSellParse = nullptr;
    static FnParse      oOpenStoreParse = nullptr;
    static uint16_t     g_openStoreId = 0;
    static uintptr_t    g_sellDesc = 0;
    static uint16_t     g_sellId = 0;
    static uintptr_t    g_netClientSlot = 0;
    static FnSendPacket g_sendPacketFn = nullptr;
    static volatile LONG   g_lastMerchantEid = 0;
    static volatile LONG64 g_lastMerchantSender = 0;
    static volatile LONG   g_activeStoreEid = 0;
    static volatile LONG   g_activeStoreAt = 0;
    static volatile LONG   g_activeStoreMode = -1;
    static volatile LONG   g_lastManualSellAt = 0;
    static volatile LONG   g_lastSelfSellAt = 0;
    static volatile LONG   g_selfSellTid = 0;

    static SRWLOCK g_sellStateLock = SRWLOCK_INIT;
    static ManualSellInfo g_lastManualSell{};

    struct SelfSellFlight
    {
        uint32_t npcEid = 0;
        uint32_t itemKey = 0;
        uint16_t slot = 0;
        uint64_t amount = 0;
        DWORD    sentAt = 0;
        bool     active = false;
    };
    static constexpr DWORD kSelfSellFlightTtlMs = 15000;
    static SelfSellFlight g_selfFlights[32] = {};
    static SellRefusal g_sellRefusals[32] = {};
    static int g_sellRefusalHead = 0;
    static int g_sellRefusalCount = 0;
    static SellConfirmation g_sellConfirmations[64] = {};
    static int g_sellConfirmHead = 0;
    static int g_sellConfirmCount = 0;

    struct SellParseCtx
    {
        bool     active = false;
        bool     layoutValid = false;
        bool     isSelfSell = false;
        uint16_t total = 0;
        uint16_t bodyLen = 0;
        uint32_t entryCount = 0;
        uint32_t playerEid = 0;
        uint32_t npcEid = 0;
        uint32_t itemKey = 0;
        uint16_t slot = 0;
        uint64_t amount = 0;
    };
    static thread_local SellParseCtx tl_sellParse{};

    static void RecordSelfSellFlight(uint32_t npcEid, uint32_t itemKey, uint16_t slot, uint64_t amount, DWORD now)
    {
        AcquireSRWLockExclusive(&g_sellStateLock);
        int pick = -1;
        for (int i = 0; i < 32; ++i)
        {
            if (!g_selfFlights[i].active || (now - g_selfFlights[i].sentAt) > kSelfSellFlightTtlMs)
            {
                pick = i;
                break;
            }
        }
        if (pick < 0)
        {
            // Evict oldest entry.
            pick = 0;
            DWORD oldestAge = now - g_selfFlights[0].sentAt;
            for (int i = 1; i < 32; ++i)
            {
                const DWORD age = now - g_selfFlights[i].sentAt;
                if (age > oldestAge) { oldestAge = age; pick = i; }
            }
        }
        g_selfFlights[pick] = { npcEid, itemKey, slot, amount, now, true };
        ReleaseSRWLockExclusive(&g_sellStateLock);
    }

    static bool ConsumeSelfSellFlight(uint32_t npcEid, uint32_t itemKey, uint16_t slot, uint64_t amount, bool hasExactItem, DWORD now, SelfSellFlight* outFlight = nullptr)
    {
        bool matched = false;
        AcquireSRWLockExclusive(&g_sellStateLock);
        for (int i = 0; i < 32; ++i)
        {
            SelfSellFlight& f = g_selfFlights[i];
            if (!f.active) continue;
            if ((now - f.sentAt) > kSelfSellFlightTtlMs) { f.active = false; continue; }
            if (f.npcEid != npcEid) continue;
            if (hasExactItem)
            {
                if (f.itemKey == itemKey && f.slot == slot && f.amount == amount)
                {
                    if (outFlight) *outFlight = f;
                    f.active = false;
                    matched = true;
                    break;
                }
            }
            else
            {
                if (outFlight) *outFlight = f;
                f.active = false;
                matched = true;
                break;
            }
        }
        ReleaseSRWLockExclusive(&g_sellStateLock);
        return matched;
    }

    static void PushSellRefusal(uint32_t npcEid, uint32_t itemKey, uint16_t slot, uint32_t err, DWORD now, bool isSelfSell)
    {
        AcquireSRWLockExclusive(&g_sellStateLock);
        const int idx = (g_sellRefusalHead + g_sellRefusalCount) & 31;
        g_sellRefusals[idx] = { npcEid, itemKey, slot, err, now, isSelfSell };
        if (g_sellRefusalCount < 32) ++g_sellRefusalCount;
        else g_sellRefusalHead = (g_sellRefusalHead + 1) & 31;
        ReleaseSRWLockExclusive(&g_sellStateLock);
    }

    static void PushSellConfirmation(uint32_t npcEid, uint32_t itemKey, uint16_t slot, uint64_t amount, DWORD now)
    {
        AcquireSRWLockExclusive(&g_sellStateLock);
        const int idx = (g_sellConfirmHead + g_sellConfirmCount) & 63;
        g_sellConfirmations[idx] = { npcEid, itemKey, slot, amount, now };
        if (g_sellConfirmCount < 64) ++g_sellConfirmCount;
        else g_sellConfirmHead = (g_sellConfirmHead + 1) & 63;
        ReleaseSRWLockExclusive(&g_sellStateLock);
    }

    void NoteActiveStoreEid(uint32_t npcEid)
    {
        if (!npcEid) return;
        const DWORD now = GetTickCount() | 1ul;
        const uint32_t prevEid = static_cast<uint32_t>(InterlockedExchange(&g_activeStoreEid, static_cast<LONG>(npcEid)));
        const DWORD prevAt = static_cast<DWORD>(InterlockedExchange(&g_activeStoreAt, static_cast<LONG>(now)));
        InterlockedExchange(&g_lastMerchantEid, static_cast<LONG>(npcEid));
        const int curMode = static_cast<int>(InterlockedCompareExchange(&g_activeStoreMode, -1, -1));
        if (prevEid != npcEid || curMode < 0 || !prevAt || (now - prevAt) > 1000)
        {
            const int effMode = guards::ResolveEffectiveAutoSellMode(Settings::Get().autoSellMode, g_openStoreId != 0);
            InterlockedExchange(&g_activeStoreMode, static_cast<LONG>(effMode));
        }
    }
    void ClearActiveStoreEid()
    {
        InterlockedExchange(&g_activeStoreEid, 0);
        InterlockedExchange(&g_activeStoreMode, -1);
    }
    uint32_t ActiveStoreEid() { return static_cast<uint32_t>(InterlockedCompareExchange(&g_activeStoreEid, 0, 0)); }
    unsigned long ActiveStoreAt() { return static_cast<unsigned long>(InterlockedCompareExchange(&g_activeStoreAt, 0, 0)); }
    int ActiveStoreMode() { return static_cast<int>(InterlockedCompareExchange(&g_activeStoreMode, -1, -1)); }
    unsigned long LastManualSellAt() { return static_cast<unsigned long>(InterlockedCompareExchange(&g_lastManualSellAt, 0, 0)); }
    bool GetLastManualSell(ManualSellInfo* out)
    {
        if (!out) return false;
        AcquireSRWLockShared(&g_sellStateLock);
        *out = g_lastManualSell;
        ReleaseSRWLockShared(&g_sellStateLock);
        return out->at != 0;
    }
    int DrainSellRefusals(SellRefusal* out, int max)
    {
        if (!out || max <= 0) return 0;
        int copied = 0;
        AcquireSRWLockExclusive(&g_sellStateLock);
        while (copied < max && g_sellRefusalCount > 0)
        {
            out[copied++] = g_sellRefusals[g_sellRefusalHead];
            g_sellRefusalHead = (g_sellRefusalHead + 1) & 31;
            --g_sellRefusalCount;
        }
        ReleaseSRWLockExclusive(&g_sellStateLock);
        return copied;
    }
    int DrainSellConfirmations(SellConfirmation* out, int max)
    {
        if (!out || max <= 0) return 0;
        int copied = 0;
        AcquireSRWLockExclusive(&g_sellStateLock);
        while (copied < max && g_sellConfirmCount > 0)
        {
            out[copied++] = g_sellConfirmations[g_sellConfirmHead];
            g_sellConfirmHead = (g_sellConfirmHead + 1) & 63;
            --g_sellConfirmCount;
        }
        ReleaseSRWLockExclusive(&g_sellStateLock);
        return copied;
    }

    static bool ResolveSendPacket()
    {
        if (g_netClientSlot && g_sendPacketFn) return true;
        // Pattern at client SendSellItemReq site (mov rcx,[g_netClient]; cmp [rcx+112],0; ... call SendPacket).
        static constexpr const char* kSig_NetSend =
            "48 8B 0D ?? ?? ?? ?? 80 B9 12 01 00 00 00 75 07 33 C9 89 4D ?? EB 26 "
            "66 C7 44 24 30 10 00 C6 44 24 28 00 66 89 44 24 20 4C 8D 4D ?? 41 B8 04 00 00 00 48 8D 55 ?? E8";
        struct State { uintptr_t slot = 0, fn = 0; } st;
        mem::FindIf(kSig_NetSend, [](uintptr_t hit, void* ctx) -> bool {
            auto* s = static_cast<State*>(ctx);
            const uintptr_t slot = mem::RipAt(hit, 7);
            const uintptr_t fn = mem::RipAt(hit + 54, 5);
            if (mem::InImage(slot) && mem::InImage(fn))
            {
                s->slot = slot;
                s->fn = fn;
                return true;
            }
            return false;
        }, &st);
        if (!st.slot || !st.fn)
        {
            LOG_ERR("[sell] SendPacket/g_netClient not found; auto-sell disabled");
            return false;
        }
        g_netClientSlot = st.slot;
        g_sendPacketFn = reinterpret_cast<FnSendPacket>(st.fn);
        LOG("[sell] SendPacket at +0x%llX, g_netClient at +0x%llX",
            static_cast<unsigned long long>(mem::Rva(st.fn)),
            static_cast<unsigned long long>(mem::Rva(st.slot)));
        return true;
    }

    static uint64_t hkSellParse(void* a, void* b, void* c, void* d)
    {
        const uintptr_t p = reinterpret_cast<uintptr_t>(c);
        uintptr_t sender = 0, buf = 0; uint16_t total = 0, bodyLen = 0; uint32_t npcEid = 0;
        bool hasMeta = false;
        SellParseCtx prevCtx = tl_sellParse;
        SellParseCtx ctx{};
        ctx.active = true;
        if (p && mem::ReadPtr(p, &sender) && mem::ReadPtr(p + 0x18, &buf) &&
            mem::Read16(p + 0x10, &total) && buf && total >= 16)
        {
            mem::Read32(buf + 6, &ctx.playerEid);
            hasMeta = mem::Read32(buf + 10, &npcEid) && npcEid != 0 && sender != 0;
            ctx.npcEid = npcEid;
            ctx.total = total;
            if (mem::Read16(buf + 3, &bodyLen))
            {
                ctx.bodyLen = bodyLen;
                uint32_t entryCount = 0;
                if (guards::ValidateSellReqLayout(total, bodyLen, entryCount))
                {
                    ctx.layoutValid = true;
                    ctx.entryCount = entryCount;
                    if (entryCount == 1 && total >= 30)
                    {
                        uint32_t itemKey = 0; uint16_t slot = 0; uint64_t amount = 0;
                        if (mem::Read32(buf + 16, &itemKey) &&
                            mem::Read16(buf + 20, &slot) &&
                            mem::Read64(buf + 22, &amount) &&
                            itemKey != 0 && amount > 0)
                        {
                            ctx.itemKey = itemKey;
                            ctx.slot = slot;
                            ctx.amount = amount;
                        }
                        else
                        {
                            ctx.layoutValid = false;
                            ctx.entryCount = 0;
                        }
                    }
                    else if (entryCount > 1 && total >= 30)
                    {
                        // Diagnostic-only peek at first entry; never mirror multi-item sales.
                        mem::Read32(buf + 16, &ctx.itemKey);
                        mem::Read16(buf + 20, &ctx.slot);
                        mem::Read64(buf + 22, &ctx.amount);
                    }
                }
            }
            const DWORD now = GetTickCount() | 1ul;
            const bool exactSelf = ctx.layoutValid && ctx.entryCount == 1 && ctx.itemKey != 0;
            ctx.isSelfSell =
                (static_cast<DWORD>(InterlockedCompareExchange(&g_selfSellTid, 0, 0)) == GetCurrentThreadId()) ||
                (hasMeta && ConsumeSelfSellFlight(npcEid, ctx.itemKey, ctx.slot, ctx.amount, exactSelf, now));
        }
        tl_sellParse = ctx;
        const uint64_t r = oSellParse(a, b, c, d);
        tl_sellParse = prevCtx;
        if (hasMeta)
        {
            uint32_t err = 0;
            if (b) mem::Read32(reinterpret_cast<uintptr_t>(b), &err);
            if (err == 0 && sender)
                InterlockedExchange64(&g_lastMerchantSender, static_cast<LONG64>(sender));
            else if (err != 0 && Settings::Get().debugLog)
                LOG_ERR("[sell] parse rejected err=0x%08X player=%08X npc=%08X key=%u slot=%u count=%u self=%d",
                        err, ctx.playerEid, npcEid, ctx.itemKey, ctx.slot, ctx.entryCount, ctx.isSelfSell ? 1 : 0);
        }
        return r;
    }

    static uint64_t hkOpenStoreParse(void* a, void* b, void* c, void* d)
    {
        const uintptr_t p = reinterpret_cast<uintptr_t>(c);
        uintptr_t buf = 0; uint16_t total = 0;
        if (p && mem::ReadPtr(p + 0x18, &buf) && mem::Read16(p + 0x10, &total) && buf && total >= 15)
        {
            uint32_t npcEid = 0;
            if (mem::Read32(buf + 0x0B, &npcEid) && (npcEid >> 24) == 0xB0)
            {
                NoteActiveStoreEid(npcEid);
                if (Settings::Get().debugLog)
                    LOG("[sell] store opened: npc %08X (event 0x%04X, parser, total=%u)", npcEid, g_openStoreId, total);
            }
            else if (Settings::Get().debugLog)
            {
                uint32_t w3 = 0, w7 = 0;
                mem::Read32(buf + 0x03, &w3);
                mem::Read32(buf + 0x07, &w7);
                LOG("[sell] OpenStore 0x%04X parser hit unexpected layout: total=%u +3=%08X +7=%08X +B=%08X",
                    g_openStoreId, total, w3, w7, npcEid);
            }
        }
        return oOpenStoreParse(a, b, c, d);
    }

    // Resolve inner sell handler (called by 0x30BBF40) so we can log its real error code.
    // Verified stack layout at 0x30BBF40+0x70:
    //   [rsp+0x20] (a5) = vector<SellEntry>*  ([r11-0x58] with frame 0x78 -> +0x20)
    //   [rsp+0x28] (a6) = uint16_t flag
    using FnSellInner = uint32_t* (*)(uintptr_t, uint32_t*, void*, void*, void*, uint16_t);
    static FnSellInner oSellInner = nullptr;
    static uint32_t* hkSellInner(uintptr_t a1, uint32_t* errOut, void* a3, void* a4, void* a5Vec, uint16_t a6Flag)
    {
        uint32_t* r = oSellInner(a1, errOut, a3, a4, a5Vec, a6Flag);
        uint32_t err = 0;
        if (errOut) mem::Read32(reinterpret_cast<uintptr_t>(errOut), &err);
        const DWORD now = GetTickCount() | 1ul;
        uint32_t nEid = 0;
        if (a4) mem::Read32(reinterpret_cast<uintptr_t>(a4), &nEid);
        const SellParseCtx pctx = tl_sellParse;
        const bool sameThreadSelf =
            static_cast<DWORD>(InterlockedCompareExchange(&g_selfSellTid, 0, 0)) == GetCurrentThreadId();
        const bool hasExactSingle = pctx.active && pctx.layoutValid && pctx.entryCount == 1 && pctx.itemKey != 0;
        SelfSellFlight matchedFlight{};
        const bool flightSelf = !pctx.active && nEid && ConsumeSelfSellFlight(nEid, 0, 0, 0, false, now, &matchedFlight);
        const bool isSelfSell = sameThreadSelf ||
                                (pctx.active && pctx.isSelfSell) ||
                                flightSelf;

        if (err == 0 && nEid)
        {
            InterlockedExchange(&g_lastMerchantEid, static_cast<LONG>(nEid));
            const uint32_t prevStore = static_cast<uint32_t>(InterlockedExchange(&g_activeStoreEid, static_cast<LONG>(nEid)));
            if (prevStore != nEid || InterlockedCompareExchange(&g_activeStoreMode, -1, -1) < 0)
            {
                const int effMode = guards::ResolveEffectiveAutoSellMode(Settings::Get().autoSellMode, g_openStoreId != 0);
                InterlockedExchange(&g_activeStoreMode, static_cast<LONG>(effMode));
            }
            if (isSelfSell)
            {
                const uint32_t cKey = hasExactSingle ? pctx.itemKey : (flightSelf ? matchedFlight.itemKey : 0u);
                const uint16_t cSlot = hasExactSingle ? pctx.slot : (flightSelf ? matchedFlight.slot : 0u);
                const uint64_t cAmt = hasExactSingle ? pctx.amount : (flightSelf ? matchedFlight.amount : 0ull);
                PushSellConfirmation(nEid, cKey, cSlot, cAmt, now);
                if (Settings::Get().debugLog)
                {
                    static DWORD s_lastSelfAcceptLog = 0;
                    if (!s_lastSelfAcceptLog || now - s_lastSelfAcceptLog >= 3000)
                    {
                        s_lastSelfAcceptLog = now;
                        LOG("[sell] inner accepted self-sell player=%08X npc=%08X key=%u slot=%u",
                            pctx.playerEid, nEid, cKey, cSlot);
                    }
                }
            }
            if (!isSelfSell)
            {
                ManualSellInfo info{};
                info.at = now;
                info.npcEid = nEid;
                if (hasExactSingle)
                {
                    info.key = pctx.itemKey;
                    info.count = 1;
                    info.slot = pctx.slot;
                    LOG("[sell] manual sale captured: key=%u slot=%u qty=%llu player=%08X npc=%08X",
                        pctx.itemKey, pctx.slot, static_cast<unsigned long long>(pctx.amount), pctx.playerEid, nEid);
                }
                else if (pctx.active && pctx.layoutValid && pctx.entryCount > 1)
                {
                    info.key = 0;
                    info.count = pctx.entryCount;
                    info.slot = 0;
                    LOG("[sell] manual multi-item sale (count=%u total=%u bodyLen=%u firstKey=%u firstSlot=%u firstQty=%llu player=%08X npc=%08X); single-item mirror disabled",
                        pctx.entryCount, pctx.total, pctx.bodyLen,
                        pctx.itemKey, pctx.slot, static_cast<unsigned long long>(pctx.amount), pctx.playerEid, nEid);
                }
                else
                {
                    uintptr_t vFirst = 0, vLast = 0;
                    uint64_t vBytes = 0;
                    if (a5Vec && mem::ReadPtr(reinterpret_cast<uintptr_t>(a5Vec), &vFirst) &&
                        mem::ReadPtr(reinterpret_cast<uintptr_t>(a5Vec) + 8, &vLast) &&
                        vLast >= vFirst && (vLast - vFirst) <= 0x10000)
                        vBytes = static_cast<uint64_t>(vLast - vFirst);
                    info.key = 0;
                    info.count = 0;
                    info.slot = 0;
                    LOG("[sell] manual sale layout unvalidated (parseActive=%d total=%u bodyLen=%u vecBytes=%llu player=%08X npc=%08X); single-item mirror disabled",
                        pctx.active ? 1 : 0, pctx.total, pctx.bodyLen,
                        static_cast<unsigned long long>(vBytes), pctx.playerEid, nEid);
                }
                AcquireSRWLockExclusive(&g_sellStateLock);
                g_lastManualSell = info;
                ReleaseSRWLockExclusive(&g_sellStateLock);
                InterlockedExchange(&g_lastManualSellAt, static_cast<LONG>(now));
            }
        }
        else if (err == guards::kSellErrStoreClosed) // eErrNoInvalidStoreNpc: store closed or out of range
        {
            if (Settings::Get().debugLog)
                LOG("[sell] warn: inner store-closed (0x%08X) player=%08X npc=%08X key=%u slot=%u self=%d",
                    err, pctx.playerEid, nEid ? nEid : pctx.npcEid, pctx.itemKey, pctx.slot, isSelfSell ? 1 : 0);
            ClearActiveStoreEid();
        }
        else if (err != 0)
        {
            if (hasExactSingle)
                PushSellRefusal(nEid ? nEid : pctx.npcEid, pctx.itemKey, pctx.slot, err, now, isSelfSell);
            else if (flightSelf)
                PushSellRefusal(nEid ? nEid : matchedFlight.npcEid, matchedFlight.itemKey, matchedFlight.slot, err, now, true);
            if (Settings::Get().debugLog)
            {
                const char* errName = guards::SellErrorName(err);
                LOG_ERR("[sell] inner rejected player=%08X npc=%08X err=0x%08X%s%s%s key=%u slot=%u count=%u",
                        pctx.playerEid, nEid, err,
                        errName ? " (" : "", errName ? errName : "", errName ? ")" : "",
                        pctx.itemKey, pctx.slot, pctx.entryCount);
            }
        }
        return r;
    }

    static void InstallSellInnerHook(uintptr_t parser)
    {
        // In SellItemReq parser: 49 8B D5 49 8B CF E8 <rel32> -> wrapper (0x30BBF40)
        // In wrapper: 49 8D 53 18 49 89 43 A8 E8 <rel32> -> inner (0x307A430)
        uint8_t pbuf[0x500] = {};
        size_t pn = 0;
        for (; pn < sizeof pbuf; ++pn) if (!mem::Read8(parser + pn, &pbuf[pn])) break;
        uintptr_t wrap = 0;
        for (size_t i = 0; i + 11 <= pn; ++i)
        {
            if (pbuf[i] == 0x49 && pbuf[i + 1] == 0x8B && pbuf[i + 2] == 0xD5 &&
                pbuf[i + 3] == 0x49 && pbuf[i + 4] == 0x8B && pbuf[i + 5] == 0xCF && pbuf[i + 6] == 0xE8)
            {
                wrap = mem::RipAt(parser + i + 6, 5);
                break;
            }
        }
        if (!wrap || !mem::InImage(wrap)) return;
        uint8_t wbuf[0xC0] = {};
        size_t wn = 0;
        for (; wn < sizeof wbuf; ++wn) if (!mem::Read8(wrap + wn, &wbuf[wn])) break;
        uintptr_t inner = 0;
        for (size_t i = 0; i + 13 <= wn; ++i)
        {
            if (wbuf[i] == 0x49 && wbuf[i + 1] == 0x8D && wbuf[i + 2] == 0x53 && wbuf[i + 3] == 0x18 &&
                wbuf[i + 4] == 0x49 && wbuf[i + 5] == 0x89 && wbuf[i + 6] == 0x43 && wbuf[i + 7] == 0xA8 &&
                wbuf[i + 8] == 0xE8)
            {
                inner = mem::RipAt(wrap + i + 8, 5);
                break;
            }
        }
        if (inner && mem::InImage(inner) &&
            Hook("sell inner handler", inner, reinterpret_cast<void*>(&hkSellInner), reinterpret_cast<void**>(&oSellInner)))
            LOG("[sell] inner handler hooked at +0x%llX", static_cast<unsigned long long>(mem::Rva(inner)));
    }

    void InstallSell(uintptr_t sellDesc, uint16_t sellId)
    {
        const uintptr_t parser = ParserOf(sellDesc);
        if (!parser || !sellId)
        {
            LOG_ERR("[sell] SellItemReq descriptor has no parser; auto-sell disabled");
            return;
        }
        if (!ResolveSendPacket()) return;
        InstallSellInnerHook(parser);
        g_sellDesc = sellDesc;
        g_sellId = sellId;
        if (Hook("sell request parser", parser, reinterpret_cast<void*>(&hkSellParse), reinterpret_cast<void**>(&oSellParse)))
            LOG("[sell] SellItemReq 0x%04X hooked at +0x%llX", sellId, static_cast<unsigned long long>(mem::Rva(parser)));
        else
            LOG_ERR("[sell] failed to hook SellItemReq 0x%04X parser at +0x%llX", sellId, static_cast<unsigned long long>(mem::Rva(parser)));
    }

    void InstallOpenStore(uintptr_t openStoreDesc, uint16_t openStoreId)
    {
        const uintptr_t parser = ParserOf(openStoreDesc);
        if (!parser || !openStoreId) return;
        g_openStoreId = openStoreId;
        if (Hook("open store parser", parser, reinterpret_cast<void*>(&hkOpenStoreParse), reinterpret_cast<void**>(&oOpenStoreParse)))
            LOG("[sell] OpenStore 0x%04X parser hooked at +0x%llX", openStoreId, static_cast<unsigned long long>(mem::Rva(parser)));
        else
            LOG_ERR("[sell] failed to hook OpenStore 0x%04X parser at +0x%llX", openStoreId, static_cast<unsigned long long>(mem::Rva(parser)));
    }

    bool SellReady() { return g_sellDesc != 0 && g_sellId != 0 && oSellParse != nullptr && g_netClientSlot != 0 && g_sendPacketFn != nullptr; }
    uint32_t LastMerchantEid() { return static_cast<uint32_t>(InterlockedCompareExchange(&g_lastMerchantEid, 0, 0)); }
    uintptr_t LastMerchantSender() { return static_cast<uintptr_t>(InterlockedCompareExchange64(&g_lastMerchantSender, 0, 0)); }

    bool CallSell(uint32_t playerEid, uint32_t npcEid, uint32_t itemKey,
                  uint16_t slot, uint64_t amount, uint32_t* errOut)
    {
        if (errOut) *errOut = 0xFFFFFFFFu;
        if (!SellReady() || !playerEid || !npcEid || !itemKey || !amount) return false;
        uintptr_t net = 0;
        if (!mem::ReadPtr(g_netClientSlot, &net) || !net) return false;
        uint8_t connected = 0;
        if (!mem::Read8(net + 0x112, &connected) || !connected) return false;
        uint8_t buf[30] = {};
        const uint16_t id = g_sellId;
        const uint16_t bodyLen = 25;
        const uint16_t arg3 = 0;
        memcpy(buf + 0, &id, 2);
        buf[2] = 0x00;
        memcpy(buf + 3, &bodyLen, 2);
        buf[5] = 0x04;
        memcpy(buf + 6, &playerEid, 4);
        memcpy(buf + 10, &npcEid, 4);
        memcpy(buf + 14, &arg3, 2);
        memcpy(buf + 16, &itemKey, 4);
        memcpy(buf + 20, &slot, 2);
        memcpy(buf + 22, &amount, 8);
        uint32_t err = 0;
        bool ok = false;
        __try
        {
            const DWORD sendAt = GetTickCount() | 1ul;
            InterlockedExchange(&g_lastSelfSellAt, static_cast<LONG>(sendAt));
            RecordSelfSellFlight(npcEid, itemKey, slot, amount, sendAt);
            InterlockedExchange(&g_selfSellTid, static_cast<LONG>(GetCurrentThreadId()));
            g_sendPacketFn(reinterpret_cast<void*>(net), &err, 4u, buf, static_cast<uint16_t>(sizeof buf), 0, 0x10);
            InterlockedExchange(&g_selfSellTid, 0);
            ok = true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            InterlockedExchange(&g_selfSellTid, 0);
            LOG_ERR("[sell] exception 0x%08X inside SendPacket", GetExceptionCode());
            err = 0xFFFFFFFFu;
        }
        if (errOut) *errOut = err;
        return ok;
    }

    static FnParse oDiscardParse = nullptr;
    static uint64_t hkDiscardParse(void* a, void* b, void* c, void* d)
    {
        const uintptr_t p = reinterpret_cast<uintptr_t>(c);
        uintptr_t sender = 0, buf = 0;
        uint16_t total = 0, len = 0, key = 0, slot = 0;
        uint64_t amount = 0;
        float at[3] = {};
        const bool head = p && mem::ReadPtr(p, &sender) && mem::ReadPtr(p + 0x18, &buf) &&
                          mem::Read16(p + 0x10, &total) && mem::Read16(buf + 3, &len);
        const bool read = head && total >= 5 && len == total - 5 && len >= 0x18 &&
                          mem::Read16(buf + 5, &key) && mem::Read16(buf + 7, &slot) &&
                          mem::Read64(buf + 9, &amount);
        const unsigned spotAt = read ? loot::DiscardSpotOffset(len) : 0;
        const bool spot = spotAt && spotAt + 12 <= 5u + len && mem::ReadF32x3(buf + spotAt, at);
        // Once per body length, so a log says which layout this build sends.
        static volatile LONG s_saidLen[4] = {};
        if (head && len)
            for (int i = 0; i < 4; ++i)
            {
                const LONG was = InterlockedCompareExchange(&s_saidLen[i], len, 0);
                if (was == len) break;
                if (was) continue;
                if (!read)
                    LOG_ERR("[drop] a discard request with a %u-byte body and a %u-byte packet could not be read; "
                            "what you drop by hand may be picked straight back up", len, total);
                else if (spot)
                    LOG("[drop] the discard request carries a %u-byte body; the drop spot is read at +0x%X (%.1f %.1f %.1f)",
                        len, spotAt, at[0], at[1], at[2]);
                else
                    LOG("[drop] the discard request carries a %u-byte body, a layout not read before; the drop is "
                        "still recorded, and the scan looks for it where you stand", len);
                break;
            }
        const long long n = static_cast<long long>(amount);
        const bool watch = read && loot::HandDropParse(sender, key, slot, n, spot ? at : nullptr, false);
        const uint64_t r = oDiscardParse(a, b, c, d);
        if (watch) loot::HandDropParse(sender, key, slot, n, spot ? at : nullptr, true);
        return r;
    }

    void InstallDrop(uintptr_t discardDesc, uintptr_t searchDesc, uintptr_t pickupDesc)
    {
        const uintptr_t parser = ParserOf(discardDesc);
        g_dropFn = FindDropCall(parser);
        // What the player drops by hand is watched whatever the switch says,
        // so the scan can leave it where it lands. Hooked only once the line
        // above has finished reading the parser's code.
        if (!parser || !Hook("hand drops, server side", parser, reinterpret_cast<void*>(&hkDiscardParse), reinterpret_cast<void**>(&oDiscardParse)))
            LOG_ERR("[drop] the discard parser could not be hooked; what you drop by hand may be picked straight back up on this build");
        if (!g_dropFn)
        {
            LOG_ERR("[drop] the drop routine was not found (discard parser +0x%llX); Drop refused loot from bodies does nothing on this build",
                    static_cast<unsigned long long>(mem::Rva(parser)));
            return;
        }
        FindContextOffset(g_dropFn);
        const uintptr_t search = ParserOf(searchDesc);
        if (!search || !Hook("body search, server side", search, reinterpret_cast<void*>(&hkSearchParse), reinterpret_cast<void**>(&oSearchParse)))
        {
            LOG_ERR("[drop] the server's search parser could not be hooked; Drop refused loot from bodies does nothing on this build");
            return;
        }
        LOG("[drop] drops go through +0x%llX, found in the discard parser at +0x%llX; searches are watched at +0x%llX",
            static_cast<unsigned long long>(mem::Rva(g_dropFn)), static_cast<unsigned long long>(mem::Rva(parser)),
            static_cast<unsigned long long>(mem::Rva(search)));
        // The containers the mod opens, DropRefusedChests. Hooked whatever the
        // switch says, since the engine reads the switch on every parse; a
        // failure here costs only the chests.
        const uintptr_t pickup = ParserOf(pickupDesc);
        if (!pickup || !Hook("pick-ups, server side", pickup, reinterpret_cast<void*>(&hkPickUpParse), reinterpret_cast<void**>(&oPickUpParse)))
            LOG_ERR("[drop] the server's pick-up parser could not be hooked; DropRefusedChests does nothing on this build");
        else
            LOG("[drop] chests the mod opens are watched at +0x%llX", static_cast<unsigned long long>(mem::Rva(pickup)));
    }

    bool DropReady() { return g_dropFn && oSearchParse; }

    const char* PumpName() { return g_pump; }
    long PumpTicks() { return g_pumpTicks; }
    unsigned long LastPumpAtMs() { return static_cast<unsigned long>(InterlockedCompareExchange(&g_lastPumpAt, 0, 0)); }
    bool OwnerCaptured() { return InterlockedCompareExchange(&g_ownCaptured, 0, 0) != 0; }
    long OwnerCalls() { return g_ownCalls; }
    int  ArmMode() { const LONG m = InterlockedCompareExchange(&g_armMode, 0, 0); return m < 0 ? 0 : static_cast<int>(m); }
    bool ArmObserved() { return InterlockedCompareExchange(&g_armMode, 0, 0) >= 0; }
    uintptr_t ArmContext() { return static_cast<uintptr_t>(InterlockedCompareExchange64(&g_armCtx, 0, 0)); }
    uintptr_t ArmArg3()    { return static_cast<uintptr_t>(InterlockedCompareExchange64(&g_armA3, 0, 0)); }
    int DrainArmSeen(ArmSeen* out, int max)
    {
        const LONG n = InterlockedExchange(&g_armSeenN, 0);
        const int k = n < max ? static_cast<int>(n) : max;
        for (int i = 0; i < k; ++i) out[i] = g_armSeen[i];
        return k;
    }
    long ArmCalls() { return g_armCalls; }

    // The fourth argument of the ownership call, read out of the game's own
    // code rather than waited for. Every call site that builds the context the
    // way we do passes the same pointer, so any one of them will do.
    // The fourth argument of the ownership call, read out of the game's own
    // code rather than waited for. Every call site that builds the context the
    // way we do passes the same pointer, so any one of them will do. The
    // instruction pair the pattern matches is common, so each match is checked
    // for actually calling the routine we mean.
    struct TagHunt { uintptr_t ownFn; void* tag; };

    static bool TagVisit(uintptr_t hit, void* ctxv)
    {
        auto* h = static_cast<TagHunt*>(ctxv);
        const uintptr_t call = hit + ml::sig::kOff_OwnCallSite_Call;
        if (mem::RipAt(call, 5) != h->ownFn) return false;
        for (uintptr_t p = call; p + ml::sig::kMax_OwnCallSite_Back > call && p > mem::Game().base; --p)
        {
            if (!mem::MatchAt(p, "4C 8D 0D")) continue;
            const uintptr_t tag = mem::RipAt(p, 7);
            if (!mem::InImage(tag)) continue;
            h->tag = reinterpret_cast<void*>(tag);
            LOG("[owner] ownership tag found at +0x%llX, from the call site at +0x%llX",
                static_cast<unsigned long long>(mem::Rva(tag)), static_cast<unsigned long long>(mem::Rva(call)));
            return true;
        }
        return false;
    }

    static void* FindOwnTag(uintptr_t ownFn)
    {
        if (!ownFn) return nullptr;
        TagHunt h{ ownFn, nullptr };
        mem::FindIf(ml::sig::kSig_OwnCallSite, TagVisit, &h);
        if (!h.tag) LOG_ERR("[owner] could not find the ownership tag in the game's code; the mod will wait for the game to ask instead.");
        return h.tag;
    }

    // The context is passed in rather than read from the global. It used to read
    // g_ownCtx here, which meant the pointer could be rewritten by another thread
    // between the caller deciding it was good and this call using it.
    static uint64_t CallOracle(uintptr_t ctx, uintptr_t me, uintptr_t target, bool* boom)
    {
        *boom = false;
        __try { return oOwn(reinterpret_cast<void*>(ctx), reinterpret_cast<void*>(me), reinterpret_cast<void*>(target), g_ownTag, 7, 0); }
        __except (EXCEPTION_EXECUTE_HANDLER) { *boom = true; return 0; }
    }

    // The game only runs its ownership check when the player goes near
    // something it can be asked about, which on a fresh load took 87 seconds
    // here. Waiting for that meant the mod took nothing at all until then, and
    // told the player their wild flowers belonged to someone. Both halves of
    // the call can be worked out instead: the context is the same chain off the
    // player that the game itself walks, confirmed against the game's own
    // argument, and the tag is a fixed pointer read out of its code.
    // Say a thing once. These run every scan until arming takes, and the
    // reason it has not taken is worth exactly one line, not thousands.
    static void OnceErr(bool& said, const char* msg)
    {
        if (said) return;
        said = true;
        LOG_ERR("%s", msg);
    }

    // The two dereferences off the player that reach its ownership context. The
    // chain is the one the game itself walks, confirmed against the argument the
    // game passes to its own check. Cheap enough to redo per call, which is the
    // point: what lives at the end of it is replaced when the world changes.
    static uintptr_t DeriveOwnerCtx(uintptr_t me)
    {
        if (!me) return 0;
        const uintptr_t holder = mem::Deref(me, ml::sig::kOff_Own_CtxHolder);
        return holder ? mem::Deref(holder, ml::sig::kOff_Own_CtxField) : 0;
    }

    static bool ArmFromPlayer(uintptr_t me)
    {
        if (g_ownCtx && g_ownTag) return true;
        static bool s_noFn = false, s_noTag = false, s_noCtx = false, s_noMe = false;
        if (!me) { OnceErr(s_noMe, "[owner] no player entity yet, so the ownership check cannot be armed from it."); return false; }

        // The tag lives in the image, so one search settles it, but only
        // once there is a resolved function to search around. Latching on a
        // call made before the signature scan finished would switch this off
        // for the whole session for no reason.
        static void* s_tag = nullptr;
        static bool  s_looked = false;
        const uintptr_t ownFn = game::F().ownCheck;
        if (!ownFn) { OnceErr(s_noFn, "[owner] the ownership routine is not resolved yet; arming from the player will retry."); return false; }
        if (!s_looked) { s_looked = true; s_tag = FindOwnTag(ownFn); }
        if (!s_tag) { OnceErr(s_noTag, "[owner] no ownership tag, so the mod has to wait for the game to ask."); return false; }

        const uintptr_t ctx = DeriveOwnerCtx(me);
        if (!ctx) { OnceErr(s_noCtx, "[owner] the player carries no ownership context yet; arming will retry as the world finishes loading."); return false; }

        g_ownCtx = reinterpret_cast<void*>(ctx);
        g_ownTag = s_tag;
        InterlockedExchange(&g_ownCaptured, 1);
        LOG_OK("[owner] ownership check armed from the player, without waiting for the game to ask.");
        return true;
    }

    // Called from the scan the moment a player exists. Arming used to happen
    // only inside WouldSteal, which is the last test in Decide() and is
    // therefore never reached in a session where nothing else passes. Both
    // logs of 2026-09-06 show it never ran once.
    bool EnsureOwnerArmed(uintptr_t playerEnt)
    {
        if (OwnerCaptured()) return true;
        return ArmFromPlayer(playerEnt);
    }

    int WouldSteal(uintptr_t me, uintptr_t target)
    {
        // Five paths return -1 from here, and the player is shown one sentence
        // for all of them: "waiting for the game to check ownership once". Until
        // 2026-09-13 only the arming path wrote anything down, so a log could not
        // tell a mod that is about to start working from one that never will.
        // drscott11's report on 1.6.16 is what these lines are for. The arming
        // path still says its piece through ArmFromPlayer's own OnceErr calls,
        // so all four are accounted for.
        static bool s_noHook = false, s_noArgs = false, s_noCtxNow = false;
        if (!oOwn)
        {
            if (const char* other = ml::Mod::OtherLootMod())
            {
                if (!s_noHook)
                {
                    s_noHook = true;
                    LOG_ERR("[owner] the ownership check could not be found, and %s is loaded, which is another loot mod that patches the same routine. "
                            "This mod leaves bodies, dropped items and nodes alone, and the other mod is doing the looting. "
                            "Run one loot mod at a time.", other);
                }
            }
            else
                OnceErr(s_noHook, "[owner] the ownership check could not be found, so the mod cannot ask whether anything belongs to someone. "
                                  "Bodies, dropped items and nodes all stay where they are. Switch on Take goods that belong to someone to loot without asking.");
            return -1;
        }
        if (!me || !target)
        {
            OnceErr(s_noArgs, "[owner] asked about ownership before there was a player to ask on behalf of, or about nothing at all.");
            return -1;
        }
        if (!ml::loot::HasValidOwnCheckTargetComps(target))
            return -1;
        if (!OwnerCaptured() && !ArmFromPlayer(me)) return -1;
        // Work the context out here, on the thread about to make the call, and
        // prefer that to the pointer the game last published. The context hangs
        // off the actor and the world replaces it, so a captured one outlives
        // what it points at: after a teleport the mod could hand the game a
        // freed object, and the __try below turns that into a silent -1 for the
        // rest of the session, which is what a report of everything reading
        // "waiting for the game to check ownership once" looks like.
        //
        // Refreshing the global on a timer was tried first and was wrong twice
        // over: a derivation that comes back null is exactly when the old
        // pointer is most likely dead, so keeping it there preserved the fault,
        // and writing the global from the scan thread raced hkOwn on the game
        // thread. ArmContextNow in engine.cpp answers the same question the same
        // way for the arm context: remember what the pointer is, never keep the
        // pointer.
        //
        // The fallback is not belt and braces, it is the normal path for half
        // the roster. The chain only resolves off a player-tagged actor: every
        // "context chain check" line on record that reads "different" derived
        // null and had a non-player subject, and as Damiane or Oongka the scan
        // centre is the B0 played body rather than the A0 identity. Refusing on
        // a null derivation would have stopped those two looting anything but
        // catchables. So a null here falls through to what the game published,
        // which is exactly what every build before this one used.
        uintptr_t ctx = DeriveOwnerCtx(me);
        if (!ctx)
        {
            static bool s_usedPublished = false;
            ctx = reinterpret_cast<uintptr_t>(g_ownCtx);
            if (ctx) OnceErr(s_usedPublished, "[owner] this actor does not carry an ownership context, so the mod is asking with the one the game last used. Normal as Damiane or Oongka, where the body being played is not the player-tagged actor.");
        }
        if (!ctx)
        {
            OnceErr(s_noCtxNow, "[owner] there is no ownership context to ask with, from the actor or from the game, so nothing will be asked about ownership until one appears.");
            return -1;
        }
        bool boom = false;
        const uint64_t r = CallOracle(ctx, me, target, &boom);
        if (boom)
        {
            // Per target rather than per session, and WouldStealCached refuses to
            // remember a -1, so one target that faults is asked again on every
            // scan for as long as it stays in range. Name the first few and then
            // count the rest, or a single bad body fills the file.
            static int s_boom = 0;
            uint32_t beid = 0; mem::Read32(target + 0x60, &beid);
            if (++s_boom <= 10)
                LOG_ERR("[owner] the game's own ownership check faulted on target %08X, so the mod cannot say whether taking it would be theft (%d so far).", beid, s_boom);
            else if (s_boom == 11)
                LOG_ERR("[owner] the ownership check has faulted 11 times now; the rest will not be logged.");
            return -1;
        }
        static int s_logged = 0;
        if (s_logged < 40)
        {
            ++s_logged;
            uint32_t teid = 0; mem::Read32(target + 0x60, &teid);
            LOG("[owner] we asked:   target %08X -> %s (%llu)", teid, (r & 0xFF) ? "STEAL" : "take", static_cast<unsigned long long>(r & 0xFF));
        }
        return (r & 0xFF) ? 1 : 0;
    }
}

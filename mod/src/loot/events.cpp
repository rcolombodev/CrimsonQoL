#include "events.h"

#include <Windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

#include "auditguards.h"
#include "engine.h"
#include "game.h"
#include "hooks.h"
#include "mem.h"
#include "offsets_cache.h"
#include "signatures.h"
#include "../core/checklist.h"
#include "../core/creaturedb.h"
#include "../core/itemdb.h"
#include "../core/log.h"
#include "../core/settings.h"

namespace ml::events
{
    using namespace ml::sig;

    typedef void  (__fastcall *FnTlsInit)();
    typedef void* (__fastcall *FnDescLookup)(uint64_t zero, uint32_t descId, uint32_t mask);
    typedef void* (__fastcall *FnAllocEvent)(uint64_t zero, uint32_t sizeCode);
    typedef void  (__fastcall *FnEnqueue)(void* queueObj, void* ev, void* desc, uint64_t zero);
    typedef void  (__fastcall *FnArm)(void* gimmick, uintptr_t mode, void* scratch, uintptr_t eid);

    const char* ActionName(Action a)
    {
        switch (a)
        {
        case Action::Search: return "search corpse";
        case Action::Catch:  return "catch";
        case Action::Gather: return "gather";
        default:             return "pick up";
        }
    }

    // Descriptor ids are assigned by the engine and drift between builds; the
    // class names are source symbols and do not. Ids are re-derived at self test.
    struct Desc { uint16_t id; uint16_t size; uintptr_t ptr; const char* cls; };
    static Desc g_desc[3] = {
        { 0x07EA, 7,    0, kDesc_Search },
        { 0x080E, 0x0D, 0, kDesc_PickUp },
        { 0x0804, 8,    0, kDesc_Catch  },
    };
    static int Row(Action a) { return a == Action::Search ? 0 : a == Action::Catch ? 2 : 1; }

    // Every descriptor the engine answers for, kept from the walk the
    // resolver already does. Naming an unexpected event in the log is the
    // difference between a number and a lead.
    struct DescName { uint16_t id; uint16_t size; std::string cls; };
    static std::vector<DescName> g_descMap;
    static const DescName* DescById(uint16_t id)
    {
        for (const DescName& d : g_descMap) if (d.id == id) return &d;
        return nullptr;
    }

    static volatile LONG g_gameTid = 0;
    static bool g_selfTested = false, g_sendAllowed = false;
    static int  g_descFound = 0;
    static volatile LONG g_route = 0, g_routeKnown = 0, g_sendTid = 0, g_sent = 0, g_draining = 0;
    static Seen g_seen[32]; static volatile LONG g_seenN = 0;
    // One report per distinct kind of event, not per event. The old per-line
    // budget was exhausted by the scene-load flood before the player moved,
    // so anything raised during play was never seen.
    static uint32_t g_probeSeen[96] = {};
    static int      g_probeSeenN = 0;
    static bool ProbeFirstTime(uint16_t id, uint8_t b3)
    {
        const uint32_t kind = (static_cast<uint32_t>(id) << 8) | b3;
        for (int i = 0; i < g_probeSeenN; ++i) if (g_probeSeen[i] == kind) return false;
        if (g_probeSeenN >= 96) return false;
        g_probeSeen[g_probeSeenN++] = kind;
        return true;
    }

    struct PendAct { Action act; uint32_t eid, player, route; uint8_t mode; uint32_t skinInter, skinChr; };
    // ent and target are the entity the component was read from and the id the
    // scan saw on it, so the game thread can check the component is still that
    // entity's before it writes to it. Zero ent means the caller gave none.
    struct PendArm { uintptr_t node, mode, arg3, ctx; uintptr_t ent; uint32_t target; };
    // ev 0 means the vein's pair of transitions, which is what DriveBreak
    // wants. Any other value is one transition driven by id, which is what a
    // well's sequence is made of.
    // test is the BreakTest mode, 0 for every ordinary drive, and 3 for a
    // sack break, whose direction toward the sack is (dx, dy, dz).
    struct PendDrive { uintptr_t comp, actor; uint32_t player, target; float x, y, z; uint32_t ev; uintptr_t ent; uint8_t test; float dx, dy, dz; };
    static PendAct g_pendAct[64]; static int g_pendActN = 0;
    struct PendDelete { uint64_t aval; uint16_t tid, c; uint64_t dval; uint16_t count; uint32_t player, route; bool set; };
    static PendDelete g_pendDel[16]; static int g_pendDelN = 0;
    struct PendSell { uint32_t itemKey; uint16_t slot; uint64_t amount; uint32_t playerEid, npcEid; };
    static volatile LONG g_lastSellAt = 0;
    static volatile LONG g_lastSellErr = 0;
    static uint16_t g_openStoreId = 0;
    struct PendPin { float x, y, z; uint8_t isTrace; bool clearDestination = false; };
    static PendPin g_pendPin[8]; static int g_pendPinN = 0;
    static PetPickup g_pet[32]; static volatile LONG g_petN = 0;
    // Guards g_pet and g_seen. A game thread writes a slot and the scan thread
    // drains the ring, and without a lock a write could land in a slot the
    // drain was copying or bump a count the drain had just reset, replaying
    // stale records or losing a hand take that keeps a pick-up from deletion.
    // Held only around the copy, never across a call out.
    static SRWLOCK g_ringLock = SRWLOCK_INIT;
    static volatile LONG g_companionAt = 0;   // last tick a companion raised anything
    static volatile LONG g_mercenaryAt = 0;   // the same, for a player-tagged companion
    static volatile LONG g_petSearchAt = 0;   // last body search a companion raised
    static volatile LONG g_companionBreakAt = 0;  // last drop on break a companion raised
    static volatile LONG g_mercenaryBreakAt = 0;  // the same, for a player-tagged companion
    // Every drop on break the game raised lately, the player's own included,
    // so the sweep can tell a pass the player broke something in.
    static SRWLOCK g_breakLock = SRWLOCK_INIT;
    static BreakRec g_breaks[16] = {}; static int g_breakNext = 0;
    static volatile LONG g_lastDeleteAt = 0;
    unsigned long LastDeleteSentAt() { return static_cast<unsigned long>(InterlockedCompareExchange(&g_lastDeleteAt, 0, 0)); }
    static PendArm g_pendArm[32]; static int g_pendArmN = 0;
    static PendDrive g_pendDrv[32]; static int g_pendDrvN = 0;
    static CRITICAL_SECTION g_cs;
    static LONG g_csReady = 0;
    static void Lock()   { if (InterlockedCompareExchange(&g_csReady, 1, 0) == 0) { InitializeCriticalSection(&g_cs); InterlockedExchange(&g_csReady, 2); } while (InterlockedCompareExchange(&g_csReady, 2, 2) != 2) Sleep(0); EnterCriticalSection(&g_cs); }
    static void Unlock() { LeaveCriticalSection(&g_cs); }

    bool OnGameThread()
    {
        const LONG t = InterlockedCompareExchange(&g_gameTid, 0, 0);
        return t != 0 && static_cast<DWORD>(t) == GetCurrentThreadId();
    }
    bool SendAllowed() { return g_sendAllowed; }
    int  DescriptorsFound() { return g_descFound; }
    bool SelfTested() { return g_selfTested; }
    bool RouteKnown() { return InterlockedCompareExchange(&g_routeKnown, 0, 0) != 0; }
    uint32_t Route() { return static_cast<uint32_t>(InterlockedCompareExchange(&g_route, 0, 0)); }
    long SentCount() { return g_sent; }
    long QueuedCount() { return g_pendActN; }

    // TrocTrDiscardItemReq, the request a drop by hand raises, sits under mask
    // 4, which the game's own DESC_MASK does not include, and its id moved
    // between sessions (0x0AA5 on 2.03.00). So it is found by class name. The
    // mod never sends it; it only wants the parser, which names the routine
    // every drop goes through. DROP.md.
    struct DescMeta { uint16_t id; uint16_t size; uint32_t vtableRva; const char* cacheKey; const char* cls; };
    static constexpr DescMeta kDescMeta[] = {
        // v2.07.03: resolved dynamically via RTTI first, then RegisterDescriptor
        // invariants (mask 0x7FFFFFFE, size at +0x18, id at +0x0C, slot-2 parser).
        // NOTE: Search moved 0x07E8 -> 0x07EA and PickUp moved 0x0806 -> 0x080E
        // on v2.07.03; 0x0821 is an unrelated size-7 descriptor whose parser
        // initializes a 0xFFFF sentinel and calls invHolder.
        { 0x07F8, 0x1A, 0u, "desc_discard",            "TrocTrDiscardItemReq" },
        { 0x07EA, 7,    0u, "desc_search",             kDesc_Search },
        { 0x080E, 0x0D, 0u, "desc_pickup",             kDesc_PickUp },
        { 0x0804, 8,    0u, "desc_catch",              kDesc_Catch  },
        // Gimmick break drop (size 27): resolved dynamically by size + parser
        // payload reads (+0x03 target, +0x07 player, +0x0B u32, +0x0F float3),
        // never by hardcoded opcode.
        { 0x0000, 27,   0u, "desc_gimmick_break_drop", "TrocTrDropItemOnGimmickBreakOnceTimer" },
    };
    static constexpr uint32_t kDescMaskAll = 0x7FFFFFFEu;
    static constexpr const char* kSig_RegisterDescriptorSite =
        "44 0F B7 05 ?? ?? ?? ?? 48 8D 05 ?? ?? ?? ?? FF 05 ?? ?? ?? ?? "
        "4C 8D 4D 20 48 89 45 20 48 8D 55 28 48 8D 05";

    static bool MatchDescMeta(uintptr_t ptr, const DescMeta& m, bool checkVtable)
    {
        if (!ptr || !mem::Readable(ptr, 0x20)) return false;
        uint32_t metaId = 0;
        uint16_t metaSize = 0;
        if (!mem::Read32(ptr + 0x0C, &metaId) || metaId != m.id) return false;
        if (!mem::Read16(ptr + kOff_Desc_Size, &metaSize) || metaSize != m.size) return false;
        if (checkVtable && m.vtableRva)
        {
            uintptr_t vt = 0;
            if (!mem::ReadPtr(ptr, &vt) || vt != mem::Game().base + m.vtableRva) return false;
        }
        return true;
    }

    static uintptr_t ResolveParserFn(uintptr_t desc)
    {
        uintptr_t vt = 0, fn = 0;
        if (!desc || !mem::ReadPtr(desc, &vt) || !mem::ReadPtr(vt + 0x10, &fn) || !fn) return 0;
        if (!mem::InImage(fn)) return fn; // externally hooked slot 2; keep candidate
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

    static bool HasPacketParser(uintptr_t desc)
    {
        const uintptr_t fn = ResolveParserFn(desc);
        if (!fn) return false;
        if (!mem::InImage(fn)) return true;
        for (int i = 0; i < 0x40; ++i)
        {
            uint8_t b[4] = {};
            if (!mem::Read8(fn + i, &b[0]) || !mem::Read8(fn + i + 1, &b[1]) ||
                !mem::Read8(fn + i + 2, &b[2]) || !mem::Read8(fn + i + 3, &b[3])) return false;
            if ((b[0] == 0x49 || b[0] == 0x4D) && b[1] == 0x8B && (b[2] & 0xC7) == 0x40 && b[3] == 0x18)
                return true;
        }
        return false;
    }

    // Distinguishes descriptors that share the same payload size when RTTI is
    // stripped (e.g. v2.07.03 has both 0x0806 and 0x080E at size 13).
    static bool MatchesDescParser(uintptr_t desc, int row)
    {
        if (!HasPacketParser(desc)) return false;
        const uintptr_t fn = ResolveParserFn(desc);
        if (!fn || !mem::InImage(fn)) return true;
        uint8_t buf[0x240] = {};
        size_t n = 0;
        const size_t want = (row == 1) ? 0x60 : (row == 0 ? 0x240 : 0xD0);
        for (; n < want; ++n)
            if (!mem::Read8(fn + n, &buf[n])) break;
        if (row == 0) // Search (size 7, 0x07EA on v2.07.03): reads u32 target at +0x03 and logs Deadbody / processLootingDrop
        {
            return ml::loot::guards::MatchesCorpseSearchParserCode(
                buf, n, fn, [](uintptr_t target, char* out, size_t outCap) -> bool {
                    if (!mem::InImage(target) || outCap < 2) return false;
                    size_t k = 0;
                    for (; k + 1 < outCap; ++k)
                    {
                        uint8_t ch = 0;
                        if (!mem::Read8(target + k, &ch)) break;
                        out[k] = static_cast<char>(ch);
                        if (ch == '\0') break;
                    }
                    out[k] = '\0';
                    return k > 0;
                });
        }
        if (row == 1) // PickUp (size 13): reads byte mode at +0x03 and u32 target at +0x04
        {
            bool byteAt3 = false, dwordAt4 = false, dwordAt3 = false;
            for (size_t i = 0; i + 3 <= n; ++i)
            {
                if (buf[i] == 0x80 && buf[i + 1] == 0x7F && buf[i + 2] == 0x03) byteAt3 = true;
                if (i + 4 <= n && buf[i] == 0x0F && buf[i + 1] == 0xB6 && buf[i + 2] >= 0x40 && buf[i + 2] <= 0x7F && buf[i + 3] == 0x03) byteAt3 = true;
                if (buf[i] == 0x8B && buf[i + 1] >= 0x40 && buf[i + 1] <= 0x7F && buf[i + 2] == 0x04) dwordAt4 = true;
                if (buf[i] == 0x8B && buf[i + 1] >= 0x40 && buf[i + 1] <= 0x7F && buf[i + 2] == 0x03) dwordAt3 = true;
            }
            return byteAt3 && dwordAt4 && !dwordAt3;
        }
        if (row == 2) // Catch (size 8): manipulates 0xC8-stride inventory slot array
        {
            for (size_t i = 0; i + 4 <= n; ++i)
                if (buf[i] == 0xC8 && buf[i + 1] == 0x00 && buf[i + 2] == 0x00 && buf[i + 3] == 0x00)
                    return true;
            return false;
        }
        if (row == 3) // TrocTrDropItemOnGimmickBreakOnceTimer (size 27): reads u32 at +3/+7/+0x0B and lea [reg+0x0F]
        {
            bool r3 = false, r7 = false, rB = false, rF = false;
            for (size_t i = 0; i + 4 <= n; ++i)
            {
                if (buf[i] == 0x8B && buf[i + 1] >= 0x40 && buf[i + 1] <= 0x7F)
                {
                    if (buf[i + 2] == 0x03) r3 = true;
                    else if (buf[i + 2] == 0x07) r7 = true;
                    else if (buf[i + 2] == 0x0B) rB = true;
                }
                if ((buf[i] == 0x48 || buf[i] == 0x4C) && buf[i + 1] == 0x8D &&
                    buf[i + 2] >= 0x40 && buf[i + 2] <= 0x7F && buf[i + 3] == 0x0F)
                    rF = true;
            }
            return r3 && r7 && rB && rF;
        }
        return true;
    }

    static bool ParserCallsInvHolder(uintptr_t desc)
    {
        const uintptr_t holderFn = game::F().invHolder;
        if (!holderFn) return true;
        const uintptr_t fn = ResolveParserFn(desc);
        if (!fn || !mem::InImage(fn)) return true;
        for (unsigned i = 0; i + 5 <= 0x800; ++i)
        {
            uint8_t op = 0; uint32_t rel = 0;
            if (!mem::Read8(fn + i, &op)) return false;
            if (op != 0xE8 || !mem::Read32(fn + i + 1, &rel)) continue;
            const uintptr_t to = fn + i + 5 + static_cast<intptr_t>(static_cast<int32_t>(rel));
            if (to == holderFn) return true;
        }
        return false;
    }

    static bool g_regDescsScanned = false;
    static std::vector<uintptr_t> g_regDescs;
    static bool CollectRegDescVisit(uintptr_t hit, void*)
    {
        const uintptr_t desc = mem::RipAt(hit + 8, 7);
        if (mem::InImage(desc) && mem::Readable(desc, 0x20))
            g_regDescs.push_back(desc);
        return false;
    }
    static void EnsureRegDescTable()
    {
        if (g_regDescsScanned) return;
        g_regDescsScanned = true;
        g_regDescs.clear();
        mem::FindIf(kSig_RegisterDescriptorSite, CollectRegDescVisit, nullptr);
        LOG("[desc] RegisterDescriptor table collected %zu entries", g_regDescs.size());
    }

    static uintptr_t FindDescByRegisterTable(const DescMeta& m, bool isDiscard, uint16_t* outId = nullptr, int descRow = -1)
    {
        auto matchesInvariant = [&](uintptr_t ptr, bool checkId, bool checkInv) -> bool
        {
            if (!ptr || !mem::InImage(ptr) || !mem::Readable(ptr, 0x20)) return false;
            uint32_t mask = 0, did = 0;
            uint16_t sz = 0;
            if (!mem::Read32(ptr + 0x08, &mask) || mask != kDescMaskAll) return false;
            if (!mem::Read16(ptr + kOff_Desc_Size, &sz) || sz != m.size) return false;
            if (checkId && (!mem::Read32(ptr + 0x0C, &did) || did != m.id)) return false;
            if (descRow >= 0) { if (!MatchesDescParser(ptr, descRow)) return false; }
            else if (!HasPacketParser(ptr)) return false;
            if (checkInv && !ParserCallsInvHolder(ptr)) return false;
            return true;
        };

        uintptr_t cachedRva = 0;
        if (offsets_cache::Get(m.cacheKey, &cachedRva))
        {
            const uintptr_t cp = mem::Game().base + cachedRva;
            if (matchesInvariant(cp, !isDiscard && descRow < 0 && m.id != 0, isDiscard))
            {
                if (outId)
                {
                    uint32_t did = m.id;
                    mem::Read32(cp + 0x0C, &did);
                    *outId = static_cast<uint16_t>(did);
                }
                LOG("[desc] %s +0x%llX (cache)", m.cls, static_cast<unsigned long long>(cachedRva));
                return cp;
            }
        }

        EnsureRegDescTable();
        if (m.id != 0)
        {
            for (uintptr_t d : g_regDescs)
            {
                if (!matchesInvariant(d, true, isDiscard)) continue;
                if (outId) *outId = m.id;
                offsets_cache::Set(m.cacheKey, mem::Rva(d));
                offsets_cache::Save();
                LOG("[desc] %s resolved via RegisterDescriptor table +0x%llX",
                    m.cls, static_cast<unsigned long long>(mem::Rva(d)));
                return d;
            }
        }
        if (isDiscard || descRow >= 0)
        {
            // Fallback when descriptor id is omitted or changes across patches: require unique size + parser signature.
            uintptr_t unique = 0;
            int hits = 0;
            for (uintptr_t d : g_regDescs)
            {
                if (!matchesInvariant(d, false, isDiscard)) continue;
                unique = d;
                ++hits;
            }
            if (hits == 1 && unique)
            {
                uint32_t did = m.id;
                mem::Read32(unique + 0x0C, &did);
                if (outId) *outId = static_cast<uint16_t>(did);
                offsets_cache::Set(m.cacheKey, mem::Rva(unique));
                offsets_cache::Save();
                LOG("[desc] %s resolved via RegisterDescriptor %s +0x%llX (id 0x%04X)",
                    m.cls, isDiscard ? "size+InvHolder" : "size+parser",
                    static_cast<unsigned long long>(mem::Rva(unique)), did);
                return unique;
            }
        }
        return 0;
    }

    static void* LookupDesc(uintptr_t fn, uint32_t id, uint32_t mask);
    static void FindDiscard(uint32_t knownMask)
    {
        const game::Fns& f = game::F();
        uintptr_t discard = 0;
        const uint32_t masks[] = { 4u, knownMask, 0xFFFFFFFFu };
        for (const uint32_t mask : masks)
        {
            for (uint32_t id = 1; id <= 0x1FFF && !discard; ++id)
            {
                void* d = LookupDesc(f.descLookup, id, mask);
                if (!d) continue;
                const uintptr_t ptr = reinterpret_cast<uintptr_t>(d);
                const char* n = mem::RttiName(ptr);
                if ((n && strstr(n, "TrocTrDiscardItemReq")) ||
                    (!n && MatchDescMeta(ptr, kDescMeta[0], kDescMeta[0].vtableRva != 0) &&
                     HasPacketParser(ptr) && ParserCallsInvHolder(ptr)))
                {
                    discard = ptr;
                    offsets_cache::Set(kDescMeta[0].cacheKey, mem::Rva(discard));
                    offsets_cache::Save();
                    LOG("[drop] TrocTrDiscardItemReq is 0x%04X under mask 0x%08X%s", id, mask, n ? "" : " (metadata fallback)");
                }
            }
            if (discard) break;
        }
        if (!discard)
            discard = FindDescByRegisterTable(kDescMeta[0], true);
        if (!discard) { LOG_ERR("[drop] no descriptor answers as TrocTrDiscardItemReq; Drop refused loot from bodies does nothing on this build"); return; }
        ml::loot::hooks::InstallDrop(discard, g_desc[0].ptr, g_desc[1].ptr);
    }

    static bool MatchesSellParser(uintptr_t desc)
    {
        if (!HasPacketParser(desc)) return false;
        const uintptr_t fn = ResolveParserFn(desc);
        if (!fn || !mem::InImage(fn)) return false;
        uint8_t buf[0x240] = {};
        size_t n = 0;
        for (; n < sizeof buf; ++n)
            if (!mem::Read8(fn + n, &buf[n])) break;
        bool hasBodyLen = false, hasDiv14 = false;
        for (size_t i = 0; i + 5 <= n; ++i)
        {
            if (buf[i] == 0x45 && buf[i + 1] == 0x0F && buf[i + 2] == 0xB7 && buf[i + 3] == 0x4E && buf[i + 4] == 0x03)
                hasBodyLen = true;
            if (buf[i] == 0xB8 && buf[i + 1] == 0x25 && buf[i + 2] == 0x49 && buf[i + 3] == 0x92 && buf[i + 4] == 0x24)
                hasDiv14 = true;
        }
        return hasBodyLen && hasDiv14;
    }

    static void FindSell(uint32_t knownMask)
    {
        const game::Fns& f = game::F();
        const uint32_t masks[] = { knownMask, 4u, 0xFFFFFFFFu };
        for (const uint32_t mask : masks)
        {
            uintptr_t unique = 0;
            uint16_t uniqueId = 0;
            int hits = 0;
            for (uint32_t id = 1; id <= 0x1FFF; ++id)
            {
                void* d = LookupDesc(f.descLookup, id, mask);
                if (!d) continue;
                const uintptr_t ptr = reinterpret_cast<uintptr_t>(d);
                uint16_t sz = 0;
                if (!mem::Read16(ptr + kOff_Desc_Size, &sz) || sz != 5) continue;
                if (!MatchesSellParser(ptr)) continue;
                unique = ptr;
                uniqueId = static_cast<uint16_t>(id);
                ++hits;
                if (hits > 1) break;
            }
            if (hits == 1 && unique && uniqueId)
            {
                ml::loot::hooks::InstallSell(unique, uniqueId);
                return;
            }
            if (hits > 1)
            {
                LOG_ERR("[sell] ambiguous SellItemReq match (%d hits under mask 0x%08X); auto-sell disabled", hits, mask);
                return;
            }
        }
        LOG_ERR("[sell] SellItemReq not found; auto-sell disabled on this build");
    }

    static bool MatchesOpenStoreParser(uintptr_t desc)
    {
        if (!HasPacketParser(desc)) return false;
        const uintptr_t fn = ResolveParserFn(desc);
        if (!fn || !mem::InImage(fn)) return false;
        uint8_t buf[0x60] = {};
        size_t n = 0;
        for (; n < sizeof buf; ++n)
            if (!mem::Read8(fn + n, &buf[n])) break;
        bool hasKey = false, hasTab = false;
        for (size_t i = 0; i + 7 <= n; ++i)
        {
            if (buf[i] == 0x8B && buf[i + 1] == 0x4F && buf[i + 2] == 0x03 && buf[i + 3] == 0x85 && buf[i + 4] == 0xC9)
                hasKey = true;
            if (buf[i] == 0x49 && buf[i + 1] == 0x8B && buf[i + 2] == 0x80 && buf[i + 3] == 0x98 &&
                buf[i + 4] == 0x00 && buf[i + 5] == 0x00 && buf[i + 6] == 0x00)
                hasTab = true;
        }
        return hasKey && hasTab;
    }

    static void FindOpenStore(uint32_t knownMask)
    {
        const game::Fns& f = game::F();
        const uint32_t masks[] = { 2u, knownMask, 0xFFFFFFFFu };
        for (const uint32_t mask : masks)
        {
            uintptr_t unique = 0;
            uint16_t uniqueId = 0;
            int hits = 0;
            for (uint32_t id = 1; id <= 0x1FFF; ++id)
            {
                void* d = LookupDesc(f.descLookup, id, mask);
                if (!d) continue;
                const uintptr_t ptr = reinterpret_cast<uintptr_t>(d);
                uint16_t sz = 0;
                if (!mem::Read16(ptr + kOff_Desc_Size, &sz) || sz != 15) continue;
                if (!MatchesOpenStoreParser(ptr)) continue;
                unique = ptr;
                uniqueId = static_cast<uint16_t>(id);
                ++hits;
                if (hits > 1) break;
            }
            if (hits == 1 && unique && uniqueId)
            {
                g_openStoreId = uniqueId;
                LOG("[sell] OpenStore event resolved to 0x%04X", g_openStoreId);
                ml::loot::hooks::InstallOpenStore(unique, uniqueId);
                return;
            }
            if (hits > 1) break;
        }
        LOG("[sell] OpenStore event not resolved (0x07FC); AutoSellMode=1 falls back to safe manual-item mirror (mode 2)");
    }

    // Asks the game for each descriptor id and matches the class name.
    // The one call into the game, on its own so the resolver can hold a
    // std::string: MSVC will not mix __try with anything that unwinds.
    static void* LookupDesc(uintptr_t fn, uint32_t id, uint32_t mask)
    {
        __try { return reinterpret_cast<FnDescLookup>(fn)(0, id, mask); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    }

    // Issue #32. The inventory's discard request, TrocTrDiscardItemReq, is in
    // the exe and not among the 67 descriptors the resolver answers for under
    // the mask the game keeps in DESC_MASK. Either it lives under another
    // mask or the lookup does not serve it at all. Ask every bit, once, and
    // name what answers. Nothing is sent.
    //
    // Behind DescriptorDump rather than the verbose log since 16 September
    // 2026. It writes up to 649 lines at launch and it answered its question
    // when #32 closed, while verbose is the setting every reporter is asked to
    // turn on. docwat232's log that morning was cut off by the paste site 37
    // seconds in, with this dump filling the whole of it.
    static void ProbeDescriptorMasks(uint32_t knownMask)
    {
        if (!Settings::Get().descriptorDump) return;
        const game::Fns& f = game::F();
        uint32_t masks[34]; int nm = 0;
        for (int bit = 0; bit < 32; ++bit) masks[nm++] = 1u << bit;
        masks[nm++] = 0xFFFFFFFFu;
        masks[nm++] = 0;
        for (int mi = 0; mi < nm; ++mi)
        {
            const uint32_t mask = masks[mi];
            if (mask == knownMask) continue;
            int answered = 0, shown = 0;
            for (uint32_t id = 1; id <= 0x1FFF; ++id)
            {
                void* d = LookupDesc(f.descLookup, id, mask);
                if (!d) continue;
                ++answered;
                const char* n = mem::RttiName(reinterpret_cast<uintptr_t>(d));
                if (!n) continue;
                // Skip what the known mask already names, unless it is one of
                // the classes this probe exists for.
                const bool wanted = strstr(n, "DiscardItem") || strstr(n, "DeleteItem") || strstr(n, "PickUpItem") ||
                                    strstr(n, "AutoPickUp") || strstr(n, "DropItem") || strstr(n, "Inventory");
                if (!wanted && DescById(static_cast<uint16_t>(id))) continue;
                if (shown >= 300) continue;
                uint16_t sz = 0; uintptr_t vt = 0;
                mem::Read16(reinterpret_cast<uintptr_t>(d) + kOff_Desc_Size, &sz);
                mem::ReadPtr(reinterpret_cast<uintptr_t>(d), &vt);
                LOG("[descprobe] mask 0x%08X id 0x%04X size %u vtable +0x%llX %s%s", mask, id, sz,
                    static_cast<unsigned long long>(mem::Rva(vt)), n, wanted ? "  <== wanted" : "");
                ++shown;
            }
            if (answered) LOG("[descprobe] mask 0x%08X answers for %d descriptors, %d listed above", mask, answered, shown);
        }
        LOG("[descprobe] done; the known mask 0x%08X answers for %d", knownMask, static_cast<int>(g_descMap.size()));
    }

    static void ResolveDescriptors(uint32_t mask)
    {
        const game::Fns& f = game::F();
        for (auto& d : g_desc) d.ptr = 0;
        g_descMap.clear();
        uintptr_t breakDropPtr = 0;
        uint16_t breakDropId = 0;
        // The whole range every time, rather than stopping at the third
        // match: the map is what lets an unrecognised event be named.
        for (uint32_t id = 1; id <= 0x1FFF; ++id)
        {
            void* d = LookupDesc(f.descLookup, id, mask);
            if (!d) continue;
            const uintptr_t ptr = reinterpret_cast<uintptr_t>(d);
            const char* n = mem::RttiName(ptr);
            if (!n)
            {
                uint16_t sz = 0;
                uint32_t metaId = 0;
                if (!mem::Read16(ptr + kOff_Desc_Size, &sz) || !mem::Read32(ptr + 0x0C, &metaId)) continue;
                bool matchedCore = false;
                for (int i = 0; i < 3; ++i)
                {
                    const DescMeta& m = kDescMeta[i + 1];
                    if (g_desc[i].ptr || sz != m.size || !MatchesDescParser(ptr, i)) continue;
                    g_desc[i].id = static_cast<uint16_t>(metaId);
                    g_desc[i].size = m.size;
                    g_desc[i].ptr = ptr;
                    g_descMap.push_back({ static_cast<uint16_t>(metaId), m.size, m.cls });
                    offsets_cache::Set(m.cacheKey, mem::Rva(ptr));
                    matchedCore = true;
                    break;
                }
                if (!matchedCore && !breakDropPtr && sz == kDescMeta[4].size && MatchesDescParser(ptr, 3))
                {
                    breakDropPtr = ptr;
                    breakDropId = static_cast<uint16_t>(metaId);
                    g_descMap.push_back({ breakDropId, kDescMeta[4].size, kDescMeta[4].cls });
                    offsets_cache::Set(kDescMeta[4].cacheKey, mem::Rva(ptr));
                }
                continue;
            }
            {
                uint16_t sz = 0;
                mem::Read16(ptr + kOff_Desc_Size, &sz);
                g_descMap.push_back({ static_cast<uint16_t>(id), sz, n });
                if (!breakDropPtr && strstr(n, kDescMeta[4].cls))
                {
                    breakDropPtr = ptr;
                    breakDropId = static_cast<uint16_t>(id);
                    offsets_cache::Set(kDescMeta[4].cacheKey, mem::Rva(ptr));
                }
            }
            for (auto& row : g_desc)
            {
                if (row.ptr || !strstr(n, row.cls)) continue;
                uint16_t size = 0;
                mem::Read16(ptr + kOff_Desc_Size, &size);
                if (row.id != static_cast<uint16_t>(id) || (size && size != row.size))
                    LOG("[desc] %s moved: 0x%04X/%u -> 0x%04X/%u", row.cls, row.id, row.size, id, size);
                row.id = static_cast<uint16_t>(id);
                if (size) row.size = size;
                row.ptr = ptr;
                break;
            }
        }
        for (int i = 0; i < 3; ++i)
        {
            if (g_desc[i].ptr) continue;
            const DescMeta& m = kDescMeta[i + 1];
            uint16_t foundId = m.id;
            const uintptr_t fb = FindDescByRegisterTable(m, false, &foundId, i);
            if (!fb) continue;
            g_desc[i].id = foundId;
            g_desc[i].size = m.size;
            g_desc[i].ptr = fb;
            g_descMap.push_back({ foundId, m.size, m.cls });
        }
        if (!breakDropPtr)
        {
            const DescMeta& m = kDescMeta[4];
            uint16_t foundId = 0;
            const uintptr_t fb = FindDescByRegisterTable(m, false, &foundId, 3);
            if (fb && foundId)
            {
                breakDropPtr = fb;
                breakDropId = foundId;
                g_descMap.push_back({ foundId, m.size, m.cls });
            }
        }
        offsets_cache::Save();
        LOG("[desc] %d event descriptors in this build.", static_cast<int>(g_descMap.size()));
        // The ones that could plausibly carry mining an uncracked vein, so
        // the names are in the log next to whatever the spy catches. Around 70
        // lines, and behind DescriptorDump with the mask sweep: it is a list to
        // browse when hunting a new event, and nothing reads it in a bug report.
        static const char* kOfInterest[] = { "Interaction", "Gimmick", "Break", "Drop", "PickUp", "Gather", "Collect" };
        if (Settings::Get().descriptorDump)
            for (const DescName& d : g_descMap)
                for (const char* k : kOfInterest)
                    if (strstr(d.cls.c_str(), k)) { LOG("[desc] 0x%04X size %-3u %s", d.id, d.size, d.cls.c_str()); break; }
        g_descFound = 0;
        for (const auto& row : g_desc)
        {
            if (row.ptr) { ++g_descFound; LOG("[desc] 0x%04X size %u %s", row.id, row.size, row.cls); }
            else LOG_ERR("[desc] %s not found", row.cls);
        }
        if (breakDropPtr)
            LOG("[desc] 0x%04X size %u %s", breakDropId, kDescMeta[4].size, kDescMeta[4].cls);
        else
            LOG("[desc] %s not found (breakable sacks will not drop)", kDescMeta[4].cls);
    }

    static void SelfTest()
    {
        if (g_selfTested) return;
        g_selfTested = true;
        const game::Fns& f = game::F();
        __try
        {
            uint32_t mask = 0;
            if (!mem::Read32(f.descMask, &mask)) { LOG_ERR("[test] DESC_MASK unreadable"); return; }
            uintptr_t q = 0;
            mem::ReadPtr(f.queue, &q);
            LOG("[test] DESC_MASK 0x%08X, queue %s", mask, q ? "present" : "EMPTY");
            reinterpret_cast<FnTlsInit>(f.tlsInit)();
            ResolveDescriptors(mask);
            ProbeDescriptorMasks(mask);
            FindDiscard(mask);
            FindSell(mask);
            FindOpenStore(mask);
            if (!q || g_descFound < 3) { LOG_ERR("[test] sending stays disabled (queue %s, descriptors %d/3)", q ? "ok" : "missing", g_descFound); return; }
            g_sendAllowed = true;
            LOG_OK("[test] event path verified; sending enabled");
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            LOG_ERR("[test] exception 0x%08X during self test; sending stays disabled", GetExceptionCode());
        }
    }

    static void PumpStorageDeposit();

    void OnGameThreadTick()
    {
        InterlockedExchange(&g_gameTid, static_cast<LONG>(GetCurrentThreadId()));
        if (!g_selfTested) SelfTest();
        game::RefreshWarehouseFromGameThread();
        PumpStorageDeposit();
    }

    // An event with its header filled and the id and FF written at the front
    // of the payload, which every descriptor this mod sends starts with.
    static void* NewEvent(uint16_t id, uint16_t size, uint32_t player, uint32_t route, void** descOut, unsigned char** bufOut)
    {
        const game::Fns& f = game::F();
        reinterpret_cast<FnTlsInit>(f.tlsInit)();
        uint32_t mask = 0;
        if (!mem::Read32(f.descMask, &mask)) return nullptr;
        void* desc = reinterpret_cast<FnDescLookup>(f.descLookup)(0, id, mask);
        if (!desc) { LOG_ERR("[send] descriptor 0x%04X not found", id); return nullptr; }
        unsigned char* e = static_cast<unsigned char*>(reinterpret_cast<FnAllocEvent>(f.allocEvent)(0, size));
        if (!e) { LOG_ERR("[send] event allocation failed"); return nullptr; }

        *reinterpret_cast<uint32_t*>(e + kOff_Ev_One)    = 1;
        *reinterpret_cast<uint32_t*>(e + kOff_Ev_Zero40) = 0;
        *reinterpret_cast<uint64_t*>(e + kOff_Ev_Zero48) = 0;
        *reinterpret_cast<uint32_t*>(e + kOff_Ev_Player) = player;
        *reinterpret_cast<uint32_t*>(e + kOff_Ev_Player + 4) = 0;
        *reinterpret_cast<uint32_t*>(e + kOff_Ev_Route)  = route;
        *reinterpret_cast<void**>(e + kOff_Ev_Desc)      = desc;
        *reinterpret_cast<uint16_t*>(e + kOff_Ev_Size)   = size;
        *reinterpret_cast<uint8_t*>(e + kOff_Ev_Flag78)  = 1;

        unsigned char* buf = *reinterpret_cast<unsigned char**>(e + kOff_Ev_Buffer);
        if (!buf) { LOG_ERR("[send] event has no payload buffer"); return nullptr; }
        buf[0] = static_cast<uint8_t>(id & 0xFF); buf[1] = static_cast<uint8_t>(id >> 8); buf[2] = 0xFF;
        if (descOut) *descOut = desc;
        *bufOut = buf;
        return e;
    }

    static void* Build(Action act, uint32_t target, uint32_t player, uint32_t route, uint8_t mode, void** descOut)
    {
        const Desc& d = g_desc[Row(act)];
        unsigned char* buf = nullptr;
        void* e = NewEvent(d.id, d.size, player, route, descOut, &buf);
        if (!e) return nullptr;
        switch (act)
        {
        case Action::Search:                                   // id FF <eid>
            *reinterpret_cast<uint32_t*>(buf + 3) = target;
            break;
        case Action::Catch:                                    // id FF <eid> 03
            *reinterpret_cast<uint32_t*>(buf + 3) = target; buf[7] = 3;
            break;
        case Action::Gather:                                   // id FF 05 <eid> 00 00 01 FF 00
            buf[3] = 0x05;
            *reinterpret_cast<uint32_t*>(buf + 4) = target;
            buf[8] = 0x00; buf[9] = 0x00; buf[10] = 0x01; buf[11] = 0xFF; buf[12] = 0x00;
            break;
        default:                                               // id FF <mode> <eid> 01 01 00 FF 00
            buf[3] = mode;
            *reinterpret_cast<uint32_t*>(buf + 4) = target;
            buf[8] = 0x01; buf[9] = 0x01; buf[10] = 0x00; buf[11] = 0xFF; buf[12] = 0x00;
            break;
        }
        return e;
    }

    // The delete-from-inventory event as the handler at 0x2B63CE0 reads it:
    // u64 at +3, u16 at +0xB looked up in an item table, u16 at +0xD, u64 at
    // +0xF, u16 count at +0x17. Which 64-bit field is the instance is the
    // question this send exists to answer, so the caller picks the layout.
    static bool DeleteNow(const PendDelete& p)
    {
        const game::Fns& f = game::F();
        bool ok = false;
        volatile bool selfSend = false;
        __try
        {
            reinterpret_cast<FnTlsInit>(f.tlsInit)();
            uint32_t known = 0; mem::Read32(f.descMask, &known);
            const uint32_t masks[] = { known, 2u, 8u, 0x10u, 0x20u };
            void* desc = nullptr; uint32_t usedMask = 0;
            // The id is taken from the descriptor walk by class name and only
            // falls back to the 2760 number when the walk did not see it.
            uint16_t id = 0x0807;
            for (const DescName& d : g_descMap) if (d.cls.find("TrocTrDeleteItemFromInventoryOnceTimer") != std::string::npos) { id = d.id; break; }
            for (uint32_t m : masks) { desc = reinterpret_cast<FnDescLookup>(f.descLookup)(0, id, m); if (desc) { usedMask = m; break; } }
            if (!desc) { LOG_ERR("[delete] descriptor 0x%04X not found under any mask", id); return false; }
            const char* n = mem::RttiName(reinterpret_cast<uintptr_t>(desc));
            uint16_t dsz = 0; mem::Read16(reinterpret_cast<uintptr_t>(desc) + kOff_Desc_Size, &dsz);
            static bool s_said = false;
            if (!s_said) { s_said = true; LOG("[delete] descriptor 0x%04X under mask 0x%X: %s size %u", id, usedMask, n ? n : "?", dsz); }
            if (dsz != 25) { LOG_ERR("[delete] size %u is not the 25 the handler reads; not sending", dsz); return false; }
            unsigned char* e = static_cast<unsigned char*>(reinterpret_cast<FnAllocEvent>(f.allocEvent)(0, 25));
            if (!e) { LOG_ERR("[delete] event allocation failed"); return false; }
            *reinterpret_cast<uint32_t*>(e + kOff_Ev_One)    = 1;
            *reinterpret_cast<uint32_t*>(e + kOff_Ev_Zero40) = 0;
            *reinterpret_cast<uint64_t*>(e + kOff_Ev_Zero48) = 0;
            *reinterpret_cast<uint32_t*>(e + kOff_Ev_Player) = p.player;
            *reinterpret_cast<uint32_t*>(e + kOff_Ev_Player + 4) = 0;
            *reinterpret_cast<uint32_t*>(e + kOff_Ev_Route)  = p.route;
            *reinterpret_cast<void**>(e + kOff_Ev_Desc)      = desc;
            *reinterpret_cast<uint16_t*>(e + kOff_Ev_Size)   = 25;
            *reinterpret_cast<uint8_t*>(e + kOff_Ev_Flag78)  = 1;
            unsigned char* buf = *reinterpret_cast<unsigned char**>(e + kOff_Ev_Buffer);
            if (!buf) { LOG_ERR("[delete] event has no payload buffer"); return false; }
            memset(buf, 0, 25);
            memcpy(buf, &id, 2); buf[2] = 0xFF;
            memcpy(buf + 3, &p.aval, 8);                // u64 at +3, as the caller built it
            memcpy(buf + 0xB, &p.tid, 2);
            memcpy(buf + 0xD, &p.c, 2);
            memcpy(buf + 0xF, &p.dval, 8);
            memcpy(buf + 0x17, &p.count, 2);
            char hex[3 * 25 + 1] = ""; int w = 0;
            for (int i = 0; i < 25; ++i) w += snprintf(hex + w, sizeof hex - w, i ? " %02X" : "%02X", buf[i]);
            LOG("[delete] sending 0x%04X as %08X on route %08X: %s", id, p.player, p.route, hex);
            uintptr_t q = 0;
            if (!mem::ReadPtr(f.queue, &q)) { LOG_ERR("[delete] queue global unreadable"); return false; }
            InterlockedExchange(&g_sendTid, static_cast<LONG>(GetCurrentThreadId()));
            ml::loot::hooks::SelfSendBegin(); selfSend = true;
            reinterpret_cast<FnEnqueue>(f.enqueue)(reinterpret_cast<void*>(q), e, desc, 0);
            ml::loot::hooks::SelfSendEnd(); selfSend = false;
            InterlockedExchange(&g_sendTid, 0);
            InterlockedExchange(&g_lastDeleteAt, static_cast<LONG>(GetTickCount()));
            ok = true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            InterlockedExchange(&g_sendTid, 0);
            if (selfSend) ml::loot::hooks::SelfSendEnd();
            LOG_ERR("[delete] exception 0x%08X; nothing sent", GetExceptionCode());
        }
        return ok;
    }

    bool DeleteItem(uint64_t instance, uint16_t typeKey, uint16_t slot, uint64_t amount, uint16_t count, uint32_t player, uint32_t route)
    {
        if (!g_sendAllowed) return false;
        Lock();
        const bool ok = g_pendDelN < 16;
        if (ok) g_pendDel[g_pendDelN++] = { instance, typeKey, slot, amount, count, player, route, true };
        Unlock();
        return ok;
    }

    static void SellNow(const PendSell& p)
    {
        uint32_t err = 0xFFFFFFFFu;
        const bool ok = ml::loot::hooks::CallSell(p.playerEid, p.npcEid, p.itemKey, p.slot, p.amount, &err);
        InterlockedExchange(&g_lastSellErr, static_cast<LONG>(err));
        InterlockedExchange(&g_lastSellAt, static_cast<LONG>(GetTickCount() | 1ul));
        if (!ok || err != 0)
            LOG_ERR("[sell] key %u slot %u qty %llu npc %08X failed (ok=%d err=0x%08X)",
                    p.itemKey, p.slot, static_cast<unsigned long long>(p.amount), p.npcEid, ok ? 1 : 0, err);
        else
            LOG("[sell] sent key %u slot %u qty %llu via merchant %08X (sendErr=0)",
                p.itemKey, p.slot, static_cast<unsigned long long>(p.amount), p.npcEid);
    }

    bool SellItem(uint32_t itemKey, uint16_t slot, uint64_t amount, uint32_t playerEid, uint32_t npcEid)
    {
        if (!ml::loot::hooks::SellReady() || !itemKey || !amount || !playerEid || !npcEid) return false;
        // Call native SendPacket immediately on the caller thread (scan thread):
        // events::Drain() runs in hkMove which is paused while the merchant shop UI
        // is open, so queueing for Drain() sent the packet only AFTER closing the shop
        // (causing eErrNoInvalidStoreNpc / 0xB917AEF6).
        SellNow({ itemKey, slot, amount, playerEid, npcEid });
        return static_cast<uint32_t>(InterlockedCompareExchange(&g_lastSellErr, 0, 0)) == 0;
    }
    bool SellDescriptorReady() { return ml::loot::hooks::SellReady(); }
    bool OpenStoreResolved() { return g_openStoreId != 0; }
    uint32_t LastMerchantEid() { return ml::loot::hooks::LastMerchantEid(); }
    uint32_t ActiveStoreEid() { return ml::loot::hooks::ActiveStoreEid(); }
    unsigned long ActiveStoreAt() { return ml::loot::hooks::ActiveStoreAt(); }
    int ActiveStoreMode() { return ml::loot::hooks::ActiveStoreMode(); }
    unsigned long LastManualSellAt() { return ml::loot::hooks::LastManualSellAt(); }
    bool GetLastManualSell(ManualSellInfo* out)
    {
        if (!out) return false;
        ml::loot::hooks::ManualSellInfo h{};
        if (!ml::loot::hooks::GetLastManualSell(&h)) { *out = {}; return false; }
        *out = { h.at, h.key, h.count, h.slot, h.npcEid };
        return true;
    }
    int DrainSellRefusals(SellRefusal* out, int max)
    {
        if (!out || max <= 0) return 0;
        ml::loot::hooks::SellRefusal buf[32] = {};
        const int cap = max < 32 ? max : 32;
        const int n = ml::loot::hooks::DrainSellRefusals(buf, cap);
        for (int i = 0; i < n; ++i)
            out[i] = { buf[i].npcEid, buf[i].itemKey, buf[i].slot, buf[i].err, buf[i].at, buf[i].isSelfSell };
        return n;
    }
    int DrainSellConfirmations(SellConfirmation* out, int max)
    {
        if (!out || max <= 0) return 0;
        ml::loot::hooks::SellConfirmation buf[64] = {};
        const int cap = max < 64 ? max : 64;
        const int n = ml::loot::hooks::DrainSellConfirmations(buf, cap);
        for (int i = 0; i < n; ++i)
            out[i] = { buf[i].npcEid, buf[i].itemKey, buf[i].slot, buf[i].amount, buf[i].at };
        return n;
    }
    unsigned long LastSellSentAt() { return static_cast<unsigned long>(InterlockedCompareExchange(&g_lastSellAt, 0, 0)); }
    uint32_t LastSellErr() { return static_cast<uint32_t>(InterlockedCompareExchange(&g_lastSellErr, 0, 0)); }
    uint32_t CompanionActiveAt() { return static_cast<uint32_t>(InterlockedCompareExchange(&g_companionAt, 0, 0)); }
    uint32_t MercenaryActiveAt() { return static_cast<uint32_t>(InterlockedCompareExchange(&g_mercenaryAt, 0, 0)); }
    uint32_t PetSearchAt() { return static_cast<uint32_t>(InterlockedCompareExchange(&g_petSearchAt, 0, 0)); }
    uint32_t CompanionBreakAt() { return static_cast<uint32_t>(InterlockedCompareExchange(&g_companionBreakAt, 0, 0)); }
    uint32_t MercenaryBreakAt() { return static_cast<uint32_t>(InterlockedCompareExchange(&g_mercenaryBreakAt, 0, 0)); }
    int RecentBreaks(BreakRec* out, int max)
    {
        int n = 0;
        AcquireSRWLockShared(&g_breakLock);
        for (int i = 0; i < 16 && n < max; ++i) if (g_breaks[i].at) out[n++] = g_breaks[i];
        ReleaseSRWLockShared(&g_breakLock);
        return n;
    }

    int DrainPetPickups(PetPickup* out, int max)
    {
        AcquireSRWLockExclusive(&g_ringLock);
        const LONG n = g_petN;
        const int k = n < max ? static_cast<int>(n) : max;
        for (int i = 0; i < k; ++i) out[i] = g_pet[i];
        g_petN = 0;
        ReleaseSRWLockExclusive(&g_ringLock);
        return k;
    }


    // What a hand skin raises a fraction of a second after the search:
    // TrocTrInteractionRewardOnceTimer, id FF, then the interaction key and
    // the creature's character key, eleven bytes. Two hand skins on 19
    // September 2026 read F8 07 FF 7A 42 0F 00 B2 7A 00 00, SmallAnimal_Skin
    // and the Desert Fox, and the same with the Desert Porcupine. It carried
    // no entity then, so it named the kind of creature and not the carcass.
    //
    // Some later build made it fifteen bytes by adding an entity id at +11.
    // LuxDragon's 1.6.55 log on exe 3576 has six raised for character 1002939,
    // Elowen, reading ... BB 4D 0F 00 C0 02 10 B0, and B01002C0 is the humanoid
    // actor standing beside the player at the time. So the field is taken to
    // be the entity the interaction was with, the carcass for a skin. The id
    // is found by class name, like every other one here, since ids drift.
    static uint16_t s_rewardSize = 0;
    static uint16_t RewardId()
    {
        static uint16_t s_id = 0;
        static bool s_looked = false;
        if (!s_looked && !g_descMap.empty())
        {
            s_looked = true;
            for (const DescName& d : g_descMap)
                if (d.cls.find("TrocTrInteractionRewardOnceTimer") != std::string::npos)
                {
                    if (d.size == 11 || d.size == 15) { s_id = d.id; s_rewardSize = static_cast<uint16_t>(d.size); }
                    else LOG_ERR("[skin] the interaction reward is %u bytes here, not 11 or 15; skins get no knowledge", d.size);
                    break;
                }
            if (!s_id) LOG_ERR("[skin] no interaction reward descriptor; skins get no knowledge");
        }
        return s_id;
    }

    static void* BuildReward(uint32_t inter, uint32_t chr, uint32_t target, uint32_t player, uint32_t route, void** descOut)
    {
        const uint16_t id = RewardId();
        if (!id) return nullptr;
        unsigned char* buf = nullptr;
        void* e = NewEvent(id, s_rewardSize, player, route, descOut, &buf);
        if (!e) return nullptr;
        *reinterpret_cast<uint32_t*>(buf + 3) = inter;
        *reinterpret_cast<uint32_t*>(buf + 7) = chr;
        if (s_rewardSize >= 15) *reinterpret_cast<uint32_t*>(buf + 11) = target;
        return e;
    }

    static bool SendNow(Action act, uint32_t target, uint32_t player, uint32_t route, uint8_t mode,
                        uint32_t skinInter = 0, uint32_t skinChr = 0)
    {
        if (!g_sendAllowed) return false;
        const game::Fns& f = game::F();
        bool ok = false;
        volatile bool selfSend = false;
        volatile bool searchSent = false;   // the search itself reached the queue
        __try
        {
            void* desc = nullptr;
            void* ev = Build(act, target, player, route, mode, &desc);
            if (!ev) return false;
            // Built before anything is sent, so a reward that cannot be built
            // never follows a search that could.
            void* rdesc = nullptr;
            void* rev = act == Action::Search && skinInter && skinChr
                ? BuildReward(skinInter, skinChr, target, player, route, &rdesc) : nullptr;
            uintptr_t q = 0;
            if (!mem::ReadPtr(f.queue, &q)) { LOG_ERR("[send] queue global unreadable"); return false; }
            InterlockedExchange(&g_sendTid, static_cast<LONG>(GetCurrentThreadId()));
            // Ours, so the spy does not report it back as something the game did.
            ml::loot::hooks::SelfSendBegin(); selfSend = true;
            reinterpret_cast<FnEnqueue>(f.enqueue)(reinterpret_cast<void*>(q), ev, desc, 0);
            searchSent = true;
            if (rev) reinterpret_cast<FnEnqueue>(f.enqueue)(reinterpret_cast<void*>(q), rev, rdesc, 0);
            ml::loot::hooks::SelfSendEnd(); selfSend = false;
            InterlockedExchange(&g_sendTid, 0);
            InterlockedIncrement(&g_sent);
            ok = true;
            // So a class multiplier knows the drop that follows is the mod's.
            if (act == Action::Gather) ml::loot::hooks::MarkOurGather();
            if (rev)
            {
                static int s_said = 0;
                if (s_said < 20) { ++s_said; LOG("[skin] %08X: sent the skinning reward, %u bytes, interaction %u, character %u", target, s_rewardSize, skinInter, skinChr); }
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            InterlockedExchange(&g_sendTid, 0);
            // A fault inside the enqueue skipped SelfSendEnd, and a count left
            // raised on the game thread switches the event spy off for good.
            if (selfSend) ml::loot::hooks::SelfSendEnd();
            LOG_ERR("[send] exception 0x%08X; event dropped", GetExceptionCode());
            // A fault in the skinning reward comes after the search was queued.
            // Reported as failed, the caller unmarked the body and searched it
            // again, which duplicates what it held.
            if (searchSent) ok = true;
        }
        return ok;
    }

    static bool ArmCall(uintptr_t fn, uintptr_t node, uintptr_t mode, void* a3, uintptr_t ctx)
    {
        __try { reinterpret_cast<FnArm>(fn)(reinterpret_cast<void*>(node), mode, a3, ctx); return true; }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    // Declared here and defined with the drive's check further down.
    static const char* TargetGone(uintptr_t ent, uint32_t target, uintptr_t comp);

    static bool ArmNow(uintptr_t node, uintptr_t mode, uintptr_t arg3, uintptr_t ctx, uintptr_t ent, uint32_t target)
    {
        const game::Fns& f = game::F();
        if (!f.armFn || !mem::Readable(node, 0x400)) return false;
        // Readable only proves the page is still mapped. A gimmick the game
        // freed since the scan queued this sits on a heap that very much is,
        // and the arm then writes a trigger into whatever lives there now.
        // The drive has asked the entity since 1.6.46; the arm never did, and
        // it is the one that reaches every empty node in range, which in a
        // camp means farm plots, racks and boards that the game rebuilds as
        // they change.
        if (const char* gone = TargetGone(ent, target, node))
        {
            static volatile LONG s_said = 0;
            if (InterlockedIncrement(&s_said) <= 10)
                LOG("[arm] refused an arm at %08X: %s, so the area changed after it was queued", target, gone);
            return false;
        }
        static __declspec(align(16)) unsigned char scratch[256];
        memset(scratch, 0, sizeof scratch);
        void* a3 = arg3 && mem::Readable(arg3, 0x40) ? reinterpret_cast<void*>(arg3) : static_cast<void*>(scratch);
        // Tell the detour this one is ours, so it does not take our scratch
        // buffer for the game's third argument and hand it back next time.
        ml::loot::hooks::SelfArmBegin();
        const bool ok = ArmCall(f.armFn, node, mode, a3, ctx);
        ml::loot::hooks::SelfArmEnd();
        return ok;
    }

    // The two events a pickaxe fires, in order. Names rather than numbers: the
    // ids are hashes of these strings and the game computes them the same way.
    // A node whose chart has no transition for an event ignores it, so aiming
    // the pair at something that is not a vein is a no-op, not a mistake.
    // Whether the object a drive was queued for is still the object it was.
    // The RTTI test inside DriveGimmickEvent catches a component whose memory
    // went to something of another class, which is what riquea's well crashes
    // of 30 September 2026 showed. It cannot catch one that went to another
    // gimmick, which reads exactly like a live one. The entity the component
    // was read from settles that: it has to still carry the id the scan saw
    // and still hold this component in its gimmick slot. Everything here is a
    // guarded read, so a freed entity fails the test instead of faulting.
    static const char* TargetGone(uintptr_t ent, uint32_t target, uintptr_t comp)
    {
        if (!ent) return nullptr;
        uint32_t id = 0;
        if (!game::Eid(ent, &id)) return "its entity can no longer be read";
        if (id != target) return "its entity now belongs to another object";
        if (game::CompByClass(game::Comps(ent), kCls_Gimmick) != comp) return "its entity no longer holds that component";
        return nullptr;
    }
    static const char* DriveTargetGone(const PendDrive& d) { return TargetGone(d.ent, d.target, d.comp); }

    // When each of the last 32 vein breaks ran. Written on the game thread,
    // read from the scan thread. The target is cleared while its time is
    // written so a reader never pairs one break's target with another's time.
    static volatile LONG g_ranEid[32] = {};
    static volatile LONG g_ranAt[32] = {};
    static volatile LONG g_ranNext = 0;

    static void NoteBreakRan(uint32_t target)
    {
        const LONG slot = InterlockedIncrement(&g_ranNext) & 31;
        InterlockedExchange(&g_ranEid[slot], 0);
        DWORD t = GetTickCount();
        if (!t) t = 1;
        InterlockedExchange(&g_ranAt[slot], static_cast<LONG>(t));
        InterlockedExchange(&g_ranEid[slot], static_cast<LONG>(target));
    }

    // Takes a stamp back out. A break whose drive faulted switches the driver
    // off for the session, and the stamp left behind read as a break that ran
    // and dropped nothing, so the prefab went into [NotVeins] for good.
    static void ForgetBreakRan(uint32_t target)
    {
        if (!target) return;
        for (int i = 0; i < 32; ++i)
            InterlockedCompareExchange(&g_ranEid[i], 0, static_cast<LONG>(target));
    }

    uint32_t BreakRanAt(uint32_t target)
    {
        if (!target) return 0;
        DWORD best = 0;
        const DWORD now = GetTickCount();
        for (int i = 0; i < 32; ++i)
        {
            if (static_cast<uint32_t>(InterlockedCompareExchange(&g_ranEid[i], 0, 0)) != target) continue;
            const DWORD at = static_cast<DWORD>(InterlockedCompareExchange(&g_ranAt[i], 0, 0));
            if (static_cast<uint32_t>(InterlockedCompareExchange(&g_ranEid[i], 0, 0)) != target) continue;
            // The most recent run wins when one vein was broken twice.
            if (!best || now - at < now - best) best = at;
        }
        return best;
    }

    // Issue #223. A burlap sack has no chart transition that drops anything:
    // onbreak changes its state and pays nothing, which BreakTest showed at a
    // sack on 15 October 2026. After a hand break the game raises
    // TrocTrDropItemOnGimmickBreakOnceTimer naming the sack, and that
    // handler (kSig_DropCallback) is what spawns the sack's drop set. So the
    // break is driven for the sack's own state and the drop is sent the way
    // the game sends it: id FF, the sack at +3, the player at +7, zero at
    // +11, and a unit vector at +15 whose y is about 0.577, as in every
    // capture of a hand break in the saved logs.
    static bool SackBreakNow(const PendDrive& d)
    {
        if (!game::IsGimmickComponent(d.comp))
        {
            LOG("[sack] %08X: its gimmick component no longer reads as one; nothing sent", d.target);
            return false;
        }
        const float pos[3] = { d.x, d.y, d.z };
        const bool brk = ml::loot::hooks::DriveGimmickEvent(d.comp, game::NameId("onbreak"),
                                                            d.player, d.actor, d.target, pos);
        const game::Fns& f = game::F();
        const uint32_t route = RouteKnown() ? Route() : game::Route(d.actor);
        bool ok = false;
        volatile bool selfSend = false;
        __try
        {
            reinterpret_cast<FnTlsInit>(f.tlsInit)();
            uint16_t id = 0;
            for (const DescName& n : g_descMap) if (n.cls.find("TrocTrDropItemOnGimmickBreakOnceTimer") != std::string::npos) { id = n.id; break; }
            if (!id) { LOG_ERR("[sack] the drop event is not in the descriptor map; %08X got onbreak only", d.target); return false; }
            uint32_t known = 0; mem::Read32(f.descMask, &known);
            const uint32_t masks[] = { known, 2u, 8u, 0x10u, 0x20u };
            void* desc = nullptr;
            for (uint32_t m : masks) { desc = reinterpret_cast<FnDescLookup>(f.descLookup)(0, id, m); if (desc) break; }
            if (!desc) { LOG_ERR("[sack] descriptor 0x%04X not found under any mask; %08X got onbreak only", id, d.target); return false; }
            uint16_t dsz = 0; mem::Read16(reinterpret_cast<uintptr_t>(desc) + kOff_Desc_Size, &dsz);
            if (dsz != 27) { LOG_ERR("[sack] drop event size %u is not the 27 a hand break raises; not sending", dsz); return false; }
            unsigned char* e = static_cast<unsigned char*>(reinterpret_cast<FnAllocEvent>(f.allocEvent)(0, 27));
            if (!e) { LOG_ERR("[sack] event allocation failed"); return false; }
            *reinterpret_cast<uint32_t*>(e + kOff_Ev_One)    = 1;
            *reinterpret_cast<uint32_t*>(e + kOff_Ev_Zero40) = 0;
            *reinterpret_cast<uint64_t*>(e + kOff_Ev_Zero48) = 0;
            *reinterpret_cast<uint32_t*>(e + kOff_Ev_Player) = d.player;
            *reinterpret_cast<uint32_t*>(e + kOff_Ev_Player + 4) = 0;
            *reinterpret_cast<uint32_t*>(e + kOff_Ev_Route)  = route;
            *reinterpret_cast<void**>(e + kOff_Ev_Desc)      = desc;
            *reinterpret_cast<uint16_t*>(e + kOff_Ev_Size)   = 27;
            *reinterpret_cast<uint8_t*>(e + kOff_Ev_Flag78)  = 1;
            unsigned char* buf = *reinterpret_cast<unsigned char**>(e + kOff_Ev_Buffer);
            if (!buf) { LOG_ERR("[sack] event has no payload buffer"); return false; }
            memset(buf, 0, 27);
            memcpy(buf, &id, 2); buf[2] = 0xFF;
            memcpy(buf + 3, &d.target, 4);
            memcpy(buf + 7, &d.player, 4);
            const float dir[3] = { d.dx, d.dy, d.dz };
            memcpy(buf + 15, dir, 12);
            char hex[3 * 27 + 1] = ""; int w = 0;
            for (int i = 0; i < 27; ++i) w += snprintf(hex + w, sizeof hex - w, i ? " %02X" : "%02X", buf[i]);
            uintptr_t q = 0;
            if (!mem::ReadPtr(f.queue, &q)) { LOG_ERR("[sack] queue global unreadable"); return false; }
            InterlockedExchange(&g_sendTid, static_cast<LONG>(GetCurrentThreadId()));
            ml::loot::hooks::SelfSendBegin(); selfSend = true;
            reinterpret_cast<FnEnqueue>(f.enqueue)(reinterpret_cast<void*>(q), e, desc, 0);
            ml::loot::hooks::SelfSendEnd(); selfSend = false;
            InterlockedExchange(&g_sendTid, 0);
            LOG("[sack] broke %08X the way a hand break does: onbreak %s, drop event 0x%04X sent as %08X on route %08X: %s",
                d.target, brk ? "changed its state" : "changed nothing", id, d.player, route, hex);
            ok = true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            InterlockedExchange(&g_sendTid, 0);
            if (selfSend) ml::loot::hooks::SelfSendEnd();
            LOG_ERR("[sack] exception 0x%08X at %08X; nothing sent", GetExceptionCode(), d.target);
        }
        return ok;
    }

    static bool DriveNow(const PendDrive& d)
    {
        if (const char* gone = DriveTargetGone(d))
        {
            static volatile LONG s_said = 0;
            if (InterlockedIncrement(&s_said) <= 10)
                LOG("[drive] refused %s at %08X: %s, so the area unloaded after the drive was queued",
                    d.ev ? "an event" : "a break", d.target, gone);
            return false;
        }
        const float pos[3] = { d.x, d.y, d.z };
        // A named single transition is not a vein break. This is how a well is
        // wound, and the marker below opens a two second window in which the
        // ore bonus treats any vein payout as ours. Stamping it here kept that
        // window open across the eleven seconds of a well run, so a vein the
        // player swung at by hand during it collected the bonus, which is the
        // one outcome the marker exists to prevent.
        if (d.ev)
            return ml::loot::hooks::DriveGimmickEvent(d.comp, d.ev, d.player, d.actor, d.target, nullptr);

        if (d.test == 3) return SackBreakNow(d);

        // BreakTest. No ore-bonus marker, since nothing here is a vein, and
        // both answers are logged: whether the driver changed the gimmick's
        // state is the first thing the test is asking.
        if (d.test)
        {
            bool swing = false;
            if (d.test == 1)
                swing = ml::loot::hooks::DriveGimmickEvent(d.comp, game::NameId("onattackimpulsecomplete"),
                                                           d.player, d.actor, d.target, nullptr);
            const bool brk = ml::loot::hooks::DriveGimmickEvent(d.comp, game::NameId("onbreak"),
                                                                d.player, d.actor, d.target, pos);
            LOG("[breaktest] %08X on the game thread: %s%s", d.target,
                d.test == 1 ? (swing ? "the swing changed its state, " : "the swing changed nothing, ") : "",
                brk ? "the break changed its state" : "the break changed nothing");
            return swing || brk;
        }

        // A break only counts as run when the driver can run it. Stamped
        // without it, the silence that follows reads as a node that is not a
        // vein, and the prefab is written to [NotVeins] for good.
        if (!ml::loot::hooks::DriveReady()) return false;
        // The driver refuses a component that was freed after the drive was
        // queued, without a fault, so that case is caught here before the stamp.
        if (!game::IsGimmickComponent(d.comp)) return false;
        NoteBreakRan(d.target);
        // Stamp the time so the ore bonus knows this vein was broken by the
        // mod. The drop resolves after this returns, so a flag held only for
        // the call would never cover it.
        ml::loot::hooks::MarkOurBreak(true);
        ml::loot::hooks::DriveGimmickEvent(d.comp, game::NameId("onattackimpulsecomplete"),
                                           d.player, d.actor, d.target, nullptr);

        const bool broke = ml::loot::hooks::DriveGimmickEvent(d.comp, game::NameId("onbreak"),
                                                              d.player, d.actor, d.target, pos);
        // The driver turns itself off on a fault. Then neither call ran to the
        // end, so the silence that follows says nothing about the node.
        if (!ml::loot::hooks::DriveReady()) ForgetBreakRan(d.target);
        return broke;
    }

    bool DriveBreak(uintptr_t comp, uint32_t player, uintptr_t actor,
                    uint32_t target, uintptr_t ent, float x, float y, float z)
    {
        if (!comp) return false;
        const PendDrive d{ comp, actor, player, target, x, y, z, 0, ent };
        if (OnGameThread()) return DriveNow(d);
        Lock();
        const bool room = g_pendDrvN < 32;
        if (room) g_pendDrv[g_pendDrvN++] = d;
        Unlock();
        return room;
    }

    bool DriveBreakTest(uintptr_t comp, uint32_t player, uintptr_t actor,
                        uint32_t target, uintptr_t ent, float x, float y, float z, bool swing)
    {
        if (!comp) return false;
        const PendDrive d{ comp, actor, player, target, x, y, z, 0, ent, static_cast<uint8_t>(swing ? 1 : 2) };
        if (OnGameThread()) return DriveNow(d);
        Lock();
        const bool room = g_pendDrvN < 32;
        if (room) g_pendDrv[g_pendDrvN++] = d;
        Unlock();
        return room;
    }

    bool DriveSackBreak(uintptr_t comp, uint32_t player, uintptr_t actor,
                        uint32_t target, uintptr_t ent, float x, float y, float z,
                        float dx, float dy, float dz)
    {
        if (!comp || !g_sendAllowed) return false;
        const PendDrive d{ comp, actor, player, target, x, y, z, 0, ent, 3, dx, dy, dz };
        if (OnGameThread()) return DriveNow(d);
        Lock();
        const bool room = g_pendDrvN < 32;
        if (room) g_pendDrv[g_pendDrvN++] = d;
        Unlock();
        return room;
    }

    bool DriveEvent(uintptr_t comp, uint32_t eventId, uint32_t player,
                    uintptr_t actor, uint32_t target, uintptr_t ent)
    {
        if (!comp || !eventId) return false;
        const PendDrive d{ comp, actor, player, target, 0, 0, 0, eventId, ent };
        if (OnGameThread()) return DriveNow(d);
        Lock();
        const bool room = g_pendDrvN < 32;
        if (room) g_pendDrv[g_pendDrvN++] = d;
        Unlock();
        return room;
    }

    // The bodies this mod has searched lately, so the server side can tell
    // its searches from one the player made by hand.
    // Room for the whole send queue and as much again in flight, so a fight
    // with more bodies than the queue holds cannot push out a mark before its
    // search has been parsed.
    struct SearchMark { uint32_t eid; DWORD at; };
    static constexpr int kSearchMarks = 128;
    static SearchMark g_searched[kSearchMarks] = {};
    static int g_searchedNext = 0;
    static SRWLOCK g_searchedLock = SRWLOCK_INIT;

    // Marked before the search can leave, since the server may parse it the
    // moment it does, and taken back if it never leaves.
    static int MarkSearch(uint32_t eid)
    {
        AcquireSRWLockExclusive(&g_searchedLock);
        const int slot = g_searchedNext;
        g_searched[slot] = { eid, GetTickCount() };
        g_searchedNext = (g_searchedNext + 1) % kSearchMarks;
        ReleaseSRWLockExclusive(&g_searchedLock);
        return slot;
    }
    static void UnmarkSearch(int slot, uint32_t eid)
    {
        AcquireSRWLockExclusive(&g_searchedLock);
        if (g_searched[slot].eid == eid) g_searched[slot] = {};
        ReleaseSRWLockExclusive(&g_searchedLock);
    }
    static void ClearSearchMarks()
    {
        AcquireSRWLockExclusive(&g_searchedLock);
        for (SearchMark& m : g_searched) m = {};
        ReleaseSRWLockExclusive(&g_searchedLock);
    }

    // Bodies a pet or a companion searched, by the target the search named.
    static SearchMark g_petSearched[32] = {};
    static int g_petSearchedNext = 0;

    bool CompanionSearchedRecently(uint32_t eid)
    {
        if (!eid) return false;
        const DWORD now = GetTickCount();
        bool hit = false;
        AcquireSRWLockShared(&g_searchedLock);
        for (const SearchMark& m : g_petSearched) if (m.eid == eid && now - m.at < 10000) { hit = true; break; }
        ReleaseSRWLockShared(&g_searchedLock);
        return hit;
    }

    bool SearchedRecently(uint32_t eid)
    {
        if (!eid) return false;
        const DWORD now = GetTickCount();
        bool hit = false;
        AcquireSRWLockShared(&g_searchedLock);
        for (const SearchMark& m : g_searched) if (m.eid == eid && now - m.at < 10000) { hit = true; break; }
        ReleaseSRWLockShared(&g_searchedLock);
        return hit;
    }

    bool Send(Action a, uint32_t target, uint32_t player, uint32_t route, uint8_t mode,
              uint32_t skinInter, uint32_t skinChr)
    {
        if (!g_sendAllowed) return false;
        const int mark = a == Action::Search ? MarkSearch(target) : -1;
        bool ok;
        if (OnGameThread()) ok = SendNow(a, target, player, route, mode, skinInter, skinChr);
        else
        {
            Lock();
            ok = g_pendActN < 64;
            if (ok) g_pendAct[g_pendActN++] = { a, target, player, route, mode, skinInter, skinChr };
            Unlock();
        }
        if (!ok && mark >= 0) UnmarkSearch(mark, target);
        return ok;
    }

    bool Arm(uintptr_t node, uintptr_t mode, uintptr_t arg3, uintptr_t ctx, uintptr_t ent, uint32_t target)
    {
        if (!game::F().armFn) return false;
        if (OnGameThread()) return ArmNow(node, mode, arg3, ctx, ent, target);
        Lock();
        const bool room = g_pendArmN < 32;
        if (room) g_pendArm[g_pendArmN++] = { node, mode, arg3, ctx, ent, target };
        Unlock();
        return room;
    }

    // Everything queued was aimed at a world that has since been replaced.
    //
    // An arm and a drive both carry a raw component pointer, and after a
    // teleport the object behind it is freed. Checking the pointer does not
    // help: mem::Readable only proves the page is still mapped, and a freed
    // gimmick sits on a heap that very much is, so the check passes and the
    // game reads a null out of the wreckage. lsimo's log has it happening
    // inside the driver at +0x891EDC, four seconds after a 20 m jump, followed
    // by a call through a null function pointer that took the process. The
    // pending sends carry only entity ids, which are safer, but a recycled id
    // now names something else entirely, so those go too.
    void PendingCounts(int* act, int* arm, int* drive)
    {
        if (act)   *act   = g_pendActN;
        if (arm)   *arm   = g_pendArmN;
        if (drive) *drive = g_pendDrvN;
    }

    static bool PinNow(const PendPin& p)
    {
        const uintptr_t fnPin  = game::F().sendPin;
        const uintptr_t fnDest = game::F().sendDest;
        const uintptr_t fnNav  = game::F().setNavDest;
        if (!fnPin && !fnDest && !fnNav)
        {
            LOG_ERR("[mappin] no WorldMap pin/destination signatures resolved");
            return false;
        }
        const uintptr_t actor = game::ControlledActor();
        if (!actor)
        {
            LOG_ERR("[mappin] ControlledActor is null; cannot create map pin/destination");
            return false;
        }
        uintptr_t comps = 0, misc = 0, owner = 0, vt = 0;
        if (!mem::ReadPtr(actor + sig::kOff_Ent_Comps, &comps) || !comps ||
            !mem::ReadPtr(comps + sig::kOff_Comps_PinMisc, &misc) || !misc ||
            !mem::ReadPtr(misc + sig::kOff_PinMisc_Owner, &owner) || !owner ||
            !mem::ReadPtr(owner, &vt) || !mem::InImage(vt))
        {
            LOG_ERR("[mappin] failed walking actor->comps(+0x%X)->misc(+0x%X)->owner(+0x%X) from actor %p",
                    sig::kOff_Ent_Comps, sig::kOff_Comps_PinMisc, sig::kOff_PinMisc_Owner,
                    reinterpret_cast<void*>(actor));
            return false;
        }

        if (p.clearDestination)
        {
            if (!fnDest)
            {
                LOG_ERR("[mappin] cannot clear WorldMap destination: disable function not resolved");
                return false;
            }
            const float pos[3] = {};
            const uint8_t enable = 0;
            using FnSendSelfDestReq = void(__fastcall*)(void*, uint32_t, const float*, const uint8_t*);
            auto fn = reinterpret_cast<FnSendSelfDestReq>(fnDest);
            __try
            {
                fn(reinterpret_cast<void*>(owner), 0, pos, &enable);
                LOG("[mappin] cleared active WorldMap destination");
                return true;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                LOG_ERR("[mappin] SEH exception 0x%08X while clearing WorldMap destination", GetExceptionCode());
                return false;
            }
        }

        const float pos[3] = { p.x, p.y, p.z };
        uint8_t shape = 0, icon = 0, curShape = 0, curIcon = 0;
        if (mem::Read8(misc + 0x2F0, &curShape) && curShape < 14) shape = curShape;
        if (mem::Read8(misc + 0x2F1, &curIcon) && curIcon < 15)   icon = curIcon;
        const uint8_t isTrace = p.isTrace ? 1 : 0;

        bool pinOk = false, navOk = false, destOk = false;
        if (fnPin)
        {
            using FnSendCreatePinReq = void(__fastcall*)(
                void* owner, uint32_t unused, const uint64_t* key, const float* pos,
                const uint8_t* shape, const uint8_t* icon, const uint8_t* isTrace);
            auto fn = reinterpret_cast<FnSendCreatePinReq>(fnPin);
            const uint64_t pinKey = 0xFFFFFFFFFFFFFFFFULL;
            __try
            {
                fn(reinterpret_cast<void*>(owner), 0, &pinKey, pos, &shape, &icon, &isTrace);
                pinOk = true;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                LOG_ERR("[mappin] SEH exception 0x%08X in SendCreatePinReq at (%.1f, %.1f, %.1f)",
                        GetExceptionCode(), p.x, p.y, p.z);
            }
        }

        // Also set active navigation route / destination ("Definir destino")
        if (fnNav)
        {
            struct alignas(8) NavTargetDesc
            {
                uint64_t key = 0xFFFFFFFFFFFFFFFFULL;
                uint8_t  type = 0x16;
                uint8_t  pad[7] = {};
            };
            using FnSetNavDest = uint8_t(__fastcall*)(void* unused, const NavTargetDesc* desc, const float* pos);
            auto fn = reinterpret_cast<FnSetNavDest>(fnNav);
            const NavTargetDesc desc{};
            __try
            {
                navOk = fn(nullptr, &desc, pos) != 0;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                LOG_ERR("[mappin] SEH exception 0x%08X in SetWorldMapNavigationTarget at (%.1f, %.1f, %.1f)",
                        GetExceptionCode(), p.x, p.y, p.z);
            }
        }
        if (fnDest)
        {
            using FnSendSelfDestReq = void(__fastcall*)(
                void* owner, uint32_t unused, const float* pos, const uint8_t* enable);
            auto fn = reinterpret_cast<FnSendSelfDestReq>(fnDest);
            const uint8_t enable = 1;
            __try
            {
                fn(reinterpret_cast<void*>(owner), 0, pos, &enable);
                destOk = true;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                LOG_ERR("[mappin] SEH exception 0x%08X in SendCreateOrChangeSelfDestinationReq at (%.1f, %.1f, %.1f)",
                        GetExceptionCode(), p.x, p.y, p.z);
            }
        }

        LOG("[mappin] Pin+Dest: pin=%d nav=%d destReq=%d (shape=%u icon=%u trace=%u) at (%.1f, %.1f, %.1f) owner=%p",
            pinOk ? 1 : 0, navOk ? 1 : 0, destOk ? 1 : 0,
            static_cast<unsigned>(shape), static_cast<unsigned>(icon), static_cast<unsigned>(isTrace),
            p.x, p.y, p.z, reinterpret_cast<void*>(owner));
        return pinOk || navOk || destOk;
    }

    bool SetWorldMapPin(float x, float y, float z, uint8_t isTrace)
    {
        if (!game::F().sendPin && !game::F().sendDest && !game::F().setNavDest)
        {
            LOG_ERR("[mappin] SetWorldMapPin skipped: pin/dest functions not resolved");
            return false;
        }
        const PendPin p{ x, y, z, isTrace, false };
        if (OnGameThread()) return PinNow(p);
        Lock();
        const bool room = g_pendPinN < 8;
        if (room) g_pendPin[g_pendPinN++] = p;
        Unlock();
        return room;
    }

    bool ClearWorldMapDestination()
    {
        if (!game::F().sendDest)
        {
            LOG_ERR("[mappin] ClearWorldMapDestination skipped: disable function not resolved");
            return false;
        }
        const PendPin p{ 0.0f, 0.0f, 0.0f, 0, true };
        if (OnGameThread()) return PinNow(p);
        Lock();
        const bool room = g_pendPinN < 8;
        if (room) g_pendPin[g_pendPinN++] = p;
        Unlock();
        return room;
    }

    int DropPending()
    {
        Lock();
        const int n = g_pendActN + g_pendArmN + g_pendDrvN + g_pendPinN;
        g_pendActN = g_pendArmN = g_pendDrvN = g_pendPinN = 0;
        Unlock();
        // The searches those were are cancelled, so a body the player then
        // searches by hand is the player's.
        ClearSearchMarks();
        return n;
    }

    void Drain()
    {
        if (InterlockedCompareExchange(&g_draining, 1, 0) != 0) return;
        PendAct acts[64]; PendArm arms[32]; PendDrive drvs[32]; PendPin pins[8]; int an, rn, dn, pn;
        Lock();
        rn = g_pendArmN; memcpy(arms, g_pendArm, sizeof(PendArm) * rn); g_pendArmN = 0;
        an = g_pendActN; memcpy(acts, g_pendAct, sizeof(PendAct) * an); g_pendActN = 0;
        dn = g_pendDrvN; memcpy(drvs, g_pendDrv, sizeof(PendDrive) * dn); g_pendDrvN = 0;
        pn = g_pendPinN; memcpy(pins, g_pendPin, sizeof(PendPin) * pn); g_pendPinN = 0;
        PendDelete dels[16]; const int xn = g_pendDelN; memcpy(dels, g_pendDel, sizeof(PendDelete) * xn); g_pendDelN = 0;
        Unlock();
        for (int i = 0; i < xn; ++i) DeleteNow(dels[i]);
        for (int i = 0; i < rn; ++i) ArmNow(arms[i].node, arms[i].mode, arms[i].arg3, arms[i].ctx, arms[i].ent, arms[i].target);
        for (int i = 0; i < an; ++i) SendNow(acts[i].act, acts[i].eid, acts[i].player, acts[i].route, acts[i].mode,
                                             acts[i].skinInter, acts[i].skinChr);
        for (int i = 0; i < dn; ++i) DriveNow(drvs[i]);
        for (int i = 0; i < pn; ++i) PinNow(pins[i]);
        InterlockedExchange(&g_draining, 0);
    }

    // --- Personal Storage batch transfer -----------------------------------
    struct DepositState
    {
        bool active = false;
        bool fromChest = false;
        int  cat = 0;
        int  sub = 0;
        bool inFlight = false;
        int  flightSlot = -1;
        uint32_t flightIid = 0;
        long long flightQty = 0;
        DWORD flightSentAt = 0;
        int  moved = 0;
        int  failed = 0;
        int  consecErrors = 0;
        int  skippedLocked = 0;
        int  skippedKey = 0;
        uint32_t lastErr = 0;
        uint32_t completedSeq = 0;
        bool lastFromChest = false;
        int  lastMoved = 0;
        int  lastFailed = 0;
        int  lastSkippedLocked = 0;
        int  lastSkippedKey = 0;
        uint32_t lastCompletedErr = 0;
        int  lastCat = 0;
        int  lastSub = 0;
        std::vector<uint32_t> failedIids;
    };
    static DepositState g_dep;
    static StorageBagSummary g_bagSummary;
    static DWORD g_bagSummaryAt = 0;
    static bool  g_bagSummaryDirty = false;

    static void FinalizeDepositLocked(const char* reason)
    {
        g_dep.active = false;
        g_dep.inFlight = false;
        g_dep.flightSlot = -1;
        g_dep.flightIid = 0;
        g_dep.flightQty = 0;
        g_dep.lastFromChest = g_dep.fromChest;
        g_dep.lastCat = g_dep.cat;
        g_dep.lastSub = g_dep.sub;
        g_dep.lastMoved = g_dep.moved;
        g_dep.lastFailed = g_dep.failed;
        g_dep.lastSkippedLocked = g_dep.skippedLocked;
        g_dep.lastSkippedKey = g_dep.skippedKey;
        g_dep.lastCompletedErr = g_dep.lastErr;
        ++g_dep.completedSeq;
        g_dep.failedIids.clear();
        g_bagSummaryDirty = true;
        LOG("[storage] %s finished (%s): cat=%d sub=%d moved=%d failed=%d skippedLocked=%d skippedKey=%d lastErr=0x%X",
            g_dep.lastFromChest ? "withdraw" : "deposit", reason, g_dep.lastCat, g_dep.lastSub,
            g_dep.lastMoved, g_dep.lastFailed, g_dep.lastSkippedLocked, g_dep.lastSkippedKey, g_dep.lastCompletedErr);
    }

    bool RequestDepositSubcategory(int cat, int sub, bool fromChest)
    {
        const game::StorageSnapshot stor = game::ReadStorageSnapshot();
        if (!stor.personalOpen) return false;
        if (stor.bucketMode)
        {
            if (!game::F().clientMoveBucketItem || !game::F().bucketMoveTableGlobal ||
                stor.storageBucketIdx == UINT32_MAX)
            {
                LOG_ERR("[storage] RequestDepositSubcategory refused: Personal Storage bucket move unresolved");
                return false;
            }
        }
        else if (fromChest || !game::F().clientMoveToOtherInv)
        {
            LOG_ERR("[storage] RequestDepositSubcategory refused: external container move unavailable (fromChest=%u)",
                static_cast<unsigned>(fromChest));
            return false;
        }
        Lock();
        if (g_dep.active)
        {
            Unlock();
            return false;
        }
        g_dep.active = true;
        g_dep.fromChest = fromChest;
        g_dep.cat = cat;
        g_dep.sub = sub;
        g_dep.inFlight = false;
        g_dep.flightSlot = -1;
        g_dep.flightIid = 0;
        g_dep.flightQty = 0;
        g_dep.flightSentAt = 0;
        g_dep.moved = 0;
        g_dep.failed = 0;
        g_dep.consecErrors = 0;
        g_dep.skippedLocked = 0;
        g_dep.skippedKey = 0;
        g_dep.lastErr = 0;
        g_dep.failedIids.clear();
        Unlock();
        LOG("[storage] %s queued: cat=%d sub=%d bucketMode=%u bIdx=%u dstKey=0x%llX",
            fromChest ? "withdraw" : "deposit", cat, sub, static_cast<unsigned>(stor.bucketMode),
            static_cast<unsigned>(stor.storageBucketIdx), static_cast<unsigned long long>(stor.dstUniqueKey));
        return true;
    }

    StorageDepositStatus GetStorageDepositStatus()
    {
        StorageDepositStatus out;
        Lock();
        out.active = g_dep.active;
        out.fromChest = g_dep.fromChest;
        out.cat = g_dep.cat;
        out.sub = g_dep.sub;
        out.moved = g_dep.moved;
        out.failed = g_dep.failed;
        out.skippedLocked = g_dep.skippedLocked;
        out.skippedKey = g_dep.skippedKey;
        out.lastErr = g_dep.lastErr;
        out.completedSeq = g_dep.completedSeq;
        out.lastFromChest = g_dep.lastFromChest;
        out.lastMoved = g_dep.lastMoved;
        out.lastFailed = g_dep.lastFailed;
        out.lastSkippedLocked = g_dep.lastSkippedLocked;
        out.lastSkippedKey = g_dep.lastSkippedKey;
        out.lastCompletedErr = g_dep.lastCompletedErr;
        out.lastCat = g_dep.lastCat;
        out.lastSub = g_dep.lastSub;
        Unlock();
        return out;
    }

    StorageBagSummary GetStorageBagSummary()
    {
        Lock();
        const StorageBagSummary out = g_bagSummary;
        Unlock();
        return out;
    }

    // Resolves a runtime inventory row id for Personal Storage categorization and
    // transfers. Falls back to live iteminfo string-key lookup + ItemDb::BindLiveRow
    // so lazily-built row == -1 DLC items (e.g. the 4 DLC insects) resolve even if
    // ProbeItemTable ran before they were built. Rate-limits warnings so unresolved
    // rows are never skipped silently.
    static const Item* ResolveStorageItem(uint16_t tid, const char* context)
    {
        if (const Item* it = ItemDb::ByRow(tid))
            return it;
        char keyBuf[96] = {};
        if (game::ItemKeyForType(tid, keyBuf, sizeof keyBuf))
        {
            if (const Item* it = ItemDb::BindLiveRow(tid, keyBuf))
                return it;
            if (Settings::Get().debugLog)
            {
                static std::mutex s_discStorageMu;
                static std::unordered_set<std::string> s_discStorageSeen;
                std::string sig = std::to_string(tid) + "|" + keyBuf;
                bool emit = false;
                {
                    std::lock_guard<std::mutex> lk(s_discStorageMu);
                    if (s_discStorageSeen.size() < 4096 && s_discStorageSeen.insert(std::move(sig)).second)
                        emit = true;
                }
                if (emit)
                    LOG("[discover] storage tid=%u key=%s", static_cast<unsigned>(tid), keyBuf);
            }
        }
        static struct WarnSlot { uint16_t tid = 0; DWORD at = 0; } s_warn[16];
        const DWORD now = GetTickCount();
        WarnSlot* slot = nullptr;
        for (WarnSlot& w : s_warn)
        {
            if (w.tid == tid) { slot = &w; break; }
            if (!slot && w.tid == 0) slot = &w;
        }
        if (!slot) slot = &s_warn[tid & 15u];
        if (slot->tid != tid || (now - slot->at) >= 30000u)
        {
            slot->tid = tid;
            slot->at = now;
            LOG_ERR("[storage] %s skipped unresolved item row %u (tableState=%d, liveKey=%s)",
                    context ? context : "storage",
                    static_cast<unsigned>(tid),
                    game::ItemTableState(),
                    keyBuf[0] ? keyBuf : "<unreadable>");
        }
        return nullptr;
    }

    static void RecordSubcatEntry(StorageSubcatCount& dst, const Item& it, uintptr_t addr, bool protectKeys)
    {
        if (protectKeys && Checklist::IsProtectedKeyItem(it)) ++dst.keyProtected;
        else if (game::IsSlotLocked(addr)) ++dst.locked;
        else ++dst.transferable;
    }

    static void PublishBagSummary(const game::InvEntry* entries, int total, uint32_t storageBucketIdx)
    {
        StorageBagSummary sum;
        sum.valid = true;
        sum.canWithdraw = (storageBucketIdx != UINT32_MAX);
        for (int i = 0; i < total; ++i)
        {
            const game::InvEntry& e = entries[i];
            const bool inBag = (e.bucket == static_cast<int>(kInv_BagBucket));
            const bool inChest = (storageBucketIdx != UINT32_MAX && e.bucket == static_cast<int>(storageBucketIdx));
            if (!inBag && !inChest) continue;
            const Item* it = ResolveStorageItem(e.tid, "summary");
            if (!it) continue;
            const int cat = static_cast<int>(Checklist::CategoryOf(*it));
            const int sub = Checklist::SubCategoryOf(*it);
            if (cat < 0 || cat >= 16 || sub < 0 || sub >= 8) continue;
            if (inBag) RecordSubcatEntry(sum.counts[cat][sub], *it, e.addr, true);
            else       RecordSubcatEntry(sum.chestCounts[cat][sub], *it, e.addr, false);
        }
        Lock();
        g_bagSummary = sum;
        g_bagSummaryAt = GetTickCount();
        g_bagSummaryDirty = false;
        Unlock();
    }

    static void PumpStorageDeposit()
    {
        if (!OnGameThread()) return;
        const game::StorageSnapshot stor = game::ReadStorageSnapshot();
        const DWORD now = GetTickCount();

        Lock();
        const bool active = g_dep.active;
        const bool fromChest = g_dep.fromChest;
        const int targetCat = g_dep.cat;
        const int targetSub = g_dep.sub;
        const bool waitingFlight = g_dep.inFlight;
        const int flightSlot = g_dep.flightSlot;
        const uint32_t flightIid = g_dep.flightIid;
        const long long flightQty = g_dep.flightQty;
        const DWORD flightAt = g_dep.flightSentAt;
        const bool needScan = active || g_bagSummaryDirty || !g_bagSummary.valid || (now - g_bagSummaryAt >= 200);
        if (!stor.personalOpen)
        {
            if (g_dep.active) FinalizeDepositLocked("storage closed");
            g_bagSummary = StorageBagSummary{};
            g_bagSummaryAt = 0;
            g_bagSummaryDirty = false;
            Unlock();
            return;
        }
        Unlock();

        if (!needScan) return;

        const uintptr_t me = game::ControlledActor();
        const uintptr_t holder = me ? game::Holder(me) : 0;
        if (!me || !holder)
        {
            Lock();
            if (g_dep.active) FinalizeDepositLocked("no holder");
            g_bagSummary = StorageBagSummary{};
            g_bagSummaryAt = 0;
            g_bagSummaryDirty = false;
            Unlock();
            return;
        }

        const uint32_t chestBucketIdx = stor.bucketMode ? stor.storageBucketIdx : UINT32_MAX;
        std::vector<game::InvEntry> entries(2048);
        const int total = game::HolderEntries(holder, entries.data(), static_cast<int>(entries.size()));
        PublishBagSummary(entries.data(), total, chestBucketIdx);

        if (!active) return;

        const int srcBucketIdx = fromChest ? static_cast<int>(chestBucketIdx) : static_cast<int>(kInv_BagBucket);
        if (srcBucketIdx < 0)
        {
            Lock();
            if (g_dep.active) FinalizeDepositLocked("no storage bucket");
            Unlock();
            return;
        }

        if (waitingFlight)
        {
            bool stillSame = false;
            for (int i = 0; i < total; ++i)
            {
                const game::InvEntry& e = entries[i];
                if (e.bucket == srcBucketIdx && e.slot == flightSlot &&
                    e.iid == flightIid && e.count == flightQty)
                {
                    stillSame = true;
                    break;
                }
            }
            if (stillSame)
            {
                const DWORD elapsed = GetTickCount() - flightAt;
                if (elapsed < 250) return;
                Lock();
                if (g_dep.active)
                {
                    g_dep.inFlight = false;
                    ++g_dep.failed;
                    g_dep.failedIids.push_back(flightIid);
                }
                Unlock();
            }
            else
            {
                Lock();
                if (g_dep.active)
                {
                    g_dep.inFlight = false;
                    ++g_dep.moved;
                    g_dep.consecErrors = 0;
                }
                Unlock();
            }
        }

        Lock();
        if (!g_dep.active) { Unlock(); return; }
        const std::vector<uint32_t> failedCopy = g_dep.failedIids;
        Unlock();

        int lockedCount = 0;
        int keyCount = 0;
        int candSlot = -1;
        uint16_t candTid = 0;
        uint32_t candIid = 0;
        long long candQty = 0;
        uintptr_t candAddr = 0;

        for (int i = 0; i < total; ++i)
        {
            const game::InvEntry& e = entries[i];
            if (e.bucket != srcBucketIdx) continue;
            const Item* it = ResolveStorageItem(e.tid, "transfer");
            if (!it) continue;
            if (static_cast<int>(Checklist::CategoryOf(*it)) != targetCat) continue;
            if (Checklist::SubCategoryOf(*it) != targetSub) continue;
            if (!fromChest && Checklist::IsProtectedKeyItem(*it)) { ++keyCount; continue; }
            if (game::IsSlotLocked(e.addr)) { ++lockedCount; continue; }
            bool wasFailed = false;
            for (uint32_t fid : failedCopy) if (fid == e.iid) { wasFailed = true; break; }
            if (wasFailed) continue;
            if (candSlot < 0)
            {
                candSlot = e.slot;
                candTid = e.tid;
                candIid = e.iid;
                candQty = e.count;
                candAddr = e.addr;
            }
        }

        if (candSlot < 0)
        {
            game::InventoryRefresh(me, true);
            Lock();
            if (g_dep.active)
            {
                g_dep.skippedLocked = lockedCount;
                g_dep.skippedKey = keyCount;
                FinalizeDepositLocked("done");
            }
            Unlock();
            return;
        }

        uint32_t err = 0;
        bool movedOk = false;
        if (stor.bucketMode)
        {
            uint16_t subKey = 0;
            mem::Read16(candAddr + ml::sig::kOff_Slot_SubKey, &subKey);
            movedOk = game::CallMovePersonalStorageItem(
                static_cast<uint16_t>(candSlot), candQty, candTid, subKey, !fromChest, &err);
        }
        else
        {
            const uint16_t bagBucketType = game::BagBucketType();
            movedOk = game::CallMoveToOtherInventory(
                stor.dstUniqueKey, bagBucketType, static_cast<uint16_t>(candSlot), 0xFFFF, &err);
        }

        Lock();
        if (g_dep.active)
        {
            g_dep.skippedLocked = lockedCount;
            g_dep.skippedKey = keyCount;
            if (movedOk)
            {
                g_dep.inFlight = true;
                g_dep.flightSlot = candSlot;
                g_dep.flightIid = candIid;
                g_dep.flightQty = candQty;
                g_dep.flightSentAt = GetTickCount();
            }
            else
            {
                g_dep.lastErr = err;
                ++g_dep.failed;
                ++g_dep.consecErrors;
                g_dep.failedIids.push_back(candIid);
                if (g_dep.consecErrors >= 3)
                {
                    Unlock();
                    game::InventoryRefresh(me, true);
                    Lock();
                    if (g_dep.active) FinalizeDepositLocked("error limit");
                }
            }
        }
        Unlock();
    }

    // One line holding everything a reproduction needs: which descriptor, how
    // big the payload is, and the payload itself.
    static void LogPayload(const char* why, uint16_t id, uint16_t size, uintptr_t buf)
    {
        const DescName* d = DescById(id);
        char hex[3 * 32 + 1] = {}; int p = 0;
        const int n8 = size > 32 ? 32 : static_cast<int>(size);
        for (int i = 0; i < n8; ++i)
        {
            uint8_t b = 0;
            if (!mem::Read8(buf + i, &b)) break;
            p += snprintf(hex + p, sizeof hex - p, i ? " %02X" : "%02X", b);
        }
        uint32_t eid = 0; mem::Read32(buf + 4, &eid);
        LOG("[probe] %s: 0x%04X size %u %s | %s | raw u32 at +4 %08X",
            why, id, size, d ? d->cls.c_str() : "not in the descriptor map", hex, eid);
    }

    void SpyEnqueue(uintptr_t ev)
    {
        if (!ev) return;
        if (static_cast<DWORD>(InterlockedCompareExchange(&g_sendTid, 0, 0)) == GetCurrentThreadId()) return; // ours
        uint32_t who = 0, rt = 0;
        if (!mem::Read32(ev + kOff_Ev_Player, &who) || !mem::Read32(ev + kOff_Ev_Route, &rt)) return;

        // Detect opening a merchant/NPC store dialog (0x07FC on 1.0.0.4090, resolved dynamically).
        // Raised with world/actor tag (e.g. who=B0100002), not kTagPlayer (0xA0).
        if (g_openStoreId)
        {
            uintptr_t payload = 0; uint16_t size = 0, id = 0; uint32_t npcEid = 0;
            if (mem::ReadPtr(ev + kOff_Ev_Buffer, &payload) &&
                mem::Read16(ev + kOff_Ev_Size, &size) && size == 15 &&
                mem::Read16(payload, &id) && id == g_openStoreId &&
                mem::Read32(payload + 0x0B, &npcEid) && (npcEid >> 24) == 0xB0)
            {
                ml::loot::hooks::NoteActiveStoreEid(npcEid);
                if (Settings::Get().debugLog)
                    LOG("[sell] store opened: npc %08X (event 0x%04X)", npcEid, g_openStoreId);
            }
        }

        // A vein that takes the break pair raises the drop event within a frame
        // or two, naming the entity that broke. A node that ignores the pair
        // raises nothing, and that silence is the only thing that separates a
        // dropped ore chunk from the vein that spawned it. Read on every event
        // rather than only in a debug session, because the break review in the
        // engine depends on it. The id is resolved by class name once, since
        // ids drift between builds; the payload holds the broken entity at +3,
        // the player at +7.
        {
            static uint16_t s_dropId = 0;
            static bool s_looked = false;
            if (!s_looked && !g_descMap.empty())
            {
                s_looked = true;
                for (const DescName& d : g_descMap)
                    if (d.cls.find("TrocTrDropItemOnGimmickBreakOnceTimer") != std::string::npos) { s_dropId = d.id; break; }
            }
            uintptr_t payload = 0; uint16_t size = 0, id = 0;
            if (s_dropId &&
                mem::ReadPtr(ev + kOff_Ev_Buffer, &payload) &&
                mem::Read16(ev + kOff_Ev_Size, &size) && size >= 7 &&
                mem::Read16(payload, &id) && id == s_dropId)
            {
                uint32_t broke = 0;
                if (mem::Read32(payload + 3, &broke) && broke) ml::loot::NoteBreakDrop(broke);
                // A companion breaking something is the one thing the bag
                // sweep in the engine exists for: what it drops can reach the
                // bag with no pick-up to hang a window on. A mercenary raised
                // three of these in Seth's session of 11 September 2026 and no
                // pick-up at all. The sweep judges the bag only near one, so a
                // purchase, a craft or a storage withdrawal with a mercenary
                // merely standing about is never read as its loot. Issue #192.
                const uint32_t self = ml::loot::hooks::PlayerEidFromGame();
                const bool notMe = self ? who != self : (who >> 24) != game::kTagPlayer;
                AcquireSRWLockExclusive(&g_breakLock);
                g_breaks[g_breakNext] = { who, static_cast<unsigned long>(GetTickCount()) | 1ul, !notMe };
                g_breakNext = (g_breakNext + 1) % 16;
                ReleaseSRWLockExclusive(&g_breakLock);
                if (notMe)
                {
                    const bool merc = (who >> 24) == game::kTagPlayer;
                    InterlockedExchange(&g_companionBreakAt, static_cast<LONG>(GetTickCount()));
                    if (merc) InterlockedExchange(&g_mercenaryBreakAt, static_cast<LONG>(GetTickCount()));
                    LOG("[pet] %08X (%s) broke %08X; the companion sweep compares the bag around it",
                        who, merc ? "a hired companion" : "another actor", broke);
                }
            }
        }
        // Skinning knowledge, issue #70. A hand skin makes the game raise
        // TrocTrInteractionRewardOnceTimer with the interaction key at +3 and
        // the creature's character key at +7; a skin the mod does never gets
        // one. Sending it ourselves needs that character key, which nothing on
        // the actor has yielded (#39). So record who raised it and from where:
        // the function that fills +7 reads the key from somewhere, and a stack
        // names that function. Six a session, written whatever the log level.
        {
            static uint16_t s_rewardId = 0;
            static bool s_rewardLooked = false;
            if (!s_rewardLooked && !g_descMap.empty())
            {
                s_rewardLooked = true;
                for (const DescName& d : g_descMap)
                    if (d.cls.find("TrocTrInteractionRewardOnceTimer") != std::string::npos) { s_rewardId = d.id; break; }
                LOG("[reward] interaction reward descriptor is 0x%04X", s_rewardId);
            }
            uintptr_t payload = 0; uint16_t size = 0, id = 0;
            if (s_rewardId &&
                mem::ReadPtr(ev + kOff_Ev_Buffer, &payload) &&
                mem::Read16(ev + kOff_Ev_Size, &size) && size >= 11 &&
                mem::Read16(payload, &id) && id == s_rewardId)
            {
                uint32_t inter = 0, chr = 0, with = 0;
                mem::Read32(payload + 3, &inter);
                mem::Read32(payload + 7, &chr);
                if (size >= 15) mem::Read32(payload + 11, &with);
                const Creature* cr = CreatureDb::ByCharacterKey(chr);
                LOG("[reward] raised by %08X route %08X thread %lu: interaction %u, character %u (%s), %u bytes, entity %08X",
                    who, rt, GetCurrentThreadId(), inter, chr, cr ? cr->name.c_str() : "not in the creature table", size, with);
                void* frames[28] = {};
                const USHORT n = RtlCaptureStackBackTrace(0, 28, frames, nullptr);
                const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
                char line[28 * 20 + 1] = {}; int p = 0;
                for (USHORT i = 0; i < n && p < static_cast<int>(sizeof line) - 20; ++i)
                {
                    const uintptr_t a = reinterpret_cast<uintptr_t>(frames[i]);
                    if (mem::InImage(a)) p += snprintf(line + p, sizeof line - p, " +%llX", static_cast<unsigned long long>(a - base));
                    else p += snprintf(line + p, sizeof line - p, " ?%llX", static_cast<unsigned long long>(a));
                }
                LOG("[reward] stack:%s", line);
            }
        }
        // The three event kinds a vein's break could travel on, named whoever
        // raised them. Not filtered by owner tag: a gimmick retiring itself is
        // tagged world, not player, which is why no such event had ever reached
        // a log. A budget per kind so a flood of drops cannot crowd out the one
        // removal event we are looking for.
        //
        // Only what the game raises reaches here. hkEnqueue in hooks.cpp skips
        // this whole function while t_selfSend is set, and BreakNow sets it
        // around its own enqueue, so a vein the mod breaks logs nothing. These
        // lines appear when the player swings a pickaxe, not when auto-loot
        // works, which is what makes a manual-mining capture the useful one.
        if (Settings::Get().debugLog)
        {
            uintptr_t payload = 0; uint16_t payloadSize = 0, eventId = 0;
            if (mem::ReadPtr(ev + kOff_Ev_Buffer, &payload) &&
                mem::Read16(ev + kOff_Ev_Size, &payloadSize) && payloadSize >= 3 &&
                mem::Read16(payload, &eventId))
            {
                const DescName* named = DescById(eventId);
                if (named)
                {
                    static const char* kinds[] = {
                        "TrocTrDropItemOnGimmickBreakOnceTimer",
                        "TrocTrGimmickLogoutSelfByBreakReq",
                        "TrocTrGimmickBranchStateReq",
                        // Not a Gimmick* name, so the first sweep of the binary
                        // missed it: a vein is a scene object as well as a
                        // gimmick, and this is the other transition its break
                        // could travel on. 0x0B60 in build 2.01.00.
                        "TrocTrBreakSceneObjectReq"
                    };
                    static volatile LONG counts[4] = {};
                    for (int kind = 0; kind < 4; ++kind)
                    {
                        if (named->cls.find(kinds[kind]) == std::string::npos) continue;
                        const LONG ordinal = InterlockedIncrement(&counts[kind]);
                        if (ordinal <= 64)
                        {
                            LOG("[ore-review] kind %d sample %ld tick %lu who %08X route %08X thread %lu",
                                kind, ordinal, GetTickCount(), who, rt, GetCurrentThreadId());
                            LogPayload("native break-related event", eventId, payloadSize, payload);
                        }
                        break;
                    }
                }
            }
        }
        // Anything the game raised about itself rather than about the player
        // has already been named above if it is one of the break-related kinds.
        //
        // Everything past this line is about the player, and that has hidden
        // more than one answer. A gimmick acting on itself is tagged world, so
        // the ore vein's own removal never reached a log, and neither does
        // whatever a well raises when the bucket comes up full: four minutes of
        // watching produced nothing, which looked like proof no event existed.
        // It was proof of this filter.
        //
        // So name a world-raised descriptor before dropping it. Three sightings
        // each and forty distinct ids for the session, with the payload on the
        // first sighting only, which is enough to tell what the game did without
        // burying the log in scenery chatter.
        // Issue #32 capture. Everything the PLAYER raises that is not one of
        // the three kinds this mod sends: a discard, a drop, a use, a pick up
        // done by hand in the inventory screen all arrive here tagged player
        // and were never logged. Three sightings per id, sixty ids, payload
        // every time; the payload is what a discard request's layout will be
        // read from.
        if (Settings::Get().debugLog && (who >> 24) == game::kTagPlayer)
        {
            uintptr_t payload = 0; uint16_t payloadSize = 0, eventId = 0;
            if (mem::ReadPtr(ev + kOff_Ev_Buffer, &payload) &&
                mem::Read16(ev + kOff_Ev_Size, &payloadSize) && payloadSize >= 3 &&
                mem::Read16(payload, &eventId))
            {
                bool ours = false;
                for (const auto& row : g_desc) if (row.id == eventId) ours = true;
                if (!ours)
                {
                    struct PSlot { volatile LONG id; volatile LONG seen; };
                    static PSlot pslots[60] = {};
                    int at = -1;
                    for (int i = 0; i < 60; ++i)
                    {
                        const LONG cur = InterlockedCompareExchange(&pslots[i].id, 0, 0);
                        if (cur == eventId) { at = i; break; }
                        if (cur == 0 && InterlockedCompareExchange(&pslots[i].id, eventId, 0) == 0) { at = i; break; }
                    }
                    if (at >= 0 && InterlockedIncrement(&pslots[at].seen) <= 3)
                    {
                        const DescName* named = DescById(eventId);
                        LOG("[player-event] 0x%04X size %u from %08X route %08X sample %ld (%s)", eventId, payloadSize, who, rt,
                            static_cast<long>(pslots[at].seen), named ? named->cls.c_str() : "not in the known map");
                        LogPayload("player-raised event", eventId, payloadSize, payload);
                    }
                }
            }
        }
        // A pick up raised by anything that is not you: a pet, a companion.
        // Handed to the engine, which judges what lands. Issue #32.
        //
        // The tag is not the test. A mercenary is player-tagged, 0xA0 like the
        // player's own identity, and only its id differs: A0100004 beside
        // A0100001 in Seth's session of 11 September 2026, where it raised
        // twelve events including three drop-on-break and the filter saw none
        // of them. Judging by tag alone meant every companion in that class
        // read as the player and nothing it did could ever be filtered.
        const uint32_t self = ml::loot::hooks::PlayerEidFromGame();
        const bool notMe = self ? who != self : (who >> 24) != game::kTagPlayer;
        if (notMe)
        {
            uintptr_t payload = 0; uint16_t payloadSize = 0, eventId = 0; uint32_t item = 0;
            if (mem::ReadPtr(ev + kOff_Ev_Buffer, &payload) &&
                mem::Read16(ev + kOff_Ev_Size, &payloadSize) && payloadSize >= 7 &&
                mem::Read16(payload, &eventId))
            {
                // The pick up carries a mode byte at +3 and the item at +4;
                // the search is the target alone at +3.
                const bool pickup = eventId == g_desc[1].id && payloadSize >= 8 && mem::Read32(payload + 4, &item);
                const bool search = !pickup && eventId == g_desc[0].id && mem::Read32(payload + 3, &item);
                if (pickup || search)
                {
                    AcquireSRWLockExclusive(&g_ringLock);
                    const LONG n = g_petN;
                    if (n < 32) { g_pet[n] = { who, item, GetTickCount(), search }; g_petN = n + 1; }
                    ReleaseSRWLockExclusive(&g_ringLock);
                }
                if (search)
                {
                    InterlockedExchange(&g_petSearchAt, static_cast<LONG>(GetTickCount()));
                    AcquireSRWLockExclusive(&g_searchedLock);
                    g_petSearched[g_petSearchedNext] = { item, GetTickCount() };
                    g_petSearchedNext = (g_petSearchedNext + 1) % 32;
                    ReleaseSRWLockExclusive(&g_searchedLock);
                }
                if ((who >> 24) == game::kTagPlayer) InterlockedExchange(&g_mercenaryAt, static_cast<LONG>(GetTickCount()));
                // Anything at all from a companion says one is out and doing
                // something. A mercenary breaking a rock raises a drop event
                // and no pick-up, so the bag can rise with nothing here to
                // hang a window on; the engine sweeps for that instead.
                InterlockedExchange(&g_companionAt, static_cast<LONG>(GetTickCount()));
            }
        }
        // The same, logged: sixty lines, every one with the raiser, so a pet
        // looting ten things shows ten lines and not three.
        if (Settings::Get().debugLog && (who >> 24) != game::kTagPlayer)
        {
            uintptr_t payload = 0; uint16_t payloadSize = 0, eventId = 0;
            if (mem::ReadPtr(ev + kOff_Ev_Buffer, &payload) &&
                mem::Read16(ev + kOff_Ev_Size, &payloadSize) && payloadSize >= 3 &&
                mem::Read16(payload, &eventId))
            {
                const DescName* named = DescById(eventId);
                const bool pickupish = eventId == g_desc[1].id ||
                    (named && (named->cls.find("PickUp") != std::string::npos || named->cls.find("AutoPickUp") != std::string::npos));
                static volatile LONG s_petLines = 0;
                if (pickupish && InterlockedIncrement(&s_petLines) <= 60)
                {
                    uint32_t item = 0; mem::Read32(payload + 4, &item);
                    LOG("[nonplayer-pickup] 0x%04X from %08X route %08X item %08X (%s)", eventId, who, rt, item,
                        named ? named->cls.c_str() : "unnamed");
                    LogPayload("non-player pick up", eventId, payloadSize, payload);
                }
            }
        }
        if (Settings::Get().debugLog && (who >> 24) != game::kTagPlayer)
        {
            uintptr_t payload = 0; uint16_t payloadSize = 0, eventId = 0;
            if (mem::ReadPtr(ev + kOff_Ev_Buffer, &payload) &&
                mem::Read16(ev + kOff_Ev_Size, &payloadSize) && payloadSize >= 3 &&
                mem::Read16(payload, &eventId))
            {
                struct Slot { volatile LONG id; volatile LONG seen; };
                static Slot slots[40] = {};
                const LONG want = static_cast<LONG>(eventId) + 1;   // 0 means the slot is free
                for (int i = 0; i < 40; ++i)
                {
                    const LONG had = InterlockedCompareExchange(&slots[i].id, want, 0);
                    if (had != 0 && had != want) continue;
                    const LONG n = InterlockedIncrement(&slots[i].seen);
                    if (n <= 3)
                    {
                        const DescName* nm = DescById(eventId);
                        LOG("[world] event 0x%04X size %u from %08X sample %ld (%s)", eventId, payloadSize,
                            who, n, nm ? nm->cls.c_str() : "unnamed");
                        if (n == 1) LogPayload("world event", eventId, payloadSize, payload);
                    }
                    break;
                }
            }
        }
        if ((who >> 24) != game::kTagPlayer) return;
        // The route follows the game, not the first event it raised. It was
        // learned once per process, and starting a new game hands the player
        // a new one: Sov1737's log of 24 September 2026 has the game raising
        // his events on 9020152A from 10:36 on while every send still carried
        // 90100000, and for three hours about half of what the mod asked for
        // was ignored, until a restart took the same room's coins and swords
        // on the first send. Every player-tagged raiser in every log on hand,
        // mercenaries included, carries its session's route, and a pet is
        // world-tagged with a route of its own, so the latest one seen here
        // is the one to send on.
        if (rt && (!RouteKnown() || rt != Route()))
        {
            const uint32_t was = Route();
            const bool first = !RouteKnown();
            InterlockedExchange(&g_route, static_cast<LONG>(rt));
            InterlockedExchange(&g_routeKnown, 1);
            static volatile LONG s_changes = 0;
            if (first) LOG("[route] learned from the game: player %08X route %08X", who, rt);
            else if (InterlockedIncrement(&s_changes) <= 20)
                LOG("[route] the game now raises the player's events on route %08X, not %08X (player %08X); sends follow it",
                    rt, was, who);
        }
        // What did the player just do by hand? Same payload layout as ours.
        uintptr_t buf = 0; uint16_t size = 0;
        if (!mem::ReadPtr(ev + kOff_Ev_Buffer, &buf) || !mem::Read16(ev + kOff_Ev_Size, &size) || size < 7) return;
        uint16_t id = 0; uint8_t b3 = 0; uint32_t target = 0;
        if (!mem::Read16(buf, &id) || !mem::Read8(buf + 3, &b3)) return;
        Action act; bool known = false;
        if (id == g_desc[Row(Action::Take)].id && size >= 8)
        {
            known = mem::Read32(buf + 4, &target);
            act = (b3 == 0x05) ? Action::Gather : Action::Take;
            // 0x00 and 0x05 are the two the mod sends. Anything else on this
            // descriptor is a sub-action it has never seen, which is the shape
            // mining an uncracked vein would most likely take.
            if (b3 != 0x00 && b3 != 0x05 && Settings::Get().debugLog && ProbeFirstTime(id, b3))
                LogPayload("pick-up descriptor, unfamiliar sub-action", id, size, buf);
        }
        else if (id == g_desc[Row(Action::Catch)].id)          { known = mem::Read32(buf + 3, &target); act = Action::Catch; }
        else if (id == g_desc[Row(Action::Search)].id)         { known = mem::Read32(buf + 3, &target); act = Action::Search; }
        if (!known)
        {
            // Something the player did that the mod has no name for.
            if (Settings::Get().debugLog && ProbeFirstTime(id, b3))
                LogPayload("descriptor the mod does not use", id, size, buf);
            return;
        }
        if ((target >> 24) != game::kTagWorld) return;
        AcquireSRWLockExclusive(&g_ringLock);
        const LONG n = g_seenN;
        if (n < 32) { g_seen[n] = { target, act, GetTickCount() }; g_seenN = n + 1; }
        ReleaseSRWLockExclusive(&g_ringLock);
    }

    int DrainSeen(Seen* out, int max)
    {
        AcquireSRWLockExclusive(&g_ringLock);
        const LONG n = g_seenN;
        const int k = n < max ? static_cast<int>(n) : max;
        for (int i = 0; i < k; ++i) out[i] = g_seen[i];
        g_seenN = 0;
        ReleaseSRWLockExclusive(&g_ringLock);
        return k;
    }
}

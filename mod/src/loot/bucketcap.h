#pragma once
#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstring>

#include "signatures.h"

// Native backpack (Bucket 0) and confirmed storage chest capacity cap logic.
// Kept header-only so both the runtime hooks and ml_tests can share the exact
// same bounds, allow-list, fixed-chest exceptions, and +0x18 preservation
// guarantees.
namespace ml::loot
{
    inline constexpr int kMinBagSlots      = 240;
    inline constexpr int kMinStorageSlots  = 100;
    inline constexpr int kMaxNativeSlotCap = ml::sig::kInv_MaxNativeSlots; // 1460 (0x5B4)
    inline constexpr unsigned kOff_Bucket_ReqExpands = 0x16; // u16, raw requested expands (+= delta in ApplyInventoryExpand)
    inline constexpr unsigned kOff_Bucket_SetExpands = 0x1A; // u16, set-expand value (SetInventoryExpand)
    inline constexpr uint16_t kMaxPlausibleExpands   = 4096; // values above this indicate uint16 underflow (~64k)

    struct ExpandRestorePlan
    {
        bool     shouldRestore  = false;
        uint16_t restoreCap     = 0;
        bool     corruptExpands = false;
        bool     usedDerived    = false;
    };

    // Returns the authoritative vanilla expansion count for a bucket:
    //  - On server holders (ServerApplyExpandMem / ApplyInventoryExpand /
    //    ServerExpandInvItem / HolderExpandInv / HolderExpandSlotNoLock),
    //    +0x18 (savedExpands) is the exact clamped applied expansion sum while
    //    +0x1A (setExpands) is 0.
    //  - On client holders synced via SetInventoryExpand, +0x1A holds the
    //    synced base expansion while subsequent HolderExpandInv adds to +0x18.
    //  - Corrupted +0x18 (> kMaxPlausibleExpands) is returned verbatim so
    //    corruption detection is never masked.
    inline uint16_t EffectiveBucketExpands(uint16_t savedExpands, uint16_t setExpands = 0)
    {
        if (savedExpands > kMaxPlausibleExpands)
            return savedExpands;
        if (setExpands > 0 && setExpands <= kMaxPlausibleExpands)
        {
            const uint32_t sum = static_cast<uint32_t>(savedExpands) + static_cast<uint32_t>(setExpands);
            return (sum <= 0xFFFFu) ? static_cast<uint16_t>(sum) : savedExpands;
        }
        return savedExpands;
    }

    // Chooses the vanilla cap baseline to store in VanillaBucketCapCache.
    // Prefers authoritative `min(baseSlots + currentExpands, maxCap)` whenever
    // `hasBaseSlots` is true and expands are not corrupt; never records a cap
    // exceeding `maxCap` (when `maxCap > 0`) so inflated caps cannot poison
    // the baseline cache. Returns false if no safe vanilla cap can be recorded.
    inline bool ComputeSafeVanillaBaseline(uint16_t observedCap,
                                           uint16_t currentExpands,
                                           bool hasBaseSlots,
                                           uint16_t baseSlots,
                                           uint16_t maxCap,
                                           uint16_t* outVanillaCap)
    {
        if (!outVanillaCap) return false;
        if (hasBaseSlots && baseSlots > 0 && currentExpands <= kMaxPlausibleExpands)
        {
            uint32_t derived = static_cast<uint32_t>(baseSlots) + static_cast<uint32_t>(currentExpands);
            if (maxCap > 0 && derived > static_cast<uint32_t>(maxCap))
                derived = static_cast<uint32_t>(maxCap);
            if (derived > 0 && derived <= 0xFFFFu)
            {
                *outVanillaCap = static_cast<uint16_t>(derived);
                return true;
            }
        }
        if (observedCap == 0) return false;
        if (maxCap > 0 && observedCap > maxCap) return false;
        *outVanillaCap = observedCap;
        return true;
    }

    // Plans whether Bucket::cap (+0x14) must be temporarily restored to its true
    // unmodded vanilla cap before calling any game expansion routine
    // (ClampExpandDelta 0x14D6C04F0 / ServerExpandInvItem 0x142FB6000 / etc.).
    // Authoritative precedence: when `hasBaseSlots` is true and expands are not
    // corrupt, `derivedVanilla = min(baseSlots + currentExpands, maxCap)` always
    // takes precedence over `savedVanillaCap` so a stale or poisoned cache entry
    // can never override the true vanilla cap. `savedVanillaCap` is used strictly
    // as a fallback when `hasBaseSlots` is unavailable or `corruptExpands` is true.
    inline ExpandRestorePlan PlanVanillaCapRestoreForExpand(uint16_t currentCap,
                                                            uint16_t currentExpands,
                                                            bool hasSavedVanilla,
                                                            uint16_t savedVanillaCap,
                                                            bool hasBaseSlots = false,
                                                            uint16_t baseSlots = 0,
                                                            uint16_t maxCap = 0)
    {
        ExpandRestorePlan plan{};
        if (currentExpands > kMaxPlausibleExpands)
            plan.corruptExpands = true;

        uint16_t vanillaCap = 0;
        bool known = false;
        if (hasBaseSlots && baseSlots > 0 && !plan.corruptExpands)
        {
            uint32_t derived = static_cast<uint32_t>(baseSlots) + static_cast<uint32_t>(currentExpands);
            if (maxCap > 0 && derived > static_cast<uint32_t>(maxCap))
                derived = static_cast<uint32_t>(maxCap);
            if (derived > 0 && derived <= 0xFFFFu)
            {
                vanillaCap = static_cast<uint16_t>(derived);
                known = true;
                plan.usedDerived = true;
            }
        }
        else if (hasSavedVanilla)
        {
            uint16_t candidate = savedVanillaCap;
            if (maxCap > 0 && candidate > maxCap)
                candidate = maxCap;
            if (candidate > 0)
            {
                vanillaCap = candidate;
                known = true;
            }
        }

        if (known && vanillaCap > 0 && vanillaCap < currentCap)
        {
            plan.shouldRestore = true;
            plan.restoreCap = vanillaCap;
        }
        return plan;
    }

    // Pure read-only evaluation for CheckInventoryMaxSlotCount [420] (0x1425F0A20)
    // when a known player bucket's cap (+0x14) is inflated above InventoryInfo->maxCap (+0x12).
    // Returns:
    //   1 when derivedVanilla != maxCap (not maxed -> auto-expand +3 branch)
    //   0 when derivedVanilla == maxCap (maxed -> sellable Medium Bag 1003852 branch)
    //   origResult unchanged if uninflated, invalid (origResult > 1), maxCap == 0,
    //   baseSlots == 0, or expands are corrupt.
    inline uint8_t EvaluateCheckInventoryMaxSlotCount(uint8_t origResult,
                                                      uint16_t currentCap,
                                                      uint16_t currentExpands,
                                                      uint16_t baseSlots,
                                                      uint16_t maxCap)
    {
        if (origResult > 1u || baseSlots == 0 || maxCap == 0 || currentCap <= maxCap)
            return origResult;
        if (currentExpands > kMaxPlausibleExpands)
            return origResult;
        uint32_t derived = static_cast<uint32_t>(baseSlots) + static_cast<uint32_t>(currentExpands);
        if (derived > static_cast<uint32_t>(maxCap))
            derived = static_cast<uint32_t>(maxCap);
        return (static_cast<uint16_t>(derived) != maxCap) ? 1u : 0u;
    }

    // Pure read-only evaluation for the vendor expansion pre-check cap read
    // (0x143076415 -> GetActorBucketCap 0x14B40D3F0).
    // The vendor handler computes `InventoryInfo->maxCap < currentCap + delta * buyCount`
    // and returns `eErrNoTryOverExpandInventorySlot` (0x147034A78) when true.
    // When a known player's bucket cap (+0x14) is inflated above `maxCap` and
    // expands are uncorrupted, returns `derivedVanilla = min(baseSlots + currentExpands, maxCap)`:
    //   - Players below 240 real slots (e.g. 50/240 inflated to 1460) see 50 and can buy.
    //   - Players at 240 real slots (50+190=240 inflated to 1460) see 240 and stay
    //     blocked just like vanilla (vendors do not grant a sellable fallback bag).
    inline uint16_t EvaluateVendorExpandCapPrecheck(uint16_t origCap,
                                                    uint16_t currentCap,
                                                    uint16_t currentExpands,
                                                    uint16_t baseSlots,
                                                    uint16_t maxCap)
    {
        if (baseSlots == 0 || maxCap == 0)
            return origCap;
        if (origCap <= maxCap || currentCap <= maxCap)
            return origCap;
        if (currentExpands > kMaxPlausibleExpands)
            return origCap;
        uint32_t derived = static_cast<uint32_t>(baseSlots) + static_cast<uint32_t>(currentExpands);
        if (derived > static_cast<uint32_t>(maxCap))
            derived = static_cast<uint32_t>(maxCap);
        return static_cast<uint16_t>(derived);
    }

    // Exact mirror of CrimsonDesert.exe ClampExpandDelta (0x14D6C04F0) +
    // ApplyInventoryExpand (0x14277D000) used by unit tests to verify the
    // restore invariant across maxCap >= 1460, maxCap < 1460, and normal deltas.
    inline void SimulateGameApplyInventoryExpand(uint16_t& cap,
                                                 uint16_t& reqExpands,
                                                 uint16_t& expands,
                                                 uint16_t baseSlots,
                                                 uint16_t maxCap,
                                                 uint16_t delta)
    {
        int16_t clampedDelta = 0;
        if (static_cast<int16_t>(maxCap) >= static_cast<int16_t>(cap))
        {
            const int32_t desired = static_cast<int32_t>(static_cast<int16_t>(baseSlots))
                                  + static_cast<int32_t>(static_cast<int16_t>(reqExpands))
                                  + static_cast<int32_t>(static_cast<int16_t>(delta));
            const int32_t limit = static_cast<int32_t>(static_cast<int16_t>(maxCap));
            const int16_t target = static_cast<int16_t>(desired < limit ? desired : limit);
            clampedDelta = static_cast<int16_t>(target - static_cast<int16_t>(cap));
        }
        cap        = static_cast<uint16_t>(cap + static_cast<uint16_t>(clampedDelta));
        reqExpands = static_cast<uint16_t>(reqExpands + delta);
        expands    = static_cast<uint16_t>(expands + static_cast<uint16_t>(clampedDelta));
    }

    // Exact mirror of CrimsonDesert.exe ServerExpandInvItem (0x142FB6000):
    // calls ClampExpandDelta (0x142FB6385), then if clampedDelta == 0 checks
    // InventoryInfo.maxCap == bucket.cap (0x142FB6A34) and returns
    // eErrNoInvalidCount (298648703 / 0x11CD047F) on mismatch.
    inline constexpr uint32_t kErrNoInvalidCount = 298648703u; // 0x11CD047F

    inline uint32_t SimulateGameServerExpandInvItem(uint16_t& cap,
                                                    uint16_t& reqExpands,
                                                    uint16_t& expands,
                                                    uint16_t baseSlots,
                                                    uint16_t maxCap,
                                                    uint16_t delta)
    {
        int16_t firstClamped = 0;
        if (static_cast<int16_t>(maxCap) >= static_cast<int16_t>(cap))
        {
            const int32_t desired = static_cast<int32_t>(static_cast<int16_t>(baseSlots))
                                  + static_cast<int32_t>(static_cast<int16_t>(reqExpands))
                                  + static_cast<int32_t>(static_cast<int16_t>(delta));
            const int32_t limit = static_cast<int32_t>(static_cast<int16_t>(maxCap));
            const int16_t target = static_cast<int16_t>(desired < limit ? desired : limit);
            firstClamped = static_cast<int16_t>(target - static_cast<int16_t>(cap));
        }
        const uint16_t bx = static_cast<uint16_t>(firstClamped);
        if (bx == 0)
            return (cap == maxCap) ? 0u : kErrNoInvalidCount;
        SimulateGameApplyInventoryExpand(cap, reqExpands, expands, baseSlots, maxCap, bx);
        return 0u;
    }

    // Exact mirror of CrimsonDesert.exe HolderExpandSlotNoLock (0x14C92A1D0,
    // thunk 0x1424655C0, locked caller 0x1424618B0): when delta == 0, checks
    // InventoryInfo->maxCap (+0x12) == bucket->cap (+0x14) and returns
    // eErrNoInvalidCount (298648703 / 0x11CD047F) on mismatch; otherwise calls
    // ClampExpandDelta (0x14D6C04F0) and updates +0x14/+0x16/+0x18 directly.
    inline uint32_t SimulateGameHolderExpandSlotNoLock(uint16_t& cap,
                                                       uint16_t& reqExpands,
                                                       uint16_t& expands,
                                                       uint16_t baseSlots,
                                                       uint16_t maxCap,
                                                       uint16_t delta)
    {
        if (delta == 0)
            return (cap == maxCap) ? 0u : kErrNoInvalidCount;
        SimulateGameApplyInventoryExpand(cap, reqExpands, expands, baseSlots, maxCap, delta);
        return 0u;
    }

    // Fixed-size cache of true unmodded vanilla caps per Bucket* pointer so
    // hkApplyInventoryExpand / hkSetInventoryExpand can restore Bucket::cap
    // before invoking the game's original routine. Caller holds synchronization.
    struct VanillaBucketCapCache
    {
        static constexpr int kCapacity = 64;
        struct Entry
        {
            uintptr_t bucket        = 0;
            uint16_t  vanillaCap    = 0;
            bool      hasVanilla    = false;
            bool      warnedCorrupt = false;
        };
        Entry entries[kCapacity]{};
        int   count = 0;
        int   nextEvict = 0;

        void Clear()
        {
            count = 0;
            nextEvict = 0;
            for (Entry& e : entries) e = Entry{};
        }

        Entry* FindSlot(uintptr_t bk)
        {
            if (!bk) return nullptr;
            for (int i = 0; i < count; ++i)
                if (entries[i].bucket == bk) return &entries[i];
            return nullptr;
        }

        const Entry* FindSlot(uintptr_t bk) const
        {
            if (!bk) return nullptr;
            for (int i = 0; i < count; ++i)
                if (entries[i].bucket == bk) return &entries[i];
            return nullptr;
        }

        Entry* GetOrAlloc(uintptr_t bk)
        {
            if (!bk) return nullptr;
            if (Entry* e = FindSlot(bk)) return e;
            int idx = (count < kCapacity) ? count++ : (nextEvict++ % kCapacity);
            entries[idx] = Entry{};
            entries[idx].bucket = bk;
            return &entries[idx];
        }

        void RecordIfMissing(uintptr_t bk, uint16_t vanillaCap)
        {
            Entry* e = GetOrAlloc(bk);
            if (e && !e->hasVanilla)
            {
                e->vanillaCap = vanillaCap;
                e->hasVanilla = true;
            }
        }

        void Set(uintptr_t bk, uint16_t vanillaCap)
        {
            Entry* e = GetOrAlloc(bk);
            if (e)
            {
                e->vanillaCap = vanillaCap;
                e->hasVanilla = true;
            }
        }

        bool Find(uintptr_t bk, uint16_t* outVanillaCap) const
        {
            const Entry* e = FindSlot(bk);
            if (!e || !e->hasVanilla) return false;
            if (outVanillaCap) *outVanillaCap = e->vanillaCap;
            return true;
        }

        // Returns true the first time corruption is flagged for `bk`.
        bool MarkCorruptWarned(uintptr_t bk)
        {
            Entry* e = GetOrAlloc(bk);
            if (!e || e->warnedCorrupt) return false;
            e->warnedCorrupt = true;
            return true;
        }
    };

    inline uint32_t FindBucketIndexInHolder(void* holderOrComponent, void* bucketPtr);

    // Tiny bounded transition cache for player-tagged (0xA0xxxxxx) holders seen
    // in InitBuckets / SetInventoryExpand while PlayerHolderSet::ownerEid is
    // still pointing at the pre-teleport actor. Never stores non-player / NPC
    // holders, and never expands cached holders until SetKnownPlayerHolder
    // confirms the matching ownerEid. Caller holds synchronization.
    struct PendingPlayerHolderCache
    {
        static constexpr int kCapacity = 16;
        struct Entry
        {
            uintptr_t holder   = 0;
            uint32_t  ownerEid = 0;
        };
        Entry entries[kCapacity]{};
        int   count = 0;
        int   nextEvict = 0;

        void Clear()
        {
            count = 0;
            nextEvict = 0;
            for (Entry& e : entries) e = Entry{};
        }

        bool Record(uintptr_t holder, uint32_t ownerEid, uint8_t playerTag = 0xA0)
        {
            if (!holder || !ownerEid || static_cast<uint8_t>(ownerEid >> 24) != playerTag)
                return false;
            for (int i = 0; i < count; ++i)
            {
                if (entries[i].holder == holder)
                {
                    entries[i].ownerEid = ownerEid;
                    return true;
                }
            }
            const int idx = (count < kCapacity) ? count++ : (nextEvict++ % kCapacity);
            entries[idx] = { holder, ownerEid };
            return true;
        }

        // Returns the most recently cached holder != `excludeClientHolder` whose
        // cached ownerEid matches `ownerEid` (and removes it from the cache).
        uintptr_t TakeMatchingServer(uint32_t ownerEid, uintptr_t excludeClientHolder)
        {
            if (!ownerEid) return 0;
            for (int i = count - 1; i >= 0; --i)
            {
                if (entries[i].ownerEid == ownerEid && entries[i].holder != excludeClientHolder)
                {
                    const uintptr_t found = entries[i].holder;
                    entries[i] = entries[count - 1];
                    entries[count - 1] = Entry{};
                    --count;
                    return found;
                }
            }
            return 0;
        }

        // Finds a cached holder owning `bucketPtr` whose cached ownerEid matches
        // `expectedOwnerEid`, without modifying the cache.
        uintptr_t FindHolderForBucket(void* bucketPtr, uint32_t expectedOwnerEid,
                                      uint32_t* outBucketIdx = nullptr) const
        {
            if (outBucketIdx) *outBucketIdx = UINT32_MAX;
            if (!bucketPtr || !expectedOwnerEid) return 0;
            for (int i = count - 1; i >= 0; --i)
            {
                if (entries[i].ownerEid != expectedOwnerEid) continue;
                const uint32_t idx = FindBucketIndexInHolder(
                    reinterpret_cast<void*>(entries[i].holder), bucketPtr);
                if (idx != UINT32_MAX)
                {
                    if (outBucketIdx) *outBucketIdx = idx;
                    return entries[i].holder;
                }
            }
            return 0;
        }
    };

    enum class BucketCapRole : uint8_t
    {
        Skip    = 0,
        Bag     = 1,
        Storage = 2,
    };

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

    // Strict allow-list of InventoryInfo row names that represent expandable
    // player storage chests (base WareHouse + housing chests + dlc_01 island
    // warehouses). Excludes Money, Character (bag), Pearl*, Quest, Wagon,
    // PetAndVehicle, CampWareHouse (camp-specific storage with separate UI/slot
    // error), Bank, CampStraw, Recovery, Kuku, InvisibleInventory,
    // Housing_Collecting (fixed 958), BirdFeed (fixed 50), Ship, and any
    // equipment/unknown buckets.
    inline bool IsExpandableStorageTypeName(const char* invTypeName)
    {
        if (!invTypeName || !invTypeName[0]) return false;
        static constexpr const char* kAllowed[] = {
            "WareHouse",
            "Housing_Dresser",
            "Housing_Refrigerator",
            "Housing_Symbol",
            "Housing_GatheredMaterials",
            "XamacaWareHouse",
            "SpagnolaWareHouse",
            "DragnarWareHouse",
        };
        for (const char* name : kAllowed)
            if (EqualsCI(invTypeName, name)) return true;
        return false;
    }

    struct BucketCapPolicy
    {
        uint16_t bagType = 0xFFFF;
        uint16_t storageTypes[16] = {};
        uint8_t  storageTypeCount = 0;

        void AddStorageType(uint16_t t)
        {
            if (t == 0xFFFF) return;
            for (uint8_t i = 0; i < storageTypeCount; ++i)
                if (storageTypes[i] == t) return;
            if (storageTypeCount < 16)
                storageTypes[storageTypeCount++] = t;
        }

        bool HasStorageType(uint16_t t) const
        {
            if (t == 0xFFFF) return false;
            for (uint8_t i = 0; i < storageTypeCount; ++i)
                if (storageTypes[i] == t) return true;
            return false;
        }
    };

    inline BucketCapRole ClassifyBucketForCap(uint32_t bucketIdx, uint16_t bucketType,
                                              const BucketCapPolicy& policy)
    {
        if (bucketIdx == ml::sig::kInv_BagBucket)
        {
            // When bagType is resolved from InventoryInfo, require bucket 0's type to
            // match it; when unresolved (0xFFFF), require Character type (1) so a
            // non-bag holder layout can never be bumped.
            const uint16_t wantBagType = (policy.bagType != 0xFFFF) ? policy.bagType : static_cast<uint16_t>(1);
            if (bucketType != 0xFFFF && bucketType != wantBagType)
                return BucketCapRole::Skip;
            return BucketCapRole::Bag;
        }
        if (bucketIdx == UINT32_MAX && policy.bagType != 0xFFFF && bucketType == policy.bagType)
            return BucketCapRole::Bag;
        if (policy.bagType != 0xFFFF && bucketType == policy.bagType)
            return BucketCapRole::Skip; // never treat another slot with bagType as storage
        if (policy.storageTypeCount > 0)
            return policy.HasStorageType(bucketType) ? BucketCapRole::Storage : BucketCapRole::Skip;
        // InventoryInfo storage types not resolved yet (policyTypes == 0):
        // never guess a storage bucket by hardcoded index (bucket 3 is t3 PearlCharacter,
        // not WareHouse). Defer storage expansion until InventoryInfo resolves real types.
        return BucketCapRole::Skip;
    }

    inline int ClampBagMaxSlots(int v)
    {
        if (v <= 0) return 0;
        return std::clamp(v, kMinBagSlots, kMaxNativeSlotCap);
    }

    inline int ClampStorageMaxSlots(int v)
    {
        if (v <= 0) return 0;
        return std::clamp(v, kMinStorageSlots, kMaxNativeSlotCap);
    }

    inline uint16_t ComputeConfiguredBucketCapForRole(uint16_t currentCap, BucketCapRole role,
                                                      int bagMaxSlots, int storageMaxSlots)
    {
        if (role == BucketCapRole::Skip)
            return currentCap;
        if (role == BucketCapRole::Bag)
        {
            const int target = ClampBagMaxSlots(bagMaxSlots);
            if (target <= 0) return currentCap;
            return std::max<uint16_t>(currentCap, static_cast<uint16_t>(target));
        }
        const int target = ClampStorageMaxSlots(storageMaxSlots);
        if (target <= 0) return currentCap;
        // Preserve game fixed-size chests: Collectibles Chest (958) and Bird Feed (50).
        if (currentCap == ml::sig::kInv_FixedCollectibles || currentCap == ml::sig::kInv_FixedBirdFeed)
            return currentCap;
        return std::max<uint16_t>(currentCap, static_cast<uint16_t>(target));
    }

    inline uint16_t ComputeConfiguredBucketCap(uint16_t currentCap, bool isBag,
                                               int bagMaxSlots, int storageMaxSlots)
    {
        return ComputeConfiguredBucketCapForRole(
            currentCap, isBag ? BucketCapRole::Bag : BucketCapRole::Storage,
            bagMaxSlots, storageMaxSlots);
    }

    namespace detail
    {
        inline bool PlausiblePtr(uintptr_t a) { return a >= 0x10000 && (a >> 47) == 0; }

        inline bool SafeReadPtr(uintptr_t addr, uintptr_t* out)
        {
            if (!PlausiblePtr(addr)) return false;
            __try
            {
                const uint64_t v = *reinterpret_cast<const volatile uint64_t*>(addr);
                if (!PlausiblePtr(static_cast<uintptr_t>(v))) return false;
                *out = static_cast<uintptr_t>(v);
                return true;
            }
            __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
        }

        inline bool SafeRead32(uintptr_t addr, uint32_t* out)
        {
            if (!PlausiblePtr(addr)) return false;
            __try { *out = *reinterpret_cast<const volatile uint32_t*>(addr); return true; }
            __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
        }

        inline bool SafeRead16(uintptr_t addr, uint16_t* out)
        {
            if (!PlausiblePtr(addr)) return false;
            __try { *out = *reinterpret_cast<const volatile uint16_t*>(addr); return true; }
            __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
        }

        inline bool SafeWrite16(uintptr_t addr, uint16_t val)
        {
            if (!PlausiblePtr(addr)) return false;
            __try { *reinterpret_cast<volatile uint16_t*>(addr) = val; return true; }
            __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
        }
    }

    // Pre-check before calling CrimsonDesert.exe own_check (+0x29AE731..+0x29AE735):
    // own_check reads rcx = [target + 0x68] (kOff_Ent_Comps) and dereferences
    // [rcx + 0x20] without null-checking rcx. Verifying comps != 0 avoids the
    // first-chance 0xC0000005 AV when an entity tears down concurrently.
    inline bool HasValidOwnCheckTargetComps(uintptr_t target)
    {
        if (!target) return false;
        uintptr_t comps = 0;
        return detail::SafeReadPtr(target + ml::sig::kOff_Ent_Comps, &comps) && comps != 0;
    }

    // Updates only Bucket::cap (+0x14), never touching expands (+0x18).
    // Bucket::slotN (+0x08) is a lazy vector length grown in 100-slot chunks by
    // Bucket::InsertItem up to the native ceiling 1460 (0x5B4, global 0x1470390A8),
    // so configured caps up to kMaxNativeSlotCap must not be clamped to slotN.
    // Returns true if Bucket::cap was modified.
    inline bool ApplyConfiguredSingleBucketCapForRole(void* bucketPtr, BucketCapRole role,
                                                      int bagMaxSlots, int storageMaxSlots,
                                                      uint16_t* oldCapOut = nullptr,
                                                      uint16_t* newCapOut = nullptr)
    {
        const uintptr_t bk = reinterpret_cast<uintptr_t>(bucketPtr);
        if (!detail::PlausiblePtr(bk)) return false;

        uint16_t cap = 0;
        if (!detail::SafeRead16(bk + ml::sig::kOff_Bucket_Cap, &cap)) return false;
        if (oldCapOut) *oldCapOut = cap;
        if (newCapOut) *newCapOut = cap;

        const uint16_t nextCap = ComputeConfiguredBucketCapForRole(cap, role, bagMaxSlots, storageMaxSlots);
        if (nextCap == cap) return false;

        if (!detail::SafeWrite16(bk + ml::sig::kOff_Bucket_Cap, nextCap)) return false;
        if (newCapOut) *newCapOut = nextCap;
        return true;
    }

    inline bool ApplyConfiguredSingleBucketCapWithPolicy(void* bucketPtr, uint32_t bucketIdx,
                                                         const BucketCapPolicy& policy,
                                                         int bagMaxSlots, int storageMaxSlots,
                                                         BucketCapRole* roleOut = nullptr,
                                                         uint16_t* typeOut = nullptr,
                                                         uint16_t* oldCapOut = nullptr,
                                                         uint16_t* newCapOut = nullptr)
    {
        const uintptr_t bk = reinterpret_cast<uintptr_t>(bucketPtr);
        if (!detail::PlausiblePtr(bk)) return false;

        uint16_t btype = 0xFFFF;
        detail::SafeRead16(bk + ml::sig::kOff_Bucket_Type, &btype);
        if (typeOut) *typeOut = btype;

        const BucketCapRole role = ClassifyBucketForCap(bucketIdx, btype, policy);
        if (roleOut) *roleOut = role;

        return ApplyConfiguredSingleBucketCapForRole(
            bucketPtr, role, bagMaxSlots, storageMaxSlots, oldCapOut, newCapOut);
    }

    inline bool ApplyConfiguredSingleBucketCap(void* bucketPtr, bool isBag,
                                               int bagMaxSlots, int storageMaxSlots)
    {
        return ApplyConfiguredSingleBucketCapForRole(
            bucketPtr, isBag ? BucketCapRole::Bag : BucketCapRole::Storage,
            bagMaxSlots, storageMaxSlots);
    }

    // Walks valid buckets of a holder (+0x18 array of Bucket*, +0x20 bucket count)
    // and returns the index of `bucketPtr`, or UINT32_MAX if not owned.
    inline uint32_t FindBucketIndexInHolder(void* holderOrComponent, void* bucketPtr)
    {
        const uintptr_t holder = reinterpret_cast<uintptr_t>(holderOrComponent);
        const uintptr_t target = reinterpret_cast<uintptr_t>(bucketPtr);
        if (!detail::PlausiblePtr(holder) || !detail::PlausiblePtr(target)) return UINT32_MAX;

        uintptr_t barr = 0;
        uint32_t bn = 0;
        if (!detail::SafeReadPtr(holder + ml::sig::kOff_Inv_Buckets, &barr)) return UINT32_MAX;
        if (!detail::SafeRead32(holder + ml::sig::kOff_Inv_BucketN, &bn) || bn == 0 || bn > 64) return UINT32_MAX;

        for (uint32_t i = 0; i < bn; ++i)
        {
            uintptr_t bk = 0;
            if (!detail::SafeReadPtr(barr + 8ull * i, &bk)) continue;
            if (bk == target) return i;
        }
        return UINT32_MAX;
    }

    // Walks valid buckets of a holder (+0x18 array of Bucket*, +0x20 bucket count)
    // and returns true if `bucketPtr` belongs to `holderOrComponent`.
    inline bool HolderOwnsBucket(void* holderOrComponent, void* bucketPtr)
    {
        return FindBucketIndexInHolder(holderOrComponent, bucketPtr) != UINT32_MAX;
    }

    // Matches game.cpp:1764 where InvHolder+0x08 stores the owning actor pointer.
    inline constexpr unsigned kOff_Inv_Owner = 0x08;

    inline uint32_t ReadHolderOwnerEid(void* holderOrComponent)
    {
        const uintptr_t holder = reinterpret_cast<uintptr_t>(holderOrComponent);
        if (!detail::PlausiblePtr(holder)) return 0;

        uintptr_t owner = 0;
        if (!detail::SafeReadPtr(holder + kOff_Inv_Owner, &owner)) return 0;

        uint32_t eid = 0;
        if (!detail::SafeRead32(owner + ml::sig::kOff_Ent_Eid, &eid)) return 0;
        return eid;
    }

    // Returns true only when `candidateHolder` matches either the resolved
    // client player holder or the local server player holder for the same bag.
    // Deferring while both are null avoids mutating an NPC/vendor holder
    // during startup loading before the player actor resolves; OnGameTick and
    // InventoryRefresh apply the cap as soon as the player holder is known.
    inline bool ShouldApplyCapToHolder(void* candidateHolder, void* clientPlayerHolder,
                                       void* serverPlayerHolder = nullptr)
    {
        if (!candidateHolder) return false;
        if (clientPlayerHolder && candidateHolder == clientPlayerHolder) return true;
        if (serverPlayerHolder && candidateHolder == serverPlayerHolder) return true;
        return false;
    }

    // Tracks both the client player InvHolder and the local server player
    // InvHolder (engine.cpp:5299-5300) for the same bag, plus the owner actor
    // EID so SetInventoryExpand/InitBuckets can recognize the server holder
    // even before the first server-side search/drop parse runs.
    struct PlayerHolderSet
    {
        std::atomic<uintptr_t> client{ 0 };
        std::atomic<uintptr_t> server{ 0 };
        std::atomic<uint32_t>  ownerEid{ 0 };

        void Clear()
        {
            ownerEid.store(0, std::memory_order_release);
            client.store(0, std::memory_order_release);
            server.store(0, std::memory_order_release);
        }

        void SetClient(void* holder, uint32_t knownOwnerEid = 0)
        {
            if (!holder)
            {
                Clear();
                return;
            }
            uint32_t newEid = ReadHolderOwnerEid(holder);
            if (newEid == 0) newEid = knownOwnerEid;
            const uint32_t prevEid = ownerEid.load(std::memory_order_acquire);
            if (newEid != 0 && prevEid != 0 && newEid != prevEid)
                server.store(0, std::memory_order_release);
            client.store(reinterpret_cast<uintptr_t>(holder), std::memory_order_release);
            if (newEid != 0)
                ownerEid.store(newEid, std::memory_order_release);
        }

        void SetServer(void* holder)
        {
            server.store(reinterpret_cast<uintptr_t>(holder), std::memory_order_release);
        }

        void* Client() const { return reinterpret_cast<void*>(client.load(std::memory_order_acquire)); }
        void* Server() const { return reinterpret_cast<void*>(server.load(std::memory_order_acquire)); }
        uint32_t OwnerEid() const { return ownerEid.load(std::memory_order_acquire); }

        bool MatchesOrAdoptServer(void* candidateHolder, bool* adoptedServerOut = nullptr)
        {
            if (adoptedServerOut) *adoptedServerOut = false;
            if (!candidateHolder) return false;

            void* const c = Client();
            void* const s = Server();
            if (!c && !s) return false;
            if (ShouldApplyCapToHolder(candidateHolder, c, s)) return true;

            const uint32_t expectedEid = OwnerEid();
            if (expectedEid != 0 && ReadHolderOwnerEid(candidateHolder) == expectedEid)
            {
                // Guard against a concurrent Clear() between load and adopt.
                if (OwnerEid() == expectedEid && Client() != nullptr)
                {
                    const uintptr_t candAddr = reinterpret_cast<uintptr_t>(candidateHolder);
                    const uintptr_t prev = server.exchange(candAddr, std::memory_order_acq_rel);
                    if (adoptedServerOut && prev != candAddr) *adoptedServerOut = true;
                    return true;
                }
            }
            return false;
        }

        uint32_t FindBucketIndex(void* bucketPtr) const
        {
            const uint32_t ci = FindBucketIndexInHolder(Client(), bucketPtr);
            if (ci != UINT32_MAX) return ci;
            return FindBucketIndexInHolder(Server(), bucketPtr);
        }

        bool AnyOwnsBucket(void* bucketPtr) const
        {
            return FindBucketIndex(bucketPtr) != UINT32_MAX;
        }
    };

    struct BucketCapTrace
    {
        bool     present = false;
        uint16_t oldCap  = 0;
        uint16_t newCap  = 0;
        uint16_t slotN   = 0;
    };

    struct BucketCapEntry
    {
        uint32_t      idx     = 0;
        uint16_t      type    = 0xFFFF;
        uint16_t      oldCap  = 0;
        uint16_t      newCap  = 0;
        uint16_t      slotN   = 0;
        BucketCapRole role    = BucketCapRole::Skip;
        bool          changed = false;
    };

    struct BucketCapSummary
    {
        BucketCapTrace bag{};      // Bucket 0 (kInv_BagBucket)
        BucketCapTrace storage{};  // First matched storage bucket (BucketCapRole::Storage)
        BucketCapEntry entries[32]{};
        int            entryCount = 0;
    };

    // Walks valid buckets of a holder (+0x18 array of Bucket*, +0x20 bucket count)
    // and applies configured caps strictly to the backpack (Bucket 0) and confirmed
    // storage chests per `policy`, without modifying expands (+0x18) or touching
    // equipment/quest/camp/secondary buckets.
    inline int ApplyConfiguredBucketCapsWithConfig(void* holderOrComponent,
                                                   int bagMaxSlots, int storageMaxSlots,
                                                   uint16_t* bagTypeOut = nullptr,
                                                   BucketCapSummary* summaryOut = nullptr,
                                                   const BucketCapPolicy* policyIn = nullptr)
    {
        const uintptr_t holder = reinterpret_cast<uintptr_t>(holderOrComponent);
        if (!detail::PlausiblePtr(holder)) return 0;

        uintptr_t barr = 0;
        uint32_t bn = 0;
        if (!detail::SafeReadPtr(holder + ml::sig::kOff_Inv_Buckets, &barr)) return 0;
        if (!detail::SafeRead32(holder + ml::sig::kOff_Inv_BucketN, &bn) || bn == 0 || bn > 64) return 0;

        const BucketCapPolicy defaultPolicy{};
        const BucketCapPolicy& policy = policyIn ? *policyIn : defaultPolicy;

        int updated = 0;
        for (uint32_t i = 0; i < bn; ++i)
        {
            uintptr_t bk = 0;
            if (!detail::SafeReadPtr(barr + 8ull * i, &bk)) continue;

            uint16_t btype = 0xFFFF;
            detail::SafeRead16(bk + ml::sig::kOff_Bucket_Type, &btype);
            if (i == ml::sig::kInv_BagBucket && bagTypeOut && btype != 0xFFFF)
                *bagTypeOut = btype;

            uint16_t oldCap = 0, newCap = 0, slotN = 0;
            detail::SafeRead16(bk + ml::sig::kOff_Bucket_SlotN, &slotN);
            BucketCapRole role = BucketCapRole::Skip;
            const bool didChange = ApplyConfiguredSingleBucketCapWithPolicy(
                reinterpret_cast<void*>(bk), i, policy, bagMaxSlots, storageMaxSlots,
                &role, &btype, &oldCap, &newCap);
            if (didChange) ++updated;

            if (summaryOut)
            {
                if (i == ml::sig::kInv_BagBucket)
                {
                    summaryOut->bag.present = true;
                    summaryOut->bag.oldCap  = oldCap;
                    summaryOut->bag.newCap  = newCap;
                    summaryOut->bag.slotN   = slotN;
                }
                else if (role == BucketCapRole::Storage && !summaryOut->storage.present)
                {
                    summaryOut->storage.present = true;
                    summaryOut->storage.oldCap  = oldCap;
                    summaryOut->storage.newCap  = newCap;
                    summaryOut->storage.slotN   = slotN;
                }
                if (summaryOut->entryCount < 32)
                {
                    BucketCapEntry& e = summaryOut->entries[summaryOut->entryCount++];
                    e.idx     = i;
                    e.type    = btype;
                    e.oldCap  = oldCap;
                    e.newCap  = newCap;
                    e.slotN   = slotN;
                    e.role    = role;
                    e.changed = didChange;
                }
            }
        }
        return updated;
    }
}

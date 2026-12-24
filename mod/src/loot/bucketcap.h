#pragma once
#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <cstdint>

#include "signatures.h"

// Native backpack (Bucket 0) and storage chest (Buckets 1..N-1) capacity cap
// logic. Kept header-only so both the runtime hooks and ml_tests can share the
// exact same bounds, fixed-chest exceptions, and +0x18 preservation guarantees.
namespace ml::loot
{
    inline constexpr int kMinBagSlots      = 240;
    inline constexpr int kMinStorageSlots  = 100;
    inline constexpr int kMaxNativeSlotCap = ml::sig::kInv_MaxNativeSlots; // 1460 (0x5B4)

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

    inline uint16_t ComputeConfiguredBucketCap(uint16_t currentCap, bool isBag,
                                               int bagMaxSlots, int storageMaxSlots)
    {
        if (isBag)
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

    // Updates only Bucket::cap (+0x14), never touching expands (+0x18).
    // Bucket::slotN (+0x08) is a lazy vector length grown in 100-slot chunks by
    // Bucket::InsertItem up to the native ceiling 1460 (0x5B4, global 0x1470390A8),
    // so configured caps up to kMaxNativeSlotCap must not be clamped to slotN.
    // Returns true if Bucket::cap was modified.
    inline bool ApplyConfiguredSingleBucketCap(void* bucketPtr, bool isBag,
                                               int bagMaxSlots, int storageMaxSlots)
    {
        const uintptr_t bk = reinterpret_cast<uintptr_t>(bucketPtr);
        if (!detail::PlausiblePtr(bk)) return false;

        uint16_t cap = 0;
        if (!detail::SafeRead16(bk + ml::sig::kOff_Bucket_Cap, &cap)) return false;

        const uint16_t nextCap = ComputeConfiguredBucketCap(cap, isBag, bagMaxSlots, storageMaxSlots);
        if (nextCap == cap) return false;

        return detail::SafeWrite16(bk + ml::sig::kOff_Bucket_Cap, nextCap);
    }

    // Walks valid buckets of a holder (+0x18 array of Bucket*, +0x20 bucket count)
    // and returns true if `bucketPtr` belongs to `holderOrComponent`.
    inline bool HolderOwnsBucket(void* holderOrComponent, void* bucketPtr)
    {
        const uintptr_t holder = reinterpret_cast<uintptr_t>(holderOrComponent);
        const uintptr_t target = reinterpret_cast<uintptr_t>(bucketPtr);
        if (!detail::PlausiblePtr(holder) || !detail::PlausiblePtr(target)) return false;

        uintptr_t barr = 0;
        uint32_t bn = 0;
        if (!detail::SafeReadPtr(holder + ml::sig::kOff_Inv_Buckets, &barr)) return false;
        if (!detail::SafeRead32(holder + ml::sig::kOff_Inv_BucketN, &bn) || bn == 0 || bn > 64) return false;

        for (uint32_t i = 0; i < bn; ++i)
        {
            uintptr_t bk = 0;
            if (!detail::SafeReadPtr(barr + 8ull * i, &bk)) continue;
            if (bk == target) return true;
        }
        return false;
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

        bool AnyOwnsBucket(void* bucketPtr) const
        {
            return HolderOwnsBucket(Client(), bucketPtr) ||
                   HolderOwnsBucket(Server(), bucketPtr);
        }
    };

    struct BucketCapTrace
    {
        bool     present = false;
        uint16_t oldCap  = 0;
        uint16_t newCap  = 0;
        uint16_t slotN   = 0;
    };

    struct BucketCapSummary
    {
        BucketCapTrace bag{};      // Bucket 0 (kInv_BagBucket)
        BucketCapTrace storage{};  // Bucket 3 (kInv_PersonalStorageBucketFallback)
    };

    // Walks valid buckets of a holder (+0x18 array of Bucket*, +0x20 bucket count)
    // and applies configured caps without modifying expands (+0x18).
    inline int ApplyConfiguredBucketCapsWithConfig(void* holderOrComponent,
                                                   int bagMaxSlots, int storageMaxSlots,
                                                   uint16_t* bagTypeOut = nullptr,
                                                   BucketCapSummary* summaryOut = nullptr)
    {
        const uintptr_t holder = reinterpret_cast<uintptr_t>(holderOrComponent);
        if (!detail::PlausiblePtr(holder)) return 0;

        uintptr_t barr = 0;
        uint32_t bn = 0;
        if (!detail::SafeReadPtr(holder + ml::sig::kOff_Inv_Buckets, &barr)) return 0;
        if (!detail::SafeRead32(holder + ml::sig::kOff_Inv_BucketN, &bn) || bn == 0 || bn > 64) return 0;

        int updated = 0;
        for (uint32_t i = 0; i < bn; ++i)
        {
            uintptr_t bk = 0;
            if (!detail::SafeReadPtr(barr + 8ull * i, &bk)) continue;
            const bool isBag = (i == ml::sig::kInv_BagBucket);
            if (isBag && bagTypeOut)
            {
                uint16_t bt = 0xFFFF;
                if (detail::SafeRead16(bk + ml::sig::kOff_Bucket_Type, &bt) && bt != 0xFFFF)
                    *bagTypeOut = bt;
            }
            BucketCapTrace* trace = nullptr;
            if (summaryOut)
            {
                if (i == ml::sig::kInv_BagBucket) trace = &summaryOut->bag;
                else if (i == ml::sig::kInv_PersonalStorageBucketFallback) trace = &summaryOut->storage;
                if (trace)
                {
                    uint16_t oldCap = 0, slotN = 0;
                    if (detail::SafeRead16(bk + ml::sig::kOff_Bucket_Cap, &oldCap))
                    {
                        detail::SafeRead16(bk + ml::sig::kOff_Bucket_SlotN, &slotN);
                        trace->present = true;
                        trace->oldCap  = oldCap;
                        trace->newCap  = oldCap;
                        trace->slotN   = slotN;
                    }
                }
            }
            if (ApplyConfiguredSingleBucketCap(reinterpret_cast<void*>(bk), isBag, bagMaxSlots, storageMaxSlots))
            {
                ++updated;
                if (trace)
                    detail::SafeRead16(bk + ml::sig::kOff_Bucket_Cap, &trace->newCap);
            }
        }
        return updated;
    }
}

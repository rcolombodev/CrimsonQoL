#pragma once
#include <Windows.h>
#include <algorithm>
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
    // Returns true if Bucket::cap was modified.
    inline bool ApplyConfiguredSingleBucketCap(void* bucketPtr, bool isBag,
                                               int bagMaxSlots, int storageMaxSlots)
    {
        const uintptr_t bk = reinterpret_cast<uintptr_t>(bucketPtr);
        if (!detail::PlausiblePtr(bk)) return false;

        uint16_t cap = 0, slotN = 0;
        if (!detail::SafeRead16(bk + ml::sig::kOff_Bucket_Cap, &cap)) return false;
        if (!detail::SafeRead16(bk + ml::sig::kOff_Bucket_SlotN, &slotN)) return false;

        uint16_t nextCap = ComputeConfiguredBucketCap(cap, isBag, bagMaxSlots, storageMaxSlots);
        // Never exceed the physically allocated slot array when slotN is populated.
        if (slotN > 0 && slotN <= kMaxNativeSlotCap && nextCap > slotN)
            nextCap = std::max<uint16_t>(cap, slotN);
        if (nextCap == cap) return false;

        return detail::SafeWrite16(bk + ml::sig::kOff_Bucket_Cap, nextCap);
    }

    // Walks valid buckets of a holder (+0x18 array of Bucket*, +0x20 bucket count)
    // and applies configured caps without modifying expands (+0x18).
    inline int ApplyConfiguredBucketCapsWithConfig(void* holderOrComponent,
                                                   int bagMaxSlots, int storageMaxSlots,
                                                   uint16_t* bagTypeOut = nullptr)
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
            if (ApplyConfiguredSingleBucketCap(reinterpret_cast<void*>(bk), isBag, bagMaxSlots, storageMaxSlots))
                ++updated;
        }
        return updated;
    }
}

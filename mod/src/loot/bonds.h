#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace ml::Bonds
{
    inline constexpr uint16_t kRoleEmploy          = 1u;   // Npc_Employ interaction
    inline constexpr uint16_t kRoleSkillWorker     = 2u;   // Single-block management skill worker
    inline constexpr uint16_t kRoleComrade         = 4u;   // Greymane Comrade (1-skill per slot)
    inline constexpr uint16_t kRoleNotable         = 8u;   // Notable NPC (sub 0x35/0x36 buff)
    inline constexpr uint16_t kRoleSynergyOnly     = 16u;  // Only referenced in npcfriendlyinfo.dlc_01
    inline constexpr uint16_t kRoleNamedNpc        = 32u;  // Expanded Trust/Affinity-capable unique named NPC
    inline constexpr uint16_t kRoleCheatOnly       = 64u;  // Unrecruitable in normal play (cheat/debug only)
    inline constexpr uint16_t kRoleShopkeeper      = 128u; // Active store vendor (store_key > 0, not Dev, item_cnt > 0)
    inline constexpr uint16_t kRoleUnrecruitable   = 256u; // Explicitly/natively unrecruitable (md[39]==1 Witches + Varis 164020)
    inline constexpr uint16_t kRoleWorkerMask      = kRoleEmploy | kRoleSkillWorker | kRoleComrade;
    inline constexpr uint16_t kRoleActionableMask  = kRoleEmploy | kRoleSkillWorker | kRoleComrade | kRoleNotable;

    inline constexpr uint32_t kMatthiasCharKey     = 50901u;  // DLC post-game recruit; hidden in ALL modes until recruited
    inline constexpr uint32_t kVarisCharKey        = 164020u; // Shopkeeper excluded from Workers

    inline constexpr uint8_t kRewardNone             = 0u;
    inline constexpr uint8_t kRewardUniqueGuaranteed = 1u; // Single-NPC 100% Max Trust gift
    inline constexpr uint8_t kRewardWitchPool        = 2u; // Elemental Witch Tier III pool
    inline constexpr uint8_t kRewardArchetypePool    = 3u; // Shared class/profession favorite-item pool

    inline constexpr uint8_t kRewardMaskUnique    = 1u;
    inline constexpr uint8_t kRewardMaskWitch     = 2u;
    inline constexpr uint8_t kRewardMaskArchetype = 4u;

    inline constexpr uint8_t kStatusUnmet         = 0u;
    inline constexpr uint8_t kStatusMet           = 1u;
    inline constexpr uint8_t kStatusRecruited     = 2u;
    inline constexpr uint8_t kStatusCompleted     = 3u;

    inline constexpr uint8_t kRelNone             = 0u;
    inline constexpr uint8_t kRelCourting         = 1u;
    inline constexpr uint8_t kRelSpouse           = 2u;
    inline constexpr uint8_t kRelDivorced         = 3u;

    inline constexpr uint8_t kFlagFavorite        = 1u;
    inline constexpr uint8_t kFlagRomanceOverride = 2u;
    inline constexpr uint8_t kFlagRomanceExclude  = 4u;

    inline constexpr uint8_t kSourceManual        = 0u;
    inline constexpr uint8_t kSourceLive          = 1u;

    inline constexpr uint32_t kPortraitKeyMask    = 0x84000000u;

    struct BondGift
    {
        bool     isGroup = false; // false = iteminfo key, true = itemgroupinfo key
        uint32_t key     = 0;
        int      points  = 0;
    };

    enum class ProtectedGiftKind : uint8_t
    {
        None             = 0,
        UniqueGuaranteed = 1, // 15 single-NPC 100% Max Trust gifts (rewardKind == 1)
        WitchPool        = 2, // 40 Witch Tier III pool items across 8 dropsets / 4 Witches (rewardKind == 2)
    };

    struct BagItemQty
    {
        uint32_t  itemKey = 0;
        long long bagOnly = 0;
        long long total   = 0;
    };

    struct BagGiftMatch
    {
        uint32_t  itemKey   = 0;
        uint32_t  sourceKey = 0; // original BondGift::key (itemKey or itemgroupinfo key)
        bool      fromGroup = false;
        int       points    = 0;
        long long bagOnly   = 0;
        long long total     = 0;
    };

    inline const char* RomanTier(int tier)
    {
        switch (tier)
        {
            case 1:  return "I";
            case 2:  return "II";
            case 3:  return "III";
            case 4:  return "IV";
            case 5:  return "V";
            default: return "";
        }
    }

    struct BondSkill
    {
        uint32_t    skillKey = 0;
        std::string internalKey;
        std::string disciplineEn;
        std::string disciplinePtBr;
        std::string nameEn;
        std::string namePtBr;
        int         tier = 0;
        std::string facilityHint;
    };

    struct BondSynergy
    {
        uint64_t pairKey  = 0;
        uint32_t npcA     = 0;
        uint32_t npcB     = 0;
        uint8_t  relation = 0; // 0 = Friendly, 1 = Hostile
    };

    struct BondReward
    {
        uint32_t    charKey    = 0;
        uint8_t     rewardKind = 0; // 1 = unique_guaranteed, 2 = witch_pool, 3 = archetype_pool
        uint32_t    dropsetKey = 0;
        uint32_t    itemKey    = 0;
        int         qty        = 1;
        float       ratePct    = 0.0f;
        std::string itemEn;
        std::string itemPtBr;
        std::string poolLabelEn;
        std::string poolLabelPtBr;
    };

    struct BondRegionOption
    {
        std::string regionEn;
        std::string regionPtBr;
        bool        isSpoiler = false;
        int         count     = 0;
    };

    struct BondNpc
    {
        uint32_t              charKey      = 0;
        std::string           nameEn;
        std::string           namePtBr;
        uint16_t              roles        = 0;
        uint8_t               marriageable = 0; // 0 = No, 1 = Human _isMarriageable, 2 = Elemental Witch
        bool                  hasAffinity  = false;
        std::vector<uint32_t> affinityGroupHashes; // hidden world/event hashes (0x...)
        std::vector<BondGift> gifts;               // sorted descending by points
        std::string           factionEn;
        std::string           factionPtBr;
        std::vector<uint32_t> skillKeys;
        std::string           buffEn;
        std::string           buffPtBr;
        std::vector<uint32_t> buffKeys;
        uint32_t              durationS    = 0;
        std::string           portrait;
        std::string           regionEn;
        std::string           regionPtBr;
        bool                  locationSpoiler = false;
        bool                  isDlcOnly       = false;
        uint8_t               rewardMask      = 0;   // kRewardMask* bitmask
        int                   friendlyCount = 0;
        int                   hostileCount  = 0;
        std::string           loSearch;            // combined fallback accent-folded lowercase searchable text
        std::string           loSearchEn;          // EN-only fields + charKey
        std::string           loSearchPtBr;        // PT-BR-only fields + charKey
        std::string           sortKeyEn;           // accent-folded lowercase EN display name
        std::string           sortKeyPtBr;         // accent-folded lowercase PT-BR display name

        bool IsActionable()            const { return (roles & kRoleActionableMask) != 0; }
        bool IsUnrecruitable()         const { return (roles & kRoleUnrecruitable) != 0; }
        bool IsWorker()                const { return (roles & kRoleWorkerMask) != 0 && !IsUnrecruitable(); }
        bool IsNotable()               const { return (roles & kRoleNotable) != 0; }
        bool IsHybrid()                const { return IsNotable() && IsWorker(); }
        bool IsSynergyOnly()           const { return (roles & ~(kRoleCheatOnly | kRoleShopkeeper | kRoleUnrecruitable)) == kRoleSynergyOnly; }
        bool IsNamedNpc()              const { return (roles & kRoleNamedNpc) != 0; }
        bool IsCheatOnly()             const { return (roles & kRoleCheatOnly) != 0; }
        bool IsShopkeeper()            const { return (roles & kRoleShopkeeper) != 0; }
        bool IsGreymaneAlly()          const { return (roles & kRoleComrade) == 0 && !IsUnrecruitable() && factionEn == "Greymanes"; }
        bool IsComradeOrGreymaneAlly() const { return (roles & kRoleComrade) != 0 || IsGreymaneAlly(); }
        bool IsOtherCategory()         const { return !IsWorker() && !IsNotable() && !IsComradeOrGreymaneAlly() && !IsShopkeeper() && marriageable == 0; }
        bool HasRomanceUi()            const { return marriageable > 0; }
        bool HasAnyReward()            const { return rewardMask != 0; }
        bool HasUniqueReward()         const { return (rewardMask & kRewardMaskUnique) != 0; }
        bool HasWitchReward()          const { return (rewardMask & kRewardMaskWitch) != 0; }
        bool HasArchetypeReward()      const { return (rewardMask & kRewardMaskArchetype) != 0; }
        uint32_t PortraitIconKey()     const { return portrait.empty() ? 0u : (kPortraitKeyMask | charKey); }
    };

    struct BondUserState
    {
        uint8_t     status    = 0;
        uint8_t     relState  = 0;
        int16_t     trustLive = -1; // legacy TSV column; Phase 2 live reads stay strictly in BondLiveState
        uint8_t     flags     = 0;
        uint8_t     source    = 0;
        int64_t     updatedAt = 0;
        std::string note;

        bool IsDefault() const
        {
            return status == 0 && relState == 0 && trustLive == -1 &&
                   flags == 0 && source == 0 && note.empty();
        }
    };

    enum class LiveSyncStatus : uint8_t
    {
        Unavailable = 0, // Resolver/offsets unavailable on this build
        WaitingSave = 1, // Resolver ready, waiting for an active in-world save
        Active      = 2, // Live read succeeded for the current loaded save
    };

    // Read-only Phase 2 live snapshot per NPC, kept strictly separate from
    // Phase 1 manual BondUserState so manual notes, favorites, and explicit
    // overrides are never overwritten or cleared.
    struct BondLiveState
    {
        bool    synced            = false;
        bool    liveKnown         = false;
        bool    hasLiveFriendly   = false;
        int16_t liveFriendly      = 0;        // clamped [-100, 100] (FriendlyManager + 0x18)
        bool    hasLiveAffinity   = false;
        int16_t liveAffinity      = 0;        // clamped [-100, 100] (FriendlyManager + 0x38, Romance Affinity)
        int16_t liveAffinityMax   = 100;
        bool    liveRecruited     = false;    // OwnedMercenaryManager (+0x110) hired worker/comrade
        bool    hasLiveMarriage   = false;
        uint8_t liveMarriageState = kRelNone; // FieldManager (+0x168 -> +0x2B0): 0=Single,1=Dating,2=Married,3=Divorced
        int64_t updatedAt         = 0;

        bool HasDisplayScore() const { return hasLiveFriendly || hasLiveAffinity; }
        bool IsUsingRomanceAffinity() const
        {
            if (!hasLiveAffinity) return false;
            if (liveAffinity > 0) return true;
            if (liveMarriageState == kRelCourting || liveMarriageState == kRelSpouse) return true;
            return !hasLiveFriendly;
        }
        int16_t DisplayScore() const
        {
            return IsUsingRomanceAffinity() ? liveAffinity : liveFriendly;
        }
    };

    struct BondLiveSnapshot
    {
        LiveSyncStatus status = LiveSyncStatus::Unavailable;
        int     matchedCount   = 0;
        int     friendlyCount  = 0;
        int     nonZeroCount   = 0;
        int     affinityCount  = 0;
        int     recruitedCount = 0;
        int     marriageCount  = 0;
        int64_t lastSyncAt     = 0;
    };

    enum class BondSubTab : int
    {
        All       = 0,
        Workers   = 1,
        Notables     = 2,
        Synergies    = 3,
        Comrades     = 4,
        Shopkeepers  = 5,
        Marriageable = 6,
        Other        = 7,
    };

    struct BondFilter
    {
        BondSubTab  subTab           = BondSubTab::All;
        std::string query;
        bool        onlyMarriageable = false;
        bool        onlyHybrids      = false;
        int         metFilter        = 0; // 0 = All, 1 = Met (status >= 1), 2 = Unmet (status == 0)
        int         recruitFilter    = 0; // 0 = All, 1 = Recruited (status >= 2), 2 = Unrecruited (status < 2)
        bool        onlyFavorites    = false;
        int         trustGiftFilter  = 0; // 0 = All, 1 = Any Trust Gift, 2 = Unique 100%, 3 = Witch Pool, 4 = Class Pool
        std::string regionEn;             // empty = All regions
        bool        showCheatOnly    = true;  // additive toggle, default ON; turning OFF hides unmet/unfavorited Cheat-Only NPCs
        bool        onlyCheatOnly    = false; // legacy exclusive flag (retained for test compatibility, unused by UI)
        bool        hideMaxTrust     = false; // Hide NPCs at Trust >= 100 (keeps < 100, unmet, and romanced Affinity NPCs)
        bool        onlyShopkeepers  = false; // Filter to active store vendors (kRoleShopkeeper)
        int         workerSubFilter  = 0; // 0 = All, 1 = Employable, 2 = Skill Workers, 3 = Comrades
        std::string disciplineEn;         // empty = All
        int         skillTierFilter  = 0; // 0 = All ranks, 1 = I, 2 = II, 3 = III, ...
        int         notableSubFilter = 0; // 0 = All, 1 = Timed Buffs, 2 = Gifts (durationS == 0), 3 = Hybrids
        int         synergyRelFilter = 0; // 0 = All, 1 = Friendly, 2 = Hostile
        bool        ptBr             = false; // Active UI language for alphabetical sorting
        bool        spoilerMode      = false; // Hide unmet NPCs (except favorites) and unmet synergy partners
    };

    // Catalog & profile persistence lifecycle
    bool LoadCatalog();
    bool CatalogLoaded();
    bool IsLoaded(); // Lock-free atomic check safe for Auto-Sell hot tick
    void Load();
    bool Save(bool force = false);
    void SaveIfDirty(bool force = false);
    void ClearAll();
    uint64_t Version();

    // Catalog accessors
    const std::vector<BondNpc>&     All();
    const std::vector<BondSynergy>& Synergies();
    const std::vector<BondSkill>&   Skills();
    const std::vector<BondReward>&  AllRewards();
    const BondNpc*                  Find(uint32_t charKey);
    const BondSkill*                FindSkill(uint32_t skillKey);
    std::vector<BondReward>         RewardsOf(uint32_t charKey);
    std::vector<std::pair<uint32_t, uint8_t>> PartnersOf(uint32_t charKey);
    std::vector<std::string>        WorkerDisciplines();
    std::vector<BondRegionOption>   RegionOptions(bool spoilerMode, bool showCheatOnly = true, bool onlyCheatOnly = false);

    // Gift group readable labels & itemgroupinfo expansion (64 itemgroupinfo keys)
    const char* GiftGroupLabel(uint32_t groupKey, bool ptBr);
    bool        HasGiftGroupLabel(uint32_t groupKey);
    int         GiftGroupTableCount();
    std::string GiftDisplayName(const BondGift& gift, bool ptBr);
    const uint32_t*       GiftGroupItemKeys(uint32_t groupKey, size_t& outCount);
    std::vector<uint32_t> ExpandGiftItemKeys(const BondGift& gift);

    // Thread-safe Auto-Sell protection index for unique 100% (rewardKind==1) and Witch pool (rewardKind==2) items.
    // Note: live game state does not expose per-NPC reward claim completion, so all cataloged unique/Witch items stay protected.
    ProtectedGiftKind ProtectedBondGiftKind(uint32_t itemKey);
    bool              IsProtectedBondGift(uint32_t itemKey);
    bool              ShouldAutoSellProtectBondItem(uint32_t itemKey, bool* outDeferredBoot = nullptr);
    size_t            ProtectedUniqueItemCount();
    size_t            ProtectedWitchItemCount();

    // Inventory x Trust gift cross-referencing (expands isGroup via itemgroupinfo)
    std::vector<BagItemQty>   CaptureBagInventory();
    std::vector<BagGiftMatch> FindBagGiftsForNpc(const BondNpc& npc, const std::vector<BagItemQty>& bagInv);
    std::vector<BagGiftMatch> FindLiveBagGiftsForNpc(const BondNpc& npc);

    // Skill rank/tier options with >0 NPCs in the active filter context (sorted by tier ascending)
    std::vector<std::pair<int, int>> AvailableSkillTiers(const BondFilter& filter);

    // Facility hint localization (all 21 distinct facility_hint strings -> EN / PT-BR)
    const char* FacilityHintLabel(const std::string& hintEn, bool ptBr);
    bool        HasFacilityHintLabel(const std::string& hintEn);
    int         FacilityHintTableCount();

    // Search & filtering
    std::string FoldSearch(const char* utf8);
    std::vector<const BondNpc*>     QueryNpcs(const BondFilter& filter);
    std::vector<const BondSynergy*> QuerySynergies(const BondFilter& filter);

    // Per-profile user state accessors / mutators (manual Phase 1 data)
    BondUserState StateOf(uint32_t charKey);
    void SetStatus(uint32_t charKey, uint8_t status);
    void SetRelState(uint32_t charKey, uint8_t relState);
    void SetFlag(uint32_t charKey, uint8_t flagBit, bool enabled);
    void SetNote(uint32_t charKey, const std::string& note);
    void SetUserState(uint32_t charKey, const BondUserState& st);

    // Phase 2 read-only live state (kept strictly separate from manual state)
    int16_t ClampLiveScore(int64_t rawScore);
    uint8_t MergeMaritalState(uint8_t existing, uint8_t incoming);
    // Non-destructive display merge: preserves any explicit manual override
    // (manual.status != kStatusUnmet / manual.relState != kRelNone) and only
    // enriches unset manual fields with live data.
    uint8_t EffectiveStatus(const BondUserState& manual, const BondLiveState& live);
    uint8_t EffectiveRelState(const BondUserState& manual, const BondLiveState& live);

    BondLiveState    LiveStateOf(uint32_t charKey);
    BondLiveSnapshot LiveSummary();
    void ApplyLiveSnapshot(LiveSyncStatus status,
                           const std::vector<std::pair<uint32_t, BondLiveState>>& entries,
                           const BondLiveSnapshot& summary);
    void ClearLiveState(LiveSyncStatus nextStatus = LiveSyncStatus::WaitingSave);

    // Sidebar / header progress counts (strictly actionable (roles & 15) != 0)
    int ActionableTotalCount();
    int RecruitedActionableCount();
    int RecruitedWorkerCount();
    int RecruitedNonComradeCount();
    int DiscoveredActionableCount();
    int DiscoveredCount();
    int WorkerTotalCount();
    int NotableTotalCount();
    int HybridTotalCount();
    int AllNamedTotalCount(bool showCheatOnly = true);
    int CheatOnlyTotalCount();

    // Native Greymane ally grouping helper (true for the 24 non-Comrade Greymanes + 39 Comrades)
    inline bool IsGreymaneAlly(const BondNpc& npc) { return npc.IsGreymaneAlly(); }
    inline bool IsComradeOrGreymaneAlly(const BondNpc& npc) { return npc.IsComradeOrGreymaneAlly(); }

    // Strict spoiler gate for runtime DLC-gated NPC (50901 Matthias): hidden in BOTH Spoiler ON and OFF until recruited
    inline bool IsMatthiasRevealed(const BondUserState& st, const BondLiveState& live)
    {
        return (live.synced && live.liveRecruited) || st.status >= kStatusRecruited;
    }

    // Spoiler mode & display helpers (persisted in CrimsonQoL.bonds.tsv, default OFF)
    bool SpoilerMode();
    void SetSpoilerMode(bool enabled);
    inline bool EffectiveSpoilerMode(bool bondsSpoilerMode, bool globalNoSpoilers)
    {
        return bondsSpoilerMode || globalNoSpoilers;
    }
    inline bool ShouldShowCounts(bool spoilerMode)
    {
        return !spoilerMode;
    }
    bool IsNpcVisibleInSpoilerMode(const BondUserState& st, const BondLiveState& live);
    bool IsNpcVisibleInSpoilerMode(uint32_t charKey, const BondUserState& st, const BondLiveState& live);
    bool IsNpcAllowedToDisplay(uint32_t charKey, const BondUserState& st, const BondLiveState& live, bool spoilerMode);
    bool IsNpcVisible(uint32_t charKey, bool spoilerMode);
    bool IsCheatOnlyVisible(const BondNpc& npc, const BondUserState& st, const BondLiveState& live, bool showCheatOnly);
    bool ShouldMaskLocation(const BondNpc& npc, const BondUserState& st, const BondLiveState& live, bool spoilerMode);
    bool ShouldMaskTrustGift(const BondNpc& npc, const BondUserState& st, const BondLiveState& live, bool spoilerMode);
    int  VisibleActionableCount(bool spoilerMode);
    int  VisibleAllNamedCount(bool spoilerMode, bool showCheatOnly = true);
    int  VisibleWorkerCount(bool spoilerMode, bool showCheatOnly = true);
    int  VisibleNotableCount(bool spoilerMode, bool showCheatOnly = true);
    int  VisibleComradeCount(bool spoilerMode, bool showCheatOnly = true);
    int  VisibleShopkeeperCount(bool spoilerMode, bool showCheatOnly = true);
    int  VisibleMarriageableCount(bool spoilerMode, bool showCheatOnly = true);
    int  VisibleOtherCount(bool spoilerMode, bool showCheatOnly = true);
    int  VisibleSynergyCount(bool spoilerMode);

    // Parser helpers for unit tests (backward-compatible legacy 15-col and Option 3 19-col TSV lines)
    bool ParseBondLineForTest(const std::string& line, BondNpc& out);
    bool ParseRewardLineForTest(const std::string& line, BondReward& out);

    // Language-gated secondary name subtitle: shown ONLY in PT-BR mode when distinct from nameEn.
    inline const char* SecondaryNameForDisplay(const BondNpc& npc, bool ptBr)
    {
        if (!ptBr) return "";
        if (npc.nameEn.empty() || npc.namePtBr.empty() || npc.nameEn == npc.namePtBr) return "";
        return npc.nameEn.c_str();
    }

    // Endgame tester-confirmed camp recruit cap (exe check at 0x142484B00 is Denuvo-virtualized).
    inline constexpr int kCampRecruitCap = 100;

    // Isolated Ceremony Pool (Trust 50+) threshold & eligibility helper.
    // Kept in one parameterized block for easy adjustment or removal if patched.
    struct CeremonyPoolConfig
    {
        int trustThreshold   = 50;
        int trustRequestJump = 50;
    };
    inline constexpr CeremonyPoolConfig kCeremonyPoolCfg{};

    enum class CeremonyPoolStatus : uint8_t
    {
        None             = 0,
        EligibleInPool   = 1,
        IneligibleInPool = 2,
        IneligibleAtRisk = 3,
    };

    inline CeremonyPoolStatus EvaluateCeremonyPool(const BondNpc& npc,
                                                   const BondUserState& st,
                                                   const BondLiveState& live,
                                                   const CeremonyPoolConfig& cfg = kCeremonyPoolCfg)
    {
        if (!live.synced || !live.hasLiveFriendly || live.IsUsingRomanceAffinity())
            return CeremonyPoolStatus::None;
        if (npc.IsComradeOrGreymaneAlly() ||
            npc.IsUnrecruitable() ||
            (npc.charKey == kMatthiasCharKey && !IsMatthiasRevealed(st, live)) ||
            live.liveRecruited ||
            EffectiveStatus(st, live) >= kStatusRecruited)
            return CeremonyPoolStatus::None;
        // Decoupled from marriageable > 0 and includes Missable/Quest (former Cheat-Only) NPCs
        // so non-marriageable and quest-gated Workers are eligible for Festival 50+.
        if (live.liveFriendly >= cfg.trustThreshold)
            return CeremonyPoolStatus::EligibleInPool;
        return CeremonyPoolStatus::None;
    }

    inline void FormatTopRowCounters(char* buf, std::size_t bufSize,
                                     bool showCounts,
                                     const char* recruitedLbl, int recruitedCount,
                                     const char* inCampLbl, int inCampCount, int inCampTotal,
                                     const char* metLbl, int metCount, int metTotal)
    {
        if (showCounts)
            std::snprintf(buf, bufSize, "%s: %d/%d \xC2\xB7 %s: %d/%d \xC2\xB7 %s: %d/%d",
                          recruitedLbl, recruitedCount, kCampRecruitCap,
                          inCampLbl, inCampCount, inCampTotal,
                          metLbl, metCount, metTotal);
        else
            std::snprintf(buf, bufSize, "%s: %d/??? \xC2\xB7 %s: %d/??? \xC2\xB7 %s: %d/???",
                          recruitedLbl, recruitedCount,
                          inCampLbl, inCampCount,
                          metLbl, metCount);
    }

    // Subtle reminder note when a Marriageable NPC is currently employed/recruited.
    inline bool ShouldShowEmployedMarriageNote(const BondNpc& npc,
                                               const BondUserState& manual,
                                               const BondLiveState& live)
    {
        if (npc.marriageable == 0) return false;
        return (live.synced && live.liveRecruited) || manual.status == kStatusRecruited;
    }

    // TSV note escaping helpers
    std::string EscapeNote(const std::string& raw);
    std::string UnescapeNote(const std::string& escaped);
}

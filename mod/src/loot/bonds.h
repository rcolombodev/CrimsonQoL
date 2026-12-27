#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace ml::Bonds
{
    inline constexpr uint8_t kRoleEmploy          = 1u;  // Npc_Employ interaction
    inline constexpr uint8_t kRoleSkillWorker     = 2u;  // Single-block management skill worker
    inline constexpr uint8_t kRoleComrade         = 4u;  // Greymane Comrade (1-skill per slot)
    inline constexpr uint8_t kRoleNotable         = 8u;  // Notable NPC (sub 0x35/0x36 buff)
    inline constexpr uint8_t kRoleSynergyOnly     = 16u; // Only referenced in npcfriendlyinfo.dlc_01
    inline constexpr uint8_t kRoleWorkerMask      = kRoleEmploy | kRoleSkillWorker | kRoleComrade;
    inline constexpr uint8_t kRoleActionableMask  = kRoleEmploy | kRoleSkillWorker | kRoleComrade | kRoleNotable;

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

    struct BondNpc
    {
        uint32_t              charKey      = 0;
        std::string           nameEn;
        std::string           namePtBr;
        uint8_t               roles        = 0;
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
        int                   friendlyCount = 0;
        int                   hostileCount  = 0;
        std::string           loSearch;            // accent-folded lowercase searchable text
        std::string           sortKeyEn;           // accent-folded lowercase EN display name
        std::string           sortKeyPtBr;         // accent-folded lowercase PT-BR display name

        bool IsActionable()  const { return (roles & kRoleActionableMask) != 0; }
        bool IsWorker()      const { return (roles & kRoleWorkerMask) != 0; }
        bool IsNotable()     const { return (roles & kRoleNotable) != 0; }
        bool IsHybrid()      const { return IsNotable() && IsWorker(); }
        bool IsSynergyOnly() const { return roles == kRoleSynergyOnly; }
        uint32_t PortraitIconKey() const { return portrait.empty() ? 0u : (kPortraitKeyMask | charKey); }
    };

    struct BondUserState
    {
        uint8_t     status    = 0;
        uint8_t     relState  = 0;
        int16_t     trustLive = -1; // -1 in Phase 1; 0..100 reserved for Phase 2 live hooks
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

    enum class BondSubTab : int
    {
        All       = 0,
        Workers   = 1,
        Notables  = 2,
        Synergies = 3,
    };

    struct BondFilter
    {
        BondSubTab  subTab           = BondSubTab::All;
        std::string query;
        bool        onlyMarriageable = false;
        bool        onlyHybrids      = false;
        int         recruitFilter    = 0; // 0 = All, 1 = Recruited (status >= 2), 2 = Pending (status < 2)
        bool        onlyFavorites    = false;
        int         workerSubFilter  = 0; // 0 = All, 1 = Employable, 2 = Skill Workers, 3 = Comrades
        std::string disciplineEn;         // empty = All
        int         notableSubFilter = 0; // 0 = All, 1 = Timed Buffs, 2 = Gifts (durationS == 0), 3 = Hybrids
        int         synergyRelFilter = 0; // 0 = All, 1 = Friendly, 2 = Hostile
        bool        ptBr             = false; // Active UI language for alphabetical sorting
    };

    // Catalog & profile persistence lifecycle
    bool LoadCatalog();
    bool CatalogLoaded();
    void Load();
    bool Save(bool force = false);
    void SaveIfDirty(bool force = false);
    void ClearAll();
    uint64_t Version();

    // Catalog accessors
    const std::vector<BondNpc>&     All();
    const std::vector<BondSynergy>& Synergies();
    const std::vector<BondSkill>&   Skills();
    const BondNpc*                  Find(uint32_t charKey);
    const BondSkill*                FindSkill(uint32_t skillKey);
    std::vector<std::pair<uint32_t, uint8_t>> PartnersOf(uint32_t charKey);
    std::vector<std::string>        WorkerDisciplines();

    // Gift group readable labels (53 itemgroupinfo keys -> EN / PT-BR)
    const char* GiftGroupLabel(uint32_t groupKey, bool ptBr);
    bool        HasGiftGroupLabel(uint32_t groupKey);
    int         GiftGroupTableCount();
    std::string GiftDisplayName(const BondGift& gift, bool ptBr);

    // Facility hint localization (all 21 distinct facility_hint strings -> EN / PT-BR)
    const char* FacilityHintLabel(const std::string& hintEn, bool ptBr);
    bool        HasFacilityHintLabel(const std::string& hintEn);
    int         FacilityHintTableCount();

    // Search & filtering
    std::string FoldSearch(const char* utf8);
    std::vector<const BondNpc*>     QueryNpcs(const BondFilter& filter);
    std::vector<const BondSynergy*> QuerySynergies(const BondFilter& filter);

    // Per-profile user state accessors / mutators
    BondUserState StateOf(uint32_t charKey);
    void SetStatus(uint32_t charKey, uint8_t status);
    void SetRelState(uint32_t charKey, uint8_t relState);
    void SetFlag(uint32_t charKey, uint8_t flagBit, bool enabled);
    void SetNote(uint32_t charKey, const std::string& note);
    void SetUserState(uint32_t charKey, const BondUserState& st);

    // Sidebar progress counts (strictly actionable (roles & 15) != 0)
    int ActionableTotalCount();
    int RecruitedActionableCount();
    int WorkerTotalCount();
    int NotableTotalCount();
    int HybridTotalCount();

    // TSV note escaping helpers
    std::string EscapeNote(const std::string& raw);
    std::string UnescapeNote(const std::string& escaped);
}

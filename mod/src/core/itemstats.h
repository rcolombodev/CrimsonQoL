#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace ml
{
    struct ItemEnchantLevel
    {
        int                      level  = 0;
        int                      atk    = 0;
        int                      def    = 0;
        bool                     hasAtk = false;
        bool                     hasDef = false;
        std::string              raw;
        std::vector<std::string> bonuses; // secondary bonuses at this level (excluding standalone ATK/DEF)
    };

    struct ItemCombatStats
    {
        uint32_t                      key          = 0;
        int                           atk          = 0;
        int                           def          = 0;
        int                           endurance    = 0;
        int                           reqLevel     = 0;
        int                           sockets      = 0;
        std::string                   baseStatsRaw;
        std::vector<std::string>      baseBonuses;
        std::vector<ItemEnchantLevel> enchantLevels;
        std::vector<std::string>      skillsEn;
        std::vector<std::string>      skillsPtBr;

        const ItemEnchantLevel* FindEnchantLevel(int level) const;
        int MaxEnchantLevel() const;
        int EffectiveAtk(int enchantLevel, bool* outHasAtk = nullptr) const;
        int EffectiveDef(int enchantLevel, bool* outHasDef = nullptr) const;
        const std::vector<std::string>& Skills(bool ptBr) const;
    };

    namespace ItemStats
    {
        // Loads CrimsonQoL.itemstats.tsv (next to plugin, else embedded CQ_ITEMSTATS_TSV).
        bool Load();
        bool Loaded();
        const char* Source();
        int  Count();

        // O(1) lookup by item key; returns nullptr if not loaded or key not present.
        const ItemCombatStats* Find(uint32_t itemKey);

        // Returns skills_ptbr when active language is "pt-br" (and non-empty), else skills_en.
        const std::vector<std::string>& ActiveSkills(const ItemCombatStats& stats);

        // Pure TSV row parser exposed for unit tests.
        bool ParseTsvLine(const char* line, size_t len, ItemCombatStats& out);
    }
}

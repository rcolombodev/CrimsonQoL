#pragma once
#include <cstdint>
#include <string>

namespace ml::LocPack
{
    struct MountLoc
    {
        std::string name;
        std::string family;
        std::string desc;
        std::string stats;
        std::string trust;
    };

    struct PetLoc
    {
        std::string name;
        std::string region;
        std::string desc;
        std::string favFood;
        std::string trust;
        std::string tip;
    };

    // Maps UI / .ini language code (e.g. "en", "pt-br", "es-419", "zh-cn") to the
    // external pack suffix (e.g. "eng", "por-br", "spa-mx", "zho-cn"), or nullptr
    // when no local game-data pack mapping exists (e.g. "bg", "nl").
    const char* MapLangCode(const char* uiLang);

    // Reloads the external pack(s) under <asi_dir>\loc\ for the active UI language:
    //   - "" / "en":       eng only
    //   - "pt*":           por-br only (no eng fallback; caller falls back to embedded PT-BR)
    //   - other mapped:    <mapped> + eng fallback
    //   - unmapped codes:  eng fallback only (no PT-BR leak)
    // Returns true if at least one pack was loaded.
    bool Load(const char* uiLang);

    uint64_t    Version();
    const char* ActivePackCode();
    bool        HasActivePack();
    bool        HasFallbackPack();

    // Thread-safe copy helpers (safe from worker threads: craftroute, radarcache, recipes, engine).
    std::string CopyItemName(uint32_t key);
    std::string CopyEnemyName(const std::string& ptBrName);
    std::string CopyQuestName(const std::string& enName);
    std::string CopyNpcName(const std::string& enName);
    std::string CopyVendorName(const std::string& enName);
    std::string CopyRegionName(const std::string& enName);
    std::string TranslateQuestList(const std::string& rawBody);
    std::string TranslateEnemyList(const std::string& rawBody);
    std::string TranslateNpcList(const std::string& rawBody);
    std::string TranslateShopList(const std::string& rawBody);
    std::string TranslateRegion(const std::string& rawRegion);

    // Render-thread / post-load lookup references (valid until the next LocPack::Load call).
    const std::string& ItemName(uint32_t key);
    const std::string& ItemDesc(uint32_t key);
    const std::string& SetName(const std::string& setKey);
    const std::string& SetEffect(const std::string& setKey);
    const MountLoc*    FindMount(uint32_t synthKey);
    const PetLoc*      FindPet(uint32_t synthKey);
}

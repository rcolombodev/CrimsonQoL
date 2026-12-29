#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ml::Trade
{
    struct TradeGood
    {
        uint32_t    itemKey = 0;
        std::string nameEn;
        std::string namePtBr;
        std::string normEn;    // accent-folded lowercase EN name
        std::string normPtBr;  // accent-folded lowercase PT-BR name
    };

    struct TradeOffer
    {
        uint32_t itemKey = 0;
        int      stock   = 0;
        bool     sells   = true; // true = outpost sells (S), false = outpost buys/demands (B)
    };

    struct TradeOutpost
    {
        uint32_t    storeKey = 0;
        std::string storeStrKey;
        uint32_t    nodeKey  = 0;
        uint32_t    charKey  = 0;
        uint32_t    npcKey   = 0;
        std::string outpostEn;
        std::string outpostPtBr;
        std::string regionEn;
        std::string regionPtBr;
        std::string guildEn;
        std::string guildPtBr;
        std::string managerEn;
        std::string managerPtBr;
        bool        locSpoiler = false;
        bool        isWild     = false;
        std::vector<TradeOffer> sells;
        std::vector<TradeOffer> buys;

        // Precomputed accent-folded lowercase search fields (EN + PT-BR)
        std::string normOutpost;
        std::string normRegion;
        std::string normGuild;
        std::string normManager;
    };

    enum class MatchFilter : int
    {
        Sells = 0, // goods sold by outposts (default)
        Buys  = 1, // goods bought / demanded by outposts
        All   = 2, // both sold and bought goods
    };

    enum class LocationFilter : int
    {
        All      = 0, // both major outposts and wild trading stalls
        Outposts = 1, // major TradeManager outposts only
        Wild     = 2, // wild roadside trading stalls only
    };

    struct TradeMatch
    {
        const TradeOutpost*            outpost     = nullptr;
        bool                           discovered  = true;
        bool                           matchedMeta = false;
        std::vector<const TradeOffer*> matchedSells;
        std::vector<const TradeOffer*> matchedBuys;
    };

    // UTF-8 accent-folding + ASCII lowercase normalizer for EN/PT-BR search.
    std::string FoldSearchText(const std::string& utf8);

    // Load MasterLooter.trade.tsv from file beside plugin or embedded ML_TRADE_TSV RCDATA.
    bool LoadCatalog();
    bool Loaded();
    void ResetForTests();

    const std::vector<TradeOutpost>& Outposts();
    const TradeOutpost*              FindOutpost(uint32_t storeKey);
    const TradeGood*                 FindGood(uint32_t itemKey);
    int                              DistinctGoodCount();
    int                              DistinctSoldGoodCount();
    int                              OutpostCount();
    int                              WildTraderCount();
    bool                             HasSeller(uint32_t itemKey);

    // Display helpers respecting Spoiler Mode (masking unmet managers and their outpost/region).
    std::string DisplayOutpostName(const TradeOutpost& op, bool ptBr, bool spoilerMode, bool discovered);
    std::string DisplayRegionName(const TradeOutpost& op, bool ptBr, bool spoilerMode, bool discovered);
    std::string DisplayGuildName(const TradeOutpost& op, bool ptBr, bool spoilerMode, bool discovered);
    std::string DisplayManagerName(const TradeOutpost& op, bool ptBr, bool spoilerMode, bool discovered);
    std::string DisplayGoodName(const TradeGood& g, bool ptBr);

    // Query outposts by trade good (EN/PT-BR), outpost, region, guild, or Trade Manager NPC.
    // When spoilerMode is true, undiscovered outposts never match on masked metadata
    // (outpost/region/manager), preventing search-based spoiler leaks.
    std::vector<TradeMatch> Query(const std::string& rawQuery,
                                  MatchFilter filter,
                                  bool spoilerMode,
                                  const std::function<bool(const TradeOutpost&)>& discoveredFn = {},
                                  LocationFilter locFilter = LocationFilter::All);
}

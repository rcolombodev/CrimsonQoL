#include "loot/trade.h"

#include "core/log.h"
#include "core/paths.h"
#include "loot/bonds.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace ml::Trade
{
    namespace
    {
        static std::mutex                              g_mu;
        static bool                                    g_loaded = false;
        static std::vector<TradeOutpost>               g_outposts;
        static std::unordered_map<uint32_t, size_t>    g_outpostByKey;
        static std::unordered_map<uint32_t, TradeGood> g_goods;
        static std::unordered_set<uint32_t>            g_soldKeys;
        static int                                     g_distinctSold = 0;
        static int                                     g_outpostCount = 0;
        static int                                     g_wildCount    = 0;

        static void SplitTabs(const std::string& line, std::vector<std::string>& out)
        {
            out.clear();
            size_t start = 0;
            while (start <= line.size())
            {
                const size_t tab = line.find('\t', start);
                if (tab == std::string::npos)
                {
                    out.push_back(line.substr(start));
                    break;
                }
                out.push_back(line.substr(start, tab - start));
                start = tab + 1;
            }
        }

        static uint32_t ParseU32(const std::string& s)
        {
            if (s.empty()) return 0;
            return static_cast<uint32_t>(std::strtoul(s.c_str(), nullptr, 10));
        }

        static std::vector<std::string> TokenizeQuery(const std::string& folded)
        {
            std::vector<std::string> tokens;
            size_t i = 0;
            while (i < folded.size())
            {
                while (i < folded.size() && folded[i] == ' ') ++i;
                const size_t start = i;
                while (i < folded.size() && folded[i] != ' ') ++i;
                if (i > start)
                    tokens.push_back(folded.substr(start, i - start));
            }
            return tokens;
        }

        static bool AllTokensIn(const std::vector<std::string>& tokens, const std::string& haystack)
        {
            for (const std::string& tok : tokens)
            {
                if (haystack.find(tok) == std::string::npos)
                    return false;
            }
            return true;
        }
    }

    std::string FoldSearchText(const std::string& utf8)
    {
        std::string out;
        out.reserve(utf8.size());
        const size_t n = utf8.size();
        for (size_t i = 0; i < n; ++i)
        {
            const unsigned char c = static_cast<unsigned char>(utf8[i]);
            if (c < 0x80)
            {
                if (c >= 'A' && c <= 'Z')
                    out.push_back(static_cast<char>(c - 'A' + 'a'));
                else if (c == '\t' || c == '\r' || c == '\n')
                    out.push_back(' ');
                else
                    out.push_back(static_cast<char>(c));
                continue;
            }
            // UTF-8 Latin-1 Supplement (U+00C0..U+00FF -> 0xC3 0x80..0xBF)
            if (c == 0xC3 && i + 1 < n)
            {
                const unsigned char b = static_cast<unsigned char>(utf8[++i]);
                char folded = 0;
                switch (b)
                {
                case 0x80: case 0x81: case 0x82: case 0x83: case 0x84: case 0x85:
                case 0xA0: case 0xA1: case 0xA2: case 0xA3: case 0xA4: case 0xA5:
                    folded = 'a'; break;
                case 0x87: case 0xA7:
                    folded = 'c'; break;
                case 0x88: case 0x89: case 0x8A: case 0x8B:
                case 0xA8: case 0xA9: case 0xAA: case 0xAB:
                    folded = 'e'; break;
                case 0x8C: case 0x8D: case 0x8E: case 0x8F:
                case 0xAC: case 0xAD: case 0xAE: case 0xAF:
                    folded = 'i'; break;
                case 0x91: case 0xB1:
                    folded = 'n'; break;
                case 0x92: case 0x93: case 0x94: case 0x95: case 0x96:
                case 0xB2: case 0xB3: case 0xB4: case 0xB5: case 0xB6:
                    folded = 'o'; break;
                case 0x99: case 0x9A: case 0x9B: case 0x9C:
                case 0xB9: case 0xBA: case 0xBB: case 0xBC:
                    folded = 'u'; break;
                case 0x9D: case 0xBD: case 0xBF:
                    folded = 'y'; break;
                default:
                    break;
                }
                if (folded)
                {
                    out.push_back(folded);
                }
                else
                {
                    out.push_back(static_cast<char>(c));
                    out.push_back(static_cast<char>(b));
                }
                continue;
            }
            out.push_back(static_cast<char>(c));
        }
        return out;
    }

    bool LoadCatalog()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_loaded) return true;

        std::string raw;
        bool fromFile = false;
        if (!Paths::ReadDataText(L"MasterLooter.trade.tsv", L"ML_TRADE_TSV", raw, &fromFile))
        {
            LOG_ERR("[trade] Failed to load embedded or external MasterLooter.trade.tsv.");
            return false;
        }

        g_outposts.clear();
        g_outpostByKey.clear();
        g_goods.clear();
        g_soldKeys.clear();
        g_distinctSold = 0;
        g_outpostCount = 0;
        g_wildCount    = 0;

        std::vector<std::string> cols;
        size_t pos = 0;
        while (pos < raw.size())
        {
            size_t end = raw.find('\n', pos);
            if (end == std::string::npos) end = raw.size();
            std::string line = raw.substr(pos, end - pos);
            pos = end + 1;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == '#') continue;

            SplitTabs(line, cols);
            if (cols.empty()) continue;

            if (cols[0] == "O" && cols.size() >= 15)
            {
                TradeOutpost op;
                op.storeKey    = ParseU32(cols[1]);
                op.storeStrKey = cols[2];
                op.nodeKey     = ParseU32(cols[3]);
                op.charKey     = ParseU32(cols[4]);
                op.npcKey      = ParseU32(cols[5]);
                op.outpostEn   = cols[6];
                op.outpostPtBr = cols[7];
                op.regionEn    = cols[8];
                op.regionPtBr  = cols[9];
                op.guildEn     = cols[10];
                op.guildPtBr   = cols[11];
                op.managerEn   = cols[12];
                op.managerPtBr = cols[13];
                op.locSpoiler  = (std::atoi(cols[14].c_str()) != 0);
                op.isWild      = (cols.size() >= 16) && (std::atoi(cols[15].c_str()) != 0);

                op.normOutpost = FoldSearchText(op.outpostEn + " " + op.outpostPtBr);
                op.normRegion  = FoldSearchText(op.regionEn + " " + op.regionPtBr);
                op.normGuild   = FoldSearchText(op.guildEn + " " + op.guildPtBr);
                op.normManager = FoldSearchText(op.managerEn + " " + op.managerPtBr);

                if (op.storeKey != 0)
                {
                    if (op.isWild) ++g_wildCount;
                    else           ++g_outpostCount;
                    g_outpostByKey[op.storeKey] = g_outposts.size();
                    g_outposts.push_back(std::move(op));
                }
            }
            else if (cols[0] == "I" && cols.size() >= 4)
            {
                TradeGood g;
                g.itemKey  = ParseU32(cols[1]);
                g.nameEn   = cols[2];
                g.namePtBr = cols[3];
                g.normEn   = FoldSearchText(g.nameEn);
                g.normPtBr = FoldSearchText(g.namePtBr);
                if (g.itemKey != 0)
                    g_goods[g.itemKey] = std::move(g);
            }
            else if (cols[0] == "L" && cols.size() >= 5)
            {
                const uint32_t stk = ParseU32(cols[1]);
                const bool isSell  = (cols[2] == "S");
                const uint32_t ik  = ParseU32(cols[3]);
                const int stock    = std::atoi(cols[4].c_str());
                const auto it = g_outpostByKey.find(stk);
                if (it != g_outpostByKey.end() && ik != 0)
                {
                    TradeOffer off{ ik, stock, isSell };
                    if (isSell)
                    {
                        g_outposts[it->second].sells.push_back(off);
                        g_soldKeys.insert(ik);
                    }
                    else
                    {
                        g_outposts[it->second].buys.push_back(off);
                    }
                }
            }
        }

        g_distinctSold = static_cast<int>(g_soldKeys.size());
        g_loaded = !g_outposts.empty();
        LOG("[trade] Loaded %d trade locations (%d outposts, %d wild stalls), %d distinct trade goods (%d sold) from %s.",
            static_cast<int>(g_outposts.size()), g_outpostCount, g_wildCount,
            static_cast<int>(g_goods.size()), g_distinctSold,
            fromFile ? "MasterLooter.trade.tsv" : "embedded RCDATA");
        return g_loaded;
    }

    bool Loaded()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        return g_loaded;
    }

    void ResetForTests()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_loaded = false;
        g_outposts.clear();
        g_outpostByKey.clear();
        g_goods.clear();
        g_soldKeys.clear();
        g_distinctSold = 0;
        g_outpostCount = 0;
        g_wildCount    = 0;
    }

    const std::vector<TradeOutpost>& Outposts()
    {
        return g_outposts;
    }

    const TradeOutpost* FindOutpost(uint32_t storeKey)
    {
        const auto it = g_outpostByKey.find(storeKey);
        return (it != g_outpostByKey.end()) ? &g_outposts[it->second] : nullptr;
    }

    const TradeGood* FindGood(uint32_t itemKey)
    {
        const auto it = g_goods.find(itemKey);
        return (it != g_goods.end()) ? &it->second : nullptr;
    }

    int DistinctGoodCount()
    {
        return static_cast<int>(g_goods.size());
    }

    int DistinctSoldGoodCount()
    {
        return g_distinctSold;
    }

    int OutpostCount()
    {
        return g_outpostCount;
    }

    int WildTraderCount()
    {
        return g_wildCount;
    }

    bool HasSeller(uint32_t itemKey)
    {
        return g_soldKeys.find(itemKey) != g_soldKeys.end();
    }

    std::string DisplayOutpostName(const TradeOutpost& op, bool ptBr, bool spoilerMode, bool discovered)
    {
        if (spoilerMode && (!discovered || op.locSpoiler))
            return "???";
        return (ptBr && !op.outpostPtBr.empty()) ? op.outpostPtBr : op.outpostEn;
    }

    std::string DisplayRegionName(const TradeOutpost& op, bool ptBr, bool spoilerMode, bool discovered)
    {
        if (spoilerMode && (!discovered || op.locSpoiler))
            return "???";
        return (ptBr && !op.regionPtBr.empty()) ? op.regionPtBr : op.regionEn;
    }

    std::string DisplayGuildName(const TradeOutpost& op, bool ptBr, bool spoilerMode, bool discovered)
    {
        if (spoilerMode && (!discovered || op.locSpoiler))
            return "???";
        return (ptBr && !op.guildPtBr.empty()) ? op.guildPtBr : op.guildEn;
    }

    std::string DisplayManagerName(const TradeOutpost& op, bool ptBr, bool spoilerMode, bool discovered)
    {
        if (spoilerMode && !discovered)
            return "???";
        return (ptBr && !op.managerPtBr.empty()) ? op.managerPtBr : op.managerEn;
    }

    std::string DisplayGoodName(const TradeGood& g, bool ptBr)
    {
        return (ptBr && !g.namePtBr.empty()) ? g.namePtBr : g.nameEn;
    }

    std::vector<TradeMatch> Query(const std::string& rawQuery,
                                  MatchFilter filter,
                                  bool spoilerMode,
                                  const std::function<bool(const TradeOutpost&)>& discoveredFn,
                                  LocationFilter locFilter)
    {
        std::vector<TradeMatch> out;
        if (!g_loaded) return out;

        const std::vector<std::string> tokens = TokenizeQuery(FoldSearchText(rawQuery));
        const bool hasQuery = !tokens.empty();

        for (const TradeOutpost& op : g_outposts)
        {
            if (locFilter == LocationFilter::Outposts && op.isWild) continue;
            if (locFilter == LocationFilter::Wild && !op.isWild) continue;
            const bool discovered = !spoilerMode
                ? true
                : (discoveredFn ? discoveredFn(op) : Bonds::IsNpcVisible(op.charKey, true));

            TradeMatch m;
            m.outpost    = &op;
            m.discovered = discovered;

            const bool canMatchMeta = !spoilerMode || (discovered && !op.locSpoiler);
            if (hasQuery && canMatchMeta)
            {
                const std::string metaBlob = op.normOutpost + " " + op.normRegion + " " +
                                             op.normGuild + " " + op.normManager;
                m.matchedMeta = AllTokensIn(tokens, metaBlob);
            }

            const bool wantSells = (filter == MatchFilter::Sells || filter == MatchFilter::All);
            const bool wantBuys  = (filter == MatchFilter::Buys  || filter == MatchFilter::All);

            if (wantSells)
            {
                for (const TradeOffer& offer : op.sells)
                {
                    if (!hasQuery || m.matchedMeta)
                    {
                        m.matchedSells.push_back(&offer);
                        continue;
                    }
                    const TradeGood* g = FindGood(offer.itemKey);
                    if (g && AllTokensIn(tokens, g->normEn + " " + g->normPtBr))
                        m.matchedSells.push_back(&offer);
                }
            }

            if (wantBuys)
            {
                for (const TradeOffer& offer : op.buys)
                {
                    if (!hasQuery || m.matchedMeta)
                    {
                        m.matchedBuys.push_back(&offer);
                        continue;
                    }
                    const TradeGood* g = FindGood(offer.itemKey);
                    if (g && AllTokensIn(tokens, g->normEn + " " + g->normPtBr))
                        m.matchedBuys.push_back(&offer);
                }
            }

            const bool hasGoodHit = !m.matchedSells.empty() || !m.matchedBuys.empty();
            if (!hasQuery)
            {
                if (hasGoodHit)
                    out.push_back(std::move(m));
            }
            else if (m.matchedMeta || hasGoodHit)
            {
                out.push_back(std::move(m));
            }
        }

        // Put outposts with direct sold-good matches first, then discovered, then major outposts before wild stalls, then storeKey order.
        std::stable_sort(out.begin(), out.end(), [&](const TradeMatch& a, const TradeMatch& b) {
            const bool aSell = !a.matchedSells.empty();
            const bool bSell = !b.matchedSells.empty();
            if (aSell != bSell) return aSell > bSell;
            if (a.discovered != b.discovered) return a.discovered > b.discovered;
            if (a.outpost->isWild != b.outpost->isWild) return a.outpost->isWild < b.outpost->isWild;
            return a.outpost->storeKey < b.outpost->storeKey;
        });

        return out;
    }
}

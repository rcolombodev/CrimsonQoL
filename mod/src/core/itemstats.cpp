#include "itemstats.h"

#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unordered_map>

#include "log.h"
#include "paths.h"
#include "text.h"

namespace ml
{
    namespace
    {
        std::string TrimView(const char* s, size_t len)
        {
            size_t a = 0;
            while (a < len && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
            size_t b = len;
            while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
            return std::string(s + a, b - a);
        }

        // Matches exact standalone stat token like "ATK +12", "ATK -1000", or "DEF +5".
        bool TryParseNamedIntStat(const std::string& token, const char* name, int& outVal)
        {
            const size_t nlen = std::strlen(name);
            if (token.size() <= nlen) return false;
            if (token.compare(0, nlen, name) != 0) return false;
            if (token[nlen] != ' ' && token[nlen] != '+' && token[nlen] != '-') return false;

            const char* p = token.c_str() + nlen;
            while (*p == ' ') ++p;
            if (!*p) return false;

            char* end = nullptr;
            const long v = std::strtol(p, &end, 10);
            if (end == p) return false;
            while (*end == ' ') ++end;
            if (*end != '\0') return false;

            outVal = static_cast<int>(v);
            return true;
        }

        void SplitDelim(const std::string& src, char delim, std::vector<std::string>& out)
        {
            out.clear();
            size_t pos = 0;
            while (pos < src.size())
            {
                size_t d = src.find(delim, pos);
                if (d == std::string::npos) d = src.size();
                std::string tok = TrimView(src.data() + pos, d - pos);
                if (!tok.empty()) out.push_back(std::move(tok));
                pos = (d < src.size()) ? (d + 1) : d;
            }
        }

        void ParseSkills(const std::string& src, std::vector<std::string>& out)
        {
            out.clear();
            if (src.empty()) return;
            size_t pos = 0;
            while (pos < src.size())
            {
                size_t d = src.find('|', pos);
                if (d == std::string::npos) d = src.size();
                std::string tok = TrimView(src.data() + pos, d - pos);
                if (!tok.empty()) out.push_back(std::move(tok));
                pos = (d < src.size()) ? (d + 1) : d;
            }
        }

        void ParseEnchantStats(const std::string& src, std::vector<ItemEnchantLevel>& out)
        {
            out.clear();
            if (src.empty()) return;

            std::vector<std::string> segments;
            SplitDelim(src, ';', segments);
            for (const std::string& seg : segments)
            {
                if (seg.size() < 3 || seg[0] != '+') continue;
                char* colon = nullptr;
                const long lvl = std::strtol(seg.c_str() + 1, &colon, 10);
                if (lvl <= 0 || !colon) continue;
                while (*colon == ' ') ++colon;
                if (*colon != ':') continue;
                ++colon;
                while (*colon == ' ') ++colon;

                ItemEnchantLevel entry;
                entry.level = static_cast<int>(lvl);
                entry.raw   = TrimView(colon, seg.size() - static_cast<size_t>(colon - seg.c_str()));

                std::vector<std::string> parts;
                SplitDelim(entry.raw, ',', parts);
                for (std::string& part : parts)
                {
                    int statVal = 0;
                    if (TryParseNamedIntStat(part, "ATK", statVal))
                    {
                        entry.atk    = statVal;
                        entry.hasAtk = true;
                    }
                    else if (TryParseNamedIntStat(part, "DEF", statVal))
                    {
                        entry.def    = statVal;
                        entry.hasDef = true;
                    }
                    else
                    {
                        entry.bonuses.push_back(std::move(part));
                    }
                }
                out.push_back(std::move(entry));
            }

            std::sort(out.begin(), out.end(), [](const ItemEnchantLevel& a, const ItemEnchantLevel& b) {
                return a.level < b.level;
            });
        }
    } // namespace

    const ItemEnchantLevel* ItemCombatStats::FindEnchantLevel(int level) const
    {
        if (level <= 0) return nullptr;
        for (const ItemEnchantLevel& el : enchantLevels)
        {
            if (el.level == level) return &el;
        }
        return nullptr;
    }

    int ItemCombatStats::MaxEnchantLevel() const
    {
        return enchantLevels.empty() ? 0 : enchantLevels.back().level;
    }

    int ItemCombatStats::EffectiveAtk(int enchantLevel, bool* outHasAtk) const
    {
        if (const ItemEnchantLevel* el = FindEnchantLevel(enchantLevel))
        {
            if (el->hasAtk)
            {
                if (outHasAtk) *outHasAtk = true;
                return el->atk;
            }
        }
        if (outHasAtk) *outHasAtk = (atk > 0);
        return atk;
    }

    int ItemCombatStats::EffectiveDef(int enchantLevel, bool* outHasDef) const
    {
        if (const ItemEnchantLevel* el = FindEnchantLevel(enchantLevel))
        {
            if (el->hasDef)
            {
                if (outHasDef) *outHasDef = true;
                return el->def;
            }
        }
        if (outHasDef) *outHasDef = (def > 0);
        return def;
    }

    const std::vector<std::string>& ItemCombatStats::Skills(bool ptBr) const
    {
        if (ptBr && !skillsPtBr.empty())
            return skillsPtBr;
        return skillsEn;
    }

    namespace ItemStats
    {
        static std::mutex                                    g_mu;
        static std::atomic<bool>                             g_loaded{ false };
        static bool                                          g_fromFile = false;
        static std::unordered_map<uint32_t, ItemCombatStats> g_byKey;

        bool ParseTsvLine(const char* line, size_t len, ItemCombatStats& out)
        {
            out = ItemCombatStats{};
            if (!line || len == 0) return false;

            std::vector<std::string> cols;
            cols.reserve(10);
            size_t pos = 0;
            while (pos <= len)
            {
                const void* t = std::memchr(line + pos, '\t', len - pos);
                if (!t)
                {
                    cols.emplace_back(line + pos, len - pos);
                    break;
                }
                const size_t tabPos = static_cast<size_t>(static_cast<const char*>(t) - line);
                cols.emplace_back(line + pos, tabPos - pos);
                pos = tabPos + 1;
            }

            if (cols.size() < 6 || cols[0].empty()) return false;
            char* endp = nullptr;
            const unsigned long keyVal = std::strtoul(cols[0].c_str(), &endp, 10);
            if (!keyVal || endp == cols[0].c_str()) return false;

            out.key       = static_cast<uint32_t>(keyVal);
            out.atk       = std::atoi(cols[1].c_str());
            out.def       = std::atoi(cols[2].c_str());
            out.endurance = std::atoi(cols[3].c_str());
            out.reqLevel  = std::atoi(cols[4].c_str());
            out.sockets   = std::atoi(cols[5].c_str());

            if (cols.size() > 6 && !cols[6].empty())
            {
                out.baseStatsRaw = cols[6];
                SplitDelim(cols[6], ';', out.baseBonuses);
            }
            if (cols.size() > 7 && !cols[7].empty())
                ParseEnchantStats(cols[7], out.enchantLevels);
            if (cols.size() > 8 && !cols[8].empty())
                ParseSkills(cols[8], out.skillsEn);
            if (cols.size() > 9 && !cols[9].empty())
                ParseSkills(cols[9], out.skillsPtBr);

            return true;
        }

        bool Load()
        {
            if (g_loaded.load(std::memory_order_acquire))
                return !g_byKey.empty();

            std::lock_guard<std::mutex> lk(g_mu);
            if (g_loaded.load(std::memory_order_relaxed))
                return !g_byKey.empty();

            std::string text;
            bool fromFile = false;
            if (!Paths::ReadDataText(L"CrimsonQoL.itemstats.tsv", L"CQ_ITEMSTATS_TSV", text, &fromFile))
                return false;

            std::unordered_map<uint32_t, ItemCombatStats> parsed;
            parsed.reserve(4500);

            size_t pos = 0;
            bool header = true;
            while (pos < text.size())
            {
                size_t eol = text.find('\n', pos);
                if (eol == std::string::npos) eol = text.size();
                size_t lineLen = eol - pos;
                if (lineLen > 0 && text[pos + lineLen - 1] == '\r') --lineLen;
                if (lineLen > 0)
                {
                    if (header && lineLen >= 4 && text.compare(pos, 4, "key\t") == 0)
                    {
                        header = false;
                    }
                    else
                    {
                        header = false;
                        ItemCombatStats entry;
                        if (ParseTsvLine(text.data() + pos, lineLen, entry))
                            parsed.insert_or_assign(entry.key, std::move(entry));
                    }
                }
                pos = (eol < text.size()) ? (eol + 1) : eol;
            }

            g_byKey    = std::move(parsed);
            g_fromFile = fromFile;
            g_loaded.store(true, std::memory_order_release);
            LOG("[itemstats] loaded combat stats for %d items (%s)",
                static_cast<int>(g_byKey.size()), fromFile ? "file" : "embedded");
            return !g_byKey.empty();
        }

        bool Loaded()
        {
            return g_loaded.load(std::memory_order_acquire) && !g_byKey.empty();
        }

        const char* Source()
        {
            return g_fromFile ? "file next to the plugin" : "built into the plugin";
        }

        int Count()
        {
            if (!g_loaded.load(std::memory_order_acquire)) return 0;
            return static_cast<int>(g_byKey.size());
        }

        const ItemCombatStats* Find(uint32_t itemKey)
        {
            if (!itemKey || !g_loaded.load(std::memory_order_acquire)) return nullptr;
            const auto it = g_byKey.find(itemKey);
            return (it != g_byKey.end()) ? &it->second : nullptr;
        }

        const std::vector<std::string>& ActiveSkills(const ItemCombatStats& stats)
        {
            const char* lang = Text::Language();
            const bool isPtBr = (lang && _stricmp(lang, "pt-br") == 0);
            return stats.Skills(isPtBr);
        }
    }
}

#include "core/locpack.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <shared_mutex>
#include <unordered_map>
#include <vector>

#include "core/log.h"
#include "core/paths.h"

namespace ml::LocPack
{
    namespace
    {
        struct ItemLoc
        {
            std::string name;
            std::string desc;
        };

        struct Pack
        {
            std::string code;
            std::unordered_map<uint32_t, ItemLoc>     items;
            std::unordered_map<std::string, std::string> setNames;
            std::unordered_map<std::string, std::string> setEffects;
            std::unordered_map<uint32_t, MountLoc>    mounts;
            std::unordered_map<uint32_t, PetLoc>      pets;
            std::unordered_map<std::string, std::string> enemies; // lowercase PT-BR -> localized (C)
            std::unordered_map<std::string, std::string> quests;  // exact EN -> localized (Q)
            std::unordered_map<std::string, std::string> npcs;    // lowercase EN -> localized (N)
            std::unordered_map<std::string, std::string> vendors; // lowercase EN -> localized (V)
            std::unordered_map<std::string, std::string> regions; // lowercase EN -> localized (R)
        };

        struct LangMapEntry
        {
            const char* ui;
            const char* pack;
        };

        static const LangMapEntry kLangMap[] = {
            { "en",     "eng"    },
            { "pt-br",  "por-br" },
            { "es",     "spa-es" },
            { "es-419", "spa-mx" },
            { "fr",     "fre"    },
            { "de",     "ger"    },
            { "it",     "ita"    },
            { "ja",     "jpn"    },
            { "ko",     "kor"    },
            { "ru",     "rus"    },
            { "tr",     "tur"    },
            { "pl",     "pol"    },
            { "zh-cn",  "zho-cn" },
            { "zh-tw",  "zho-tw" },
        };

        std::shared_mutex     g_mu;
        std::unique_ptr<Pack> g_active;
        std::unique_ptr<Pack> g_fallback;
        std::string           g_activeUi;
        std::string           g_activeCode;
        std::atomic<uint64_t> g_version{ 0 };
        const std::string     g_empty;

        bool IsPtUi(const char* uiLang)
        {
            return uiLang && _strnicmp(uiLang, "pt", 2) == 0;
        }

        // ASCII + Latin-1/UTF-8 lowercase matching Python str.lower() for Latin accented names.
        std::string LowerUtf8Key(const std::string& s)
        {
            std::string out;
            out.reserve(s.size());
            for (size_t i = 0; i < s.size(); ++i)
            {
                const unsigned char c = static_cast<unsigned char>(s[i]);
                if (c >= 'A' && c <= 'Z')
                {
                    out.push_back(static_cast<char>(c - 'A' + 'a'));
                }
                else if (c == 0xC3 && i + 1 < s.size())
                {
                    const unsigned char c2 = static_cast<unsigned char>(s[i + 1]);
                    out.push_back(static_cast<char>(c));
                    // UTF-8 Latin-1 uppercase U+00C0..U+00DE (0x80..0x9E, excl. 0x97) -> +0x20
                    if (c2 >= 0x80 && c2 <= 0x9E && c2 != 0x97)
                        out.push_back(static_cast<char>(c2 + 0x20));
                    else
                        out.push_back(static_cast<char>(c2));
                    ++i;
                }
                else
                {
                    out.push_back(static_cast<char>(c));
                }
            }
            return out;
        }

        std::string Unescape(const std::string& raw)
        {
            if (raw.find('\\') == std::string::npos) return raw;
            std::string out;
            out.reserve(raw.size());
            for (size_t i = 0; i < raw.size(); ++i)
            {
                if (raw[i] == '\\' && i + 1 < raw.size())
                {
                    if (raw[i + 1] == 'n') { out.push_back('\n'); ++i; continue; }
                    if (raw[i + 1] == 't') { out.push_back('\t'); ++i; continue; }
                    if (raw[i + 1] == '\\') { out.push_back('\\'); ++i; continue; }
                }
                out.push_back(raw[i]);
            }
            return out;
        }

        void SplitTabs(const std::string& line, std::vector<std::string>& cols)
        {
            cols.clear();
            size_t pos = 0;
            while (pos <= line.size())
            {
                const size_t tab = line.find('\t', pos);
                if (tab == std::string::npos)
                {
                    cols.push_back(line.substr(pos));
                    break;
                }
                cols.push_back(line.substr(pos, tab - pos));
                pos = tab + 1;
            }
        }

        std::unique_ptr<Pack> LoadPackFile(const char* packCode)
        {
            if (!packCode || !*packCode) return nullptr;
            wchar_t rel[128];
            _snwprintf_s(rel, _TRUNCATE, L"loc\\CrimsonQoL.loc.%hs.tsv", packCode);

            // Build RCDATA resource name: e.g. "eng" -> "CQ_LOC_ENG", "por-br" -> "CQ_LOC_POR_BR".
            wchar_t resName[64] = L"CQ_LOC_";
            size_t rw = 7;
            for (const char* p = packCode; *p && rw + 1 < std::size(resName); ++p)
            {
                const unsigned char ch = static_cast<unsigned char>(*p);
                resName[rw++] = (ch == '-') ? L'_' : static_cast<wchar_t>(std::toupper(ch));
            }
            resName[rw] = L'\0';

            std::string text;
            bool fromFile = false;
            if (!Paths::ReadDataText(rel, resName, text, &fromFile) || text.empty())
                return nullptr;

            auto pack = std::make_unique<Pack>();
            pack->code = packCode;
            pack->items.reserve(9000);
            pack->quests.reserve(11000);
            pack->enemies.reserve(512);
            pack->setNames.reserve(160);
            pack->setEffects.reserve(160);
            pack->mounts.reserve(64);
            pack->pets.reserve(128);
            pack->npcs.reserve(768);
            pack->vendors.reserve(640);
            pack->regions.reserve(1200);

            std::vector<std::string> cols;
            cols.reserve(8);
            size_t pos = 0;
            if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
                static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF)
            {
                pos = 3;
            }

            while (pos < text.size())
            {
                size_t eol = text.find('\n', pos);
                if (eol == std::string::npos) eol = text.size();
                size_t len = eol - pos;
                if (len > 0 && text[pos + len - 1] == '\r') --len;
                if (len > 0 && text[pos] != '#')
                {
                    SplitTabs(text.substr(pos, len), cols);
                    if (cols.size() >= 3)
                    {
                        const std::string& tag = cols[0];
                        if (tag == "I")
                        {
                            const uint32_t key = static_cast<uint32_t>(strtoul(cols[1].c_str(), nullptr, 10));
                            if (key)
                            {
                                ItemLoc il;
                                il.name = Unescape(cols[2]);
                                if (cols.size() >= 4) il.desc = Unescape(cols[3]);
                                pack->items[key] = std::move(il);
                            }
                        }
                        else if (tag == "SN")
                        {
                            if (!cols[1].empty() && !cols[2].empty())
                                pack->setNames[cols[1]] = Unescape(cols[2]);
                        }
                        else if (tag == "SE")
                        {
                            if (!cols[1].empty() && !cols[2].empty())
                                pack->setEffects[cols[1]] = Unescape(cols[2]);
                        }
                        else if (tag == "M")
                        {
                            const uint32_t sk = static_cast<uint32_t>(strtoul(cols[1].c_str(), nullptr, 10));
                            if (sk)
                            {
                                MountLoc ml;
                                ml.name = Unescape(cols[2]);
                                if (cols.size() >= 4) ml.family = Unescape(cols[3]);
                                if (cols.size() >= 5) ml.desc = Unescape(cols[4]);
                                if (cols.size() >= 6) ml.stats = Unescape(cols[5]);
                                if (cols.size() >= 7) ml.trust = Unescape(cols[6]);
                                pack->mounts[sk] = std::move(ml);
                            }
                        }
                        else if (tag == "P")
                        {
                            const uint32_t sk = static_cast<uint32_t>(strtoul(cols[1].c_str(), nullptr, 10));
                            if (sk)
                            {
                                PetLoc pl;
                                pl.name = Unescape(cols[2]);
                                if (cols.size() >= 4) pl.region = Unescape(cols[3]);
                                if (cols.size() >= 5) pl.desc = Unescape(cols[4]);
                                if (cols.size() >= 6) pl.favFood = Unescape(cols[5]);
                                if (cols.size() >= 7) pl.trust = Unescape(cols[6]);
                                if (cols.size() >= 8) pl.tip = Unescape(cols[7]);
                                pack->pets[sk] = std::move(pl);
                            }
                        }
                        else if (tag == "C")
                        {
                            if (!cols[1].empty() && !cols[2].empty())
                                pack->enemies[LowerUtf8Key(cols[1])] = Unescape(cols[2]);
                        }
                        else if (tag == "Q")
                        {
                            if (!cols[1].empty() && !cols[2].empty())
                                pack->quests[cols[1]] = Unescape(cols[2]);
                        }
                        else if (tag == "N")
                        {
                            if (!cols[1].empty() && !cols[2].empty())
                                pack->npcs[LowerUtf8Key(cols[1])] = Unescape(cols[2]);
                        }
                        else if (tag == "V")
                        {
                            if (!cols[1].empty() && !cols[2].empty())
                                pack->vendors[LowerUtf8Key(cols[1])] = Unescape(cols[2]);
                        }
                        else if (tag == "R")
                        {
                            if (!cols[1].empty() && !cols[2].empty())
                                pack->regions[LowerUtf8Key(cols[1])] = Unescape(cols[2]);
                        }
                    }
                }
                pos = (eol < text.size()) ? (eol + 1) : eol;
            }

            LOG("[locpack] loaded loc\\CrimsonQoL.loc.%s.tsv (%zu items, %zu sets, %zu mounts, %zu pets, %zu enemies, %zu quests, %zu npcs, %zu vendors, %zu regions)",
                packCode, pack->items.size(), pack->setNames.size(), pack->mounts.size(),
                pack->pets.size(), pack->enemies.size(), pack->quests.size(),
                pack->npcs.size(), pack->vendors.size(), pack->regions.size());
            return pack;
        }

        const std::string& LookupNpcLocked(const std::string& enName)
        {
            if (enName.empty()) return g_empty;
            const std::string lo = LowerUtf8Key(enName);
            if (g_active)
            {
                const auto it = g_active->npcs.find(lo);
                if (it != g_active->npcs.end() && !it->second.empty()) return it->second;
            }
            if (g_fallback)
            {
                const auto it = g_fallback->npcs.find(lo);
                if (it != g_fallback->npcs.end() && !it->second.empty()) return it->second;
            }
            return g_empty;
        }

        const std::string& LookupVendorLocked(const std::string& enName)
        {
            if (enName.empty()) return g_empty;
            const std::string lo = LowerUtf8Key(enName);
            if (g_active)
            {
                const auto it = g_active->vendors.find(lo);
                if (it != g_active->vendors.end() && !it->second.empty()) return it->second;
            }
            if (g_fallback)
            {
                const auto it = g_fallback->vendors.find(lo);
                if (it != g_fallback->vendors.end() && !it->second.empty()) return it->second;
            }
            return g_empty;
        }

        const std::string& LookupRegionLocked(const std::string& enName)
        {
            if (enName.empty()) return g_empty;
            const std::string lo = LowerUtf8Key(enName);
            if (g_active)
            {
                const auto it = g_active->regions.find(lo);
                if (it != g_active->regions.end() && !it->second.empty()) return it->second;
            }
            if (g_fallback)
            {
                const auto it = g_fallback->regions.find(lo);
                if (it != g_fallback->regions.end() && !it->second.empty()) return it->second;
            }
            return g_empty;
        }

        void TrimSpaces(std::string& s)
        {
            while (!s.empty() && s.front() == ' ') s.erase(s.begin());
            while (!s.empty() && s.back() == ' ') s.pop_back();
        }

        // Parenthesis-aware comma splitter that preserves PT-BR comma epithets (e.g. "Boris, o Bebum").
        void SplitTopLevelList(const std::string& s, std::vector<std::string>& out, bool keepPtEpithets)
        {
            out.clear();
            int depth = 0;
            size_t start = 0;
            for (size_t i = 0; i < s.size(); ++i)
            {
                const char ch = s[i];
                if (ch == '(') { ++depth; }
                else if (ch == ')') { if (depth > 0) --depth; }
                else if (ch == ',' && depth == 0)
                {
                    if (keepPtEpithets)
                    {
                        const size_t n = s.size() - (i + 1);
                        const char* r = s.c_str() + i + 1;
                        if ((n >= 3 && (std::strncmp(r, " o ", 3) == 0 || std::strncmp(r, " a ", 3) == 0)) ||
                            (n >= 4 && (std::strncmp(r, " os ", 4) == 0 || std::strncmp(r, " as ", 4) == 0)))
                        {
                            continue;
                        }
                    }
                    std::string tok = s.substr(start, i - start);
                    TrimSpaces(tok);
                    if (!tok.empty()) out.push_back(std::move(tok));
                    start = i + 1;
                }
            }
            std::string tail = s.substr(start);
            TrimSpaces(tail);
            if (!tail.empty()) out.push_back(std::move(tail));
        }

        std::string TranslateShopAtomLocked(const std::string& atom)
        {
            if (atom.empty() || atom.compare(0, 6, "Store_") == 0) return atom;
            static constexpr const char* kEmDash = " \xE2\x80\x94 ";
            const size_t dash = atom.find(kEmDash);
            if (dash != std::string::npos)
            {
                std::string lhs = atom.substr(0, dash);
                std::string rhs = atom.substr(dash + 5);
                TrimSpaces(lhs);
                TrimSpaces(rhs);
                const std::string& tl = LookupVendorLocked(lhs);
                const std::string& tr = LookupRegionLocked(rhs);
                if (!tl.empty() || !tr.empty())
                    return (!tl.empty() ? tl : lhs) + kEmDash + (!tr.empty() ? tr : rhs);
                return atom;
            }
            const std::string& hit = LookupVendorLocked(atom);
            return !hit.empty() ? hit : atom;
        }

        const std::string& LookupEnemyLocked(const std::string& ptBrName)
        {
            if (ptBrName.empty()) return g_empty;
            const std::string lo = LowerUtf8Key(ptBrName);
            if (g_active)
            {
                const auto it = g_active->enemies.find(lo);
                if (it != g_active->enemies.end() && !it->second.empty()) return it->second;
            }
            if (g_fallback)
            {
                const auto it = g_fallback->enemies.find(lo);
                if (it != g_fallback->enemies.end() && !it->second.empty()) return it->second;
            }
            return g_empty;
        }

        const std::string& LookupQuestLocked(const std::string& enName)
        {
            if (enName.empty()) return g_empty;
            if (g_active)
            {
                const auto it = g_active->quests.find(enName);
                if (it != g_active->quests.end() && !it->second.empty()) return it->second;
            }
            if (g_fallback)
            {
                const auto it = g_fallback->quests.find(enName);
                if (it != g_fallback->quests.end() && !it->second.empty()) return it->second;
            }
            return g_empty;
        }
    }

    const char* MapLangCode(const char* uiLang)
    {
        if (!uiLang || !*uiLang) return "eng";
        for (const auto& entry : kLangMap)
        {
            if (_stricmp(uiLang, entry.ui) == 0)
                return entry.pack;
        }
        return nullptr;
    }

    bool Load(const char* uiLang)
    {
        const char* normalizedUi = (uiLang && *uiLang) ? uiLang : "en";
        const bool isPt = IsPtUi(normalizedUi);
        const bool isEn = (_stricmp(normalizedUi, "en") == 0);
        const char* mapped = MapLangCode(normalizedUi);
        if (isPt && !mapped) mapped = "por-br"; // pt / pt-pt fall back to por-br pack if present

        std::unique_lock<std::shared_mutex> lk(g_mu);
        if (g_activeUi == normalizedUi && g_version.load(std::memory_order_relaxed) != 0)
            return g_active != nullptr || g_fallback != nullptr;

        std::unique_ptr<Pack> newActive;
        std::unique_ptr<Pack> newFallback;

        const bool wantEngFallback = (!isPt && !isEn);
        // Reuse existing packs when switching between languages to avoid redundant disk reads.
        auto takeOrLoad = [&](const char* code) -> std::unique_ptr<Pack> {
            if (!code || !*code) return nullptr;
            if (g_active && g_active->code == code) return std::move(g_active);
            if (g_fallback && g_fallback->code == code) return std::move(g_fallback);
            return LoadPackFile(code);
        };

        if (mapped)
            newActive = takeOrLoad(mapped);
        if (wantEngFallback)
            newFallback = takeOrLoad("eng");

        g_active = std::move(newActive);
        g_fallback = std::move(newFallback);
        g_activeUi = normalizedUi;
        g_activeCode = g_active ? g_active->code : (g_fallback ? g_fallback->code : "");
        g_version.fetch_add(1, std::memory_order_release);

        if (!g_active && !g_fallback)
            LOG("[locpack] no external loc pack found for \"%s\" (using embedded fallback)", normalizedUi);
        return g_active != nullptr || g_fallback != nullptr;
    }

    uint64_t Version() { return g_version.load(std::memory_order_acquire); }

    const char* ActivePackCode()
    {
        std::shared_lock<std::shared_mutex> lk(g_mu);
        return g_activeCode.c_str();
    }

    bool HasActivePack()
    {
        std::shared_lock<std::shared_mutex> lk(g_mu);
        return g_active != nullptr;
    }

    bool HasFallbackPack()
    {
        std::shared_lock<std::shared_mutex> lk(g_mu);
        return g_fallback != nullptr;
    }

    std::string CopyItemName(uint32_t key)
    {
        if (!key) return {};
        std::shared_lock<std::shared_mutex> lk(g_mu);
        if (g_active)
        {
            const auto it = g_active->items.find(key);
            if (it != g_active->items.end() && !it->second.name.empty()) return it->second.name;
        }
        if (g_fallback)
        {
            const auto it = g_fallback->items.find(key);
            if (it != g_fallback->items.end() && !it->second.name.empty()) return it->second.name;
        }
        return {};
    }

    std::string CopyEnemyName(const std::string& ptBrName)
    {
        if (ptBrName.empty()) return {};
        std::shared_lock<std::shared_mutex> lk(g_mu);
        return LookupEnemyLocked(ptBrName);
    }

    std::string CopyQuestName(const std::string& enName)
    {
        if (enName.empty()) return {};
        std::shared_lock<std::shared_mutex> lk(g_mu);
        return LookupQuestLocked(enName);
    }

    std::string CopyNpcName(const std::string& enName)
    {
        if (enName.empty()) return {};
        std::shared_lock<std::shared_mutex> lk(g_mu);
        return LookupNpcLocked(enName);
    }

    std::string CopyVendorName(const std::string& enName)
    {
        if (enName.empty()) return {};
        std::shared_lock<std::shared_mutex> lk(g_mu);
        return LookupVendorLocked(enName);
    }

    std::string CopyRegionName(const std::string& enName)
    {
        if (enName.empty()) return {};
        std::shared_lock<std::shared_mutex> lk(g_mu);
        return LookupRegionLocked(enName);
    }

    std::string TranslateQuestList(const std::string& rawBody)
    {
        if (rawBody.empty()) return rawBody;
        std::shared_lock<std::shared_mutex> lk(g_mu);
        if (!g_active && !g_fallback) return rawBody;

        const std::string& fullHit = LookupQuestLocked(rawBody);
        if (!fullHit.empty()) return fullHit;

        std::string out;
        out.reserve(rawBody.size() + 32);
        bool any = false;
        size_t pos = 0;
        while (pos < rawBody.size())
        {
            size_t comma = rawBody.find(", ", pos);
            if (comma == std::string::npos) comma = rawBody.size();
            const std::string tok = rawBody.substr(pos, comma - pos);
            if (pos > 0) out += ", ";
            const size_t sep = tok.find(" - ");
            if (sep != std::string::npos)
            {
                const std::string lhs = tok.substr(0, sep);
                const std::string rhs = tok.substr(sep + 3);
                const std::string& tl = LookupQuestLocked(lhs);
                const std::string& tr = LookupQuestLocked(rhs);
                if (!tl.empty() || !tr.empty()) any = true;
                out += (!tl.empty() ? tl : lhs) + " - " + (!tr.empty() ? tr : rhs);
            }
            else
            {
                const std::string& t = LookupQuestLocked(tok);
                if (!t.empty()) { out += t; any = true; }
                else out += tok;
            }
            pos = (comma < rawBody.size()) ? (comma + 2) : comma;
        }
        return any ? out : rawBody;
    }

    std::string TranslateEnemyList(const std::string& rawBody)
    {
        if (rawBody.empty()) return rawBody;
        std::shared_lock<std::shared_mutex> lk(g_mu);
        if (!g_active && !g_fallback) return rawBody;

        std::string out;
        out.reserve(rawBody.size() + 32);
        bool any = false;
        size_t pos = 0;
        while (pos < rawBody.size())
        {
            size_t comma = rawBody.find(',', pos);
            if (comma == std::string::npos) comma = rawBody.size();
            std::string tok = rawBody.substr(pos, comma - pos);
            if (pos > 0) out += ", ";
            while (!tok.empty() && tok.front() == ' ') tok.erase(tok.begin());
            while (!tok.empty() && tok.back() == ' ') tok.pop_back();
            if (tok.empty() || tok.front() == '+')
            {
                out += tok;
            }
            else
            {
                std::string suffix;
                if (tok.back() == ')')
                {
                    const size_t lp = tok.rfind(" (");
                    if (lp != std::string::npos)
                    {
                        suffix = tok.substr(lp);
                        tok.resize(lp);
                        while (!tok.empty() && tok.back() == ' ') tok.pop_back();
                    }
                }
                const std::string& tr = LookupEnemyLocked(tok);
                if (!tr.empty()) { out += tr; any = true; }
                else out += tok;
                out += suffix;
            }
            pos = (comma < rawBody.size()) ? (comma + 1) : comma;
        }
        return any ? out : rawBody;
    }

    std::string TranslateNpcList(const std::string& rawBody)
    {
        if (rawBody.empty()) return rawBody;
        std::shared_lock<std::shared_mutex> lk(g_mu);
        if (!g_active && !g_fallback) return rawBody;

        const bool isPt = g_active && g_active->code == "por-br";
        std::vector<std::string> tokens;
        SplitTopLevelList(rawBody, tokens, true);
        if (tokens.empty()) return rawBody;

        std::string out;
        out.reserve(rawBody.size() + 32);
        bool any = false;
        for (size_t i = 0; i < tokens.size(); ++i)
        {
            if (i > 0) out += ", ";
            std::string tok = tokens[i];
            if (tok.empty() || tok.front() == '+')
            {
                if (isPt)
                {
                    size_t p = tok.find(" enemies");
                    if (p != std::string::npos) { tok.replace(p, 8, " inimigos"); any = true; }
                    else if ((p = tok.find(" enemy")) != std::string::npos) { tok.replace(p, 6, " inimigo"); any = true; }
                }
                out += tok;
                continue;
            }
            std::string suffix;
            if (tok.back() == ')')
            {
                const size_t lp = tok.rfind(" (");
                if (lp != std::string::npos)
                {
                    std::string inside = tok.substr(lp + 2, tok.size() - lp - 3);
                    const size_t sep = inside.rfind(", ");
                    if (sep != std::string::npos)
                    {
                        std::string regPart = inside.substr(0, sep);
                        TrimSpaces(regPart);
                        const std::string& trReg = LookupRegionLocked(regPart);
                        if (!trReg.empty() && trReg != regPart)
                        {
                            suffix = " (" + trReg + inside.substr(sep) + ")";
                            any = true;
                        }
                        else
                        {
                            suffix = tok.substr(lp);
                        }
                    }
                    else
                    {
                        suffix = tok.substr(lp);
                    }
                    tok.resize(lp);
                    TrimSpaces(tok);
                }
            }
            const std::string& trNpc = LookupNpcLocked(tok);
            if (!trNpc.empty())
            {
                if (trNpc != tok) any = true;
                out += trNpc;
            }
            else
            {
                const std::string& trEnemy = LookupEnemyLocked(tok);
                if (!trEnemy.empty())
                {
                    if (trEnemy != tok) any = true;
                    out += trEnemy;
                }
                else
                {
                    out += tok;
                }
            }
            out += suffix;
        }
        return any ? out : rawBody;
    }

    std::string TranslateShopList(const std::string& rawBody)
    {
        if (rawBody.empty()) return rawBody;
        std::shared_lock<std::shared_mutex> lk(g_mu);
        if (!g_active && !g_fallback) return rawBody;

        const bool isPt = g_active && g_active->code == "por-br";
        std::vector<std::string> tokens;
        SplitTopLevelList(rawBody, tokens, false);
        if (tokens.empty()) return rawBody;

        std::string out;
        out.reserve(rawBody.size() + 48);
        bool any = false;
        for (size_t i = 0; i < tokens.size(); ++i)
        {
            if (i > 0) out += ", ";
            std::string tok = tokens[i];
            if (tok.empty() || tok.compare(0, 6, "Store_") == 0)
            {
                out += tok;
                continue;
            }
            if (tok.front() == '+')
            {
                if (isPt)
                {
                    size_t p = tok.find(" shops");
                    if (p != std::string::npos) { tok.replace(p, 6, " lojas"); any = true; }
                    else if ((p = tok.find(" shop")) != std::string::npos) { tok.replace(p, 5, " loja"); any = true; }
                }
                out += tok;
                continue;
            }
            if (tok.back() == ')')
            {
                const size_t lp = tok.rfind(" (");
                if (lp != std::string::npos)
                {
                    std::string vendorPart = tok.substr(0, lp);
                    std::string titlePart = tok.substr(lp + 2, tok.size() - lp - 3);
                    TrimSpaces(vendorPart);
                    TrimSpaces(titlePart);
                    const std::string tv = TranslateShopAtomLocked(vendorPart);
                    const std::string tt = TranslateShopAtomLocked(titlePart);
                    if (tv != vendorPart || tt != titlePart) any = true;
                    out += tv + " (" + tt + ")";
                    continue;
                }
            }
            const std::string tv = TranslateShopAtomLocked(tok);
            if (tv != tok) any = true;
            out += tv;
        }
        return any ? out : rawBody;
    }

    std::string TranslateRegion(const std::string& rawRegion)
    {
        if (rawRegion.empty()) return rawRegion;
        std::shared_lock<std::shared_mutex> lk(g_mu);
        if (!g_active && !g_fallback) return rawRegion;
        const std::string& hit = LookupRegionLocked(rawRegion);
        return !hit.empty() ? hit : rawRegion;
    }

    const std::string& ItemName(uint32_t key)
    {
        if (!key) return g_empty;
        std::shared_lock<std::shared_mutex> lk(g_mu);
        if (g_active)
        {
            const auto it = g_active->items.find(key);
            if (it != g_active->items.end() && !it->second.name.empty()) return it->second.name;
        }
        if (g_fallback)
        {
            const auto it = g_fallback->items.find(key);
            if (it != g_fallback->items.end() && !it->second.name.empty()) return it->second.name;
        }
        return g_empty;
    }

    const std::string& ItemDesc(uint32_t key)
    {
        if (!key) return g_empty;
        std::shared_lock<std::shared_mutex> lk(g_mu);
        if (g_active)
        {
            const auto it = g_active->items.find(key);
            if (it != g_active->items.end() && !it->second.desc.empty()) return it->second.desc;
        }
        if (g_fallback)
        {
            const auto it = g_fallback->items.find(key);
            if (it != g_fallback->items.end() && !it->second.desc.empty()) return it->second.desc;
        }
        return g_empty;
    }

    const std::string& SetName(const std::string& setKey)
    {
        if (setKey.empty()) return g_empty;
        std::shared_lock<std::shared_mutex> lk(g_mu);
        if (g_active)
        {
            const auto it = g_active->setNames.find(setKey);
            if (it != g_active->setNames.end() && !it->second.empty()) return it->second;
        }
        if (g_fallback)
        {
            const auto it = g_fallback->setNames.find(setKey);
            if (it != g_fallback->setNames.end() && !it->second.empty()) return it->second;
        }
        return g_empty;
    }

    const std::string& SetEffect(const std::string& setKey)
    {
        if (setKey.empty()) return g_empty;
        std::shared_lock<std::shared_mutex> lk(g_mu);
        if (g_active)
        {
            const auto it = g_active->setEffects.find(setKey);
            if (it != g_active->setEffects.end() && !it->second.empty()) return it->second;
        }
        if (g_fallback)
        {
            const auto it = g_fallback->setEffects.find(setKey);
            if (it != g_fallback->setEffects.end() && !it->second.empty()) return it->second;
        }
        return g_empty;
    }

    const MountLoc* FindMount(uint32_t synthKey)
    {
        if (!synthKey) return nullptr;
        std::shared_lock<std::shared_mutex> lk(g_mu);
        if (g_active)
        {
            const auto it = g_active->mounts.find(synthKey);
            if (it != g_active->mounts.end()) return &it->second;
        }
        if (g_fallback)
        {
            const auto it = g_fallback->mounts.find(synthKey);
            if (it != g_fallback->mounts.end()) return &it->second;
        }
        return nullptr;
    }

    const PetLoc* FindPet(uint32_t synthKey)
    {
        if (!synthKey) return nullptr;
        std::shared_lock<std::shared_mutex> lk(g_mu);
        if (g_active)
        {
            const auto it = g_active->pets.find(synthKey);
            if (it != g_active->pets.end()) return &it->second;
        }
        if (g_fallback)
        {
            const auto it = g_fallback->pets.find(synthKey);
            if (it != g_fallback->pets.end()) return &it->second;
        }
        return nullptr;
    }
}

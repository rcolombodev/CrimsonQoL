#include "core/recipes.h"

#include <algorithm>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unordered_map>

#include "core/checklist.h"
#include "core/itemdb.h"
#include "core/locpack.h"
#include "core/text.h"

namespace ml
{
namespace Recipes
{
    namespace
    {
        bool IsPtLang()
        {
            const char* lang = Text::Language();
            return lang && _strnicmp(lang, "pt", 2) == 0;
        }

        // Lower-case + accent-fold, identical to the menu's search folding so the
        // name -> key map agrees with CachedItemMeta::loName.
        std::string Lower(const std::string& s)
        {
            std::string r;
            r.reserve(s.size());
            for (size_t i = 0; i < s.size(); ++i)
            {
                const unsigned char c = static_cast<unsigned char>(s[i]);
                if (c == 0xC3 && i + 1 < s.size())
                {
                    const unsigned char n = static_cast<unsigned char>(s[i + 1]);
                    char mapped = 0;
                    if ((n >= 0x80 && n <= 0x85) || (n >= 0xA0 && n <= 0xA5)) mapped = 'a';
                    else if (n == 0x87 || n == 0xA7) mapped = 'c';
                    else if ((n >= 0x88 && n <= 0x8B) || (n >= 0xA8 && n <= 0xAB)) mapped = 'e';
                    else if ((n >= 0x8C && n <= 0x8F) || (n >= 0xAC && n <= 0xAF)) mapped = 'i';
                    else if (n == 0x91 || n == 0xB1) mapped = 'n';
                    else if ((n >= 0x92 && n <= 0x96) || (n >= 0xB2 && n <= 0xB6)) mapped = 'o';
                    else if ((n >= 0x99 && n <= 0x9C) || (n >= 0xB9 && n <= 0xBC)) mapped = 'u';
                    else if (n == 0x9D || n == 0xBD || n == 0xBF) mapped = 'y';
                    if (mapped) { r.push_back(mapped); ++i; continue; }
                }
                r.push_back(static_cast<char>(std::tolower(c)));
            }
            return r;
        }

        uint8_t DetectStationMask(const std::string& rec)
        {
            const std::string lo = Lower(rec);
            uint8_t mask = 0;
            if (lo.find("forja") != std::string::npos || lo.find("bigorna") != std::string::npos ||
                lo.find("forge") != std::string::npos || lo.find("anvil") != std::string::npos)
                mask |= kStationForge;
            if (lo.find("panela kuku") != std::string::npos || lo.find("kuku pot") != std::string::npos)
                mask |= kStationKuku;
            if (lo.find("caldeirao de alquimia") != std::string::npos || lo.find("alchemy cauldron") != std::string::npos ||
                lo.find("alchemy") != std::string::npos)
                mask |= kStationAlchemy;
            if (lo.find("bancada de carpintaria") != std::string::npos || lo.find("carpentry") != std::string::npos)
                mask |= kStationCarpentry;
            return mask;
        }

        struct GenericIngEntry
        {
            const char* en;
            const char* pt;
            const char* tags;
        };

        const GenericIngEntry* FindGenericIngredient(const std::string& raw)
        {
            static const GenericIngEntry kGenericIngs[] = {
                { "Vegetable",            "Vegetais",                    "vegetable" },
                { "Meat",                 "Carne",                       "meat" },
                { "Grain",                "Gr\xC3\xA3o",                 "grain" },
                { "Fruit",                "Fruta",                       "fruit" },
                { "Fish",                 "Peixe",                       "fish legendary-fish" },
                { "Seafood",              "Frutos do Mar",               "seafood clam shellfish" },
                { "Medicinal Herb",       "Erva Medicinal",              "herb" },
                { "Abyss Gear",           "Equipamento do Abismo",       "abyss-gear" },
                { "Catalyst",             "Catalisador",                 "catalyst" },
                { "Clam",                 "Marisco",                     "clam" },
                { "Defense Reagent",      "Reagente de Defesa",          "reagent" },
                { "Attack Reagent",       "Reagente de Ataque",          "reagent" },
                { "Health Reagent",       "Reagente de Vida",            "reagent" },
                { "Spirit Reagent",       "Reagente de Esp\xC3\xADrito", "reagent" },
                { "Stamina Reagent",      "Reagente de Vigor",           "reagent" },
                { "Alchemy Material",     "Material de Alquimia",        "alchemy-material reagent" },
                { "Flower Pot",           "Vaso de Flores",              "flower-pot" },
                { "Kuku Pot Sealed Item", "Item Selado da Panela Kuku",  "kuku-pot-item" },
                { "Mushroom",             "Cogumelo",                    "mushroom" },
                { "Marine Plants",        "Plantas Marinhas",            "seaweed algae" },
                { "Jewel",                "Joia",                        "jewel" },
                { "Pack",                 "Pacote",                      "backpack packaged" },
            };
            for (const auto& e : kGenericIngs)
                if (_stricmp(raw.c_str(), e.en) == 0) return &e;
            return nullptr;
        }

        // ---- index state (written by BuildIndex, read-only afterwards) -------
        std::mutex                g_mu;
        std::vector<Entry>        g_entries;
        std::unordered_map<uint32_t, size_t> g_byKey;
        std::unordered_map<uint32_t, std::vector<uint32_t>> g_usedByIng;
        std::vector<uint32_t>     g_gearKeys;
        size_t                    g_builtCatalogSize = 0;
        uint64_t                  g_indexGen = 0;

        // ---- gear craft stats memo -------------------------------------------
        uint64_t                  g_gearStatsVer = UINT64_MAX;
        uint64_t                  g_gearStatsIdxGen = UINT64_MAX;
        int                       g_gearOwned = 0;
        int                       g_gearTotal = 0;

        // ---- scan memo -------------------------------------------------------
        std::vector<ProfitRow>    g_rows;
        std::unordered_map<uint32_t, size_t> g_rowByKey;
        uint64_t                  g_scanVersion = UINT64_MAX;
        uint64_t                  g_scanIndexGen = UINT64_MAX;
        uint64_t                  g_scanGeneration = 0;
    }

    std::string TranslateDisplay(std::string text)
    {
        auto replaceAll = [&](const char* from, const char* to) {
            const size_t fl = strlen(from);
            const size_t tl = strlen(to);
            size_t p = 0;
            while ((p = text.find(from, p)) != std::string::npos)
            {
                text.replace(p, fl, to);
                p += tl;
            }
        };
        if (!IsPtLang())
        {
            replaceAll("Caldeirao de Alquimia", "Alchemy Cauldron");
            replaceAll("Caldeir\xC3\xA3o de Alquimia", "Alchemy Cauldron");
            replaceAll("Mesa de Operacoes", "Operations Table");
            replaceAll("Mesa de Opera\xC3\xA7\xC3\xB5""es", "Operations Table");
            replaceAll("Conhecida desde o inicio", "Known from start");
            replaceAll("Conhecida desde o in\xC3\xAD""cio", "Known from start");
            replaceAll("Forja / Bigorna", "Forge / Anvil");
            replaceAll("Panela Kuku", "Kuku Pot");
            replaceAll("Bancada de Carpintaria", "Carpentry Bench");
            replaceAll("Mesa de Encantamento", "Enchanting Table");
            return text;
        }
        replaceAll("Caldeirao de Alquimia", "Caldeir\xC3\xA3o de Alquimia");
        replaceAll("Mesa de Operacoes", "Mesa de Opera\xC3\xA7\xC3\xB5""es");
        replaceAll("Conhecida desde o inicio", "Conhecida desde o in\xC3\xAD""cio");
        replaceAll("Known from start", "Conhecida desde o in\xC3\xAD""cio");
        // Localize canonical English station names from itemsources.v2.tsv for PT-BR UI
        replaceAll("Enchanting Table",    "Mesa de Encantamento");
        replaceAll("Forge / Anvil",       "Forja / Bigorna");
        replaceAll("Alchemy Cauldron",    "Caldeir\xC3\xA3o de Alquimia");
        replaceAll("Campfire Skillet",    "Frigideira de Acampamento");
        replaceAll("Carpentry Workbench", "Bancada de Carpintaria");
        replaceAll("Medicine Workbench",  "Bancada de Medicina");
        replaceAll("Campfire Pot",        "Panela de Acampamento");
        replaceAll("Cooking Pot",         "Panela de Cozinha");
        replaceAll("Prep Table",          "Mesa de Preparo");
        replaceAll("Tailoring Workbench", "Bancada de Costura");
        replaceAll("Abyss Forge",         "Forja do Abismo");
        replaceAll("Operations Table",    "Mesa de Opera\xC3\xA7\xC3\xB5""es");
        replaceAll("Witch's Workbench",   "Bancada da Bruxa");
        replaceAll("Kuku Pot",            "Panela Kuku");
        // Replace longest generic names first so substrings don't collide
        static const std::pair<const char*, const char*> kDisp[] = {
            { "Kuku Pot Sealed Item x", "Item Selado da Panela Kuku x" },
            { "Alchemy Material x",     "Material de Alquimia x" },
            { "Defense Reagent x",      "Reagente de Defesa x" },
            { "Stamina Reagent x",      "Reagente de Vigor x" },
            { "Attack Reagent x",       "Reagente de Ataque x" },
            { "Health Reagent x",       "Reagente de Vida x" },
            { "Spirit Reagent x",       "Reagente de Esp\xC3\xADrito x" },
            { "Medicinal Herb x",       "Erva Medicinal x" },
            { "Marine Plants x",        "Plantas Marinhas x" },
            { "Abyss Gear x",           "Equipamento do Abismo x" },
            { "Flower Pot x",           "Vaso de Flores x" },
            { "Vegetable x",            "Vegetais x" },
            { "Catalyst x",             "Catalisador x" },
            { "Mushroom x",             "Cogumelo x" },
            { "Seafood x",              "Frutos do Mar x" },
            { "Grain x",                "Gr\xC3\xA3o x" },
            { "Fruit x",                "Fruta x" },
            { "Jewel x",                "Joia x" },
            { "Meat x",                 "Carne x" },
            { "Fish x",                 "Peixe x" },
            { "Clam x",                 "Marisco x" },
            { "Pack x",                 "Pacote x" },
        };
        for (const auto& kv : kDisp)
            replaceAll(kv.first, kv.second);
        return text;
    }

    namespace
    {
        std::string TrimCopy(const std::string& s)
        {
            size_t b = 0;
            size_t e = s.size();
            while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
            while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
            return s.substr(b, e - b);
        }

        std::string AsciiLower(const std::string& s)
        {
            std::string out;
            out.reserve(s.size());
            for (unsigned char c : s)
                out.push_back(static_cast<char>((c >= 'A' && c <= 'Z') ? (c - 'A' + 'a') : c));
            return out;
        }

        std::mutex                                  g_enToPtMu;
        std::unordered_map<std::string, std::string> g_enToPtMap; // empty value = ambiguous collision
        int                                         g_enToPtItemCount = -1;
        uint64_t                                    g_enToPtLocVer = UINT64_MAX;
        bool                                        g_enToPtHasFallback = false;

        void EnsureEnToPtMapLocked()
        {
            const int curCount = ItemDb::Count();
            const uint64_t curVer = LocPack::Version();
            const bool curHasPt = (LocPack::ActivePackCode() &&
                                   std::strcmp(LocPack::ActivePackCode(), "por-br") == 0);
            if (g_enToPtItemCount == curCount && g_enToPtLocVer == curVer &&
                g_enToPtHasFallback == curHasPt && !g_enToPtMap.empty())
                return;

            g_enToPtItemCount = curCount;
            g_enToPtLocVer = curVer;
            g_enToPtHasFallback = curHasPt;
            g_enToPtMap.clear();
            const auto& all = ItemDb::All();
            g_enToPtMap.reserve(all.size());
            for (const Item& it : all)
            {
                if (it.name.empty()) continue;
                std::string pt;
                if (curHasPt) pt = LocPack::CopyItemName(it.key);
                if (pt.empty()) pt = Checklist::PtBrName(it.key);
                if (pt.empty()) continue;

                const std::string k = AsciiLower(it.name);
                auto [pos, inserted] = g_enToPtMap.emplace(k, pt);
                if (!inserted && !pos->second.empty() && pos->second != pt)
                    pos->second.clear(); // ambiguous collision: keep EN verbatim
            }
        }
    }

    std::string TranslateItemNameEn(const std::string& enName)
    {
        if (!IsPtLang() || enName.empty()) return enName;
        std::lock_guard<std::mutex> lk(g_enToPtMu);
        EnsureEnToPtMapLocked();
        const auto it = g_enToPtMap.find(AsciiLower(enName));
        if (it != g_enToPtMap.end() && !it->second.empty())
            return it->second;
        return enName;
    }

    std::string TranslateCraftBody(const std::string& rawBody)
    {
        if (!IsPtLang() || rawBody.empty()) return rawBody;

        std::string out;
        out.reserve(rawBody.size() + 64);
        size_t pos = 0;
        bool firstVar = true;
        while (pos <= rawBody.size())
        {
            const size_t sep = rawBody.find(" ; ", pos);
            const size_t end = (sep == std::string::npos) ? rawBody.size() : sep;
            std::string var = TrimCopy(rawBody.substr(pos, end - pos));
            if (!firstVar) out += " ; ";
            firstVar = false;

            const size_t lp = var.find('(');
            const size_t rp = (lp != std::string::npos) ? var.find(')', lp + 1) : std::string::npos;
            if (lp == std::string::npos || rp == std::string::npos)
            {
                if (var.compare(0, 11, "Blueprint: ") == 0)
                    out += "Projeto: " + TranslateItemNameEn(var.substr(11));
                else
                    out += TranslateDisplay(var);
            }
            else
            {
                const std::string station = TranslateDisplay(var.substr(0, lp));
                const std::string ingPart = var.substr(lp + 1, rp - lp - 1);
                const std::string tail = (rp + 1 < var.size()) ? TranslateDisplay(var.substr(rp + 1)) : std::string();

                out += station;
                out.push_back('(');
                if (!ingPart.empty())
                {
                    size_t ip = 0;
                    bool firstIng = true;
                    while (ip <= ingPart.size())
                    {
                        const size_t comma = ingPart.find(',', ip);
                        const size_t iend = (comma == std::string::npos) ? ingPart.size() : comma;
                        std::string tok = TrimCopy(ingPart.substr(ip, iend - ip));
                        if (!firstIng) out += ", ";
                        firstIng = false;

                        if (!tok.empty())
                        {
                            // Split optional trailing " x<digits>"
                            std::string base = tok;
                            std::string qtySuffix;
                            const size_t xPos = tok.rfind(" x");
                            if (xPos != std::string::npos && xPos + 2 < tok.size())
                            {
                                bool allDigits = true;
                                for (size_t di = xPos + 2; di < tok.size(); ++di)
                                {
                                    if (tok[di] < '0' || tok[di] > '9') { allDigits = false; break; }
                                }
                                if (allDigits)
                                {
                                    base = TrimCopy(tok.substr(0, xPos));
                                    qtySuffix = tok.substr(xPos);
                                }
                            }
                            const std::string tr = TranslateItemNameEn(base);
                            if (tr != base)
                                out += tr + qtySuffix;
                            else
                                out += TranslateDisplay(tok);
                        }

                        if (comma == std::string::npos) break;
                        ip = comma + 1;
                    }
                }
                out.push_back(')');
                out += tail;
            }

            if (sep == std::string::npos) break;
            pos = sep + 3;
        }
        return out;
    }

    std::string TranslateItemListBody(const std::string& rawBody, bool stripTrailingParen)
    {
        if (!IsPtLang() || rawBody.empty()) return rawBody;

        std::string out;
        out.reserve(rawBody.size() + 32);
        size_t pos = 0;
        bool first = true;
        bool any = false;
        while (pos <= rawBody.size())
        {
            const size_t comma = rawBody.find(", ", pos);
            const size_t end = (comma == std::string::npos) ? rawBody.size() : comma;
            std::string tok = TrimCopy(rawBody.substr(pos, end - pos));
            if (!first) out += ", ";
            first = false;

            std::string base = tok;
            std::string suffix;
            if (stripTrailingParen && !tok.empty() && tok.back() == ')')
            {
                const size_t lp = tok.rfind(" (");
                if (lp != std::string::npos)
                {
                    base = TrimCopy(tok.substr(0, lp));
                    suffix = tok.substr(lp);
                }
            }
            const std::string tr = TranslateItemNameEn(base);
            if (tr != base) any = true;
            out += tr + suffix;

            if (comma == std::string::npos) break;
            pos = comma + 2;
        }
        return any ? out : rawBody;
    }

    std::string TranslateNodeMissionList(const std::string& rawBody)
    {
        if (!IsPtLang() || rawBody.empty()) return rawBody;

        std::string out;
        out.reserve(rawBody.size() + 32);
        size_t pos = 0;
        bool first = true;
        bool any = false;
        while (pos <= rawBody.size())
        {
            const size_t comma = rawBody.find(", ", pos);
            const size_t end = (comma == std::string::npos) ? rawBody.size() : comma;
            std::string tok = TrimCopy(rawBody.substr(pos, end - pos));
            if (!first) out += ", ";
            first = false;

            std::string node = tok;
            std::string suffix;
            if (!tok.empty() && tok.back() == ')')
            {
                const size_t lp = tok.rfind(" (");
                if (lp != std::string::npos)
                {
                    node = TrimCopy(tok.substr(0, lp));
                    suffix = tok.substr(lp);
                }
            }
            const std::string tr = LocPack::TranslateRegion(node);
            if (tr != node) any = true;
            out += tr + suffix;

            if (comma == std::string::npos) break;
            pos = comma + 2;
        }
        return any ? out : rawBody;
    }

    uint32_t FindItemKeyByName(const std::string& rawName)
    {
        static std::unordered_map<std::string, uint32_t> s_nameToKey;
        static size_t s_builtCnt = 0;
        const auto& catList = Checklist::Catalog();
        if (s_builtCnt != catList.size() && !catList.empty())
        {
            s_builtCnt = catList.size();
            s_nameToKey.clear();
            s_nameToKey.reserve(catList.size() * 2);
            for (const CachedItemMeta& m : catList)
            {
                if (!m.item) continue;
                const uint32_t k = m.item->key;
                const std::string& pt = Checklist::PtBrName(k);
                if (!pt.empty()) s_nameToKey.emplace(Lower(pt), k);
                if (!m.loName.empty()) s_nameToKey.emplace(m.loName, k);
            }
        }
        std::string lo = Lower(rawName);
        while (!lo.empty() && lo.front() == ' ') lo.erase(lo.begin());
        while (!lo.empty() && lo.back() == ' ') lo.pop_back();
        const auto it = s_nameToKey.find(lo);
        return (it != s_nameToKey.end()) ? it->second : 0;
    }

    std::string ExtractCraftRecipe(uint32_t key)
    {
        const std::string& rawSrc = Checklist::SourcesOf(key);
        if (rawSrc.empty()) return {};
        std::string out;
        size_t pos = 0;
        while (pos < rawSrc.size())
        {
            size_t bar = rawSrc.find('|', pos);
            if (bar == std::string::npos) bar = rawSrc.size();
            const size_t segLen = bar - pos;
            size_t pfxLen = 0;
            if (segLen > 10 && rawSrc.compare(pos, 10, "Fabricar: ") == 0) pfxLen = 10;
            else if (segLen > 7 && rawSrc.compare(pos, 7, "Craft: ") == 0) pfxLen = 7;
            if (pfxLen > 0)
            {
                const std::string seg = rawSrc.substr(pos + pfxLen, segLen - pfxLen);
                size_t sp = 0;
                while (sp < seg.size())
                {
                    size_t semi = seg.find(" ; ", sp);
                    if (semi == std::string::npos) semi = seg.size();
                    std::string part = seg.substr(sp, semi - sp);
                    while (!part.empty() && part.front() == ' ') part.erase(part.begin());
                    while (!part.empty() && part.back() == ' ') part.pop_back();
                    if (!part.empty() &&
                        part.compare(0, 20, "Mesa de Encantamento") != 0 &&
                        part.compare(0, 16, "Enchanting Table") != 0)
                    {
                        if (!out.empty()) out += " ; ";
                        out += part;
                    }
                    sp = (semi < seg.size()) ? (semi + 3) : semi;
                }
            }
            pos = (bar < rawSrc.size()) ? (bar + 1) : bar;
        }
        return out;
    }

    std::vector<Parsed> Parse(const std::string& fullRec)
    {
        std::vector<Parsed> out;
        size_t pos = 0;
        while (pos < fullRec.size())
        {
            size_t semi = fullRec.find(" ; ", pos);
            if (semi == std::string::npos) semi = fullRec.size();
            std::string part = fullRec.substr(pos, semi - pos);
            pos = (semi < fullRec.size()) ? (semi + 3) : semi;
            while (!part.empty() && part.front() == ' ') part.erase(part.begin());
            if (part.empty()) continue;

            Parsed pr;
            const size_t openP = part.find(" (");
            size_t closeP = std::string::npos;
            if (openP != std::string::npos)
            {
                int depth = 1;
                for (size_t k = openP + 2; k < part.size(); ++k)
                {
                    if (part[k] == '(') ++depth;
                    else if (part[k] == ')' && --depth == 0) { closeP = k; break; }
                }
            }
            if (openP != std::string::npos && closeP != std::string::npos)
            {
                pr.station = TranslateDisplay(part.substr(0, openP));
                if (closeP + 1 < part.size())
                {
                    pr.note = part.substr(closeP + 1);
                    while (!pr.note.empty() && pr.note.front() == ' ') pr.note.erase(pr.note.begin());
                    pr.note = TranslateDisplay(pr.note);
                }
                const std::string ingBody = part.substr(openP + 2, closeP - (openP + 2));
                size_t ip = 0;
                while (ip < ingBody.size())
                {
                    size_t comma = ingBody.find(", ", ip);
                    if (comma == std::string::npos) comma = ingBody.size();
                    std::string seg = ingBody.substr(ip, comma - ip);
                    ip = (comma < ingBody.size()) ? (comma + 2) : comma;
                    while (!seg.empty() && seg.front() == ' ') seg.erase(seg.begin());
                    while (!seg.empty() && seg.back() == ' ') seg.pop_back();
                    if (seg.empty()) continue;

                    Ingredient ri;
                    const size_t xPos = seg.rfind(" x");
                    if (xPos != std::string::npos)
                    {
                        bool allDigits = (xPos + 2 < seg.size());
                        for (size_t k = xPos + 2; k < seg.size(); ++k)
                            if (seg[k] < '0' || seg[k] > '9') { allDigits = false; break; }
                        if (allDigits)
                        {
                            ri.need = std::max(1, std::atoi(seg.c_str() + xPos + 2));
                            ri.name = seg.substr(0, xPos);
                        }
                        else ri.name = seg;
                    }
                    else ri.name = seg;
                    ri.key = FindItemKeyByName(ri.name);
                    if (!ri.key)
                    {
                        if (const GenericIngEntry* gi = FindGenericIngredient(ri.name))
                        {
                            ri.name = IsPtLang() ? gi->pt : gi->en;
                            ri.tagSpec = gi->tags;
                        }
                    }
                    else if (const Item* rItem = ItemDb::Find(ri.key))
                    {
                        std::string loc = LocPack::CopyItemName(ri.key);
                        if (!loc.empty())
                            ri.name = std::move(loc);
                        else if (IsPtLang())
                        {
                            const std::string& pt = Checklist::PtBrName(ri.key);
                            if (!pt.empty()) ri.name = pt;
                            else if (!rItem->name.empty()) ri.name = rItem->name;
                        }
                        else if (!rItem->name.empty())
                        {
                            ri.name = rItem->name;
                        }
                    }
                    pr.ings.push_back(std::move(ri));
                }
            }
            else
            {
                pr.station = TranslateDisplay(part);
            }
            out.push_back(std::move(pr));
        }
        return out;
    }

    Evaluation Evaluate(const Parsed& recipe, long long productValue, const CountFn& have, const ValueFn& value)
    {
        Evaluation ev;
        if (recipe.ings.empty()) return ev;
        ev.hasIngredients = true;
        int batch = INT_MAX;
        for (const Ingredient& ri : recipe.ings)
        {
            if (ri.key)
            {
                const long long v = value ? value(ri.key) : -1;
                if (v > 0) ev.costPerUnit += v * ri.need;
                else ev.partialCost = true;
            }
            else
            {
                ev.partialCost = true; // generic tag or unresolved name: no single list price
            }
            const long long h = have ? have(ri) : 0;
            const long long units = (ri.need > 0 && h > 0) ? h / ri.need : 0;
            batch = static_cast<int>(std::min<long long>(batch, units));
        }
        ev.craftable = (batch == INT_MAX) ? 0 : batch;
        ev.profitPerUnit = (productValue > 0 ? productValue : 0) - ev.costPerUnit;
        return ev;
    }

    std::vector<ProfitRow> ComputeProfitRows(const std::vector<Entry>& entries,
                                             const std::function<long long(uint32_t)>& productValue,
                                             const CountFn& have, const ValueFn& value)
    {
        std::vector<ProfitRow> rows;
        rows.reserve(entries.size());
        for (const Entry& e : entries)
        {
            const long long pv = productValue ? productValue(e.key) : -1;
            bool any = false;
            Evaluation best;
            bool bestReady = false;
            for (const Parsed& pr : e.parsed)
            {
                const Evaluation ev = Evaluate(pr, pv, have, value);
                if (!ev.hasIngredients) continue;
                const bool ready = ev.craftable > 0;
                bool take = !any;
                if (any)
                {
                    if (ready != bestReady) take = ready;               // a craftable recipe wins
                    else take = ev.profitPerUnit > best.profitPerUnit;   // then the better profit
                }
                if (take) { best = ev; bestReady = ready; }
                any = true;
            }
            if (!any) continue;
            ProfitRow r;
            r.key = e.key;
            r.craftableCount = best.craftable;
            r.profitPerUnit = best.profitPerUnit;
            r.profitTotal = best.profitPerUnit * best.craftable;
            r.productValue = pv > 0 ? pv : 0;
            r.costPerUnit = best.costPerUnit;
            r.partialCost = best.partialCost;
            rows.push_back(r);
        }
        std::sort(rows.begin(), rows.end(), [](const ProfitRow& a, const ProfitRow& b) {
            if (a.profitPerUnit != b.profitPerUnit) return a.profitPerUnit > b.profitPerUnit;
            if (a.profitTotal != b.profitTotal) return a.profitTotal > b.profitTotal;
            return a.key < b.key;
        });
        return rows;
    }

    void BuildIndex()
    {
        const auto& catList = Checklist::Catalog();
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_builtCatalogSize == catList.size() && g_indexGen != 0) return;
        g_builtCatalogSize = catList.size();
        g_entries.clear();
        g_byKey.clear();
        g_usedByIng.clear();
        g_gearKeys.clear();
        for (const CachedItemMeta& m : catList)
        {
            if (!m.item) continue;
            std::string rec = ExtractCraftRecipe(m.item->key);
            if (rec.empty()) continue;
            Entry e;
            e.key = m.item->key;
            e.stationMask = DetectStationMask(rec);
            e.parsed = Parse(rec);
            e.loRecipes = Lower(rec);
            e.recipes = std::move(rec);
            e.isGear = (m.cat == ChecklistCat::Gear && !(m.item->name.empty() && m.item->klass == "dev"));
            if (e.isGear) g_gearKeys.push_back(e.key);
            for (const Parsed& pr : e.parsed)
            {
                for (const Ingredient& ri : pr.ings)
                {
                    if (!ri.key) continue;
                    auto& vec = g_usedByIng[ri.key];
                    if (std::find(vec.begin(), vec.end(), e.key) == vec.end())
                        vec.push_back(e.key);
                }
            }
            g_byKey[e.key] = g_entries.size();
            g_entries.push_back(std::move(e));
        }
        ++g_indexGen;
    }

    bool IndexReady()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        return g_indexGen != 0;
    }

    uint64_t IndexGeneration()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        return g_indexGen;
    }

    const std::vector<Entry>& Entries() { return g_entries; }

    const Entry* Find(uint32_t productKey)
    {
        const auto it = g_byKey.find(productKey);
        return it == g_byKey.end() ? nullptr : &g_entries[it->second];
    }

    const std::vector<uint32_t>& UsedByIngredient(uint32_t ingKey)
    {
        static const std::vector<uint32_t> kEmpty;
        const auto it = g_usedByIng.find(ingKey);
        return it == g_usedByIng.end() ? kEmpty : it->second;
    }

    void GearCraftStats(int* outOwned, int* outTotal)
    {
        BuildIndex();
        const uint64_t ver = Checklist::Version();
        if (g_gearStatsVer != ver || g_gearStatsIdxGen != g_indexGen)
        {
            g_gearStatsVer = ver;
            g_gearStatsIdxGen = g_indexGen;
            int own = 0;
            for (uint32_t k : g_gearKeys)
                if (Checklist::IsOwned(k)) ++own;
            g_gearOwned = own;
            g_gearTotal = static_cast<int>(g_gearKeys.size());
        }
        if (outOwned) *outOwned = g_gearOwned;
        if (outTotal) *outTotal = g_gearTotal;
    }

    bool EvaluateParsedLive(const std::vector<Parsed>& parsed, long long productValue, Evaluation* outBest)
    {
        if (parsed.empty()) return false;
        auto have = [](const Ingredient& ri) -> long long {
            if (ri.key) return Checklist::BagCount(ri.key);
            if (!ri.tagSpec.empty()) return Checklist::TagCount(ri.tagSpec);
            return 0;
        };
        auto value = [](uint32_t key) -> long long {
            const Item* it = ItemDb::Find(key);
            return it ? it->value : -1;
        };
        bool any = false;
        Evaluation best{};
        bool bestReady = false;
        for (const Parsed& pr : parsed)
        {
            const Evaluation ev = Evaluate(pr, productValue, have, value);
            if (!ev.hasIngredients) continue;
            const bool ready = ev.craftable > 0;
            bool take = !any;
            if (any)
            {
                if (ready != bestReady) take = ready;
                else take = ev.profitPerUnit > best.profitPerUnit;
            }
            if (take) { best = ev; bestReady = ready; }
            any = true;
        }
        if (any && outBest) *outBest = best;
        return any;
    }

    bool EvaluateLive(uint32_t productKey, Evaluation* outBest)
    {
        BuildIndex();
        const Entry* e = Find(productKey);
        if (!e) return false;
        const Item* it = ItemDb::Find(productKey);
        const long long pv = (it && it->value > 0) ? it->value : 0;
        return EvaluateParsedLive(e->parsed, pv, outBest);
    }

    const std::vector<ProfitRow>& ProfitScan()
    {
        const uint64_t ver = Checklist::Version();
        if (g_scanVersion == ver && g_scanIndexGen == g_indexGen)
            return g_rows;
        if (g_indexGen == 0) return g_rows; // index not built yet (boot still running)

        std::unordered_map<uint32_t, long long> bag;
        for (const auto& s : Checklist::BagSnapshot()) bag[s.key] = s.total;
        std::unordered_map<std::string, long long> tagCache;

        auto have = [&](const Ingredient& ri) -> long long {
            if (ri.key)
            {
                const auto it = bag.find(ri.key);
                return it == bag.end() ? 0 : it->second;
            }
            if (!ri.tagSpec.empty())
            {
                const auto it = tagCache.find(ri.tagSpec);
                if (it != tagCache.end()) return it->second;
                const long long n = Checklist::TagCount(ri.tagSpec);
                tagCache.emplace(ri.tagSpec, n);
                return n;
            }
            return 0;
        };
        auto value = [](uint32_t key) -> long long {
            const Item* it = ItemDb::Find(key);
            return it ? it->value : -1;
        };
        g_rows = ComputeProfitRows(g_entries, value, have, value);
        g_rowByKey.clear();
        for (size_t i = 0; i < g_rows.size(); ++i) g_rowByKey[g_rows[i].key] = i;
        g_scanVersion = ver;
        g_scanIndexGen = g_indexGen;
        ++g_scanGeneration;
        return g_rows;
    }

    const ProfitRow* ProfitFor(uint32_t productKey)
    {
        ProfitScan();
        const auto it = g_rowByKey.find(productKey);
        return it == g_rowByKey.end() ? nullptr : &g_rows[it->second];
    }

    uint64_t ScanGeneration() { return g_scanGeneration; }
}
}

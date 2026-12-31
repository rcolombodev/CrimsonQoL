#include "loot/bonds.h"
#include "loot/bond_gift_groups.h"

#include "core/checklist.h"
#include "core/itemdb.h"
#include "core/log.h"
#include "core/paths.h"

#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace ml::Bonds
{
    namespace
    {
        struct GiftGroupLabelEntry
        {
            uint32_t    key;
            const char* en;
            const char* ptBr;
        };

        // All 64 distinct itemgroupinfo keys referenced in MasterLooter.bonds.tsv,
        // grounded in itemgroup.paloc (sub 0x80) with tier/variant disambiguation.
        static constexpr GiftGroupLabelEntry kGiftGroupLabels[] = {
            { 16971u, "Books",                      "Livros" },
            { 16975u, "Decorative Stones",          "Pedras Ornamentais" },
            { 16987u, "Weapon Boxes",               "Caixas de Armas" },
            { 16993u, "Kinetic Art",                "Arte Cinética" },
            { 17011u, "Honey",                      "Mel" },
            { 17019u, "Jewels",                     "Joias" },
            { 17039u, "Book",                       "Livro" },
            { 17045u, "Equipment Recipe Books",     "Livros de Receitas de Equipamento" },
            { 17051u, "Medicinal Herbs",            "Ervas Medicinais" },
            { 17054u, "Drinks",                     "Bebidas" },
            { 17055u, "Drinks (Basic)",             "Bebidas (Básicas)" },
            { 17069u, "Currency Pouches",           "Bolsas de Moedas" },
            { 17086u, "Cooking Manuals",            "Manuais de Culinária" },
            { 17096u, "Fine Provisions",            "Culinária Especial" },
            { 17102u, "Medicinal Insects",          "Insetos Medicinais" },
            { 17103u, "Alchemy Materials",          "Ingredientes de Alquimia" },
            { 17104u, "Bottles",                    "Garrafas" },
            { 17109u, "Ores (Tier 5)",              "Minérios (Nível 5)" },
            { 17110u, "Cloth",                      "Tecido" },
            { 17112u, "Leather",                    "Couro" },
            { 17151u, "Ammunition",                 "Munição" },
            { 17162u, "Dolls",                      "Bonecos" },
            { 17168u, "Backpacks",                  "Mochilas" },
            { 17232u, "Glowing Fruit",              "Fruto Luminoso" },
            { 17249u, "Maces (Tier 4)",             "Maças (Nível 4)" },
            { 17250u, "Maces (Tier 3)",             "Maças (Nível 3)" },
            { 17268u, "Leather (Tier 1)",           "Couro (Nível 1)" },
            { 17283u, "Plate Armor (Tier 4)",       "Armaduras de Placas (Nível 4)" },
            { 17284u, "Plate Armor (Tier 3)",       "Armaduras de Placas (Nível 3)" },
            { 17307u, "Flower Pots (Basic)",        "Vasos de Flor (Simples)" },
            { 17335u, "Tools",                      "Ferramentas" },
            { 17367u, "Two-Handed Swords (Tier 4)", "Espadas de Duas Mãos (Nível 4)" },
            { 17368u, "Two-Handed Swords (Tier 3)", "Espadas de Duas Mãos (Nível 3)" },
            { 17369u, "Two-Handed Swords (Tier 2)", "Espadas de Duas Mãos (Nível 2)" },
            { 17370u, "Two-Handed Swords (Tier 1)", "Espadas de Duas Mãos (Nível 1)" },
            { 17383u, "Elixirs",                    "Elixires" },
            { 17385u, "Leather (Tier 2)",           "Couro (Nível 2)" },
            { 17390u, "Fish",                       "Peixes" },
            { 17392u, "Fruits",                     "Frutas" },
            { 17393u, "Vegetables",                 "Vegetais" },
            { 17406u, "Ores",                       "Minérios" },
            { 17410u, "Paintings",                  "Pinturas" },
            { 17411u, "Griddle-Cooked Dishes",      "Culinária de Chapa" },
            { 17432u, "Curios & Tools",             "Curiosidades e Ferramentas" },
            { 17439u, "Damaged Cloth Equipment",    "Equipamentos de Tecido Danificados" },
            { 17447u, "Cups",                       "Cálices" },
            { 17448u, "Ceramic Jars",               "Jarros de Cerâmica" },
            { 17449u, "Bowls",                      "Tigelas" },
            { 17451u, "Candles",                    "Velas" },
            { 17473u, "Pot-Cooked Dishes",          "Culinária de Caldeirão" },
            { 17476u, "One-Handed Swords",          "Espadas de Uma Mão" },
            { 17511u, "Flower Pots (Fine)",         "Vasos de Flor (Finos)" },
            { 17518u, "Lamps",                      "Lanternas" },
            { 17559u, "Leather (Tier 3)",           "Couro (Nível 3)" },
            { 17581u, "Fine Cups",                  "Cálices Finos" },
            { 17585u, "Fine Ceramics",              "Cerâmicas Finas" },
            { 17680u, "Unpackaged Trade Goods",     "Bens de Comércio Não Embalados" },
            { 17729u, "Masterpiece Paintings",      "Pinturas Raras" },
            { 17740u, "Fine Curios & Tools",        "Curiosidades Finas" },
            { 17751u, "Armor Trade Goods",          "Bens de Comércio de Armadura" },
            { 17770u, "Military Trade Goods",       "Bens de Comércio Militar" },
            { 17827u, "Premium Trade Goods",        "Bens de Comércio Premium" },
            { 17850u, "Foodstuff Trade Goods",      "Bens de Comércio de Mantimentos" },
            { 17852u, "Spears (Tier 3)",            "Lanças (Nível 3)" },
        };

        struct FacilityHintLabelEntry
        {
            const char* en;
            const char* ptBr;
        };

        // All 21 distinct facility_hint values across all 57 rows of MasterLooter.bondskills.tsv.
        static constexpr FacilityHintLabelEntry kFacilityHintLabels[] = {
            { "All Missions",                            "Todas as Missões" },
            { "Clothier (Weaver)",                       "Alfaiataria (Tecelão)" },
            { "Combat",                                  "Combate" },
            { "Forge (Blacksmith)",                      "Forja (Ferreiro)" },
            { "Forge (Smelter)",                         "Forja (Fundidor)" },
            { "Greymane Camp (Construction)",            "Acampamento Jubas Cinzentas (Construção)" },
            { "Greymane Camp (Engineering)",             "Acampamento Jubas Cinzentas (Engenharia)" },
            { "Greymane Camp (Escort)",                  "Acampamento Jubas Cinzentas (Escolta)" },
            { "Greymane Camp (Exploration)",             "Acampamento Jubas Cinzentas (Exploração)" },
            { "Greymane Camp (Farming)",                 "Acampamento Jubas Cinzentas (Agricultura)" },
            { "Greymane Camp (Fishing)",                 "Acampamento Jubas Cinzentas (Pesca)" },
            { "Greymane Camp (Hunting)",                 "Acampamento Jubas Cinzentas (Caça)" },
            { "Greymane Camp (Investments)",             "Acampamento Jubas Cinzentas (Investimentos)" },
            { "Greymane Camp (Jewelcrafting)",           "Acampamento Jubas Cinzentas (Joalheria)" },
            { "Greymane Camp (Mining)",                  "Acampamento Jubas Cinzentas (Mineração)" },
            { "Greymane Camp (Painting)",                "Acampamento Jubas Cinzentas (Pintura)" },
            { "Greymane Camp (Ranching)",                "Acampamento Jubas Cinzentas (Pecuária)" },
            { "Pub / Restaurant (Cook)",                 "Taverna / Restaurante (Cozinheiro)" },
            { "Pub / Restaurant (Server)",               "Taverna / Restaurante (Garçom)" },
            { "Sawmill (Carpenter) / Clothier (Tailor)", "Serraria (Carpinteiro) / Alfaiataria (Alfaiate)" },
            { "Sawmill (Sawyer) / Greymane Camp",        "Serraria (Serrador) / Acampamento Jubas Cinzentas" },
        };

        static const FacilityHintLabelEntry* FindFacilityHintEntry(const std::string& hintEn)
        {
            if (hintEn.empty()) return nullptr;
            for (const auto& e : kFacilityHintLabels)
            {
                if (hintEn == e.en) return &e;
            }
            return nullptr;
        }

        static std::mutex        g_mu;
        static bool              g_catalogLoaded = false;
        static std::atomic<bool> g_catalogLoadedAtomic{false};

        static std::vector<BondNpc>                         g_npcs;
        static std::unordered_map<uint32_t, size_t>         g_npcByKey;
        static std::vector<BondSynergy>                     g_synergies;
        static std::vector<BondSkill>                       g_skills;
        static std::unordered_map<uint32_t, size_t>         g_skillByKey;
        static std::vector<BondReward>                      g_rewards;
        static std::unordered_map<uint32_t, std::vector<size_t>> g_rewardsByChar;
        static std::unordered_set<uint32_t>                 g_protectedUniqueItems;
        static std::unordered_set<uint32_t>                 g_protectedWitchItems;
        static std::once_flag                               g_giftGroupRevOnce;
        static std::unordered_map<uint32_t, std::vector<uint32_t>> g_itemToGiftGroups;
        static std::unordered_map<uint32_t, std::vector<std::pair<uint32_t, uint8_t>>> g_partners;

        static void EnsureGiftGroupReverseIndex()
        {
            std::call_once(g_giftGroupRevOnce, []() {
                g_itemToGiftGroups.reserve(2048);
                for (const auto& sp : detail::kBondGiftGroupSpans)
                {
                    for (uint32_t i = 0; i < sp.count; ++i)
                    {
                        const uint32_t ik = detail::kBondGiftGroupItems[sp.offset + i];
                        g_itemToGiftGroups[ik].push_back(sp.groupKey);
                    }
                }
            });
        }

        static std::unordered_map<uint32_t, BondUserState>  g_userStates;
        static std::unordered_map<uint32_t, BondLiveState>  g_liveStates;
        static BondLiveSnapshot                             g_liveSummary;
        static bool       g_spoilerMode  = false;
        static bool       g_dirty        = false;
        static ULONGLONG  g_dirtySince   = 0;
        static uint64_t   g_version      = 1;

        static int g_actionableTotal = 0;
        static int g_workerTotal     = 0;
        static int g_notableTotal    = 0;
        static int g_hybridTotal     = 0;
        static int g_cheatOnlyTotal  = 0;

        static std::vector<std::string> SplitTab(const std::string& line)
        {
            std::vector<std::string> cols;
            size_t start = 0;
            while (true)
            {
                const size_t tab = line.find('\t', start);
                if (tab == std::string::npos)
                {
                    cols.push_back(line.substr(start));
                    break;
                }
                cols.push_back(line.substr(start, tab - start));
                start = tab + 1;
            }
            return cols;
        }

        static std::vector<std::string> SplitSemi(const std::string& s)
        {
            std::vector<std::string> out;
            if (s.empty()) return out;
            size_t start = 0;
            while (start <= s.size())
            {
                const size_t sep = s.find(';', start);
                if (sep == std::string::npos)
                {
                    if (start < s.size()) out.push_back(s.substr(start));
                    break;
                }
                if (sep > start) out.push_back(s.substr(start, sep - start));
                start = sep + 1;
            }
            return out;
        }

        static void ParseLines(const std::string& text, std::vector<std::string>& lines)
        {
            size_t pos = 0;
            while (pos < text.size())
            {
                size_t eol = text.find('\n', pos);
                if (eol == std::string::npos) eol = text.size();
                size_t len = eol - pos;
                if (len > 0 && text[pos + len - 1] == '\r') --len;
                lines.emplace_back(text.data() + pos, len);
                pos = (eol < text.size()) ? (eol + 1) : eol;
            }
        }

        static const GiftGroupLabelEntry* FindGiftGroupEntry(uint32_t groupKey)
        {
            for (const auto& e : kGiftGroupLabels)
            {
                if (e.key == groupKey) return &e;
            }
            return nullptr;
        }

        static void RebuildSearchBlob(BondNpc& npc)
        {
            std::string rawEn, rawPt;
            rawEn.reserve(192);
            rawPt.reserve(192);
            auto addTo = [](std::string& dst, const std::string& s) {
                if (!s.empty())
                {
                    if (!dst.empty()) dst.push_back(' ');
                    dst += s;
                }
            };
            auto addEn = [&](const std::string& s) { addTo(rawEn, s); };
            auto addPt = [&](const std::string& s) { addTo(rawPt, s); };

            const std::string keyStr = std::to_string(npc.charKey);
            addEn(keyStr);
            addPt(keyStr);

            addEn(npc.nameEn);
            addPt(!npc.namePtBr.empty() ? npc.namePtBr : npc.nameEn);
            addEn(npc.factionEn);
            addPt(!npc.factionPtBr.empty() ? npc.factionPtBr : npc.factionEn);
            addEn(npc.regionEn);
            addPt(!npc.regionPtBr.empty() ? npc.regionPtBr : npc.regionEn);
            addEn(npc.buffEn);
            addPt(!npc.buffPtBr.empty() ? npc.buffPtBr : npc.buffEn);
            for (uint32_t sk : npc.skillKeys)
            {
                auto it = g_skillByKey.find(sk);
                if (it != g_skillByKey.end())
                {
                    const BondSkill& s = g_skills[it->second];
                    const std::string& namePt = !s.namePtBr.empty() ? s.namePtBr : s.nameEn;
                    const std::string& discPt = !s.disciplinePtBr.empty() ? s.disciplinePtBr : s.disciplineEn;
                    addEn(s.nameEn);
                    addPt(namePt);
                    addEn(s.disciplineEn);
                    addPt(discPt);
                    addEn(s.facilityHint);
                    if (const auto* fh = FindFacilityHintEntry(s.facilityHint))
                        addPt(fh->ptBr);
                    else
                        addPt(s.facilityHint);
                    if (s.tier > 0)
                    {
                        const std::string numStr = std::to_string(s.tier);
                        const char* rom = RomanTier(s.tier);
                        addEn("rank " + numStr);
                        addEn("tier " + numStr);
                        addPt("rank " + numStr);
                        addPt("tier " + numStr);
                        addPt("nivel " + numStr);
                        if (!s.nameEn.empty())       addEn(s.nameEn + " " + numStr);
                        if (!s.disciplineEn.empty()) addEn(s.disciplineEn + " " + numStr);
                        if (!namePt.empty())         addPt(namePt + " " + numStr);
                        if (!discPt.empty())         addPt(discPt + " " + numStr);
                        if (rom[0])
                        {
                            const std::string romStr(rom);
                            addEn(romStr);
                            addEn("rank " + romStr);
                            addEn("tier " + romStr);
                            addPt(romStr);
                            addPt("rank " + romStr);
                            addPt("tier " + romStr);
                            addPt("nivel " + romStr);
                            if (!s.nameEn.empty())       addEn(s.nameEn + " " + romStr);
                            if (!s.disciplineEn.empty()) addEn(s.disciplineEn + " " + romStr);
                            if (!namePt.empty())         addPt(namePt + " " + romStr);
                            if (!discPt.empty())         addPt(discPt + " " + romStr);
                        }
                    }
                }
            }
            for (const BondGift& g : npc.gifts)
            {
                if (g.isGroup)
                {
                    if (const auto* ge = FindGiftGroupEntry(g.key))
                    {
                        addEn(ge->en);
                        addPt(ge->ptBr);
                    }
                }
                else
                {
                    std::string enLabel;
                    if (const Item* it = ItemDb::Find(g.key))
                    {
                        enLabel = it->Label();
                        addEn(enLabel);
                    }
                    const std::string& pt = Checklist::PtBrName(g.key);
                    if (!pt.empty()) addPt(pt);
                    else if (!enLabel.empty()) addPt(enLabel);
                }
            }
            if (auto it = g_rewardsByChar.find(npc.charKey); it != g_rewardsByChar.end())
            {
                for (size_t idx : it->second)
                {
                    const BondReward& rw = g_rewards[idx];
                    addEn(rw.itemEn);
                    addPt(!rw.itemPtBr.empty() ? rw.itemPtBr : rw.itemEn);
                    addEn(rw.poolLabelEn);
                    addPt(!rw.poolLabelPtBr.empty() ? rw.poolLabelPtBr : rw.poolLabelEn);
                }
            }
            npc.loSearchEn   = FoldSearch(rawEn.c_str());
            npc.loSearchPtBr = FoldSearch(rawPt.c_str());
            npc.loSearch     = npc.loSearchEn;
            if (!npc.loSearchPtBr.empty())
            {
                if (!npc.loSearch.empty()) npc.loSearch.push_back(' ');
                npc.loSearch += npc.loSearchPtBr;
            }
            npc.sortKeyEn   = FoldSearch(npc.nameEn.c_str());
            npc.sortKeyPtBr = FoldSearch((!npc.namePtBr.empty() ? npc.namePtBr : npc.nameEn).c_str());
        }

        static bool ParseBondLineInternal(const std::string& line, BondNpc& npc)
        {
            if (line.empty()) return false;
            const auto cols = SplitTab(line);
            if (cols.size() < 15) return false;
            npc = BondNpc{};
            npc.charKey      = static_cast<uint32_t>(std::strtoul(cols[0].c_str(), nullptr, 10));
            npc.nameEn       = cols[1];
            npc.namePtBr     = cols[2];
            npc.roles        = static_cast<uint16_t>(std::strtoul(cols[3].c_str(), nullptr, 10));
            npc.marriageable = static_cast<uint8_t>(std::strtoul(cols[4].c_str(), nullptr, 10));
            npc.hasAffinity  = (std::atoi(cols[5].c_str()) != 0);

            for (const std::string& tok : SplitSemi(cols[6]))
            {
                if (tok.size() > 2 && tok[0] == '0' && (tok[1] == 'x' || tok[1] == 'X'))
                {
                    npc.affinityGroupHashes.push_back(
                        static_cast<uint32_t>(std::strtoul(tok.c_str() + 2, nullptr, 16)));
                }
                else if (tok.compare(0, 5, "item:") == 0 || tok.compare(0, 4, "grp:") == 0)
                {
                    const bool isGrp = (tok[0] == 'g');
                    const size_t p1 = isGrp ? 4u : 5u;
                    const size_t p2 = tok.find(':', p1);
                    if (p2 != std::string::npos)
                    {
                        BondGift g;
                        g.isGroup = isGrp;
                        g.key     = static_cast<uint32_t>(std::strtoul(tok.c_str() + p1, nullptr, 10));
                        g.points  = std::atoi(tok.c_str() + p2 + 1);
                        if (g.key != 0) npc.gifts.push_back(g);
                    }
                }
            }
            std::sort(npc.gifts.begin(), npc.gifts.end(), [](const BondGift& a, const BondGift& b) {
                if (a.points != b.points) return a.points > b.points;
                if (a.isGroup != b.isGroup) return !a.isGroup; // specific items before groups on tie
                return a.key < b.key;
            });

            npc.factionEn   = cols[7];
            npc.factionPtBr = cols[8];
            for (const std::string& sk : SplitSemi(cols[9]))
            {
                const uint32_t k = static_cast<uint32_t>(std::strtoul(sk.c_str(), nullptr, 10));
                if (k) npc.skillKeys.push_back(k);
            }
            npc.buffEn   = cols[10];
            npc.buffPtBr = cols[11];
            for (const std::string& bk : SplitSemi(cols[12]))
            {
                const uint32_t k = static_cast<uint32_t>(std::strtoul(bk.c_str(), nullptr, 10));
                if (k) npc.buffKeys.push_back(k);
            }
            npc.durationS = static_cast<uint32_t>(std::strtoul(cols[13].c_str(), nullptr, 10));
            npc.portrait  = cols[14];

            // Optional Option 3 trailing columns (safe defaults if absent in legacy 15-col TSVs)
            if (cols.size() > 15) npc.regionEn        = cols[15];
            if (cols.size() > 16) npc.regionPtBr      = cols[16];
            if (cols.size() > 17) npc.locationSpoiler = (std::atoi(cols[17].c_str()) != 0);
            if (cols.size() > 18) npc.isDlcOnly       = (std::atoi(cols[18].c_str()) != 0);

            return npc.charKey != 0;
        }

        static bool ParseRewardLineInternal(const std::string& line, BondReward& rw)
        {
            if (line.empty()) return false;
            const auto cols = SplitTab(line);
            if (cols.size() < 10) return false;
            rw = BondReward{};
            rw.charKey       = static_cast<uint32_t>(std::strtoul(cols[0].c_str(), nullptr, 10));
            rw.rewardKind    = static_cast<uint8_t>(std::strtoul(cols[1].c_str(), nullptr, 10));
            rw.dropsetKey    = static_cast<uint32_t>(std::strtoul(cols[2].c_str(), nullptr, 10));
            rw.itemKey       = static_cast<uint32_t>(std::strtoul(cols[3].c_str(), nullptr, 10));
            rw.qty           = std::max(1, std::atoi(cols[4].c_str()));
            rw.ratePct       = static_cast<float>(std::atof(cols[5].c_str()));
            rw.itemEn        = cols[6];
            rw.itemPtBr      = cols[7];
            rw.poolLabelEn   = cols[8];
            rw.poolLabelPtBr = cols[9];
            return rw.charKey != 0 && rw.itemKey != 0 &&
                   rw.rewardKind >= kRewardUniqueGuaranteed && rw.rewardKind <= kRewardArchetypePool;
        }

        static bool LoadCatalogLocked()
        {
            if (g_catalogLoaded) return true;

            std::string skillsText;
            std::string bondsText;
            std::string synText;
            std::string rewText;
            bool f1 = false, f2 = false, f3 = false, f4 = false;
            if (!Paths::ReadDataText(L"CrimsonQoL.bondskills.tsv", L"ML_BONDSKILLS_TSV", skillsText, &f1) ||
                !Paths::ReadDataText(L"CrimsonQoL.bonds.tsv", L"ML_BONDS_TSV", bondsText, &f2) ||
                !Paths::ReadDataText(L"CrimsonQoL.bondsynergies.tsv", L"ML_BONDSYNERGIES_TSV", synText, &f3))
            {
                LOG_ERR("[bonds] Failed to load embedded or external CrimsonQoL.bond*.tsv tables.");
                return false;
            }
            const bool hasRewardsFile =
                Paths::ReadDataText(L"CrimsonQoL.bondrewards.tsv", L"ML_BONDREWARDS_TSV", rewText, &f4);

            g_skills.clear();
            g_skillByKey.clear();
            g_npcs.clear();
            g_npcByKey.clear();
            g_synergies.clear();
            g_partners.clear();
            g_rewards.clear();
            g_rewardsByChar.clear();
            g_protectedUniqueItems.clear();
            g_protectedWitchItems.clear();
            g_actionableTotal = 0;
            g_workerTotal     = 0;
            g_notableTotal    = 0;
            g_hybridTotal     = 0;
            g_cheatOnlyTotal  = 0;

            // 1. Skills
            {
                std::vector<std::string> lines;
                ParseLines(skillsText, lines);
                for (size_t i = 1; i < lines.size(); ++i)
                {
                    if (lines[i].empty()) continue;
                    const auto cols = SplitTab(lines[i]);
                    if (cols.size() < 8) continue;
                    BondSkill s;
                    s.skillKey       = static_cast<uint32_t>(std::strtoul(cols[0].c_str(), nullptr, 10));
                    s.internalKey    = cols[1];
                    s.disciplineEn   = cols[2];
                    s.disciplinePtBr = cols[3];
                    s.nameEn         = cols[4];
                    s.namePtBr       = cols[5];
                    s.tier           = std::atoi(cols[6].c_str());
                    s.facilityHint   = cols[7];
                    if (s.skillKey == 0) continue;
                    g_skillByKey[s.skillKey] = g_skills.size();
                    g_skills.push_back(std::move(s));
                }
            }

            // 2. Bonds
            {
                std::vector<std::string> lines;
                ParseLines(bondsText, lines);
                g_npcs.reserve(lines.size());
                for (size_t i = 1; i < lines.size(); ++i)
                {
                    BondNpc npc;
                    if (!ParseBondLineInternal(lines[i], npc)) continue;
                    if (npc.IsActionable()) ++g_actionableTotal;
                    if (npc.IsWorker())     ++g_workerTotal;
                    if (npc.IsNotable())    ++g_notableTotal;
                    if (npc.IsHybrid())     ++g_hybridTotal;
                    if (npc.IsCheatOnly())  ++g_cheatOnlyTotal;

                    g_npcByKey[npc.charKey] = g_npcs.size();
                    g_npcs.push_back(std::move(npc));
                }
            }

            // 3. Trust gift rewards (companion MasterLooter.bondrewards.tsv)
            if (hasRewardsFile)
            {
                std::vector<std::string> lines;
                ParseLines(rewText, lines);
                g_rewards.reserve(lines.size());
                for (size_t i = 1; i < lines.size(); ++i)
                {
                    BondReward rw;
                    if (!ParseRewardLineInternal(lines[i], rw)) continue;
                    auto itNpc = g_npcByKey.find(rw.charKey);
                    if (itNpc == g_npcByKey.end()) continue;
                    const size_t idx = g_rewards.size();
                    const uint8_t bit = static_cast<uint8_t>(1u << (rw.rewardKind - 1u));
                    g_npcs[itNpc->second].rewardMask |= bit;
                    g_rewardsByChar[rw.charKey].push_back(idx);
                    if (rw.rewardKind == kRewardUniqueGuaranteed && rw.itemKey != 0)
                        g_protectedUniqueItems.insert(rw.itemKey);
                    else if (rw.rewardKind == kRewardWitchPool && rw.itemKey != 0)
                        g_protectedWitchItems.insert(rw.itemKey);
                    g_rewards.push_back(std::move(rw));
                }
            }

            // Build search blobs after skills + rewards are indexed
            for (BondNpc& npc : g_npcs)
                RebuildSearchBlob(npc);

            // 3. Synergies
            {
                std::vector<std::string> lines;
                ParseLines(synText, lines);
                g_synergies.reserve(lines.size());
                for (size_t i = 1; i < lines.size(); ++i)
                {
                    if (lines[i].empty()) continue;
                    const auto cols = SplitTab(lines[i]);
                    if (cols.size() < 4) continue;
                    BondSynergy syn;
                    syn.pairKey  = std::strtoull(cols[0].c_str(), nullptr, 10);
                    syn.npcA     = static_cast<uint32_t>(std::strtoul(cols[1].c_str(), nullptr, 10));
                    syn.npcB     = static_cast<uint32_t>(std::strtoul(cols[2].c_str(), nullptr, 10));
                    syn.relation = static_cast<uint8_t>(std::strtoul(cols[3].c_str(), nullptr, 10));
                    if (!syn.npcA || !syn.npcB) continue;
                    g_synergies.push_back(syn);

                    g_partners[syn.npcA].push_back({ syn.npcB, syn.relation });
                    g_partners[syn.npcB].push_back({ syn.npcA, syn.relation });

                    auto inc = [&](uint32_t k) {
                        auto it = g_npcByKey.find(k);
                        if (it != g_npcByKey.end())
                        {
                            if (syn.relation == 0) ++g_npcs[it->second].friendlyCount;
                            else                   ++g_npcs[it->second].hostileCount;
                        }
                    };
                    inc(syn.npcA);
                    inc(syn.npcB);
                }
                for (auto& kv : g_partners)
                {
                    auto& vec = kv.second;
                    std::sort(vec.begin(), vec.end(), [](const auto& a, const auto& b) {
                        if (a.second != b.second) return a.second < b.second; // Friendly (0) first
                        return a.first < b.first;
                    });
                }
            }

            g_catalogLoaded = !g_npcs.empty();
            g_catalogLoadedAtomic.store(g_catalogLoaded, std::memory_order_release);
            if (g_catalogLoaded)
            {
                LOG_OK("[bonds] Loaded %d bonds (%d actionable, %d workers, %d notables, %d hybrids, %d cheat-only), %d synergies, %d skills, %d reward rows.",
                       static_cast<int>(g_npcs.size()), g_actionableTotal, g_workerTotal,
                       g_notableTotal, g_hybridTotal, g_cheatOnlyTotal,
                       static_cast<int>(g_synergies.size()), static_cast<int>(g_skills.size()),
                       static_cast<int>(g_rewards.size()));
            }
            return g_catalogLoaded;
        }

        static std::wstring StateFilePath()
        {
            return Paths::ProfileFile(L"CrimsonQoL.bonds.tsv");
        }

        static bool SaveLocked(bool force)
        {
            if (!force && !g_dirty) return true;
            Paths::EnsureProfileDir();
            const std::wstring path = StateFilePath();
            if (path.empty()) return false;
            const std::wstring tmpPath = path + L".tmp";

            FILE* f = _wfopen(tmpPath.c_str(), L"wb");
            if (!f) return false;

            std::string buf;
            buf.reserve(4096);
            buf += "# bonds_v1\n";
            if (g_spoilerMode)
                buf += "# spoiler_mode\t1\n";
            buf += "char_key\tstatus\trel_state\ttrust_live\tflags\tsource\tupdated_at\tnote\n";

            std::vector<uint32_t> keys;
            keys.reserve(g_userStates.size());
            for (const auto& kv : g_userStates)
            {
                if (!kv.second.IsDefault())
                    keys.push_back(kv.first);
            }
            std::sort(keys.begin(), keys.end());

            for (uint32_t k : keys)
            {
                const BondUserState& st = g_userStates[k];
                char hdr[128];
                std::snprintf(hdr, sizeof hdr, "%u\t%u\t%u\t%d\t%u\t%u\t%lld\t",
                              k,
                              static_cast<unsigned>(st.status),
                              static_cast<unsigned>(st.relState),
                              static_cast<int>(st.trustLive),
                              static_cast<unsigned>(st.flags),
                              static_cast<unsigned>(st.source),
                              static_cast<long long>(st.updatedAt));
                buf += hdr;
                buf += EscapeNote(st.note);
                buf.push_back('\n');
            }

            const bool wrote = buf.empty() || std::fwrite(buf.data(), 1, buf.size(), f) == buf.size();
            const bool closed = (std::fclose(f) == 0);
            if (!wrote || !closed)
            {
                DeleteFileW(tmpPath.c_str());
                return false;
            }
            if (!MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            {
                DeleteFileW(tmpPath.c_str());
                return false;
            }
            g_dirty = false;
            g_dirtySince = 0;
            return true;
        }

        static BondUserState StateOfLocked(uint32_t charKey)
        {
            auto it = g_userStates.find(charKey);
            return (it != g_userStates.end()) ? it->second : BondUserState{};
        }

        static BondLiveState LiveStateOfLocked(uint32_t charKey)
        {
            auto it = g_liveStates.find(charKey);
            return (it != g_liveStates.end()) ? it->second : BondLiveState{};
        }

        static void MarkDirtyLocked()
        {
            if (!g_dirty) g_dirtySince = GetTickCount64();
            g_dirty = true;
            ++g_version;
        }
    } // anonymous namespace

    std::string FoldSearch(const char* utf8)
    {
        if (!utf8 || !*utf8) return {};
        std::string out;
        const unsigned char* p = reinterpret_cast<const unsigned char*>(utf8);
        while (*p)
        {
            const unsigned char c = *p;
            if (c < 0x80u)
            {
                out.push_back(static_cast<char>(std::tolower(c)));
                ++p;
            }
            else if (c == 0xC3u && p[1] != 0)
            {
                const unsigned char b = p[1];
                char mapped = 0;
                if ((b >= 0x80u && b <= 0x85u) || (b >= 0xA0u && b <= 0xA5u))      mapped = 'a';
                else if (b == 0x87u || b == 0xA7u)                                  mapped = 'c';
                else if ((b >= 0x88u && b <= 0x8Bu) || (b >= 0xA8u && b <= 0xABu))  mapped = 'e';
                else if ((b >= 0x8Cu && b <= 0x8Fu) || (b >= 0xACu && b <= 0xAFu))  mapped = 'i';
                else if (b == 0x91u || b == 0xB1u)                                  mapped = 'n';
                else if ((b >= 0x92u && b <= 0x96u) || (b >= 0xB2u && b <= 0xB6u))  mapped = 'o';
                else if ((b >= 0x99u && b <= 0x9Cu) || (b >= 0xB9u && b <= 0xBCu))  mapped = 'u';
                else if (b == 0x9Du || b == 0xBDu || b == 0xBFu)                    mapped = 'y';
                if (mapped)
                    out.push_back(mapped);
                else
                {
                    out.push_back(static_cast<char>(c));
                    out.push_back(static_cast<char>(b));
                }
                p += 2;
            }
            else
            {
                out.push_back(static_cast<char>(c));
                ++p;
            }
        }
        return out;
    }

    std::string EscapeNote(const std::string& raw)
    {
        std::string out;
        out.reserve(raw.size());
        for (char c : raw)
        {
            switch (c)
            {
                case '\\': out += "\\\\"; break;
                case '\t': out += "\\t";  break;
                case '\r': out += "\\r";  break;
                case '\n': out += "\\n";  break;
                default:   out.push_back(c); break;
            }
        }
        return out;
    }

    std::string UnescapeNote(const std::string& escaped)
    {
        std::string out;
        out.reserve(escaped.size());
        for (size_t i = 0; i < escaped.size(); ++i)
        {
            if (escaped[i] == '\\' && i + 1 < escaped.size())
            {
                const char nxt = escaped[++i];
                switch (nxt)
                {
                    case '\\': out.push_back('\\'); break;
                    case 't':  out.push_back('\t'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 'n':  out.push_back('\n'); break;
                    default:   out.push_back('\\'); out.push_back(nxt); break;
                }
            }
            else
            {
                out.push_back(escaped[i]);
            }
        }
        return out;
    }

    bool LoadCatalog()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        return LoadCatalogLocked();
    }

    bool CatalogLoaded()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        return g_catalogLoaded;
    }

    bool IsLoaded()
    {
        return g_catalogLoadedAtomic.load(std::memory_order_acquire);
    }

    void Load()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        g_userStates.clear();
        g_spoilerMode = false;
        g_dirty = false;
        g_dirtySince = 0;

        const std::wstring path = StateFilePath();
        if (!path.empty())
        {
            FILE* f = _wfopen(path.c_str(), L"rb");
            if (f)
            {
                std::string text;
                char chunk[4096];
                size_t n = 0;
                while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0)
                    text.append(chunk, n);
                std::fclose(f);

                std::vector<std::string> lines;
                ParseLines(text, lines);
                for (const std::string& line : lines)
                {
                    if (line.empty()) continue;
                    if (line.compare(0, 15, "# spoiler_mode\t") == 0)
                    {
                        g_spoilerMode = (std::atoi(line.c_str() + 15) != 0);
                        continue;
                    }
                    if (line[0] == '#') continue;
                    if (line.compare(0, 9, "char_key\t") == 0) continue;
                    const auto cols = SplitTab(line);
                    if (cols.size() < 7) continue;
                    const uint32_t ck = static_cast<uint32_t>(std::strtoul(cols[0].c_str(), nullptr, 10));
                    if (!ck) continue;
                    BondUserState st;
                    st.status    = static_cast<uint8_t>(std::clamp(std::atoi(cols[1].c_str()), 0, 3));
                    st.relState  = static_cast<uint8_t>(std::clamp(std::atoi(cols[2].c_str()), 0, 3));
                    st.trustLive = static_cast<int16_t>(std::clamp(std::atoi(cols[3].c_str()), -1, 100));
                    st.flags     = static_cast<uint8_t>(std::strtoul(cols[4].c_str(), nullptr, 10) & 0xFFu);
                    st.source    = static_cast<uint8_t>(std::strtoul(cols[5].c_str(), nullptr, 10) & 0xFFu);
                    st.updatedAt = std::strtoll(cols[6].c_str(), nullptr, 10);
                    if (cols.size() >= 8)
                        st.note = UnescapeNote(cols[7]);
                    if (!st.IsDefault())
                        g_userStates[ck] = std::move(st);
                }
            }
        }
        ++g_version;
    }

    bool Save(bool force)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        return SaveLocked(force);
    }

    void SaveIfDirty(bool force)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (!g_dirty) return;
        const ULONGLONG now = GetTickCount64();
        if (!force && (now - g_dirtySince) < 1500) return;
        SaveLocked(true);
    }

    void ClearAll()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_userStates.clear();
        g_spoilerMode = false;
        MarkDirtyLocked();
        SaveLocked(true);
    }

    uint64_t Version()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        return g_version;
    }

    const std::vector<BondNpc>& All()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        return g_npcs;
    }

    const std::vector<BondSynergy>& Synergies()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        return g_synergies;
    }

    const std::vector<BondSkill>& Skills()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        return g_skills;
    }

    const std::vector<BondReward>& AllRewards()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        return g_rewards;
    }

    const BondNpc* Find(uint32_t charKey)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        auto it = g_npcByKey.find(charKey);
        return (it != g_npcByKey.end()) ? &g_npcs[it->second] : nullptr;
    }

    const BondSkill* FindSkill(uint32_t skillKey)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        auto it = g_skillByKey.find(skillKey);
        return (it != g_skillByKey.end()) ? &g_skills[it->second] : nullptr;
    }

    std::vector<BondReward> RewardsOf(uint32_t charKey)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        std::vector<BondReward> out;
        auto it = g_rewardsByChar.find(charKey);
        if (it == g_rewardsByChar.end()) return out;
        out.reserve(it->second.size());
        for (size_t idx : it->second)
            out.push_back(g_rewards[idx]);
        return out;
    }

    std::vector<std::pair<uint32_t, uint8_t>> PartnersOf(uint32_t charKey)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        auto it = g_partners.find(charKey);
        return (it != g_partners.end()) ? it->second : std::vector<std::pair<uint32_t, uint8_t>>{};
    }

    std::vector<std::string> WorkerDisciplines()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        std::unordered_set<std::string> used;
        for (const BondNpc& npc : g_npcs)
        {
            for (uint32_t sk : npc.skillKeys)
            {
                auto it = g_skillByKey.find(sk);
                if (it != g_skillByKey.end())
                    used.insert(g_skills[it->second].disciplineEn);
            }
        }
        std::vector<std::string> out(used.begin(), used.end());
        std::sort(out.begin(), out.end());
        return out;
    }

    std::vector<BondRegionOption> RegionOptions(bool spoilerMode, bool showCheatOnly, bool onlyCheatOnly)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        std::unordered_map<std::string, BondRegionOption> byReg;
        for (const BondNpc& npc : g_npcs)
        {
            if (npc.regionEn.empty()) continue;
            if (onlyCheatOnly && !npc.IsCheatOnly()) continue;
            const BondUserState st = StateOfLocked(npc.charKey);
            const BondLiveState lv = LiveStateOfLocked(npc.charKey);
            if (!IsNpcAllowedToDisplay(npc.charKey, st, lv, spoilerMode)) continue;
            if (!IsCheatOnlyVisible(npc, st, lv, showCheatOnly)) continue;
            if (spoilerMode && ShouldMaskLocation(npc, st, lv, true)) continue;
            auto& opt = byReg[npc.regionEn];
            if (opt.regionEn.empty())
            {
                opt.regionEn   = npc.regionEn;
                opt.regionPtBr = npc.regionPtBr.empty() ? npc.regionEn : npc.regionPtBr;
            }
            if (npc.locationSpoiler) opt.isSpoiler = true;
            ++opt.count;
        }
        std::vector<BondRegionOption> out;
        out.reserve(byReg.size());
        for (auto& kv : byReg) out.push_back(std::move(kv.second));
        std::sort(out.begin(), out.end(), [](const BondRegionOption& a, const BondRegionOption& b) {
            return a.regionEn < b.regionEn;
        });
        return out;
    }

    const char* GiftGroupLabel(uint32_t groupKey, bool ptBr)
    {
        if (const auto* e = FindGiftGroupEntry(groupKey))
            return ptBr ? e->ptBr : e->en;
        return ptBr ? "Categoria de Presente" : "Gift Category";
    }

    bool HasGiftGroupLabel(uint32_t groupKey)
    {
        return FindGiftGroupEntry(groupKey) != nullptr;
    }

    int GiftGroupTableCount()
    {
        return static_cast<int>(sizeof(kGiftGroupLabels) / sizeof(kGiftGroupLabels[0]));
    }

    std::string GiftDisplayName(const BondGift& gift, bool ptBr)
    {
        if (gift.isGroup)
            return GiftGroupLabel(gift.key, ptBr);
        if (ptBr)
        {
            const std::string& pt = Checklist::PtBrName(gift.key);
            if (!pt.empty()) return pt;
        }
        if (const Item* it = ItemDb::Find(gift.key))
            return it->Label();
        return ptBr ? "Item Especial" : "Special Item";
    }

    const uint32_t* GiftGroupItemKeys(uint32_t groupKey, size_t& outCount)
    {
        outCount = 0;
        if (!groupKey) return nullptr;
        constexpr size_t kN = sizeof(detail::kBondGiftGroupSpans) / sizeof(detail::kBondGiftGroupSpans[0]);
        size_t lo = 0, hi = kN;
        while (lo < hi)
        {
            const size_t mid = lo + (hi - lo) / 2;
            const uint32_t k = detail::kBondGiftGroupSpans[mid].groupKey;
            if (k < groupKey) lo = mid + 1;
            else hi = mid;
        }
        if (lo < kN && detail::kBondGiftGroupSpans[lo].groupKey == groupKey)
        {
            outCount = detail::kBondGiftGroupSpans[lo].count;
            return detail::kBondGiftGroupItems + detail::kBondGiftGroupSpans[lo].offset;
        }
        return nullptr;
    }

    std::vector<uint32_t> ExpandGiftItemKeys(const BondGift& gift)
    {
        std::vector<uint32_t> out;
        if (gift.key == 0) return out;
        if (!gift.isGroup)
        {
            out.push_back(gift.key);
            return out;
        }
        size_t count = 0;
        const uint32_t* items = GiftGroupItemKeys(gift.key, count);
        if (items && count > 0)
            out.assign(items, items + count);
        return out;
    }

    ProtectedGiftKind ProtectedBondGiftKind(uint32_t itemKey)
    {
        if (!itemKey || !IsLoaded()) return ProtectedGiftKind::None;
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_protectedUniqueItems.find(itemKey) != g_protectedUniqueItems.end())
            return ProtectedGiftKind::UniqueGuaranteed;
        if (g_protectedWitchItems.find(itemKey) != g_protectedWitchItems.end())
            return ProtectedGiftKind::WitchPool;
        return ProtectedGiftKind::None;
    }

    bool IsProtectedBondGift(uint32_t itemKey)
    {
        return ProtectedBondGiftKind(itemKey) != ProtectedGiftKind::None;
    }

    bool ShouldAutoSellProtectBondItem(uint32_t itemKey, bool* outDeferredBoot)
    {
        if (outDeferredBoot) *outDeferredBoot = false;
        if (!itemKey) return false;
        if (!IsLoaded())
        {
            if (outDeferredBoot) *outDeferredBoot = true;
            return true;
        }
        return IsProtectedBondGift(itemKey);
    }

    size_t ProtectedUniqueItemCount()
    {
        if (!IsLoaded()) return 0;
        std::lock_guard<std::mutex> lk(g_mu);
        return g_protectedUniqueItems.size();
    }

    size_t ProtectedWitchItemCount()
    {
        if (!IsLoaded()) return 0;
        std::lock_guard<std::mutex> lk(g_mu);
        return g_protectedWitchItems.size();
    }

    std::vector<BagItemQty> CaptureBagInventory()
    {
        const auto snap = Checklist::BagSnapshot();
        std::vector<BagItemQty> out;
        out.reserve(snap.size());
        for (const auto& s : snap)
        {
            if (s.key != 0 && s.bagOnly > 0)
                out.push_back({ s.key, s.bagOnly, s.total });
        }
        return out;
    }

    std::vector<BagGiftMatch> FindBagGiftsForNpc(const BondNpc& npc, const std::vector<BagItemQty>& bagInv)
    {
        std::vector<BagGiftMatch> out;
        if (npc.gifts.empty() || bagInv.empty()) return out;

        EnsureGiftGroupReverseIndex();

        for (const BagItemQty& b : bagInv)
        {
            if (b.itemKey == 0 || b.bagOnly <= 0) continue;

            int      bestPts       = 0;
            uint32_t bestSourceKey = 0;
            bool     bestFromGroup = true;

            // Direct item gifts
            for (const BondGift& g : npc.gifts)
            {
                if (!g.isGroup && g.key == b.itemKey && g.points > 0)
                {
                    if (g.points > bestPts || (g.points == bestPts && bestFromGroup))
                    {
                        bestPts       = g.points;
                        bestSourceKey = g.key;
                        bestFromGroup = false;
                    }
                }
            }

            // Expanded itemgroupinfo gifts
            auto revIt = g_itemToGiftGroups.find(b.itemKey);
            if (revIt != g_itemToGiftGroups.end())
            {
                for (uint32_t gk : revIt->second)
                {
                    for (const BondGift& g : npc.gifts)
                    {
                        if (g.isGroup && g.key == gk && g.points > 0)
                        {
                            if (g.points > bestPts)
                            {
                                bestPts       = g.points;
                                bestSourceKey = g.key;
                                bestFromGroup = true;
                            }
                        }
                    }
                }
            }

            if (bestPts > 0)
            {
                out.push_back({ b.itemKey, bestSourceKey, bestFromGroup, bestPts, b.bagOnly, b.total });
            }
        }

        std::sort(out.begin(), out.end(), [](const BagGiftMatch& a, const BagGiftMatch& b) {
            if (a.points != b.points) return a.points > b.points;
            if (a.bagOnly != b.bagOnly) return a.bagOnly > b.bagOnly;
            if (a.fromGroup != b.fromGroup) return !a.fromGroup;
            return a.itemKey < b.itemKey;
        });
        return out;
    }

    std::vector<BagGiftMatch> FindLiveBagGiftsForNpc(const BondNpc& npc)
    {
        return FindBagGiftsForNpc(npc, CaptureBagInventory());
    }

    const char* FacilityHintLabel(const std::string& hintEn, bool ptBr)
    {
        if (ptBr)
        {
            if (const auto* e = FindFacilityHintEntry(hintEn))
                return e->ptBr;
        }
        return hintEn.c_str();
    }

    bool HasFacilityHintLabel(const std::string& hintEn)
    {
        return FindFacilityHintEntry(hintEn) != nullptr;
    }

    int FacilityHintTableCount()
    {
        return static_cast<int>(sizeof(kFacilityHintLabels) / sizeof(kFacilityHintLabels[0]));
    }

    std::vector<const BondNpc*> QueryNpcs(const BondFilter& filter)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();

        const std::string q = FoldSearch(filter.query.c_str());
        std::vector<const BondNpc*> out;
        out.reserve(g_npcs.size());

        for (const BondNpc& npc : g_npcs)
        {
            // Non-exclusive category membership (an NPC can appear in multiple groups)
            if (filter.subTab == BondSubTab::All)
            {
                // All named NPCs in catalog (subject to strict visibility/filter gates below)
            }
            else if (filter.subTab == BondSubTab::Workers)
            {
                if (!npc.IsWorker()) continue;
                if (filter.workerSubFilter == 1 && (npc.roles & kRoleEmploy) == 0) continue;
                if (filter.workerSubFilter == 2 && (npc.roles & kRoleSkillWorker) == 0) continue;
                if (filter.workerSubFilter == 3 && !npc.IsComradeOrGreymaneAlly()) continue;
                if (!filter.disciplineEn.empty())
                {
                    bool hasDisc = false;
                    for (uint32_t sk : npc.skillKeys)
                    {
                        auto it = g_skillByKey.find(sk);
                        if (it != g_skillByKey.end() && g_skills[it->second].disciplineEn == filter.disciplineEn)
                        {
                            hasDisc = true;
                            break;
                        }
                    }
                    if (!hasDisc) continue;
                }
            }
            else if (filter.subTab == BondSubTab::Notables)
            {
                if (!npc.IsNotable()) continue;
                if (filter.notableSubFilter == 1 && npc.durationS == 0) continue;
                if (filter.notableSubFilter == 2 && npc.durationS > 0) continue;
                if (filter.notableSubFilter == 3 && !npc.IsHybrid()) continue;
            }
            else if (filter.subTab == BondSubTab::Comrades)
            {
                if (!npc.IsComradeOrGreymaneAlly()) continue;
            }
            else if (filter.subTab == BondSubTab::Shopkeepers)
            {
                if (!npc.IsShopkeeper()) continue;
            }
            else if (filter.subTab == BondSubTab::Marriageable)
            {
                if (npc.marriageable == 0) continue;
            }
            else if (filter.subTab == BondSubTab::Other)
            {
                if (!npc.IsOtherCategory()) continue;
            }
            else
            {
                continue;
            }

            // Shared filter chips (uses EffectiveStatus so live recruited workers
            // are reflected when manual status is unset, while preserving overrides)
            const BondUserState st = StateOfLocked(npc.charKey);
            const BondLiveState lv = LiveStateOfLocked(npc.charKey);
            if (!IsNpcAllowedToDisplay(npc.charKey, st, lv, filter.spoilerMode)) continue;
            if (filter.onlyCheatOnly && !npc.IsCheatOnly()) continue;
            if (!IsCheatOnlyVisible(npc, st, lv, filter.showCheatOnly)) continue;
            const uint8_t effStatus = EffectiveStatus(st, lv);
            if (filter.onlyMarriageable && npc.marriageable == 0) continue;
            if (filter.onlyHybrids && !npc.IsHybrid()) continue;
            if (filter.onlyFavorites && (st.flags & kFlagFavorite) == 0) continue;
            if (filter.metFilter == 1 && effStatus == kStatusUnmet) continue;
            if (filter.metFilter == 2 && effStatus != kStatusUnmet) continue;
            if (filter.recruitFilter == 1 && (effStatus < kStatusRecruited || (npc.roles & kRoleComrade) != 0)) continue;
            if (filter.recruitFilter == 2 && effStatus >= kStatusRecruited) continue;
            if (filter.onlyShopkeepers && !npc.IsShopkeeper()) continue;
            if (filter.hideMaxTrust && lv.synced && !lv.IsUsingRomanceAffinity() &&
                lv.hasLiveFriendly && lv.liveFriendly >= 100) continue;

            if (filter.trustGiftFilter != 0)
            {
                if (ShouldMaskTrustGift(npc, st, lv, filter.spoilerMode)) continue;
                if (filter.trustGiftFilter == 1 && !npc.HasAnyReward()) continue;
                if (filter.trustGiftFilter == 2 && !npc.HasUniqueReward()) continue;
                if (filter.trustGiftFilter == 3 && !npc.HasWitchReward()) continue;
                if (filter.trustGiftFilter == 4 && !npc.HasArchetypeReward()) continue;
            }

            if (!filter.regionEn.empty())
            {
                if (ShouldMaskLocation(npc, st, lv, filter.spoilerMode)) continue;
                if (npc.regionEn != filter.regionEn) continue;
            }

            if (filter.skillTierFilter > 0)
            {
                const bool matchDisc = (filter.subTab == BondSubTab::Workers && !filter.disciplineEn.empty());
                bool hasTier = false;
                for (uint32_t sk : npc.skillKeys)
                {
                    auto it = g_skillByKey.find(sk);
                    if (it != g_skillByKey.end())
                    {
                        const BondSkill& s = g_skills[it->second];
                        if (s.tier == filter.skillTierFilter && (!matchDisc || s.disciplineEn == filter.disciplineEn))
                        {
                            hasTier = true;
                            break;
                        }
                    }
                }
                if (!hasTier) continue;
            }

            if (!q.empty())
            {
                const std::string& blob = filter.ptBr ? npc.loSearchPtBr : npc.loSearchEn;
                const bool inCatalog = blob.find(q) != std::string::npos;
                const bool inNote = !st.note.empty() && FoldSearch(st.note.c_str()).find(q) != std::string::npos;
                if (!inCatalog && !inNote) continue;
            }

            out.push_back(&npc);
        }

        // Sort: Favorites first, then accent-folded active localized display name
        std::stable_sort(out.begin(), out.end(), [&](const BondNpc* a, const BondNpc* b) {
            const bool favA = (StateOfLocked(a->charKey).flags & kFlagFavorite) != 0;
            const bool favB = (StateOfLocked(b->charKey).flags & kFlagFavorite) != 0;
            if (favA != favB) return favA;
            const std::string& ka = filter.ptBr ? a->sortKeyPtBr : a->sortKeyEn;
            const std::string& kb = filter.ptBr ? b->sortKeyPtBr : b->sortKeyEn;
            if (ka != kb) return ka < kb;
            return a->charKey < b->charKey;
        });

        return out;
    }

    std::vector<std::pair<int, int>> AvailableSkillTiers(const BondFilter& filter)
    {
        BondFilter base = filter;
        base.skillTierFilter = 0;
        const auto npcs = QueryNpcs(base);
        std::lock_guard<std::mutex> lk(g_mu);
        const bool matchDisc = (base.subTab == BondSubTab::Workers && !base.disciplineEn.empty());
        std::unordered_map<int, int> counts;
        for (const BondNpc* npc : npcs)
        {
            if (!npc || npc->skillKeys.empty()) continue;
            uint32_t seenMask = 0;
            for (uint32_t sk : npc->skillKeys)
            {
                auto it = g_skillByKey.find(sk);
                if (it == g_skillByKey.end()) continue;
                const BondSkill& s = g_skills[it->second];
                if (s.tier <= 0 || s.tier >= 31) continue;
                if (matchDisc && s.disciplineEn != base.disciplineEn) continue;
                const uint32_t bit = 1u << static_cast<uint32_t>(s.tier);
                if ((seenMask & bit) == 0)
                {
                    seenMask |= bit;
                    ++counts[s.tier];
                }
            }
        }
        std::vector<std::pair<int, int>> out;
        out.reserve(counts.size());
        for (const auto& kv : counts)
        {
            if (kv.second > 0)
                out.push_back(kv);
        }
        std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
            return a.first < b.first;
        });
        return out;
    }

    std::vector<const BondSynergy*> QuerySynergies(const BondFilter& filter)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();

        const std::string q = FoldSearch(filter.query.c_str());
        std::vector<const BondSynergy*> out;
        out.reserve(g_synergies.size());

        for (const BondSynergy& syn : g_synergies)
        {
            if (filter.synergyRelFilter == 1 && syn.relation != 0) continue;
            if (filter.synergyRelFilter == 2 && syn.relation != 1) continue;

            auto itA = g_npcByKey.find(syn.npcA);
            auto itB = g_npcByKey.find(syn.npcB);
            const BondNpc* a = (itA != g_npcByKey.end()) ? &g_npcs[itA->second] : nullptr;
            const BondNpc* b = (itB != g_npcByKey.end()) ? &g_npcs[itB->second] : nullptr;

            const bool visA = a && IsNpcAllowedToDisplay(syn.npcA, StateOfLocked(syn.npcA), LiveStateOfLocked(syn.npcA), filter.spoilerMode);
            const bool visB = b && IsNpcAllowedToDisplay(syn.npcB, StateOfLocked(syn.npcB), LiveStateOfLocked(syn.npcB), filter.spoilerMode);
            if (!visA || !visB) continue;

            if (filter.onlyMarriageable)
            {
                const bool mA = a && a->marriageable > 0;
                const bool mB = b && b->marriageable > 0;
                if (!mA && !mB) continue;
            }
            if (filter.onlyFavorites)
            {
                const bool fA = (StateOfLocked(syn.npcA).flags & kFlagFavorite) != 0;
                const bool fB = (StateOfLocked(syn.npcB).flags & kFlagFavorite) != 0;
                if (!fA && !fB) continue;
            }
            if (!q.empty())
            {
                const bool hitA = a && (filter.ptBr ? a->loSearchPtBr : a->loSearchEn).find(q) != std::string::npos;
                const bool hitB = b && (filter.ptBr ? b->loSearchPtBr : b->loSearchEn).find(q) != std::string::npos;
                if (!hitA && !hitB) continue;
            }

            out.push_back(&syn);
        }

        std::stable_sort(out.begin(), out.end(), [&](const BondSynergy* x, const BondSynergy* y) {
            if (x->relation != y->relation) return x->relation < y->relation; // Friendly first
            auto sortKey = [&](uint32_t ck) -> const std::string& {
                static const std::string kEmpty;
                auto it = g_npcByKey.find(ck);
                if (it == g_npcByKey.end()) return kEmpty;
                return filter.ptBr ? g_npcs[it->second].sortKeyPtBr : g_npcs[it->second].sortKeyEn;
            };
            const std::string& ax = sortKey(x->npcA);
            const std::string& ay = sortKey(y->npcA);
            if (ax != ay) return ax < ay;
            const std::string& bx = sortKey(x->npcB);
            const std::string& by = sortKey(y->npcB);
            if (bx != by) return bx < by;
            return x->pairKey < y->pairKey;
        });
        return out;
    }

    BondUserState StateOf(uint32_t charKey)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        return StateOfLocked(charKey);
    }

    void SetStatus(uint32_t charKey, uint8_t status)
    {
        if (!charKey) return;
        std::lock_guard<std::mutex> lk(g_mu);
        BondUserState& st = g_userStates[charKey];
        const uint8_t clamped = static_cast<uint8_t>(std::min<unsigned>(status, kStatusCompleted));
        if (st.status == clamped) return;
        st.status = clamped;
        st.updatedAt = static_cast<int64_t>(std::time(nullptr));
        if (st.IsDefault()) g_userStates.erase(charKey);
        MarkDirtyLocked();
    }

    void SetRelState(uint32_t charKey, uint8_t relState)
    {
        if (!charKey) return;
        std::lock_guard<std::mutex> lk(g_mu);
        BondUserState& st = g_userStates[charKey];
        const uint8_t clamped = static_cast<uint8_t>(std::min<unsigned>(relState, kRelDivorced));
        if (st.relState == clamped) return;
        st.relState = clamped;
        st.updatedAt = static_cast<int64_t>(std::time(nullptr));
        if (st.IsDefault()) g_userStates.erase(charKey);
        MarkDirtyLocked();
    }

    void SetFlag(uint32_t charKey, uint8_t flagBit, bool enabled)
    {
        if (!charKey) return;
        std::lock_guard<std::mutex> lk(g_mu);
        BondUserState& st = g_userStates[charKey];
        const uint8_t next = enabled ? static_cast<uint8_t>(st.flags | flagBit)
                                     : static_cast<uint8_t>(st.flags & ~flagBit);
        if (st.flags == next) return;
        st.flags = next;
        st.updatedAt = static_cast<int64_t>(std::time(nullptr));
        if (st.IsDefault()) g_userStates.erase(charKey);
        MarkDirtyLocked();
    }

    void SetNote(uint32_t charKey, const std::string& note)
    {
        if (!charKey) return;
        std::lock_guard<std::mutex> lk(g_mu);
        BondUserState& st = g_userStates[charKey];
        if (st.note == note) return;
        st.note = note;
        st.updatedAt = static_cast<int64_t>(std::time(nullptr));
        if (st.IsDefault()) g_userStates.erase(charKey);
        MarkDirtyLocked();
    }

    void SetUserState(uint32_t charKey, const BondUserState& st)
    {
        if (!charKey) return;
        std::lock_guard<std::mutex> lk(g_mu);
        if (st.IsDefault())
            g_userStates.erase(charKey);
        else
            g_userStates[charKey] = st;
        MarkDirtyLocked();
    }

    int16_t ClampLiveScore(int64_t rawScore)
    {
        if (rawScore < -100) return -100;
        if (rawScore > 100)  return 100;
        return static_cast<int16_t>(rawScore);
    }

    uint8_t MergeMaritalState(uint8_t existing, uint8_t incoming)
    {
        if (incoming > kRelDivorced) return existing <= kRelDivorced ? existing : kRelNone;
        if (existing > kRelDivorced) existing = kRelNone;
        auto rank = [](uint8_t s) -> int {
            switch (s)
            {
                case kRelSpouse:   return 3;
                case kRelCourting: return 2;
                case kRelDivorced: return 1;
                default:           return 0;
            }
        };
        return rank(incoming) > rank(existing) ? incoming : existing;
    }

    uint8_t EffectiveStatus(const BondUserState& manual, const BondLiveState& live)
    {
        // Preserve any explicit manual status override (Met / Recruited / Completed).
        if (manual.status != kStatusUnmet)
            return manual.status;
        if (!live.synced)
            return kStatusUnmet;
        if (live.liveRecruited)
            return kStatusRecruited;
        if (live.liveKnown)
            return kStatusMet;
        return kStatusUnmet;
    }

    uint8_t EffectiveRelState(const BondUserState& manual, const BondLiveState& live)
    {
        // Preserve any explicit manual relationship override (Courting / Spouse / Divorced).
        if (manual.relState != kRelNone)
            return manual.relState;
        if (live.synced && live.hasLiveMarriage && live.liveMarriageState != kRelNone && live.liveMarriageState <= kRelDivorced)
            return live.liveMarriageState;
        return kRelNone;
    }

    BondLiveState LiveStateOf(uint32_t charKey)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        return LiveStateOfLocked(charKey);
    }

    BondLiveSnapshot LiveSummary()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        return g_liveSummary;
    }

    void ApplyLiveSnapshot(LiveSyncStatus status,
                           const std::vector<std::pair<uint32_t, BondLiveState>>& entries,
                           const BondLiveSnapshot& summary)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_liveStates.clear();
        g_liveStates.reserve(entries.size());
        for (const auto& kv : entries)
        {
            if (!kv.first) continue;
            BondLiveState st = kv.second;
            st.liveFriendly = ClampLiveScore(st.liveFriendly);
            st.liveAffinity = ClampLiveScore(st.liveAffinity);
            if (st.liveMarriageState > kRelDivorced)
                st.liveMarriageState = kRelNone;
            g_liveStates[kv.first] = st;
        }
        g_liveSummary = summary;
        g_liveSummary.status = status;
        ++g_version;
    }

    void ClearLiveState(LiveSyncStatus nextStatus)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        const bool hadAny = !g_liveStates.empty() || g_liveSummary.status != nextStatus || g_liveSummary.matchedCount != 0;
        g_liveStates.clear();
        g_liveSummary = {};
        g_liveSummary.status = nextStatus;
        if (hadAny) ++g_version;
    }

    int ActionableTotalCount()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        return g_actionableTotal;
    }

    int RecruitedActionableCount()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        int count = 0;
        for (const BondNpc& npc : g_npcs)
        {
            if (!npc.IsActionable()) continue;
            const BondUserState st = StateOfLocked(npc.charKey);
            const BondLiveState lv = LiveStateOfLocked(npc.charKey);
            if (EffectiveStatus(st, lv) >= kStatusRecruited)
                ++count;
        }
        return count;
    }

    int RecruitedWorkerCount()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        int count = 0;
        for (const BondNpc& npc : g_npcs)
        {
            if (!npc.IsWorker()) continue;
            const BondUserState st = StateOfLocked(npc.charKey);
            const BondLiveState lv = LiveStateOfLocked(npc.charKey);
            if (EffectiveStatus(st, lv) >= kStatusRecruited)
                ++count;
        }
        return count;
    }

    int RecruitedNonComradeCount()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        int count = 0;
        for (const BondNpc& npc : g_npcs)
        {
            if (!npc.IsWorker() || (npc.roles & kRoleComrade) != 0) continue;
            const BondUserState st = StateOfLocked(npc.charKey);
            const BondLiveState lv = LiveStateOfLocked(npc.charKey);
            if (EffectiveStatus(st, lv) >= kStatusRecruited)
                ++count;
        }
        return count;
    }

    int DiscoveredActionableCount()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        int count = 0;
        for (const BondNpc& npc : g_npcs)
        {
            if (!npc.IsActionable()) continue;
            const BondUserState st = StateOfLocked(npc.charKey);
            const BondLiveState lv = LiveStateOfLocked(npc.charKey);
            if (EffectiveStatus(st, lv) != kStatusUnmet)
                ++count;
        }
        return count;
    }

    int DiscoveredCount()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        int count = 0;
        for (const BondNpc& npc : g_npcs)
        {
            const BondUserState st = StateOfLocked(npc.charKey);
            const BondLiveState lv = LiveStateOfLocked(npc.charKey);
            if (EffectiveStatus(st, lv) != kStatusUnmet)
                ++count;
        }
        return count;
    }

    int WorkerTotalCount()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        return g_workerTotal;
    }

    int NotableTotalCount()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        return g_notableTotal;
    }

    int HybridTotalCount()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        return g_hybridTotal;
    }

    int AllNamedTotalCount(bool showCheatOnly)
    {
        return VisibleAllNamedCount(false, showCheatOnly);
    }

    int CheatOnlyTotalCount()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        return g_cheatOnlyTotal;
    }

    bool SpoilerMode()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        return g_spoilerMode;
    }

    void SetSpoilerMode(bool enabled)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_spoilerMode == enabled) return;
        g_spoilerMode = enabled;
        MarkDirtyLocked();
    }

    bool IsNpcVisibleInSpoilerMode(const BondUserState& st, const BondLiveState& live)
    {
        if ((st.flags & kFlagFavorite) != 0) return true;
        return EffectiveStatus(st, live) != kStatusUnmet;
    }

    bool IsNpcVisibleInSpoilerMode(uint32_t charKey, const BondUserState& st, const BondLiveState& live)
    {
        // Strict runtime DLC-gated spoiler check: Matthias (50901) is hidden until recruited
        if (charKey == kMatthiasCharKey)
            return IsMatthiasRevealed(st, live);
        return IsNpcVisibleInSpoilerMode(st, live);
    }

    bool IsNpcAllowedToDisplay(uint32_t charKey, const BondUserState& st, const BondLiveState& live, bool spoilerMode)
    {
        // Checked BEFORE spoilerMode so Matthias (50901) stays hidden in BOTH Spoiler ON and Spoiler OFF until recruited
        if (charKey == kMatthiasCharKey)
            return IsMatthiasRevealed(st, live);
        if (!spoilerMode) return true;
        return IsNpcVisibleInSpoilerMode(st, live);
    }

    bool IsNpcVisible(uint32_t charKey, bool spoilerMode)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        return IsNpcAllowedToDisplay(charKey, StateOfLocked(charKey), LiveStateOfLocked(charKey), spoilerMode);
    }

    bool IsCheatOnlyVisible(const BondNpc& npc, const BondUserState& st, const BondLiveState& live, bool showCheatOnly)
    {
        if (!npc.IsCheatOnly()) return true;
        if (showCheatOnly) return true;
        if ((st.flags & kFlagFavorite) != 0) return true;
        return EffectiveStatus(st, live) != kStatusUnmet;
    }

    bool ShouldMaskLocation(const BondNpc& npc, const BondUserState& st, const BondLiveState& live, bool spoilerMode)
    {
        if (!spoilerMode || !npc.locationSpoiler) return false;
        return EffectiveStatus(st, live) == kStatusUnmet;
    }

    bool ShouldMaskTrustGift(const BondNpc& npc, const BondUserState& st, const BondLiveState& live, bool spoilerMode)
    {
        if (!spoilerMode || !npc.HasAnyReward()) return false;
        return EffectiveStatus(st, live) == kStatusUnmet;
    }

    int VisibleActionableCount(bool spoilerMode)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        int count = 0;
        for (const BondNpc& npc : g_npcs)
        {
            if (!npc.IsActionable()) continue;
            if (IsNpcAllowedToDisplay(npc.charKey, StateOfLocked(npc.charKey), LiveStateOfLocked(npc.charKey), spoilerMode))
                ++count;
        }
        return count;
    }

    int VisibleAllNamedCount(bool spoilerMode, bool showCheatOnly)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        int count = 0;
        for (const BondNpc& npc : g_npcs)
        {
            const BondUserState st = StateOfLocked(npc.charKey);
            const BondLiveState lv = LiveStateOfLocked(npc.charKey);
            if (!IsNpcAllowedToDisplay(npc.charKey, st, lv, spoilerMode)) continue;
            if (!IsCheatOnlyVisible(npc, st, lv, showCheatOnly)) continue;
            ++count;
        }
        return count;
    }

    int VisibleWorkerCount(bool spoilerMode, bool showCheatOnly)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        int count = 0;
        for (const BondNpc& npc : g_npcs)
        {
            if (!npc.IsWorker()) continue;
            const BondUserState st = StateOfLocked(npc.charKey);
            const BondLiveState lv = LiveStateOfLocked(npc.charKey);
            if (!IsNpcAllowedToDisplay(npc.charKey, st, lv, spoilerMode)) continue;
            if (!IsCheatOnlyVisible(npc, st, lv, showCheatOnly)) continue;
            ++count;
        }
        return count;
    }

    int VisibleNotableCount(bool spoilerMode, bool showCheatOnly)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        int count = 0;
        for (const BondNpc& npc : g_npcs)
        {
            if (!npc.IsNotable()) continue;
            const BondUserState st = StateOfLocked(npc.charKey);
            const BondLiveState lv = LiveStateOfLocked(npc.charKey);
            if (!IsNpcAllowedToDisplay(npc.charKey, st, lv, spoilerMode)) continue;
            if (!IsCheatOnlyVisible(npc, st, lv, showCheatOnly)) continue;
            ++count;
        }
        return count;
    }

    int VisibleComradeCount(bool spoilerMode, bool showCheatOnly)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        int count = 0;
        for (const BondNpc& npc : g_npcs)
        {
            if (!npc.IsComradeOrGreymaneAlly()) continue;
            const BondUserState st = StateOfLocked(npc.charKey);
            const BondLiveState lv = LiveStateOfLocked(npc.charKey);
            if (!IsNpcAllowedToDisplay(npc.charKey, st, lv, spoilerMode)) continue;
            if (!IsCheatOnlyVisible(npc, st, lv, showCheatOnly)) continue;
            ++count;
        }
        return count;
    }

    int VisibleShopkeeperCount(bool spoilerMode, bool showCheatOnly)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        int count = 0;
        for (const BondNpc& npc : g_npcs)
        {
            if (!npc.IsShopkeeper()) continue;
            const BondUserState st = StateOfLocked(npc.charKey);
            const BondLiveState lv = LiveStateOfLocked(npc.charKey);
            if (!IsNpcAllowedToDisplay(npc.charKey, st, lv, spoilerMode)) continue;
            if (!IsCheatOnlyVisible(npc, st, lv, showCheatOnly)) continue;
            ++count;
        }
        return count;
    }

    int VisibleMarriageableCount(bool spoilerMode, bool showCheatOnly)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        int count = 0;
        for (const BondNpc& npc : g_npcs)
        {
            if (npc.marriageable == 0) continue;
            const BondUserState st = StateOfLocked(npc.charKey);
            const BondLiveState lv = LiveStateOfLocked(npc.charKey);
            if (!IsNpcAllowedToDisplay(npc.charKey, st, lv, spoilerMode)) continue;
            if (!IsCheatOnlyVisible(npc, st, lv, showCheatOnly)) continue;
            ++count;
        }
        return count;
    }

    int VisibleOtherCount(bool spoilerMode, bool showCheatOnly)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        int count = 0;
        for (const BondNpc& npc : g_npcs)
        {
            if (!npc.IsOtherCategory()) continue;
            const BondUserState st = StateOfLocked(npc.charKey);
            const BondLiveState lv = LiveStateOfLocked(npc.charKey);
            if (!IsNpcAllowedToDisplay(npc.charKey, st, lv, spoilerMode)) continue;
            if (!IsCheatOnlyVisible(npc, st, lv, showCheatOnly)) continue;
            ++count;
        }
        return count;
    }

    int VisibleSynergyCount(bool spoilerMode)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        LoadCatalogLocked();
        int count = 0;
        for (const BondSynergy& syn : g_synergies)
        {
            if (IsNpcAllowedToDisplay(syn.npcA, StateOfLocked(syn.npcA), LiveStateOfLocked(syn.npcA), spoilerMode) &&
                IsNpcAllowedToDisplay(syn.npcB, StateOfLocked(syn.npcB), LiveStateOfLocked(syn.npcB), spoilerMode))
            {
                ++count;
            }
        }
        return count;
    }

    bool ParseBondLineForTest(const std::string& line, BondNpc& out)
    {
        return ParseBondLineInternal(line, out);
    }

    bool ParseRewardLineForTest(const std::string& line, BondReward& out)
    {
        return ParseRewardLineInternal(line, out);
    }
}

#include "loot/bonds_tab.h"

#include "core/checklist.h"
#include "core/mappins.h"
#include "core/text.h"
#include "gui/crimson_theme.h"
#include "gui/icons.h"
#include "hooks/dx12_hook.h"
#include "loot/bonds.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_set>
#include <vector>

namespace ml::gui
{
    namespace
    {
        struct AtlasRect
        {
            ImVec2 uv0;
            ImVec2 uv1;
        };

        // Exact normalized UVs verified in Step 1 from 0012/0.pamt DDS decode (pixel rects in comments).
        // ui/texture/cd_hud_affinity.dds (1024x1024)
        constexpr AtlasRect kUvPersonHeartLarge        { { 0.023438f, 0.166016f }, { 0.174805f, 0.315430f } }; // px (24,170)-(179,323)
        constexpr AtlasRect kUvPersonHeartSmall        { { 0.900391f, 0.603516f }, { 0.944336f, 0.642578f } }; // px (922,618)-(967,658)
        constexpr AtlasRect kUvPersonDisabledSmall     { { 0.004883f, 0.345703f }, { 0.047852f, 0.388672f } }; // px (5,354)-(49,398)
        constexpr AtlasRect kUvRelAbleBadge            { { 0.732422f, 0.282227f }, { 0.842773f, 0.402344f } }; // px (750,289)-(863,412)
        constexpr AtlasRect kUvRelDisableBadge         { { 0.732422f, 0.404297f }, { 0.842773f, 0.527344f } }; // px (750,414)-(863,540)
        constexpr AtlasRect kUvSynergyNetworkBadge     { { 0.555664f, 0.462891f }, { 0.621094f, 0.527344f } }; // px (569,474)-(636,540)
        constexpr AtlasRect kUvGiftBox                 { { 0.841797f, 0.532227f }, { 0.895508f, 0.602539f } }; // px (862,545)-(917,617)
        constexpr AtlasRect kUvAffinityBarActive       { { 0.000000f, 0.649414f }, { 0.738281f, 0.673828f } }; // px (0,665)-(756,690)
        constexpr AtlasRect kUvAffinityBarBg           { { 0.000000f, 0.690430f }, { 0.738281f, 0.714844f } }; // px (0,707)-(756,732)

        // ui/texture/cd_uitexture_management.dds (1024x1024)
        constexpr AtlasRect kUvNotableStarGold         { { 0.477539f, 0.556641f }, { 0.622070f, 0.694336f } }; // px (489,570)-(637,711)
        constexpr AtlasRect kUvNotableStarBronze       { { 0.784180f, 0.423828f }, { 0.928711f, 0.561523f } }; // px (803,434)-(951,575)
        constexpr AtlasRect kUvSkillHexTier[5] = {
            { { 0.632812f, 0.626953f }, { 0.703125f, 0.708984f } }, // tier 1: px (648,642)-(720,726)
            { { 0.718750f, 0.693359f }, { 0.789062f, 0.775391f } }, // tier 2: px (736,710)-(808,794)
            { { 0.804688f, 0.693359f }, { 0.875000f, 0.775391f } }, // tier 3: px (824,710)-(896,794)
            { { 0.890625f, 0.748047f }, { 0.960938f, 0.830078f } }, // tier 4: px (912,766)-(984,850)
            { { 0.199219f, 0.583984f }, { 0.269531f, 0.666016f } }, // tier 5: px (204,598)-(276,682)
        };
        constexpr AtlasRect kUvProfTailorClothier      { { 0.102539f, 0.617188f }, { 0.156250f, 0.667969f } }; // px (105,632)-(160,684)
        constexpr AtlasRect kUvProfGearEngineering     { { 0.295898f, 0.600586f }, { 0.344727f, 0.649414f } }; // px (303,615)-(353,665)
        constexpr AtlasRect kUvProfCutleryCookPub      { { 0.384766f, 0.604492f }, { 0.427734f, 0.654297f } }; // px (394,619)-(438,670)
        constexpr AtlasRect kUvProfHandService         { { 0.679688f, 0.547852f }, { 0.749023f, 0.580078f } }; // px (696,561)-(767,594)
        constexpr AtlasRect kUvProfAnvilForge          { { 0.018555f, 0.703125f }, { 0.066406f, 0.750977f } }; // px (19,720)-(68,769)
        constexpr AtlasRect kUvProfLogsSawmill         { { 0.104492f, 0.705078f }, { 0.155273f, 0.746094f } }; // px (107,722)-(159,764)

        // UI state (persistent across frames within session)
        static Bonds::BondFilter s_filter;
        static char              s_searchBuf[128] = "";
        static uint32_t          s_selCharKey     = 0;
        static uint32_t          s_noteLoadedKey  = 0;
        static char              s_noteBuf[1024]  = "";
        static uint64_t          s_cachedVer      = 0;
        static bool              s_cachedPtBr     = false;
        static bool              s_cacheDirty     = true;
        static bool              s_reconcileSel   = true;
        static std::vector<const Bonds::BondNpc*>     s_cachedNpcs;
        static std::vector<const Bonds::BondSynergy*> s_cachedSynergies;
        static std::vector<Bonds::BondRegionOption>   s_cachedRegions;
        static std::vector<std::pair<int, int>>       s_cachedSkillTiers;
        static std::vector<Bonds::BagItemQty>         s_frameBagInv;
        static uint32_t                               s_cachedRewardsKey = 0;
        static uint64_t                               s_cachedRewardsVer = 0;
        static std::vector<Bonds::BondReward>         s_cachedRewards;
        static std::unordered_set<uint32_t>           s_revealedGifts;

        static bool IsVerifiedMissableNpc(uint32_t charKey)
        {
            return charKey == 1001107u || // Lola
                   charKey == 1001255u || // Alderwick
                   charKey == 1000895u;   // Vera
        }

        static std::string BagItemDisplayName(uint32_t itemKey, bool ptBr)
        {
            Bonds::BondGift g;
            g.isGroup = false;
            g.key     = itemKey;
            return Bonds::GiftDisplayName(g, ptBr);
        }

        static const char* NpcQuestHint(uint32_t charKey, bool ptBr)
        {
            switch (charKey)
            {
                case 1003651u: // Uriel
                    return ptBr ? "Patch 2.07.02: aparece em Senia após concluir Missing Relic."
                                : "Patch 2.07.02: appears in Senia after completing Missing Relic.";
                case 1000195u: // Grano
                    return ptBr ? "Patch 2.07.02: aparece no Redfox Trading Post após concluir Broken Silence."
                                : "Patch 2.07.02: appears at Redfox Trading Post after completing Broken Silence.";
                case 1001107u: // Lola
                    return ptBr ? "Perdível: aumente a Confiança durante Crime Doesn't Pay antes de concluir a missão (Joalheira Rank III)."
                                : "Missable: raise Trust during Crime Doesn't Pay before finishing the quest (Rank III Jewelcrafter).";
                case 1001255u: // Alderwick
                    return ptBr ? "Perdível: missão de escolta em Vellua — o NPC parte após concluir a missão."
                                : "Missable: Vellua escort quest — NPC leaves after completing the quest.";
                case 1000895u: // Vera
                    return ptBr ? "Perdível: missão de resgate em Vellua — há relatos de que some após a entrega."
                                : "Missable: Vellua rescue quest — reportedly vanishes after turn-in.";
                case 1001779u: // Rosa
                    return ptBr ? "Ligada à missão de resgate em Vellua (Piratas Bagre)."
                                : "Linked to Vellua rescue quest (Catfish Pirates).";
                case 1003529u: // Eli
                    return ptBr ? "Ligado a Forbidden Knowledge (Instituto Delesyiano)."
                                : "Linked to Forbidden Knowledge (Delesyian Institute).";
                case 50901u: // Matthias
                    return ptBr ? "Recruta pós-jogo da DLC via Beyond the Margins."
                                : "DLC post-game recruit via Beyond the Margins.";
                case 164020u: // Varis
                    return ptBr ? "Ligado a Varis's Request (Pailune); não recrutável."
                                : "Linked to Varis's Request (Pailune); not recruitable.";
                case 401u: // Young Jian
                case 411u: // Jian
                    return ptBr ? "NPC apenas de flashback (não fica ativo no acampamento)."
                                : "Flashback-only NPC (not active in camp).";
                case 1003988u: // Roy
                    return ptBr ? "Juba Cinzenta apenas de história (não fica ativo no acampamento)."
                                : "Story-only Greymane (not active in camp).";
                default:
                    return nullptr;
            }
        }

        static const char* UnrecruitableTooltip(uint32_t charKey, bool ptBr)
        {
            if (charKey == Bonds::kVarisCharKey ||
                charKey == 401u || charKey == 411u || charKey == 1003988u)
                return ptBr ? "Não pode ser recrutado" : "Cannot be recruited";
            return ptBr ? "Visita o Festival, mas não pode ser recrutada"
                        : "Will visit the Festival, but cannot be recruited";
        }

        static const char* CheatOnlyTooltip(bool ptBr)
        {
            return ptBr
                ? "Sem knowledgeKey (ou caso de borda explícito): NPC de missão/perdível, mas elegível para o Festival 50+."
                : "No knowledgeKey (or explicit edge case): quest/missable NPC, eligible for Festival 50+.";
        }

        static int s_ceremonyFilter      = 0; // 0 = Off, 1 = All 50+, 2 = Eligible 50+, 3 = Unrecruitable 50+
        static int s_poolEligibleCount   = 0;
        static int s_poolIneligibleCount = 0;

        static bool CeremonyPoolMatchesFilter(Bonds::CeremonyPoolStatus status, int filterMode)
        {
            if (filterMode == 0) return true;
            if (filterMode == 1) return status == Bonds::CeremonyPoolStatus::EligibleInPool ||
                                        status == Bonds::CeremonyPoolStatus::IneligibleInPool;
            if (filterMode == 2) return status == Bonds::CeremonyPoolStatus::EligibleInPool;
            if (filterMode == 3) return status == Bonds::CeremonyPoolStatus::IneligibleInPool;
            return true;
        }

        static void DrawHeartGlyph(ImDrawList* dl, ImVec2 center, float r, ImU32 col)
        {
            dl->AddCircleFilled(ImVec2(center.x - r * 0.45f, center.y - r * 0.12f), r * 0.56f, col, 12);
            dl->AddCircleFilled(ImVec2(center.x + r * 0.45f, center.y - r * 0.12f), r * 0.56f, col, 12);
            dl->AddTriangleFilled(
                ImVec2(center.x - r * 0.96f, center.y + r * 0.04f),
                ImVec2(center.x + r * 0.96f, center.y + r * 0.04f),
                ImVec2(center.x, center.y + r * 1.12f),
                col);
        }

        static void WrapSameLine(float nextW, float gapX, float rowRight)
        {
            if (ImGui::GetItemRectMax().x + gapX + nextW <= rowRight)
                ImGui::SameLine(0.0f, gapX);
        }

        static bool IsPtBr()
        {
            const char* lang = Text::Language();
            return lang && _strnicmp(lang, "pt", 2) == 0;
        }

        // Context-aware lookup for English adjectives whose singular and plural
        // share the same spelling ("Employable", "Recruited", "Friendly", "Hostile")
        // while Portuguese distinguishes singular vs plural.
        static const char* TrCtx(const char* key, const char* fallback)
        {
            const char* s = Text::Get(key);
            return (s && std::strcmp(s, key) != 0) ? s : fallback;
        }

        static const char* PrimaryName(const Bonds::BondNpc& npc, bool ptBr)
        {
            if (ptBr && !npc.namePtBr.empty()) return npc.namePtBr.c_str();
            return npc.nameEn.c_str();
        }

        static const char* SecondaryName(const Bonds::BondNpc& npc, bool ptBr)
        {
            return Bonds::SecondaryNameForDisplay(npc, ptBr);
        }

        static const char* FactionLabel(const Bonds::BondNpc& npc, bool ptBr)
        {
            if (ptBr && !npc.factionPtBr.empty()) return npc.factionPtBr.c_str();
            return npc.factionEn.c_str();
        }

        static const char* RegionLabel(const Bonds::BondNpc& npc,
                                       const Bonds::BondUserState& st,
                                       const Bonds::BondLiveState& live,
                                       bool ptBr, bool spoilerMode)
        {
            if (npc.regionEn.empty()) return "";
            if (Bonds::ShouldMaskLocation(npc, st, live, spoilerMode))
                return TR("Unknown Location");
            if (ptBr && !npc.regionPtBr.empty()) return npc.regionPtBr.c_str();
            return npc.regionEn.c_str();
        }

        static const char* RegionOptionDisplay(const std::string& regEn, bool ptBr)
        {
            for (const auto& r : s_cachedRegions)
            {
                if (r.regionEn == regEn)
                    return (ptBr && !r.regionPtBr.empty()) ? r.regionPtBr.c_str() : r.regionEn.c_str();
            }
            return regEn.c_str();
        }

        static const char* RomanTier(int tier)
        {
            return Bonds::RomanTier(tier);
        }

        static const char* DisciplineDisplay(const std::string& discEn, bool ptBr)
        {
            if (!ptBr) return discEn.c_str();
            for (const auto& s : Bonds::Skills())
            {
                if (s.disciplineEn == discEn && !s.disciplinePtBr.empty())
                    return s.disciplinePtBr.c_str();
            }
            return discEn.c_str();
        }

        static const AtlasRect* ProfessionRectForDiscipline(const std::string& discEn)
        {
            if (discEn == "Smithing" || discEn == "Smelting" || discEn == "Mining")
                return &kUvProfAnvilForge;
            if (discEn == "Logging" || discEn == "Construction" || discEn == "Farming" || discEn == "Handling")
                return &kUvProfLogsSawmill;
            if (discEn == "Cooking" || discEn == "Fishing")
                return &kUvProfCutleryCookPub;
            if (discEn == "Service" || discEn == "Banking")
                return &kUvProfHandService;
            if (discEn == "Weaving" || discEn == "Crafting" || discEn == "Painting" || discEn == "Jewelcrafting")
                return &kUvProfTailorClothier;
            if (discEn == "Engineering" || discEn == "Exploration" || discEn == "Escort")
                return &kUvProfGearEngineering;
            return nullptr;
        }

        // Crisp interlocked gold wedding rings drawn via ImDrawList.
        // Double-gold + crimson heart accent when `isWitch == true` (marriageable == 2).
        static void DrawMarriageRings(ImDrawList* dl, ImVec2 center, float r, bool isWitch, float scale)
        {
            const float dx = r * 0.62f;
            const float thick = std::max(1.4f, 1.85f * scale);
            const ImU32 goldBright = IM_COL32(236, 202, 122, 255);
            const ImU32 goldDeep   = IM_COL32(188, 146, 72, 235);

            if (isWitch)
            {
                dl->AddCircle(ImVec2(center.x - dx, center.y), r + 1.2f * scale, goldDeep, 20, thick * 0.65f);
                dl->AddCircle(ImVec2(center.x + dx, center.y), r + 1.2f * scale, goldDeep, 20, thick * 0.65f);
            }
            dl->AddCircle(ImVec2(center.x - dx, center.y), r, goldBright, 20, thick);
            dl->AddCircle(ImVec2(center.x + dx, center.y), r, goldBright, 20, thick);
            // Tiny glint on top-left of rings
            dl->AddCircleFilled(ImVec2(center.x - dx - r * 0.42f, center.y - r * 0.52f),
                                std::max(1.0f, 1.3f * scale), IM_COL32(255, 246, 214, 240));
            if (isWitch)
            {
                // Subtle crimson heart accent centered above the interlock
                const float hr = std::max(2.0f, r * 0.42f);
                DrawHeartGlyph(dl, ImVec2(center.x, center.y - r * 0.85f), hr, IM_COL32(226, 78, 96, 250));
            }
        }

        static void DrawAtlasSprite(ImDrawList* dl, ImTextureID tex, const AtlasRect& rect,
                                    ImVec2 p0, ImVec2 p1, ImU32 tint = IM_COL32(255, 255, 255, 255))
        {
            if (tex)
                dl->AddImage(tex, p0, p1, rect.uv0, rect.uv1, tint);
        }

        // Draws a 44x44 or 56x56 obsidian/gold medallion with Grey-0 portrait or role emblem.
        static void DrawNpcMedallion(ImDrawList* dl, const Bonds::BondNpc& npc, const Bonds::BondUserState& st,
                                     ImVec2 p0, float size, ImTextureID affTex, ImTextureID mgmtTex, float scale)
        {
            const ImVec2 p1(p0.x + size, p0.y + size);
            const ImVec2 center(p0.x + size * 0.5f, p0.y + size * 0.5f);
            const float rounding = 5.0f * scale;

            // Recessed obsidian plate (inset strictly under opaque thumb_frame_gold rails: 7/20 of dstCorner)
            const float thumbDstCorner = std::min(10.0f * scale, size * 0.30f);
            const float plateIn = thumbDstCorner * (7.0f / 20.0f);
            dl->AddRectFilled(ImVec2(p0.x + plateIn, p0.y + plateIn),
                              ImVec2(p1.x - plateIn, p1.y - plateIn),
                              IM_COL32(15, 17, 22, 245), std::max(0.0f, rounding - plateIn));

            const ImTextureID thumbFrame = hooks::GetThumbFrameGoldTex();
            const uint32_t portKey = npc.PortraitIconKey();
            const ImTextureID portTex = portKey ? IconsGet(portKey) : 0;

            if (portTex)
            {
                const float pad = 3.0f * scale;
                dl->AddImage(portTex, ImVec2(p0.x + pad, p0.y + pad), ImVec2(p1.x - pad, p1.y - pad));
            }
            else if (npc.IsNotable() && mgmtTex)
            {
                const float pad = size * 0.16f;
                const AtlasRect& star = npc.IsHybrid() ? kUvNotableStarGold :
                                        (npc.durationS == 0 ? kUvNotableStarGold : kUvNotableStarBronze);
                DrawAtlasSprite(dl, mgmtTex, star,
                                ImVec2(p0.x + pad, p0.y + pad), ImVec2(p1.x - pad, p1.y - pad));
            }
            else if (npc.IsWorker() && mgmtTex)
            {
                const AtlasRect* prof = nullptr;
                if (!npc.skillKeys.empty())
                {
                    if (const auto* sk = Bonds::FindSkill(npc.skillKeys[0]))
                        prof = ProfessionRectForDiscipline(sk->disciplineEn);
                }
                const float pad = size * 0.20f;
                if (prof)
                {
                    DrawAtlasSprite(dl, mgmtTex, *prof,
                                    ImVec2(p0.x + pad, p0.y + pad), ImVec2(p1.x - pad, p1.y - pad),
                                    IM_COL32(232, 212, 168, 240));
                }
                else if (affTex)
                {
                    DrawAtlasSprite(dl, affTex, kUvPersonHeartLarge,
                                    ImVec2(p0.x + pad, p0.y + pad), ImVec2(p1.x - pad, p1.y - pad),
                                    IM_COL32(218, 200, 164, 225));
                }
            }
            else if (affTex)
            {
                const float pad = size * 0.19f;
                const AtlasRect& r = (npc.marriageable > 0) ? kUvPersonHeartLarge : kUvPersonDisabledSmall;
                DrawAtlasSprite(dl, affTex, r,
                                ImVec2(p0.x + pad, p0.y + pad), ImVec2(p1.x - pad, p1.y - pad),
                                IM_COL32(204, 192, 168, 220));
            }
            else
            {
                // Vector fallback monogram
                const char* nm = npc.nameEn.c_str();
                char init[2] = { nm[0] ? nm[0] : '?', '\0' };
                const ImVec2 ts = ImGui::CalcTextSize(init);
                dl->AddText(ImVec2(center.x - ts.x * 0.5f, center.y - ts.y * 0.5f),
                            IM_COL32(216, 185, 121, 220), init);
            }

            // Gold border frame
            if (thumbFrame)
            {
                ml::ui::Widgets::DrawImage9Slice(dl, thumbFrame, p0, p1, ImVec2(128.0f, 128.0f), 20.0f,
                                                 npc.IsNotable() ? IM_COL32(240, 206, 134, 240)
                                                                 : IM_COL32(196, 173, 132, 210),
                                                 std::min(10.0f * scale, size * 0.30f));
            }
            else
            {
                const ImU32 border = npc.IsNotable() ? IM_COL32(216, 185, 121, 210) : IM_COL32(146, 130, 98, 170);
                dl->AddRect(p0, p1, border, rounding, 0, std::max(1.0f, 1.25f * scale));
            }

            // Recruited/Completed tick badge (bottom-right)
            if (st.status >= Bonds::kStatusRecruited)
            {
                const float r = std::max(5.5f, 6.5f * scale);
                const ImVec2 bc(p1.x - r * 0.45f, p1.y - r * 0.45f);
                const ImU32 bgCol = (st.status == Bonds::kStatusCompleted)
                    ? IM_COL32(204, 162, 68, 255)
                    : IM_COL32(46, 152, 82, 255);
                dl->AddCircleFilled(bc, r, bgCol, 20);
                dl->AddCircle(bc, r, IM_COL32(12, 14, 18, 220), 20, std::max(1.0f, 1.1f * scale));
                dl->AddLine(ImVec2(bc.x - r * 0.42f, bc.y + r * 0.04f),
                            ImVec2(bc.x - r * 0.10f, bc.y + r * 0.36f),
                            IM_COL32(250, 248, 240, 255), std::max(1.4f, 1.8f * scale));
                dl->AddLine(ImVec2(bc.x - r * 0.10f, bc.y + r * 0.36f),
                            ImVec2(bc.x + r * 0.44f, bc.y - r * 0.32f),
                            IM_COL32(250, 248, 240, 255), std::max(1.4f, 1.8f * scale));
            }

            // Favorite marker (top-right subtle gold diamond)
            if ((st.flags & Bonds::kFlagFavorite) != 0)
            {
                const float dr = std::max(3.5f, 4.2f * scale);
                const ImVec2 fc(p1.x - dr * 0.55f, p0.y + dr * 0.55f);
                dl->AddQuadFilled(ImVec2(fc.x, fc.y - dr), ImVec2(fc.x + dr, fc.y),
                                  ImVec2(fc.x, fc.y + dr), ImVec2(fc.x - dr, fc.y),
                                  IM_COL32(242, 206, 114, 255));
            }
        }

        static void DrawInlinePill(ImDrawList* dl, ImVec2 pos, const char* text,
                                   ImU32 bgCol, ImU32 borderCol, ImU32 textCol, float scale, float& outWidth)
        {
            const ImVec2 ts = ImGui::CalcTextSize(text);
            const float padX = 6.0f * scale;
            const float padY = 2.0f * scale;
            const ImVec2 p1(pos.x + ts.x + padX * 2.0f, pos.y + ts.y + padY * 2.0f);
            dl->AddRectFilled(pos, p1, bgCol, 3.0f * scale);
            dl->AddRect(pos, p1, borderCol, 3.0f * scale, 0, 1.0f);
            dl->AddText(ImVec2(pos.x + padX, pos.y + padY), textCol, text);
            outWidth = p1.x - pos.x;
        }

        static void SyncNoteBuffer(uint32_t charKey)
        {
            if (s_noteLoadedKey == charKey) return;
            s_noteLoadedKey = charKey;
            const auto st = Bonds::StateOf(charKey);
            std::snprintf(s_noteBuf, sizeof s_noteBuf, "%s", st.note.c_str());
        }

        static void SelectNpc(uint32_t charKey)
        {
            if (s_selCharKey == charKey) return;
            s_selCharKey = charKey;
            SyncNoteBuffer(charKey);
        }

        static void RefreshCacheIfNeeded(bool ptBr, bool spoilerMode)
        {
            const uint64_t ver = Bonds::Version();
            if (!s_cacheDirty && s_cachedVer == ver && s_cachedPtBr == ptBr && s_filter.spoilerMode == spoilerMode) return;
            const bool spoilerChanged = (s_filter.spoilerMode != spoilerMode);
            s_cachedVer  = ver;
            s_cachedPtBr = ptBr;
            s_cacheDirty = false;
            s_filter.ptBr = ptBr;
            s_filter.spoilerMode = spoilerMode;
            if (spoilerChanged)
            {
                s_reconcileSel = true;
                if (spoilerMode) s_revealedGifts.clear();
            }
            s_cachedRegions = Bonds::RegionOptions(spoilerMode, s_filter.showCheatOnly, s_filter.onlyCheatOnly);
            if (!s_filter.regionEn.empty())
            {
                bool foundReg = false;
                for (const auto& r : s_cachedRegions)
                {
                    if (r.regionEn == s_filter.regionEn) { foundReg = true; break; }
                }
                if (!foundReg) s_filter.regionEn.clear();
            }
            if (s_filter.subTab == Bonds::BondSubTab::Synergies)
            {
                s_cachedSynergies = Bonds::QuerySynergies(s_filter);
                s_cachedNpcs.clear();
                s_cachedSkillTiers.clear();
                s_poolEligibleCount   = 0;
                s_poolIneligibleCount = 0;
            }
            else
            {
                s_cachedSkillTiers = Bonds::AvailableSkillTiers(s_filter);
                if (s_filter.skillTierFilter != 0)
                {
                    bool foundTier = false;
                    for (const auto& kv : s_cachedSkillTiers)
                    {
                        if (kv.first == s_filter.skillTierFilter) { foundTier = true; break; }
                    }
                    if (!foundTier) s_filter.skillTierFilter = 0;
                }
                s_cachedNpcs = Bonds::QueryNpcs(s_filter);
                s_cachedSynergies.clear();
                s_poolEligibleCount   = 0;
                s_poolIneligibleCount = 0;
                for (const auto* npc : s_cachedNpcs)
                {
                    if (!npc) continue;
                    const Bonds::CeremonyPoolStatus ps =
                        Bonds::EvaluateCeremonyPool(*npc, Bonds::StateOf(npc->charKey), Bonds::LiveStateOf(npc->charKey));
                    if (ps == Bonds::CeremonyPoolStatus::EligibleInPool)        ++s_poolEligibleCount;
                    else if (ps == Bonds::CeremonyPoolStatus::IneligibleInPool) ++s_poolIneligibleCount;
                }
                if (s_ceremonyFilter != 0)
                {
                    s_cachedNpcs.erase(
                        std::remove_if(s_cachedNpcs.begin(), s_cachedNpcs.end(),
                                       [](const Bonds::BondNpc* npc) {
                                           if (!npc) return true;
                                           const Bonds::CeremonyPoolStatus ps =
                                               Bonds::EvaluateCeremonyPool(*npc, Bonds::StateOf(npc->charKey), Bonds::LiveStateOf(npc->charKey));
                                           return !CeremonyPoolMatchesFilter(ps, s_ceremonyFilter);
                                       }),
                        s_cachedNpcs.end());
                }
            }
        }

        static bool IsSelectionInCurrentList()
        {
            if (s_selCharKey == 0) return false;
            if (s_filter.subTab == Bonds::BondSubTab::Synergies)
            {
                for (const auto* syn : s_cachedSynergies)
                {
                    if (syn && (syn->npcA == s_selCharKey || syn->npcB == s_selCharKey))
                        return true;
                }
                return false;
            }
            for (const auto* npc : s_cachedNpcs)
            {
                if (npc && npc->charKey == s_selCharKey)
                    return true;
            }
            return false;
        }

        // Catalog-aligned search bar reusing the exact Armas/Armaduras helper:
        // DrawObsidianSearchBar + ChannelsSplit(2) + zero rounding + crisp vector X clear button.
        static bool DrawCatalogSearchBar(const char* id, const char* clearId, const char* hint,
                                         char* buf, size_t bufSize, float width, float scale)
        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float ctrlFontSz = ImGui::GetFontSize();
            const float ctrlH = 28.0f * scale;
            const bool hasText = (buf && buf[0] != '\0');
            const float clearBtnW = hasText ? 24.0f * scale : 0.0f;
            const float inputW = std::max(80.0f * scale, width - clearBtnW);
            const float padY = std::max(2.0f * scale, (ctrlH - ctrlFontSz) * 0.5f);

            dl->ChannelsSplit(2);
            dl->ChannelsSetCurrent(1);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(28.0f * scale, padY));
            ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_FrameBgActive, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(234, 227, 210, 255));         // #EAE3D2
            ImGui::PushStyleColor(ImGuiCol_TextDisabled, IM_COL32(136, 140, 150, 255)); // #888C96
            ImGui::SetNextItemWidth(inputW);
            bool edited = ImGui::InputTextWithHint(id, hint, buf, bufSize);
            const bool searchFocused = ImGui::IsItemActive() || ImGui::IsItemFocused();
            const ImVec2 sbMin = ImGui::GetItemRectMin();
            const ImVec2 sbMax(sbMin.x + width, sbMin.y + ctrlH);
            ImGui::PopStyleColor(6);
            ImGui::PopStyleVar(3);

            if (hasText)
            {
                ImGui::SameLine(0.0f, 0.0f);
                if (ImGui::InvisibleButton(clearId, ImVec2(clearBtnW, ctrlH)))
                {
                    buf[0] = '\0';
                    edited = true;
                }
                const bool clrHov = ImGui::IsItemHovered();
                const ImVec2 cMin = ImGui::GetItemRectMin();
                const ImVec2 cMax = ImGui::GetItemRectMax();
                const float cx = std::floor((cMin.x + cMax.x) * 0.5f) + 0.5f;
                const float cy = std::floor((cMin.y + cMax.y) * 0.5f) + 0.5f;
                const float halfX = 3.5f * scale;
                const ImU32 clrCol = clrHov ? IM_COL32(223, 196, 140, 255) : IM_COL32(142, 138, 130, 225);
                const float xThick = std::max(1.2f, 1.4f * scale);
                dl->AddLine(ImVec2(cx - halfX, cy - halfX), ImVec2(cx + halfX, cy + halfX), clrCol, xThick);
                dl->AddLine(ImVec2(cx - halfX, cy + halfX), ImVec2(cx + halfX, cy - halfX), clrCol, xThick);
            }

            dl->ChannelsSetCurrent(0);
            ml::ui::Widgets::DrawObsidianSearchBar(dl, sbMin, sbMax, searchFocused, scale);
            dl->ChannelsMerge();
            return edited;
        }

        static const char* FindLabelEnd(const char* s)
        {
            const char* hash = s ? std::strstr(s, "##") : nullptr;
            return hash ? hash : (s ? s + std::strlen(s) : s);
        }

        // Catalog-aligned gold action button / sub-tab reusing DrawObsidianGoldActionButton.
        // Active = metallic antique-gold gradient + dark #14110C text.
        // Inactive = DrawObsidianDoubleFrame + warm ivory/grey text.
        static bool DrawCatalogActionButton(const char* labelWithId, bool isActiveGold,
                                            float scale, float padX = 11.0f, float heightPx = 26.0f,
                                            float minWidthPx = 0.0f)
        {
            const char* labelEnd = FindLabelEnd(labelWithId);
            ImFont* font = ImGui::GetFont();
            const float fontSz = ImGui::GetFontSize();
            const ImVec2 ts = font->CalcTextSizeA(fontSz, FLT_MAX, 0.0f, labelWithId, labelEnd);
            const float btnW = std::max(minWidthPx * scale, ts.x + padX * 2.0f * scale);
            const float btnH = std::max(ts.y + 6.0f * scale, heightPx * scale);

            const bool clicked = ImGui::InvisibleButton(labelWithId, ImVec2(btnW, btnH));
            const bool hovered = ImGui::IsItemHovered();
            const ImVec2 p0 = ImGui::GetItemRectMin();
            const ImVec2 p1 = ImGui::GetItemRectMax();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ml::ui::Widgets::DrawObsidianGoldActionButton(dl, p0, p1, isActiveGold, hovered, scale);

            const ImU32 txtCol = isActiveGold ? IM_COL32(20, 17, 12, 255)
                                              : (hovered ? IM_COL32(234, 227, 210, 255) : IM_COL32(198, 190, 174, 255));
            dl->AddText(font, fontSz,
                        ImVec2(p0.x + (btnW - ts.x) * 0.5f, p0.y + (btnH - ts.y) * 0.5f),
                        txtCol, labelWithId, labelEnd);
            return clicked;
        }

        // Catalog-aligned obsidian double-frame toggle chip reusing DrawObsidianDoubleFrame.
        // Preserves semantic accent indication via a subtle inner wash + 2px left accent bar + rim tint.
        static bool DrawCatalogToggleChip(const char* labelWithId, bool active, ImU32 accentCol,
                                          float scale, float padX = 9.0f, float heightPx = 24.0f,
                                          bool dangerHover = false)
        {
            const char* labelEnd = FindLabelEnd(labelWithId);
            ImFont* font = ImGui::GetFont();
            const float fontSz = ImGui::GetFontSize();
            const ImVec2 ts = font->CalcTextSizeA(fontSz, FLT_MAX, 0.0f, labelWithId, labelEnd);
            const float btnW = ts.x + padX * 2.0f * scale + (active ? 3.0f * scale : 0.0f);
            const float btnH = std::max(ts.y + 6.0f * scale, heightPx * scale);

            const bool clicked = ImGui::InvisibleButton(labelWithId, ImVec2(btnW, btnH));
            const bool hovered = ImGui::IsItemHovered();
            const ImVec2 p0 = ImGui::GetItemRectMin();
            const ImVec2 p1 = ImGui::GetItemRectMax();
            ImDrawList* dl = ImGui::GetWindowDrawList();

            ml::ui::Widgets::DrawObsidianDoubleFrame(dl, p0, p1, active || hovered, scale);

            if (accentCol != 0 && (active || (dangerHover && hovered)))
            {
                const ImVec4 ac = ImGui::ColorConvertU32ToFloat4(accentCol);
                const ImU32 wash = ImGui::ColorConvertFloat4ToU32(ImVec4(ac.x, ac.y, ac.z, active ? 0.16f : 0.14f));
                const ImU32 rim  = ImGui::ColorConvertFloat4ToU32(ImVec4(ac.x, ac.y, ac.z, active ? 0.90f : 0.80f));
                const float inset = std::max(1.0f, 1.0f * scale);
                dl->AddRectFilled(ImVec2(p0.x + inset, p0.y + inset), ImVec2(p1.x - inset, p1.y - inset), wash, 0.0f);
                dl->AddRect(ImVec2(std::floor(p0.x) + 0.5f, std::floor(p0.y) + 0.5f),
                            ImVec2(std::floor(p1.x) - 0.5f, std::floor(p1.y) - 0.5f),
                            rim, 0.0f, 0, std::max(1.0f, 1.0f * scale));
                if (active)
                {
                    const ImU32 barCol = ImGui::ColorConvertFloat4ToU32(ImVec4(ac.x, ac.y, ac.z, 0.95f));
                    dl->AddRectFilled(ImVec2(p0.x + inset, p0.y + inset),
                                      ImVec2(p0.x + inset + 2.2f * scale, p1.y - inset), barCol);
                }
            }

            const float textX = p0.x + padX * scale + (active ? 2.5f * scale : 0.0f);
            const ImU32 txtCol = active
                ? IM_COL32(246, 232, 194, 255)
                : (hovered ? (dangerHover ? IM_COL32(244, 152, 152, 255) : IM_COL32(223, 196, 140, 255))
                           : (dangerHover ? IM_COL32(224, 142, 142, 240) : IM_COL32(216, 200, 168, 240)));
            dl->AddText(font, fontSz, ImVec2(textX, p0.y + (btnH - ts.y) * 0.5f), txtCol, labelWithId, labelEnd);
            return clicked;
        }

        // Measure the exact button width used by DrawCatalogActionButton / DrawCatalogToggleChip
        static float MeasureCatalogButtonW(const char* labelWithId, float scale, float padX = 11.0f)
        {
            const char* labelEnd = FindLabelEnd(labelWithId);
            ImFont* font = ImGui::GetFont();
            const float fontSz = ImGui::GetFontSize();
            return font->CalcTextSizeA(fontSz, FLT_MAX, 0.0f, labelWithId, labelEnd).x + padX * 2.0f * scale;
        }

        static void DrawMarriageFilterChip(bool& active, float scale)
        {
            const char* label = TR("Marriageable");
            ImFont* font = ImGui::GetFont();
            const float fontSz = ImGui::GetFontSize();
            const ImVec2 ts = font->CalcTextSizeA(fontSz, FLT_MAX, 0.0f, label);
            const float padX = 9.0f * scale;
            const float ringSlotW = 18.0f * scale;
            const float btnW = padX * 2.0f + ringSlotW + ts.x + (active ? 2.0f * scale : 0.0f);
            const float btnH = std::max(ts.y + 6.0f * scale, 24.0f * scale);

            ImGui::PushID("##bond_mar_chip");
            const bool clicked = ImGui::InvisibleButton("##btn", ImVec2(btnW, btnH));
            const bool hovered = ImGui::IsItemHovered();
            const ImVec2 p0 = ImGui::GetItemRectMin();
            const ImVec2 p1 = ImGui::GetItemRectMax();
            if (clicked) active = !active;

            ImDrawList* dl = ImGui::GetWindowDrawList();
            ml::ui::Widgets::DrawObsidianDoubleFrame(dl, p0, p1, active || hovered, scale);
            if (active)
            {
                const float inset = std::max(1.0f, 1.0f * scale);
                dl->AddRectFilled(ImVec2(p0.x + inset, p0.y + inset), ImVec2(p1.x - inset, p1.y - inset),
                                  IM_COL32(226, 192, 114, 38), 0.0f);
                dl->AddRectFilled(ImVec2(p0.x + inset, p0.y + inset),
                                  ImVec2(p0.x + inset + 2.2f * scale, p1.y - inset),
                                  IM_COL32(226, 192, 114, 240));
            }

            const float cy = (p0.y + p1.y) * 0.5f;
            const float xOff = active ? 2.0f * scale : 0.0f;
            DrawMarriageRings(dl, ImVec2(p0.x + padX + xOff + 6.5f * scale, cy), 4.0f * scale, false, scale);
            dl->AddText(font, fontSz, ImVec2(p0.x + padX + xOff + ringSlotW, p0.y + (btnH - ts.y) * 0.5f),
                        active ? IM_COL32(246, 224, 166, 255)
                               : (hovered ? IM_COL32(223, 196, 140, 255) : IM_COL32(216, 200, 168, 240)),
                        label);
            if (hovered)
                ImGui::SetTooltip("%s", TR("Shows marriageable NPCs (Affinity 100 or unique romance arc). Note: employing a marriageable worker blocks marriage until you release them."));
            ImGui::PopID();
        }

        static void DrawLiveMicroTag(ImDrawList* dl, ImVec2 pos, const char* label,
                                     ImU32 dotCol, float scale, float& outWidth, float pulse = -1.0f,
                                     bool useHeart = false)
        {
            const ImVec2 ts = ImGui::CalcTextSize(label);
            const float padX = 5.5f * scale;
            const float padY = 2.0f * scale;
            const float dotR = std::max(2.2f, 2.5f * scale);
            const float iconSpan = useHeart ? std::max(7.2f, 8.2f * scale) : (dotR * 2.0f);
            const float dotGap = 4.0f * scale;
            const float w = padX * 2.0f + iconSpan + dotGap + ts.x;
            const float h = ts.y + padY * 2.0f;
            const ImVec2 p1(pos.x + w, pos.y + h);
            const bool pulsing = pulse >= 0.0f; // emerald "live" breathing state
            const ImU32 bgCol = pulsing ? IM_COL32(18, 34, 26, 238)
                              : useHeart ? IM_COL32(36, 20, 26, 236)
                                         : IM_COL32(28, 25, 19, 232);
            const ImU32 bdCol = pulsing ? IM_COL32(86, 200, 134, static_cast<int>(105.0f + 95.0f * pulse))
                              : useHeart ? IM_COL32(212, 108, 128, 195)
                                         : IM_COL32(184, 152, 92, 185);
            dl->AddRectFilled(pos, p1, bgCol, 3.0f * scale);
            dl->AddRect(pos, p1, bdCol, 3.0f * scale, 0, 1.0f);
            if (useHeart)
            {
                const ImVec2 hc(pos.x + padX + iconSpan * 0.5f, pos.y + h * 0.5f - 0.3f * scale);
                DrawHeartGlyph(dl, hc, iconSpan * 0.44f, dotCol);
            }
            else
            {
                if (pulsing)
                {
                    const ImVec2 dc(pos.x + padX + dotR, pos.y + h * 0.5f);
                    dl->AddCircleFilled(dc, dotR * (1.7f + 1.1f * pulse), IM_COL32(70, 214, 132, static_cast<int>(26.0f + 64.0f * pulse)), 20);
                    dotCol = (dotCol & 0x00FFFFFFu) | (static_cast<ImU32>(175.0f + 80.0f * pulse) << 24);
                }
                dl->AddCircleFilled(ImVec2(pos.x + padX + dotR, pos.y + h * 0.5f), dotR, dotCol);
            }
            dl->AddText(ImVec2(pos.x + padX + iconSpan + dotGap, pos.y + padY),
                        useHeart ? IM_COL32(248, 214, 222, 250) : IM_COL32(236, 214, 158, 248), label);
            outWidth = w;
        }

        static void DrawLiveProgressBar(ImDrawList* dl, float availW, float scale,
                                        ImTextureID affTex, ImFont* smallFont,
                                        const char* title, const char* liveBadge,
                                        int16_t score, int16_t maxScore, bool isAffinity = false)
        {
            const int16_t safeMax = maxScore > 0 ? maxScore : 100;
            const bool isNeg = (score < 0);
            const float frac = std::clamp(std::fabs(static_cast<float>(score)) / static_cast<float>(safeMax), 0.0f, 1.0f);

            if (smallFont) ImGui::PushFont(smallFont);
            const ImVec2 lp0 = ImGui::GetCursorScreenPos();
            float titleStartX = lp0.x;
            if (isAffinity)
            {
                const float hr = std::max(3.6f, 4.2f * scale);
                DrawHeartGlyph(dl, ImVec2(lp0.x + hr + 1.0f * scale, lp0.y + ImGui::GetTextLineHeight() * 0.48f),
                               hr, IM_COL32(226, 92, 114, 255));
                titleStartX += hr * 2.0f + 6.0f * scale;
            }
            const ImVec2 titleSz = ImGui::CalcTextSize(title);
            dl->AddText(ImVec2(titleStartX, lp0.y), IM_COL32(226, 218, 200, 245), title);

            float badgeW = 0.0f;
            if (liveBadge && liveBadge[0])
            {
                DrawLiveMicroTag(dl, ImVec2(titleStartX + titleSz.x + 6.0f * scale, lp0.y - 1.5f * scale),
                                 liveBadge,
                                 isNeg ? IM_COL32(214, 96, 98, 255)
                                       : (isAffinity ? IM_COL32(226, 92, 114, 255) : IM_COL32(138, 198, 146, 255)),
                                 scale, badgeW, -1.0f, isAffinity);
            }

            char valBuf[32];
            std::snprintf(valBuf, sizeof valBuf, "%d/%d", static_cast<int>(score), static_cast<int>(safeMax));
            const ImVec2 valSz = ImGui::CalcTextSize(valBuf);
            const ImU32 valCol = isNeg ? IM_COL32(232, 132, 134, 250) : IM_COL32(240, 214, 148, 252);
            dl->AddText(ImVec2(lp0.x + availW - valSz.x - 2.0f * scale, lp0.y), valCol, valBuf);
            ImGui::Dummy(ImVec2(availW, std::max(titleSz.y, titleSz.y + 3.0f * scale) + 2.0f * scale));
            if (smallFont) ImGui::PopFont();

            const float barW = std::max(80.0f * scale, availW - 2.0f * scale);
            const float barH = 9.0f * scale;
            const ImVec2 bp0 = ImGui::GetCursorScreenPos();
            const ImVec2 bp1(bp0.x + barW, bp0.y + barH);

            if (affTex && !isNeg)
            {
                DrawAtlasSprite(dl, affTex, kUvAffinityBarBg, bp0, bp1);
                if (frac > 0.0f)
                {
                    const float uEnd = kUvAffinityBarActive.uv0.x +
                                       (kUvAffinityBarActive.uv1.x - kUvAffinityBarActive.uv0.x) * frac;
                    dl->AddImage(affTex, bp0, ImVec2(bp0.x + barW * frac, bp1.y),
                                 kUvAffinityBarActive.uv0, ImVec2(uEnd, kUvAffinityBarActive.uv1.y));
                }
            }
            else
            {
                dl->AddRectFilled(bp0, bp1, IM_COL32(22, 20, 18, 240), 2.5f * scale);
                if (frac > 0.0f)
                {
                    const ImU32 fillCol = isNeg ? IM_COL32(178, 72, 76, 238) : IM_COL32(214, 178, 102, 242);
                    dl->AddRectFilled(bp0, ImVec2(bp0.x + barW * frac, bp1.y), fillCol, 2.5f * scale);
                }
            }
            dl->AddRect(bp0, bp1, IM_COL32(156, 134, 90, 165), 2.5f * scale, 0, 1.0f);
            ImGui::Dummy(ImVec2(availW, barH + 3.0f * scale));
        }

        static void DrawDetailDrawer(const Bonds::BondNpc& npc, bool ptBr, bool spoilerMode, float scale,
                                     ImFont* headFont, ImFont* smallFont,
                                     ImTextureID affTex, ImTextureID mgmtTex)
        {
            SyncNoteBuffer(npc.charKey);
            const Bonds::BondUserState st   = Bonds::StateOf(npc.charKey);
            const Bonds::BondLiveState live = Bonds::LiveStateOf(npc.charKey);
            const uint8_t effStatus = Bonds::EffectiveStatus(st, live);
            const uint8_t effRel    = Bonds::EffectiveRelState(st, live);
            Bonds::BondUserState medSt = st;
            medSt.status = effStatus;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float availW = ImGui::GetContentRegionAvail().x;

            // --- Header block ---
            const float medSize = 56.0f * scale;
            const ImVec2 headerStart = ImGui::GetCursorScreenPos();
            DrawNpcMedallion(dl, npc, medSt, headerStart, medSize, affTex, mgmtTex, scale);

            float pillsBottomY = headerStart.y;
            ImGui::SetCursorScreenPos(ImVec2(headerStart.x + medSize + 10.0f * scale, headerStart.y));
            ImGui::BeginGroup();
            {
                const char* pName = PrimaryName(npc, ptBr);
                if (headFont) ImGui::PushFont(headFont);
                ImGui::TextColored(ml::ui::Tokens::kIvoryText, "%s", pName);
                if (headFont) ImGui::PopFont();

                if (npc.marriageable > 0)
                {
                    ImGui::SameLine(0.0f, 8.0f * scale);
                    const ImVec2 rp = ImGui::GetCursorScreenPos();
                    const float lineH = ImGui::GetTextLineHeight();
                    DrawMarriageRings(dl, ImVec2(rp.x + 8.0f * scale, rp.y + lineH * 0.52f),
                                      4.6f * scale, npc.marriageable == 2, scale);
                    ImGui::Dummy(ImVec2(20.0f * scale, lineH));
                }

                const char* sName = SecondaryName(npc, ptBr);
                if (sName[0])
                {
                    if (smallFont) ImGui::PushFont(smallFont);
                    ImGui::TextColored(ml::ui::Tokens::kMutedText, "%s", sName);
                    if (smallFont) ImGui::PopFont();
                }

                // Faction + role badges
                if (smallFont) ImGui::PushFont(smallFont);
                const ImVec2 pillsStart = ImGui::GetCursorScreenPos();
                ImVec2 pillPos(pillsStart.x, pillsStart.y + 2.0f * scale);
                const float maxX = headerStart.x + availW - 4.0f * scale;
                const float pillH = ImGui::GetTextLineHeight() + 5.0f * scale;
                bool anyPill = false;
                auto emitPill = [&](const char* txt, ImU32 bg, ImU32 bd, ImU32 fg, const char* tooltip = nullptr) {
                    const float estW = ImGui::CalcTextSize(txt).x + 14.0f * scale;
                    if (pillPos.x + estW > maxX && pillPos.x > headerStart.x + medSize + 12.0f * scale)
                    {
                        pillPos.x = headerStart.x + medSize + 10.0f * scale;
                        pillPos.y += pillH + 3.0f * scale;
                    }
                    const ImVec2 pMin = pillPos;
                    float w = 0.0f;
                    DrawInlinePill(dl, pillPos, txt, bg, bd, fg, scale, w);
                    if (tooltip && tooltip[0] &&
                        ImGui::IsMouseHoveringRect(pMin, ImVec2(pMin.x + w, pMin.y + pillH)))
                    {
                        ImGui::SetTooltip("%s", tooltip);
                    }
                    pillPos.x += w + 4.0f * scale;
                    anyPill = true;
                };

                const bool maskLoc = Bonds::ShouldMaskLocation(npc, st, live, spoilerMode);
                const char* regLbl = RegionLabel(npc, st, live, ptBr, spoilerMode);
                if (regLbl[0])
                    emitPill(regLbl, IM_COL32(28, 36, 44, 225), IM_COL32(114, 146, 168, 175), IM_COL32(204, 224, 238, 245));
                const char* fac = maskLoc ? "" : FactionLabel(npc, ptBr);
                if (fac[0])
                    emitPill(fac, IM_COL32(34, 38, 48, 225), IM_COL32(142, 134, 114, 165), IM_COL32(228, 220, 204, 245));
                if ((npc.roles & Bonds::kRoleEmploy) != 0 && !npc.IsUnrecruitable())
                    emitPill(TrCtx("Employable#singular", TR("Employable")),
                             IM_COL32(38, 34, 24, 225), IM_COL32(174, 148, 96, 185), IM_COL32(236, 220, 178, 250));
                if ((npc.roles & Bonds::kRoleSkillWorker) != 0 && !npc.IsUnrecruitable())
                    emitPill(TR("Skill Worker"),
                             IM_COL32(34, 31, 24, 225), IM_COL32(188, 158, 102, 190), IM_COL32(240, 222, 176, 250));
                if ((npc.roles & Bonds::kRoleComrade) != 0)
                    emitPill(TR("Greymane Comrade"),
                             IM_COL32(46, 40, 26, 225), IM_COL32(198, 166, 102, 195), IM_COL32(242, 220, 168, 250));
                if ((npc.roles & Bonds::kRoleNotable) != 0)
                    emitPill(TR("Notable"),
                             IM_COL32(58, 44, 20, 235), IM_COL32(224, 186, 108, 220), IM_COL32(248, 224, 156, 255));
                if (npc.IsShopkeeper())
                    emitPill(TR("Shopkeeper"),
                             IM_COL32(28, 38, 34, 225), IM_COL32(118, 168, 144, 185), IM_COL32(198, 232, 214, 245));
                if (npc.IsUnrecruitable())
                    emitPill(ptBr ? "Irrecrutável" : "Unrecruitable",
                             IM_COL32(56, 30, 42, 235), IM_COL32(188, 108, 142, 210), IM_COL32(242, 194, 214, 255),
                             UnrecruitableTooltip(npc.charKey, ptBr));
                if (npc.IsCheatOnly() || IsVerifiedMissableNpc(npc.charKey))
                {
                    const bool verifiedMiss = IsVerifiedMissableNpc(npc.charKey);
                    const char* qTip = NpcQuestHint(npc.charKey, ptBr);
                    emitPill(TR("Missable/Quest"),
                             verifiedMiss ? IM_COL32(74, 24, 28, 242) : IM_COL32(62, 24, 28, 235),
                             verifiedMiss ? IM_COL32(226, 108, 96, 235) : IM_COL32(196, 86, 88, 210),
                             verifiedMiss ? IM_COL32(252, 196, 186, 255) : IM_COL32(246, 166, 168, 255),
                             qTip ? qTip : CheatOnlyTooltip(ptBr));
                }
                // Hide Named NPC badge whenever the NPC displays at least 1 other visible tag
                if (npc.IsNamedNpc() && !anyPill)
                    emitPill(TR("Named NPC"),
                             IM_COL32(30, 34, 40, 225), IM_COL32(138, 144, 154, 170), IM_COL32(214, 220, 228, 240));

                if (anyPill)
                {
                    pillsBottomY = pillPos.y + pillH;
                    const float reserveH = std::max(0.0f, pillsBottomY - pillsStart.y);
                    ImGui::Dummy(ImVec2(1.0f, reserveH));
                }
                if (smallFont) ImGui::PopFont();
            }
            ImGui::EndGroup();

            const float afterHeaderY = std::max(
                headerStart.y + medSize + 8.0f * scale,
                std::max(pillsBottomY + 8.0f * scale, ImGui::GetCursorScreenPos().y + 6.0f * scale));
            ImGui::SetCursorScreenPos(ImVec2(headerStart.x, afterHeaderY));

            // --- Status selector + Favorite toggle ---
            {
                const bool isFav = (st.flags & Bonds::kFlagFavorite) != 0;
                const char* statusLabels[4] = {
                    TR("Not met"),
                    TR("Met"),
                    TrCtx("Recruited#singular", TR("Recruited")),
                    TR("Completed")
                };
                if (smallFont) ImGui::PushFont(smallFont);
                const float rowRight = headerStart.x + availW - 2.0f * scale;
                for (int sIdx = 0; sIdx < 4; ++sIdx)
                {
                    if (sIdx > 0)
                    {
                        const float nextW = ImGui::CalcTextSize(statusLabels[sIdx]).x + 18.0f * scale;
                        if (ImGui::GetItemRectMax().x + 4.0f * scale + nextW <= rowRight)
                            ImGui::SameLine(0.0f, 4.0f * scale);
                    }
                    const bool active = (effStatus == static_cast<uint8_t>(sIdx));
                    const ImU32 accent = (sIdx >= 2) ? IM_COL32(94, 156, 118, 240) : IM_COL32(216, 185, 121, 235);
                    if (ml::ui::Widgets::FilterChip(statusLabels[sIdx], active, accent, scale, 7.0f, 3.5f))
                    {
                        Bonds::SetStatus(npc.charKey, static_cast<uint8_t>(sIdx));
                        Bonds::SaveIfDirty(true);
                        s_cacheDirty = true;
                    }
                }
                const char* favLbl = isFav ? TR("Favorited") : TR("Favorite");
                const float favW = ImGui::CalcTextSize(favLbl).x + 18.0f * scale;
                if (ImGui::GetItemRectMax().x + 6.0f * scale + favW <= rowRight)
                    ImGui::SameLine(0.0f, 6.0f * scale);
                if (ml::ui::Widgets::FilterChip(favLbl, isFav,
                                                IM_COL32(236, 196, 102, 250), scale, 7.0f, 3.5f))
                {
                    Bonds::SetFlag(npc.charKey, Bonds::kFlagFavorite, !isFav);
                    Bonds::SaveIfDirty(true);
                    s_cacheDirty = true;
                }
                // Compact live-status provenance indicator (non-destructive: never hides manual chips)
                if (live.synced && (live.liveRecruited || live.liveKnown))
                {
                    const bool autoPopulated = (st.status == Bonds::kStatusUnmet && effStatus != Bonds::kStatusUnmet);
                    const bool manualDiffers = (st.status != Bonds::kStatusUnmet && live.liveRecruited && st.status < Bonds::kStatusRecruited);
                    if (autoPopulated || manualDiffers || live.liveRecruited)
                    {
                        char lvStatusBuf[64];
                        const char* lvStateLbl = live.liveRecruited
                            ? TrCtx("Recruited#singular", TR("Recruited"))
                            : TR("Met");
                        std::snprintf(lvStatusBuf, sizeof lvStatusBuf, "%s: %s", TR("Live"), lvStateLbl);
                        ImGui::Dummy(ImVec2(0.0f, 2.0f * scale));
                        const ImVec2 lp = ImGui::GetCursorScreenPos();
                        float tagW = 0.0f;
                        DrawLiveMicroTag(dl, lp, lvStatusBuf,
                                         live.liveRecruited ? IM_COL32(126, 206, 144, 255) : IM_COL32(222, 188, 112, 255),
                                         scale, tagW);
                        ImGui::Dummy(ImVec2(tagW, ImGui::GetTextLineHeight() + 5.0f * scale));
                    }
                }
                if (smallFont) ImGui::PopFont();
            }

            ml::ui::Widgets::GradientDivider(scale, 5.0f);

            // --- Verified quest / missable hint (standardized callout for missables) ---
            {
                const char* qHint = NpcQuestHint(npc.charKey, ptBr);
                const bool verifiedMiss = IsVerifiedMissableNpc(npc.charKey);
                if (verifiedMiss && qHint)
                {
                    if (smallFont) ImGui::PushFont(smallFont);
                    const ImVec2 boxMin = ImGui::GetCursorScreenPos();
                    const float padX = 8.0f * scale;
                    const float padY = 5.0f * scale;
                    const float wrapW = std::max(80.0f * scale, availW - 2.0f * padX - 4.0f * scale);
                    const char* tagTxt = TR("Missable");
                    const ImVec2 tagSz = ImGui::CalcTextSize(tagTxt);
                    const ImVec2 bodySz = ImGui::CalcTextSize(qHint, nullptr, false, wrapW);
                    const float boxH = tagSz.y + bodySz.y + padY * 2.0f + 2.0f * scale;
                    const ImVec2 boxMax(boxMin.x + availW - 2.0f * scale, boxMin.y + boxH);
                    dl->AddRectFilled(boxMin, boxMax, IM_COL32(64, 22, 26, 218), 3.5f * scale);
                    dl->AddRect(boxMin, boxMax, IM_COL32(214, 96, 94, 215), 3.5f * scale, 0, 1.1f);
                    dl->AddText(ImVec2(boxMin.x + padX, boxMin.y + padY), IM_COL32(252, 186, 178, 255), tagTxt);
                    ImGui::SetCursorScreenPos(ImVec2(boxMin.x + padX, boxMin.y + padY + tagSz.y + 2.0f * scale));
                    ImGui::PushTextWrapPos(boxMin.x + padX + wrapW);
                    ImGui::TextColored(ImVec4(0.96f, 0.84f, 0.78f, 0.96f), "%s", qHint);
                    ImGui::PopTextWrapPos();
                    ImGui::SetCursorScreenPos(ImVec2(boxMin.x, boxMax.y + 4.0f * scale));
                    if (smallFont) ImGui::PopFont();
                }
                else if (qHint)
                {
                    if (smallFont) ImGui::PushFont(smallFont);
                    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + availW - 4.0f * scale);
                    ImGui::TextColored(ImVec4(0.88f, 0.78f, 0.54f, 0.96f), "%s", qHint);
                    ImGui::PopTextWrapPos();
                    ImGui::Dummy(ImVec2(0.0f, 3.0f * scale));
                    if (smallFont) ImGui::PopFont();
                }
                else if (npc.IsCheatOnly())
                {
                    if (smallFont) ImGui::PushFont(smallFont);
                    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + availW - 4.0f * scale);
                    ImGui::TextColored(ImVec4(0.92f, 0.66f, 0.66f, 0.90f), "%s: %s",
                                       TR("Missable/Quest"), CheatOnlyTooltip(ptBr));
                    ImGui::PopTextWrapPos();
                    ImGui::Dummy(ImVec2(0.0f, 3.0f * scale));
                    if (smallFont) ImGui::PopFont();
                }
            }

            // --- Relationship & Live Affinity Strip (Romance UI strictly tied to marriageable > 0) ---
            const bool isRomanceNpc = (npc.marriageable > 0);
            const bool hasLiveMar = live.synced && live.hasLiveMarriage && live.liveMarriageState != Bonds::kRelNone;
            const bool hasLiveScore = live.synced && live.HasDisplayScore();
            if (isRomanceNpc || hasLiveScore || hasLiveMar)
            {
                const ImVec2 rp0 = ImGui::GetCursorScreenPos();
                const float iconSz = 22.0f * scale;
                if (affTex)
                {
                    const AtlasRect& badge = isRomanceNpc ? kUvRelAbleBadge : kUvRelDisableBadge;
                    DrawAtlasSprite(dl, affTex, badge, rp0, ImVec2(rp0.x + iconSz, rp0.y + iconSz));
                    ImGui::SetCursorScreenPos(ImVec2(rp0.x + iconSz + 6.0f * scale, rp0.y + 2.0f * scale));
                }
                if (npc.marriageable == 2)
                {
                    ImGui::TextColored(ImVec4(0.95f, 0.78f, 0.48f, 1.0f), "%s", TR("Unique Romance Arc"));
                }
                else if (npc.marriageable == 1)
                {
                    ImGui::TextColored(ml::ui::Tokens::kGoldChamp, "%s", TR("Marriageable · Requires Affinity 100"));
                }
                else
                {
                    ImGui::TextColored(ml::ui::Tokens::kIvoryText, "%s", TR("Trust"));
                }
                if (affTex)
                    ImGui::SetCursorScreenPos(ImVec2(rp0.x, std::max(ImGui::GetCursorScreenPos().y, rp0.y + iconSz + 3.0f * scale)));

                // Subtle muted-gold reminder for employed marriageable NPCs (e.g., Dalia)
                if (Bonds::ShouldShowEmployedMarriageNote(npc, st, live))
                {
                    if (smallFont) ImGui::PushFont(smallFont);
                    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + availW - 4.0f * scale);
                    ImGui::TextColored(ImVec4(0.84f, 0.72f, 0.44f, 0.90f), "%s",
                                       TR("Release from employment to unlock marriage."));
                    ImGui::PopTextWrapPos();
                    ImGui::Dummy(ImVec2(0.0f, 2.0f * scale));
                    if (smallFont) ImGui::PopFont();
                }

                // Manual relationship status selector (strictly gated on marriageable > 0 or live marriage state)
                if (isRomanceNpc || hasLiveMar)
                {
                    if (smallFont) ImGui::PushFont(smallFont);
                    const char* relLabels[4] = { TR("None"), TR("Courting"), TR("Spouse"), TR("Divorced") };
                    for (int rIdx = 0; rIdx < 4; ++rIdx)
                    {
                        if (rIdx > 0) ImGui::SameLine(0.0f, 4.0f * scale);
                        const bool active = (effRel == static_cast<uint8_t>(rIdx));
                        const ImU32 accent = (rIdx == 2) ? IM_COL32(230, 174, 92, 245)
                                           : (rIdx == 1) ? IM_COL32(218, 110, 134, 240)
                                           : (rIdx == 3) ? IM_COL32(186, 86, 86, 230)
                                                         : IM_COL32(150, 146, 138, 210);
                        if (ml::ui::Widgets::FilterChip(relLabels[rIdx], active, accent, scale, 7.0f, 3.0f))
                        {
                            Bonds::SetRelState(npc.charKey, static_cast<uint8_t>(rIdx));
                            Bonds::SaveIfDirty(true);
                        }
                    }
                    if (hasLiveMar)
                    {
                        char marBuf[64];
                        const uint8_t mIdx = std::min<uint8_t>(live.liveMarriageState, Bonds::kRelDivorced);
                        std::snprintf(marBuf, sizeof marBuf, "%s: %s", TR("Live"), relLabels[mIdx]);
                        ImGui::Dummy(ImVec2(0.0f, 2.0f * scale));
                        const ImVec2 mp = ImGui::GetCursorScreenPos();
                        float mTagW = 0.0f;
                        const ImU32 mDot = (mIdx == Bonds::kRelSpouse)   ? IM_COL32(238, 194, 104, 255)
                                         : (mIdx == Bonds::kRelCourting) ? IM_COL32(224, 124, 144, 255)
                                                                         : IM_COL32(198, 96, 98, 255);
                        DrawLiveMicroTag(dl, mp, marBuf, mDot, scale, mTagW);
                        ImGui::Dummy(ImVec2(mTagW, ImGui::GetTextLineHeight() + 5.0f * scale));
                    }
                    if (smallFont) ImGui::PopFont();
                }

                // Exclusive live meter: Trust vanishes once Romance Affinity is gained.
                if (hasLiveScore)
                {
                    ImGui::Dummy(ImVec2(0.0f, 4.0f * scale));
                    if (live.IsUsingRomanceAffinity())
                    {
                        DrawLiveProgressBar(dl, availW, scale, affTex, smallFont,
                                            TR("Romance Affinity"), TR("Live"),
                                            live.liveAffinity, live.liveAffinityMax, true);
                    }
                    else if (live.hasLiveFriendly)
                    {
                        DrawLiveProgressBar(dl, availW, scale, affTex, smallFont,
                                            TR("Trust"), TR("Live"),
                                            live.liveFriendly, live.liveAffinityMax, false);
                    }
                }

                // Isolated Ceremony Pool (Trust 50+) status & ineligible warning
                {
                    const Bonds::CeremonyPoolStatus poolSt = Bonds::EvaluateCeremonyPool(npc, st, live);
                    if (poolSt == Bonds::CeremonyPoolStatus::IneligibleInPool || poolSt == Bonds::CeremonyPoolStatus::IneligibleAtRisk)
                    {
                        if (smallFont) ImGui::PushFont(smallFont);
                        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + availW - 4.0f * scale);
                        if (poolSt == Bonds::CeremonyPoolStatus::IneligibleInPool)
                            ImGui::TextColored(ImVec4(0.92f, 0.56f, 0.44f, 0.96f), "%s",
                                               TR("Festival Pool (50+): ineligible NPC."));
                        else
                            ImGui::TextColored(ImVec4(0.88f, 0.72f, 0.40f, 0.92f), "%s",
                                               TR("Warning: a single +50 Trust request can push this ineligible NPC into the Festival Pool (50+)."));
                        ImGui::PopTextWrapPos();
                        ImGui::Dummy(ImVec2(0.0f, 2.0f * scale));
                        if (smallFont) ImGui::PopFont();
                    }
                }

                ml::ui::Widgets::GradientDivider(scale, 5.0f);
            }

            // --- Favorite Gifts block ---
            if (!npc.gifts.empty())
            {
                const ImVec2 gp0 = ImGui::GetCursorScreenPos();
                const float gIcon = 18.0f * scale;
                if (affTex)
                {
                    DrawAtlasSprite(dl, affTex, kUvGiftBox, gp0, ImVec2(gp0.x + gIcon * 0.78f, gp0.y + gIcon));
                    ImGui::SetCursorScreenPos(ImVec2(gp0.x + gIcon + 4.0f * scale, gp0.y + 1.0f * scale));
                }
                if (Bonds::ShouldShowCounts(spoilerMode))
                    ImGui::TextColored(ml::ui::Tokens::kGoldChamp, "%s (%d)",
                                       TR("Favorite Gifts"), static_cast<int>(npc.gifts.size()));
                else
                    ImGui::TextColored(ml::ui::Tokens::kGoldChamp, "%s", TR("Favorite Gifts"));
                if (affTex)
                    ImGui::SetCursorScreenPos(ImVec2(gp0.x, std::max(ImGui::GetCursorScreenPos().y, gp0.y + gIcon + 3.0f * scale)));

                if (smallFont) ImGui::PushFont(smallFont);

                // --- Live Bag x Trust summary strip (expands itemgroupinfo groups) ---
                const std::vector<Bonds::BagGiftMatch> bagMatches = Bonds::FindBagGiftsForNpc(npc, s_frameBagInv);
                if (!bagMatches.empty())
                {
                    const Bonds::BagGiftMatch& best = bagMatches[0];
                    const std::string bestName = BagItemDisplayName(best.itemKey, ptBr);
                    char bestLine[220];
                    std::snprintf(bestLine, sizeof bestLine, "%s: %s  +%d  (x%lld)",
                                  TR("Best in bag"), bestName.c_str(), best.points, best.bagOnly);

                    std::string altLine;
                    const size_t altShow = std::min<size_t>(bagMatches.size(), 3u);
                    for (size_t ai = 1; ai < altShow; ++ai)
                    {
                        const auto& m = bagMatches[ai];
                        if (!altLine.empty()) altLine += "  \xC2\xB7  ";
                        char abuf[140];
                        std::snprintf(abuf, sizeof abuf, "%s +%d (x%lld)",
                                      BagItemDisplayName(m.itemKey, ptBr).c_str(), m.points, m.bagOnly);
                        altLine += abuf;
                    }
                    if (bagMatches.size() > 3u)
                    {
                        char mbuf[48];
                        std::snprintf(mbuf, sizeof mbuf, TR("+%d more item(s)"), static_cast<int>(bagMatches.size() - 3u));
                        if (!altLine.empty()) altLine += "  \xC2\xB7  ";
                        altLine += mbuf;
                    }

                    const ImVec2 b0 = ImGui::GetCursorScreenPos();
                    const float lineH = ImGui::GetTextLineHeight();
                    const float padX = 7.0f * scale;
                    const float padY = 4.0f * scale;
                    const float boxH = padY * 2.0f + lineH + (altLine.empty() ? 0.0f : (lineH + 2.0f * scale));
                    const ImVec2 b1(b0.x + availW - 2.0f * scale, b0.y + boxH);
                    dl->AddRectFilled(b0, b1, IM_COL32(22, 46, 34, 225), 3.0f * scale);
                    dl->AddRect(b0, b1, IM_COL32(102, 186, 134, 215), 3.0f * scale, 0, 1.0f);

                    float btx = b0.x + padX;
                    if (ImTextureID bIco = IconsGet(best.itemKey))
                    {
                        const float isz = lineH + 2.0f * scale;
                        dl->AddImage(bIco, ImVec2(b0.x + padX - 2.0f * scale, b0.y + padY - 1.0f * scale),
                                     ImVec2(b0.x + padX - 2.0f * scale + isz, b0.y + padY - 1.0f * scale + isz));
                        btx += isz + 4.0f * scale;
                    }
                    dl->PushClipRect(ImVec2(b0.x + 2.0f * scale, b0.y), ImVec2(b1.x - 4.0f * scale, b1.y), true);
                    dl->AddText(ImVec2(btx, b0.y + padY), IM_COL32(188, 242, 204, 255), bestLine);
                    if (!altLine.empty())
                        dl->AddText(ImVec2(b0.x + padX, b0.y + padY + lineH + 2.0f * scale),
                                    IM_COL32(158, 206, 174, 230), altLine.c_str());
                    dl->PopClipRect();

                    if (ImGui::IsMouseHoveringRect(b0, b1))
                    {
                        ImGui::BeginTooltip();
                        ImGui::TextColored(ImVec4(0.68f, 0.94f, 0.76f, 1.0f), "%s (%d)",
                                           TR("In bag"), static_cast<int>(bagMatches.size()));
                        const size_t tipN = std::min<size_t>(bagMatches.size(), 8u);
                        for (size_t ti = 0; ti < tipN; ++ti)
                        {
                            const auto& m = bagMatches[ti];
                            ImGui::Text("%s  +%d  (x%lld)",
                                        BagItemDisplayName(m.itemKey, ptBr).c_str(), m.points, m.bagOnly);
                        }
                        if (bagMatches.size() > tipN)
                            ImGui::TextDisabled(TR("+%d more item(s)"), static_cast<int>(bagMatches.size() - tipN));
                        ImGui::EndTooltip();
                    }
                    ImGui::SetCursorScreenPos(ImVec2(gp0.x, b1.y + 4.0f * scale));
                }
                else
                {
                    ImGui::TextColored(ml::ui::Tokens::kMutedText, "%s", TR("No favorite gifts in bag."));
                    ImGui::Dummy(ImVec2(0.0f, 2.0f * scale));
                }

                const float chipH = ImGui::GetTextLineHeight() + 7.0f * scale;
                float curX = gp0.x;
                float curY = ImGui::GetCursorScreenPos().y;
                const float maxRight = gp0.x + availW - 2.0f * scale;

                for (const Bonds::BondGift& g : npc.gifts)
                {
                    const std::string label = Bonds::GiftDisplayName(g, ptBr);
                    char ptsBuf[16];
                    std::snprintf(ptsBuf, sizeof ptsBuf, "+%d", g.points);

                    long long bagQty = 0;
                    bool ownedFlag = false;
                    ImTextureID itemIcon = 0;
                    if (!g.isGroup)
                    {
                        const long long bagOnly = Checklist::BagOnlyCount(g.key);
                        const long long bagAll  = Checklist::BagCount(g.key);
                        bagQty = (bagOnly > 0) ? bagOnly : bagAll;
                        ownedFlag = (bagQty > 0) || Checklist::IsOwned(g.key);
                        itemIcon = IconsGet(g.key);
                    }
                    else
                    {
                        for (const auto& m : bagMatches)
                        {
                            if (m.fromGroup && m.sourceKey == g.key)
                                bagQty += m.bagOnly;
                        }
                        ownedFlag = (bagQty > 0);
                    }

                    char fullBuf[160];
                    if (bagQty > 0)
                        std::snprintf(fullBuf, sizeof fullBuf, "%s  %s  (x%lld)", label.c_str(), ptsBuf, bagQty);
                    else
                        std::snprintf(fullBuf, sizeof fullBuf, "%s  %s", label.c_str(), ptsBuf);

                    const float icoW = itemIcon ? (chipH - 4.0f * scale + 4.0f * scale) : 0.0f;
                    const float txtW = ImGui::CalcTextSize(fullBuf).x;
                    const float chipW = std::min(availW - 2.0f * scale, icoW + txtW + 14.0f * scale);

                    if (curX + chipW > maxRight && curX > gp0.x + 1.0f)
                    {
                        curX = gp0.x;
                        curY += chipH + 4.0f * scale;
                    }

                    const ImVec2 c0(curX, curY);
                    const ImVec2 c1(curX + chipW, curY + chipH);
                    const bool highTier = (g.points >= 20);
                    const ImU32 bg = highTier ? IM_COL32(42, 36, 22, 225) : IM_COL32(22, 25, 32, 220);
                    const ImU32 bd = ownedFlag ? IM_COL32(94, 170, 122, 210)
                                   : highTier  ? IM_COL32(212, 178, 108, 190)
                                               : IM_COL32(118, 110, 94, 130);
                    dl->AddRectFilled(c0, c1, bg, 3.0f * scale);
                    dl->AddRect(c0, c1, bd, 3.0f * scale, 0, 1.0f);

                    float tx = c0.x + 7.0f * scale;
                    if (itemIcon)
                    {
                        const float isz = chipH - 4.0f * scale;
                        dl->AddImage(itemIcon, ImVec2(c0.x + 4.0f * scale, c0.y + 2.0f * scale),
                                     ImVec2(c0.x + 4.0f * scale + isz, c0.y + 2.0f * scale + isz));
                        tx = c0.x + 4.0f * scale + isz + 4.0f * scale;
                    }
                    const ImU32 fg = ownedFlag ? IM_COL32(178, 232, 194, 250)
                                   : highTier  ? IM_COL32(244, 222, 168, 250)
                                               : IM_COL32(222, 216, 204, 240);
                    dl->AddText(ImVec2(tx, c0.y + 3.0f * scale), fg, fullBuf);
                    if (g.isGroup && bagQty > 0 && ImGui::IsMouseHoveringRect(c0, c1))
                    {
                        ImGui::BeginTooltip();
                        ImGui::TextColored(ImVec4(0.68f, 0.94f, 0.76f, 1.0f), "%s (%s)", label.c_str(), TR("In bag"));
                        int shown = 0;
                        for (const auto& m : bagMatches)
                        {
                            if (m.fromGroup && m.sourceKey == g.key)
                            {
                                if (shown < 6)
                                    ImGui::Text("%s  +%d  (x%lld)",
                                                BagItemDisplayName(m.itemKey, ptBr).c_str(), m.points, m.bagOnly);
                                ++shown;
                            }
                        }
                        if (shown > 6)
                            ImGui::TextDisabled(TR("+%d more item(s)"), shown - 6);
                        ImGui::EndTooltip();
                    }
                    curX += chipW + 4.0f * scale;
                }
                if (smallFont) ImGui::PopFont();
                ImGui::SetCursorScreenPos(ImVec2(gp0.x, curY + chipH + 4.0f * scale));
                ml::ui::Widgets::GradientDivider(scale, 5.0f);
            }

            // --- Trust Rewards Block (from companion MasterLooter.bondrewards.tsv) ---
            if (npc.HasAnyReward())
            {
                const uint64_t curVer = Bonds::Version();
                if (s_cachedRewardsKey != npc.charKey || s_cachedRewardsVer != curVer)
                {
                    s_cachedRewards    = Bonds::RewardsOf(npc.charKey);
                    s_cachedRewardsKey = npc.charKey;
                    s_cachedRewardsVer = curVer;
                }

                if (!s_cachedRewards.empty())
                {
                    if (Bonds::ShouldShowCounts(spoilerMode))
                        ImGui::TextColored(ml::ui::Tokens::kGoldChamp, "%s (%d)",
                                           TR("Trust Rewards"), static_cast<int>(s_cachedRewards.size()));
                    else
                        ImGui::TextColored(ml::ui::Tokens::kGoldChamp, "%s", TR("Trust Rewards"));

                    const bool masked = Bonds::ShouldMaskTrustGift(npc, st, live, spoilerMode) &&
                                        (s_revealedGifts.find(npc.charKey) == s_revealedGifts.end());
                    if (masked)
                    {
                        if (smallFont) ImGui::PushFont(smallFont);
                        ImGui::TextColored(ml::ui::Tokens::kMutedText, "%s",
                                           TR("Hidden in Spoiler Mode until you meet this NPC."));
                        char revBuf[64];
                        std::snprintf(revBuf, sizeof revBuf, "%s##bond_reveal_gift_%u", TR("Reveal gift"), npc.charKey);
                        if (DrawCatalogActionButton(revBuf, true, scale, 10.0f, 22.0f))
                            s_revealedGifts.insert(npc.charKey);
                        if (smallFont) ImGui::PopFont();
                    }
                    else
                    {
                        if (smallFont) ImGui::PushFont(smallFont);
                        uint8_t prevKind = 0;
                        uint32_t prevDs  = 0;
                        for (size_t ri = 0; ri < s_cachedRewards.size(); ++ri)
                        {
                            const Bonds::BondReward& rw = s_cachedRewards[ri];
                            if (rw.rewardKind != prevKind || rw.dropsetKey != prevDs)
                            {
                                prevKind = rw.rewardKind;
                                prevDs   = rw.dropsetKey;
                                const char* kindTag =
                                    (rw.rewardKind == Bonds::kRewardUniqueGuaranteed)
                                        ? TR("Guaranteed at Max Trust")
                                    : (rw.rewardKind == Bonds::kRewardWitchPool)
                                        ? TR("Witch Tier III pool")
                                        : TR("Shared class pool — favorite-item gifting");
                                const ImVec4 tagCol =
                                    (rw.rewardKind == Bonds::kRewardUniqueGuaranteed) ? ml::ui::Tokens::kGoldChamp
                                  : (rw.rewardKind == Bonds::kRewardWitchPool)        ? ImVec4(0.95f, 0.68f, 0.56f, 1.0f)
                                                                                      : ml::ui::Tokens::kMutedText;
                                const std::string& pLbl = (ptBr && !rw.poolLabelPtBr.empty()) ? rw.poolLabelPtBr : rw.poolLabelEn;
                                if (rw.rewardKind == Bonds::kRewardUniqueGuaranteed)
                                    ImGui::TextColored(tagCol, "%s", kindTag);
                                else if (!pLbl.empty())
                                    ImGui::TextColored(tagCol, "%s · %s", kindTag, pLbl.c_str());
                                else
                                    ImGui::TextColored(tagCol, "%s", kindTag);
                            }

                            const ImVec2 rp = ImGui::GetCursorScreenPos();
                            const float rowH = ImGui::GetTextLineHeight() + 6.0f * scale;
                            const ImVec2 r1(rp.x + availW - 2.0f * scale, rp.y + rowH);
                            const bool isUnique = (rw.rewardKind == Bonds::kRewardUniqueGuaranteed);
                            const bool isWitch  = (rw.rewardKind == Bonds::kRewardWitchPool);
                            const ImU32 bg = isUnique ? IM_COL32(44, 36, 20, 225)
                                           : isWitch  ? IM_COL32(42, 26, 30, 220)
                                                      : IM_COL32(20, 23, 30, 215);
                            const ImU32 bd = isUnique ? IM_COL32(224, 188, 108, 210)
                                           : isWitch  ? IM_COL32(208, 124, 114, 185)
                                                      : IM_COL32(104, 100, 88, 120);
                            dl->AddRectFilled(rp, r1, bg, 3.0f * scale);
                            dl->AddRect(rp, r1, bd, 3.0f * scale, 0, 1.0f);

                            float tx = rp.x + 6.0f * scale;
                            if (ImTextureID ico = IconsGet(rw.itemKey))
                            {
                                const float isz = rowH - 4.0f * scale;
                                dl->AddImage(ico, ImVec2(rp.x + 4.0f * scale, rp.y + 2.0f * scale),
                                             ImVec2(rp.x + 4.0f * scale + isz, rp.y + 2.0f * scale + isz));
                                tx = rp.x + 4.0f * scale + isz + 5.0f * scale;
                            }

                            char pctBuf[24];
                            if (rw.ratePct >= 99.95f)
                                std::snprintf(pctBuf, sizeof pctBuf, "100%%");
                            else
                                std::snprintf(pctBuf, sizeof pctBuf, "%.1f%%", rw.ratePct);
                            const ImVec2 pts = ImGui::CalcTextSize(pctBuf);
                            const float pctX = r1.x - pts.x - 6.0f * scale;

                            const std::string& itNm = (ptBr && !rw.itemPtBr.empty()) ? rw.itemPtBr : rw.itemEn;
                            char itemBuf[180];
                            if (rw.qty > 1)
                                std::snprintf(itemBuf, sizeof itemBuf, "%s x%d", itNm.c_str(), rw.qty);
                            else
                                std::snprintf(itemBuf, sizeof itemBuf, "%s", itNm.c_str());

                            dl->PushClipRect(ImVec2(tx - 1.0f, rp.y), ImVec2(std::max(tx + 8.0f, pctX - 4.0f * scale), r1.y), true);
                            dl->AddText(ImVec2(tx, rp.y + 3.0f * scale),
                                        isUnique ? IM_COL32(248, 228, 172, 255) : IM_COL32(230, 224, 212, 245),
                                        itemBuf);
                            dl->PopClipRect();

                            dl->AddText(ImVec2(pctX, rp.y + 3.0f * scale),
                                        isUnique ? IM_COL32(168, 232, 184, 255) : IM_COL32(198, 188, 162, 235),
                                        pctBuf);
                            ImGui::Dummy(ImVec2(availW - 2.0f * scale, rowH + 2.0f * scale));
                        }
                        if (smallFont) ImGui::PopFont();
                    }
                    ml::ui::Widgets::GradientDivider(scale, 5.0f);
                }
            }

            // --- Worker Block ---
            if (npc.IsWorker())
            {
                ImGui::TextColored(ml::ui::Tokens::kGoldChamp, "%s", TR("Worker & Skills"));
                const char* hireMethod =
                    ((npc.roles & Bonds::kRoleEmploy) != 0) ? TR("Hire via dialogue (Employ)") :
                    ((npc.roles & Bonds::kRoleComrade) != 0) ? TR("Greymane Camp Comrade (level-up skills)") :
                                                               TR("Management Skill Worker");
                if (smallFont) ImGui::PushFont(smallFont);
                ImGui::TextColored(ml::ui::Tokens::kMutedText, "%s: %s", TR("Recruitment"), hireMethod);
                if (smallFont) ImGui::PopFont();

                if (!npc.skillKeys.empty())
                {
                    ImGui::Dummy(ImVec2(0.0f, 3.0f * scale));
                    for (uint32_t skKey : npc.skillKeys)
                    {
                        const auto* sk = Bonds::FindSkill(skKey);
                        if (!sk) continue;
                        const ImVec2 sp = ImGui::GetCursorScreenPos();
                        const float rowH = 26.0f * scale;
                        const float hexW = 19.0f * scale;
                        const float hexH = 22.0f * scale;
                        if (mgmtTex)
                        {
                            const int tIdx = std::clamp(sk->tier, 1, 5) - 1;
                            DrawAtlasSprite(dl, mgmtTex, kUvSkillHexTier[tIdx],
                                            ImVec2(sp.x, sp.y + 1.0f * scale),
                                            ImVec2(sp.x + hexW, sp.y + 1.0f * scale + hexH));
                        }
                        const AtlasRect* profRect = ProfessionRectForDiscipline(sk->disciplineEn);
                        float textX = sp.x + hexW + 6.0f * scale;
                        if (mgmtTex && profRect)
                        {
                            const float ps = 16.0f * scale;
                            DrawAtlasSprite(dl, mgmtTex, *profRect,
                                            ImVec2(textX, sp.y + 4.0f * scale),
                                            ImVec2(textX + ps, sp.y + 4.0f * scale + ps),
                                            IM_COL32(226, 210, 174, 235));
                            textX += ps + 5.0f * scale;
                        }
                        const char* skName = (ptBr && !sk->namePtBr.empty()) ? sk->namePtBr.c_str() : sk->nameEn.c_str();
                        const char* rom = RomanTier(sk->tier);
                        char line1[160];
                        if (rom[0])
                            std::snprintf(line1, sizeof line1, "%s [%s]", skName, rom);
                        else
                            std::snprintf(line1, sizeof line1, "%s", skName);
                        dl->AddText(ImVec2(textX, sp.y), IM_COL32(236, 230, 218, 250), line1);
                        if (smallFont) ImGui::PushFont(smallFont);
                        dl->AddText(ImVec2(textX, sp.y + 13.0f * scale), IM_COL32(168, 162, 150, 230),
                                    Bonds::FacilityHintLabel(sk->facilityHint, ptBr));
                        if (smallFont) ImGui::PopFont();
                        ImGui::Dummy(ImVec2(availW, rowH + 3.0f * scale));
                    }
                }
                ml::ui::Widgets::GradientDivider(scale, 5.0f);
            }

            // --- Notable Special Buff Block (also shown for the 7 hybrids) ---
            if (npc.IsNotable())
            {
                const ImVec2 bp = ImGui::GetCursorScreenPos();
                const float starSz = 20.0f * scale;
                if (mgmtTex)
                {
                    DrawAtlasSprite(dl, mgmtTex, kUvNotableStarGold,
                                    bp, ImVec2(bp.x + starSz, bp.y + starSz));
                    ImGui::SetCursorScreenPos(ImVec2(bp.x + starSz + 6.0f * scale, bp.y + 2.0f * scale));
                }
                ImGui::TextColored(ml::ui::Tokens::kGoldChamp, "%s", TR("Notable Special Buff"));
                ImGui::SameLine(0.0f, 8.0f * scale);
                char durBuf[48];
                if (npc.durationS == 0)
                    std::snprintf(durBuf, sizeof durBuf, "%s", TR("Instant / Gift"));
                else if (npc.durationS % 3600 == 0)
                    std::snprintf(durBuf, sizeof durBuf, "%uh", npc.durationS / 3600u);
                else
                    std::snprintf(durBuf, sizeof durBuf, "%um", (npc.durationS + 59u) / 60u);
                if (smallFont) ImGui::PushFont(smallFont);
                ImGui::TextColored(ml::ui::Tokens::kSageText, "[%s]", durBuf);
                if (smallFont) ImGui::PopFont();

                if (mgmtTex)
                    ImGui::SetCursorScreenPos(ImVec2(bp.x, std::max(ImGui::GetCursorScreenPos().y, bp.y + starSz + 4.0f * scale)));

                const std::string& bText = (ptBr && !npc.buffPtBr.empty()) ? npc.buffPtBr : npc.buffEn;
                if (!bText.empty())
                {
                    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + availW - 4.0f * scale);
                    ImGui::TextColored(ml::ui::Tokens::kIvoryText, "%s", bText.c_str());
                    ImGui::PopTextWrapPos();
                }
                ml::ui::Widgets::GradientDivider(scale, 5.0f);
            }

            // --- Synergies & Conflicts Block ---
            const auto allPartners = Bonds::PartnersOf(npc.charKey);
            std::vector<std::pair<uint32_t, uint8_t>> partners;
            partners.reserve(allPartners.size());
            for (const auto& pr : allPartners)
            {
                if (spoilerMode && !Bonds::IsNpcVisible(pr.first, true)) continue;
                partners.push_back(pr);
            }
            if (!partners.empty())
            {
                const ImVec2 sp = ImGui::GetCursorScreenPos();
                const float icoSz = 18.0f * scale;
                if (affTex)
                {
                    DrawAtlasSprite(dl, affTex, kUvSynergyNetworkBadge,
                                    sp, ImVec2(sp.x + icoSz, sp.y + icoSz));
                    ImGui::SetCursorScreenPos(ImVec2(sp.x + icoSz + 6.0f * scale, sp.y + 1.0f * scale));
                }
                if (Bonds::ShouldShowCounts(spoilerMode))
                {
                    ImGui::TextColored(ml::ui::Tokens::kGoldChamp, "%s (%d)",
                                       TR("Synergies & Conflicts"), static_cast<int>(partners.size()));
                }
                else
                {
                    ImGui::TextColored(ml::ui::Tokens::kGoldChamp, "%s", TR("Synergies & Conflicts"));
                }
                if (affTex)
                    ImGui::SetCursorScreenPos(ImVec2(sp.x, std::max(ImGui::GetCursorScreenPos().y, sp.y + icoSz + 4.0f * scale)));

                if (smallFont) ImGui::PushFont(smallFont);
                int colIdx = 0;
                for (const auto& [partnerKey, rel] : partners)
                {
                    const auto* partner = Bonds::Find(partnerKey);
                    const char* pLabel = partner ? PrimaryName(*partner, ptBr) : "?";
                    const bool isFriendly = (rel == 0);
                    char btnBuf[128];
                    std::snprintf(btnBuf, sizeof btnBuf, "%s %s##syn_jump_%u",
                                  isFriendly ? "+" : "×", pLabel, partnerKey);

                    if (colIdx > 0)
                    {
                        const float nextW = ImGui::CalcTextSize(btnBuf, nullptr, true).x + 20.0f * scale;
                        if (ImGui::GetItemRectMax().x + nextW + 6.0f * scale < sp.x + availW)
                            ImGui::SameLine(0.0f, 5.0f * scale);
                    }
                    const ImU32 accent = isFriendly ? IM_COL32(102, 178, 128, 240) : IM_COL32(198, 76, 82, 240);
                    if (ml::ui::Widgets::FilterChip(btnBuf, true, accent, scale, 8.0f, 3.5f))
                        SelectNpc(partnerKey);
                    ++colIdx;
                }
                if (smallFont) ImGui::PopFont();
                ml::ui::Widgets::GradientDivider(scale, 5.0f);
            }

            // --- Personal Notes ---
            ImGui::TextColored(ml::ui::Tokens::kGoldChamp, "%s", TR("Personal Notes"));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(9.0f * scale, 7.0f * scale));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f * scale);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f * scale);
            ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.092f, 0.100f, 0.124f, 0.98f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.72f, 0.47f, 0.34f));
            const bool noteEdited = ImGui::InputTextMultiline("##bond_note", s_noteBuf, sizeof s_noteBuf,
                                                              ImVec2(availW - 2.0f * scale, 74.0f * scale));
            const ImVec2 nb0 = ImGui::GetItemRectMin();
            const ImVec2 nb1 = ImGui::GetItemRectMax();
            const bool noteActive = ImGui::IsItemActive();
            ImGui::PopStyleColor(2);
            ImGui::PopStyleVar(3);
            if (noteEdited)
            {
                Bonds::SetNote(npc.charKey, s_noteBuf);
            }
            if (noteActive)
            {
                ImGui::GetWindowDrawList()->AddRect(nb0, nb1, IM_COL32(223, 194, 130, 235), 4.0f * scale, 0, 1.4f * scale);
            }
            else if (s_noteBuf[0] == '\0')
            {
                // Visual-only placeholder (never written to the buffer / saved note)
                ImGui::GetWindowDrawList()->AddText(ImVec2(nb0.x + 9.0f * scale, nb0.y + 7.0f * scale),
                                                    IM_COL32(150, 146, 136, 200), TR("Write here..."));
            }
        }
    } // anonymous namespace

    void ResetBondsTabState()
    {
        s_selCharKey          = 0;
        s_noteLoadedKey       = 0;
        s_noteBuf[0]          = '\0';
        s_cachedRewardsKey    = 0;
        s_cachedRewards.clear();
        s_cachedSkillTiers.clear();
        s_frameBagInv.clear();
        s_revealedGifts.clear();
        s_ceremonyFilter      = 0;
        s_poolEligibleCount   = 0;
        s_poolIneligibleCount = 0;
        s_cacheDirty          = true;
        s_reconcileSel        = true;
    }

    static void DrawBondsTabInner(float scale, ImFont* headFont, ImFont* smallFont)
    {
        Bonds::LoadCatalog();
        Bonds::SaveIfDirty(false); // flush debounced note edits
        s_frameBagInv = Bonds::CaptureBagInventory();

        const bool ptBr = IsPtBr();
        const bool spoilerMode = Bonds::SpoilerMode(); // decoupled from top-bar OR lock; top-bar pushes on toggle
        const bool showCounts  = Bonds::ShouldShowCounts(spoilerMode);
        const ImTextureID affTex  = IconsGetHudAffinityAtlas();
        const ImTextureID mgmtTex = IconsGetManagementAtlas();
        const float availW = ImGui::GetContentRegionAvail().x;
        const ImU32 goldAccent = ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kGoldChamp);

        // --- Header Row (title, exact counters, separated emerald live pill, decoupled emerald Spoiler Mode) ---
        {
            const ImVec2 hdrStart = ImGui::GetCursorScreenPos();
            if (headFont) ImGui::PushFont(headFont);
            const float headH = ImGui::GetTextLineHeight();
            ImGui::TextColored(ml::ui::Tokens::kGoldChamp, "%s", TR("Bonds"));
            if (headFont) ImGui::PopFont();
            const float afterTitleX = ImGui::GetItemRectMax().x;

            const Bonds::BondLiveSnapshot liveSum = Bonds::LiveSummary();
            if (smallFont) ImGui::PushFont(smallFont);
            const float smH = ImGui::GetTextLineHeight();
            const float smMidY = hdrStart.y + std::max(0.0f, (headH - smH) * 0.5f);
            float curX = afterTitleX + 12.0f * scale;

            // Exact order: Recruited: X/100 · In camp: Y/W · Met: Z/A  (Spoiler: Recruited: X/??? · In camp: Y/??? · Met: Z/???)
            {
                const int recNonComrade = Bonds::RecruitedNonComradeCount();
                const int inCamp        = Bonds::RecruitedWorkerCount();
                const int inCampTotal   = Bonds::VisibleWorkerCount(false, s_filter.showCheatOnly);
                const int metTotal      = Bonds::DiscoveredCount();
                const int namedTotal    = Bonds::VisibleAllNamedCount(false, s_filter.showCheatOnly);
                char hdrCntBuf[192];
                Bonds::FormatTopRowCounters(hdrCntBuf, sizeof hdrCntBuf,
                                            showCounts,
                                            TR("Recruited"), recNonComrade,
                                            TR("In camp"), inCamp, inCampTotal,
                                            TR("Met"), metTotal, namedTotal);
                ImGui::SetCursorScreenPos(ImVec2(curX, smMidY));
                ImGui::TextColored(ml::ui::Tokens::kMutedText, "%s", hdrCntBuf);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", TR("Recruited: hired workers (excludes Greymane Comrades).\nIn camp: combined workers + comrades roster (no double-counting).\nMet: unique NPCs met in your catalog."));
                curX = ImGui::GetItemRectMax().x + 14.0f * scale;
            }

            // Separated emerald live-sync status pill (zero counts when Spoiler Mode is active)
            char liveLbl[96];
            ImU32 liveDotCol = IM_COL32(148, 140, 124, 220);
            float livePulse = -1.0f;
            if (liveSum.status == Bonds::LiveSyncStatus::Active)
            {
                liveDotCol = IM_COL32(64, 214, 128, 255); // emerald
                livePulse = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 2.6f);
                if (showCounts && liveSum.matchedCount > 0)
                    std::snprintf(liveLbl, sizeof liveLbl, "%s · %d", TR("Live: active"), liveSum.matchedCount);
                else
                    std::snprintf(liveLbl, sizeof liveLbl, "%s", TR("Live: active"));
            }
            else if (liveSum.status == Bonds::LiveSyncStatus::WaitingSave)
            {
                liveDotCol = IM_COL32(216, 178, 98, 245);
                std::snprintf(liveLbl, sizeof liveLbl, "%s", TR("Live: waiting for save"));
            }
            else
            {
                liveDotCol = IM_COL32(148, 138, 124, 210);
                std::snprintf(liveLbl, sizeof liveLbl, "%s", TR("Live: unavailable"));
            }
            const float pillH = smH + 4.0f * scale;
            const float pillY = hdrStart.y + std::max(0.0f, (headH - pillH) * 0.5f);
            float pillW = 0.0f;
            DrawLiveMicroTag(ImGui::GetWindowDrawList(), ImVec2(curX, pillY), liveLbl, liveDotCol, scale, pillW, livePulse);
            ImGui::SetCursorScreenPos(ImVec2(curX, pillY));
            ImGui::Dummy(ImVec2(pillW, pillH));
            curX = curX + pillW + 8.0f * scale;

            // Right-aligned decoupled Spoiler Mode toggle (crisp emerald outline + subtle glow when active)
            char spChip[96];
            std::snprintf(spChip, sizeof spChip, "%s##bonds_spoiler_mode", TR("Spoiler Mode"));
            const float spW = MeasureCatalogButtonW(spChip, scale, 10.0f) + (spoilerMode ? 3.0f * scale : 0.0f);
            const float spH = std::max(smH + 6.0f * scale, 24.0f * scale);
            const float spY = hdrStart.y + std::max(0.0f, (headH - spH) * 0.5f);
            const float spX = hdrStart.x + availW - spW - 2.0f * scale;
            if (spX > curX)
                ImGui::SetCursorScreenPos(ImVec2(spX, spY));
            else
                ImGui::SetCursorScreenPos(ImVec2(curX, spY));
            if (DrawCatalogToggleChip(spChip, spoilerMode, IM_COL32(72, 216, 134, 235), scale, 10.0f, 24.0f))
            {
                Bonds::SetSpoilerMode(!spoilerMode);
                Bonds::SaveIfDirty(true);
                s_cacheDirty = true;
                s_reconcileSel = true;
            }
            if (spoilerMode)
            {
                ImDrawList* hdl = ImGui::GetWindowDrawList();
                const ImVec2 sb0 = ImGui::GetItemRectMin();
                const ImVec2 sb1 = ImGui::GetItemRectMax();
                hdl->AddRect(ImVec2(sb0.x - 1.0f, sb0.y - 1.0f), ImVec2(sb1.x + 1.0f, sb1.y + 1.0f),
                             IM_COL32(64, 214, 128, 62), 1.5f * scale, 0, 2.5f * scale);
                hdl->AddRect(sb0, sb1, IM_COL32(72, 216, 134, 232), 0.0f, 0, std::max(1.2f, 1.35f * scale));
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", TR("Hides unmet NPCs (except Favorites) and all catalog/Greymane counts. Top-bar Spoilers pushes its state here on toggle, but this button toggles independently."));
            if (smallFont) ImGui::PopFont();

            const float hdrBottom = std::max(hdrStart.y + headH, ImGui::GetItemRectMax().y) + 5.0f * scale;
            ImGui::SetCursorScreenPos(ImVec2(hdrStart.x, hdrBottom));
        }

        // --- Non-exclusive Category Tabs (+ Synergies + right-aligned Reset filters chip) ---
        {
            ImGui::PushID("bonds_subtabs");
            const ImVec2 tabRowStart = ImGui::GetCursorScreenPos();
            const float tabRowRight = tabRowStart.x + availW - 2.0f * scale;
            char tabAll[64], tabWork[64], tabNot[64], tabCom[64], tabShop[64], tabMar[64], tabOth[64], tabSyn[64];
            if (showCounts)
            {
                std::snprintf(tabAll,  sizeof tabAll,  "%s (%d)", TR("All"),          Bonds::VisibleAllNamedCount(false, s_filter.showCheatOnly));
                std::snprintf(tabWork, sizeof tabWork, "%s (%d)", TR("Workers"),      Bonds::VisibleWorkerCount(false, s_filter.showCheatOnly));
                std::snprintf(tabNot,  sizeof tabNot,  "%s (%d)", TR("Notables"),     Bonds::VisibleNotableCount(false, s_filter.showCheatOnly));
                std::snprintf(tabCom,  sizeof tabCom,  "%s (%d)", TR("Comrades"),     Bonds::VisibleComradeCount(false, s_filter.showCheatOnly));
                std::snprintf(tabShop, sizeof tabShop, "%s (%d)", TR("Shopkeepers"),  Bonds::VisibleShopkeeperCount(false, s_filter.showCheatOnly));
                std::snprintf(tabMar,  sizeof tabMar,  "%s (%d)", TR("Marriageable"), Bonds::VisibleMarriageableCount(false, s_filter.showCheatOnly));
                std::snprintf(tabOth,  sizeof tabOth,  "%s (%d)", ptBr ? "Outros" : "Other", Bonds::VisibleOtherCount(false, s_filter.showCheatOnly));
                std::snprintf(tabSyn,  sizeof tabSyn,  "%s (%d)", TR("Synergies"),    Bonds::VisibleSynergyCount(false));
            }
            else
            {
                // Spoiler Mode: never display ANY total or category counts (including Greymane/worker counts)
                std::snprintf(tabAll,  sizeof tabAll,  "%s", TR("All"));
                std::snprintf(tabWork, sizeof tabWork, "%s", TR("Workers"));
                std::snprintf(tabNot,  sizeof tabNot,  "%s", TR("Notables"));
                std::snprintf(tabCom,  sizeof tabCom,  "%s", TR("Comrades"));
                std::snprintf(tabShop, sizeof tabShop, "%s", TR("Shopkeepers"));
                std::snprintf(tabMar,  sizeof tabMar,  "%s", TR("Marriageable"));
                std::snprintf(tabOth,  sizeof tabOth,  "%s", ptBr ? "Outros" : "Other");
                std::snprintf(tabSyn,  sizeof tabSyn,  "%s", TR("Synergies"));
            }

            const struct { Bonds::BondSubTab tab; const char* label; } kTabs[8] = {
                { Bonds::BondSubTab::All,          tabAll  },
                { Bonds::BondSubTab::Workers,      tabWork },
                { Bonds::BondSubTab::Notables,     tabNot  },
                { Bonds::BondSubTab::Comrades,     tabCom  },
                { Bonds::BondSubTab::Shopkeepers,  tabShop },
                { Bonds::BondSubTab::Marriageable, tabMar  },
                { Bonds::BondSubTab::Other,        tabOth  },
                { Bonds::BondSubTab::Synergies,    tabSyn  },
            };
            for (int i = 0; i < 8; ++i)
            {
                if (i > 0)
                    WrapSameLine(MeasureCatalogButtonW(kTabs[i].label, scale, 9.0f) + 2.0f * scale, 5.0f * scale, tabRowRight);
                if (DrawCatalogActionButton(kTabs[i].label, s_filter.subTab == kTabs[i].tab,
                                            scale, 9.0f, 26.0f))
                {
                    if (s_filter.subTab != kTabs[i].tab)
                    {
                        s_filter.subTab = kTabs[i].tab;
                        s_cacheDirty = true;
                        s_reconcileSel = true;
                    }
                }
                if (ImGui::IsItemHovered() && i > 0)
                {
                    const char* tip = (i == 1)
                        ? TR("Workers: NPCs you can hire or recruit as camp workers, plus Greymane Comrades (camp skills and worker roles). Marriageable workers cannot be married while employed.")
                        : (i == 2)
                        ? TR("Notables: key named NPCs with special Notable buffs/effects or unique Trust gifts, including the 7 Hybrid Worker + Notable NPCs.")
                        : (i == 3)
                        ? (ptBr ? "Companheiros: Jubas Cinzentas e aliados nativos da facção." : "Comrades: Greymane Comrades and allied Greymane faction members.")
                        : (i == 4)
                        ? TR("Active store vendors. Opening a shop does not count as greeting or raise Trust.")
                        : (i == 5)
                        ? TR("Shows marriageable NPCs (Affinity 100 or unique romance arc). Note: employing a marriageable worker blocks marriage until you release them.")
                        : (i == 6)
                        ? (ptBr ? "Outros: NPCs nomeados fora de Trabalhadores, Notáveis, Companheiros, Comerciantes ou Casáveis." : "Other: named NPCs outside Workers, Notables, Comrades, Shopkeepers, and Marriageable.")
                        : TR("Synergies: NPC pairs and relationships that grant bonuses or cause conflicts when placed or recruited together.");
                    ImGui::SetTooltip("%s", tip);
                }
            }

            const bool hasActiveFilters = (!s_filter.query.empty() || s_filter.onlyMarriageable ||
                                           s_filter.onlyHybrids || s_filter.metFilter != 0 ||
                                           s_filter.recruitFilter != 0 || s_filter.onlyFavorites ||
                                           s_filter.hideMaxTrust || s_filter.onlyShopkeepers ||
                                           s_ceremonyFilter != 0 ||
                                           s_filter.trustGiftFilter != 0 || !s_filter.regionEn.empty() ||
                                           !s_filter.showCheatOnly || s_filter.onlyCheatOnly || s_filter.workerSubFilter != 0 ||
                                           !s_filter.disciplineEn.empty() || s_filter.skillTierFilter != 0 ||
                                           s_filter.notableSubFilter != 0 || s_filter.synergyRelFilter != 0);
            if (hasActiveFilters)
            {
                if (smallFont) ImGui::PushFont(smallFont);
                char rstLbl[64];
                std::snprintf(rstLbl, sizeof rstLbl, "%s##bonds_reset_filters", TR("Reset filters"));
                const float rstW = MeasureCatalogButtonW(rstLbl, scale, 9.0f);
                const float rstX = tabRowStart.x + availW - rstW - 2.0f * scale;
                if (rstX > ImGui::GetItemRectMax().x + 8.0f * scale)
                {
                    ImGui::SameLine(0.0f, 0.0f);
                    ImGui::SetCursorScreenPos(ImVec2(rstX, ImGui::GetItemRectMin().y + 1.0f * scale));
                }
                else
                {
                    ImGui::SameLine(0.0f, 8.0f * scale);
                }
                if (DrawCatalogToggleChip(rstLbl, false, IM_COL32(196, 86, 86, 235), scale, 9.0f, 24.0f, true))
                {
                    s_searchBuf[0]            = '\0';
                    s_filter.query.clear();
                    s_filter.onlyMarriageable = false;
                    s_filter.onlyHybrids      = false;
                    s_filter.metFilter        = 0;
                    s_filter.recruitFilter    = 0;
                    s_filter.onlyFavorites    = false;
                    s_filter.hideMaxTrust     = false;
                    s_filter.onlyShopkeepers  = false;
                    s_ceremonyFilter          = 0;
                    s_filter.trustGiftFilter  = 0;
                    s_filter.regionEn.clear();
                    s_filter.showCheatOnly    = true;
                    s_filter.onlyCheatOnly    = false;
                    s_filter.workerSubFilter  = 0;
                    s_filter.disciplineEn.clear();
                    s_filter.skillTierFilter  = 0;
                    s_filter.notableSubFilter = 0;
                    s_filter.synergyRelFilter = 0;
                    s_cacheDirty              = true;
                    s_reconcileSel            = true;
                }
                if (smallFont) ImGui::PopFont();
            }
            ImGui::PopID();
        }

        // --- Search (dynamically aligned to Filter Row 1 right edge, e.g. Hide Max Trust / Ocultar Conf. Máx.) ---
        static float s_bondsFilterRow1Span = 0.0f;
        ImGui::Dummy(ImVec2(0.0f, 3.0f * scale));
        const float fallbackSearchW = std::max(220.0f * scale, std::floor(availW * 0.50f));
        const float rawSearchW = (s_bondsFilterRow1Span > 120.0f * scale) ? s_bondsFilterRow1Span : fallbackSearchW;
        const float searchW = std::clamp(std::floor(rawSearchW), std::min(availW, 220.0f * scale), availW);
        if (DrawCatalogSearchBar("##bonds_search", "##bonds_search_clr",
                                 TR("Search NPC, region, faction, skill, buff or gift..."),
                                 s_searchBuf, sizeof s_searchBuf, searchW, scale))
        {
            s_filter.query = s_searchBuf;
            s_cacheDirty = true;
            s_reconcileSel = true;
        }

        ImGui::Dummy(ImVec2(0.0f, 3.0f * scale));
        {
            ImGui::PushID("bonds_top_filters");
            if (smallFont) ImGui::PushFont(smallFont);
            const float rowStartX = ImGui::GetCursorScreenPos().x;
            const float rowRight  = rowStartX + availW - 2.0f * scale;
            const float chipGap   = 5.0f * scale;
            float row1BaseY = -1.0f;
            float row1MaxX  = rowStartX;
            auto trackRow1Right = [&]() {
                const ImVec2 rmin = ImGui::GetItemRectMin();
                const ImVec2 rmax = ImGui::GetItemRectMax();
                if (row1BaseY < 0.0f) row1BaseY = rmin.y;
                if (rmin.y <= row1BaseY + 4.0f * scale)
                    row1MaxX = std::max(row1MaxX, rmax.x);
            };

            const bool showMarChip = (s_filter.subTab == Bonds::BondSubTab::Workers ||
                                      s_filter.subTab == Bonds::BondSubTab::Shopkeepers);
            if (!showMarChip && s_filter.onlyMarriageable)
            {
                s_filter.onlyMarriageable = false;
                s_cacheDirty = true;
                s_reconcileSel = true;
            }
            if (s_filter.onlyShopkeepers)
            {
                s_filter.onlyShopkeepers = false;
                s_cacheDirty = true;
                s_reconcileSel = true;
            }
            if (showMarChip)
            {
                bool prevMar = s_filter.onlyMarriageable;
                DrawMarriageFilterChip(s_filter.onlyMarriageable, scale);
                trackRow1Right();
                if (s_filter.onlyMarriageable != prevMar)
                {
                    s_cacheDirty = true;
                    s_reconcileSel = true;
                }
            }

            if (s_filter.subTab != Bonds::BondSubTab::Synergies)
            {
                char metLbl[48];
                std::snprintf(metLbl, sizeof metLbl, "%s##bonds_met", TR("Met"));
                if (showMarChip)
                    WrapSameLine(MeasureCatalogButtonW(metLbl, scale, 9.0f) + 3.0f * scale, chipGap, rowRight);
                if (DrawCatalogToggleChip(metLbl, s_filter.metFilter == 1,
                                          IM_COL32(138, 184, 152, 235), scale, 9.0f, 24.0f))
                {
                    s_filter.metFilter = (s_filter.metFilter == 1) ? 0 : 1;
                    s_cacheDirty = true;
                    s_reconcileSel = true;
                }
                trackRow1Right();

                if (!spoilerMode)
                {
                    char unmetLbl[48];
                    std::snprintf(unmetLbl, sizeof unmetLbl, "%s##bonds_unmet", TR("Not met"));
                    WrapSameLine(MeasureCatalogButtonW(unmetLbl, scale, 9.0f) + 3.0f * scale, chipGap, rowRight);
                    if (DrawCatalogToggleChip(unmetLbl, s_filter.metFilter == 2,
                                              IM_COL32(174, 156, 122, 230), scale, 9.0f, 24.0f))
                    {
                        s_filter.metFilter = (s_filter.metFilter == 2) ? 0 : 2;
                        s_cacheDirty = true;
                        s_reconcileSel = true;
                    }
                    trackRow1Right();
                }

                WrapSameLine(MeasureCatalogButtonW(TR("Recruited"), scale, 9.0f) + 3.0f * scale, chipGap, rowRight);
                if (DrawCatalogToggleChip(TR("Recruited"), s_filter.recruitFilter == 1,
                                          IM_COL32(94, 156, 118, 240), scale, 9.0f, 24.0f))
                {
                    s_filter.recruitFilter = (s_filter.recruitFilter == 1) ? 0 : 1;
                    s_cacheDirty = true;
                    s_reconcileSel = true;
                }
                trackRow1Right();

                {
                    char unrecLbl[48];
                    std::snprintf(unrecLbl, sizeof unrecLbl, "%s##bonds_unrecruited", ptBr ? "Não recrutados" : "Unrecruited");
                    WrapSameLine(MeasureCatalogButtonW(unrecLbl, scale, 9.0f) + 3.0f * scale, chipGap, rowRight);
                    if (DrawCatalogToggleChip(unrecLbl, s_filter.recruitFilter == 2,
                                              IM_COL32(196, 154, 96, 235), scale, 9.0f, 24.0f))
                    {
                        s_filter.recruitFilter = (s_filter.recruitFilter == 2) ? 0 : 2;
                        s_cacheDirty = true;
                        s_reconcileSel = true;
                    }
                    trackRow1Right();
                }
            }

            WrapSameLine(MeasureCatalogButtonW(TR("Favorites"), scale, 9.0f) + 3.0f * scale, chipGap, rowRight);
            if (DrawCatalogToggleChip(TR("Favorites"), s_filter.onlyFavorites,
                                      IM_COL32(236, 196, 102, 245), scale, 9.0f, 24.0f))
            {
                s_filter.onlyFavorites = !s_filter.onlyFavorites;
                s_cacheDirty = true;
                s_reconcileSel = true;
            }
            trackRow1Right();

            if (s_filter.subTab != Bonds::BondSubTab::Synergies)
            {
                char hmtLbl[64];
                std::snprintf(hmtLbl, sizeof hmtLbl, "%s##bonds_hide_max_trust", TR("Hide Max Trust"));
                WrapSameLine(MeasureCatalogButtonW(hmtLbl, scale, 9.0f) + 3.0f * scale, chipGap, rowRight);
                if (DrawCatalogToggleChip(hmtLbl, s_filter.hideMaxTrust,
                                          IM_COL32(128, 196, 154, 240), scale, 9.0f, 24.0f))
                {
                    s_filter.hideMaxTrust = !s_filter.hideMaxTrust;
                    s_cacheDirty = true;
                    s_reconcileSel = true;
                }
                trackRow1Right();
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", TR("Hides NPCs at Trust 100+. Keeps NPCs below 100, unmet NPCs, and romanced NPCs on Affinity visible."));
            }

            if (row1MaxX > rowStartX + 40.0f * scale)
                s_bondsFilterRow1Span = row1MaxX - rowStartX;

            if (s_filter.subTab != Bonds::BondSubTab::Synergies)
            {
                ImGui::Dummy(ImVec2(0.0f, 3.0f * scale));

                // Ceremony Pool (Trust 50+) filter / counter on its own row (counts hidden in Spoiler Mode)
                char poolLbl[80];
                if (showCounts)
                    std::snprintf(poolLbl, sizeof poolLbl, "%s (%d/%d)##bonds_pool50",
                                  TR("Festival 50+"), s_poolEligibleCount, s_poolIneligibleCount);
                else
                    std::snprintf(poolLbl, sizeof poolLbl, "%s##bonds_pool50", TR("Festival 50+"));
                if (DrawCatalogToggleChip(poolLbl, s_ceremonyFilter != 0,
                                          IM_COL32(224, 168, 98, 240), scale, 9.0f, 24.0f))
                {
                    s_ceremonyFilter = (s_ceremonyFilter == 0) ? 1 : 0;
                    s_cacheDirty = true;
                    s_reconcileSel = true;
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", TR("Festival Pool (Trust 50+): shows Eligible / Ineligible counts and filters NPCs at 50+ Trust. Counts stay hidden in Spoiler Mode."));

                if (s_ceremonyFilter != 0)
                {
                    char elLbl[64], inLbl[64];
                    const char* unrecLbl = ptBr ? "Irrecrutável" : "Unrecruitable";
                    if (showCounts)
                    {
                        std::snprintf(elLbl, sizeof elLbl, "%s (%d)##bonds_pool_el", TR("Eligible"), s_poolEligibleCount);
                        std::snprintf(inLbl, sizeof inLbl, "%s (%d)##bonds_pool_in", unrecLbl, s_poolIneligibleCount);
                    }
                    else
                    {
                        std::snprintf(elLbl, sizeof elLbl, "%s##bonds_pool_el", TR("Eligible"));
                        std::snprintf(inLbl, sizeof inLbl, "%s##bonds_pool_in", unrecLbl);
                    }
                    WrapSameLine(MeasureCatalogButtonW(elLbl, scale, 8.0f) + 3.0f * scale, 4.0f * scale, rowRight);
                    if (DrawCatalogToggleChip(elLbl, s_ceremonyFilter == 2,
                                              IM_COL32(118, 198, 142, 240), scale, 8.0f, 24.0f))
                    {
                        s_ceremonyFilter = (s_ceremonyFilter == 2) ? 1 : 2;
                        s_cacheDirty = true;
                        s_reconcileSel = true;
                    }
                    WrapSameLine(MeasureCatalogButtonW(inLbl, scale, 8.0f) + 3.0f * scale, 4.0f * scale, rowRight);
                    if (DrawCatalogToggleChip(inLbl, s_ceremonyFilter == 3,
                                              IM_COL32(214, 122, 98, 240), scale, 8.0f, 24.0f))
                    {
                        s_ceremonyFilter = (s_ceremonyFilter == 3) ? 1 : 3;
                        s_cacheDirty = true;
                        s_reconcileSel = true;
                    }
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("%s", ptBr ? "Visita o Festival, mas não pode ser recrutada" : "Will visit the Festival, but cannot be recruited");
                }
            }
            if (smallFont) ImGui::PopFont();
            ImGui::PopID();
        }

        // --- Option 3 Filter Row: All Regions dropdown -> Has Trust Gift (+ kind sub-pills) -> Show Cheat-Only ---
        if (s_filter.subTab != Bonds::BondSubTab::Synergies)
        {
            ImGui::PushID("bonds_opt3_filters");
            ImGui::Dummy(ImVec2(0.0f, 2.0f * scale));
            if (smallFont) ImGui::PushFont(smallFont);

            // 1) Region dropdown (exact Armas/Armaduras DrawObsidianDoubleFrame + popup styling)
            const float regW = std::min(176.0f * scale, std::max(122.0f * scale, ImGui::GetContentRegionAvail().x * 0.40f));
            const float regH = 24.0f * scale;
            const bool regActive = !s_filter.regionEn.empty();
            const char* regPreview = regActive ? RegionOptionDisplay(s_filter.regionEn, ptBr) : TR("All Regions");
            {
                const bool regOpen = ImGui::IsPopupOpen("##bond_region_popup");
                if (ImGui::InvisibleButton("##bond_region", ImVec2(regW, regH)))
                    ImGui::OpenPopup("##bond_region_popup");
                const bool regHov = ImGui::IsItemHovered();
                const ImVec2 regP0 = ImGui::GetItemRectMin();
                const ImVec2 regP1 = ImGui::GetItemRectMax();
                ImDrawList* cdl = ImGui::GetWindowDrawList();
                ml::ui::Widgets::DrawObsidianDoubleFrame(cdl, regP0, regP1, regHov || regOpen || regActive, scale);
                ImFont* cbFont = ImGui::GetFont();
                const float cbFontSz = ImGui::GetFontSize();
                cdl->PushClipRect(ImVec2(regP0.x + 2.0f * scale, regP0.y),
                                  ImVec2(regP1.x - 20.0f * scale, regP1.y), true);
                cdl->AddText(cbFont, cbFontSz,
                             ImVec2(regP0.x + 10.0f * scale, regP0.y + (regH - cbFontSz) * 0.5f),
                             (regHov || regOpen || regActive) ? IM_COL32(223, 196, 140, 255) : IM_COL32(216, 200, 168, 255),
                             regPreview);
                cdl->PopClipRect();
                {
                    const float cx = regP1.x - 11.0f * scale;
                    const float cy = (regP0.y + regP1.y) * 0.5f;
                    const float sz = 3.2f * scale;
                    cdl->AddTriangleFilled(ImVec2(cx - sz, cy - sz * 0.45f),
                                           ImVec2(cx + sz, cy - sz * 0.45f),
                                           ImVec2(cx, cy + sz * 0.65f),
                                           IM_COL32(200, 185, 155, 255));
                }

                ImGui::SetNextWindowPos(ImVec2(regP0.x, regP1.y + 3.0f * scale), ImGuiCond_Appearing);
                ImGui::SetNextWindowSizeConstraints(ImVec2(std::max(regW, 176.0f * scale), 0.0f), ImVec2(280.0f * scale, 260.0f * scale));
                ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.0f * scale);
                ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 2.0f * scale);
                ImGui::PushStyleColor(ImGuiCol_PopupBg, IM_COL32(19, 22, 29, 252)); // #13161D
                ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(138, 109, 59, 255)); // #8A6D3B
                if (ImGui::BeginPopup("##bond_region_popup"))
                {
                    ImGui::PushStyleColor(ImGuiCol_Text, s_filter.regionEn.empty() ? IM_COL32(223, 196, 140, 255) : IM_COL32(234, 227, 210, 255));
                    if (ImGui::Selectable(TR("All Regions"), s_filter.regionEn.empty()))
                    {
                        s_filter.regionEn.clear();
                        s_cacheDirty = true;
                        s_reconcileSel = true;
                    }
                    ImGui::PopStyleColor();
                    for (const auto& ro : s_cachedRegions)
                    {
                        const char* disp = (ptBr && !ro.regionPtBr.empty()) ? ro.regionPtBr.c_str() : ro.regionEn.c_str();
                        char itemBuf[128];
                        if (showCounts)
                            std::snprintf(itemBuf, sizeof itemBuf, "%s (%d)##reg_%s", disp, ro.count, ro.regionEn.c_str());
                        else
                            std::snprintf(itemBuf, sizeof itemBuf, "%s##reg_%s", disp, ro.regionEn.c_str());
                        const bool sel = (s_filter.regionEn == ro.regionEn);
                        ImGui::PushStyleColor(ImGuiCol_Text, sel ? IM_COL32(223, 196, 140, 255) : IM_COL32(234, 227, 210, 255));
                        if (ImGui::Selectable(itemBuf, sel))
                        {
                            s_filter.regionEn = ro.regionEn;
                            s_cacheDirty = true;
                            s_reconcileSel = true;
                        }
                        ImGui::PopStyleColor();
                    }
                    ImGui::EndPopup();
                }
                ImGui::PopStyleColor(2);
                ImGui::PopStyleVar(2);
            }

            const float row2Right = ImGui::GetCursorScreenPos().x + availW - 2.0f * scale;
            // 2) Has Trust Gift (+ kind sub-pills)
            char giftLbl[64];
            std::snprintf(giftLbl, sizeof giftLbl, "%s##bonds_has_trust_gift", TR("Has Trust Gift"));
            WrapSameLine(MeasureCatalogButtonW(giftLbl, scale, 9.0f) + 3.0f * scale, 6.0f * scale, row2Right);
            if (DrawCatalogToggleChip(giftLbl, s_filter.trustGiftFilter != 0,
                                      IM_COL32(216, 185, 121, 245), scale, 9.0f, 24.0f))
            {
                s_filter.trustGiftFilter = (s_filter.trustGiftFilter == 0) ? 1 : 0;
                s_cacheDirty = true;
                s_reconcileSel = true;
            }

            if (s_filter.trustGiftFilter != 0)
            {
                const struct { int id; const char* lbl; ImU32 col; } kGiftSub[3] = {
                    { 2, TR("Unique 100%"), IM_COL32(234, 196, 108, 245) },
                    { 3, TR("Witch Pool"),  IM_COL32(214, 126, 118, 240) },
                    { 4, TR("Class Pool"),  IM_COL32(142, 168, 178, 235) },
                };
                for (int gi = 0; gi < 3; ++gi)
                {
                    char subLbl[64];
                    std::snprintf(subLbl, sizeof subLbl, "%s##bonds_tg_%d", kGiftSub[gi].lbl, kGiftSub[gi].id);
                    WrapSameLine(MeasureCatalogButtonW(subLbl, scale, 8.0f) + 3.0f * scale, 4.0f * scale, row2Right);
                    if (DrawCatalogToggleChip(subLbl, s_filter.trustGiftFilter == kGiftSub[gi].id,
                                              kGiftSub[gi].col, scale, 8.0f, 24.0f))
                    {
                        s_filter.trustGiftFilter = (s_filter.trustGiftFilter == kGiftSub[gi].id) ? 1 : kGiftSub[gi].id;
                        s_cacheDirty = true;
                        s_reconcileSel = true;
                    }
                }
            }

            // 3) Show Missable/Quest: ADDITIVE toggle (default ON; turning OFF hides unmet/unfavorited Missable/Quest NPCs)
            char cheatLbl[64];
            std::snprintf(cheatLbl, sizeof cheatLbl, "%s##bonds_show_cheat_only", TR("Show Missable/Quest"));
            WrapSameLine(MeasureCatalogButtonW(cheatLbl, scale, 9.0f) + 3.0f * scale, 6.0f * scale, row2Right);
            if (DrawCatalogToggleChip(cheatLbl, s_filter.showCheatOnly,
                                      IM_COL32(214, 92, 94, 245), scale, 9.0f, 24.0f))
            {
                s_filter.showCheatOnly = !s_filter.showCheatOnly;
                s_filter.onlyCheatOnly = false;
                s_cacheDirty = true;
                s_reconcileSel = true;
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", ptBr
                    ? "Ativado (padrão): exibe NPCs Perdíveis/Missão junto aos demais (elegíveis para o Festival 50+, como Lola, Alderwick, Vera, Rosa). Desative para ocultar NPCs Perdíveis/Missão não encontrados/favoritados."
                    : "ON (default): includes Missable/Quest NPCs alongside everyone else (eligible for Festival 50+, such as Lola, Alderwick, Vera, Rosa). Turn OFF to hide unmet/unfavorited Missable/Quest NPCs.");

            if (smallFont) ImGui::PopFont();
            ImGui::PopID();
        }

        // --- Context-specific Sub-filters ---
        if (s_filter.subTab == Bonds::BondSubTab::Workers)
        {
            ImGui::PushID("bonds_worker_filters");
            ImGui::Dummy(ImVec2(0.0f, 2.0f * scale));
            if (smallFont) ImGui::PushFont(smallFont);
            const char* wLabels[4] = { TR("All Workers"), TR("Employable"), TR("Skill Workers"), TR("Comrades") };
            for (int i = 0; i < 4; ++i)
            {
                if (i > 0) ImGui::SameLine(0.0f, 4.0f * scale);
                if (DrawCatalogToggleChip(wLabels[i], s_filter.workerSubFilter == i,
                                          goldAccent, scale, 8.0f, 22.0f))
                {
                    s_filter.workerSubFilter = i;
                    s_cacheDirty = true;
                    s_reconcileSel = true;
                }
            }
            ImGui::SameLine(0.0f, 8.0f * scale);
            {
                const float discW = std::min(190.0f * scale, std::max(120.0f * scale, ImGui::GetContentRegionAvail().x));
                const float discH = 22.0f * scale;
                const bool discActive = !s_filter.disciplineEn.empty();
                const char* discPreview = discActive ? DisciplineDisplay(s_filter.disciplineEn, ptBr) : TR("All Disciplines");
                const bool discOpen = ImGui::IsPopupOpen("##bond_disc_popup");
                if (ImGui::InvisibleButton("##bond_disc", ImVec2(discW, discH)))
                    ImGui::OpenPopup("##bond_disc_popup");
                const bool discHov = ImGui::IsItemHovered();
                const ImVec2 dP0 = ImGui::GetItemRectMin();
                const ImVec2 dP1 = ImGui::GetItemRectMax();
                ImDrawList* ddl = ImGui::GetWindowDrawList();
                ml::ui::Widgets::DrawObsidianDoubleFrame(ddl, dP0, dP1, discHov || discOpen || discActive, scale);
                ImFont* dFont = ImGui::GetFont();
                const float dFontSz = ImGui::GetFontSize();
                ddl->PushClipRect(ImVec2(dP0.x + 2.0f * scale, dP0.y),
                                  ImVec2(dP1.x - 20.0f * scale, dP1.y), true);
                ddl->AddText(dFont, dFontSz,
                             ImVec2(dP0.x + 10.0f * scale, dP0.y + (discH - dFontSz) * 0.5f),
                             (discHov || discOpen || discActive) ? IM_COL32(223, 196, 140, 255) : IM_COL32(216, 200, 168, 255),
                             discPreview);
                ddl->PopClipRect();
                {
                    const float cx = dP1.x - 11.0f * scale;
                    const float cy = (dP0.y + dP1.y) * 0.5f;
                    const float sz = 3.2f * scale;
                    ddl->AddTriangleFilled(ImVec2(cx - sz, cy - sz * 0.45f),
                                           ImVec2(cx + sz, cy - sz * 0.45f),
                                           ImVec2(cx, cy + sz * 0.65f),
                                           IM_COL32(200, 185, 155, 255));
                }

                ImGui::SetNextWindowPos(ImVec2(dP0.x, dP1.y + 3.0f * scale), ImGuiCond_Appearing);
                ImGui::SetNextWindowSizeConstraints(ImVec2(std::max(discW, 176.0f * scale), 0.0f), ImVec2(280.0f * scale, 260.0f * scale));
                ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.0f * scale);
                ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 2.0f * scale);
                ImGui::PushStyleColor(ImGuiCol_PopupBg, IM_COL32(19, 22, 29, 252)); // #13161D
                ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(138, 109, 59, 255)); // #8A6D3B
                if (ImGui::BeginPopup("##bond_disc_popup"))
                {
                    ImGui::PushStyleColor(ImGuiCol_Text, s_filter.disciplineEn.empty() ? IM_COL32(223, 196, 140, 255) : IM_COL32(234, 227, 210, 255));
                    if (ImGui::Selectable(TR("All Disciplines"), s_filter.disciplineEn.empty()))
                    {
                        s_filter.disciplineEn.clear();
                        s_cacheDirty = true;
                        s_reconcileSel = true;
                    }
                    ImGui::PopStyleColor();
                    for (const std::string& d : Bonds::WorkerDisciplines())
                    {
                        const bool sel = (s_filter.disciplineEn == d);
                        ImGui::PushStyleColor(ImGuiCol_Text, sel ? IM_COL32(223, 196, 140, 255) : IM_COL32(234, 227, 210, 255));
                        if (ImGui::Selectable(DisciplineDisplay(d, ptBr), sel))
                        {
                            s_filter.disciplineEn = d;
                            s_cacheDirty = true;
                            s_reconcileSel = true;
                        }
                        ImGui::PopStyleColor();
                    }
                    ImGui::EndPopup();
                }
                ImGui::PopStyleColor(2);
                ImGui::PopStyleVar(2);
            }
            if (smallFont) ImGui::PopFont();
            ImGui::PopID();
        }
        else if (s_filter.subTab == Bonds::BondSubTab::Notables)
        {
            ImGui::PushID("bonds_notable_filters");
            ImGui::Dummy(ImVec2(0.0f, 2.0f * scale));
            if (smallFont) ImGui::PushFont(smallFont);
            const char* nLabels[3] = { TR("All Notables"), TR("Timed Buffs"), TR("Instant Gifts") };
            for (int i = 0; i < 3; ++i)
            {
                if (i > 0) ImGui::SameLine(0.0f, 4.0f * scale);
                if (DrawCatalogToggleChip(nLabels[i], s_filter.notableSubFilter == i, goldAccent, scale, 8.0f, 22.0f))
                {
                    s_filter.notableSubFilter = i;
                    s_cacheDirty = true;
                    s_reconcileSel = true;
                }
            }
            if (smallFont) ImGui::PopFont();
            ImGui::PopID();
        }

        // Compact Skill Rank/Tier filter (strictly hides options with 0 NPCs in the active category)
        if (s_filter.subTab != Bonds::BondSubTab::Synergies && !s_cachedSkillTiers.empty())
        {
            ImGui::PushID("bonds_rank_filters");
            ImGui::Dummy(ImVec2(0.0f, 2.0f * scale));
            if (smallFont) ImGui::PushFont(smallFont);
            const float rankRowRight = ImGui::GetCursorScreenPos().x + availW - 2.0f * scale;
            for (size_t ri = 0; ri < s_cachedSkillTiers.size(); ++ri)
            {
                const int tier  = s_cachedSkillTiers[ri].first;
                const int count = s_cachedSkillTiers[ri].second;
                if (count <= 0) continue;
                const char* rom = RomanTier(tier);
                char rLbl[64];
                if (showCounts)
                {
                    if (rom[0])
                        std::snprintf(rLbl, sizeof rLbl, "%s %s (%d)##bonds_tier_%d", TR("Rank"), rom, count, tier);
                    else
                        std::snprintf(rLbl, sizeof rLbl, "%s %d (%d)##bonds_tier_%d", TR("Rank"), tier, count, tier);
                }
                else
                {
                    if (rom[0])
                        std::snprintf(rLbl, sizeof rLbl, "%s %s##bonds_tier_%d", TR("Rank"), rom, tier);
                    else
                        std::snprintf(rLbl, sizeof rLbl, "%s %d##bonds_tier_%d", TR("Rank"), tier, tier);
                }
                if (ri > 0)
                    WrapSameLine(MeasureCatalogButtonW(rLbl, scale, 8.0f) + 3.0f * scale, 4.0f * scale, rankRowRight);
                if (DrawCatalogToggleChip(rLbl, s_filter.skillTierFilter == tier, goldAccent, scale, 8.0f, 22.0f))
                {
                    s_filter.skillTierFilter = (s_filter.skillTierFilter == tier) ? 0 : tier;
                    s_cacheDirty = true;
                    s_reconcileSel = true;
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", TR("Filter by worker skill rank (hides ranks with 0 NPCs in this view). Also searchable by Roman or numeric rank."));
            }
            if (smallFont) ImGui::PopFont();
            ImGui::PopID();
        }
        else if (s_filter.subTab == Bonds::BondSubTab::Synergies)
        {
            ImGui::PushID("bonds_synergy_filters");
            ImGui::Dummy(ImVec2(0.0f, 2.0f * scale));
            if (smallFont) ImGui::PushFont(smallFont);
            char sAll[48], sFr[48], sHo[48];
            if (spoilerMode)
            {
                std::snprintf(sAll, sizeof sAll, "%s", TR("All"));
                std::snprintf(sFr,  sizeof sFr,  "%s", TR("Friendly"));
                std::snprintf(sHo,  sizeof sHo,  "%s", TR("Hostile"));
            }
            else
            {
                int cntFr = 0, cntHo = 0;
                for (const auto& s : Bonds::Synergies())
                {
                    if (s.relation == 0) ++cntFr; else ++cntHo;
                }
                std::snprintf(sAll, sizeof sAll, "%s [%d]", TR("All"),      cntFr + cntHo);
                std::snprintf(sFr,  sizeof sFr,  "%s [%d]", TR("Friendly"), cntFr);
                std::snprintf(sHo,  sizeof sHo,  "%s [%d]", TR("Hostile"),  cntHo);
            }
            const struct { int id; const char* lbl; ImU32 col; } kSynF[3] = {
                { 0, sAll, goldAccent },
                { 1, sFr,  IM_COL32(102, 178, 128, 240) },
                { 2, sHo,  IM_COL32(198, 76, 82, 240) },
            };
            for (int i = 0; i < 3; ++i)
            {
                if (i > 0) ImGui::SameLine(0.0f, 5.0f * scale);
                if (DrawCatalogToggleChip(kSynF[i].lbl, s_filter.synergyRelFilter == kSynF[i].id,
                                          kSynF[i].col, scale, 9.0f, 22.0f))
                {
                    s_filter.synergyRelFilter = kSynF[i].id;
                    s_cacheDirty = true;
                    s_reconcileSel = true;
                }
            }
            if (smallFont) ImGui::PopFont();
            ImGui::PopID();
        }

        ml::ui::Widgets::GradientDivider(scale, 4.0f);
        RefreshCacheIfNeeded(ptBr, spoilerMode);

        // Auto-select first visible NPC when nothing is selected or when a tab/filter
        // change removed the previously selected NPC from the visible list.
        if (s_reconcileSel || s_selCharKey == 0)
        {
            s_reconcileSel = false;
            if (!IsSelectionInCurrentList())
            {
                if (s_filter.subTab == Bonds::BondSubTab::Synergies)
                    SelectNpc(!s_cachedSynergies.empty() ? s_cachedSynergies[0]->npcA : 0u);
                else
                    SelectNpc(!s_cachedNpcs.empty() ? s_cachedNpcs[0]->charKey : 0u);
            }
        }

        // --- Master-Detail Split (~60% left list | ~40% right detail drawer) ---
        const float gap = 10.0f * scale;
        const float fullW = ImGui::GetContentRegionAvail().x;
        const float fullH = std::max(180.0f * scale, ImGui::GetContentRegionAvail().y);
        const float leftW = std::floor((fullW - gap) * 0.59f);
        const float rightW = std::max(240.0f * scale, fullW - leftW - gap);

        // LEFT PANE: List of NPC cards or Synergy rows
        ImGui::PushStyleColor(ImGuiCol_Border, ml::ui::Tokens::kHairline);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.045f, 0.052f, 0.066f, 0.58f));
        const bool listOpen = ImGui::BeginChild("##bonds_list", ImVec2(leftW, fullH), ImGuiChildFlags_Borders,
                                                ImGuiWindowFlags_AlwaysVerticalScrollbar);
        ImGui::PopStyleColor(2);
        if (listOpen)
        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float listW = std::max(180.0f * scale, ImGui::GetContentRegionAvail().x - 4.0f * scale);

            if (s_filter.subTab == Bonds::BondSubTab::Synergies)
            {
                if (s_cachedSynergies.empty())
                {
                    ml::ui::Widgets::DrawEmptyState(TR("No synergies match"), TR("Clear or adjust filters above."), headFont, scale);
                }
                else
                {
                    const float rowH = 44.0f * scale;
                    const float rowGap = 4.0f * scale;
                    ImGuiListClipper clip;
                    // Real row stride: rowH + rowGap + Dummy(1) + ItemSpacing.y (deterministic)
                    clip.Begin(static_cast<int>(s_cachedSynergies.size()), rowH + rowGap + 1.0f + ImGui::GetStyle().ItemSpacing.y);
                    while (clip.Step())
                    {
                        for (int idx = clip.DisplayStart; idx < clip.DisplayEnd; ++idx)
                        {
                            const Bonds::BondSynergy& syn = *s_cachedSynergies[idx];
                            const auto* npcA = Bonds::Find(syn.npcA);
                            const auto* npcB = Bonds::Find(syn.npcB);
                            const char* nameA = npcA ? PrimaryName(*npcA, ptBr) : "?";
                            const char* nameB = npcB ? PrimaryName(*npcB, ptBr) : "?";
                            const bool isFriendly = (syn.relation == 0);

                            ImGui::PushID(idx);
                            const ImVec2 r0 = ImGui::GetCursorScreenPos();
                            const ImVec2 r1(r0.x + listW, r0.y + rowH);
                            const ml::ui::Widgets::FrameMetrics fm = ml::ui::Widgets::ComputeBannerFrameMetrics(r0, r1, scale);
                            const bool eitherSel = (s_selCharKey == syn.npcA || s_selCharKey == syn.npcB);

                            ml::ui::Widgets::DrawTexturedObsidianPanorama(
                                dl, fm.bgMin, fm.bgMax, idx,
                                eitherSel ? IM_COL32(235, 224, 198, 235) : IM_COL32(205, 205, 212, 215), scale);
                            const ImU32 frameCol = isFriendly ? IM_COL32(118, 178, 134, eitherSel ? 225 : 130)
                                                              : IM_COL32(188, 82, 86, eitherSel ? 225 : 130);
                            ml::ui::Widgets::DrawWideBannerFrame(dl, r0, r1, frameCol, scale);

                            const float slotInsetX = std::max(fm.straightL + 5.0f * scale, 10.0f * scale);
                            const float slotInsetY = std::max(fm.straightT + 3.0f * scale, 7.0f * scale);
                            const float midW = 84.0f * scale;
                            const float sideBtnW = std::max(70.0f * scale, (listW - midW - slotInsetX * 2.0f - 8.0f * scale) * 0.5f);
                            const float btnY = r0.y + slotInsetY;
                            const float btnH = std::max(22.0f * scale, rowH - slotInsetY * 2.0f);

                            auto drawNpcSlot = [&](const char* idStr, uint32_t key, const char* nm, const Bonds::BondNpc* ptr, float x) {
                                ImGui::SetCursorScreenPos(ImVec2(x, btnY));
                                const bool sel = (s_selCharKey == key);
                                const bool clicked = ImGui::InvisibleButton(idStr, ImVec2(sideBtnW, btnH));
                                const bool hov = ImGui::IsItemHovered();
                                if (clicked) SelectNpc(key);
                                const ImVec2 b0(x, btnY);
                                const ImVec2 b1(x + sideBtnW, btnY + btnH);
                                const ImU32 bg = sel ? IM_COL32(58, 48, 28, 235)
                                               : hov ? IM_COL32(36, 38, 48, 225)
                                                     : IM_COL32(18, 20, 26, 205);
                                const ImU32 bd = sel ? IM_COL32(226, 192, 114, 235)
                                               : hov ? IM_COL32(172, 154, 118, 175)
                                                     : IM_COL32(98, 92, 80, 110);
                                dl->AddRectFilled(b0, b1, bg, 3.0f * scale);
                                dl->AddRect(b0, b1, bd, 3.0f * scale, 0, 1.0f);

                                const float cy = (b0.y + b1.y) * 0.5f;
                                float textX = b0.x + 6.0f * scale;

                                // Compact role medallion (16x16 obsidian + aged-gold)
                                if (ptr)
                                {
                                    const float ms = 16.0f * scale;
                                    const ImVec2 m0(textX, cy - ms * 0.5f);
                                    const ImVec2 m1(m0.x + ms, m0.y + ms);
                                    const ImU32 mBg = ptr->IsNotable()
                                        ? IM_COL32(46, 36, 18, 235)
                                        : (ptr->IsSynergyOnly() ? IM_COL32(26, 24, 30, 230) : IM_COL32(28, 26, 22, 235));
                                    const ImU32 mBd = ptr->IsNotable()
                                        ? IM_COL32(224, 186, 108, 220)
                                        : (ptr->IsWorker() ? IM_COL32(172, 146, 94, 195) : IM_COL32(128, 120, 136, 165));
                                    dl->AddRectFilled(m0, m1, mBg, 2.5f * scale);
                                    dl->AddRect(m0, m1, mBd, 2.5f * scale, 0, 1.0f);

                                    const ImVec2 i0(m0.x + 2.0f * scale, m0.y + 2.0f * scale);
                                    const ImVec2 i1(m1.x - 2.0f * scale, m1.y - 2.0f * scale);
                                    if (ptr->IsNotable() && mgmtTex)
                                    {
                                        DrawAtlasSprite(dl, mgmtTex, kUvNotableStarGold, i0, i1);
                                    }
                                    else if (ptr->IsWorker() && mgmtTex)
                                    {
                                        const AtlasRect* pr = nullptr;
                                        if (!ptr->skillKeys.empty())
                                        {
                                            if (const auto* sk = Bonds::FindSkill(ptr->skillKeys[0]))
                                                pr = ProfessionRectForDiscipline(sk->disciplineEn);
                                        }
                                        DrawAtlasSprite(dl, mgmtTex, pr ? *pr : kUvSkillHexTier[1], i0, i1,
                                                        IM_COL32(226, 206, 162, 240));
                                    }
                                    else if (ptr->IsSynergyOnly() && affTex)
                                    {
                                        DrawAtlasSprite(dl, affTex, kUvSynergyNetworkBadge, i0, i1,
                                                        IM_COL32(196, 188, 210, 220));
                                    }
                                    else
                                    {
                                        const ImVec2 mc((m0.x + m1.x) * 0.5f, (m0.y + m1.y) * 0.5f);
                                        dl->AddCircleFilled(mc, 2.6f * scale, mBd);
                                    }
                                    textX = m1.x + 5.0f * scale;
                                }

                                const bool hasMar = (ptr && ptr->marriageable > 0);
                                const float ringReserve = hasMar ? (19.0f * scale) : 0.0f;
                                const float clipRight = std::max(textX + 8.0f * scale, b1.x - 5.0f * scale - ringReserve);
                                const ImVec2 ts = ImGui::CalcTextSize(nm);
                                dl->PushClipRect(ImVec2(textX - 1.0f, b0.y), ImVec2(clipRight, b1.y), true);
                                dl->AddText(ImVec2(textX, b0.y + (btnH - ts.y) * 0.5f),
                                            (ptr && ptr->IsSynergyOnly()) ? IM_COL32(204, 196, 218, 240)
                                                                          : IM_COL32(236, 230, 218, 250),
                                            nm);
                                dl->PopClipRect();

                                // Inline gold marriageable rings (double-gold + heart for the 4 Witches)
                                if (hasMar)
                                {
                                    const float ringX = std::min(textX + ts.x + 9.0f * scale, b1.x - 11.0f * scale);
                                    DrawMarriageRings(dl, ImVec2(ringX, cy), 3.4f * scale, ptr->marriageable == 2, scale);
                                }
                            };

                            drawNpcSlot("##a", syn.npcA, nameA, npcA, r0.x + slotInsetX);

                            // Center relation label (singular, clean without angle brackets)
                            const float midX = r0.x + slotInsetX + sideBtnW + 4.0f * scale;
                            const float midY = r0.y + rowH * 0.5f;
                            const ImU32 relCol = isFriendly ? IM_COL32(154, 222, 172, 245) : IM_COL32(232, 118, 122, 245);
                            const char* relTxt = isFriendly
                                ? TrCtx("Friendly#singular", TR("Friendly"))
                                : TrCtx("Hostile#singular", TR("Hostile"));
                            const ImVec2 rts = ImGui::CalcTextSize(relTxt);
                            dl->AddText(ImVec2(midX + (midW - rts.x) * 0.5f, midY - rts.y * 0.5f), relCol, relTxt);

                            drawNpcSlot("##b", syn.npcB, nameB, npcB, r1.x - slotInsetX - sideBtnW);

                            ImGui::SetCursorScreenPos(ImVec2(r0.x, r1.y + rowGap));
                            ImGui::Dummy(ImVec2(listW, 1.0f));
                            ImGui::PopID();
                        }
                    }
                }
            }
            else
            {
                if (s_cachedNpcs.empty())
                {
                    ml::ui::Widgets::DrawEmptyState(
                        TR("No bonds match"),
                        spoilerMode ? TR("Meet NPCs in-game, favorite them, or disable Spoiler Mode.")
                                    : TR("Clear or adjust filters above."),
                        headFont, scale);
                }
                else
                {
                    // Deterministic layout: exactly ONE item per card (InvisibleButton) and a fixed
                    // ItemSpacing.y, so clipper stride == real stride and GetScrollMaxY() never oscillates.
                    const float cardH = 92.0f * scale;
                    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 6.0f * scale));
                    const float stride = cardH + ImGui::GetStyle().ItemSpacing.y;
                    ImGuiListClipper clip;
                    clip.Begin(static_cast<int>(s_cachedNpcs.size()), stride);
                    while (clip.Step())
                    {
                        for (int idx = clip.DisplayStart; idx < clip.DisplayEnd; ++idx)
                        {
                            const Bonds::BondNpc& npc = *s_cachedNpcs[idx];
                            const Bonds::BondUserState st   = Bonds::StateOf(npc.charKey);
                            const Bonds::BondLiveState live = Bonds::LiveStateOf(npc.charKey);
                            const uint8_t effStatus = Bonds::EffectiveStatus(st, live);
                            Bonds::BondUserState medSt = st;
                            medSt.status = effStatus;
                            const bool isSel = (s_selCharKey == npc.charKey);

                            ImGui::PushID(static_cast<int>(npc.charKey));
                            const ImVec2 c0 = ImGui::GetCursorScreenPos();
                            const ImVec2 c1(c0.x + listW, c0.y + cardH);
                            const ml::ui::Widgets::FrameMetrics fm = ml::ui::Widgets::ComputeBannerFrameMetrics(c0, c1, scale);
                            const bool clicked = ImGui::InvisibleButton("##card", ImVec2(listW, cardH));
                            const bool hovered = ImGui::IsItemHovered();
                            if (clicked) SelectNpc(npc.charKey);

                            // Obsidian card background (strictly inside mid-rail bounds) + aged-gold banner frame
                            ml::ui::Widgets::DrawTexturedObsidianPanorama(
                                dl, fm.bgMin, fm.bgMax, static_cast<int>(npc.charKey),
                                isSel ? IM_COL32(246, 232, 198, 245) : (hovered ? IM_COL32(232, 226, 214, 235) : IM_COL32(204, 206, 214, 220)),
                                scale);
                            const ImU32 frameTint = isSel ? IM_COL32(246, 214, 136, 255)
                                                  : hovered ? IM_COL32(218, 192, 138, 220)
                                                  : npc.IsNotable() ? IM_COL32(212, 178, 108, 195)
                                                                    : IM_COL32(150, 138, 114, 155);
                            ml::ui::Widgets::DrawWideBannerFrame(dl, c0, c1, frameTint, scale);

                            // Subtle left status/role accent bar clipped strictly inside innerRect & clear of corners
                            if (effStatus >= Bonds::kStatusRecruited || npc.IsNotable())
                            {
                                const ImU32 barCol = (effStatus >= Bonds::kStatusRecruited)
                                    ? IM_COL32(110, 190, 138, isSel ? 245 : 195)
                                    : IM_COL32(216, 185, 121, isSel ? 245 : 185);
                                const float barY0 = fm.innerMin.y + std::max(7.0f * scale, fm.cornerScrollH * 0.55f);
                                const float barY1 = fm.innerMax.y - std::max(7.0f * scale, fm.cornerScrollH * 0.55f);
                                if (barY1 > barY0 + 4.0f * scale)
                                    dl->AddRectFilled(ImVec2(fm.innerMin.x + 1.5f * scale, barY0),
                                                      ImVec2(fm.innerMin.x + 3.8f * scale, barY1),
                                                      barCol, 1.5f * scale);
                            }

                            // Left 44x44 medallion vertically centered inside safe inner box
                            const float medSz = 44.0f * scale;
                            const float safeTop = std::max(fm.innerMin.y + 4.0f * scale, c0.y + 11.0f * scale);
                            const float safeBot = std::min(fm.innerMax.y - 4.0f * scale, c1.y - 11.0f * scale);
                            const float safeMidY = (safeTop + safeBot) * 0.5f;
                            const ImVec2 m0(std::max(fm.contentMin.x, c0.x + 15.0f * scale), safeMidY - medSz * 0.5f);
                            DrawNpcMedallion(dl, npc, medSt, m0, medSz, affTex, mgmtTex, scale);

                            const float tx0 = m0.x + medSz + 10.0f * scale;
                            const float maxTx = std::min(fm.contentMax.x, c1.x - 16.0f * scale);
                            const float y1 = safeTop;

                            // Compact right-aligned pills on Line 1: Friendly/Hostile counts + live affinity badge (inset from top-right scroll)
                            if (smallFont) ImGui::PushFont(smallFont);
                            float rightX = maxTx;
                            if (!spoilerMode && npc.hostileCount > 0)
                            {
                                char hb[16];
                                std::snprintf(hb, sizeof hb, "-%d", npc.hostileCount);
                                const float w = ImGui::CalcTextSize(hb).x + 12.0f * scale;
                                float ow = 0.0f;
                                DrawInlinePill(dl, ImVec2(rightX - w, y1), hb,
                                               IM_COL32(62, 24, 28, 225), IM_COL32(188, 76, 82, 195),
                                               IM_COL32(240, 146, 150, 250), scale, ow);
                                rightX -= ow + 4.0f * scale;
                            }
                            if (!spoilerMode && npc.friendlyCount > 0)
                            {
                                char fb[16];
                                std::snprintf(fb, sizeof fb, "+%d", npc.friendlyCount);
                                const float w = ImGui::CalcTextSize(fb).x + 12.0f * scale;
                                float ow = 0.0f;
                                DrawInlinePill(dl, ImVec2(rightX - w, y1), fb,
                                               IM_COL32(24, 52, 36, 225), IM_COL32(94, 168, 120, 195),
                                               IM_COL32(170, 234, 188, 250), scale, ow);
                                rightX -= ow + 4.0f * scale;
                            }
                            if (live.synced && live.HasDisplayScore())
                            {
                                char ab[24];
                                const bool useAff = live.IsUsingRomanceAffinity();
                                const int16_t sc  = live.DisplayScore();
                                std::snprintf(ab, sizeof ab, "%d/%d", static_cast<int>(sc), static_cast<int>(live.liveAffinityMax));
                                const ImVec2 ats = ImGui::CalcTextSize(ab);
                                const float iconSpan = useAff ? std::max(7.2f, 8.2f * scale) : (std::max(2.1f, 2.4f * scale) * 2.0f);
                                const float pw = ats.x + iconSpan + 15.0f * scale;
                                float ow = 0.0f;
                                const ImU32 icCol = useAff ? IM_COL32(226, 92, 114, 255)
                                                  : (sc < 0 ? IM_COL32(214, 96, 98, 255) : IM_COL32(138, 198, 146, 255));
                                DrawLiveMicroTag(dl, ImVec2(rightX - pw, y1), ab, icCol, scale, ow, -1.0f, useAff);
                                rightX -= ow + 4.0f * scale;
                            }
                            else if (live.synced && (live.liveRecruited || live.liveKnown))
                            {
                                const float dotR = std::max(2.6f, 3.0f * scale);
                                dl->AddCircleFilled(ImVec2(rightX - dotR - 2.0f * scale, y1 + 7.5f * scale), dotR,
                                                    live.liveRecruited ? IM_COL32(126, 206, 144, 245) : IM_COL32(216, 182, 108, 235));
                                rightX -= dotR * 2.0f + 6.0f * scale;
                            }
                            if (!npc.gifts.empty())
                            {
                                const std::vector<Bonds::BagGiftMatch> cardBag = Bonds::FindBagGiftsForNpc(npc, s_frameBagInv);
                                if (!cardBag.empty())
                                {
                                    const auto& best = cardBag[0];
                                    char bgLbl[48];
                                    std::snprintf(bgLbl, sizeof bgLbl, "%s +%d (x%lld)", TR("Bag"), best.points, best.bagOnly);
                                    const float pw = ImGui::CalcTextSize(bgLbl).x + 12.0f * scale;
                                    if (rightX - pw > tx0 + 96.0f * scale)
                                    {
                                        float ow = 0.0f;
                                        const ImVec2 pMin(rightX - pw, y1);
                                        const float pillH = ImGui::GetTextLineHeight() + 5.0f * scale;
                                        DrawInlinePill(dl, pMin, bgLbl,
                                                       IM_COL32(22, 50, 34, 230), IM_COL32(102, 186, 134, 210),
                                                       IM_COL32(182, 240, 198, 255), scale, ow);
                                        if (ImGui::IsMouseHoveringRect(pMin, ImVec2(pMin.x + ow, pMin.y + pillH)))
                                        {
                                            ImGui::BeginTooltip();
                                            ImGui::TextColored(ImVec4(0.68f, 0.94f, 0.76f, 1.0f), "%s: %s  +%d  (x%lld)",
                                                               TR("Best in bag"),
                                                               BagItemDisplayName(best.itemKey, ptBr).c_str(),
                                                               best.points, best.bagOnly);
                                            const size_t tipN = std::min<size_t>(cardBag.size(), 4u);
                                            for (size_t ti = 1; ti < tipN; ++ti)
                                            {
                                                ImGui::Text("%s  +%d  (x%lld)",
                                                            BagItemDisplayName(cardBag[ti].itemKey, ptBr).c_str(),
                                                            cardBag[ti].points, cardBag[ti].bagOnly);
                                            }
                                            if (cardBag.size() > tipN)
                                                ImGui::TextDisabled(TR("+%d more item(s)"), static_cast<int>(cardBag.size() - tipN));
                                            ImGui::EndTooltip();
                                        }
                                        rightX -= ow + 4.0f * scale;
                                    }
                                }
                            }
                            if (smallFont) ImGui::PopFont();

                            // Line 1: Name + marriage rings (clipped cleanly before right-aligned pills)
                            const char* pName = PrimaryName(npc, ptBr);
                            const ImVec2 nts = ImGui::CalcTextSize(pName);
                            const float ringW = (npc.marriageable > 0) ? (18.0f * scale) : 0.0f;
                            const float nameClipRight = std::max(tx0 + 24.0f * scale, rightX - 4.0f * scale - ringW);
                            dl->PushClipRect(ImVec2(tx0 - 1.0f, c0.y), ImVec2(nameClipRight, y1 + nts.y + 4.0f * scale), true);
                            dl->AddText(ImVec2(tx0, y1),
                                        effStatus >= Bonds::kStatusRecruited ? IM_COL32(182, 234, 196, 255)
                                                                             : IM_COL32(238, 232, 220, 255),
                                        pName);
                            dl->PopClipRect();
                            if (npc.marriageable > 0)
                            {
                                const float ringCenterX = std::min(tx0 + nts.x + 14.0f * scale, rightX - 10.0f * scale);
                                DrawMarriageRings(dl, ImVec2(ringCenterX, y1 + nts.y * 0.52f),
                                                  4.0f * scale, npc.marriageable == 2, scale);
                            }

                            if (smallFont) ImGui::PushFont(smallFont);

                            // Line 2: Faction + Role badges (generous vertical separation from Name & Line 3)
                            float p2x = tx0;
                            const float y2 = y1 + std::max(nts.y + 6.0f * scale, 22.0f * scale);
                            const float pillH2 = ImGui::GetTextLineHeight() + 5.0f * scale;
                            bool anyCardPill = false;
                            auto cardPill = [&](const char* txt, ImU32 bg, ImU32 bd, ImU32 fg, const char* tip = nullptr) {
                                const float estW = ImGui::CalcTextSize(txt).x + 12.0f * scale;
                                if (p2x + estW > maxTx) return;
                                float ow = 0.0f;
                                const ImVec2 pMin(p2x, y2);
                                DrawInlinePill(dl, pMin, txt, bg, bd, fg, scale, ow);
                                if (tip && tip[0] && ImGui::IsMouseHoveringRect(pMin, ImVec2(pMin.x + ow, pMin.y + pillH2)))
                                    ImGui::SetTooltip("%s", tip);
                                p2x += ow + 4.0f * scale;
                                anyCardPill = true;
                            };
                            const bool maskLoc  = Bonds::ShouldMaskLocation(npc, st, live, spoilerMode);
                            const bool maskGift = Bonds::ShouldMaskTrustGift(npc, st, live, spoilerMode);
                            const bool verifiedMiss = IsVerifiedMissableNpc(npc.charKey);
                            const char* fac = maskLoc ? "" : FactionLabel(npc, ptBr);
                            if (fac[0])
                                cardPill(fac, IM_COL32(30, 34, 42, 220), IM_COL32(124, 118, 102, 150), IM_COL32(214, 208, 194, 235));
                            if (verifiedMiss)
                            {
                                const char* qTip = NpcQuestHint(npc.charKey, ptBr);
                                cardPill(TR("Missable/Quest"),
                                         IM_COL32(74, 24, 28, 242), IM_COL32(226, 108, 96, 235), IM_COL32(252, 196, 186, 255),
                                         qTip ? qTip : CheatOnlyTooltip(ptBr));
                            }
                            if (npc.IsHybrid())
                            {
                                cardPill(TR("Notable"), IM_COL32(58, 44, 20, 230), IM_COL32(224, 186, 108, 210), IM_COL32(248, 224, 156, 255));
                                cardPill(TR("Worker"),  IM_COL32(34, 31, 24, 225), IM_COL32(184, 154, 98, 190),  IM_COL32(238, 220, 176, 245));
                            }
                            else if (npc.IsNotable())
                            {
                                cardPill(TR("Notable"), IM_COL32(58, 44, 20, 230), IM_COL32(224, 186, 108, 210), IM_COL32(248, 224, 156, 255));
                            }
                            else if ((npc.roles & Bonds::kRoleComrade) != 0)
                            {
                                cardPill(TR("Comrade"), IM_COL32(46, 40, 26, 225), IM_COL32(198, 166, 102, 190), IM_COL32(242, 220, 168, 245));
                            }
                            else if ((npc.roles & Bonds::kRoleEmploy) != 0 && !npc.IsUnrecruitable())
                            {
                                cardPill(TrCtx("Employable#singular", TR("Employable")),
                                         IM_COL32(38, 34, 24, 225), IM_COL32(174, 148, 96, 185), IM_COL32(236, 220, 178, 245));
                            }
                            else if ((npc.roles & Bonds::kRoleSkillWorker) != 0 && !npc.IsUnrecruitable())
                            {
                                cardPill(TR("Worker"),  IM_COL32(34, 31, 24, 225), IM_COL32(184, 154, 98, 190),  IM_COL32(238, 220, 176, 245));
                            }

                            if (npc.IsShopkeeper())
                                cardPill(TR("Shop"), IM_COL32(28, 38, 34, 220), IM_COL32(118, 168, 144, 175), IM_COL32(198, 232, 214, 240));

                            if (npc.IsUnrecruitable())
                                cardPill(ptBr ? "Irrecrutável" : "Unrecruitable", IM_COL32(56, 30, 42, 230), IM_COL32(188, 108, 142, 200), IM_COL32(242, 194, 214, 255));

                            if (npc.IsCheatOnly() && !verifiedMiss)
                            {
                                const char* qTip = NpcQuestHint(npc.charKey, ptBr);
                                cardPill(TR("Missable/Quest"), IM_COL32(62, 24, 28, 230), IM_COL32(196, 86, 88, 200), IM_COL32(246, 166, 168, 255),
                                         qTip ? qTip : CheatOnlyTooltip(ptBr));
                            }

                            if (!maskGift)
                            {
                                if (npc.HasUniqueReward())
                                    cardPill(TR("Unique 100%"), IM_COL32(54, 42, 18, 230), IM_COL32(226, 190, 108, 210), IM_COL32(248, 228, 168, 255));
                                else if (npc.HasWitchReward())
                                    cardPill(TR("Witch Pool"), IM_COL32(48, 26, 30, 225), IM_COL32(208, 124, 114, 190), IM_COL32(246, 188, 180, 250));
                                else if (npc.HasArchetypeReward())
                                    cardPill(TR("Class Pool"), IM_COL32(26, 34, 40, 220), IM_COL32(126, 152, 164, 160), IM_COL32(198, 218, 228, 235));
                            }

                            // Hide Named NPC badge whenever the NPC displays at least 1 other visible tag
                            if (npc.IsNamedNpc() && !anyCardPill)
                                cardPill(TR("Named NPC"), IM_COL32(30, 34, 40, 225), IM_COL32(132, 138, 148, 160), IM_COL32(210, 216, 224, 235));

                            // Line 3: Compact region subtitle + top skills OR notable buff title (clear of bottom frame)
                            const float line3H = ImGui::GetTextLineHeight();
                            const float y3 = std::min(y2 + 26.0f * scale, safeBot - line3H);
                            dl->PushClipRect(ImVec2(tx0, y3 - 1.0f), ImVec2(maxTx, safeBot + 1.0f), true);
                            const char* regSub = RegionLabel(npc, st, live, ptBr, spoilerMode);
                            std::string subLine;
                            if (regSub[0]) subLine = regSub;

                            if (!npc.skillKeys.empty())
                            {
                                const size_t showN = std::min<size_t>(npc.skillKeys.size(), 3);
                                for (size_t si = 0; si < showN; ++si)
                                {
                                    if (const auto* sk = Bonds::FindSkill(npc.skillKeys[si]))
                                    {
                                        if (!subLine.empty()) subLine += " · ";
                                        subLine += (ptBr && !sk->namePtBr.empty()) ? sk->namePtBr : sk->nameEn;
                                    }
                                }
                                if (npc.skillKeys.size() > 3)
                                    subLine += " +" + std::to_string(npc.skillKeys.size() - 3);
                                dl->AddText(ImVec2(tx0, y3), IM_COL32(178, 174, 164, 235), subLine.c_str());
                            }
                            else if (npc.IsNotable())
                            {
                                const std::string& bTxt = (ptBr && !npc.buffPtBr.empty()) ? npc.buffPtBr : npc.buffEn;
                                const size_t colon = bTxt.find(':');
                                const std::string title = (colon != std::string::npos) ? bTxt.substr(0, colon) : bTxt;
                                if (!title.empty())
                                {
                                    if (!subLine.empty()) subLine += " · ";
                                    subLine += title;
                                }
                                dl->AddText(ImVec2(tx0, y3), IM_COL32(228, 202, 140, 235), subLine.c_str());
                            }
                            else if (!subLine.empty())
                            {
                                dl->AddText(ImVec2(tx0, y3),
                                            maskLoc ? IM_COL32(152, 144, 132, 220) : IM_COL32(168, 184, 198, 235),
                                            subLine.c_str());
                            }
                            dl->PopClipRect();
                            if (smallFont) ImGui::PopFont();

                            ImGui::PopID();
                        }
                    }
                    ImGui::PopStyleVar();
                }
            }
        }
        ImGui::EndChild();

        // RIGHT PANE: Contextual Detail Drawer (~40%)
        ImGui::SameLine(0.0f, gap);
        ImGui::PushStyleColor(ImGuiCol_Border, ml::ui::Tokens::kHairline);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.045f, 0.052f, 0.066f, 0.58f));
        const bool detailOpen = ImGui::BeginChild("##bonds_detail", ImVec2(rightW, fullH), ImGuiChildFlags_Borders);
        ImGui::PopStyleColor(2);
        if (detailOpen)
        {
            const Bonds::BondNpc* sel = s_selCharKey ? Bonds::Find(s_selCharKey) : nullptr;
            if (sel && spoilerMode && !Bonds::IsNpcVisible(sel->charKey, true))
                sel = nullptr;
            if (!sel)
            {
                ml::ui::Widgets::DrawEmptyState(TR("Select a Bond"), TR("Click any NPC or synergy partner to inspect details."), headFont, scale);
            }
            else
            {
                DrawDetailDrawer(*sel, ptBr, spoilerMode, scale, headFont, smallFont, affTex, mgmtTex);
            }
        }
        ImGui::EndChild();
    }

    void DrawBondsTab(float scale, ImFont* headFont, ImFont* smallFont)
    {
        // Outer breathing room: uniform padding from sidebar divider, top edge and right window border.
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * scale, 10.0f * scale));
        const bool open = ImGui::BeginChild("##bonds_root", ImVec2(0.0f, 0.0f),
                                            ImGuiChildFlags_AlwaysUseWindowPadding,
                                            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                                            ImGuiWindowFlags_NoBackground);
        ImGui::PopStyleVar();
        if (open)
            DrawBondsTabInner(scale, headFont, smallFont);
        ImGui::EndChild();
    }
}

#include "loot/bonds_tab.h"

#include "core/checklist.h"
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

        static bool IsPtBr()
        {
            const char* lang = Text::Language();
            return lang && (std::strncmp(lang, "pt", 2) == 0);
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
            const std::string& p = ptBr ? npc.namePtBr : npc.nameEn;
            const std::string& s = ptBr ? npc.nameEn : npc.namePtBr;
            return (!s.empty() && s != p) ? s.c_str() : "";
        }

        static const char* FactionLabel(const Bonds::BondNpc& npc, bool ptBr)
        {
            if (ptBr && !npc.factionPtBr.empty()) return npc.factionPtBr.c_str();
            return npc.factionEn.c_str();
        }

        static const char* RomanTier(int tier)
        {
            switch (tier)
            {
                case 1:  return "I";
                case 2:  return "II";
                case 3:  return "III";
                default: return "";
            }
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
                const ImVec2 hc(center.x, center.y - r * 0.85f);
                const ImU32 heartCol = IM_COL32(226, 78, 96, 250);
                dl->AddCircleFilled(ImVec2(hc.x - hr * 0.45f, hc.y), hr * 0.55f, heartCol);
                dl->AddCircleFilled(ImVec2(hc.x + hr * 0.45f, hc.y), hr * 0.55f, heartCol);
                dl->AddTriangleFilled(
                    ImVec2(hc.x - hr * 0.95f, hc.y + hr * 0.15f),
                    ImVec2(hc.x + hr * 0.95f, hc.y + hr * 0.15f),
                    ImVec2(hc.x, hc.y + hr * 1.20f),
                    heartCol);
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

            // Recessed obsidian plate
            dl->AddRectFilled(p0, p1, IM_COL32(15, 17, 22, 245), rounding);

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
                const AtlasRect& r = npc.hasAffinity ? kUvPersonHeartLarge : kUvPersonDisabledSmall;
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
                dl->AddCircleFilled(bc, r + 1.0f * scale, IM_COL32(12, 14, 18, 245));
                dl->AddCircleFilled(bc, r, bgCol);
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

        static void RefreshCacheIfNeeded(bool ptBr)
        {
            const uint64_t ver = Bonds::Version();
            if (!s_cacheDirty && s_cachedVer == ver && s_cachedPtBr == ptBr) return;
            s_cachedVer  = ver;
            s_cachedPtBr = ptBr;
            s_cacheDirty = false;
            s_filter.ptBr = ptBr;
            if (s_filter.subTab == Bonds::BondSubTab::Synergies)
            {
                s_cachedSynergies = Bonds::QuerySynergies(s_filter);
                s_cachedNpcs.clear();
            }
            else
            {
                s_cachedNpcs = Bonds::QueryNpcs(s_filter);
                s_cachedSynergies.clear();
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

        static void DrawMarriageFilterChip(bool& active, float scale)
        {
            const char* label = TR("Marriageable");
            const ImVec2 ts = ImGui::CalcTextSize(label);
            const float padX = 9.0f * scale;
            const float padY = 4.5f * scale;
            const float ringSlotW = 18.0f * scale;
            const ImVec2 sz(padX * 2.0f + ringSlotW + ts.x, ts.y + padY * 2.0f);

            ImGui::PushID("##bond_mar_chip");
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const ImVec2 p1(p0.x + sz.x, p0.y + sz.y);
            const bool clicked = ImGui::InvisibleButton("##btn", sz);
            const bool hovered = ImGui::IsItemHovered();
            if (clicked) active = !active;

            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImU32 bg = active  ? IM_COL32(58, 46, 24, 230)
                           : hovered ? IM_COL32(34, 36, 44, 225)
                                     : IM_COL32(20, 22, 28, 215);
            const ImU32 bd = active  ? IM_COL32(226, 192, 114, 235)
                           : hovered ? IM_COL32(180, 158, 112, 175)
                                     : IM_COL32(118, 106, 82, 115);
            dl->AddRectFilled(p0, p1, bg, 3.0f * scale);
            dl->AddRect(p0, p1, bd, 3.0f * scale, 0, active ? 1.3f : 1.0f);

            const float cy = (p0.y + p1.y) * 0.5f;
            DrawMarriageRings(dl, ImVec2(p0.x + padX + 6.5f * scale, cy), 4.0f * scale, false, scale);
            dl->AddText(ImVec2(p0.x + padX + ringSlotW, p0.y + padY),
                        active ? IM_COL32(246, 224, 166, 255) : IM_COL32(220, 214, 202, 235),
                        label);
            ImGui::PopID();
        }

        static void DrawDetailDrawer(const Bonds::BondNpc& npc, bool ptBr, float scale,
                                     ImFont* headFont, ImFont* smallFont,
                                     ImTextureID affTex, ImTextureID mgmtTex)
        {
            SyncNoteBuffer(npc.charKey);
            const Bonds::BondUserState st = Bonds::StateOf(npc.charKey);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float availW = ImGui::GetContentRegionAvail().x;

            // --- Header block ---
            const float medSize = 56.0f * scale;
            const ImVec2 headerStart = ImGui::GetCursorScreenPos();
            DrawNpcMedallion(dl, npc, st, headerStart, medSize, affTex, mgmtTex, scale);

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
                auto emitPill = [&](const char* txt, ImU32 bg, ImU32 bd, ImU32 fg) {
                    const float estW = ImGui::CalcTextSize(txt).x + 14.0f * scale;
                    if (pillPos.x + estW > maxX && pillPos.x > headerStart.x + medSize + 12.0f * scale)
                    {
                        pillPos.x = headerStart.x + medSize + 10.0f * scale;
                        pillPos.y += pillH + 3.0f * scale;
                    }
                    float w = 0.0f;
                    DrawInlinePill(dl, pillPos, txt, bg, bd, fg, scale, w);
                    pillPos.x += w + 4.0f * scale;
                    anyPill = true;
                };

                const char* fac = FactionLabel(npc, ptBr);
                if (fac[0])
                    emitPill(fac, IM_COL32(34, 38, 48, 225), IM_COL32(142, 134, 114, 165), IM_COL32(228, 220, 204, 245));
                if ((npc.roles & Bonds::kRoleEmploy) != 0)
                    emitPill(TrCtx("Employable#singular", TR("Employable")),
                             IM_COL32(38, 34, 24, 225), IM_COL32(174, 148, 96, 185), IM_COL32(236, 220, 178, 250));
                if ((npc.roles & Bonds::kRoleSkillWorker) != 0)
                    emitPill(TR("Skill Worker"),
                             IM_COL32(34, 31, 24, 225), IM_COL32(188, 158, 102, 190), IM_COL32(240, 222, 176, 250));
                if ((npc.roles & Bonds::kRoleComrade) != 0)
                    emitPill(TR("Greymane Comrade"),
                             IM_COL32(46, 40, 26, 225), IM_COL32(198, 166, 102, 195), IM_COL32(242, 220, 168, 250));
                if ((npc.roles & Bonds::kRoleNotable) != 0)
                    emitPill(TR("Notable"),
                             IM_COL32(58, 44, 20, 235), IM_COL32(224, 186, 108, 220), IM_COL32(248, 224, 156, 255));
                if (npc.IsSynergyOnly())
                    emitPill(TR("Synergy Only"),
                             IM_COL32(36, 32, 38, 225), IM_COL32(148, 134, 148, 175), IM_COL32(218, 208, 222, 240));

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
                    TR("Unmet"),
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
                    const bool active = (st.status == static_cast<uint8_t>(sIdx));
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
                if (smallFont) ImGui::PopFont();
            }

            ml::ui::Widgets::GradientDivider(scale, 5.0f);

            // --- Relationship Strip (marriageable > 0 or hasAffinity) ---
            if (npc.marriageable > 0 || npc.hasAffinity)
            {
                const ImVec2 rp0 = ImGui::GetCursorScreenPos();
                const float iconSz = 22.0f * scale;
                if (affTex)
                {
                    const AtlasRect& badge = (npc.marriageable > 0) ? kUvRelAbleBadge
                                           : (npc.hasAffinity ? kUvPersonHeartSmall : kUvRelDisableBadge);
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
                    ImGui::TextColored(ml::ui::Tokens::kIvoryText, "%s", TR("Affinity & Gifts"));
                }
                if (affTex)
                    ImGui::SetCursorScreenPos(ImVec2(rp0.x, std::max(ImGui::GetCursorScreenPos().y, rp0.y + iconSz + 3.0f * scale)));

                // Manual relationship status selector
                if (smallFont) ImGui::PushFont(smallFont);
                const char* relLabels[4] = { TR("None"), TR("Courting"), TR("Spouse"), TR("Divorced") };
                for (int rIdx = 0; rIdx < 4; ++rIdx)
                {
                    if (rIdx > 0) ImGui::SameLine(0.0f, 4.0f * scale);
                    const bool active = (st.relState == static_cast<uint8_t>(rIdx));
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
                if (smallFont) ImGui::PopFont();

                // Conditional live Trust bar: ONLY rendered when trustLive >= 0 (no TODO/V2 placeholder)
                if (st.trustLive >= 0)
                {
                    ImGui::Dummy(ImVec2(0.0f, 4.0f * scale));
                    const float frac = std::clamp(static_cast<float>(st.trustLive) / 100.0f, 0.0f, 1.0f);
                    const float barW = std::max(80.0f * scale, availW - 58.0f * scale);
                    const float barH = 10.0f * scale;
                    const ImVec2 bp0 = ImGui::GetCursorScreenPos();
                    const ImVec2 bp1(bp0.x + barW, bp0.y + barH);
                    if (affTex)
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
                        dl->AddRectFilled(bp0, bp1, IM_COL32(22, 24, 30, 235), 2.0f * scale);
                        if (frac > 0.0f)
                            dl->AddRectFilled(bp0, ImVec2(bp0.x + barW * frac, bp1.y), IM_COL32(94, 178, 128, 240), 2.0f * scale);
                    }
                    char tBuf[24];
                    std::snprintf(tBuf, sizeof tBuf, "%d/100", static_cast<int>(st.trustLive));
                    dl->AddText(ImVec2(bp1.x + 6.0f * scale, bp0.y - 2.0f * scale), IM_COL32(228, 222, 206, 245), tBuf);
                    ImGui::Dummy(ImVec2(availW, barH + 2.0f * scale));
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
                ImGui::TextColored(ml::ui::Tokens::kGoldChamp, "%s (%d)",
                                   TR("Favorite Gifts"), static_cast<int>(npc.gifts.size()));
                if (affTex)
                    ImGui::SetCursorScreenPos(ImVec2(gp0.x, std::max(ImGui::GetCursorScreenPos().y, gp0.y + gIcon + 3.0f * scale)));

                if (smallFont) ImGui::PushFont(smallFont);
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
                        bagQty = Checklist::BagCount(g.key);
                        ownedFlag = (bagQty > 0) || Checklist::IsOwned(g.key);
                        itemIcon = IconsGet(g.key);
                    }

                    char fullBuf[160];
                    if (bagQty > 0)
                        std::snprintf(fullBuf, sizeof fullBuf, "%s  %s  (x%lld)", label.c_str(), ptsBuf, bagQty);
                    else if (ownedFlag)
                        std::snprintf(fullBuf, sizeof fullBuf, "%s  %s", label.c_str(), ptsBuf);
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
                    curX += chipW + 4.0f * scale;
                }
                if (smallFont) ImGui::PopFont();
                ImGui::SetCursorScreenPos(ImVec2(gp0.x, curY + chipH + 4.0f * scale));
                ml::ui::Widgets::GradientDivider(scale, 5.0f);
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
            const auto partners = Bonds::PartnersOf(npc.charKey);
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
                ImGui::TextColored(ml::ui::Tokens::kGoldChamp, "%s (%d)",
                                   TR("Synergies & Conflicts"), static_cast<int>(partners.size()));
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
            ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.055f, 0.063f, 0.080f, 0.95f));
            if (ImGui::InputTextMultiline("##bond_note", s_noteBuf, sizeof s_noteBuf,
                                          ImVec2(availW - 2.0f * scale, 74.0f * scale)))
            {
                Bonds::SetNote(npc.charKey, s_noteBuf);
            }
            ImGui::PopStyleColor();
        }
    } // anonymous namespace

    void ResetBondsTabState()
    {
        s_selCharKey    = 0;
        s_noteLoadedKey = 0;
        s_noteBuf[0]    = '\0';
        s_cacheDirty    = true;
        s_reconcileSel  = true;
    }

    void DrawBondsTab(float scale, ImFont* headFont, ImFont* smallFont)
    {
        Bonds::LoadCatalog();
        Bonds::SaveIfDirty(false); // flush debounced note edits

        const bool ptBr = IsPtBr();
        const ImTextureID affTex  = IconsGetHudAffinityAtlas();
        const ImTextureID mgmtTex = IconsGetManagementAtlas();
        const float availW = ImGui::GetContentRegionAvail().x;
        const ImU32 goldAccent = ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kGoldChamp);

        // --- Header Row ---
        {
            if (headFont) ImGui::PushFont(headFont);
            ImGui::TextColored(ml::ui::Tokens::kGoldChamp, "%s", TR("Bonds"));
            if (headFont) ImGui::PopFont();
            ImGui::SameLine(0.0f, 12.0f * scale);
            const int rec = Bonds::RecruitedActionableCount();
            const int tot = Bonds::ActionableTotalCount();
            if (smallFont) ImGui::PushFont(smallFont);
            ImGui::TextColored(ml::ui::Tokens::kMutedText, "%s: %d / %d", TR("Recruited"), rec, tot);
            if (smallFont) ImGui::PopFont();
        }

        // --- 4 Sub-tabs ---
        {
            char tabAll[64], tabWork[64], tabNot[64], tabSyn[64];
            std::snprintf(tabAll,  sizeof tabAll,  "%s (%d)", TR("All"),       Bonds::ActionableTotalCount());
            std::snprintf(tabWork, sizeof tabWork, "%s (%d)", TR("Workers"),   Bonds::WorkerTotalCount());
            std::snprintf(tabNot,  sizeof tabNot,  "%s (%d)", TR("Notables"),  Bonds::NotableTotalCount());
            std::snprintf(tabSyn,  sizeof tabSyn,  "%s (%d)", TR("Synergies"), static_cast<int>(Bonds::Synergies().size()));

            const struct { Bonds::BondSubTab tab; const char* label; } kTabs[4] = {
                { Bonds::BondSubTab::All,       tabAll  },
                { Bonds::BondSubTab::Workers,   tabWork },
                { Bonds::BondSubTab::Notables,  tabNot  },
                { Bonds::BondSubTab::Synergies, tabSyn  },
            };
            for (int i = 0; i < 4; ++i)
            {
                if (i > 0) ImGui::SameLine(0.0f, 6.0f * scale);
                if (ml::ui::Widgets::FilterChip(kTabs[i].label, s_filter.subTab == kTabs[i].tab,
                                                goldAccent, scale, 11.0f, 5.0f))
                {
                    if (s_filter.subTab != kTabs[i].tab)
                    {
                        s_filter.subTab = kTabs[i].tab;
                        s_cacheDirty = true;
                        s_reconcileSel = true;
                    }
                }
            }
        }

        // --- Search + Shared Chips ---
        ImGui::Dummy(ImVec2(0.0f, 3.0f * scale));
        if (ml::ui::Widgets::SearchInput("##bonds_search",
                                         TR("Search NPC, faction, skill, notable buff or gift..."),
                                         s_searchBuf, sizeof s_searchBuf, availW, scale, false))
        {
            s_filter.query = s_searchBuf;
            s_cacheDirty = true;
            s_reconcileSel = true;
        }

        ImGui::Dummy(ImVec2(0.0f, 3.0f * scale));
        {
            if (smallFont) ImGui::PushFont(smallFont);
            bool prevMar = s_filter.onlyMarriageable;
            DrawMarriageFilterChip(s_filter.onlyMarriageable, scale);
            if (s_filter.onlyMarriageable != prevMar)
            {
                s_cacheDirty = true;
                s_reconcileSel = true;
            }

            if (s_filter.subTab != Bonds::BondSubTab::Synergies)
            {
                ImGui::SameLine(0.0f, 5.0f * scale);
                if (ml::ui::Widgets::FilterChip(TR("Hybrids"), s_filter.onlyHybrids, goldAccent, scale, 9.0f, 4.5f))
                {
                    s_filter.onlyHybrids = !s_filter.onlyHybrids;
                    s_cacheDirty = true;
                    s_reconcileSel = true;
                }

                ImGui::SameLine(0.0f, 5.0f * scale);
                if (ml::ui::Widgets::FilterChip(TR("Recruited"), s_filter.recruitFilter == 1,
                                                IM_COL32(94, 156, 118, 240), scale, 9.0f, 4.5f))
                {
                    s_filter.recruitFilter = (s_filter.recruitFilter == 1) ? 0 : 1;
                    s_cacheDirty = true;
                    s_reconcileSel = true;
                }

                ImGui::SameLine(0.0f, 5.0f * scale);
                if (ml::ui::Widgets::FilterChip(TR("Pending"), s_filter.recruitFilter == 2,
                                                IM_COL32(198, 154, 86, 235), scale, 9.0f, 4.5f))
                {
                    s_filter.recruitFilter = (s_filter.recruitFilter == 2) ? 0 : 2;
                    s_cacheDirty = true;
                    s_reconcileSel = true;
                }
            }

            ImGui::SameLine(0.0f, 5.0f * scale);
            if (ml::ui::Widgets::FilterChip(TR("Favorites"), s_filter.onlyFavorites,
                                            IM_COL32(236, 196, 102, 245), scale, 9.0f, 4.5f))
            {
                s_filter.onlyFavorites = !s_filter.onlyFavorites;
                s_cacheDirty = true;
                s_reconcileSel = true;
            }
            if (smallFont) ImGui::PopFont();
        }

        // --- Context-specific Sub-filters ---
        if (s_filter.subTab == Bonds::BondSubTab::Workers)
        {
            ImGui::Dummy(ImVec2(0.0f, 2.0f * scale));
            if (smallFont) ImGui::PushFont(smallFont);
            const char* wLabels[4] = { TR("All Workers"), TR("Employable"), TR("Skill Workers"), TR("Comrades") };
            for (int i = 0; i < 4; ++i)
            {
                if (i > 0) ImGui::SameLine(0.0f, 4.0f * scale);
                if (ml::ui::Widgets::FilterChip(wLabels[i], s_filter.workerSubFilter == i,
                                                goldAccent, scale, 8.0f, 3.5f))
                {
                    s_filter.workerSubFilter = i;
                    s_cacheDirty = true;
                    s_reconcileSel = true;
                }
            }
            ImGui::SameLine(0.0f, 8.0f * scale);
            ImGui::SetNextItemWidth(std::min(190.0f * scale, std::max(120.0f * scale, ImGui::GetContentRegionAvail().x)));
            const char* discPreview = s_filter.disciplineEn.empty()
                ? TR("All Disciplines")
                : DisciplineDisplay(s_filter.disciplineEn, ptBr);
            if (ImGui::BeginCombo("##bond_disc", discPreview))
            {
                if (ImGui::Selectable(TR("All Disciplines"), s_filter.disciplineEn.empty()))
                {
                    s_filter.disciplineEn.clear();
                    s_cacheDirty = true;
                    s_reconcileSel = true;
                }
                for (const std::string& d : Bonds::WorkerDisciplines())
                {
                    const bool sel = (s_filter.disciplineEn == d);
                    if (ImGui::Selectable(DisciplineDisplay(d, ptBr), sel))
                    {
                        s_filter.disciplineEn = d;
                        s_cacheDirty = true;
                        s_reconcileSel = true;
                    }
                }
                ImGui::EndCombo();
            }
            if (smallFont) ImGui::PopFont();
        }
        else if (s_filter.subTab == Bonds::BondSubTab::Notables)
        {
            ImGui::Dummy(ImVec2(0.0f, 2.0f * scale));
            if (smallFont) ImGui::PushFont(smallFont);
            const char* nLabels[4] = { TR("All Notables"), TR("Timed Buffs"), TR("Instant Gifts"), TR("Hybrids") };
            for (int i = 0; i < 4; ++i)
            {
                if (i > 0) ImGui::SameLine(0.0f, 4.0f * scale);
                if (ml::ui::Widgets::FilterChip(nLabels[i], s_filter.notableSubFilter == i, goldAccent, scale, 8.0f, 3.5f))
                {
                    s_filter.notableSubFilter = i;
                    s_cacheDirty = true;
                    s_reconcileSel = true;
                }
            }
            if (smallFont) ImGui::PopFont();
        }
        else if (s_filter.subTab == Bonds::BondSubTab::Synergies)
        {
            ImGui::Dummy(ImVec2(0.0f, 2.0f * scale));
            if (smallFont) ImGui::PushFont(smallFont);
            char sAll[48], sFr[48], sHo[48];
            int cntFr = 0, cntHo = 0;
            for (const auto& s : Bonds::Synergies())
            {
                if (s.relation == 0) ++cntFr; else ++cntHo;
            }
            std::snprintf(sAll, sizeof sAll, "%s [%d]", TR("All"),      cntFr + cntHo);
            std::snprintf(sFr,  sizeof sFr,  "%s [%d]", TR("Friendly"), cntFr);
            std::snprintf(sHo,  sizeof sHo,  "%s [%d]", TR("Hostile"),  cntHo);
            const struct { int id; const char* lbl; ImU32 col; } kSynF[3] = {
                { 0, sAll, goldAccent },
                { 1, sFr,  IM_COL32(102, 178, 128, 240) },
                { 2, sHo,  IM_COL32(198, 76, 82, 240) },
            };
            for (int i = 0; i < 3; ++i)
            {
                if (i > 0) ImGui::SameLine(0.0f, 5.0f * scale);
                if (ml::ui::Widgets::FilterChip(kSynF[i].lbl, s_filter.synergyRelFilter == kSynF[i].id,
                                                kSynF[i].col, scale, 9.0f, 3.5f))
                {
                    s_filter.synergyRelFilter = kSynF[i].id;
                    s_cacheDirty = true;
                    s_reconcileSel = true;
                }
            }
            if (smallFont) ImGui::PopFont();
        }

        ml::ui::Widgets::GradientDivider(scale, 4.0f);
        RefreshCacheIfNeeded(ptBr);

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
        const float gap = 8.0f * scale;
        const float fullW = ImGui::GetContentRegionAvail().x;
        const float fullH = std::max(180.0f * scale, ImGui::GetContentRegionAvail().y);
        const float leftW = std::floor((fullW - gap) * 0.59f);
        const float rightW = std::max(240.0f * scale, fullW - leftW - gap);

        // LEFT PANE: List of NPC cards or Synergy rows
        if (ImGui::BeginChild("##bonds_list", ImVec2(leftW, fullH), ImGuiChildFlags_Borders))
        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float listW = ImGui::GetContentRegionAvail().x;

            if (s_filter.subTab == Bonds::BondSubTab::Synergies)
            {
                if (s_cachedSynergies.empty())
                {
                    ml::ui::Widgets::DrawEmptyState(TR("No synergies match"), TR("Clear or adjust filters above."), headFont, scale);
                }
                else
                {
                    ImGuiListClipper clip;
                    clip.Begin(static_cast<int>(s_cachedSynergies.size()), 46.0f * scale);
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
                            const float rowH = 40.0f * scale;
                            const ImVec2 r1(r0.x + listW, r0.y + rowH);
                            const bool eitherSel = (s_selCharKey == syn.npcA || s_selCharKey == syn.npcB);

                            ml::ui::Widgets::DrawTexturedObsidianPanorama(
                                dl, r0, r1, idx,
                                eitherSel ? IM_COL32(235, 224, 198, 235) : IM_COL32(205, 205, 212, 215), scale);
                            const ImU32 frameCol = isFriendly ? IM_COL32(118, 178, 134, eitherSel ? 225 : 130)
                                                              : IM_COL32(188, 82, 86, eitherSel ? 225 : 130);
                            ml::ui::Widgets::DrawWideBannerFrame(dl, r0, r1, frameCol, scale);

                            const float midW = 84.0f * scale;
                            const float sideBtnW = std::max(70.0f * scale, (listW - midW - 20.0f * scale) * 0.5f);
                            const float btnY = r0.y + 6.0f * scale;
                            const float btnH = rowH - 12.0f * scale;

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

                            drawNpcSlot("##a", syn.npcA, nameA, npcA, r0.x + 6.0f * scale);

                            // Center relation label (singular, clean without angle brackets)
                            const float midX = r0.x + 6.0f * scale + sideBtnW + 4.0f * scale;
                            const float midY = r0.y + rowH * 0.5f;
                            const ImU32 relCol = isFriendly ? IM_COL32(154, 222, 172, 245) : IM_COL32(232, 118, 122, 245);
                            const char* relTxt = isFriendly
                                ? TrCtx("Friendly#singular", TR("Friendly"))
                                : TrCtx("Hostile#singular", TR("Hostile"));
                            const ImVec2 rts = ImGui::CalcTextSize(relTxt);
                            dl->AddText(ImVec2(midX + (midW - rts.x) * 0.5f, midY - rts.y * 0.5f), relCol, relTxt);

                            drawNpcSlot("##b", syn.npcB, nameB, npcB, r1.x - 6.0f * scale - sideBtnW);

                            ImGui::SetCursorScreenPos(ImVec2(r0.x, r1.y + 4.0f * scale));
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
                    ml::ui::Widgets::DrawEmptyState(TR("No bonds match"), TR("Clear or adjust filters above."), headFont, scale);
                }
                else
                {
                    const float cardH = 66.0f * scale;
                    const float stride = cardH + 5.0f * scale;
                    ImGuiListClipper clip;
                    clip.Begin(static_cast<int>(s_cachedNpcs.size()), stride);
                    while (clip.Step())
                    {
                        for (int idx = clip.DisplayStart; idx < clip.DisplayEnd; ++idx)
                        {
                            const Bonds::BondNpc& npc = *s_cachedNpcs[idx];
                            const Bonds::BondUserState st = Bonds::StateOf(npc.charKey);
                            const bool isSel = (s_selCharKey == npc.charKey);

                            ImGui::PushID(static_cast<int>(npc.charKey));
                            const ImVec2 c0 = ImGui::GetCursorScreenPos();
                            const ImVec2 c1(c0.x + listW, c0.y + cardH);
                            const bool clicked = ImGui::InvisibleButton("##card", ImVec2(listW, cardH));
                            const bool hovered = ImGui::IsItemHovered();
                            if (clicked) SelectNpc(npc.charKey);

                            // Obsidian card background + aged-gold banner frame
                            ml::ui::Widgets::DrawTexturedObsidianPanorama(
                                dl, c0, c1, static_cast<int>(npc.charKey),
                                isSel ? IM_COL32(246, 232, 198, 245) : (hovered ? IM_COL32(232, 226, 214, 235) : IM_COL32(204, 206, 214, 220)),
                                scale);
                            const ImU32 frameTint = isSel ? IM_COL32(238, 204, 128, 245)
                                                  : hovered ? IM_COL32(204, 180, 130, 195)
                                                  : npc.IsNotable() ? IM_COL32(198, 166, 98, 165)
                                                                    : IM_COL32(132, 120, 98, 125);
                            ml::ui::Widgets::DrawWideBannerFrame(dl, c0, c1, frameTint, scale);

                            // Left 44x44 medallion / portrait
                            const float medSz = 44.0f * scale;
                            const ImVec2 m0(c0.x + 10.0f * scale, c0.y + (cardH - medSz) * 0.5f);
                            DrawNpcMedallion(dl, npc, st, m0, medSz, affTex, mgmtTex, scale);

                            const float tx0 = m0.x + medSz + 10.0f * scale;
                            const float maxTx = c1.x - 10.0f * scale;

                            // Line 1: Name + marriage rings + right-aligned synergy counts
                            const char* pName = PrimaryName(npc, ptBr);
                            const ImVec2 nts = ImGui::CalcTextSize(pName);
                            const float y1 = c0.y + 8.0f * scale;
                            dl->AddText(ImVec2(tx0, y1),
                                        st.status >= Bonds::kStatusRecruited ? IM_COL32(182, 234, 196, 255)
                                                                             : IM_COL32(238, 232, 220, 255),
                                        pName);
                            float curX = tx0 + nts.x + 8.0f * scale;
                            if (npc.marriageable > 0)
                            {
                                DrawMarriageRings(dl, ImVec2(curX + 6.0f * scale, y1 + nts.y * 0.52f),
                                                  4.0f * scale, npc.marriageable == 2, scale);
                                curX += 18.0f * scale;
                            }

                            // Compact Friendly / Hostile counts on far right of Line 1
                            if (smallFont) ImGui::PushFont(smallFont);
                            float rightX = maxTx;
                            if (npc.hostileCount > 0)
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
                            if (npc.friendlyCount > 0)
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

                            // Line 2: Faction + Role badges
                            float p2x = tx0;
                            const float y2 = c0.y + 27.0f * scale;
                            auto cardPill = [&](const char* txt, ImU32 bg, ImU32 bd, ImU32 fg) {
                                const float estW = ImGui::CalcTextSize(txt).x + 12.0f * scale;
                                if (p2x + estW > maxTx) return;
                                float ow = 0.0f;
                                DrawInlinePill(dl, ImVec2(p2x, y2), txt, bg, bd, fg, scale, ow);
                                p2x += ow + 4.0f * scale;
                            };
                            const char* fac = FactionLabel(npc, ptBr);
                            if (fac[0])
                                cardPill(fac, IM_COL32(30, 34, 42, 220), IM_COL32(124, 118, 102, 150), IM_COL32(214, 208, 194, 235));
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
                            else if ((npc.roles & Bonds::kRoleEmploy) != 0)
                            {
                                cardPill(TrCtx("Employable#singular", TR("Employable")),
                                         IM_COL32(38, 34, 24, 225), IM_COL32(174, 148, 96, 185), IM_COL32(236, 220, 178, 245));
                            }
                            else if ((npc.roles & Bonds::kRoleSkillWorker) != 0)
                            {
                                cardPill(TR("Worker"),  IM_COL32(34, 31, 24, 225), IM_COL32(184, 154, 98, 190),  IM_COL32(238, 220, 176, 245));
                            }

                            // Line 3: Top 2-3 skill pills OR notable buff title
                            const float y3 = c0.y + 46.0f * scale;
                            dl->PushClipRect(ImVec2(tx0, y3 - 1.0f), ImVec2(maxTx, c1.y - 2.0f * scale), true);
                            if (!npc.skillKeys.empty())
                            {
                                std::string skLine;
                                const size_t showN = std::min<size_t>(npc.skillKeys.size(), 3);
                                for (size_t si = 0; si < showN; ++si)
                                {
                                    if (const auto* sk = Bonds::FindSkill(npc.skillKeys[si]))
                                    {
                                        if (!skLine.empty()) skLine += " · ";
                                        skLine += (ptBr && !sk->namePtBr.empty()) ? sk->namePtBr : sk->nameEn;
                                    }
                                }
                                if (npc.skillKeys.size() > 3)
                                    skLine += " +" + std::to_string(npc.skillKeys.size() - 3);
                                dl->AddText(ImVec2(tx0, y3), IM_COL32(178, 174, 164, 235), skLine.c_str());
                            }
                            else if (npc.IsNotable())
                            {
                                const std::string& bTxt = (ptBr && !npc.buffPtBr.empty()) ? npc.buffPtBr : npc.buffEn;
                                const size_t colon = bTxt.find(':');
                                const std::string title = (colon != std::string::npos) ? bTxt.substr(0, colon) : bTxt;
                                dl->AddText(ImVec2(tx0, y3), IM_COL32(228, 202, 140, 235), title.c_str());
                            }
                            dl->PopClipRect();
                            if (smallFont) ImGui::PopFont();

                            ImGui::Dummy(ImVec2(listW, 3.0f * scale));
                            ImGui::PopID();
                        }
                    }
                }
            }
        }
        ImGui::EndChild();

        // RIGHT PANE: Contextual Detail Drawer (~40%)
        ImGui::SameLine(0.0f, gap);
        if (ImGui::BeginChild("##bonds_detail", ImVec2(rightW, fullH), ImGuiChildFlags_Borders))
        {
            const Bonds::BondNpc* sel = s_selCharKey ? Bonds::Find(s_selCharKey) : nullptr;
            if (!sel)
            {
                ml::ui::Widgets::DrawEmptyState(TR("Select a Bond"), TR("Click any NPC or synergy partner to inspect details."), headFont, scale);
            }
            else
            {
                DrawDetailDrawer(*sel, ptBr, scale, headFont, smallFont, affTex, mgmtTex);
            }
        }
        ImGui::EndChild();
    }
}

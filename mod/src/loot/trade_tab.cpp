#include "loot/trade_tab.h"

#include "core/mappins.h"
#include "core/text.h"
#include "gui/crimson_theme.h"
#include "loot/bonds.h"
#include "loot/trade.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace ml::gui
{
    namespace
    {
        static char                  s_tradeQuery[128] = "";
        static Trade::MatchFilter    s_tradeFilter     = Trade::MatchFilter::Sells;
        static Trade::LocationFilter s_locFilter       = Trade::LocationFilter::All;

        static bool IsPtBrUi()
        {
            const char* lang = Text::Language();
            return lang && _strnicmp(lang, "pt", 2) == 0;
        }
    }

    void ResetTradeTabState()
    {
        s_tradeQuery[0] = '\0';
        s_tradeFilter = Trade::MatchFilter::Sells;
        s_locFilter   = Trade::LocationFilter::All;
    }

    static void DrawTradeTabInner(float scale, ImFont* headFont, ImFont* smallFont)
    {
        if (!Trade::Loaded())
            Trade::LoadCatalog();

        const bool ptBr = IsPtBrUi();
        const bool spoilerMode = MapPins::GetOptions().noSpoilers || Bonds::SpoilerMode();

        const ImVec4 kAccent   = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
        const ImVec4 kGoldDim(kAccent.x * 0.78f, kAccent.y * 0.78f, kAccent.z * 0.78f, 1.0f);
        const ImVec4 kEmerald  = ml::ui::Tokens::kSageText;
        const ImVec4 kMuted    = ml::ui::Tokens::kMutedText;
        const ImU32  uAccent   = ImGui::ColorConvertFloat4ToU32(kAccent);
        const ImU32  uEmerald  = ImGui::ColorConvertFloat4ToU32(ml::ui::Tokens::kSageGood);

        // Header
        if (headFont) ImGui::PushFont(headFont);
        ImGui::TextColored(kAccent, "%s", TR("Trade Outposts"));
        if (headFont) ImGui::PopFont();
        ImGui::TextColored(kMuted, "%s", TR("Search any Packaged Trade Good, outpost, region, or Trade Manager (EN/PT-BR)."));
        ml::ui::Widgets::GradientDivider(scale, 5.0f);

        if (!Trade::Loaded())
        {
            ml::ui::Widgets::DrawEmptyState(
                TR("Trade Outposts"),
                TR("Trade outpost catalog could not be loaded."),
                headFont, scale, 120.0f);
            return;
        }

        // Search input + clear chip
        const float availW = ImGui::GetContentRegionAvail().x;
        const bool hasQuery = s_tradeQuery[0] != '\0';
        const float clearW = hasQuery ? (72.0f * scale) : 0.0f;
        const float searchW = std::max(180.0f * scale, availW - clearW - (hasQuery ? 8.0f * scale : 0.0f));
        ml::ui::Widgets::SearchInput("##trade_search",
                                     TR("Search trade good, outpost, region, or manager..."),
                                     s_tradeQuery, sizeof s_tradeQuery, searchW, scale, false);
        if (hasQuery)
        {
            ImGui::SameLine(0.0f, 8.0f * scale);
            if (ml::ui::Widgets::FilterChip(TR("Clear"), false, IM_COL32(196, 62, 62, 230), scale, 12.0f, 6.0f))
                s_tradeQuery[0] = '\0';
        }

        // Mode filter chips (Sells / Buys / All)
        ImGui::Spacing();
        if (ml::ui::Widgets::FilterChip(TR("Sells"), s_tradeFilter == Trade::MatchFilter::Sells, uEmerald, scale, 11.0f, 4.5f))
            s_tradeFilter = Trade::MatchFilter::Sells;
        ImGui::SameLine(0.0f, 6.0f * scale);
        if (ml::ui::Widgets::FilterChip(TR("Buys / Demand"), s_tradeFilter == Trade::MatchFilter::Buys, uAccent, scale, 11.0f, 4.5f))
            s_tradeFilter = Trade::MatchFilter::Buys;
        ImGui::SameLine(0.0f, 6.0f * scale);
        if (ml::ui::Widgets::FilterChip(TR("All"), s_tradeFilter == Trade::MatchFilter::All, uAccent, scale, 11.0f, 4.5f))
            s_tradeFilter = Trade::MatchFilter::All;

        ImGui::SameLine(0.0f, 16.0f * scale);
        if (ml::ui::Widgets::FilterChip(TR("Outposts"), s_locFilter == Trade::LocationFilter::Outposts, uAccent, scale, 10.0f, 4.5f))
            s_locFilter = (s_locFilter == Trade::LocationFilter::Outposts) ? Trade::LocationFilter::All : Trade::LocationFilter::Outposts;
        ImGui::SameLine(0.0f, 6.0f * scale);
        if (ml::ui::Widgets::FilterChip(TR("Wild Stalls"), s_locFilter == Trade::LocationFilter::Wild, uEmerald, scale, 10.0f, 4.5f))
            s_locFilter = (s_locFilter == Trade::LocationFilter::Wild) ? Trade::LocationFilter::All : Trade::LocationFilter::Wild;

        const std::vector<Trade::TradeMatch> matches = Trade::Query(s_tradeQuery, s_tradeFilter, spoilerMode, {}, s_locFilter);

        ImGui::SameLine(0.0f, 14.0f * scale);
        if (!spoilerMode)
        {
            ImGui::TextColored(kGoldDim, TR("%d location(s) · %d trade goods"),
                               static_cast<int>(matches.size()),
                               s_tradeFilter == Trade::MatchFilter::Sells ? Trade::DistinctSoldGoodCount() : Trade::DistinctGoodCount());
        }
        else
        {
            ImGui::TextColored(kEmerald, "%s", TR("Spoiler Mode: unmet managers & outposts masked"));
        }

        ml::ui::Widgets::GradientDivider(scale, 5.0f);

        if (matches.empty())
        {
            ml::ui::Widgets::DrawEmptyState(
                TR("Trade Outposts"),
                spoilerMode
                    ? TR("No matching trade goods or discovered outposts found. Meet Trade Managers in-game or disable Spoiler Mode.")
                    : TR("No matching trade outposts or trade goods found."),
                headFont, scale, 130.0f);
            return;
        }

        ImGui::PushStyleColor(ImGuiCol_Border, ml::ui::Tokens::kHairline);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.045f, 0.052f, 0.066f, 0.55f));
        if (ImGui::BeginChild("##trade_results", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None))
        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float listW = std::max(200.0f, ImGui::GetContentRegionAvail().x - 6.0f * scale);
            const ml::ui::Widgets::FrameMetrics sampleFm =
                ml::ui::Widgets::ComputeBannerFrameMetrics(ImVec2(0.0f, 0.0f), ImVec2(listW, 120.0f * scale), scale);
            const float padL = std::max(sampleFm.contentMin.x + 2.0f * scale, 18.0f * scale);
            const float padR = std::max(sampleFm.contentMin.x, 16.0f * scale);
            const float padY = std::max(sampleFm.contentMin.y + 2.0f * scale, 14.0f * scale);
            const float innerW = std::max(140.0f, listW - padL - padR);

            for (const Trade::TradeMatch& m : matches)
            {
                const Trade::TradeOutpost& op = *m.outpost;
                ImGui::PushID(static_cast<int>(op.storeKey));

                const std::string outpostName = Trade::DisplayOutpostName(op, ptBr, spoilerMode, m.discovered);
                const std::string regionName  = Trade::DisplayRegionName(op, ptBr, spoilerMode, m.discovered);
                const std::string guildName   = Trade::DisplayGuildName(op, ptBr, spoilerMode, m.discovered);
                const std::string managerName = Trade::DisplayManagerName(op, ptBr, spoilerMode, m.discovered);

                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                dl->ChannelsSplit(2);
                dl->ChannelsSetCurrent(1);

                ImGui::SetCursorScreenPos(ImVec2(p0.x + padL, p0.y + padY));
                ImGui::BeginGroup();
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + innerW);

                // Outpost Title + Region pill + Wild Stall badge
                ImGui::TextColored(kAccent, "%s", outpostName.c_str());
                ImGui::SameLine(0.0f, 10.0f * scale);
                ImGui::TextColored(kEmerald, "[%s]", regionName.c_str());
                if (op.isWild && (!spoilerMode || m.discovered))
                {
                    ImGui::SameLine(0.0f, 8.0f * scale);
                    ImGui::TextColored(kGoldDim, "[%s]", TR("Wild Stall"));
                }

                if (smallFont) ImGui::PushFont(smallFont);
                ImGui::TextColored(kMuted, "%s: %s  ·  %s",
                                   TR("Trade Manager"), managerName.c_str(), guildName.c_str());
                if (smallFont) ImGui::PopFont();

                // Sold trade goods
                if (!m.matchedSells.empty())
                {
                    ImGui::Spacing();
                    ImGui::TextColored(kEmerald, "%s (%d):", TR("Sells"), static_cast<int>(m.matchedSells.size()));
                    const float maxChipX = p0.x + padL + innerW;
                    bool first = true;
                    for (const Trade::TradeOffer* offer : m.matchedSells)
                    {
                        const Trade::TradeGood* g = Trade::FindGood(offer->itemKey);
                        if (!g) continue;
                        const std::string gName = Trade::DisplayGoodName(*g, ptBr);
                        char chip[224];
                        if (offer->stock > 0)
                            std::snprintf(chip, sizeof chip, "%s (x%d)##tg_%u", gName.c_str(), offer->stock, offer->itemKey);
                        else
                            std::snprintf(chip, sizeof chip, "%s##tg_%u", gName.c_str(), offer->itemKey);

                        const float chipW = ImGui::CalcTextSize(chip, nullptr, true).x + 16.0f * scale;
                        if (!first && ImGui::GetItemRectMax().x + chipW + 6.0f * scale < maxChipX)
                            ImGui::SameLine(0.0f, 6.0f * scale);
                        first = false;

                        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.09f, 0.19f, 0.14f, 0.88f));
                        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.14f, 0.28f, 0.20f, 0.96f));
                        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.18f, 0.34f, 0.24f, 1.0f));
                        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.369f, 0.612f, 0.463f, 0.58f));
                        ImGui::PushStyleColor(ImGuiCol_Text, ml::ui::Tokens::kIvoryText);
                        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f * scale);
                        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f * scale);
                        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f * scale, 3.0f * scale));
                        if (ImGui::Button(chip))
                            std::snprintf(s_tradeQuery, sizeof s_tradeQuery, "%s", gName.c_str());
                        if (ImGui::BeginItemTooltip())
                        {
                            ImGui::TextUnformatted(TR("Click to find all outposts trading this item"));
                            ImGui::EndTooltip();
                        }
                        ImGui::PopStyleVar(3);
                        ImGui::PopStyleColor(5);
                    }
                }

                // Bought / demanded trade goods (clickable chips jump to where sold)
                if (!m.matchedBuys.empty())
                {
                    ImGui::Spacing();
                    ImGui::TextColored(kGoldDim, "%s (%d):", TR("Buys / Demand"), static_cast<int>(m.matchedBuys.size()));
                    const float maxChipX = p0.x + padL + innerW;
                    bool first = true;
                    for (const Trade::TradeOffer* offer : m.matchedBuys)
                    {
                        const Trade::TradeGood* g = Trade::FindGood(offer->itemKey);
                        if (!g) continue;
                        const std::string gName = Trade::DisplayGoodName(*g, ptBr);
                        char chip[224];
                        std::snprintf(chip, sizeof chip, "%s##tgb_%u", gName.c_str(), offer->itemKey);

                        const float chipW = ImGui::CalcTextSize(chip, nullptr, true).x + 16.0f * scale;
                        if (!first && ImGui::GetItemRectMax().x + chipW + 6.0f * scale < maxChipX)
                            ImGui::SameLine(0.0f, 6.0f * scale);
                        first = false;

                        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.14f, 0.08f, 0.88f));
                        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.28f, 0.22f, 0.11f, 0.96f));
                        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.34f, 0.27f, 0.14f, 1.0f));
                        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.52f));
                        ImGui::PushStyleColor(ImGuiCol_Text, ml::ui::Tokens::kIvoryText);
                        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f * scale);
                        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f * scale);
                        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f * scale, 3.0f * scale));
                        if (ImGui::Button(chip))
                        {
                            std::snprintf(s_tradeQuery, sizeof s_tradeQuery, "%s", gName.c_str());
                            s_tradeFilter = Trade::HasSeller(offer->itemKey)
                                ? Trade::MatchFilter::Sells
                                : Trade::MatchFilter::All;
                        }
                        if (ImGui::BeginItemTooltip())
                        {
                            ImGui::TextUnformatted(TR("Click to see where this item is sold"));
                            ImGui::EndTooltip();
                        }
                        ImGui::PopStyleVar(3);
                        ImGui::PopStyleColor(5);
                    }
                }

                ImGui::PopTextWrapPos();
                ImGui::EndGroup();

                const ImVec2 p1(p0.x + listW, ImGui::GetItemRectMax().y + padY);
                const ml::ui::Widgets::FrameMetrics fm = ml::ui::Widgets::ComputeBannerFrameMetrics(p0, p1, scale);
                dl->ChannelsSetCurrent(0);

                // Signature textured obsidian panorama (strictly inside mid-rail bounds) + sculpted filigree banner frame
                ml::ui::Widgets::DrawTexturedObsidianPanorama(
                    dl, fm.bgMin, fm.bgMax, static_cast<int>(op.storeKey),
                    m.discovered ? IM_COL32(228, 224, 214, 232) : IM_COL32(188, 194, 206, 212),
                    scale);
                const ImU32 frameTint = m.discovered
                    ? ImGui::ColorConvertFloat4ToU32(ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.80f))
                    : IM_COL32(138, 134, 128, 155);
                ml::ui::Widgets::DrawWideBannerFrame(dl, p0, p1, frameTint, scale);

                // Subtle left status accent bar clipped strictly inside innerRect & clear of corner scrolls
                const ImU32 barCol = m.discovered
                    ? IM_COL32(110, 190, 138, 220)
                    : IM_COL32(150, 134, 102, 165);
                const float barY0 = std::min(p1.y - fm.cornerScrollH, fm.innerMin.y + std::max(8.0f * scale, fm.cornerScrollH * 0.65f));
                const float barY1 = std::max(barY0 + 6.0f * scale, fm.innerMax.y - std::max(8.0f * scale, fm.cornerScrollH * 0.65f));
                dl->AddRectFilled(ImVec2(fm.innerMin.x + 2.0f * scale, barY0),
                                  ImVec2(fm.innerMin.x + 4.4f * scale, barY1),
                                  barCol, 1.5f * scale);

                dl->ChannelsMerge();

                ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y + 8.0f * scale));
                ImGui::Dummy(ImVec2(0.0f, 0.0f));
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleColor(2);
    }

    void DrawTradeTab(float scale, ImFont* headFont, ImFont* smallFont)
    {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * scale, 10.0f * scale));
        const bool open = ImGui::BeginChild("##trade_root", ImVec2(0.0f, 0.0f),
                                            ImGuiChildFlags_AlwaysUseWindowPadding,
                                            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                                            ImGuiWindowFlags_NoBackground);
        ImGui::PopStyleVar();
        if (open)
            DrawTradeTabInner(scale, headFont, smallFont);
        ImGui::EndChild();
    }
}

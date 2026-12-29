#include "crimson_theme.h"
#include "../hooks/dx12_hook.h"

#include <imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>

namespace ml::ui
{
    PaletteColors GetPaletteColors(int palette)
    {
        palette = std::clamp(palette, 0, 5);
        PaletteColors p{ Tokens::kGoldChamp, Tokens::kGoldDim, Tokens::kCrimsonBase, Tokens::kCrimsonHi };
        switch (palette)
        {
            case 1: p.gold = ImVec4(0.46f, 0.70f, 0.91f, 1.0f); p.goldDim = ImVec4(0.38f, 0.59f, 0.79f, 1.0f); p.crimson = ImVec4(0.10f, 0.27f, 0.44f, 1.0f); p.crimsonHi = ImVec4(0.16f, 0.39f, 0.60f, 1.0f); break;
            case 2: p.gold = ImVec4(0.43f, 0.78f, 0.60f, 1.0f); p.goldDim = ImVec4(0.30f, 0.59f, 0.44f, 1.0f); p.crimson = ImVec4(0.08f, 0.32f, 0.22f, 1.0f); p.crimsonHi = ImVec4(0.12f, 0.46f, 0.31f, 1.0f); break;
            case 3: p.gold = ImVec4(0.72f, 0.57f, 0.90f, 1.0f); p.goldDim = ImVec4(0.62f, 0.48f, 0.81f, 1.0f); p.crimson = ImVec4(0.31f, 0.16f, 0.43f, 1.0f); p.crimsonHi = ImVec4(0.43f, 0.23f, 0.59f, 1.0f); break;
            case 4: p.gold = ImVec4(0.88f, 0.55f, 0.31f, 1.0f); p.goldDim = ImVec4(0.78f, 0.48f, 0.27f, 1.0f); p.crimson = ImVec4(0.42f, 0.20f, 0.10f, 1.0f); p.crimsonHi = ImVec4(0.57f, 0.27f, 0.13f, 1.0f); break;
            case 5: p.gold = ImVec4(0.61f, 0.70f, 0.76f, 1.0f); p.goldDim = ImVec4(0.50f, 0.59f, 0.67f, 1.0f); p.crimson = ImVec4(0.23f, 0.29f, 0.34f, 1.0f); p.crimsonHi = ImVec4(0.32f, 0.40f, 0.47f, 1.0f); break;
            default: break;
        }
        return p;
    }

    void ApplyCrimsonTheme(float scale, int palette)
    {
        const PaletteColors pal = GetPaletteColors(palette);
        const ImVec4 gold = pal.gold;
        const ImVec4 crimson = pal.crimson;
        const ImVec4 crimsonHi = pal.crimsonHi;
        ImGuiStyle& s = ImGui::GetStyle();
        s.WindowRounding    = 8.0f * scale;
        s.ChildRounding     = 6.0f * scale;
        s.FrameRounding     = 5.0f * scale;
        s.GrabRounding      = 5.0f * scale;
        s.TabRounding       = 6.0f * scale;
        s.PopupRounding     = 7.0f * scale;
        s.ScrollbarRounding = 5.0f * scale;

        s.WindowBorderSize  = 1.0f;
        s.ChildBorderSize   = 0.0f;
        s.FrameBorderSize   = 0.0f;
        s.PopupBorderSize   = 1.0f;
        s.TabBorderSize     = 0.0f;
        s.TabBarBorderSize  = 1.0f;

        s.WindowPadding     = ImVec2(20.0f * scale, 18.0f * scale);
        s.FramePadding      = ImVec2(12.0f * scale, 8.0f * scale);
        s.ItemSpacing       = ImVec2(10.0f * scale, 10.0f * scale);
        s.ItemInnerSpacing  = ImVec2(8.0f * scale, 6.0f * scale);
        s.CellPadding       = ImVec2(9.0f * scale, 7.0f * scale);
        s.ScrollbarSize     = 12.0f * scale;
        s.GrabMinSize       = 26.0f * scale;
        s.DisabledAlpha     = 0.76f;

        const ImVec4 disabledTint(
            Tokens::kDisabledText.x * 0.90f + gold.x * 0.10f,
            Tokens::kDisabledText.y * 0.90f + gold.y * 0.10f,
            Tokens::kDisabledText.z * 0.90f + gold.z * 0.10f,
            1.00f);

        ImVec4* c = s.Colors;
        c[ImGuiCol_Text]                 = Tokens::kIvoryText;
        c[ImGuiCol_TextDisabled]         = disabledTint;
        c[ImGuiCol_WindowBg]             = Tokens::kObsidianBg;
        c[ImGuiCol_ChildBg]              = ImVec4(Tokens::kElevatedBg.x, Tokens::kElevatedBg.y, Tokens::kElevatedBg.z, 0.44f);
        c[ImGuiCol_PopupBg]              = ImVec4(Tokens::kObsidianBg.x, Tokens::kObsidianBg.y, Tokens::kObsidianBg.z, 0.97f);
        c[ImGuiCol_Border]               = Tokens::kHairline;
        c[ImGuiCol_BorderShadow]         = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
        c[ImGuiCol_FrameBg]              = Tokens::kRecessedBg;
        c[ImGuiCol_FrameBgHovered]       = ImVec4(0.125f, 0.137f, 0.165f, 0.98f);
        c[ImGuiCol_FrameBgActive]        = ImVec4(crimson.x, crimson.y, crimson.z, 0.60f);
        c[ImGuiCol_TitleBg]              = Tokens::kElevatedBg;
        c[ImGuiCol_TitleBgActive]        = Tokens::kElevatedBg;
        c[ImGuiCol_TitleBgCollapsed]     = Tokens::kObsidianBg;
        c[ImGuiCol_ScrollbarBg]          = ImVec4(0.035f, 0.040f, 0.052f, 0.62f);
        c[ImGuiCol_ScrollbarGrab]        = ImVec4(gold.x * 0.72f, gold.y * 0.72f, gold.z * 0.72f, 0.46f);
        c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(gold.x, gold.y, gold.z, 0.72f);
        c[ImGuiCol_ScrollbarGrabActive]  = ImVec4(gold.x, gold.y, gold.z, 0.94f);
        c[ImGuiCol_CheckMark]            = gold;
        c[ImGuiCol_SliderGrab]           = gold;
        c[ImGuiCol_SliderGrabActive]     = crimsonHi;
        c[ImGuiCol_Button]               = ImVec4(0.105f, 0.114f, 0.137f, 0.92f);
        c[ImGuiCol_ButtonHovered]        = ImVec4(gold.x, gold.y, gold.z, 0.24f);
        c[ImGuiCol_ButtonActive]         = ImVec4(crimsonHi.x, crimsonHi.y, crimsonHi.z, 0.65f);
        c[ImGuiCol_TextSelectedBg]       = ImVec4(gold.x, gold.y, gold.z, 0.30f);
        c[ImGuiCol_Header]               = ImVec4(gold.x, gold.y, gold.z, 0.18f);
        c[ImGuiCol_HeaderHovered]        = ImVec4(gold.x, gold.y, gold.z, 0.28f);
        c[ImGuiCol_HeaderActive]         = ImVec4(gold.x, gold.y, gold.z, 0.38f);
        c[ImGuiCol_Separator]            = ImVec4(Tokens::kHairline.x, Tokens::kHairline.y, Tokens::kHairline.z, 0.62f);
        c[ImGuiCol_SeparatorHovered]     = Tokens::kHairlineHi;
        c[ImGuiCol_SeparatorActive]      = gold;
        c[ImGuiCol_ResizeGrip]           = Tokens::kHairline;
        c[ImGuiCol_ResizeGripHovered]    = Tokens::kHairlineHi;
        c[ImGuiCol_ResizeGripActive]     = gold;
    }

    namespace Widgets
    {
        static float Animate01(ImGuiID id, bool target, float speed = 10.0f)
        {
            struct AnimEntry { float value; int lastFrame; };
            static std::unordered_map<ImGuiID, AnimEntry> s_anim;
            static int s_lastPruneFrame = 0;
            const int frame = ImGui::GetFrameCount();
            if (s_anim.size() > 2048 || frame - s_lastPruneFrame >= 600)
            {
                s_lastPruneFrame = frame;
                for (auto it = s_anim.begin(); it != s_anim.end(); )
                {
                    if (frame - it->second.lastFrame > 300)
                        it = s_anim.erase(it);
                    else
                        ++it;
                }
            }
            auto it = s_anim.find(id);
            if (it == s_anim.end())
            {
                const float v = target ? 1.0f : 0.0f;
                s_anim.emplace(id, AnimEntry{ v, frame });
                return v;
            }
            it->second.lastFrame = frame;
            const float dst = target ? 1.0f : 0.0f;
            const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.001f, 0.05f);
            it->second.value += (dst - it->second.value) * std::min(1.0f, dt * speed);
            if (std::fabs(dst - it->second.value) < 0.005f) it->second.value = dst;
            return it->second.value;
        }

        static ImU32 LerpU32(const ImVec4& a, const ImVec4& b, float t)
        {
            return ImGui::ColorConvertFloat4ToU32(ImVec4(
                a.x + (b.x - a.x) * t,
                a.y + (b.y - a.y) * t,
                a.z + (b.z - a.z) * t,
                a.w + (b.w - a.w) * t));
        }

        static inline bool IsRectVisibleInDrawList(const ImDrawList* dl, ImVec2 p0, ImVec2 p1)
        {
            const ImVec2 cMin = dl->GetClipRectMin();
            const ImVec2 cMax = dl->GetClipRectMax();
            return p1.x >= cMin.x && p0.x <= cMax.x && p1.y >= cMin.y && p0.y <= cMax.y;
        }

        static const char* FitTextToWidthBuf(ImFont* font, float size, const char* text, const char* textEnd,
                                             float maxWidth, char* outBuf, size_t outSz, bool* outTruncated = nullptr)
        {
            if (outTruncated) *outTruncated = false;
            if (!outBuf || outSz == 0) return "";
            outBuf[0] = '\0';
            if (!text || text == textEnd) return outBuf;
            const size_t len = textEnd ? static_cast<size_t>(textEnd - text) : std::strlen(text);
            if (len == 0) return outBuf;

            auto copyBounded = [&](const char* src, size_t n) {
                const size_t cpy = std::min(n, outSz - 1);
                std::memcpy(outBuf, src, cpy);
                outBuf[cpy] = '\0';
            };

            if (!font || maxWidth <= 0.0f || font->CalcTextSizeA(size, FLT_MAX, 0.0f, text, text + len).x <= maxWidth)
            {
                copyBounded(text, len);
                return outBuf;
            }

            static constexpr const char kEllipsis[] = "\xE2\x80\xA6";
            static constexpr size_t kEllipsisLen = 3;
            if (outSz <= kEllipsisLen)
                return outBuf;

            size_t cut = std::min(len, outSz - 1 - kEllipsisLen);
            std::memcpy(outBuf, text, cut);
            while (cut > 0)
            {
                --cut;
                while (cut > 0 && (static_cast<unsigned char>(outBuf[cut]) & 0xC0) == 0x80) --cut;
                std::memcpy(outBuf + cut, kEllipsis, kEllipsisLen);
                outBuf[cut + kEllipsisLen] = '\0';
                if (font->CalcTextSizeA(size, FLT_MAX, 0.0f, outBuf, outBuf + cut + kEllipsisLen).x <= maxWidth)
                {
                    if (outTruncated) *outTruncated = true;
                    return outBuf;
                }
            }
            if (font->CalcTextSizeA(size, FLT_MAX, 0.0f, kEllipsis, kEllipsis + kEllipsisLen).x <= maxWidth)
            {
                std::memcpy(outBuf, kEllipsis, kEllipsisLen);
                outBuf[kEllipsisLen] = '\0';
            }
            else
            {
                outBuf[0] = '\0';
            }
            if (outTruncated) *outTruncated = true;
            return outBuf;
        }

        void GradientDivider(float scale, float padY)
        {
            ImGui::Dummy(ImVec2(0.0f, padY * scale));
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const float w = std::max(32.0f, ImGui::GetContentRegionAvail().x);
            const float y = std::floor(p0.y) + 0.5f;
            const float h = std::max(1.0f, 1.0f * scale);
            const ImVec4 ac = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
            const ImU32 cZero = ImGui::ColorConvertFloat4ToU32(ImVec4(ac.x, ac.y, ac.z, 0.0f));
            const ImU32 cMid  = ImGui::ColorConvertFloat4ToU32(ImVec4(ac.x, ac.y, ac.z, 0.34f));
            const float midX = p0.x + w * 0.5f;
            dl->AddRectFilledMultiColor(ImVec2(p0.x, y), ImVec2(midX, y + h), cZero, cMid, cMid, cZero);
            dl->AddRectFilledMultiColor(ImVec2(midX, y), ImVec2(p0.x + w, y + h), cMid, cZero, cZero, cMid);
            ImGui::Dummy(ImVec2(0.0f, (padY + 1.0f) * scale));
        }

        struct CardState { ImVec2 topLeft; float width; float padX; float padY; float prevWorkMaxX; float prevContentMaxX; };
        static CardState s_cardStack[8];
        static int       s_cardDepth = 0;
        static float     s_cardExtraPadX = 0.0f;
        static float     s_cardExtraPadY = 0.0f;

        void SetSectionCardExtraPad(float extraPadX, float extraPadY)
        {
            s_cardExtraPadX = extraPadX;
            s_cardExtraPadY = extraPadY;
        }

        void SectionCardBegin(const char* id, const char* title, const char* subtitle, ImFont* headFont, float scale)
        {
            // Safe inset derived from measured card_filigree_frame geometry (dstCorner=40*scale => straight~8.7px, scroll~35.6x32px)
            const float padX = (20.0f + s_cardExtraPadX) * scale;
            const float padY = (17.0f + s_cardExtraPadY) * scale;
            const float w = std::max(200.0f, ImGui::GetContentRegionAvail().x);
            const float innerW = std::max(140.0f, w - padX * 2.0f);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->ChannelsSplit(2);
            dl->ChannelsSetCurrent(1);

            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            ImGuiWindow* win = ImGui::GetCurrentWindow();
            const float prevWorkMaxX = win->WorkRect.Max.x;
            const float prevContentMaxX = win->ContentRegionRect.Max.x;
            if (s_cardDepth < 8)
                s_cardStack[s_cardDepth++] = { p0, w, padX, padY, prevWorkMaxX, prevContentMaxX };

            win->WorkRect.Max.x = p0.x + padX + innerW;
            win->ContentRegionRect.Max.x = p0.x + padX + innerW;

            ImGui::SetCursorScreenPos(ImVec2(p0.x + padX, p0.y + padY));
            const float localWrapEndX = ImGui::GetCursorPosX() + innerW;
            ImGui::BeginGroup();
            ImGui::PushID(id);
            ImGui::PushItemWidth(innerW);
            ImGui::PushTextWrapPos(localWrapEndX);

            if (title && title[0])
            {
                if (headFont) ImGui::PushFont(headFont);
                ImGui::TextColored(Tokens::kIvoryText, "%s", title);
                if (headFont) ImGui::PopFont();
            }
            if (subtitle && subtitle[0])
                ImGui::TextColored(Tokens::kMutedText, "%s", subtitle);

            if ((title && title[0]) || (subtitle && subtitle[0]))
            {
                const ImVec2 d0 = ImGui::GetCursorScreenPos();
                const float dy = std::floor(d0.y) + 0.5f;
                const float dh = std::max(1.0f, 1.0f * scale);
                const ImVec4 ac = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
                const ImU32 cLeft = ImGui::ColorConvertFloat4ToU32(ImVec4(ac.x, ac.y, ac.z, 0.36f));
                const ImU32 cFade = ImGui::ColorConvertFloat4ToU32(ImVec4(ac.x, ac.y, ac.z, 0.0f));
                dl->AddRectFilledMultiColor(ImVec2(d0.x, dy), ImVec2(d0.x + innerW, dy + dh), cLeft, cFade, cFade, cLeft);
                ImGui::Dummy(ImVec2(0.0f, 6.0f * scale));
            }
        }

        void SectionCardEnd(float scale, ImU32 accentCol)
        {
            ImGui::PopTextWrapPos();
            ImGui::PopItemWidth();
            ImGui::PopID();
            ImGui::EndGroup();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const CardState st = (s_cardDepth > 0) ? s_cardStack[--s_cardDepth] : CardState{ ImGui::GetItemRectMin(), ImGui::GetContentRegionAvail().x, 20.0f * scale, 17.0f * scale, 0.0f, 0.0f };
            ImGuiWindow* win = ImGui::GetCurrentWindow();
            if (st.prevWorkMaxX > 0.0f) win->WorkRect.Max.x = st.prevWorkMaxX;
            if (st.prevContentMaxX > 0.0f) win->ContentRegionRect.Max.x = st.prevContentMaxX;

            const ImVec2 p1(st.topLeft.x + st.width, ImGui::GetItemRectMax().y + st.padY);

            dl->ChannelsSetCurrent(0);
            const ImVec4 styleAccent = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
            const ImU32 cardAccent = (accentCol != 0) ? accentCol : ImGui::ColorConvertFloat4ToU32(ImVec4(styleAccent.x * 0.85f, styleAccent.y * 0.85f, styleAccent.z * 0.85f, 1.0f));
            DrawTexturedSectionCard(dl, st.topLeft, p1, cardAccent, scale);
            dl->ChannelsMerge();

            ImGui::SetCursorScreenPos(ImVec2(st.topLeft.x, p1.y + 8.0f * scale));
            ImGui::Dummy(ImVec2(0.0f, 0.0f));
        }

        void DrawEmptyState(const char* title, const char* hint, ImFont* headFont, float scale, float minHeight)
        {
            const float availW = std::max(140.0f * scale, ImGui::GetContentRegionAvail().x);
            const float padX = 20.0f * scale;
            const float padY = 16.0f * scale;
            const float wrapW = std::max(80.0f * scale, availW - padX * 2.0f);

            ImFont* tFont = headFont ? headFont : ImGui::GetFont();
            const float tSz = tFont->FontSize;
            ImFont* hFont = ImGui::GetFont();
            const float hSz = hFont->FontSize;

            const bool hasTitle = (title && title[0]);
            const bool hasHint  = (hint && hint[0]);
            const ImVec2 tSize = hasTitle ? tFont->CalcTextSizeA(tSz, wrapW, wrapW, title) : ImVec2(0.0f, 0.0f);
            const ImVec2 hSize = hasHint  ? hFont->CalcTextSizeA(hSz, wrapW, wrapW, hint)  : ImVec2(0.0f, 0.0f);
            const float ornH = 12.0f * scale;
            const float gapTH = (hasTitle && hasHint) ? 6.0f * scale : 0.0f;
            const float contentH = ornH + 6.0f * scale + tSize.y + gapTH + hSize.y;
            const float boxH = std::max(minHeight * scale, contentH + padY * 2.0f);

            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const ImVec2 p1(p0.x + availW, p0.y + boxH);
            ImDrawList* dl = ImGui::GetWindowDrawList();

            dl->AddRectFilled(p0, p1, IM_COL32(12, 14, 19, 232), 4.0f * scale);
            DrawTexturedObsidianPanorama(dl, ImVec2(p0.x + 1.0f, p0.y + 1.0f), ImVec2(p1.x - 1.0f, p1.y - 1.0f),
                                         917, IM_COL32(228, 232, 240, 212), scale);
            const ImVec4 accent = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
            const ImU32 accentU32 = ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.42f));
            const ImU32 rimU32 = ImGui::ColorConvertFloat4ToU32(Tokens::kHairline);
            dl->AddRect(p0, p1, rimU32, 4.0f * scale, 0, 1.0f * scale);
            dl->AddRect(ImVec2(p0.x + 3.0f * scale, p0.y + 3.0f * scale),
                        ImVec2(p1.x - 3.0f * scale, p1.y - 3.0f * scale),
                        IM_COL32(196, 173, 132, 34), 3.0f * scale, 0, 1.0f * scale);

            float y = p0.y + (boxH - contentH) * 0.5f;
            const float cx = (p0.x + p1.x) * 0.5f;
            const float divHalf = std::min(88.0f * scale, availW * 0.24f);
            DrawOrnateDivider(dl, cx - divHalf, cx + divHalf, y + ornH * 0.5f, accentU32, scale);
            y += ornH + 6.0f * scale;

            dl->PushClipRect(ImVec2(p0.x + padX * 0.5f, p0.y + 4.0f * scale),
                             ImVec2(p1.x - padX * 0.5f, p1.y - 4.0f * scale), true);
            if (hasTitle)
            {
                const float tx = std::max(p0.x + padX, cx - tSize.x * 0.5f);
                dl->AddText(tFont, tSz, ImVec2(tx, y),
                            ImGui::ColorConvertFloat4ToU32(Tokens::kIvoryText), title, nullptr, wrapW);
                y += tSize.y + gapTH;
            }
            if (hasHint)
            {
                const float hx = std::max(p0.x + padX, cx - hSize.x * 0.5f);
                dl->AddText(hFont, hSz, ImVec2(hx, y),
                            ImGui::ColorConvertFloat4ToU32(Tokens::kMutedText), hint, nullptr, wrapW);
            }
            dl->PopClipRect();

            ImGui::Dummy(ImVec2(availW, boxH + 4.0f * scale));
        }

        bool Toggle(const char* label, bool* value, const char* microDesc, float scale, float labelWidth)
        {
            ImGui::PushID(label);
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const float availW = labelWidth > 0.0f ? labelWidth : ImGui::GetContentRegionAvail().x;
            const float swW = 36.0f * scale;
            const float swH = 18.0f * scale;
            const bool hasDesc = (microDesc && microDesc[0]);
            const float lineH = ImGui::GetTextLineHeight();
            const float rowH = hasDesc ? std::max(swH + 6.0f * scale, lineH * 1.95f) : std::max(swH + 4.0f * scale, lineH + 4.0f * scale);

            const bool pressed = ImGui::InvisibleButton("##pill_sw", ImVec2(availW, rowH));
            if (pressed) *value = !(*value);
            const bool hov = ImGui::IsItemHovered();
            const float t = Animate01(ImGui::GetID("##pill_sw"), *value, 14.0f);
            const ImVec4 accent = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);

            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 row1(p0.x + availW, p0.y + rowH);
            if (hov)
                dl->AddRectFilled(p0, row1, ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.065f)), 3.0f * scale);

            // Switch pill on the right edge
            const ImVec4 activeBg = ImGui::GetStyleColorVec4(ImGuiCol_FrameBgActive);
            const ImVec4 trackOn(activeBg.x, activeBg.y, activeBg.z, 0.94f);
            const ImVec2 s0(row1.x - swW - 4.0f * scale, p0.y + (rowH - swH) * 0.5f);
            const ImVec2 s1(s0.x + swW, s0.y + swH);
            const ImU32 trackCol = LerpU32(Tokens::kRecessedBg, trackOn, t);
            const ImU32 rimCol   = LerpU32(hov ? Tokens::kHairlineHi : Tokens::kHairline, accent, t);
            dl->AddRectFilled(s0, s1, trackCol, swH * 0.5f);
            dl->AddLine(ImVec2(s0.x + swH * 0.45f, s0.y + 1.0f * scale),
                        ImVec2(s1.x - swH * 0.45f, s0.y + 1.0f * scale),
                        IM_COL32(0, 0, 0, 95), std::max(0.8f, 1.0f * scale));
            dl->AddRect(s0, s1, rimCol, swH * 0.5f, 0, std::max(0.9f, 1.05f * scale));

            const float knobR = (swH - 4.0f * scale) * 0.5f;
            const float kx = s0.x + knobR + 2.0f * scale + t * (swW - knobR * 2.0f - 4.0f * scale);
            const float ky = (s0.y + s1.y) * 0.5f;
            if (t > 0.15f || hov)
            {
                const float glowA = std::max(t * 0.24f, hov ? 0.14f : 0.0f);
                dl->AddCircleFilled(ImVec2(kx, ky), knobR + 2.6f * scale,
                                    ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, glowA)), 20);
            }
            dl->AddCircleFilled(ImVec2(kx, ky), knobR,
                                t > 0.5f ? ImGui::ColorConvertFloat4ToU32(accent)
                                         : ImGui::ColorConvertFloat4ToU32(Tokens::kMutedText), 20);
            dl->AddCircleFilled(ImVec2(kx - knobR * 0.24f, ky - knobR * 0.24f), knobR * 0.34f,
                                IM_COL32(255, 248, 232, static_cast<int>(t * 105.0f + 42.0f)), 12);

            const char* visibleEnd = std::strstr(label, "##");
            const float textMaxX = s0.x - 10.0f * scale;
            const float textAvailW = std::max(24.0f * scale, textMaxX - (p0.x + 2.0f * scale));
            char fittedBuf[256];
            bool truncated = false;
            const char* fittedLabel = FitTextToWidthBuf(ImGui::GetFont(), ImGui::GetFontSize(), label, visibleEnd, textAvailW, fittedBuf, sizeof fittedBuf, &truncated);

            dl->PushClipRect(p0, ImVec2(std::max(p0.x + 40.0f, textMaxX), row1.y), true);
            const float ty = hasDesc ? (p0.y + 1.0f * scale) : (p0.y + (rowH - lineH) * 0.5f);
            if (fittedLabel[0])
            {
                dl->AddText(ImVec2(p0.x + 2.0f * scale, ty),
                            (*value || hov) ? ImGui::ColorConvertFloat4ToU32(Tokens::kIvoryText)
                                            : IM_COL32(212, 206, 194, 225),
                            fittedLabel);
            }
            if (hasDesc)
            {
                dl->AddText(ImVec2(p0.x + 2.0f * scale, ty + lineH + 1.0f * scale),
                            ImGui::ColorConvertFloat4ToU32(Tokens::kDisabledText), microDesc);
            }
            dl->PopClipRect();
            if (hov && truncated)
                ImGui::SetTooltip("%.*s", visibleEnd ? static_cast<int>(visibleEnd - label) : static_cast<int>(std::strlen(label)), label);
            ImGui::PopID();
            return pressed;
        }

        template <typename T>
        static bool SliderImpl(const char* label, T* v, T vmin, T vmax,
                               const char* unitFmt, const char* zeroText, float scale, bool logarithmic)
        {
            ImGui::PushID(label);
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const float availW = ImGui::GetContentRegionAvail().x;
            const float lineH = ImGui::GetTextLineHeight();
            const float rowH = lineH + 16.0f * scale;
            const ImVec4 accent = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);

            char valBuf[48];
            if (*v == 0 && zeroText && zeroText[0])
                snprintf(valBuf, sizeof valBuf, "%s", zeroText);
            else if constexpr (std::is_floating_point_v<T>)
                snprintf(valBuf, sizeof valBuf, unitFmt, static_cast<double>(*v));
            else
                snprintf(valBuf, sizeof valBuf, unitFmt, static_cast<int>(*v));

            const float trackW = std::clamp(availW * 0.30f, 96.0f * scale, 200.0f * scale);
            const float valColW = std::clamp(availW * 0.24f, 128.0f * scale, 185.0f * scale);
            const float trackX0 = p0.x + availW - valColW - trackW - 10.0f * scale;
            const float trackX1 = trackX0 + trackW;
            const float trackH = 4.0f * scale;
            const float trackY = p0.y + (rowH - trackH) * 0.5f;

            ImGui::InvisibleButton("##sld", ImVec2(availW, rowH));
            const bool active = ImGui::IsItemActive();
            const bool hov = ImGui::IsItemHovered();
            const bool startedNearTrack = (ImGui::GetIO().MouseClickedPos[0].x >= trackX0 - 12.0f * scale);

            bool changed = false;
            if (active && startedNearTrack && trackW > 1.0f)
            {
                float u = std::clamp((ImGui::GetIO().MousePos.x - trackX0) / trackW, 0.0f, 1.0f);
                T nv{};
                if (logarithmic && vmin >= 0 && vmax > 1)
                {
                    if (u <= 0.015f) nv = vmin;
                    else
                    {
                        const float lmax = std::log(static_cast<float>(vmax) + 1.0f);
                        nv = static_cast<T>(std::round(std::exp(u * lmax) - 1.0f));
                    }
                }
                else
                {
                    const double raw = static_cast<double>(vmin) + static_cast<double>(u) * (static_cast<double>(vmax) - static_cast<double>(vmin));
                    if constexpr (std::is_integral_v<T>) nv = static_cast<T>(std::llround(raw));
                    else nv = static_cast<T>(raw);
                }
                nv = std::clamp(nv, vmin, vmax);
                if (nv != *v) { *v = nv; changed = true; }
            }

            float norm = 0.0f;
            if (vmax > vmin)
            {
                if (logarithmic && vmin >= 0 && vmax > 1)
                    norm = (*v <= vmin) ? 0.0f : static_cast<float>(std::log(static_cast<double>(*v) + 1.0) / std::log(static_cast<double>(vmax) + 1.0));
                else
                    norm = static_cast<float>((static_cast<double>(*v) - static_cast<double>(vmin)) / (static_cast<double>(vmax) - static_cast<double>(vmin)));
            }
            norm = std::clamp(norm, 0.0f, 1.0f);

            ImDrawList* dl = ImGui::GetWindowDrawList();
            const char* visibleEnd = std::strstr(label, "##");
            dl->PushClipRect(p0, ImVec2(std::max(p0.x + 30.0f, trackX0 - 8.0f * scale), p0.y + rowH), true);
            dl->AddText(ImVec2(p0.x + 2.0f * scale, p0.y + (rowH - lineH) * 0.5f),
                        ImGui::ColorConvertFloat4ToU32(Tokens::kIvoryText), label, visibleEnd);
            dl->PopClipRect();

            dl->AddRectFilled(ImVec2(trackX0, trackY), ImVec2(trackX1, trackY + trackH),
                              ImGui::ColorConvertFloat4ToU32(Tokens::kRecessedBg), 2.0f * scale);
            dl->AddRect(ImVec2(trackX0, trackY), ImVec2(trackX1, trackY + trackH),
                        ImGui::ColorConvertFloat4ToU32(Tokens::kHairline), 2.0f * scale, 0, 1.0f * scale);
            if (norm > 0.0f)
            {
                const float fillX1 = trackX0 + trackW * norm;
                dl->AddRectFilled(ImVec2(trackX0, trackY), ImVec2(fillX1, trackY + trackH),
                                  ImGui::ColorConvertFloat4ToU32(accent), 2.0f * scale);
                dl->AddLine(ImVec2(trackX0 + 1.0f * scale, trackY + 0.8f * scale),
                            ImVec2(fillX1, trackY + 0.8f * scale),
                            IM_COL32(255, 248, 230, 120), std::max(0.75f, 0.9f * scale));
            }
            const float knobX = trackX0 + trackW * norm;
            const float knobY = trackY + trackH * 0.5f;
            const float knobR = (active || hov) ? 6.5f * scale : 5.2f * scale;
            if (active || hov)
            {
                dl->AddCircleFilled(ImVec2(knobX, knobY), knobR + 3.2f * scale,
                                    ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, active ? 0.28f : 0.16f)), 20);
            }
            dl->AddCircleFilled(ImVec2(knobX, knobY), knobR, ImGui::ColorConvertFloat4ToU32(accent), 18);
            dl->AddCircle(ImVec2(knobX, knobY), knobR, IM_COL32(14, 16, 20, 235), 18, 1.2f * scale);

            const float valMaxW = std::max(24.0f * scale, valColW - 4.0f * scale);
            char fittedVal[64];
            FitTextToWidthBuf(ImGui::GetFont(), ImGui::GetFontSize(), valBuf, nullptr, valMaxW, fittedVal, sizeof fittedVal);
            const ImVec2 vsz = ImGui::CalcTextSize(fittedVal);
            const float valX = std::max(trackX1 + 8.0f * scale, p0.x + availW - vsz.x - 2.0f * scale);
            dl->PushClipRect(ImVec2(trackX1 + 6.0f * scale, p0.y), ImVec2(p0.x + availW, p0.y + rowH), true);
            dl->AddText(ImVec2(valX, p0.y + (rowH - lineH) * 0.5f),
                        ImGui::ColorConvertFloat4ToU32((*v == 0 && zeroText) ? Tokens::kDisabledText : accent),
                        fittedVal);
            dl->PopClipRect();

            ImGui::PopID();
            return changed;
        }

        bool SliderFloatUnit(const char* label, float* v, float vmin, float vmax,
                             const char* unitFmt, const char* zeroText, float scale)
        {
            return SliderImpl(label, v, vmin, vmax, unitFmt, zeroText, scale, false);
        }

        bool SliderIntUnit(const char* label, int* v, int vmin, int vmax,
                           const char* unitFmt, const char* zeroText, float scale, bool logarithmic)
        {
            return SliderImpl(label, v, vmin, vmax, unitFmt, zeroText, scale, logarithmic);
        }

        bool SearchInput(const char* id, const char* hint, char* buf, size_t bufSize,
                         float width, float scale, bool requestFocus)
        {
            const bool hasText = (buf && buf[0] != 0);
            const float clearW = hasText ? 30.0f * scale : 0.0f;
            const float boxW = std::max(120.0f, width - clearW - (hasText ? 6.0f * scale : 0.0f));
            const float iconPad = 28.0f * scale;

            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3.0f * scale);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(iconPad, 6.5f * scale));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f * scale);
            ImGui::PushStyleColor(ImGuiCol_FrameBg, Tokens::kRecessedBg);
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.72f, 0.47f, 0.40f));
            ImGui::SetNextItemWidth(boxW);
            if (requestFocus) ImGui::SetKeyboardFocusHere();
            const bool edited = ImGui::InputTextWithHint(id, hint, buf, bufSize);
            const ImVec2 b0 = ImGui::GetItemRectMin();
            const ImVec2 b1 = ImGui::GetItemRectMax();
            if (ImGui::IsItemActive())
                ImGui::GetWindowDrawList()->AddRect(b0, b1, IM_COL32(223, 194, 130, 235), 3.0f * scale, 0, 1.3f * scale);
            ImGui::PopStyleColor(2);
            ImGui::PopStyleVar(3);

            const ImVec4 accent = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
            DrawVectorMagnifier(ImGui::GetWindowDrawList(),
                                ImVec2(b0.x + 14.0f * scale, (b0.y + b1.y) * 0.5f),
                                5.5f * scale,
                                ImGui::ColorConvertFloat4ToU32(hasText ? accent : Tokens::kMutedText));

            if (hasText)
            {
                ImGui::SameLine(0.0f, 6.0f * scale);
                if (FilterChip("X##clr_q_w", false, IM_COL32(196, 62, 62, 230), scale, 9.0f, 5.5f))
                {
                    buf[0] = 0;
                    return true;
                }
            }
            return edited;
        }

        bool FilterChip(const char* label, bool active, ImU32 accentCol, float scale, float padX, float padY)
        {
            ImVec4 accent = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
            if (accentCol != 0)
            {
                accent = ImGui::ColorConvertU32ToFloat4(accentCol);
                accent.w = 1.0f;
            }
            const ImVec4 fill = active
                ? ImVec4(accent.x, accent.y, accent.z, 0.16f)
                : ImGui::GetStyleColorVec4(ImGuiCol_FrameBg);
            const ImVec4 hov = active
                ? ImVec4(accent.x, accent.y, accent.z, 0.20f)
                : ImVec4(accent.x, accent.y, accent.z, 0.14f);
            const ImVec4 act = ImVec4(accent.x, accent.y, accent.z, 0.20f);
            const ImVec4 rim = ImVec4(accent.x, accent.y, accent.z, active ? 0.90f : 0.46f);

            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(padX * scale, padY * scale));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.0f * scale);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f * scale);
            ImGui::PushStyleColor(ImGuiCol_Button, fill);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hov);
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, act);
            ImGui::PushStyleColor(ImGuiCol_Border, rim);
            ImGui::PushStyleColor(ImGuiCol_Text, Tokens::kIvoryText);
            const bool clicked = ImGui::Button(label);
            ImGui::PopStyleColor(5);
            ImGui::PopStyleVar(3);
            return clicked;
        }

        void DrawRarityAccentBar(ImDrawList* dl, ImVec2 p0, ImVec2 p1, int tier, float scale)
        {
            ImU32 col = IM_COL32(154, 150, 142, 160);
            if (tier >= 6)      col = IM_COL32(232, 116, 154, 245); // Tier 6+: Luminous Magenta (#E8749A)
            else if (tier == 5) col = IM_COL32(216, 185, 121, 240); // Tier 5: Legendary Gold
            else if (tier == 4) col = IM_COL32(182, 130, 224, 225);
            else if (tier == 3) col = IM_COL32( 94, 164, 226, 220);
            else if (tier == 2) col = IM_COL32(110, 184, 138, 215); // Tier 2: High-contrast Sage (#6EB88A)
            dl->AddRectFilled(p0, ImVec2(p0.x + 2.2f * scale, p1.y), col, 1.0f * scale);
        }

        static void ComputeCoverUV(float cardW, float cardH, float texW, float texH,
                                   ImVec2* outUv0, ImVec2* outUv1)
        {
            const float cardRatio = (cardH > 1.0f) ? (cardW / cardH) : 1.0f;
            const float texRatio  = (texH > 1.0f) ? (texW / texH) : 1.0f;
            float u0 = 0.0f, v0 = 0.0f, u1 = 1.0f, v1 = 1.0f;
            if (cardRatio > texRatio * 1.05f)
            {
                const float span = std::clamp(texRatio / cardRatio, 0.45f, 1.0f);
                v0 = 0.5f - span * 0.5f;
                v1 = 0.5f + span * 0.5f;
            }
            else if (texRatio > cardRatio * 1.05f)
            {
                const float span = std::clamp(cardRatio / texRatio, 0.45f, 1.0f);
                u0 = 0.5f - span * 0.5f;
                u1 = 0.5f + span * 0.5f;
            }
            *outUv0 = ImVec2(u0, v0);
            *outUv1 = ImVec2(u1, v1);
        }

        static void DrawBaseRunicCircle(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
        {
            if (r <= 4.0f) return;
            dl->AddCircle(c, r, col, 48, 1.3f);
            dl->AddCircle(c, r * 0.84f, col, 44, 1.1f);
            dl->AddCircle(c, r * 0.54f, (col & 0x00FFFFFFu) | (static_cast<ImU32>((col >> 24) * 2 / 3) << 24), 32, 1.0f);
            for (int i = 0; i < 8; ++i)
            {
                const float ang = static_cast<float>(i) * 0.78539816f;
                const float ca = std::cos(ang), sa = std::sin(ang);
                const float r0 = (i % 2 == 0) ? r * 0.84f : r * 0.90f;
                const float r1 = (i % 2 == 0) ? r * 1.07f : r * 1.02f;
                dl->AddLine(ImVec2(c.x + ca * r0, c.y + sa * r0),
                            ImVec2(c.x + ca * r1, c.y + sa * r1), col, (i % 2 == 0) ? 1.4f : 1.0f);
            }
        }

        static FrameMetrics ComputeFiligreeMetricsImpl(ImVec2 p0, ImVec2 p1, float baseDst, float scale,
                                                       float extraPadX, float extraPadY)
        {
            const float w = std::max(0.0f, p1.x - p0.x);
            const float h = std::max(0.0f, p1.y - p0.y);
            // Exact 0.35f 9-slice clamp matching DrawImage9Slice
            const float cX = std::min(baseDst, w * 0.35f);
            const float cY = std::min(baseDst, h * 0.35f);

            // Measured card_filigree_frame.png (512x640, cornerPx=156):
            // straight edges L=34, R=34, T=31, B=32; solid mid-rail bg band (min alpha 255) at (20, 19);
            // corner scroll bounding box 139x125.
            constexpr float kInvCorner = 1.0f / 156.0f;
            FrameMetrics m{};
            const float bgL = cX * (20.0f * kInvCorner);
            const float bgR = cX * (20.0f * kInvCorner);
            const float bgT = cY * (19.0f * kInvCorner);
            const float bgB = cY * (19.0f * kInvCorner);
            m.bgMin         = ImVec2(p0.x + bgL, p0.y + bgT);
            m.bgMax         = ImVec2(std::max(m.bgMin.x, p1.x - bgR),
                                     std::max(m.bgMin.y, p1.y - bgB));
            m.straightL     = cX * (34.0f * kInvCorner);
            m.straightR     = cX * (34.0f * kInvCorner);
            m.straightT     = cY * (31.0f * kInvCorner);
            m.straightB     = cY * (32.0f * kInvCorner);
            m.cornerScrollW = cX * (139.0f * kInvCorner);
            m.cornerScrollH = cY * (125.0f * kInvCorner);

            m.innerMin = ImVec2(p0.x + m.straightL, p0.y + m.straightT);
            m.innerMax = ImVec2(std::max(m.innerMin.x, p1.x - m.straightR),
                                std::max(m.innerMin.y, p1.y - m.straightB));

            const float padL = std::max(m.straightL + extraPadX * scale, 12.0f * scale);
            const float padR = std::max(m.straightR + extraPadX * scale, 12.0f * scale);
            const float padT = std::max(m.straightT + extraPadY * scale, 12.0f * scale);
            const float padB = std::max(m.straightB + extraPadY * scale, 12.0f * scale);
            m.contentMin = ImVec2(p0.x + padL, p0.y + padT);
            m.contentMax = ImVec2(std::max(m.contentMin.x, p1.x - padR),
                                  std::max(m.contentMin.y, p1.y - padB));

            // Horizontal clear span between tapered corner scrolls near top/bottom title zones
            const float scrollSideClear = m.straightL + m.cornerScrollW * 0.42f + 4.0f * scale;
            m.cornerClearX = std::max(36.0f * scale, w - 2.0f * scrollSideClear);
            return m;
        }

        FrameMetrics ComputeCardFrameMetrics(ImVec2 p0, ImVec2 p1, float scale)
        {
            const float w = std::max(0.0f, p1.x - p0.x);
            const float h = std::max(0.0f, p1.y - p0.y);
            const float dstCorner = std::min({ w * 0.27f, 54.0f * scale, h * 0.40f });
            return ComputeFiligreeMetricsImpl(p0, p1, dstCorner, scale, 6.0f, 6.0f);
        }

        FrameMetrics ComputeSectionCardMetrics(ImVec2 p0, ImVec2 p1, float scale)
        {
            const float w = std::max(0.0f, p1.x - p0.x);
            const float h = std::max(0.0f, p1.y - p0.y);
            const float dstCorner = std::min({ w * 0.26f, 40.0f * scale, h * 0.38f });
            return ComputeFiligreeMetricsImpl(p0, p1, dstCorner, scale, 10.0f, 8.0f);
        }

        FrameMetrics ComputeBannerFrameMetrics(ImVec2 p0, ImVec2 p1, float scale)
        {
            const float w = std::max(0.0f, p1.x - p0.x);
            const float h = std::max(0.0f, p1.y - p0.y);
            const float baseDst = 22.0f * scale;
            const float cX = std::min(baseDst, w * 0.35f);
            const float cY = std::min(baseDst, h * 0.35f);

            // Measured wide_banner_filigree.png (512x128, cornerPx=42):
            // straight edges L=12, R=12, T=14, B=14; solid mid-rail bg band (min alpha >=252) at (9, 8);
            // corner scroll bounding box 27x31.
            constexpr float kInvCorner = 1.0f / 42.0f;
            FrameMetrics m{};
            const float bgL = cX * (9.0f * kInvCorner);
            const float bgR = cX * (9.0f * kInvCorner);
            const float bgT = cY * (8.0f * kInvCorner);
            const float bgB = cY * (8.0f * kInvCorner);
            m.bgMin         = ImVec2(p0.x + bgL, p0.y + bgT);
            m.bgMax         = ImVec2(std::max(m.bgMin.x, p1.x - bgR),
                                     std::max(m.bgMin.y, p1.y - bgB));
            m.straightL     = cX * (12.0f * kInvCorner);
            m.straightR     = cX * (12.0f * kInvCorner);
            m.straightT     = cY * (14.0f * kInvCorner);
            m.straightB     = cY * (14.0f * kInvCorner);
            m.cornerScrollW = cX * (27.0f * kInvCorner);
            m.cornerScrollH = cY * (31.0f * kInvCorner);

            m.innerMin = ImVec2(p0.x + m.straightL, p0.y + m.straightT);
            m.innerMax = ImVec2(std::max(m.innerMin.x, p1.x - m.straightR),
                                std::max(m.innerMin.y, p1.y - m.straightB));

            const float padX = std::max(m.straightL + 9.0f * scale, m.cornerScrollW + 3.0f * scale);
            const float padY = std::max(m.straightT + 5.0f * scale, 11.0f * scale);
            m.contentMin = ImVec2(p0.x + padX, p0.y + padY);
            m.contentMax = ImVec2(std::max(m.contentMin.x, p1.x - padX),
                                  std::max(m.contentMin.y, p1.y - padY));

            m.cornerClearX = std::max(40.0f * scale, w - 2.0f * (m.cornerScrollW + 4.0f * scale));
            return m;
        }

        void ComputeCardBgRect(ImVec2 p0, ImVec2 p1, float dstCornerPx, ImVec2* outMin, ImVec2* outMax)
        {
            const float w = std::max(0.0f, p1.x - p0.x);
            const float h = std::max(0.0f, p1.y - p0.y);
            const float cX = std::min(dstCornerPx, w * 0.35f);
            const float cY = std::min(dstCornerPx, h * 0.35f);
            constexpr float kInvCorner = 1.0f / 156.0f;
            const float bgL = cX * (20.0f * kInvCorner);
            const float bgT = cY * (19.0f * kInvCorner);
            const ImVec2 mn(p0.x + bgL, p0.y + bgT);
            const ImVec2 mx(std::max(mn.x, p1.x - bgL), std::max(mn.y, p1.y - bgT));
            if (outMin) *outMin = mn;
            if (outMax) *outMax = mx;
        }

        void ComputeButtonInnerRect(ImVec2 p0, ImVec2 p1, ImVec2 texSize, float cornerPx,
                                    float dstCornerPx, float innerPx, ImVec2* outMin, ImVec2* outMax)
        {
            const float w = std::max(0.0f, p1.x - p0.x);
            const float h = std::max(0.0f, p1.y - p0.y);
            float inX = 0.0f;
            float inY = 0.0f;
            if (cornerPx > 0.0f && dstCornerPx > 0.0f)
            {
                const float cX = std::min(dstCornerPx, w * 0.35f);
                const float cY = std::min(dstCornerPx, h * 0.35f);
                inX = cX * (innerPx / cornerPx);
                inY = cY * (innerPx / cornerPx);
            }
            else if (texSize.x > 0.0f && texSize.y > 0.0f)
            {
                inX = w * (innerPx / texSize.x);
                inY = h * (innerPx / texSize.y);
            }
            const ImVec2 mn(std::min(p0.x + inX, (p0.x + p1.x) * 0.5f),
                            std::min(p0.y + inY, (p0.y + p1.y) * 0.5f));
            const ImVec2 mx(std::max(mn.x, p1.x - inX),
                            std::max(mn.y, p1.y - inY));
            if (outMin) *outMin = mn;
            if (outMax) *outMax = mx;
        }

        void DrawImage9Slice(ImDrawList* dl, ImTextureID tex, ImVec2 p0, ImVec2 p1,
                             ImVec2 texSize, float cornerPx, ImU32 tintCol, float dstCornerPx)
        {
            if (!dl || !tex || texSize.x <= 0.0f || texSize.y <= 0.0f) return;
            const float w = p1.x - p0.x;
            const float h = p1.y - p0.y;
            if (w <= 1.0f || h <= 1.0f) return;
            if (!IsRectVisibleInDrawList(dl, p0, p1)) return;

            const float u = std::clamp(cornerPx / texSize.x, 0.0f, 0.49f);
            const float v = std::clamp(cornerPx / texSize.y, 0.0f, 0.49f);
            const float baseDst = (dstCornerPx > 0.0f) ? dstCornerPx : cornerPx;
            const float cX = std::min(baseDst, (p1.x - p0.x) * 0.35f);
            const float cY = std::min(baseDst, (p1.y - p0.y) * 0.35f);

            const float xs[4]  = { p0.x, p0.x + cX, p1.x - cX, p1.x };
            const float ys[4]  = { p0.y, p0.y + cY, p1.y - cY, p1.y };
            const float us[4]  = { 0.0f, u, 1.0f - u, 1.0f };
            const float vs[4]  = { 0.0f, v, 1.0f - v, 1.0f };

            for (int iy = 0; iy < 3; ++iy)
            {
                if (ys[iy + 1] <= ys[iy]) continue;
                for (int ix = 0; ix < 3; ++ix)
                {
                    if (xs[ix + 1] <= xs[ix]) continue;
                    dl->AddImage(tex,
                                 ImVec2(xs[ix], ys[iy]),
                                 ImVec2(xs[ix + 1], ys[iy + 1]),
                                 ImVec2(us[ix], vs[iy]),
                                 ImVec2(us[ix + 1], vs[iy + 1]),
                                 tintCol);
                }
            }
        }

        void DrawTexturedRarityCardFrame(ImDrawList* dl, ImVec2 p0, ImVec2 p1,
                                         ImU32 tierCol, float scale, bool owned)
        {
            if (!dl) return;
            const float w = p1.x - p0.x;
            const float h = p1.y - p0.y;
            if (w <= 1.0f || h <= 1.0f) return;
            if (!IsRectVisibleInDrawList(dl, p0, p1)) return;

            const ImTextureID frameTex = ml::hooks::GetCardFiligreeFrameTex();
            ImU32 frameTint = (tierCol & 0x00FFFFFFu) | (232u << 24);
            if (owned)
            {
                // Mix tierCol with cool gray #7A808A (122, 128, 138) and reduce alpha to ~125
                const int tr = static_cast<int>((tierCol >> IM_COL32_R_SHIFT) & 0xFFu);
                const int tg = static_cast<int>((tierCol >> IM_COL32_G_SHIFT) & 0xFFu);
                const int tb = static_cast<int>((tierCol >> IM_COL32_B_SHIFT) & 0xFFu);
                const int mr = static_cast<int>(122.0f * 0.62f + static_cast<float>(tr) * 0.38f + 0.5f);
                const int mg = static_cast<int>(128.0f * 0.62f + static_cast<float>(tg) * 0.38f + 0.5f);
                const int mb = static_cast<int>(138.0f * 0.62f + static_cast<float>(tb) * 0.38f + 0.5f);
                frameTint = IM_COL32(mr, mg, mb, 125);
            }
            const float dstCorner = std::min({ w * 0.27f, 54.0f * scale, h * 0.40f });
            if (frameTex)
                DrawImage9Slice(dl, frameTex, p0, p1, ImVec2(512.0f, 640.0f), 156.0f, frameTint, dstCorner);
            else
                dl->AddRect(p0, p1, frameTint, 4.0f * scale, 0, 1.5f * scale);
        }

        void DrawRarityCardHoverWash(ImDrawList* dl, const FrameMetrics& fm, float scale)
        {
            if (!dl) return;
            if (fm.innerMax.x <= fm.innerMin.x + 1.0f || fm.innerMax.y <= fm.innerMin.y + 1.0f) return;
            dl->PushClipRect(fm.innerMin, fm.innerMax, true);
            dl->AddRectFilled(fm.innerMin, fm.innerMax, IM_COL32(230, 209, 171, 10), 2.5f * scale);
            dl->PopClipRect();
        }

        void DrawRarityCardStateBorder(ImDrawList* dl, const FrameMetrics& fm,
                                       bool selected, bool hovered,
                                       ImU32 selCol, ImU32 hovCol, float scale,
                                       bool drawInnerSelHighlight)
        {
            if (!dl || (!selected && !hovered)) return;
            if (fm.innerMax.x <= fm.innerMin.x + 1.0f || fm.innerMax.y <= fm.innerMin.y + 1.0f) return;
            dl->PushClipRect(fm.innerMin, fm.innerMax, true);
            if (selected)
            {
                const float thick = 2.0f * scale;
                const float half = thick * 0.5f;
                const ImVec2 b0(fm.innerMin.x + half, fm.innerMin.y + half);
                const ImVec2 b1(fm.innerMax.x - half, fm.innerMax.y - half);
                if (b1.x > b0.x && b1.y > b0.y)
                    dl->AddRect(b0, b1, selCol, 2.5f * scale, 0, thick);
                if (drawInnerSelHighlight)
                {
                    const float inOff = 1.5f * scale + half;
                    const ImVec2 i0(fm.innerMin.x + inOff, fm.innerMin.y + inOff);
                    const ImVec2 i1(fm.innerMax.x - inOff, fm.innerMax.y - inOff);
                    if (i1.x > i0.x && i1.y > i0.y)
                        dl->AddRect(i0, i1, IM_COL32(238, 224, 190, 210), 2.0f * scale, 0, 1.0f * scale);
                }
            }
            else if (hovered)
            {
                const float thick = 1.5f * scale;
                const float half = thick * 0.5f;
                const ImVec2 b0(fm.innerMin.x + half, fm.innerMin.y + half);
                const ImVec2 b1(fm.innerMax.x - half, fm.innerMax.y - half);
                if (b1.x > b0.x && b1.y > b0.y)
                    dl->AddRect(b0, b1, hovCol, 2.5f * scale, 0, thick);
            }
            dl->PopClipRect();
        }

        CardGridLayout ComputeCardGridLayout(float baseX, float availW, float scale, float cardScale)
        {
            CardGridLayout g{};
            g.gap = kCardGridGap * scale;
            g.outerPad = kCardGridOuterPad * scale;
            const float safeAvailW = std::max(1.0f, availW);
            const float usableW = std::max(1.0f, safeAvailW - 2.0f * g.outerPad);
            const float minCardW = kCardGridMinCardW * scale * cardScale;
            g.cols = std::max(1, static_cast<int>((usableW + g.gap) / (minCardW + g.gap)));
            g.tileW = std::max(80.0f * scale, (usableW - g.gap * static_cast<float>(g.cols - 1)) / static_cast<float>(g.cols));
            g.tileH = g.tileW * kCardGridAspect;
            const float totalGridW = static_cast<float>(g.cols) * g.tileW + static_cast<float>(g.cols - 1) * g.gap;
            g.startX = baseX + std::max(g.outerPad, (safeAvailW - totalGridW) * 0.5f);
            return g;
        }

        void DrawTexturedRarityCardShatteredGlass(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float scale)
        {
            if (!dl) return;
            const float w = p1.x - p0.x;
            const float h = p1.y - p0.y;
            if (w <= 1.0f || h <= 1.0f) return;
            if (!IsRectVisibleInDrawList(dl, p0, p1)) return;

            // Clip strictly inside the card's innerRect so cracks never cross the filigree border
            const FrameMetrics fm = ComputeCardFrameMetrics(p0, p1, scale);
            const ImVec2 g0 = fm.innerMin;
            const ImVec2 g1 = fm.innerMax;
            const float gw = g1.x - g0.x;
            const float gh = g1.y - g0.y;
            if (gw <= 2.0f || gh <= 2.0f) return;

            dl->PushClipRect(g0, g1, true);
            dl->AddRectFilled(g0, g1, IM_COL32(22, 26, 34, 68), 2.0f * scale);
            if (const ImTextureID glassTex = ml::hooks::GetCardShatteredGlassTex())
            {
                ImVec2 uv0, uv1;
                ComputeCoverUV(gw, gh, 512.0f, 640.0f, &uv0, &uv1);
                dl->AddImage(glassTex, g0, g1, uv0, uv1, IM_COL32(235, 242, 250, 148));
            }
            dl->PopClipRect();
        }

        ImTextureID GetSigilTexture(int sigilType)
        {
            switch (sigilType)
            {
            case Sigil::Weapon:     return ml::hooks::GetSigilWeaponTex();
            case Sigil::Armor:      return ml::hooks::GetSigilArmorTex();
            case Sigil::Accessory:  return ml::hooks::GetSigilAccessoryTex();
            case Sigil::Lore:       return ml::hooks::GetSigilLoreTex();
            case Sigil::MountsPets: return ml::hooks::GetSigilMountsPetsTex();
            case Sigil::Housing:    return ml::hooks::GetSigilHousingTex();
            case Sigil::Cooking:    return ml::hooks::GetSigilCookingTex();
            case Sigil::Materials:  return ml::hooks::GetSigilMaterialsTex();
            default:                return 0;
            }
        }

        void DrawTexturedRarityCardBg(ImDrawList* dl, ImVec2 p0, ImVec2 p1,
                                      ImU32 tierCol, int sigilType, float scale, bool owned,
                                      bool drawFrame)
        {
            if (!dl) return;
            const float w = p1.x - p0.x;
            const float h = p1.y - p0.y;
            if (w <= 1.0f || h <= 1.0f) return;
            if (!IsRectVisibleInDrawList(dl, p0, p1)) return;

            const FrameMetrics fm = ComputeCardFrameMetrics(p0, p1, scale);
            const ImVec2 bg0 = fm.bgMin;
            const ImVec2 bg1 = fm.bgMax;
            const float bw = bg1.x - bg0.x;
            const float bh = bg1.y - bg0.y;
            const ImTextureID bgTex = ml::hooks::GetCardObsidianBgTex();
            const ImU32 bgTint = owned ? IM_COL32(138, 144, 154, 205) : IM_COL32(255, 255, 255, 250);
            if (bw > 1.0f && bh > 1.0f)
            {
                if (bgTex)
                {
                    ImVec2 uv0, uv1;
                    ComputeCoverUV(bw, bh, 512.0f, 640.0f, &uv0, &uv1);
                    dl->AddImage(bgTex, bg0, bg1, uv0, uv1, bgTint);
                }
                else
                {
                    dl->AddRectFilled(bg0, bg1, owned ? IM_COL32(11, 13, 17, 210) : IM_COL32(14, 16, 21, 248), 4.0f * scale);
                }
            }

            if (sigilType >= 0 && bw > 1.0f && bh > 1.0f)
            {
                // Center the category sigil in the card body (clipped strictly inside bgMin..bgMax)
                dl->PushClipRect(bg0, bg1, true);
                float cx = (bg0.x + bg1.x) * 0.5f;
                float cy = (bg0.y + bg1.y) * 0.5f;
                float sigilSz = 0.0f;
                if (bw >= bh * 1.35f)
                {
                    // Wide Hero Card: anchor sigil behind the left thumbnail slot
                    cx = bg0.x + bh * 0.5f;
                    cy = bg0.y + bh * 0.5f;
                    sigilSz = std::min(bh * 0.88f, bw * 0.45f);
                }
                else
                {
                    sigilSz = std::min(bw * 0.88f, bh * 0.88f);
                }

                // Blend 55% obsidian stone gray (#9E9A92) + 45% tierCol (or cool gray #7A808A when owned)
                const int tr = static_cast<int>((tierCol >> IM_COL32_R_SHIFT) & 0xFFu);
                const int tg = static_cast<int>((tierCol >> IM_COL32_G_SHIFT) & 0xFFu);
                const int tb = static_cast<int>((tierCol >> IM_COL32_B_SHIFT) & 0xFFu);
                const int sr = owned
                    ? static_cast<int>(122.0f * 0.72f + static_cast<float>(tr) * 0.28f + 0.5f)
                    : static_cast<int>(158.0f * 0.55f + static_cast<float>(tr) * 0.45f + 0.5f);
                const int sg = owned
                    ? static_cast<int>(128.0f * 0.72f + static_cast<float>(tg) * 0.28f + 0.5f)
                    : static_cast<int>(154.0f * 0.55f + static_cast<float>(tg) * 0.45f + 0.5f);
                const int sb = owned
                    ? static_cast<int>(138.0f * 0.72f + static_cast<float>(tb) * 0.28f + 0.5f)
                    : static_cast<int>(146.0f * 0.55f + static_cast<float>(tb) * 0.45f + 0.5f);
                const ImU32 sigilTint = IM_COL32(static_cast<int>(sr * 0.78f),
                                                 static_cast<int>(sg * 0.78f),
                                                 static_cast<int>(sb * 0.78f),
                                                 owned ? 16 : 26);
                const ImTextureID sigilTex = GetSigilTexture(sigilType);

                if (sigilTex)
                {
                    const float half = sigilSz * 0.5f;
                    dl->AddImage(sigilTex,
                                 ImVec2(cx - half, cy - half),
                                 ImVec2(cx + half, cy + half),
                                 ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), sigilTint);
                }
                else
                {
                    DrawBaseRunicCircle(dl, ImVec2(cx, cy), sigilSz * 0.44f, sigilTint);
                }
                dl->PopClipRect();
            }

            if (drawFrame)
                DrawTexturedRarityCardFrame(dl, p0, p1, tierCol, scale, owned);
        }

        void DrawTexturedSectionCard(ImDrawList* dl, ImVec2 p0, ImVec2 p1, ImU32 accentCol, float scale)
        {
            if (!dl) return;
            const float w = p1.x - p0.x;
            const float h = p1.y - p0.y;
            if (w <= 1.0f || h <= 1.0f) return;
            if (!IsRectVisibleInDrawList(dl, p0, p1)) return;

            const FrameMetrics fm = ComputeSectionCardMetrics(p0, p1, scale);
            const ImVec2 bg0 = fm.bgMin;
            const ImVec2 bg1 = fm.bgMax;
            const float bw = bg1.x - bg0.x;
            const float bh = bg1.y - bg0.y;
            if (bw > 1.0f && bh > 1.0f)
            {
                dl->AddRectFilled(bg0, bg1, IM_COL32(16, 18, 23, 244), 2.0f * scale);
                if (bw > bh * 1.75f && ml::hooks::GetCardObsidianBgWideTex())
                {
                    const int seed = static_cast<int>(static_cast<int>(p0.x * 0.13f + p0.y * 0.29f) & 0x7FF);
                    DrawTexturedObsidianPanorama(dl, bg0, bg1, seed, IM_COL32(236, 238, 245, 224), scale);
                }
                else if (const ImTextureID bgTex = ml::hooks::GetCardObsidianBgTex())
                {
                    ImVec2 uv0, uv1;
                    ComputeCoverUV(bw, bh, 512.0f, 640.0f, &uv0, &uv1);
                    dl->AddImage(bgTex, bg0, bg1, uv0, uv1, IM_COL32(236, 238, 245, 208));
                }
            }

            const ImTextureID frameTex = ml::hooks::GetCardFiligreeFrameTex();
            const ImU32 frameTint = (accentCol & 0x00FFFFFFu) | (145u << 24);
            const float dstCorner = std::min({ w * 0.26f, 40.0f * scale, h * 0.38f });
            if (frameTex)
                DrawImage9Slice(dl, frameTex, p0, p1, ImVec2(512.0f, 640.0f), 156.0f, frameTint, dstCorner);
            else
                dl->AddRect(p0, p1, frameTint, 3.0f * scale, 0, 1.0f * scale);
        }

        void DrawTexturedObsidianTiled(ImDrawList* dl, ImVec2 p0, ImVec2 p1, ImU32 tintCol, float scale)
        {
            if (!dl) return;
            const float w = p1.x - p0.x;
            const float h = p1.y - p0.y;
            if (w <= 1.0f || h <= 1.0f) return;
            if (!IsRectVisibleInDrawList(dl, p0, p1)) return;

            const ImTextureID bgTex = ml::hooks::GetCardObsidianBgTex();
            if (!bgTex)
            {
                dl->AddRectFilled(p0, p1, IM_COL32(14, 16, 21, 245), 4.0f * scale);
                return;
            }

            // card_obsidian_bg.png is 512x640 (aspect 0.8). Slice horizontally at 1:1 texel aspect
            // proportional to panel height, alternating U direction on each tile for seamless joints.
            const float tileW = std::max(16.0f, h * (512.0f / 640.0f));
            float x = p0.x;
            int tileIdx = 0;
            while (x < p1.x - 0.5f)
            {
                const float xNext = std::min(x + tileW, p1.x);
                const float frac = std::clamp((xNext - x) / tileW, 0.0f, 1.0f);
                const bool mirror = (tileIdx & 1) != 0;
                const float u0 = mirror ? 1.0f : 0.0f;
                const float u1 = mirror ? (1.0f - frac) : frac;
                dl->AddImage(bgTex, ImVec2(x, p0.y), ImVec2(xNext, p1.y),
                             ImVec2(u0, 0.0f), ImVec2(u1, 1.0f), tintCol);
                x = xNext;
                ++tileIdx;
            }
        }

        void DrawTexturedObsidianPanorama(ImDrawList* dl, ImVec2 p0, ImVec2 p1, int rowSeed, ImU32 tintCol, float scale)
        {
            if (!dl) return;
            const float w = p1.x - p0.x;
            const float h = p1.y - p0.y;
            if (w <= 1.0f || h <= 1.0f) return;
            if (!IsRectVisibleInDrawList(dl, p0, p1)) return;

            const ImTextureID wideTex = ml::hooks::GetCardObsidianBgWideTex();
            if (!wideTex)
            {
                DrawTexturedObsidianTiled(dl, p0, p1, tintCol, scale);
                return;
            }

            // card_obsidian_bg_wide.png is 1280x256 (aspect 5.0), strictly periodic in X.
            // Choose a vertical slice so wide cards preserve natural aspect without stretching.
            constexpr float kTexAspect = 1280.0f / 256.0f;
            const float cardAspect = w / h;
            const float vSpan = std::clamp(kTexAspect / std::max(cardAspect, 0.01f), 0.38f, 1.0f);

            const unsigned int s = static_cast<unsigned int>(rowSeed >= 0 ? rowSeed : -rowSeed);
            const float uFrac = static_cast<float>(s) * 0.38196601f;
            const float uOff = uFrac - std::floor(uFrac); // [0, 1)
            const float vSlack = std::max(0.0f, 1.0f - vSpan);
            const float vFrac = static_cast<float>(s) * 0.61803399f + 0.17f;
            const float vOff = (vFrac - std::floor(vFrac)) * vSlack;

            const bool flipH = (s & 1u) != 0u;
            const bool flipV = (s & 2u) != 0u;
            const float v0 = flipV ? (vOff + vSpan) : vOff;
            const float v1 = flipV ? vOff : (vOff + vSpan);

            // Wrap-safe split draw: every UV stays strictly inside [0, 1] (works with CLAMP or WRAP).
            const float firstU = 1.0f - uOff;
            if (uOff <= 0.001f || firstU >= 0.999f)
            {
                const float ua = flipH ? 1.0f : 0.0f;
                const float ub = flipH ? 0.0f : 1.0f;
                dl->AddImage(wideTex, p0, p1, ImVec2(ua, v0), ImVec2(ub, v1), tintCol);
            }
            else
            {
                const float splitX = p0.x + w * firstU;
                const float u0a = flipH ? (1.0f - uOff) : uOff;
                const float u1a = flipH ? 0.0f : 1.0f;
                const float u0b = flipH ? 1.0f : 0.0f;
                const float u1b = flipH ? (1.0f - uOff) : uOff;
                dl->AddImage(wideTex, p0, ImVec2(splitX, p1.y), ImVec2(u0a, v0), ImVec2(u1a, v1), tintCol);
                dl->AddImage(wideTex, ImVec2(splitX, p0.y), p1, ImVec2(u0b, v0), ImVec2(u1b, v1), tintCol);
            }

            // Subtle internal vertical darkening vignette for text & progress bar readability.
            const float vigH = std::min(h * 0.34f, 24.0f * scale);
            dl->AddRectFilledMultiColor(p0, ImVec2(p1.x, p0.y + vigH),
                                        IM_COL32(6, 7, 10, 56), IM_COL32(6, 7, 10, 56),
                                        IM_COL32(6, 7, 10, 0), IM_COL32(6, 7, 10, 0));
            dl->AddRectFilledMultiColor(ImVec2(p0.x, p1.y - vigH), p1,
                                        IM_COL32(6, 7, 10, 0), IM_COL32(6, 7, 10, 0),
                                        IM_COL32(6, 7, 10, 68), IM_COL32(6, 7, 10, 68));
        }

        void DrawWideBannerFrame(ImDrawList* dl, ImVec2 p0, ImVec2 p1, ImU32 tintCol, float scale)
        {
            if (!dl) return;
            const float w = p1.x - p0.x;
            const float h = p1.y - p0.y;
            if (w <= 1.0f || h <= 1.0f) return;
            if (!IsRectVisibleInDrawList(dl, p0, p1)) return;

            if (const ImTextureID bannerTex = ml::hooks::GetWideBannerFiligreeTex())
            {
                DrawImage9Slice(dl, bannerTex, p0, p1, ImVec2(512.0f, 128.0f), 42.0f, tintCol, 22.0f * scale);
            }
            else
            {
                dl->AddRect(p0, p1, tintCol, 4.0f * scale, 0, 1.25f * scale);
            }
        }

        void DrawOrnateDivider(ImDrawList* dl, float x0, float x1, float y, ImU32 col, float scale)
        {
            if (!dl || x1 - x0 <= 8.0f * scale) return;
            const float cx = (x0 + x1) * 0.5f;
            const float drx = 3.2f * scale;
            const float dry = 3.2f * scale;
            const ImU32 lineCol = (col & 0x00FFFFFFu) | (75u << 24);
            const ImU32 fadeCol = (col & 0x00FFFFFFu) | (18u << 24);
            const ImU32 diaCol  = (col & 0x00FFFFFFu) | (215u << 24);
            const float thick   = std::max(0.9f, 1.0f * scale);

            const float gap = drx + 2.5f * scale;
            if (cx - gap > x0)
            {
                const float midL = x0 + (cx - gap - x0) * 0.25f;
                dl->AddLine(ImVec2(x0, y), ImVec2(midL, y), fadeCol, thick);
                dl->AddLine(ImVec2(midL, y), ImVec2(cx - gap, y), lineCol, thick);
            }
            if (x1 > cx + gap)
            {
                const float midR = x1 - (x1 - (cx + gap)) * 0.25f;
                dl->AddLine(ImVec2(cx + gap, y), ImVec2(midR, y), lineCol, thick);
                dl->AddLine(ImVec2(midR, y), ImVec2(x1, y), fadeCol, thick);
            }

            const ImVec2 dPts[4] = {
                ImVec2(cx,       y - dry),
                ImVec2(cx + drx, y),
                ImVec2(cx,       y + dry),
                ImVec2(cx - drx, y)
            };
            dl->AddQuadFilled(dPts[0], dPts[1], dPts[2], dPts[3], diaCol);
        }

        float OrnateRulerCapWidth(float totalW, float totalH)
        {
            if (totalW <= 1.0f || totalH <= 1.0f) return 0.0f;
            return std::min(totalW * 0.12f, totalH * 1.15f);
        }

        static void AddDiamondFilled(ImDrawList* dl, ImVec2 c, float rx, float ry, ImU32 col)
        {
            const ImVec2 pts[4] = {
                ImVec2(c.x,      c.y - ry),
                ImVec2(c.x + rx, c.y),
                ImVec2(c.x,      c.y + ry),
                ImVec2(c.x - rx, c.y)
            };
            dl->AddQuadFilled(pts[0], pts[1], pts[2], pts[3], col);
        }

        void DrawOrnateRulerBar(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float fraction,
                                ImU32 accentCol, float scale, bool showMilestones)
        {
            if (!dl) return;
            const float w = p1.x - p0.x;
            const float h = p1.y - p0.y;
            if (w <= 4.0f || h <= 2.0f) return;

            const int ar = static_cast<int>((accentCol >> IM_COL32_R_SHIFT) & 0xFFu);
            const int ag = static_cast<int>((accentCol >> IM_COL32_G_SHIFT) & 0xFFu);
            const int ab = static_cast<int>((accentCol >> IM_COL32_B_SHIFT) & 0xFFu);

            const ImU32 darkCol     = IM_COL32(static_cast<int>(ar * 0.42f), static_cast<int>(ag * 0.39f), static_cast<int>(ab * 0.34f), 255);
            const ImU32 darkBotCol  = IM_COL32(static_cast<int>(ar * 0.28f), static_cast<int>(ag * 0.25f), static_cast<int>(ab * 0.22f), 255);
            const ImU32 midCol      = IM_COL32(static_cast<int>(ar * 0.86f), static_cast<int>(ag * 0.82f), static_cast<int>(ab * 0.78f), 255);
            const int br = std::min(255, static_cast<int>(ar * 0.58f + 108.0f));
            const int bg = std::min(255, static_cast<int>(ag * 0.58f + 102.0f));
            const int bb = std::min(255, static_cast<int>(ab * 0.58f + 92.0f));
            const ImU32 brightCol   = IM_COL32(br, bg, bb, 255);
            const ImU32 specCol     = IM_COL32(std::min(255, static_cast<int>(ar * 0.35f + 165.0f)),
                                               std::min(255, static_cast<int>(ag * 0.35f + 158.0f)),
                                               std::min(255, static_cast<int>(ab * 0.35f + 145.0f)), 215);
            const ImU32 coreCol     = IM_COL32(std::min(255, static_cast<int>(ar * 0.18f + 210.0f)),
                                               std::min(255, static_cast<int>(ag * 0.18f + 206.0f)),
                                               std::min(255, static_cast<int>(ab * 0.18f + 195.0f)), 255);
            const ImU32 outerRimCol = IM_COL32(ar, ag, ab, 212);
            const ImU32 innerRimCol = IM_COL32(static_cast<int>(ar * 0.74f), static_cast<int>(ag * 0.70f), static_cast<int>(ab * 0.64f), 125);
            const ImU32 trackBgCol  = IM_COL32(10, 11, 14, 248);

            const float capW = OrnateRulerCapWidth(w, h);
            const float cy   = (p0.y + p1.y) * 0.5f;
            const float barX0 = p0.x + capW;
            const float barX1 = p1.x - capW;
            const float barW  = std::max(1.0f, barX1 - barX0);

            const ImVec2 outPts[6] = {
                ImVec2(p0.x,  cy),
                ImVec2(barX0, p0.y),
                ImVec2(barX1, p0.y),
                ImVec2(p1.x,  cy),
                ImVec2(barX1, p1.y),
                ImVec2(barX0, p1.y)
            };
            dl->AddConvexPolyFilled(outPts, 6, trackBgCol);

            const float inset = std::clamp(h * 0.16f, 1.1f * scale, 2.2f * scale);
            const float insetX = inset * 1.35f;
            const ImVec2 inPts[6] = {
                ImVec2(p0.x + insetX, cy),
                ImVec2(barX0,         p0.y + inset),
                ImVec2(barX1,         p0.y + inset),
                ImVec2(p1.x - insetX, cy),
                ImVec2(barX1,         p1.y - inset),
                ImVec2(barX0,         p1.y - inset)
            };

            const float clampedFrac = std::clamp(fraction, 0.0f, 1.0f);
            if (clampedFrac > 0.0001f)
            {
                const float fy0 = inPts[1].y;
                const float fy1 = inPts[5].y;
                const float fh  = std::max(1.0f, fy1 - fy0);
                const float fcy = (fy0 + fy1) * 0.5f;
                const float fillX = std::clamp(barX0 + std::max(2.0f * scale, barW * clampedFrac), barX0, barX1);

                // Left pointed end-cap fill
                dl->AddTriangleFilled(inPts[0], ImVec2(barX0, fy0), ImVec2(barX0, fy1), darkCol);

                // Two-tone metallic gradient fill + top-center specular sheen + crisp inner highlight
                dl->AddRectFilledMultiColor(ImVec2(barX0, fy0), ImVec2(fillX, fcy),
                                            midCol, brightCol, midCol, darkCol);
                dl->AddRectFilledMultiColor(ImVec2(barX0, fcy), ImVec2(fillX, fy1),
                                            darkCol, midCol, darkBotCol, darkBotCol);
                dl->AddRectFilledMultiColor(ImVec2(barX0, fy0 + fh * 0.10f), ImVec2(fillX, fy0 + fh * 0.44f),
                                            IM_COL32(br, bg, bb, 35), IM_COL32(br, bg, bb, 155),
                                            IM_COL32(br, bg, bb, 40), IM_COL32(br, bg, bb, 10));
                dl->AddLine(ImVec2(barX0, fy0 + 0.7f * scale), ImVec2(fillX, fy0 + 0.7f * scale),
                            specCol, std::max(0.8f, 0.9f * scale));

                if (clampedFrac >= 0.999f)
                    dl->AddTriangleFilled(ImVec2(barX1, fy0), inPts[3], ImVec2(barX1, fy1), brightCol);
            }

            // Subtle ornamental X-finials inside the < and > end-caps
            if (capW >= 6.0f * scale)
            {
                const float fSpan = capW * 0.42f;
                const float fDy   = (inPts[5].y - inPts[1].y) * 0.34f;
                dl->AddLine(ImVec2(p0.x + insetX + fSpan * 0.35f, cy), ImVec2(barX0 - 1.5f * scale, cy - fDy), innerRimCol, 0.9f * scale);
                dl->AddLine(ImVec2(p0.x + insetX + fSpan * 0.35f, cy), ImVec2(barX0 - 1.5f * scale, cy + fDy), innerRimCol, 0.9f * scale);
                dl->AddLine(ImVec2(p1.x - insetX - fSpan * 0.35f, cy), ImVec2(barX1 + 1.5f * scale, cy - fDy), innerRimCol, 0.9f * scale);
                dl->AddLine(ImVec2(p1.x - insetX - fSpan * 0.35f, cy), ImVec2(barX1 + 1.5f * scale, cy + fDy), innerRimCol, 0.9f * scale);
                dl->AddLine(ImVec2(barX0, inPts[1].y), ImVec2(barX0, inPts[5].y), innerRimCol, 0.9f * scale);
                dl->AddLine(ImVec2(barX1, inPts[2].y), ImVec2(barX1, inPts[4].y), innerRimCol, 0.9f * scale);
            }

            // Double ornamental border
            dl->AddPolyline(outPts, 6, outerRimCol, ImDrawFlags_Closed, std::max(1.0f, 1.15f * scale));
            dl->AddPolyline(inPts,  6, innerRimCol, ImDrawFlags_Closed, std::max(0.75f, 0.85f * scale));

            // Ruler milestone ticks (10% minor hairlines + 0/25/50/75/100% gold top diamonds)
            if (showMilestones)
            {
                const ImU32 minorTickCol = IM_COL32(ar, ag, ab, 95);
                const ImU32 innerTickCol = IM_COL32(ar, ag, ab, 32);
                for (int pct = 10; pct < 100; pct += 10)
                {
                    if (pct == 50) continue;
                    const float tx = barX0 + barW * (static_cast<float>(pct) / 100.0f);
                    dl->AddLine(ImVec2(tx, p0.y - 3.0f * scale), ImVec2(tx, p0.y + 2.2f * scale),
                                minorTickCol, std::max(0.9f, 1.0f * scale));
                    dl->AddLine(ImVec2(tx, p0.y + 2.5f * scale), ImVec2(tx, p1.y - 2.5f * scale),
                                innerTickCol, std::max(0.8f, 0.9f * scale));
                }

                constexpr int kMajorMarks[5] = { 0, 25, 50, 75, 100 };
                const float drx = 2.6f * scale;
                const float dry = 4.3f * scale;
                for (int mi = 0; mi < 5; ++mi)
                {
                    const float tx = barX0 + barW * (static_cast<float>(kMajorMarks[mi]) / 100.0f);
                    const ImVec2 dc(tx, p0.y - 0.5f * scale);
                    dl->AddLine(ImVec2(tx, p0.y + dry * 0.8f), ImVec2(tx, p0.y + dry + 2.5f * scale),
                                IM_COL32(ar, ag, ab, 115), std::max(1.0f, 1.1f * scale));
                    AddDiamondFilled(dl, dc, drx + 0.9f * scale, dry + 0.9f * scale, IM_COL32(10, 11, 14, 225));
                    AddDiamondFilled(dl, dc, drx, dry, brightCol);
                }
            }

            // Glowing 4-point diamond marker at current progress tip
            const float tipX = (clampedFrac > 0.0001f)
                ? std::clamp(barX0 + barW * clampedFrac, barX0, barX1)
                : barX0;
            const ImVec2 tipC(tipX, cy);
            if (clampedFrac > 0.0001f)
            {
                const float ry = h * 0.5f + (showMilestones ? 4.8f : 3.2f) * scale;
                const float rx = ry * 0.78f;

                dl->AddCircleFilled(tipC, ry * 1.45f, IM_COL32(ar, ag, ab, 24), 24);
                dl->AddCircleFilled(tipC, ry * 0.96f, IM_COL32(ar, ag, ab, 54), 20);
                // Subtle 4-point star light rays
                AddDiamondFilled(dl, tipC, rx * 1.75f, ry * 0.22f, IM_COL32(br, bg, bb, 138));
                AddDiamondFilled(dl, tipC, rx * 0.22f, ry * 1.42f, IM_COL32(br, bg, bb, 138));
                // Dark crisp rim + golden diamond + bright white-gold core
                AddDiamondFilled(dl, tipC, rx + 1.0f * scale, ry + 1.0f * scale, IM_COL32(10, 11, 14, 215));
                AddDiamondFilled(dl, tipC, rx, ry, brightCol);
                AddDiamondFilled(dl, tipC, rx * 0.54f, ry * 0.54f, coreCol);
            }
            else
            {
                const float ry = h * 0.5f + 1.2f * scale;
                const float rx = ry * 0.72f;
                AddDiamondFilled(dl, tipC, rx, ry, innerRimCol);
            }
        }

        static ImU32 LiftCol32(ImU32 col, int delta)
        {
            const int r = std::clamp(static_cast<int>((col >> IM_COL32_R_SHIFT) & 0xFFu) + delta, 0, 255);
            const int g = std::clamp(static_cast<int>((col >> IM_COL32_G_SHIFT) & 0xFFu) + delta, 0, 255);
            const int b = std::clamp(static_cast<int>((col >> IM_COL32_B_SHIFT) & 0xFFu) + delta, 0, 255);
            const int a = static_cast<int>((col >> IM_COL32_A_SHIFT) & 0xFFu);
            return IM_COL32(r, g, b, a);
        }

        bool DrawTopAccentOrbButton(const char* id, const char* label, ImVec2 size, float scale, ImU32 accent)
        {
            const char* labelEnd = label ? ImGui::FindRenderedTextEnd(label) : "";
            ImFont* font = ImGui::GetFont();
            const float fontSize = ImGui::GetFontSize();
            const ImVec2 btnSize = ImGui::CalcItemSize(size, 184.0f * scale, 32.0f * scale);
            const bool pressed = ImGui::InvisibleButton(id, btnSize);
            const bool hov  = ImGui::IsItemHovered();
            const bool held = ImGui::IsItemActive();
            const ImVec2 p0 = ImGui::GetItemRectMin();
            const ImVec2 p1 = ImGui::GetItemRectMax();
            const float w = p1.x - p0.x;
            const float h = p1.y - p0.y;
            if (w <= 1.0f || h <= 1.0f) return pressed;

            const int ar = static_cast<int>(accent & 0xFF);
            const int ag = static_cast<int>((accent >> 8) & 0xFF);
            const int ab = static_cast<int>((accent >> 16) & 0xFF);
            auto mix = [&](int base, int c, float t) { return static_cast<int>(base + (c - base) * t); };
            const float tint = held ? 0.26f : (hov ? 0.22f : 0.16f);
            const ImU32 bgTop = IM_COL32(mix(15, ar, tint * 1.5f), mix(17, ag, tint * 1.5f), mix(21, ab, tint * 1.5f), 250);
            const ImU32 bgBot = IM_COL32(mix(10, ar, tint * 0.6f), mix(12, ag, tint * 0.6f), mix(15, ab, tint * 0.6f), 250);
            const float rd = 3.0f * scale;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(p0, p1, bgBot, rd);
            dl->AddRectFilledMultiColor(ImVec2(p0.x + 1.0f, p0.y + 1.0f), ImVec2(p1.x - 1.0f, p1.y - 1.0f), bgTop, bgTop, bgBot, bgBot);
            const ImU32 rim = IM_COL32(ar, ag, ab, hov ? 235 : 195);
            dl->AddRect(p0, p1, rim, rd, 0, 1.3f * scale);
            dl->AddRect(ImVec2(p0.x + 2.5f * scale, p0.y + 2.5f * scale), ImVec2(p1.x - 2.5f * scale, p1.y - 2.5f * scale),
                        IM_COL32(223, 194, 130, hov ? 90 : 46), rd, 0, 1.0f);

            // Orb / gem
            const ImVec2 oc(p0.x + h * 0.56f, p0.y + h * 0.5f);
            const float r = h * 0.25f;
            dl->AddCircleFilled(oc, r * 1.9f, IM_COL32(ar, ag, ab, 34), 32);
            dl->AddCircleFilled(oc, r * 1.35f, IM_COL32(ar, ag, ab, 52), 32);
            dl->AddCircleFilled(oc, r * 1.12f, IM_COL32(8, 9, 12, 255), 32);
            dl->AddCircle(oc, r * 1.12f, IM_COL32(200, 168, 107, 230), 32, 1.2f * scale);
            dl->AddCircleFilled(oc, r, IM_COL32(mix(ar, 0, 0.35f), mix(ag, 0, 0.35f), mix(ab, 0, 0.35f), 255), 32);
            dl->AddCircleFilled(ImVec2(oc.x, oc.y + r * 0.12f), r * 0.78f, IM_COL32(ar, ag, ab, 255), 32);
            dl->AddCircleFilled(ImVec2(oc.x - r * 0.3f, oc.y - r * 0.34f), r * 0.32f,
                                IM_COL32(mix(ar, 255, 0.7f), mix(ag, 255, 0.7f), mix(ab, 255, 0.7f), 225), 16);

            if (label && label != labelEnd)
            {
                const float offsetX = h * 1.12f;
                const float maxTextW = std::max(8.0f, w - offsetX - 8.0f * scale);
                char fitted[128];
                bool truncated = false;
                FitTextToWidthBuf(font, fontSize, label, labelEnd, maxTextW, fitted, sizeof fitted, &truncated);
                const ImVec2 tsz = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, fitted);
                const ImVec2 tp(p0.x + offsetX, p0.y + (h - tsz.y) * 0.5f + (held ? 0.5f * scale : 0.0f));
                dl->AddText(font, fontSize, ImVec2(tp.x + 1.0f * scale, tp.y + 1.0f * scale), IM_COL32(6, 7, 10, 200), fitted);
                dl->AddText(font, fontSize, tp, IM_COL32(234, 227, 210, 255), fitted);
                if (hov && truncated)
                    ImGui::SetTooltip("%.*s", static_cast<int>(labelEnd - label), label);
            }
            return pressed;
        }

        bool DrawTopRectButton(const char* id, const char* label, ImVec2 size, float scale,
                               bool isEmeraldActive, bool isRubyInactive, bool isSelected, int hueVariant)
        {
            const bool hasOrb = isEmeraldActive || isRubyInactive;
            const char* labelEnd = label ? ImGui::FindRenderedTextEnd(label) : "";
            ImFont* font = ImGui::GetFont();
            const float fontSize = ImGui::GetFontSize();
            const ImVec2 labelSz = (label && label != labelEnd)
                ? font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, label, labelEnd)
                : ImVec2(0.0f, fontSize);

            const float defH = 32.0f * scale;
            const ImVec2 btnSize = ImGui::CalcItemSize(
                size,
                hasOrb ? (labelSz.x + defH * 1.12f + 14.0f * scale)
                       : (labelSz.x + 36.0f * scale),
                defH);

            const bool pressed = ImGui::InvisibleButton(id, btnSize);
            const bool hov  = ImGui::IsItemHovered();
            const bool held = ImGui::IsItemActive();
            const ImVec2 p0 = ImGui::GetItemRectMin();
            const ImVec2 p1 = ImGui::GetItemRectMax();
            const float w = p1.x - p0.x;
            const float h = p1.y - p0.y;
            if (w <= 1.0f || h <= 1.0f) return pressed;

            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float yOff = held ? 0.5f * scale : 0.0f;
            const ImU32 texTint = held
                ? IM_COL32(215, 206, 194, 255)
                : (hov ? IM_COL32(255, 246, 224, 255) : IM_COL32(255, 255, 255, 255));

            if (hasOrb)
            {
                ImTextureID orbTex = isEmeraldActive
                    ? ml::hooks::GetBtnEmeraldRectTex()
                    : ml::hooks::GetBtnRubyRectTex();
                if (isEmeraldActive && hueVariant > 0)
                {
                    const ImTextureID hv = ml::hooks::GetBtnModeHueRectTex(hueVariant);
                    if (hv) orbTex = hv;
                }
                const float leftCap  = std::min(h * 1.15f, w * 0.45f);
                const float rightCap = std::min(h * 0.38f, w * 0.25f);
                if (orbTex)
                {
                    const ImVec2 texSz = isEmeraldActive
                        ? ml::hooks::GetBtnEmeraldRectSize()
                        : ml::hooks::GetBtnRubyRectSize();
                    const float uLeft  = std::clamp((1.15f * texSz.y) / std::max(1.0f, texSz.x), 0.05f, 0.45f);
                    const float uRight = std::clamp(1.0f - (0.38f * texSz.y) / std::max(1.0f, texSz.x), 0.55f, 0.98f);
                    const float xs[4] = { p0.x, p0.x + leftCap, p1.x - rightCap, p1.x };
                    const float us[4] = { 0.0f, uLeft, uRight, 1.0f };
                    for (int i = 0; i < 3; ++i)
                    {
                        if (xs[i + 1] <= xs[i]) continue;
                        dl->AddImage(orbTex,
                                     ImVec2(xs[i], p0.y), ImVec2(xs[i + 1], p1.y),
                                     ImVec2(us[i], 0.0f), ImVec2(us[i + 1], 1.0f),
                                     texTint);
                    }
                }
                else
                {
                    dl->AddRectFilled(p0, p1, isEmeraldActive ? IM_COL32(16, 44, 28, 248) : IM_COL32(44, 16, 20, 248), 2.0f * scale);
                    dl->AddRect(p0, p1, IM_COL32(200, 168, 107, 240), 2.0f * scale, 0, 1.5f * scale);
                }

                if (hov && !held)
                {
                    // Measured btn_ruby_rect / btn_emerald_rect (512x91): inner rail ends at ~7px (y) / ~7.5px (x).
                    const ImVec2 texSz = isEmeraldActive
                        ? ml::hooks::GetBtnEmeraldRectSize()
                        : ml::hooks::GetBtnRubyRectSize();
                    const float yScale = h / std::max(1.0f, texSz.y);
                    const float inPad = std::max(2.0f * scale, yScale * 7.5f);
                    dl->AddRect(ImVec2(p0.x + inPad, p0.y + inPad),
                                ImVec2(p1.x - inPad, p1.y - inPad),
                                IM_COL32(223, 194, 130, 72), 1.5f * scale, 0, std::max(0.8f, 1.0f * scale));
                }

                if (label && label != labelEnd)
                {
                    const float offsetX = h * 1.12f;
                    const float maxTextW = std::max(8.0f, w - offsetX - 8.0f * scale);
                    char fitted[128];
                    bool truncated = false;
                    FitTextToWidthBuf(font, fontSize, label, labelEnd, maxTextW, fitted, sizeof fitted, &truncated);
                    const ImVec2 tsz = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, fitted);
                    const ImVec2 tp(p0.x + offsetX, p0.y + (h - tsz.y) * 0.5f + yOff);
                    dl->AddText(font, fontSize, ImVec2(tp.x + 1.0f * scale, tp.y + 1.0f * scale),
                                IM_COL32(6, 7, 10, 200), fitted);
                    const ImU32 labelCol = isEmeraldActive
                        ? IM_COL32(223, 194, 130, 255)   // #DFC282
                        : IM_COL32(234, 227, 210, 255);  // #EAE3D2
                    dl->AddText(font, fontSize, tp, labelCol, fitted);
                    if (hov && truncated)
                        ImGui::SetTooltip("%.*s", static_cast<int>(labelEnd - label), label);
                }
            }
            else
            {
                const ImTextureID obTex = ml::hooks::GetBtnObsidianRectTex();
                const ImVec4 accent = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
                const ImVec4 activeWash = ImGui::GetStyleColorVec4(ImGuiCol_FrameBgActive);
                const ImU32 accentRim   = ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, isSelected ? 0.92f : 0.38f));
                const ImU32 accentHov   = ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.14f));
                const ImVec2 texSz = obTex ? ml::hooks::GetBtnObsidianRectSize() : ImVec2(512.0f, 63.0f);
                const float cornerPx = texSz.y * 0.36f;
                const float dstCorner = 12.0f * scale;

                if (obTex)
                {
                    const ImU32 plateTint = isSelected
                        ? IM_COL32(255, 248, 232, 255)
                        : texTint;
                    DrawImage9Slice(dl, obTex, p0, p1, texSz, cornerPx, plateTint, dstCorner);
                }
                else
                {
                    dl->AddRectFilled(p0, p1, IM_COL32(18, 21, 28, 248), 2.0f * scale);
                    dl->AddRect(p0, p1, accentRim, 2.0f * scale, 0, 1.5f * scale);
                }

                // Measured btn_obsidian_rect (512x63): outer rail 2px, inner rail 5..6px, interior starts at 8px.
                // Corner filigree scrollwork protrudes diagonally past the inner rail, so round fill corners & clip indicator bar.
                ImVec2 in0 = p0, in1 = p1;
                ComputeButtonInnerRect(p0, p1, texSz, cornerPx, dstCorner, 8.0f, &in0, &in1);
                const float innerRounding = std::max(0.0f, std::min(in1.x - in0.x, in1.y - in0.y) * 0.24f);
                const float scrollClearX  = std::min(dstCorner, w * 0.35f) * (16.0f / std::max(1.0f, cornerPx));

                if (isSelected && in1.x > in0.x + 2.0f && in1.y > in0.y + 2.0f)
                {
                    const ImU32 selFill = ImGui::ColorConvertFloat4ToU32(ImVec4(activeWash.x, activeWash.y, activeWash.z, 0.34f));
                    dl->AddRectFilled(in0, in1, selFill, innerRounding);
                    const ImU32 innerRim = ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.56f));
                    dl->AddRect(in0, in1, innerRim, innerRounding, 0, std::max(0.9f, 1.1f * scale));
                    // Crisp accent bottom indicator strictly inside inner straight rails & clear of bottom corner filigree
                    const float barH = std::max(1.8f, 2.2f * scale);
                    const float barX0 = in0.x + scrollClearX;
                    const float barX1 = in1.x - scrollClearX;
                    if (barX1 > barX0 + 4.0f * scale)
                    {
                        dl->AddRectFilled(ImVec2(barX0, in1.y - barH),
                                          ImVec2(barX1, in1.y),
                                          ImGui::ColorConvertFloat4ToU32(accent), barH * 0.5f);
                    }
                }
                else if (hov && !held && in1.x > in0.x + 2.0f && in1.y > in0.y + 2.0f)
                {
                    dl->AddRectFilled(in0, in1, accentHov, innerRounding);
                    dl->AddRect(in0, in1,
                                ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.36f)),
                                innerRounding, 0, std::max(0.8f, 1.0f * scale));
                }

                if (label && label != labelEnd)
                {
                    const float maxTextW = std::max(8.0f, w - 18.0f * scale);
                    char fitted[128];
                    bool truncated = false;
                    FitTextToWidthBuf(font, fontSize, label, labelEnd, maxTextW, fitted, sizeof fitted, &truncated);
                    const ImVec2 tsz = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, fitted);
                    const ImVec2 tp(p0.x + (w - tsz.x) * 0.5f, p0.y + (h - tsz.y) * 0.5f + yOff);
                    dl->AddText(font, fontSize, ImVec2(tp.x + 1.0f * scale, tp.y + 1.0f * scale),
                                IM_COL32(6, 7, 10, 195), fitted);
                    const ImU32 txtCol = isSelected
                        ? ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x * 0.55f + 0.45f, accent.y * 0.55f + 0.45f, accent.z * 0.55f + 0.45f, 1.0f))
                        : IM_COL32(234, 227, 210, 255); // #EAE3D2
                    dl->AddText(font, fontSize, tp, txtCol, fitted);
                    if (hov && truncated)
                        ImGui::SetTooltip("%.*s", static_cast<int>(labelEnd - label), label);
                }
            }

            return pressed;
        }

        bool DrawTopSquareButton(const char* id, const char* symbol, ImVec2 size, float scale,
                                 bool dangerHover)
        {
            const float defSide = 32.0f * scale;
            const ImVec2 btnSize = ImGui::CalcItemSize(size, defSide, defSide);
            const bool pressed = ImGui::InvisibleButton(id, btnSize);
            const bool hov  = ImGui::IsItemHovered();
            const bool held = ImGui::IsItemActive();
            const ImVec2 p0 = ImGui::GetItemRectMin();
            const ImVec2 p1 = ImGui::GetItemRectMax();
            const float w = p1.x - p0.x;
            const float h = p1.y - p0.y;
            if (w <= 1.0f || h <= 1.0f) return pressed;

            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImTextureID sqTex = ml::hooks::GetBtnSquareObsidianTex();
            const ImU32 texTint = held
                ? IM_COL32(212, 204, 194, 255)
                : (hov ? (dangerHover ? IM_COL32(255, 198, 194, 255) : IM_COL32(255, 246, 222, 255))
                       : IM_COL32(255, 255, 255, 255));
            if (sqTex)
            {
                dl->AddImage(sqTex, p0, p1, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), texTint);
            }
            else
            {
                dl->AddRectFilled(p0, p1, IM_COL32(18, 21, 28, 248), 2.0f * scale);
                dl->AddRect(p0, p1, IM_COL32(200, 168, 107, 235), 2.0f * scale, 0, 1.5f * scale);
            }

            // Measured btn_square_obsidian (160x160): outer rail 1..2px, inner rail 7..8px, interior starts at 10px.
            ImVec2 sqIn0 = p0, sqIn1 = p1;
            ComputeButtonInnerRect(p0, p1, ImVec2(160.0f, 160.0f), 0.0f, 0.0f, 10.0f, &sqIn0, &sqIn1);
            const float sqRound = std::max(0.0f, std::min(sqIn1.x - sqIn0.x, sqIn1.y - sqIn0.y) * 0.22f);
            if (dangerHover && hov && sqIn1.x > sqIn0.x + 1.0f && sqIn1.y > sqIn0.y + 1.0f)
            {
                dl->AddRectFilled(sqIn0, sqIn1, IM_COL32(150, 28, 34, held ? 84 : 58), sqRound);
                dl->AddRect(sqIn0, sqIn1, IM_COL32(216, 86, 82, 165), sqRound, 0, std::max(0.8f, 1.0f * scale));
            }
            else if (hov && !held && sqIn1.x > sqIn0.x + 1.0f && sqIn1.y > sqIn0.y + 1.0f)
            {
                dl->AddRectFilled(sqIn0, sqIn1, IM_COL32(223, 194, 130, 18), sqRound);
                dl->AddRect(sqIn0, sqIn1, IM_COL32(223, 194, 130, 82), sqRound, 0, std::max(0.8f, 1.0f * scale));
            }

            if (symbol && symbol[0])
            {
                ImFont* font = ImGui::GetFont();
                const float fontSize = ImGui::GetFontSize();
                const ImVec2 tsz = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, symbol);
                const float yOff = held ? 0.5f * scale : 0.0f;
                const ImVec2 tp(p0.x + (w - tsz.x) * 0.5f, p0.y + (h - tsz.y) * 0.5f + yOff);
                const ImU32 textCol = (dangerHover && hov)
                    ? IM_COL32(248, 216, 212, 255)
                    : IM_COL32(234, 227, 210, 255); // #EAE3D2
                dl->AddText(font, fontSize, ImVec2(tp.x + 1.0f * scale, tp.y + 1.0f * scale),
                            IM_COL32(6, 7, 10, 195), symbol);
                dl->AddText(font, fontSize, tp, textCol, symbol);
            }

            return pressed;
        }

        void DrawWindowOuterFrame(ImDrawList* dl, ImVec2 winMin, ImVec2 winMax, float scale)
        {
            if (!dl) return;
            const float w = winMax.x - winMin.x;
            const float h = winMax.y - winMin.y;
            if (w <= 8.0f || h <= 8.0f) return;

            const float alpha = std::clamp(ImGui::GetStyle().Alpha, 0.0f, 1.0f);
            if (alpha <= 0.005f) return;
            auto colA = [alpha](int r, int g, int b, int a) -> ImU32 {
                return IM_COL32(r, g, b, static_cast<int>(static_cast<float>(a) * alpha + 0.5f));
            };

            // Double thin aged gold perimeter border: 1.5px #C8A86B + 1.5px #090A0D channel + 1px #6E5629 inner
            const float tOut = std::max(1.0f, 1.5f * scale);
            const float tGrv = std::max(1.0f, 1.5f * scale);
            const float tIn  = std::max(0.8f, 1.0f * scale);

            const float offOut = tOut * 0.5f;
            const float offGrv = tOut + tGrv * 0.5f;
            const float offIn  = tOut + tGrv + tIn * 0.5f;

            dl->AddRect(ImVec2(winMin.x + offOut, winMin.y + offOut),
                        ImVec2(winMax.x - offOut, winMax.y - offOut),
                        colA(200, 168, 107, 245), 0.0f, 0, tOut);
            dl->AddRect(ImVec2(winMin.x + offGrv, winMin.y + offGrv),
                        ImVec2(winMax.x - offGrv, winMax.y - offGrv),
                        colA(9, 10, 13, 245), 0.0f, 0, tGrv);
            dl->AddRect(ImVec2(winMin.x + offIn, winMin.y + offIn),
                        ImVec2(winMax.x - offIn, winMax.y - offIn),
                        colA(110, 86, 41, 230), 0.0f, 0, tIn);

            if (const ImTextureID cornerTex = ml::hooks::GetWinBaroqueCornerTex())
            {
                const float cs = std::min(84.0f * scale, std::min(w, h) * 0.45f);
                const ImU32 tint = colA(255, 255, 255, 255);

                // Top-left: uv0=(0,0), uv1=(1,1)
                dl->AddImage(cornerTex,
                             winMin,
                             ImVec2(winMin.x + cs, winMin.y + cs),
                             ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), tint);
                // Top-right: uv0=(1,0), uv1=(0,1)
                dl->AddImage(cornerTex,
                             ImVec2(winMax.x - cs, winMin.y),
                             ImVec2(winMax.x, winMin.y + cs),
                             ImVec2(1.0f, 0.0f), ImVec2(0.0f, 1.0f), tint);
                // Bottom-left: uv0=(0,1), uv1=(1,0)
                dl->AddImage(cornerTex,
                             ImVec2(winMin.x, winMax.y - cs),
                             ImVec2(winMin.x + cs, winMax.y),
                             ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f), tint);
                // Bottom-right: uv0=(1,1), uv1=(0,0)
                dl->AddImage(cornerTex,
                             ImVec2(winMax.x - cs, winMax.y - cs),
                             winMax,
                             ImVec2(1.0f, 1.0f), ImVec2(0.0f, 0.0f), tint);
            }
        }

        void DrawHeaderStoneAndGlyphs(ImDrawList* dl, ImVec2 headerMin, ImVec2 headerMax,
                                       float gapLeftX, float gapRightX, float scale,
                                       ImFont* fallbackFont)
        {
            if (!dl) return;
            const float w = headerMax.x - headerMin.x;
            const float h = headerMax.y - headerMin.y;
            if (w <= 1.0f || h <= 1.0f) return;
            if (!IsRectVisibleInDrawList(dl, headerMin, headerMax)) return;

            int stoneW = 0, stoneH = 0;
            const ImTextureID stoneTex = ml::hooks::GetHeaderStoneTileTexture(stoneW, stoneH);
            int glyphW = 0, glyphH = 0;
            const ImTextureID glyphTex = ml::hooks::GetHeaderCrimsonQoLGlyphsTexture(glyphW, glyphH);

            const float alpha = std::clamp(ImGui::GetStyle().Alpha, 0.0f, 1.0f);
            if (alpha <= 0.005f) return;
            const int a255 = static_cast<int>(255.0f * alpha + 0.5f);
            const ImU32 tint = IM_COL32(255, 255, 255, a255);

            // Layer 1: Seamless alternating mirrored slate-basalt stone + vignette + double aged-gold bottom divider
            dl->PushClipRect(headerMin, headerMax, true);
            if (stoneTex)
            {
                const float stoneAspect = (stoneH > 0) ? static_cast<float>(stoneW) / static_cast<float>(stoneH) : 2.333f;
                const float tileW = std::max(8.0f, h * stoneAspect);
                int idx = 0;
                for (float x = headerMin.x; x < headerMax.x; x += tileW, ++idx)
                {
                    const ImVec2 uv0 = (idx % 2 == 0) ? ImVec2(0.0f, 0.0f) : ImVec2(1.0f, 0.0f);
                    const ImVec2 uv1 = (idx % 2 == 0) ? ImVec2(1.0f, 1.0f) : ImVec2(0.0f, 1.0f);
                    dl->AddImage(stoneTex,
                                 ImVec2(x, headerMin.y), ImVec2(x + tileW, headerMax.y),
                                 uv0, uv1, tint);
                }
            }
            else
            {
                DrawTexturedObsidianTiled(dl, headerMin, headerMax, tint, scale);
            }

            const int vigA = static_cast<int>(55.0f * alpha + 0.5f);
            const ImU32 vigCol  = IM_COL32(8, 10, 14, vigA);
            const ImU32 vigZero = IM_COL32(8, 10, 14, 0);
            const float vigH = h * 0.28f;
            dl->AddRectFilledMultiColor(headerMin, ImVec2(headerMax.x, headerMin.y + vigH),
                                        vigCol, vigCol, vigZero, vigZero);
            dl->AddRectFilledMultiColor(ImVec2(headerMin.x, headerMax.y - vigH), headerMax,
                                        vigZero, vigZero, vigCol, vigCol);

            const float tTop = std::max(1.0f, 1.8f * scale);
            const float tMid = std::max(1.0f, 1.5f * scale);
            const float tBot = std::max(0.8f, 1.0f * scale);
            const float yBot = headerMax.y - tBot * 0.5f;
            const float yMid = headerMax.y - tBot - tMid * 0.5f;
            const float yTop = headerMax.y - tBot - tMid - tTop * 0.5f;
            dl->AddLine(ImVec2(headerMin.x, yTop), ImVec2(headerMax.x, yTop),
                        IM_COL32(200, 168, 107, static_cast<int>(245.0f * alpha + 0.5f)), tTop); // #C8A86B
            dl->AddLine(ImVec2(headerMin.x, yMid), ImVec2(headerMax.x, yMid),
                        IM_COL32(9, 10, 13, static_cast<int>(245.0f * alpha + 0.5f)), tMid);     // #090A0D
            dl->AddLine(ImVec2(headerMin.x, yBot), ImVec2(headerMax.x, yBot),
                        IM_COL32(110, 86, 41, static_cast<int>(230.0f * alpha + 0.5f)), tBot);   // #6E5629
            dl->PopClipRect();

            // Layer 2: Centered aspect-locked engraved-stone CrimsonQoL wordmark (drawn once;
            // bevel, cavity shadow, patina and subtle recess are baked into the 4x-supersampled sprite).
            const float availW = gapRightX - gapLeftX - 24.0f * scale;
            if (availW >= 48.0f * scale)
            {
                const float cx = (gapLeftX + gapRightX) * 0.5f;
                const float cy = (headerMin.y + headerMax.y) * 0.5f;

                if (glyphTex)
                {
                    const float glyphAspect = (glyphH > 0) ? static_cast<float>(glyphW) / static_cast<float>(glyphH) : 4.38f;
                    float drawH = h * 0.72f;
                    float drawW = drawH * glyphAspect;
                    if (drawW > availW)
                    {
                        drawW = availW;
                        drawH = drawW / glyphAspect;
                    }
                    const ImVec2 gMin(std::floor(cx - drawW * 0.5f + 0.5f),
                                      std::floor(cy - drawH * 0.5f + 0.5f));
                    const ImVec2 gMax(gMin.x + drawW, gMin.y + drawH);

                    dl->AddImage(glyphTex, gMin, gMax, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), tint);
                }
                else
                {
                    // Beveled engraved fallback if the embedded sprite failed to load
                    static constexpr const char* kWordmark = "CrimsonQoL";
                    ImFont* fnt = fallbackFont ? fallbackFont : ImGui::GetFont();
                    if (fnt)
                    {
                        float fntSz = std::max(12.0f * scale, std::min(fnt->FontSize * 0.92f, h * 0.44f));
                        ImVec2 txtSz = fnt->CalcTextSizeA(fntSz, FLT_MAX, 0.0f, kWordmark);
                        if (txtSz.x > availW && txtSz.x > 1.0f)
                        {
                            fntSz *= (availW / txtSz.x);
                            txtSz = fnt->CalcTextSizeA(fntSz, FLT_MAX, 0.0f, kWordmark);
                        }
                        const float tx = std::floor(cx - txtSz.x * 0.5f + 0.5f);
                        const float ty = std::floor(cy - txtSz.y * 0.5f + 0.5f);
                        const float bev = std::max(0.8f, 0.95f * scale);

                        const ImU32 topShadowCol = IM_COL32(16, 13, 10, static_cast<int>(195.0f * alpha + 0.5f));
                        const ImU32 botBevelCol  = IM_COL32(194, 166, 108, static_cast<int>(155.0f * alpha + 0.5f)); // ~#C2A66C
                        const ImU32 fillGoldCol  = IM_COL32(156, 129, 79, static_cast<int>(240.0f * alpha + 0.5f));  // #9C814F

                        dl->AddText(fnt, fntSz, ImVec2(tx, ty - bev), topShadowCol, kWordmark);
                        dl->AddText(fnt, fntSz, ImVec2(tx, ty + bev), botBevelCol, kWordmark);
                        dl->AddText(fnt, fntSz, ImVec2(tx, ty), fillGoldCol, kWordmark);
                    }
                }
            }
        }

        void DrawSidebarDiamondDivider(ImDrawList* dl, ImVec2 centerPos, float halfWidth, float scale)
        {
            if (!dl || halfWidth <= 14.0f * scale) return;
            const float thick = std::max(0.8f, 1.0f * scale);
            const ImU32 lineCol = IM_COL32(184, 150, 90, 145);
            const ImU32 chevCol = IM_COL32(184, 150, 90, 230); // #B8965A

            // Flanking < and > chevrons around centerPos at offsetX = 9.0f * scale
            const float offX = 9.0f * scale;
            const float chevW = 3.2f * scale;
            const float chevH = 3.2f * scale;
            const float chevThick = std::max(0.9f, 1.15f * scale);

            const float lxTip = centerPos.x - offX - chevW * 0.55f;
            const float lxArm = centerPos.x - offX + chevW * 0.45f;
            const ImVec2 lChev[3] = {
                ImVec2(lxArm, centerPos.y - chevH),
                ImVec2(lxTip, centerPos.y),
                ImVec2(lxArm, centerPos.y + chevH)
            };
            dl->AddPolyline(lChev, 3, chevCol, ImDrawFlags_None, chevThick);

            const float rxTip = centerPos.x + offX + chevW * 0.55f;
            const float rxArm = centerPos.x + offX - chevW * 0.45f;
            const ImVec2 rChev[3] = {
                ImVec2(rxArm, centerPos.y - chevH),
                ImVec2(rxTip, centerPos.y),
                ImVec2(rxArm, centerPos.y + chevH)
            };
            dl->AddPolyline(rChev, 3, chevCol, ImDrawFlags_None, chevThick);

            // Thin aged-gold horizontal line broken cleanly around < <> >
            const float gapX = offX + chevW * 0.55f + 3.0f * scale;
            if (halfWidth > gapX)
            {
                dl->AddLine(ImVec2(centerPos.x - halfWidth, centerPos.y),
                            ImVec2(centerPos.x - gapX, centerPos.y),
                            lineCol, thick);
                dl->AddLine(ImVec2(centerPos.x + gapX, centerPos.y),
                            ImVec2(centerPos.x + halfWidth, centerPos.y),
                            lineCol, thick);
            }

            // Central double diamond: outer 5.0f * scale (#DFC48C), dark core (#11141B), inner 2.5f * scale (#B8965A)
            const float rOuter = 5.0f * scale;
            const float rCore  = 3.6f * scale;
            const float rInner = 2.5f * scale;
            AddDiamondFilled(dl, centerPos, rOuter, rOuter, IM_COL32(223, 196, 140, 255)); // #DFC48C
            AddDiamondFilled(dl, centerPos, rCore,  rCore,  IM_COL32(17, 20, 27, 255));    // #11141B
            AddDiamondFilled(dl, centerPos, rInner, rInner, IM_COL32(184, 150, 90, 255));  // #B8965A
        }

        void DrawSidebarActivePlate(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float scale)
        {
            if (!dl) return;
            const float w = p1.x - p0.x;
            const float h = p1.y - p0.y;
            if (w <= 4.0f || h <= 4.0f) return;

            const float midX = p0.x + w * 0.46f;
            const ImVec4 activeWash = ImGui::GetStyleColorVec4(ImGuiCol_FrameBgActive);
            const ImVec4 accent     = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
            const ImU32 cLeft  = ImGui::ColorConvertFloat4ToU32(ImVec4(activeWash.x * 0.72f, activeWash.y * 0.72f, activeWash.z * 0.72f, 0.96f));
            const ImU32 cMid   = ImGui::ColorConvertFloat4ToU32(ImVec4(activeWash.x * 0.36f, activeWash.y * 0.36f, activeWash.z * 0.36f, 0.90f));
            const ImU32 cRight = IM_COL32(18, 20, 27, 210);

            dl->AddRectFilledMultiColor(p0, ImVec2(midX, p1.y), cLeft, cMid, cMid, cLeft);
            dl->AddRectFilledMultiColor(ImVec2(midX, p0.y), p1, cMid, cRight, cRight, cMid);

            // Subtle top specular highlight
            const float tThin = std::max(0.8f, 1.0f * scale);
            dl->AddLine(ImVec2(p0.x + 3.0f * scale, p0.y + 1.5f * scale),
                        ImVec2(p1.x - 2.0f * scale, p0.y + 1.5f * scale),
                        ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.30f)), tThin);

            // Outer palette-accent border + inner dark bronze border
            dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.78f)), 0.0f, 0, tThin);
            const float ins = std::max(1.2f, 1.6f * scale);
            dl->AddRect(ImVec2(p0.x + ins, p0.y + ins),
                        ImVec2(p1.x - ins, p1.y - ins),
                        IM_COL32(94, 72, 35, 140), 0.0f, 0, tThin);

            // Luminous accent vertical bar on left edge
            const float barW = std::max(2.0f, 3.0f * scale);
            dl->AddRectFilled(p0, ImVec2(p0.x + barW, p1.y), ImGui::ColorConvertFloat4ToU32(accent));
        }

        void DrawSidebarDiamondProgressBar(ImDrawList* dl, ImVec2 barMin, ImVec2 barMax, float progress01, float scale)
        {
            if (!dl || barMax.x <= barMin.x + 2.0f) return;

            const float cy = (barMin.y + barMax.y) * 0.5f;
            const float trackH = std::max(2.0f, 3.0f * scale);
            const ImVec2 tMin(barMin.x, cy - trackH * 0.5f);
            const ImVec2 tMax(barMax.x, cy + trackH * 0.5f);

            dl->AddRectFilled(tMin, tMax, IM_COL32(24, 28, 37, 230), 1.0f * scale);
            dl->AddRect(tMin, tMax, IM_COL32(94, 72, 35, 110), 1.0f * scale, 0, std::max(0.8f, 1.0f * scale));

            const float p = std::clamp(progress01, 0.0f, 1.0f);
            const float fillX = barMin.x + (barMax.x - barMin.x) * p;
            if (p > 0.001f && fillX > barMin.x + 0.5f)
            {
                const ImU32 gLeft  = IM_COL32(138, 109, 59, 255);
                const ImU32 gRight = IM_COL32(223, 196, 140, 255);
                dl->AddRectFilledMultiColor(tMin, ImVec2(fillX, tMax.y), gLeft, gRight, gRight, gLeft);
            }

            // 4-point diamond tip at exact progress fillX
            const float r = 4.2f * scale;
            const ImVec2 tipC(fillX, cy);
            AddDiamondFilled(dl, tipC, r + 1.0f * scale, r + 1.0f * scale, IM_COL32(13, 15, 20, 255)); // #0D0F14 contour
            const ImU32 fillCol = (p > 0.001f) ? IM_COL32(242, 218, 155, 255) : IM_COL32(138, 109, 59, 255); // #F2DA9B or #8A6D3B
            AddDiamondFilled(dl, tipC, r, r, fillCol);
        }

        static inline float SnapHalf(float v)
        {
            return std::floor(v) + 0.5f;
        }

        void DrawObsidianDoubleFrame(ImDrawList* dl, ImVec2 p0, ImVec2 p1, bool isHighlighted, float scale)
        {
            if (!dl) return;
            const float x0 = std::floor(p0.x);
            const float y0 = std::floor(p0.y);
            const float x1 = std::floor(p1.x);
            const float y1 = std::floor(p1.y);
            if (x1 - x0 <= 6.0f || y1 - y0 <= 6.0f) return;

            // Deep obsidian fill
            dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), IM_COL32(18, 21, 28, 242));

            const float tOut = std::max(1.0f, 1.0f * scale);
            const float tGap = std::max(1.0f, 1.5f * scale);
            const float tIn  = std::max(1.0f, 1.0f * scale);

            const float gOff  = std::floor(tOut + tGap * 0.5f) + 0.5f;
            const float inOff = std::floor(tOut + tGap) + 0.5f;

            // Inner recessed channel (#090B0F) drawn first so outer/inner rims remain razor sharp
            dl->AddRect(ImVec2(x0 + gOff, y0 + gOff),
                        ImVec2(x1 - gOff, y1 - gOff),
                        IM_COL32(9, 11, 15, 255), 0.0f, 0, tGap);

            // Outer antique-gold border (#8C6F3B or #DFC48C when highlighted)
            const ImU32 outerCol = isHighlighted ? IM_COL32(223, 196, 140, 255) : IM_COL32(140, 111, 59, 255);
            dl->AddRect(ImVec2(x0 + 0.5f, y0 + 0.5f),
                        ImVec2(x1 - 0.5f, y1 - 0.5f),
                        outerCol, 0.0f, 0, tOut);

            // Inner aged-gold border
            const ImU32 innerCol = isHighlighted ? IM_COL32(200, 168, 107, 175) : IM_COL32(110, 86, 41, 130);
            dl->AddRect(ImVec2(x0 + inOff, y0 + inOff),
                        ImVec2(x1 - inOff, y1 - inOff),
                        innerCol, 0.0f, 0, tIn);

            // 4 engraved inner corner square accents (#B8965A)
            const float dotSz = std::max(1.5f, 2.0f * scale);
            const float dIn = std::floor(inOff + tIn * 0.5f + 0.5f);
            const ImU32 dotCol = IM_COL32(184, 150, 90, 255);
            dl->AddRectFilled(ImVec2(x0 + dIn,         y0 + dIn),         ImVec2(x0 + dIn + dotSz, y0 + dIn + dotSz), dotCol);
            dl->AddRectFilled(ImVec2(x1 - dIn - dotSz, y0 + dIn),         ImVec2(x1 - dIn,         y0 + dIn + dotSz), dotCol);
            dl->AddRectFilled(ImVec2(x0 + dIn,         y1 - dIn - dotSz), ImVec2(x0 + dIn + dotSz, y1 - dIn),         dotCol);
            dl->AddRectFilled(ImVec2(x1 - dIn - dotSz, y1 - dIn - dotSz), ImVec2(x1 - dIn,         y1 - dIn),         dotCol);
        }

        void DrawObsidianSearchBar(ImDrawList* dl, ImVec2 p0, ImVec2 p1, bool isFocused, float scale)
        {
            if (!dl) return;
            DrawObsidianDoubleFrame(dl, p0, p1, isFocused, scale);

            const float r  = 4.2f * scale;
            const float cx = SnapHalf(p0.x + 12.0f * scale);
            const float cy = SnapHalf((p0.y + p1.y) * 0.5f - 0.8f * scale);
            const ImU32 iconCol = isFocused ? IM_COL32(223, 196, 140, 255) : IM_COL32(142, 138, 130, 255);
            dl->AddCircle(ImVec2(cx, cy), r, iconCol, 20, std::max(1.2f, 1.4f * scale));

            constexpr float kInvSqrt2 = 0.70710678f;
            const float s0 = r * kInvSqrt2;
            const float s1 = s0 + 3.4f * scale;
            dl->AddLine(ImVec2(cx + s0, cy + s0), ImVec2(cx + s1, cy + s1), iconCol, std::max(1.4f, 1.6f * scale));
        }

        void DrawObsidianGoldActionButton(ImDrawList* dl, ImVec2 p0, ImVec2 p1, bool isActiveGold, bool isHovered, float scale)
        {
            if (!dl) return;
            if (!isActiveGold)
            {
                DrawObsidianDoubleFrame(dl, p0, p1, isHovered, scale);
                return;
            }

            const float x0 = std::floor(p0.x);
            const float y0 = std::floor(p0.y);
            const float x1 = std::floor(p1.x);
            const float y1 = std::floor(p1.y);
            if (x1 - x0 <= 4.0f || y1 - y0 <= 4.0f) return;

            const ImU32 topCol = LiftCol32(IM_COL32(205, 174, 112, 255), isHovered ? 14 : 0);
            const ImU32 botCol = LiftCol32(IM_COL32(150, 119, 63, 255), isHovered ? 10 : 0);
            dl->AddRectFilledMultiColor(ImVec2(x0, y0), ImVec2(x1, y1), topCol, topCol, botCol, botCol);

            const float tOut = std::max(1.0f, 1.0f * scale);
            const float tIn  = std::max(1.0f, 1.0f * scale);
            const float inOff = std::floor(tOut + 0.5f * scale) + 0.5f;

            // Light gold outer rim (#EFE0B9) + deep bronze inner rim (#6E5424)
            dl->AddRect(ImVec2(x0 + 0.5f, y0 + 0.5f),
                        ImVec2(x1 - 0.5f, y1 - 0.5f),
                        IM_COL32(239, 224, 185, 255), 0.0f, 0, tOut);
            dl->AddRect(ImVec2(x0 + inOff, y0 + inOff),
                        ImVec2(x1 - inOff, y1 - inOff),
                        IM_COL32(110, 84, 36, 255), 0.0f, 0, tIn);
        }

        void DrawEnchantmentCircleNode(ImDrawList* dl, ImVec2 center, float radius,
                                       bool isSelected, bool isHovered, float scale)
        {
            if (!dl || radius <= 2.0f) return;
            const ImVec2 c(SnapHalf(center.x), SnapHalf(center.y));

            if (isSelected)
            {
                // Subtle warm outer aura
                dl->AddCircleFilled(c, radius + 2.5f * scale, IM_COL32(223, 175, 95, 50), 28);
                // Deep amber-crimson fill with lighter warm core
                dl->AddCircleFilled(c, radius, IM_COL32(88, 34, 18, 250), 28);
                dl->AddCircleFilled(ImVec2(c.x, c.y - radius * 0.08f), radius * 0.72f, IM_COL32(146, 66, 28, 175), 24);
                dl->AddCircleFilled(c, radius * 0.42f, IM_COL32(194, 108, 44, 90), 20);
                // Luminous double gold ring (#F2DA9B outer + #B8965A inner)
                dl->AddCircle(c, radius, IM_COL32(242, 218, 155, 255), 28, std::max(1.0f, 1.4f * scale));
                const float innerR = std::max(1.0f, radius - 2.2f * scale);
                dl->AddCircle(c, innerR, IM_COL32(184, 150, 90, 235), 28, std::max(0.8f, 1.0f * scale));
            }
            else
            {
                const ImU32 fillCol = isHovered ? IM_COL32(28, 32, 42, 245) : IM_COL32(20, 23, 31, 240);
                const ImU32 ringCol = isHovered ? IM_COL32(200, 168, 107, 245) : IM_COL32(110, 86, 41, 225);
                dl->AddCircleFilled(c, radius, fillCol, 24);
                dl->AddCircle(c, radius, ringCol, 24, std::max(0.9f, 1.0f * scale));
            }
        }

        void SafetyBadge(const char* label, bool activeGood, float scale)
        {
            const ImVec2 sz = ImGui::CalcTextSize(label);
            const float padX = 10.0f * scale;
            const float h = ImGui::GetTextLineHeight() + 8.0f * scale;
            const float w = sz.x + padX * 2.0f + 12.0f * scale;
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const ImVec2 p1(p0.x + w, p0.y + h);
            ImGui::Dummy(ImVec2(w, h));
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec4 accent = activeGood ? Tokens::kSageGood : Tokens::kAmberWarn;
            dl->AddRectFilled(p0, p1, IM_COL32(10, 12, 15, 225), 3.0f * scale);
            dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.55f)), 3.0f * scale, 0, 1.0f * scale);
            dl->AddCircleFilled(ImVec2(p0.x + 9.0f * scale, (p0.y + p1.y) * 0.5f), 3.2f * scale,
                                ImGui::ColorConvertFloat4ToU32(accent), 12);
            dl->AddText(ImVec2(p0.x + 17.0f * scale, p0.y + 4.0f * scale),
                        ImGui::ColorConvertFloat4ToU32(accent), label);
        }

        void Keycap(const char* keyName, const char* actionText, float scale)
        {
            const ImVec4 accent = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
            const ImVec2 ks = ImGui::CalcTextSize(keyName);
            const ImVec2 as = ImGui::CalcTextSize(actionText);
            const float kh = ImGui::GetTextLineHeight() + 4.0f * scale;
            const float kw = ks.x + 12.0f * scale;
            const float totalW = kw + 6.0f * scale + as.x;
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const ImVec2 p1(p0.x + kw, p0.y + kh);
            ImGui::Dummy(ImVec2(totalW, kh));
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(Tokens::kElevatedBg), 3.0f * scale);
            dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(Tokens::kHairlineHi), 3.0f * scale, 0, 1.0f * scale);
            dl->AddText(ImVec2(p0.x + 6.0f * scale, p0.y + 2.0f * scale),
                        ImGui::ColorConvertFloat4ToU32(accent), keyName);
            dl->AddText(ImVec2(p1.x + 6.0f * scale, p0.y + 2.0f * scale),
                        ImGui::ColorConvertFloat4ToU32(Tokens::kDisabledText), actionText);
        }

        void DrawVectorMagnifier(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
        {
            const float s = std::max(1.0f, r / 5.5f);
            dl->AddCircle(ImVec2(c.x - r * 0.18f, c.y - r * 0.18f), r * 0.65f, col, 16, 1.5f * s);
            dl->AddLine(ImVec2(c.x + r * 0.28f, c.y + r * 0.28f),
                        ImVec2(c.x + r * 0.85f, c.y + r * 0.85f), col, 1.8f * s);
        }

        void DrawVectorBolt(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
        {
            const ImVec2 pts[6] = {
                ImVec2(c.x + r * 0.15f, c.y - r * 0.85f),
                ImVec2(c.x - r * 0.48f, c.y + r * 0.08f),
                ImVec2(c.x - r * 0.02f, c.y + r * 0.08f),
                ImVec2(c.x - r * 0.18f, c.y + r * 0.85f),
                ImVec2(c.x + r * 0.52f, c.y - r * 0.10f),
                ImVec2(c.x + r * 0.06f, c.y - r * 0.10f)
            };
            dl->AddConvexPolyFilled(pts, 6, col);
        }
    }
}

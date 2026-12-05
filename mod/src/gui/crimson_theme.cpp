#include "crimson_theme.h"

#include <imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>

namespace ml::ui
{
    void ApplyCrimsonTheme(float scale, int palette)
    {
        palette = std::clamp(palette, 0, 5);
        ImVec4 gold = Tokens::kGoldChamp;
        ImVec4 goldDim = Tokens::kGoldDim;
        ImVec4 crimson = Tokens::kCrimsonBase;
        ImVec4 crimsonHi = Tokens::kCrimsonHi;
        switch (palette)
        {
            case 1: gold = ImVec4(0.46f, 0.70f, 0.91f, 1.0f); goldDim = ImVec4(0.33f, 0.52f, 0.71f, 1.0f); crimson = ImVec4(0.10f, 0.27f, 0.44f, 1.0f); crimsonHi = ImVec4(0.16f, 0.39f, 0.60f, 1.0f); break;
            case 2: gold = ImVec4(0.43f, 0.78f, 0.60f, 1.0f); goldDim = ImVec4(0.30f, 0.59f, 0.44f, 1.0f); crimson = ImVec4(0.08f, 0.32f, 0.22f, 1.0f); crimsonHi = ImVec4(0.12f, 0.46f, 0.31f, 1.0f); break;
            case 3: gold = ImVec4(0.72f, 0.57f, 0.90f, 1.0f); goldDim = ImVec4(0.54f, 0.41f, 0.70f, 1.0f); crimson = ImVec4(0.31f, 0.16f, 0.43f, 1.0f); crimsonHi = ImVec4(0.43f, 0.23f, 0.59f, 1.0f); break;
            case 4: gold = ImVec4(0.88f, 0.55f, 0.31f, 1.0f); goldDim = ImVec4(0.69f, 0.41f, 0.23f, 1.0f); crimson = ImVec4(0.42f, 0.20f, 0.10f, 1.0f); crimsonHi = ImVec4(0.57f, 0.27f, 0.13f, 1.0f); break;
            case 5: gold = ImVec4(0.61f, 0.70f, 0.76f, 1.0f); goldDim = ImVec4(0.43f, 0.51f, 0.58f, 1.0f); crimson = ImVec4(0.23f, 0.29f, 0.34f, 1.0f); crimsonHi = ImVec4(0.32f, 0.40f, 0.47f, 1.0f); break;
            default: break;
        }
        ImGuiStyle& s = ImGui::GetStyle();
        s.WindowRounding    = 8.0f * scale;
        s.ChildRounding     = 6.0f * scale;
        s.FrameRounding     = 5.0f * scale;
        s.GrabRounding      = 4.0f * scale;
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
        // Make scrollbars easy to grab with a mouse while keeping a restrained track.
        s.ScrollbarSize     = std::max(17.0f, 18.0f * scale);
        s.GrabMinSize       = std::max(30.0f, 32.0f * scale);

        ImVec4* c = s.Colors;
        c[ImGuiCol_Text]                 = Tokens::kIvoryText;
        c[ImGuiCol_TextDisabled]         = Tokens::kMutedText;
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
        c[ImGuiCol_ScrollbarBg]          = ImVec4(0.02f, 0.02f, 0.03f, 0.35f);
        c[ImGuiCol_ScrollbarGrab]        = ImVec4(goldDim.x, goldDim.y, goldDim.z, 0.62f);
        c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(gold.x, gold.y, gold.z, 0.78f);
        c[ImGuiCol_ScrollbarGrabActive]  = gold;
        c[ImGuiCol_CheckMark]            = gold;
        c[ImGuiCol_SliderGrab]           = gold;
        c[ImGuiCol_SliderGrabActive]     = gold;
        c[ImGuiCol_Button]               = ImVec4(0.105f, 0.114f, 0.137f, 0.92f);
        c[ImGuiCol_ButtonHovered]        = ImVec4(crimson.x, crimson.y, crimson.z, 0.56f);
        c[ImGuiCol_ButtonActive]         = ImVec4(crimsonHi.x, crimsonHi.y, crimsonHi.z, 0.98f);
        c[ImGuiCol_TextSelectedBg]       = ImVec4(crimsonHi.x, crimsonHi.y, crimsonHi.z, 0.40f);
        c[ImGuiCol_Header]               = ImVec4(crimson.x, crimson.y, crimson.z, 0.26f);
        c[ImGuiCol_HeaderHovered]        = ImVec4(crimson.x, crimson.y, crimson.z, 0.42f);
        c[ImGuiCol_HeaderActive]         = ImVec4(crimsonHi.x, crimsonHi.y, crimsonHi.z, 0.56f);
        c[ImGuiCol_Separator]            = ImVec4(Tokens::kHairline.x, Tokens::kHairline.y, Tokens::kHairline.z, 0.62f);
        c[ImGuiCol_SeparatorHovered]     = Tokens::kHairlineHi;
        c[ImGuiCol_SeparatorActive]      = crimsonHi;
        c[ImGuiCol_ResizeGrip]           = Tokens::kHairline;
        c[ImGuiCol_ResizeGripHovered]    = Tokens::kHairlineHi;
        c[ImGuiCol_ResizeGripActive]     = Tokens::kGoldChamp;
    }

    namespace Widgets
    {
        static float Animate01(ImGuiID id, bool target, float speed = 10.0f)
        {
            static std::unordered_map<ImGuiID, float> s_anim;
            auto it = s_anim.find(id);
            if (it == s_anim.end())
            {
                s_anim.emplace(id, target ? 1.0f : 0.0f);
                return target ? 1.0f : 0.0f;
            }
            const float dst = target ? 1.0f : 0.0f;
            const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.001f, 0.05f);
            it->second += (dst - it->second) * std::min(1.0f, dt * speed);
            if (std::fabs(dst - it->second) < 0.005f) it->second = dst;
            return it->second;
        }

        static ImU32 LerpU32(const ImVec4& a, const ImVec4& b, float t)
        {
            return ImGui::ColorConvertFloat4ToU32(ImVec4(
                a.x + (b.x - a.x) * t,
                a.y + (b.y - a.y) * t,
                a.z + (b.z - a.z) * t,
                a.w + (b.w - a.w) * t));
        }

        void GradientDivider(float scale, float padY)
        {
            ImGui::Dummy(ImVec2(0.0f, padY * scale));
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const float w = std::max(32.0f, ImGui::GetContentRegionAvail().x);
            dl->AddLine(p0, ImVec2(p0.x + w, p0.y), IM_COL32(137, 145, 160, 48), 1.0f * scale);
            ImGui::Dummy(ImVec2(0.0f, (padY + 1.0f) * scale));
        }

        struct CardState { ImVec2 topLeft; float width; float pad; float prevWorkMaxX; float prevContentMaxX; };
        static CardState s_cardStack[8];
        static int       s_cardDepth = 0;

        void SectionCardBegin(const char* id, const char* title, const char* subtitle, ImFont* headFont, float scale)
        {
            const float pad = 14.0f * scale;
            const float w = std::max(200.0f, ImGui::GetContentRegionAvail().x);
            const float innerW = std::max(160.0f, w - pad * 2.0f);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->ChannelsSplit(2);
            dl->ChannelsSetCurrent(1);

            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            ImGuiWindow* win = ImGui::GetCurrentWindow();
            const float prevWorkMaxX = win->WorkRect.Max.x;
            const float prevContentMaxX = win->ContentRegionRect.Max.x;
            if (s_cardDepth < 8)
                s_cardStack[s_cardDepth++] = { p0, w, pad, prevWorkMaxX, prevContentMaxX };

            win->WorkRect.Max.x = p0.x + pad + innerW;
            win->ContentRegionRect.Max.x = p0.x + pad + innerW;

            ImGui::SetCursorScreenPos(ImVec2(p0.x + pad, p0.y + pad * 0.85f));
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
                dl->AddLine(d0, ImVec2(d0.x + innerW, d0.y), IM_COL32(137, 145, 160, 44), 1.0f);
                ImGui::Dummy(ImVec2(0.0f, 5.0f * scale));
            }
        }

        void SectionCardEnd(float scale)
        {
            ImGui::PopTextWrapPos();
            ImGui::PopItemWidth();
            ImGui::PopID();
            ImGui::EndGroup();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const CardState st = (s_cardDepth > 0) ? s_cardStack[--s_cardDepth] : CardState{ ImGui::GetItemRectMin(), ImGui::GetContentRegionAvail().x, 12.0f * scale, 0.0f, 0.0f };
            ImGuiWindow* win = ImGui::GetCurrentWindow();
            if (st.prevWorkMaxX > 0.0f) win->WorkRect.Max.x = st.prevWorkMaxX;
            if (st.prevContentMaxX > 0.0f) win->ContentRegionRect.Max.x = st.prevContentMaxX;

            const ImVec2 p1(st.topLeft.x + st.width, ImGui::GetItemRectMax().y + st.pad * 0.85f);

            dl->ChannelsSetCurrent(0);
            const float round = 4.0f * scale;
            dl->AddRectFilled(st.topLeft, p1, ImGui::ColorConvertFloat4ToU32(Tokens::kElevatedBg), round);
            dl->AddRect(st.topLeft, p1, IM_COL32(112, 122, 138, 58), round, 0, 1.0f);
            dl->ChannelsMerge();

            ImGui::SetCursorScreenPos(ImVec2(st.topLeft.x, p1.y + 8.0f * scale));
            ImGui::Dummy(ImVec2(0.0f, 0.0f));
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

            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 row1(p0.x + availW, p0.y + rowH);
            if (hov)
                dl->AddRectFilled(p0, row1, IM_COL32(216, 185, 121, 16), 3.0f * scale);

            // Switch pill on the right edge
            const ImVec2 s0(row1.x - swW - 4.0f * scale, p0.y + (rowH - swH) * 0.5f);
            const ImVec2 s1(s0.x + swW, s0.y + swH);
            const ImU32 trackCol = LerpU32(Tokens::kRecessedBg, ImVec4(0.16f, 0.34f, 0.24f, 0.98f), t);
            const ImU32 rimCol   = LerpU32(hov ? Tokens::kHairlineHi : Tokens::kHairline, Tokens::kGoldChamp, t);
            dl->AddRectFilled(s0, s1, trackCol, swH * 0.5f);
            dl->AddRect(s0, s1, rimCol, swH * 0.5f, 0, 1.0f);

            const float knobR = (swH - 4.0f * scale) * 0.5f;
            const float kx = s0.x + knobR + 2.0f * scale + t * (swW - knobR * 2.0f - 4.0f * scale);
            const float ky = (s0.y + s1.y) * 0.5f;
            dl->AddCircleFilled(ImVec2(kx, ky), knobR,
                                t > 0.5f ? ImGui::ColorConvertFloat4ToU32(Tokens::kGoldChamp)
                                         : ImGui::ColorConvertFloat4ToU32(Tokens::kMutedText), 20);

            const float textMaxX = s0.x - 10.0f * scale;
            dl->PushClipRect(p0, ImVec2(std::max(p0.x + 40.0f, textMaxX), row1.y), true);
            const float ty = hasDesc ? (p0.y + 1.0f * scale) : (p0.y + (rowH - lineH) * 0.5f);
            dl->AddText(ImVec2(p0.x + 2.0f * scale, ty),
                        (*value || hov) ? ImGui::ColorConvertFloat4ToU32(Tokens::kIvoryText)
                                        : IM_COL32(212, 206, 194, 225),
                        label);
            if (hasDesc)
            {
                dl->AddText(ImVec2(p0.x + 2.0f * scale, ty + lineH + 1.0f * scale),
                            ImGui::ColorConvertFloat4ToU32(Tokens::kMutedText), microDesc);
            }
            dl->PopClipRect();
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

            char valBuf[48];
            if (*v == 0 && zeroText && zeroText[0])
                snprintf(valBuf, sizeof valBuf, "%s", zeroText);
            else if constexpr (std::is_floating_point_v<T>)
                snprintf(valBuf, sizeof valBuf, unitFmt, static_cast<double>(*v));
            else
                snprintf(valBuf, sizeof valBuf, unitFmt, static_cast<int>(*v));

            const float trackW = std::clamp(availW * 0.34f, 100.0f * scale, 220.0f * scale);
            const float valColW = std::clamp(availW * 0.18f, 104.0f * scale, 160.0f * scale);
            const float trackX0 = p0.x + availW - valColW - trackW - 8.0f * scale;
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
                        ImGui::ColorConvertFloat4ToU32(Tokens::kHairline), 2.0f * scale);
            if (norm > 0.0f)
            {
                dl->AddRectFilled(ImVec2(trackX0, trackY), ImVec2(trackX0 + trackW * norm, trackY + trackH),
                                  ImGui::ColorConvertFloat4ToU32(Tokens::kGoldChamp), 2.0f * scale);
            }
            const float knobX = trackX0 + trackW * norm;
            const float knobY = trackY + trackH * 0.5f;
            const float knobR = (active || hov) ? 6.5f * scale : 5.2f * scale;
            dl->AddCircleFilled(ImVec2(knobX, knobY), knobR, ImGui::ColorConvertFloat4ToU32(Tokens::kGoldChamp), 16);
            dl->AddCircle(ImVec2(knobX, knobY), knobR, IM_COL32(14, 16, 20, 230), 16, 1.2f);

            const ImVec2 vsz = ImGui::CalcTextSize(valBuf);
            dl->AddText(ImVec2(p0.x + availW - vsz.x - 2.0f * scale, p0.y + (rowH - lineH) * 0.5f),
                        ImGui::ColorConvertFloat4ToU32((*v == 0 && zeroText) ? Tokens::kMutedText : Tokens::kGoldChamp),
                        valBuf);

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
            ImGui::PushStyleColor(ImGuiCol_FrameBg, Tokens::kRecessedBg);
            ImGui::PushStyleColor(ImGuiCol_Border, Tokens::kHairlineHi);
            ImGui::SetNextItemWidth(boxW);
            if (requestFocus) ImGui::SetKeyboardFocusHere();
            const bool edited = ImGui::InputTextWithHint(id, hint, buf, bufSize);
            const ImVec2 b0 = ImGui::GetItemRectMin();
            const ImVec2 b1 = ImGui::GetItemRectMax();
            ImGui::PopStyleColor(2);
            ImGui::PopStyleVar(2);

            DrawVectorMagnifier(ImGui::GetWindowDrawList(),
                                ImVec2(b0.x + 14.0f * scale, (b0.y + b1.y) * 0.5f),
                                5.5f * scale,
                                ImGui::ColorConvertFloat4ToU32(hasText ? Tokens::kGoldChamp : Tokens::kMutedText));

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
            const float t = Animate01(ImGui::GetID(label), active, 14.0f);
            const ImVec4 fill = active
                ? ImVec4(0.235f, 0.115f, 0.105f, 0.98f)
                : Tokens::kRecessedBg;
            const ImVec4 hov = active ? ImVec4(0.29f, 0.14f, 0.12f, 1.0f)
                                      : ImVec4(0.145f, 0.160f, 0.185f, 0.98f);
            const ImVec4 act = ImVec4(Tokens::kCrimsonBase.x, Tokens::kCrimsonBase.y, Tokens::kCrimsonBase.z, 0.92f);
            const ImVec4 accV4 = ImGui::ColorConvertU32ToFloat4(accentCol);
            const ImVec4 rim = active ? ImVec4(accV4.x, accV4.y, accV4.z, 0.96f) : Tokens::kHairlineHi;

            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(padX * scale, padY * scale));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3.0f * scale);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, active ? 1.25f : 1.0f);
            ImGui::PushStyleColor(ImGuiCol_Button, fill);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hov);
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, act);
            ImGui::PushStyleColor(ImGuiCol_Border, rim);
            ImGui::PushStyleColor(ImGuiCol_Text, active ? Tokens::kGoldChamp : Tokens::kIvoryText);
            const bool clicked = ImGui::Button(label);
            if (t > 0.05f)
            {
                const ImVec2 p0 = ImGui::GetItemRectMin();
                const ImVec2 p1 = ImGui::GetItemRectMax();
                ImGui::GetWindowDrawList()->AddRectFilled(
                    ImVec2(p0.x + 3.0f * scale, p1.y - 2.0f * scale),
                    ImVec2(p1.x - 3.0f * scale, p1.y),
                    IM_COL32(static_cast<int>(accV4.x * 255), static_cast<int>(accV4.y * 255), static_cast<int>(accV4.z * 255), static_cast<int>(210 * t)));
            }
            ImGui::PopStyleColor(5);
            ImGui::PopStyleVar(3);
            return clicked;
        }

        void DrawRarityAccentBar(ImDrawList* dl, ImVec2 p0, ImVec2 p1, int tier, float scale)
        {
            ImU32 col = IM_COL32(154, 150, 142, 160);
            if (tier >= 5)      col = IM_COL32(216, 185, 121, 240);
            else if (tier == 4) col = IM_COL32(182, 130, 224, 225);
            else if (tier == 3) col = IM_COL32(94, 164, 226, 220);
            else if (tier == 2) col = IM_COL32(94, 156, 118, 210);
            dl->AddRectFilled(p0, ImVec2(p0.x + 2.2f * scale, p1.y), col, 1.0f);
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
            dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.55f)), 3.0f * scale);
            dl->AddCircleFilled(ImVec2(p0.x + 9.0f * scale, (p0.y + p1.y) * 0.5f), 3.2f * scale,
                                ImGui::ColorConvertFloat4ToU32(accent), 12);
            dl->AddText(ImVec2(p0.x + 17.0f * scale, p0.y + 4.0f * scale),
                        ImGui::ColorConvertFloat4ToU32(accent), label);
        }

        void Keycap(const char* keyName, const char* actionText, float scale)
        {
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
            dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(Tokens::kHairlineHi), 3.0f * scale);
            dl->AddText(ImVec2(p0.x + 6.0f * scale, p0.y + 2.0f * scale),
                        ImGui::ColorConvertFloat4ToU32(Tokens::kGoldChamp), keyName);
            dl->AddText(ImVec2(p1.x + 6.0f * scale, p0.y + 2.0f * scale),
                        ImGui::ColorConvertFloat4ToU32(Tokens::kMutedText), actionText);
        }

        void DrawVectorMagnifier(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
        {
            dl->AddCircle(ImVec2(c.x - r * 0.18f, c.y - r * 0.18f), r * 0.65f, col, 16, 1.5f);
            dl->AddLine(ImVec2(c.x + r * 0.28f, c.y + r * 0.28f),
                        ImVec2(c.x + r * 0.85f, c.y + r * 0.85f), col, 1.8f);
        }

        void DrawVectorShield(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
        {
            const ImVec2 pts[5] = {
                ImVec2(c.x, c.y - r * 0.85f),
                ImVec2(c.x + r * 0.72f, c.y - r * 0.45f),
                ImVec2(c.x + r * 0.56f, c.y + r * 0.35f),
                ImVec2(c.x, c.y + r * 0.85f),
                ImVec2(c.x - r * 0.56f, c.y + r * 0.35f)
            };
            dl->AddPolyline(pts, 5, col, ImDrawFlags_Closed, 1.5f);
            dl->AddLine(ImVec2(c.x - r * 0.72f, c.y - r * 0.45f), ImVec2(c.x, c.y - r * 0.85f), col, 1.5f);
            dl->AddLine(ImVec2(c.x - r * 0.72f, c.y - r * 0.45f), ImVec2(c.x - r * 0.56f, c.y + r * 0.35f), col, 1.5f);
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

        void DrawVectorPin(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
        {
            dl->AddCircle(ImVec2(c.x, c.y - r * 0.25f), r * 0.45f, col, 16, 1.5f);
            dl->AddTriangleFilled(
                ImVec2(c.x - r * 0.36f, c.y - r * 0.05f),
                ImVec2(c.x + r * 0.36f, c.y - r * 0.05f),
                ImVec2(c.x, c.y + r * 0.85f), col);
        }

        void DrawVectorDatabase(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
        {
            dl->AddRect(ImVec2(c.x - r * 0.7f, c.y - r * 0.75f), ImVec2(c.x + r * 0.7f, c.y - r * 0.20f), col, 2.0f, 0, 1.4f);
            dl->AddRect(ImVec2(c.x - r * 0.7f, c.y - r * 0.05f), ImVec2(c.x + r * 0.7f, c.y + r * 0.45f), col, 2.0f, 0, 1.4f);
            dl->AddLine(ImVec2(c.x - r * 0.7f, c.y + r * 0.68f), ImVec2(c.x + r * 0.7f, c.y + r * 0.68f), col, 1.4f);
        }

        void DrawVectorAnvil(ImDrawList* dl, ImVec2 c, float r, ImU32 col)
        {
            dl->AddRectFilled(ImVec2(c.x - r * 0.75f, c.y - r * 0.40f), ImVec2(c.x + r * 0.75f, c.y - r * 0.05f), col, 1.5f);
            dl->AddRectFilled(ImVec2(c.x - r * 0.35f, c.y - r * 0.05f), ImVec2(c.x + r * 0.35f, c.y + r * 0.42f), col);
            dl->AddRectFilled(ImVec2(c.x - r * 0.60f, c.y + r * 0.42f), ImVec2(c.x + r * 0.60f, c.y + r * 0.68f), col, 1.5f);
        }
    }
}

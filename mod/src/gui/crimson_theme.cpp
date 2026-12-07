#include "crimson_theme.h"
#include "../hooks/dx12_hook.h"

#include <imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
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
        s.ScrollbarSize     = 6.0f * scale;
        s.GrabMinSize       = 10.0f * scale;
        s.DisabledAlpha     = 0.72f;

        ImVec4* c = s.Colors;
        c[ImGuiCol_Text]                 = Tokens::kIvoryText;
        c[ImGuiCol_TextDisabled]         = Tokens::kDisabledText;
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
        c[ImGuiCol_ScrollbarGrab]        = ImVec4(gold.x, gold.y, gold.z, 0.32f);
        c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(gold.x, gold.y, gold.z, 0.58f);
        c[ImGuiCol_ScrollbarGrabActive]  = ImVec4(gold.x, gold.y, gold.z, 0.84f);
        c[ImGuiCol_CheckMark]            = gold;
        c[ImGuiCol_SliderGrab]           = gold;
        c[ImGuiCol_SliderGrabActive]     = gold;
        c[ImGuiCol_Button]               = ImVec4(0.105f, 0.114f, 0.137f, 0.92f);
        c[ImGuiCol_ButtonHovered]        = ImVec4(gold.x, gold.y, gold.z, 0.22f);
        c[ImGuiCol_ButtonActive]         = ImVec4(gold.x, gold.y, gold.z, 0.36f);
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

        static std::string FitTextToWidth(ImFont* font, float size, const std::string& text, float maxWidth)
        {
            if (!font || text.empty() || maxWidth <= 0.0f || font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.c_str()).x <= maxWidth)
                return text;
            constexpr const char* ellipsis = "\xE2\x80\xA6";
            std::string fitted = text;
            while (!fitted.empty())
            {
                size_t cut = fitted.size() - 1;
                while (cut > 0 && (static_cast<unsigned char>(fitted[cut]) & 0xC0) == 0x80) --cut;
                fitted.resize(cut);
                const std::string candidate = fitted + ellipsis;
                if (font->CalcTextSizeA(size, FLT_MAX, 0.0f, candidate.c_str()).x <= maxWidth)
                    return candidate;
            }
            return font->CalcTextSizeA(size, FLT_MAX, 0.0f, ellipsis).x <= maxWidth ? ellipsis : std::string{};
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

            ImGui::SetCursorScreenPos(ImVec2(p0.x + pad, p0.y + pad));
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
                dl->AddLine(d0, ImVec2(d0.x + innerW, d0.y), IM_COL32(137, 145, 160, 44), 1.0f * scale);
                ImGui::Dummy(ImVec2(0.0f, 5.0f * scale));
            }
        }

        void SectionCardEnd(float scale, ImU32 accentCol)
        {
            ImGui::PopTextWrapPos();
            ImGui::PopItemWidth();
            ImGui::PopID();
            ImGui::EndGroup();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const CardState st = (s_cardDepth > 0) ? s_cardStack[--s_cardDepth] : CardState{ ImGui::GetItemRectMin(), ImGui::GetContentRegionAvail().x, 14.0f * scale, 0.0f, 0.0f };
            ImGuiWindow* win = ImGui::GetCurrentWindow();
            if (st.prevWorkMaxX > 0.0f) win->WorkRect.Max.x = st.prevWorkMaxX;
            if (st.prevContentMaxX > 0.0f) win->ContentRegionRect.Max.x = st.prevContentMaxX;

            const ImVec2 p1(st.topLeft.x + st.width, ImGui::GetItemRectMax().y + st.pad);

            dl->ChannelsSetCurrent(0);
            const ImU32 cardAccent = (accentCol != 0) ? accentCol : ImGui::ColorConvertFloat4ToU32(Tokens::kGoldDim);
            DrawTexturedSectionCard(dl, st.topLeft, p1, cardAccent, scale);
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
            const ImVec4 accent = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);

            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 row1(p0.x + availW, p0.y + rowH);
            if (hov)
                dl->AddRectFilled(p0, row1, ImGui::ColorConvertFloat4ToU32(ImVec4(accent.x, accent.y, accent.z, 0.065f)), 3.0f * scale);

            // Switch pill on the right edge
            const ImVec2 s0(row1.x - swW - 4.0f * scale, p0.y + (rowH - swH) * 0.5f);
            const ImVec2 s1(s0.x + swW, s0.y + swH);
            const ImU32 trackCol = LerpU32(Tokens::kRecessedBg, ImVec4(0.16f, 0.34f, 0.24f, 0.98f), t);
            const ImU32 rimCol   = LerpU32(hov ? Tokens::kHairlineHi : Tokens::kHairline, accent, t);
            dl->AddRectFilled(s0, s1, trackCol, swH * 0.5f);
            dl->AddRect(s0, s1, rimCol, swH * 0.5f, 0, 1.0f * scale);

            const float knobR = (swH - 4.0f * scale) * 0.5f;
            const float kx = s0.x + knobR + 2.0f * scale + t * (swW - knobR * 2.0f - 4.0f * scale);
            const float ky = (s0.y + s1.y) * 0.5f;
            dl->AddCircleFilled(ImVec2(kx, ky), knobR,
                                t > 0.5f ? ImGui::ColorConvertFloat4ToU32(accent)
                                         : ImGui::ColorConvertFloat4ToU32(Tokens::kMutedText), 20);

            const char* visibleEnd = std::strstr(label, "##");
            const std::string visLabel = visibleEnd ? std::string(label, visibleEnd) : std::string(label);
            const float textMaxX = s0.x - 10.0f * scale;
            const float textAvailW = std::max(24.0f * scale, textMaxX - (p0.x + 2.0f * scale));
            const std::string fittedLabel = visLabel.empty()
                ? std::string()
                : FitTextToWidth(ImGui::GetFont(), ImGui::GetFontSize(), visLabel, textAvailW);
            const bool truncated = !visLabel.empty() && fittedLabel != visLabel;

            dl->PushClipRect(p0, ImVec2(std::max(p0.x + 40.0f, textMaxX), row1.y), true);
            const float ty = hasDesc ? (p0.y + 1.0f * scale) : (p0.y + (rowH - lineH) * 0.5f);
            if (!fittedLabel.empty())
            {
                dl->AddText(ImVec2(p0.x + 2.0f * scale, ty),
                            (*value || hov) ? ImGui::ColorConvertFloat4ToU32(Tokens::kIvoryText)
                                            : IM_COL32(212, 206, 194, 225),
                            fittedLabel.c_str());
            }
            if (hasDesc)
            {
                dl->AddText(ImVec2(p0.x + 2.0f * scale, ty + lineH + 1.0f * scale),
                            ImGui::ColorConvertFloat4ToU32(Tokens::kDisabledText), microDesc);
            }
            dl->PopClipRect();
            if (hov && truncated)
                ImGui::SetTooltip("%s", visLabel.c_str());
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
                dl->AddRectFilled(ImVec2(trackX0, trackY), ImVec2(trackX0 + trackW * norm, trackY + trackH),
                                  ImGui::ColorConvertFloat4ToU32(accent), 2.0f * scale);
            }
            const float knobX = trackX0 + trackW * norm;
            const float knobY = trackY + trackH * 0.5f;
            const float knobR = (active || hov) ? 6.5f * scale : 5.2f * scale;
            dl->AddCircleFilled(ImVec2(knobX, knobY), knobR, ImGui::ColorConvertFloat4ToU32(accent), 16);
            dl->AddCircle(ImVec2(knobX, knobY), knobR, IM_COL32(14, 16, 20, 230), 16, 1.2f * scale);

            const float valMaxW = std::max(24.0f * scale, valColW - 4.0f * scale);
            const std::string fittedVal = FitTextToWidth(ImGui::GetFont(), ImGui::GetFontSize(), valBuf, valMaxW);
            const ImVec2 vsz = ImGui::CalcTextSize(fittedVal.c_str());
            const float valX = std::max(trackX1 + 8.0f * scale, p0.x + availW - vsz.x - 2.0f * scale);
            dl->PushClipRect(ImVec2(trackX1 + 6.0f * scale, p0.y), ImVec2(p0.x + availW, p0.y + rowH), true);
            dl->AddText(ImVec2(valX, p0.y + (rowH - lineH) * 0.5f),
                        ImGui::ColorConvertFloat4ToU32((*v == 0 && zeroText) ? Tokens::kDisabledText : accent),
                        fittedVal.c_str());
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
            ImGui::PushStyleColor(ImGuiCol_FrameBg, Tokens::kRecessedBg);
            ImGui::PushStyleColor(ImGuiCol_Border, Tokens::kHairlineHi);
            ImGui::SetNextItemWidth(boxW);
            if (requestFocus) ImGui::SetKeyboardFocusHere();
            const bool edited = ImGui::InputTextWithHint(id, hint, buf, bufSize);
            const ImVec2 b0 = ImGui::GetItemRectMin();
            const ImVec2 b1 = ImGui::GetItemRectMax();
            ImGui::PopStyleColor(2);
            ImGui::PopStyleVar(2);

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
            const ImVec4 rim = ImVec4(accent.x, accent.y, accent.z, active ? 0.86f : 0.44f);

            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(padX * scale, padY * scale));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.0f * scale);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, active ? (1.0f * scale) : 0.0f);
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

        void DrawImage9Slice(ImDrawList* dl, ImTextureID tex, ImVec2 p0, ImVec2 p1,
                             ImVec2 texSize, float cornerPx, ImU32 tintCol, float dstCornerPx)
        {
            if (!dl || !tex || texSize.x <= 0.0f || texSize.y <= 0.0f) return;
            const float w = p1.x - p0.x;
            const float h = p1.y - p0.y;
            if (w <= 1.0f || h <= 1.0f) return;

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

        void DrawTexturedRarityCardShatteredGlass(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float scale)
        {
            if (!dl) return;
            const float w = p1.x - p0.x;
            const float h = p1.y - p0.y;
            if (w <= 1.0f || h <= 1.0f) return;

            dl->AddRectFilled(p0, p1, IM_COL32(22, 26, 34, 72), 3.5f * scale);
            if (const ImTextureID glassTex = ml::hooks::GetCardShatteredGlassTex())
            {
                ImVec2 uv0, uv1;
                ComputeCoverUV(w, h, 512.0f, 640.0f, &uv0, &uv1);
                dl->AddImage(glassTex, p0, p1, uv0, uv1, IM_COL32(235, 242, 250, 155));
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

            const ImTextureID bgTex = ml::hooks::GetCardObsidianBgTex();
            const ImU32 bgTint = owned ? IM_COL32(138, 144, 154, 205) : IM_COL32(255, 255, 255, 250);
            if (bgTex)
            {
                ImVec2 uv0, uv1;
                ComputeCoverUV(w, h, 512.0f, 640.0f, &uv0, &uv1);
                dl->AddImage(bgTex, p0, p1, uv0, uv1, bgTint);
            }
            else
            {
                dl->AddRectFilled(p0, p1, owned ? IM_COL32(11, 13, 17, 210) : IM_COL32(14, 16, 21, 248), 4.0f * scale);
            }

            if (sigilType >= 0)
            {
                // Center the category sigil in the card body (between top and bottom)
                float cx = (p0.x + p1.x) * 0.5f;
                float cy = (p0.y + p1.y) * 0.5f;
                float sigilSz = 0.0f;
                if (w >= h * 1.35f)
                {
                    // Wide Hero Card: anchor sigil behind the left thumbnail slot
                    cx = p0.x + h * 0.5f;
                    cy = p0.y + h * 0.5f;
                    sigilSz = std::min(h * 0.88f, w * 0.45f);
                }
                else
                {
                    sigilSz = std::min(w * 0.88f, h * 0.88f);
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
                const ImU32 sigilTint = IM_COL32(sr, sg, sb, owned ? 26 : 42);
                ImTextureID sigilTex = ml::hooks::GetSigilWeaponTex();
                if (sigilType == 2 && ml::hooks::GetSigilArmorTex())
                    sigilTex = ml::hooks::GetSigilArmorTex();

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

            dl->AddRectFilled(p0, p1, IM_COL32(16, 18, 23, 244), 3.0f * scale);
            if (const ImTextureID bgTex = ml::hooks::GetCardObsidianBgTex())
            {
                ImVec2 uv0, uv1;
                ComputeCoverUV(w, h, 512.0f, 640.0f, &uv0, &uv1);
                dl->AddImage(bgTex, p0, p1, uv0, uv1, IM_COL32(236, 238, 245, 208));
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

        void DrawWideBannerFrame(ImDrawList* dl, ImVec2 p0, ImVec2 p1, ImU32 tintCol, float scale)
        {
            if (!dl) return;
            const float w = p1.x - p0.x;
            const float h = p1.y - p0.y;
            if (w <= 1.0f || h <= 1.0f) return;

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

        static ImU32 LerpCol32(ImU32 a, ImU32 b, float t)
        {
            const float u = std::clamp(t, 0.0f, 1.0f);
            const int ar = static_cast<int>((a >> IM_COL32_R_SHIFT) & 0xFFu);
            const int ag = static_cast<int>((a >> IM_COL32_G_SHIFT) & 0xFFu);
            const int ab = static_cast<int>((a >> IM_COL32_B_SHIFT) & 0xFFu);
            const int aa = static_cast<int>((a >> IM_COL32_A_SHIFT) & 0xFFu);
            const int br = static_cast<int>((b >> IM_COL32_R_SHIFT) & 0xFFu);
            const int bg = static_cast<int>((b >> IM_COL32_G_SHIFT) & 0xFFu);
            const int bb = static_cast<int>((b >> IM_COL32_B_SHIFT) & 0xFFu);
            const int ba = static_cast<int>((b >> IM_COL32_A_SHIFT) & 0xFFu);
            return IM_COL32(
                static_cast<int>(ar + (br - ar) * u + 0.5f),
                static_cast<int>(ag + (bg - ag) * u + 0.5f),
                static_cast<int>(ab + (bb - ab) * u + 0.5f),
                static_cast<int>(aa + (ba - aa) * u + 0.5f));
        }

        static ImU32 LiftCol32(ImU32 col, int delta)
        {
            const int r = std::clamp(static_cast<int>((col >> IM_COL32_R_SHIFT) & 0xFFu) + delta, 0, 255);
            const int g = std::clamp(static_cast<int>((col >> IM_COL32_G_SHIFT) & 0xFFu) + delta, 0, 255);
            const int b = std::clamp(static_cast<int>((col >> IM_COL32_B_SHIFT) & 0xFFu) + delta, 0, 255);
            const int a = static_cast<int>((col >> IM_COL32_A_SHIFT) & 0xFFu);
            return IM_COL32(r, g, b, a);
        }

        bool OrnateButton(const char* label, ImVec2 size, ImU32 fillTopCol, ImU32 fillBotCol,
                          ImU32 borderCol, float scale)
        {
            const char* labelEnd = ImGui::FindRenderedTextEnd(label);
            ImFont* font = ImGui::GetFont();
            const float fontSize = ImGui::GetFontSize();
            const ImVec2 labelSz = (label != labelEnd)
                ? font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, label, labelEnd)
                : ImVec2(0.0f, fontSize);
            const ImGuiStyle& style = ImGui::GetStyle();
            const ImVec2 btnSize = ImGui::CalcItemSize(
                size,
                labelSz.x + style.FramePadding.x * 2.0f,
                labelSz.y + style.FramePadding.y * 2.0f);

            const bool pressed = ImGui::InvisibleButton(label, btnSize);
            const bool hov = ImGui::IsItemHovered();
            const bool held = ImGui::IsItemActive();
            const ImVec2 p0 = ImGui::GetItemRectMin();
            const ImVec2 p1 = ImGui::GetItemRectMax();
            const float w = p1.x - p0.x;
            const float h = p1.y - p0.y;
            if (w <= 1.0f || h <= 1.0f) return pressed;

            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float ch = std::min({ h * 0.32f, w * 0.14f, 5.5f * scale });
            const ImVec2 outPts[8] = {
                ImVec2(p0.x + ch, p0.y),
                ImVec2(p1.x - ch, p0.y),
                ImVec2(p1.x,      p0.y + ch),
                ImVec2(p1.x,      p1.y - ch),
                ImVec2(p1.x - ch, p1.y),
                ImVec2(p0.x + ch, p1.y),
                ImVec2(p0.x,      p1.y - ch),
                ImVec2(p0.x,      p0.y + ch)
            };

            const int topDelta = held ? -14 : (hov ? 18 : 0);
            const int botDelta = held ? -10 : (hov ? 10 : 0);
            const ImU32 topC = LiftCol32(fillTopCol, topDelta);
            const ImU32 botC = LiftCol32(fillBotCol, botDelta);
            const float chFrac = std::clamp(ch / h, 0.0f, 0.49f);
            const ImU32 midTopC = LerpCol32(topC, botC, chFrac);
            const ImU32 midBotC = LerpCol32(topC, botC, 1.0f - chFrac);
            const ImU32 vtxCols[8] = { topC, topC, midTopC, midBotC, botC, botC, midBotC, midTopC };

            const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
            {
                dl->PrimReserve(18, 8);
                const ImDrawIdx base = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
                static constexpr ImDrawIdx kIdx[18] = { 0,1,2, 0,2,7, 7,2,3, 7,3,6, 6,3,4, 6,4,5 };
                for (ImDrawIdx idx : kIdx) dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + idx));
                for (int i = 0; i < 8; ++i) dl->PrimWriteVtx(outPts[i], uv, vtxCols[i]);
            }

            // Soft top specular sheen (accentuated on hover)
            if (!held)
            {
                const float cy = p0.y + std::max(ch + 1.0f, h * 0.48f);
                const ImVec2 specPts[6] = {
                    ImVec2(p0.x + ch, p0.y),
                    ImVec2(p1.x - ch, p0.y),
                    ImVec2(p1.x,      p0.y + ch),
                    ImVec2(p1.x,      cy),
                    ImVec2(p0.x,      cy),
                    ImVec2(p0.x,      p0.y + ch)
                };
                const ImU32 sTop = IM_COL32(255, 244, 214, hov ? 54 : 16);
                const ImU32 sMid = IM_COL32(255, 244, 214, hov ? 26 : 7);
                const ImU32 sBot = IM_COL32(255, 244, 214, 0);
                const ImU32 sCols[6] = { sTop, sTop, sMid, sBot, sBot, sMid };
                dl->PrimReserve(12, 6);
                const ImDrawIdx base = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
                static constexpr ImDrawIdx kSpecIdx[12] = { 0,1,2, 0,2,5, 5,2,3, 5,3,4 };
                for (ImDrawIdx idx : kSpecIdx) dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + idx));
                for (int i = 0; i < 6; ++i) dl->PrimWriteVtx(specPts[i], uv, sCols[i]);

                if (hov)
                {
                    dl->AddLine(ImVec2(p0.x + ch + 2.0f * scale, p0.y + 2.2f * scale),
                                ImVec2(p1.x - ch - 2.0f * scale, p0.y + 2.2f * scale),
                                IM_COL32(255, 245, 216, 86), std::max(0.8f, 1.0f * scale));
                }
            }

            // Double thin metallic border: outer metallic rim + subtle inner gold hairline
            const ImU32 outerRim = hov ? LiftCol32(borderCol, 28) : borderCol;
            dl->AddPolyline(outPts, 8, outerRim, ImDrawFlags_Closed, std::max(1.0f, 1.15f * scale));

            const float ins = std::min(std::max(1.8f, 2.2f * scale), std::min(w, h) * 0.22f);
            const float chIn = std::max(0.5f, ch - ins * 0.55f);
            const ImVec2 inPts[8] = {
                ImVec2(p0.x + ins + chIn, p0.y + ins),
                ImVec2(p1.x - ins - chIn, p0.y + ins),
                ImVec2(p1.x - ins,        p0.y + ins + chIn),
                ImVec2(p1.x - ins,        p1.y - ins - chIn),
                ImVec2(p1.x - ins - chIn, p1.y - ins),
                ImVec2(p0.x + ins + chIn, p1.y - ins),
                ImVec2(p0.x + ins,        p1.y - ins - chIn),
                ImVec2(p0.x + ins,        p0.y + ins + chIn)
            };
            const ImU32 innerGold = IM_COL32(216, 185, 121, hov ? 148 : 92);
            dl->AddPolyline(inPts, 8, innerGold, ImDrawFlags_Closed, std::max(0.75f, 0.85f * scale));

            if (label != labelEnd)
            {
                const std::string visRaw(label, labelEnd);
                const float maxTextW = std::max(8.0f, w - 12.0f * scale);
                const std::string fitted = FitTextToWidth(font, fontSize, visRaw, maxTextW);
                const ImVec2 tsz = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, fitted.c_str());
                const ImVec2 tp(p0.x + (w - tsz.x) * 0.5f,
                                p0.y + (h - tsz.y) * 0.5f + (held ? 0.5f * scale : 0.0f));
                dl->AddText(font, fontSize, ImVec2(tp.x + 1.0f * scale, tp.y + 1.0f * scale),
                            IM_COL32(8, 8, 10, 175), fitted.c_str());
                dl->AddText(font, fontSize, tp, ImGui::ColorConvertFloat4ToU32(Tokens::kIvoryText), fitted.c_str());
                if (hov && fitted != visRaw)
                    ImGui::SetTooltip("%s", visRaw.c_str());
            }

            return pressed;
        }

        bool OrnateCrimsonButton(const char* label, ImVec2 size, float scale)
        {
            const ImTextureID btnTex = ml::hooks::GetBtnCrimsonOrnateTex();
            if (!btnTex)
            {
                return OrnateButton(label, size,
                                    IM_COL32(138, 36, 40, 250),
                                    IM_COL32(64, 15, 18, 252),
                                    IM_COL32(194, 160, 102, 232),
                                    scale);
            }

            const char* labelEnd = ImGui::FindRenderedTextEnd(label);
            ImFont* font = ImGui::GetFont();
            const float fontSize = ImGui::GetFontSize();
            const ImVec2 labelSz = (label != labelEnd)
                ? font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, label, labelEnd)
                : ImVec2(0.0f, fontSize);
            const ImGuiStyle& style = ImGui::GetStyle();
            const ImVec2 btnSize = ImGui::CalcItemSize(
                size,
                labelSz.x + style.FramePadding.x * 2.0f + 24.0f * scale,
                labelSz.y + style.FramePadding.y * 2.0f);

            const bool pressed = ImGui::InvisibleButton(label, btnSize);
            const bool hov  = ImGui::IsItemHovered();
            const bool held = ImGui::IsItemActive();
            const ImVec2 p0 = ImGui::GetItemRectMin();
            const ImVec2 p1 = ImGui::GetItemRectMax();
            const float w = p1.x - p0.x;
            const float h = p1.y - p0.y;
            if (w <= 1.0f || h <= 1.0f) return pressed;

            ImDrawList* dl = ImGui::GetWindowDrawList();

            // 3-part horizontal slice of btn_crimson_ornate.png (320x96, 48px fixed ends -> u=0.15 / 0.85)
            constexpr float kU = 48.0f / 320.0f;
            const float capW = std::min(24.0f * scale, w * 0.45f);
            const ImU32 texTint = held ? IM_COL32(215, 205, 202, 255)
                                       : (hov ? IM_COL32(255, 246, 224, 255) : IM_COL32(255, 255, 255, 255));

            const float xs[4] = { p0.x, p0.x + capW, p1.x - capW, p1.x };
            const float us[4] = { 0.0f, kU, 1.0f - kU, 1.0f };
            for (int i = 0; i < 3; ++i)
            {
                if (xs[i + 1] <= xs[i]) continue;
                dl->AddImage(btnTex,
                             ImVec2(xs[i], p0.y), ImVec2(xs[i + 1], p1.y),
                             ImVec2(us[i], 0.0f), ImVec2(us[i + 1], 1.0f),
                             texTint);
            }

            // Subtle additional golden hover glow inside the hexagonal silhouette
            if (hov && !held)
            {
                const float insetX = capW * 0.86f;
                const float cy = (p0.y + p1.y) * 0.5f;
                const float topY = p0.y + h * 0.14f;
                const ImVec2 glowPts[6] = {
                    ImVec2(p0.x + capW * 0.25f, cy),
                    ImVec2(p0.x + insetX,       topY),
                    ImVec2(p1.x - insetX,       topY),
                    ImVec2(p1.x - capW * 0.25f, cy),
                    ImVec2(p1.x - insetX,       p1.y - h * 0.14f),
                    ImVec2(p0.x + insetX,       p1.y - h * 0.14f)
                };
                const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
                const ImU32 gTop = IM_COL32(236, 202, 128, 36);
                const ImU32 gMid = IM_COL32(220, 184, 110, 18);
                const ImU32 gBot = IM_COL32(214, 180, 108, 4);
                const ImU32 gCols[6] = { gMid, gTop, gTop, gMid, gBot, gBot };
                dl->PrimReserve(12, 6);
                const ImDrawIdx base = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
                static constexpr ImDrawIdx kGlowIdx[12] = { 0,1,2, 0,2,3, 0,3,4, 0,4,5 };
                for (ImDrawIdx idx : kGlowIdx) dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + idx));
                for (int i = 0; i < 6; ++i) dl->PrimWriteVtx(glowPts[i], uv, gCols[i]);

                dl->AddLine(ImVec2(p0.x + insetX, topY), ImVec2(p1.x - insetX, topY),
                            IM_COL32(246, 218, 146, 92), std::max(0.8f, 1.0f * scale));
            }

            if (label != labelEnd)
            {
                const std::string visRaw(label, labelEnd);
                const float maxTextW = std::max(8.0f, w - capW * 1.4f);
                const std::string fitted = FitTextToWidth(font, fontSize, visRaw, maxTextW);
                const ImVec2 tsz = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, fitted.c_str());
                const ImVec2 tp(p0.x + (w - tsz.x) * 0.5f,
                                p0.y + (h - tsz.y) * 0.5f + (held ? 0.5f * scale : 0.0f));
                dl->AddText(font, fontSize, ImVec2(tp.x + 1.0f * scale, tp.y + 1.0f * scale),
                            IM_COL32(8, 6, 8, 195), fitted.c_str());
                dl->AddText(font, fontSize, tp, IM_COL32(244, 239, 230, 255), fitted.c_str());
                if (hov && fitted != visRaw)
                    ImGui::SetTooltip("%s", visRaw.c_str());
            }

            return pressed;
        }

        bool OrnateObsidianButton(const char* label, ImVec2 size, float scale)
        {
            return OrnateButton(label, size,
                                IM_COL32(34, 38, 46, 248),
                                IM_COL32(14, 16, 21, 252),
                                IM_COL32(182, 154, 104, 218),
                                scale);
        }

        bool DrawTopBarButton(const char* label, ImVec2 size, float scale,
                              bool isAutoLootActive, bool dangerHover, bool isSquareBox)
        {
            const char* labelEnd = ImGui::FindRenderedTextEnd(label);
            ImFont* font = ImGui::GetFont();
            const float fontSize = ImGui::GetFontSize();
            const ImVec2 labelSz = (label != labelEnd)
                ? font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, label, labelEnd)
                : ImVec2(0.0f, fontSize);

            const float gemR = 8.5f * scale;
            const float gemGap = 7.0f * scale;
            const float extraGemW = (!isSquareBox && isAutoLootActive) ? (gemR * 2.0f + gemGap) : 0.0f;
            const ImVec2 btnSize = ImGui::CalcItemSize(
                size,
                isSquareBox ? std::max(labelSz.x + 14.0f * scale, labelSz.y + 14.0f * scale)
                            : (labelSz.x + extraGemW + 44.0f * scale),
                labelSz.y + 14.0f * scale);

            const bool pressed = ImGui::InvisibleButton(label, btnSize);
            const bool hov  = ImGui::IsItemHovered();
            const bool held = ImGui::IsItemActive();
            const ImVec2 p0 = ImGui::GetItemRectMin();
            const ImVec2 p1 = ImGui::GetItemRectMax();
            const float w = p1.x - p0.x;
            const float h = p1.y - p0.y;
            if (w <= 1.0f || h <= 1.0f) return pressed;

            ImDrawList* dl = ImGui::GetWindowDrawList();

            if (isSquareBox)
            {
                // Clean chamfered obsidian square plate with double aged-gold border (no corner clutter)
                const float ch = std::min({ h * 0.18f, w * 0.18f, 4.0f * scale });
                const ImVec2 outPts[8] = {
                    ImVec2(p0.x + ch, p0.y),
                    ImVec2(p1.x - ch, p0.y),
                    ImVec2(p1.x,      p0.y + ch),
                    ImVec2(p1.x,      p1.y - ch),
                    ImVec2(p1.x - ch, p1.y),
                    ImVec2(p0.x + ch, p1.y),
                    ImVec2(p0.x,      p1.y - ch),
                    ImVec2(p0.x,      p0.y + ch)
                };

                const int dTop = held ? -8 : (hov ? 12 : 0);
                const int dBot = held ? -5 : (hov ? 7 : 0);
                const ImU32 topC = (dangerHover && hov)
                    ? IM_COL32(76, 22, 26, 248)
                    : LiftCol32(IM_COL32(31, 36, 46, 248), dTop);
                const ImU32 botC = (dangerHover && hov)
                    ? IM_COL32(38, 12, 14, 252)
                    : LiftCol32(IM_COL32(13, 16, 21, 252), dBot);
                const float chFrac = std::clamp(ch / h, 0.0f, 0.49f);
                const ImU32 midTopC = LerpCol32(topC, botC, chFrac);
                const ImU32 midBotC = LerpCol32(topC, botC, 1.0f - chFrac);
                const ImU32 vtxCols[8] = { topC, topC, midTopC, midBotC, botC, botC, midBotC, midTopC };

                const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
                dl->PrimReserve(18, 8);
                const ImDrawIdx base = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
                static constexpr ImDrawIdx kIdx[18] = { 0,1,2, 0,2,7, 7,2,3, 7,3,6, 6,3,4, 6,4,5 };
                for (ImDrawIdx idx : kIdx) dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + idx));
                for (int i = 0; i < 8; ++i) dl->PrimWriteVtx(outPts[i], uv, vtxCols[i]);

                const ImU32 outerGold = (dangerHover && hov)
                    ? IM_COL32(216, 94, 92, 245)
                    : (hov ? IM_COL32(232, 201, 128, 252) : IM_COL32(184, 150, 90, 245));
                dl->AddPolyline(outPts, 8, outerGold, ImDrawFlags_Closed, std::max(1.0f, 1.25f * scale));

                const float ins = std::min(std::max(2.0f, 2.4f * scale), std::min(w, h) * 0.22f);
                const float chIn = std::max(0.5f, ch - ins * 0.55f);
                const ImVec2 inPts[8] = {
                    ImVec2(p0.x + ins + chIn, p0.y + ins),
                    ImVec2(p1.x - ins - chIn, p0.y + ins),
                    ImVec2(p1.x - ins,        p0.y + ins + chIn),
                    ImVec2(p1.x - ins,        p1.y - ins - chIn),
                    ImVec2(p1.x - ins - chIn, p1.y - ins),
                    ImVec2(p0.x + ins + chIn, p1.y - ins),
                    ImVec2(p0.x + ins,        p1.y - ins - chIn),
                    ImVec2(p0.x + ins,        p0.y + ins + chIn)
                };
                const ImU32 innerGold = (dangerHover && hov)
                    ? IM_COL32(176, 64, 66, 215)
                    : IM_COL32(110, 86, 41, hov ? 230 : 195);
                dl->AddPolyline(inPts, 8, innerGold, ImDrawFlags_Closed, std::max(0.75f, 0.9f * scale));

                if (label != labelEnd)
                {
                    const std::string visRaw(label, labelEnd);
                    const ImVec2 tsz = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, visRaw.c_str());
                    const float yOff = held ? 0.5f * scale : 0.0f;
                    const ImVec2 tp(p0.x + (w - tsz.x) * 0.5f, p0.y + (h - tsz.y) * 0.5f + yOff);
                    const ImU32 textCol = (dangerHover && hov)
                        ? IM_COL32(248, 216, 212, 255)
                        : ImGui::ColorConvertFloat4ToU32(Tokens::kIvoryText);
                    dl->AddText(font, fontSize, ImVec2(tp.x + 1.0f * scale, tp.y + 1.0f * scale),
                                IM_COL32(6, 7, 10, 195), visRaw.c_str());
                    dl->AddText(font, fontSize, tp, textCol, visRaw.c_str());
                }
                return pressed;
            }

            // Hexagonal pointed obsidian button (3-slice horizontal, 48px source ends -> 22px * scale)
            const ImTextureID btnTex = ml::hooks::GetBtnObsidianHexTex();
            const float capW = std::min(22.0f * scale, w * 0.45f);
            if (btnTex)
            {
                constexpr float kU = 48.0f / 320.0f;
                const ImU32 texTint = held
                    ? IM_COL32(212, 204, 194, 255)
                    : (hov
                        ? (dangerHover ? IM_COL32(255, 216, 210, 255) : IM_COL32(255, 246, 224, 255))
                        : IM_COL32(255, 255, 255, 255));
                const float xs[4] = { p0.x, p0.x + capW, p1.x - capW, p1.x };
                const float us[4] = { 0.0f, kU, 1.0f - kU, 1.0f };
                for (int i = 0; i < 3; ++i)
                {
                    if (xs[i + 1] <= xs[i]) continue;
                    dl->AddImage(btnTex,
                                 ImVec2(xs[i], p0.y), ImVec2(xs[i + 1], p1.y),
                                 ImVec2(us[i], 0.0f), ImVec2(us[i + 1], 1.0f),
                                 texTint);
                }
            }
            else
            {
                const float cyFb = (p0.y + p1.y) * 0.5f;
                const ImVec2 fbPts[6] = {
                    ImVec2(p0.x, cyFb), ImVec2(p0.x + capW, p0.y), ImVec2(p1.x - capW, p0.y),
                    ImVec2(p1.x, cyFb), ImVec2(p1.x - capW, p1.y), ImVec2(p0.x + capW, p1.y)
                };
                dl->AddConvexPolyFilled(fbPts, 6, IM_COL32(20, 24, 32, 246));
                dl->AddPolyline(fbPts, 6, IM_COL32(184, 150, 90, 250), ImDrawFlags_Closed, 1.4f * scale);
            }

            // Hexagonal interior tint (dark emerald when Auto-Loot is active, or subtle hover sheen)
            {
                const float tipIn = capW * (17.5f / 48.0f);
                const float topY = p0.y + h * (16.8f / 96.0f);
                const float botY = p1.y - h * (16.8f / 96.0f);
                const float cyHex = (p0.y + p1.y) * 0.5f;
                const ImVec2 hexPts[6] = {
                    ImVec2(p0.x + tipIn, cyHex),
                    ImVec2(p0.x + capW,  topY),
                    ImVec2(p1.x - capW,  topY),
                    ImVec2(p1.x - tipIn, cyHex),
                    ImVec2(p1.x - capW,  botY),
                    ImVec2(p0.x + capW,  botY)
                };
                if (isAutoLootActive)
                {
                    dl->AddConvexPolyFilled(hexPts, 6, IM_COL32(18, 52, 32, hov ? 175 : 140));
                    dl->AddPolyline(hexPts, 6, IM_COL32(52, 214, 117, hov ? 120 : 68),
                                    ImDrawFlags_Closed, std::max(0.8f, 1.0f * scale));
                }
                else if (dangerHover && hov)
                {
                    dl->AddConvexPolyFilled(hexPts, 6, IM_COL32(142, 28, 34, held ? 115 : 88));
                    dl->AddPolyline(hexPts, 6, IM_COL32(212, 72, 76, 170),
                                    ImDrawFlags_Closed, std::max(0.8f, 1.0f * scale));
                }
                else if (hov && !held)
                {
                    dl->AddConvexPolyFilled(hexPts, 6, IM_COL32(232, 201, 128, 22));
                    dl->AddPolyline(hexPts, 6, IM_COL32(232, 201, 128, 92),
                                    ImDrawFlags_Closed, std::max(0.8f, 1.0f * scale));
                }
            }

            const float yOff = held ? 0.5f * scale : 0.0f;
            if (label != labelEnd)
            {
                const std::string visRaw(label, labelEnd);
                const float maxTextW = std::max(8.0f, w - capW * 1.45f - extraGemW);
                const std::string fitted = FitTextToWidth(font, fontSize, visRaw, maxTextW);
                const ImVec2 tsz = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, fitted.c_str());

                const float groupW = tsz.x + extraGemW;
                const float startX = p0.x + std::max(capW * 0.72f, (w - groupW) * 0.5f);
                const float cy = (p0.y + p1.y) * 0.5f + yOff;

                if (isAutoLootActive)
                {
                    const ImVec2 gc(startX + gemR, cy);
                    // Subtle emerald aura behind gem
                    dl->AddCircleFilled(gc, gemR * 1.48f, IM_COL32(52, 214, 117, 40), 24);
                    // Soft dark drop shadow
                    dl->AddCircleFilled(ImVec2(gc.x, gc.y + 1.0f * scale), gemR + 1.3f * scale, IM_COL32(4, 6, 8, 195), 24);
                    // Outer dark bronze contour (#4A381B) + aged gold ring (#B8965A / #E8C980)
                    dl->AddCircleFilled(gc, gemR + 0.6f * scale, IM_COL32(74, 56, 27, 255), 24);
                    dl->AddCircleFilled(gc, gemR, IM_COL32(184, 150, 90, 255), 24);
                    dl->AddCircle(gc, gemR - 0.65f * scale, IM_COL32(232, 201, 128, 225), 24, std::max(0.8f, 1.0f * scale));
                    // Recessed dark rim + 3D emerald core (#126E38 edge -> #34D675 center)
                    dl->AddCircleFilled(gc, gemR * 0.78f, IM_COL32(10, 28, 18, 255), 24);
                    dl->AddCircleFilled(gc, gemR * 0.72f, IM_COL32(18, 110, 56, 255), 24);
                    dl->AddCircleFilled(ImVec2(gc.x - gemR * 0.08f, gc.y - gemR * 0.08f),
                                        gemR * 0.56f, IM_COL32(36, 166, 90, 255), 20);
                    dl->AddCircleFilled(ImVec2(gc.x - gemR * 0.14f, gc.y - gemR * 0.14f),
                                        gemR * 0.38f, IM_COL32(52, 214, 117, 255), 16);
                    dl->AddCircleFilled(ImVec2(gc.x - gemR * 0.28f, gc.y - gemR * 0.28f),
                                        std::max(1.1f, gemR * 0.17f), IM_COL32(220, 255, 235, 240), 12);
                }

                const ImVec2 tp(startX + extraGemW, p0.y + (h - tsz.y) * 0.5f + yOff);
                const ImU32 textCol = isAutoLootActive
                    ? IM_COL32(229, 200, 134, 255) // #E5C886
                    : ((dangerHover && hov) ? IM_COL32(248, 216, 212, 255)
                                            : ImGui::ColorConvertFloat4ToU32(Tokens::kIvoryText));
                dl->AddText(font, fontSize, ImVec2(tp.x + 1.0f * scale, tp.y + 1.0f * scale),
                            IM_COL32(6, 7, 10, 195), fitted.c_str());
                dl->AddText(font, fontSize, tp, textCol, fitted.c_str());

                if (hov && fitted != visRaw)
                    ImGui::SetTooltip("%s", visRaw.c_str());
            }

            return pressed;
        }

        bool DrawTopRectButton(const char* id, const char* label, ImVec2 size, float scale,
                               bool isEmeraldActive, bool isRubyInactive)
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
                const ImTextureID orbTex = isEmeraldActive
                    ? ml::hooks::GetBtnEmeraldRectTex()
                    : ml::hooks::GetBtnRubyRectTex();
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
                    dl->AddRect(ImVec2(p0.x + 2.0f * scale, p0.y + 2.0f * scale),
                                ImVec2(p1.x - 2.0f * scale, p1.y - 2.0f * scale),
                                IM_COL32(223, 194, 130, 72), 0.0f, 0, std::max(0.8f, 1.0f * scale));
                }

                if (label && label != labelEnd)
                {
                    const std::string visRaw(label, labelEnd);
                    const float offsetX = h * 1.12f;
                    const float maxTextW = std::max(8.0f, w - offsetX - 8.0f * scale);
                    const std::string fitted = FitTextToWidth(font, fontSize, visRaw, maxTextW);
                    const ImVec2 tsz = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, fitted.c_str());
                    const ImVec2 tp(p0.x + offsetX, p0.y + (h - tsz.y) * 0.5f + yOff);
                    dl->AddText(font, fontSize, ImVec2(tp.x + 1.0f * scale, tp.y + 1.0f * scale),
                                IM_COL32(6, 7, 10, 200), fitted.c_str());
                    const ImU32 labelCol = isEmeraldActive
                        ? IM_COL32(223, 194, 130, 255)   // #DFC282
                        : IM_COL32(234, 227, 210, 255);  // #EAE3D2
                    dl->AddText(font, fontSize, tp, labelCol, fitted.c_str());
                    if (hov && fitted != visRaw)
                        ImGui::SetTooltip("%s", visRaw.c_str());
                }
            }
            else
            {
                const ImTextureID obTex = ml::hooks::GetBtnObsidianRectTex();
                if (obTex)
                {
                    const ImVec2 texSz = ml::hooks::GetBtnObsidianRectSize();
                    DrawImage9Slice(dl, obTex, p0, p1, texSz, texSz.y * 0.36f, texTint, 12.0f * scale);
                }
                else
                {
                    dl->AddRectFilled(p0, p1, IM_COL32(18, 21, 28, 248), 2.0f * scale);
                    dl->AddRect(p0, p1, IM_COL32(200, 168, 107, 235), 2.0f * scale, 0, 1.5f * scale);
                }

                if (hov && !held)
                {
                    dl->AddRectFilled(ImVec2(p0.x + 3.0f * scale, p0.y + 3.0f * scale),
                                      ImVec2(p1.x - 3.0f * scale, p1.y - 3.0f * scale),
                                      IM_COL32(223, 194, 130, 18));
                    dl->AddRect(ImVec2(p0.x + 2.0f * scale, p0.y + 2.0f * scale),
                                ImVec2(p1.x - 2.0f * scale, p1.y - 2.0f * scale),
                                IM_COL32(223, 194, 130, 78), 0.0f, 0, std::max(0.8f, 1.0f * scale));
                }

                if (label && label != labelEnd)
                {
                    const std::string visRaw(label, labelEnd);
                    const float maxTextW = std::max(8.0f, w - 18.0f * scale);
                    const std::string fitted = FitTextToWidth(font, fontSize, visRaw, maxTextW);
                    const ImVec2 tsz = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, fitted.c_str());
                    const ImVec2 tp(p0.x + (w - tsz.x) * 0.5f, p0.y + (h - tsz.y) * 0.5f + yOff);
                    dl->AddText(font, fontSize, ImVec2(tp.x + 1.0f * scale, tp.y + 1.0f * scale),
                                IM_COL32(6, 7, 10, 195), fitted.c_str());
                    dl->AddText(font, fontSize, tp, IM_COL32(234, 227, 210, 255), fitted.c_str()); // #EAE3D2
                    if (hov && fitted != visRaw)
                        ImGui::SetTooltip("%s", visRaw.c_str());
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

            if (dangerHover && hov)
            {
                dl->AddRectFilled(ImVec2(p0.x + 2.5f * scale, p0.y + 2.5f * scale),
                                  ImVec2(p1.x - 2.5f * scale, p1.y - 2.5f * scale),
                                  IM_COL32(150, 28, 34, held ? 95 : 68));
                dl->AddRect(ImVec2(p0.x + 1.5f * scale, p0.y + 1.5f * scale),
                            ImVec2(p1.x - 1.5f * scale, p1.y - 1.5f * scale),
                            IM_COL32(216, 86, 82, 170), 0.0f, 0, std::max(0.8f, 1.0f * scale));
            }
            else if (hov && !held)
            {
                dl->AddRectFilled(ImVec2(p0.x + 2.5f * scale, p0.y + 2.5f * scale),
                                  ImVec2(p1.x - 2.5f * scale, p1.y - 2.5f * scale),
                                  IM_COL32(223, 194, 130, 20));
                dl->AddRect(ImVec2(p0.x + 1.5f * scale, p0.y + 1.5f * scale),
                            ImVec2(p1.x - 1.5f * scale, p1.y - 1.5f * scale),
                            IM_COL32(223, 194, 130, 88), 0.0f, 0, std::max(0.8f, 1.0f * scale));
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

            const ImTextureID cornerTex = ml::hooks::GetWinBaroqueCornerTex()
                ? ml::hooks::GetWinBaroqueCornerTex()
                : ml::hooks::GetTopCornerFiligreeTex();
            if (cornerTex)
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
            const ImU32 cLeft  = IM_COL32(66, 17, 25, 245);
            const ImU32 cMid   = IM_COL32(32, 14, 19, 230);
            const ImU32 cRight = IM_COL32(18, 20, 27, 210);

            dl->AddRectFilledMultiColor(p0, ImVec2(midX, p1.y), cLeft, cMid, cMid, cLeft);
            dl->AddRectFilledMultiColor(ImVec2(midX, p0.y), p1, cMid, cRight, cRight, cMid);

            // Subtle top specular highlight
            const float tThin = std::max(0.8f, 1.0f * scale);
            dl->AddLine(ImVec2(p0.x + 3.0f * scale, p0.y + 1.5f * scale),
                        ImVec2(p1.x - 2.0f * scale, p0.y + 1.5f * scale),
                        IM_COL32(238, 206, 138, 75), tThin);

            // Outer aged-gold border + inner dark bronze border
            dl->AddRect(p0, p1, IM_COL32(200, 168, 107, 195), 0.0f, 0, tThin);
            const float ins = std::max(1.2f, 1.6f * scale);
            dl->AddRect(ImVec2(p0.x + ins, p0.y + ins),
                        ImVec2(p1.x - ins, p1.y - ins),
                        IM_COL32(94, 72, 35, 140), 0.0f, 0, tThin);

            // Luminous amber-gold vertical bar on left edge
            const float barW = std::max(2.0f, 3.0f * scale);
            dl->AddRectFilled(p0, ImVec2(p0.x + barW, p1.y), IM_COL32(223, 196, 140, 255)); // #DFC48C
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

        void DrawOrnateCornerBox(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float scale)
        {
            if (!dl) return;
            const float x0 = std::floor(p0.x);
            const float y0 = std::floor(p0.y);
            const float x1 = std::floor(p1.x);
            const float y1 = std::floor(p1.y);
            const float w = x1 - x0;
            const float h = y1 - y0;
            if (w <= 10.0f || h <= 10.0f) return;

            // Deep obsidian fill
            dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), IM_COL32(16, 19, 26, 242));

            const float tOut = std::max(1.0f, 1.0f * scale);
            const float tGap = std::max(1.0f, 1.5f * scale);
            const float tIn  = std::max(1.0f, 1.0f * scale);

            const float gOff  = std::floor(tOut + tGap * 0.5f) + 0.5f;
            const float inOff = std::floor(tOut + tGap) + 0.5f;

            // Recessed dark channel (#090B0F)
            dl->AddRect(ImVec2(x0 + gOff, y0 + gOff),
                        ImVec2(x1 - gOff, y1 - gOff),
                        IM_COL32(9, 11, 15, 255), 0.0f, 0, tGap);

            // Outer aged-gold rim (#8C6F3B)
            dl->AddRect(ImVec2(x0 + 0.5f, y0 + 0.5f),
                        ImVec2(x1 - 0.5f, y1 - 0.5f),
                        IM_COL32(140, 111, 59, 255), 0.0f, 0, tOut);

            // Inner aged-gold line
            dl->AddRect(ImVec2(x0 + inOff, y0 + inOff),
                        ImVec2(x1 - inOff, y1 - inOff),
                        IM_COL32(110, 86, 41, 135), 0.0f, 0, tIn);

            // 4 inner L-corner ornaments with geometric arabesque fold (~7.0f * scale, #B8965A)
            const float pad  = inOff + 1.5f * scale;
            const float arm  = std::min({ 7.0f * scale, w * 0.24f, h * 0.24f });
            const float step = std::max(1.5f, arm * 0.38f);
            const float tick = std::max(1.0f, 1.8f * scale);
            const float ornThick = std::max(1.0f, 1.0f * scale);
            const ImU32 ornCol = IM_COL32(184, 150, 90, 235); // #B8965A

            auto drawCornerOrnament = [&](float cx, float cy, float sx, float sy) {
                const ImVec2 lPts[3] = {
                    ImVec2(SnapHalf(cx),             SnapHalf(cy + sy * arm)),
                    ImVec2(SnapHalf(cx),             SnapHalf(cy)),
                    ImVec2(SnapHalf(cx + sx * arm),  SnapHalf(cy))
                };
                dl->AddPolyline(lPts, 3, ornCol, ImDrawFlags_None, ornThick);

                const ImVec2 foldPts[3] = {
                    ImVec2(SnapHalf(cx + sx * arm),  SnapHalf(cy + sy * step)),
                    ImVec2(SnapHalf(cx + sx * step), SnapHalf(cy + sy * step)),
                    ImVec2(SnapHalf(cx + sx * step), SnapHalf(cy + sy * arm))
                };
                dl->AddPolyline(foldPts, 3, ornCol, ImDrawFlags_None, ornThick);

                dl->AddLine(ImVec2(SnapHalf(cx + sx * step), SnapHalf(cy + sy * step)),
                            ImVec2(SnapHalf(cx + sx * (step + tick)), SnapHalf(cy + sy * (step + tick))),
                            ornCol, ornThick);
            };

            drawCornerOrnament(x0 + pad, y0 + pad, +1.0f, +1.0f);
            drawCornerOrnament(x1 - pad, y0 + pad, -1.0f, +1.0f);
            drawCornerOrnament(x0 + pad, y1 - pad, +1.0f, -1.0f);
            drawCornerOrnament(x1 - pad, y1 - pad, -1.0f, -1.0f);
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

        void DrawDiamondCapActionButton(ImDrawList* dl, ImVec2 p0, ImVec2 p1,
                                        bool isActiveState, bool isHovered, float scale)
        {
            if (!dl) return;
            const float x0 = std::floor(p0.x);
            const float y0 = std::floor(p0.y);
            const float x1 = std::floor(p1.x);
            const float y1 = std::floor(p1.y);
            const float w = x1 - x0;
            const float h = y1 - y0;
            if (w <= 8.0f || h <= 6.0f) return;

            const float tipW = std::min(7.0f * scale, w * 0.25f);
            const float dR   = std::max(2.0f, 2.4f * scale);
            const float vOff = std::min(dR * 0.55f, tipW * 0.35f);
            const float cy   = SnapHalf((y0 + y1) * 0.5f);

            const ImVec2 outPts[6] = {
                ImVec2(SnapHalf(x0 + vOff), cy),
                ImVec2(SnapHalf(x0 + tipW), SnapHalf(y0)),
                ImVec2(SnapHalf(x1 - tipW), SnapHalf(y0)),
                ImVec2(SnapHalf(x1 - vOff), cy),
                ImVec2(SnapHalf(x1 - tipW), SnapHalf(y1)),
                ImVec2(SnapHalf(x0 + tipW), SnapHalf(y1))
            };

            const int hoverTopDelta = isHovered ? 14 : 0;
            const int hoverBotDelta = isHovered ? 10 : 0;
            const ImU32 topCol = LiftCol32(
                isActiveState ? IM_COL32(56, 17, 24, 248) : IM_COL32(30, 34, 44, 248),
                hoverTopDelta);
            const ImU32 botCol = LiftCol32(
                isActiveState ? IM_COL32(30, 11, 16, 248) : IM_COL32(17, 20, 27, 248),
                hoverBotDelta);
            const ImU32 midCol = LerpCol32(topCol, botCol, 0.5f);

            // Gradient fill across the elongated hexagonal polygon
            const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
            const ImU32 vtxCols[6] = { midCol, topCol, topCol, midCol, botCol, botCol };
            {
                dl->PrimReserve(12, 6);
                const ImDrawIdx base = static_cast<ImDrawIdx>(dl->_VtxCurrentIdx);
                static constexpr ImDrawIdx kHexIdx[12] = { 0,1,2, 0,2,3, 0,3,4, 0,4,5 };
                for (ImDrawIdx idx : kHexIdx) dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + idx));
                for (int i = 0; i < 6; ++i) dl->PrimWriteVtx(outPts[i], uv, vtxCols[i]);
            }

            // Subtle inner contour (#5E4823)
            const float ins  = std::min(2.0f * scale, h * 0.22f);
            const float insX = ins * 1.25f;
            const ImVec2 inPts[6] = {
                ImVec2(outPts[0].x + insX, cy),
                ImVec2(outPts[1].x + ins * 0.35f, outPts[1].y + ins),
                ImVec2(outPts[2].x - ins * 0.35f, outPts[2].y + ins),
                ImVec2(outPts[3].x - insX, cy),
                ImVec2(outPts[4].x - ins * 0.35f, outPts[4].y - ins),
                ImVec2(outPts[5].x + ins * 0.35f, outPts[5].y - ins)
            };
            dl->AddPolyline(inPts, 6, IM_COL32(94, 72, 35, isHovered ? 220 : 175),
                            ImDrawFlags_Closed, std::max(0.8f, 0.9f * scale));

            // Outer aged-gold border (#B8965A, #DFC48C on hover)
            const ImU32 outerCol = isHovered ? IM_COL32(223, 196, 140, 255) : IM_COL32(184, 150, 90, 250);
            dl->AddPolyline(outPts, 6, outerCol, ImDrawFlags_Closed, std::max(1.0f, 1.1f * scale));

            // Small golden diamonds at left & right cap vertices
            const ImU32 tipCol = isHovered ? IM_COL32(242, 218, 155, 255) : IM_COL32(200, 168, 107, 255);
            AddDiamondFilled(dl, outPts[0], dR, dR, tipCol);
            AddDiamondFilled(dl, outPts[3], dR, dR, tipCol);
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

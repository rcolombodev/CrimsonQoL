#pragma once
#include <imgui.h>
#include <cstddef>
#include <cstdint>

namespace ml::ui
{
    namespace Tokens
    {
        // Layered obsidian / graphite surfaces (HDR-safe ivory & subdued champagne accents)
        inline constexpr ImVec4 kObsidianBg  { 0.055f, 0.063f, 0.078f, 0.90f }; // rgba(14, 16, 20, 0.90)
        inline constexpr ImVec4 kElevatedBg  { 0.086f, 0.098f, 0.122f, 0.92f }; // rgba(22, 25, 31, 0.92)
        inline constexpr ImVec4 kRecessedBg  { 0.039f, 0.047f, 0.059f, 0.85f }; // rgba(10, 12, 15, 0.85)

        inline constexpr ImVec4 kHairline    { 0.769f, 0.678f, 0.518f, 0.30f }; // rgba(196, 173, 132, 0.30)
        inline constexpr ImVec4 kHairlineHi  { 0.769f, 0.678f, 0.518f, 0.58f }; // rgba(196, 173, 132, 0.58)

        inline constexpr ImVec4 kGoldChamp   { 0.847f, 0.725f, 0.475f, 1.00f }; // #D8B979
        inline constexpr ImVec4 kGoldDim     { 0.620f, 0.530f, 0.365f, 1.00f };
        inline constexpr ImVec4 kCrimsonBase { 0.651f, 0.196f, 0.196f, 1.00f }; // #A63232
        inline constexpr ImVec4 kCrimsonHi   { 0.769f, 0.243f, 0.243f, 1.00f }; // #C43E3E
        inline constexpr ImVec4 kDangerText  { 0.910f, 0.408f, 0.408f, 1.00f }; // #E86868 (>= 5.8:1 textual alert/error)

        inline constexpr ImVec4 kSageGood    { 0.369f, 0.612f, 0.463f, 1.00f }; // #5E9C76
        inline constexpr ImVec4 kSageText    { 0.612f, 0.878f, 0.706f, 1.00f }; // #9CE0B4 (textual over green badges)
        inline constexpr ImVec4 kTier2Text   { 0.431f, 0.722f, 0.541f, 1.00f }; // #6EB88A (Tier 2 Uncommon textual)
        inline constexpr ImVec4 kAmberWarn   { 0.831f, 0.604f, 0.290f, 1.00f }; // #D49A4A
        inline constexpr ImVec4 kSetOrange   { 0.851f, 0.424f, 0.169f, 1.00f }; // #D96C2B (Armor Sets frame/filigree burnt orange)

        inline constexpr ImVec4 kIvoryText   { 0.918f, 0.902f, 0.863f, 1.00f }; // #EAE6DC (never #FFFFFF)
        inline constexpr ImVec4 kDisabledText{ 0.745f, 0.725f, 0.686f, 1.00f }; // #BEB9AF (>= 5.2:1 over obsidian inside BeginDisabled)
        inline constexpr ImVec4 kMutedText   { 0.678f, 0.659f, 0.624f, 1.00f }; // #ADA89F (secondary labels, hints & counters)
    }

    namespace Sigil
    {
        inline constexpr int None       = -1;
        inline constexpr int Weapon     = 1;
        inline constexpr int Armor      = 2;
        inline constexpr int Accessory  = 3;
        inline constexpr int Lore       = 4;
        inline constexpr int MountsPets = 5;
        inline constexpr int Housing    = 6;
        inline constexpr int Cooking    = 7;
        inline constexpr int Materials  = 8;
    }

    struct PaletteColors
    {
        ImVec4 gold;
        ImVec4 goldDim;
        ImVec4 crimson;
        ImVec4 crimsonHi;
    };

    PaletteColors GetPaletteColors(int palette = 0);

    // Applies the unified Crimson Desert AAA dark-fantasy theme & responsive 4px/8px grid.
    void ApplyCrimsonTheme(float scale, int palette = 0);

    namespace Widgets
    {
        // Soft horizontal gradient hairline that fades at both ends via ImDrawList.
        void GradientDivider(float scale, float padY = 4.0f);

        // Elevated thematic section card with 1px champagne hairline and subtle 1-line caption.
        void SetSectionCardExtraPad(float extraPadX, float extraPadY);
        void SectionCardBegin(const char* id, const char* title, const char* subtitle, ImFont* headFont, float scale);
        void SectionCardEnd(float scale, ImU32 accentCol = 0);

        // Centered obsidian-styled empty state card (short title + subtle hint, zero allocations).
        void DrawEmptyState(const char* title, const char* hint, ImFont* headFont, float scale, float minHeight = 120.0f);

        // Modern animated pill switch (io.DeltaTime interpolated, zero per-frame allocations).
        bool Toggle(const char* label, bool* value, const char* microDesc, float scale, float labelWidth = 0.0f);

        // Refined thin-track slider with champagne fill bar and right-aligned tabular unit readout.
        bool SliderFloatUnit(const char* label, float* v, float vmin, float vmax,
                             const char* unitFmt, const char* zeroText, float scale);
        bool SliderIntUnit(const char* label, int* v, int vmin, int vmax,
                           const char* unitFmt, const char* zeroText, float scale, bool logarithmic = false);

        // Recessed search input with vector magnifying glass, Ctrl+F focus support, and quick clear button.
        bool SearchInput(const char* id, const char* hint, char* buf, size_t bufSize,
                         float width, float scale, bool requestFocus);

        // Crisp 3px chamfered filter chip with subtle active accent.
        bool FilterChip(const char* label, bool active, ImU32 accentCol, float scale,
                        float padX = 10.0f, float padY = 4.5f);

        // Subtle 2px rarity accent bar on card edges (zero rainbow clutter).
        void DrawRarityAccentBar(ImDrawList* dl, ImVec2 p0, ImVec2 p1, int tier, float scale);

        // Real measured 9-slice frame geometry (derived from PNG opaque border & corner-scroll footprints).
        struct FrameMetrics
        {
            ImVec2 bgMin;         // Mid-rail opaque band bounds (strictly under the filigree rails: zero bleed, zero gap)
            ImVec2 bgMax;
            ImVec2 innerMin;      // Strictly inside straight frame bars (for overlays, accent stripes, footers, progress bars)
            ImVec2 innerMax;
            ImVec2 contentMin;    // Generous safe inset clear of frame bars & corner ornaments (for text, buttons, pills, dividers)
            ImVec2 contentMax;
            float  straightL;
            float  straightT;
            float  straightR;
            float  straightB;
            float  cornerScrollW; // Full corner scroll bounding width on screen
            float  cornerScrollH; // Full corner scroll bounding height on screen
            float  cornerClearX;  // Safe horizontal text width between left/right corner scrolls near top/bottom edges
        };

        // Shared safe-inset calculators matching DrawTexturedRarityCardFrame, DrawTexturedSectionCard, and DrawWideBannerFrame.
        FrameMetrics ComputeCardFrameMetrics(ImVec2 p0, ImVec2 p1, float scale);
        FrameMetrics ComputeSectionCardMetrics(ImVec2 p0, ImVec2 p1, float scale);
        FrameMetrics ComputeBannerFrameMetrics(ImVec2 p0, ImVec2 p1, float scale);
        // Computes solid mid-rail bg bounds for card_filigree_frame.png rendered with an arbitrary dstCornerPx.
        void ComputeCardBgRect(ImVec2 p0, ImVec2 p1, float dstCornerPx, ImVec2* outMin, ImVec2* outMax);
        // Computes interior fill bounds strictly inside the inner straight rail of a 9-slice button texture.
        void ComputeButtonInnerRect(ImVec2 p0, ImVec2 p1, ImVec2 texSize, float cornerPx,
                                    float dstCornerPx, float innerPx, ImVec2* outMin, ImVec2* outMax);

        // 9-slice textured quad renderer: preserves fixed corners and stretches only straight edges & center.
        void DrawImage9Slice(ImDrawList* dl, ImTextureID tex, ImVec2 p0, ImVec2 p1,
                             ImVec2 texSize, float cornerPx, ImU32 tintCol, float dstCornerPx = -1.0f);

        // 9-slice filigree frame overlay (tier-tinted border + corner arabesques).
        void DrawTexturedRarityCardFrame(ImDrawList* dl, ImVec2 p0, ImVec2 p1,
                                         ImU32 tierCol, float scale, bool owned = false);

        // Subtle inner hover wash strictly clipped inside fm.innerMin..fm.innerMax (call before artwork/frame).
        void DrawRarityCardHoverWash(ImDrawList* dl, const FrameMetrics& fm, float scale);

        // Selection / hover inner border strictly clipped inside fm.innerMin..fm.innerMax
        // (call BEFORE DrawTexturedRarityCardFrame so it never bleeds over rails or ornate corner scrolls).
        void DrawRarityCardStateBorder(ImDrawList* dl, const FrameMetrics& fm,
                                       bool selected, bool hovered,
                                       ImU32 selCol, ImU32 hovCol, float scale,
                                       bool drawInnerSelHighlight = false);

        // Shared sidebar card grid metrics matching the Conjuntos (Sets) grid layout.
        inline constexpr float kCardGridPreScrollGap = 10.0f;
        inline constexpr float kCardGridTopPad       = 4.0f;
        inline constexpr float kCardGridOuterPad     = 14.0f;
        inline constexpr float kCardGridGap          = 15.0f;
        inline constexpr float kCardGridMinCardW     = 202.0f;
        inline constexpr float kCardGridAspect       = 1.24f;

        struct CardGridLayout
        {
            float gap;
            float outerPad;
            int   cols;
            float tileW;
            float tileH;
            float startX;
        };

        CardGridLayout ComputeCardGridLayout(float baseX, float availW, float scale, float cardScale);

        // Translucent frosted veil + tempered-glass shatter web overlay (clipped strictly inside innerRect).
        void DrawTexturedRarityCardShatteredGlass(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float scale);

        // Resolves a Sigil::* constant to its D3D12 texture (0 if none or not ready).
        ImTextureID GetSigilTexture(int sigilType);

        // Engraved obsidian background + category sigil (Sigil::*) + optional 9-slice filigree frame.
        void DrawTexturedRarityCardBg(ImDrawList* dl, ImVec2 p0, ImVec2 p1,
                                      ImU32 tierCol, int sigilType, float scale, bool owned,
                                      bool drawFrame = true);

        // Deep obsidian section card (#101217) + soft accent-tinted 9-slice filigree frame for detail cards.
        void DrawTexturedSectionCard(ImDrawList* dl, ImVec2 p0, ImVec2 p1,
                                     ImU32 accentCol, float scale);

        // Horizontally mirrored 1:1-aspect obsidian stone tiling (zero UV stretch on wide panels).
        void DrawTexturedObsidianTiled(ImDrawList* dl, ImVec2 p0, ImVec2 p1,
                                       ImU32 tintCol, float scale);

        // Seamless panoramic obsidian background for wide horizontal cards (zero vertical cuts).
        void DrawTexturedObsidianPanorama(ImDrawList* dl, ImVec2 p0, ImVec2 p1,
                                          int rowSeed, ImU32 tintCol, float scale);

        // 9-slice delicate double-line filigree frame tailored for low horizontal banners (70-85px tall).
        void DrawWideBannerFrame(ImDrawList* dl, ImVec2 p0, ImVec2 p1, ImU32 tintCol, float scale);

        // Thin horizontal ornamental divider with a small central 4-point diamond.
        void DrawOrnateDivider(ImDrawList* dl, float x0, float x1, float y, ImU32 col, float scale);

        // Part 3 sidebar ornamental diamond divider: thin aged-gold line broken by < <> >.
        void DrawSidebarDiamondDivider(ImDrawList* dl, ImVec2 centerPos, float halfWidth, float scale);

        // Part 3 sidebar active plate: crimson-to-obsidian horizontal gradient, left gold bar, double rim.
        void DrawSidebarActivePlate(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float scale);

        // Part 3 sidebar mini progress bar with aged-gold gradient fill and 4-point diamond tip.
        void DrawSidebarDiamondProgressBar(ImDrawList* dl, ImVec2 barMin, ImVec2 barMax, float progress01, float scale);

        // Part 4 obsidian-gold vector helpers (subpixel-aligned, zero extra textures).
        void DrawObsidianDoubleFrame(ImDrawList* dl, ImVec2 p0, ImVec2 p1, bool isHighlighted, float scale);
        void DrawObsidianSearchBar(ImDrawList* dl, ImVec2 p0, ImVec2 p1, bool isFocused, float scale);
        void DrawObsidianGoldActionButton(ImDrawList* dl, ImVec2 p0, ImVec2 p1, bool isActiveGold, bool isHovered, float scale);

        // Circular enchantment level node (+0..+10) with subtle warm outer aura when selected.
        void DrawEnchantmentCircleNode(ImDrawList* dl, ImVec2 center, float radius, bool isSelected, bool isHovered, float scale);

        // Returns the horizontal cap inset (in pixels) used by DrawOrnateRulerBar for each pointed end.
        float OrnateRulerCapWidth(float totalW, float totalH);

        // Ornate double-bordered ruler bar with pointed diamond ends, metallic gradient fill,
        // 4-point glowing diamond tip marker, and optional 10%/25% milestone ticks & diamonds.
        void DrawOrnateRulerBar(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float fraction,
                                ImU32 accentCol, float scale, bool showMilestones);

        // Top header bar obsidian-gold rectangular button (btn_emerald_rect 3-slice when active,
        // btn_ruby_rect 3-slice when inactive orb, btn_obsidian_rect 9-slice otherwise).
        // When isSelected is true (and no orb), draws a highlighted accent-bordered active state.
        // Procedural accent-colored orb + tinted obsidian button (Mode selector for non-Full modes).
        bool DrawTopAccentOrbButton(const char* id, const char* label, ImVec2 size, float scale, ImU32 accent);
        bool DrawTopRectButton(const char* id, const char* label, ImVec2 size, float scale,
                               bool isEmeraldActive = false, bool isRubyInactive = false,
                               bool isSelected = false, int hueVariant = 0);

        // Part 2 reference top-bar 1:1 square icon button (btn_square_obsidian).
        bool DrawTopSquareButton(const char* id, const char* symbol, ImVec2 size, float scale,
                                 bool dangerHover = false);

        // Window outer perimeter double antique gold border + 4 mirrored baroque corners.
        void DrawWindowOuterFrame(ImDrawList* dl, ImVec2 winMin, ImVec2 winMax, float scale);

        // 2-layer header renderer: alternating mirrored stone tile + double gold divider,
        // and centered aspect-locked carved CrimsonQoL glyphs.
        void DrawHeaderStoneAndGlyphs(ImDrawList* dl, ImVec2 headerMin, ImVec2 headerMax,
                                       float gapLeftX, float gapRightX, float scale,
                                       ImFont* fallbackFont = nullptr);

        // Compact status badge pill (e.g. "Protecao anti-roubo: Ativa").
        void SafetyBadge(const char* label, bool activeGood, float scale);

        // Footer keycap badge: "[KEY] Action".
        void Keycap(const char* keyName, const char* actionText, float scale);

        // Vector ImDrawList icons (scalable to 4K with zero external font dependency).
        void DrawVectorMagnifier(ImDrawList* dl, ImVec2 center, float r, ImU32 col);
        void DrawVectorBolt(ImDrawList* dl, ImVec2 center, float r, ImU32 col);
    }
}

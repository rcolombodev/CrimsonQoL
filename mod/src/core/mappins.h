#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ml
{
    enum class PinKind : int
    {
        Custom      = 0,
        Chest       = 1,
        Resource    = 2,
        Creature    = 3,
        Collectible = 4,
        Count
    };

    struct MapPin
    {
        uint32_t id      = 0;
        float    x       = 0.0f;
        float    y       = 0.0f;
        float    z       = 0.0f;
        PinKind  kind    = PinKind::Custom;
        uint32_t itemKey = 0; // optional Checklist item key
        char     name[64] = "";
        char     note[96] = "";
        int64_t  created = 0;
    };

    struct RadarOptions
    {
        bool  radarHud       = false;  // floating compact radar on screen during play
        float hudSize        = 190.0f; // pixel side of floating radar
        float hudRange       = 55.0f;  // metres shown on floating radar
        bool  autoPinChests  = true;   // remember discovered containers & missing items
        uint32_t followedPin = 0;      // active target pin id, 0 = none

        // CrimsonQoL style companion visuals
        int   listStyle      = 0;      // 0 = visual cards grid, 1 = detailed table rows
        bool  noSpoilers     = false;  // hide undiscovered item names until found
        bool  discoveryToast = true;   // animated toast popup when discovering a new item
        int   toastCorner    = 3;      // 0=TL, 1=TR, 2=BL, 3=BR (100,100)
        uint32_t discoveryCategoryMask = (1u << 10) - 1u; // Checklist categories allowed to raise discovery popups
        bool  trackerHud     = false;  // floating collection progress & nearby alerts HUD
        float mapItemRadius    = 500.0f; // radius for missing-item markers on the native map
        uint32_t mapItemCategoryMask = (1u << 10) - 1u; // Checklist categories shown on the native map
        uint32_t mapItemPresetMasks[3] = {};
        bool  autoLootGoals     = false;  // automatically prioritize/collect ingredients needed for Pinned Goals
        bool  autoLootMissing   = false;  // collector mode: pick up unowned collection items even if category switch is off
        bool  autoLootOnlyMissing = false; // exclusive mode: only auto-loot missing collection items (+ active goal needs if autoLootGoals)
        bool  hideNoSourceItems = false;  // filter out items with no obtainment source listed in Collection UI
        int   alwaysLootMinTier = 0;      // 0 = off, 2..5 = override class/floor filters for Tier N+ items
        bool  skipTier1Gear     = false;  // skip loose Tier 1 unstackable gear on the ground
        float menuScale         = 1.0f;   // user scale multiplier for the collection window and its text
        float fontScale         = 0.93f;  // user font size multiplier (0.93..1.13)
        float cardScale         = 0.90f;  // user grid card size multiplier (0.90..1.10)
        int   menuPalette       = 0;      // 0=Crimson & Gold, 1=Azure, 2=Jade, 3=Amethyst, 4=Brass, 5=Steel
        float mapIconSize       = 22.0f;
        float mapIconAlpha      = 0.92f;
        int   mapIconLimit      = 500;
        uint32_t mapRarityMask   = 0x3Fu;
        bool  milestoneAlerts   = false;
        bool  radarRotateWithPlayer = true; // true = rotate radar with player Yaw, false = fixed North-up
        bool  topCompass        = false;  // optional compact RPG top tactical compass bar
        bool  radarShowStatic   = true;   // include static itemcoords.tsv markers on the tactical radar
        int   radarCorner       = 0;      // 0=Top-Left, 1=Top-Right, 2=Bottom-Left, 3=Bottom-Right
        float radarOffsetX      = 18.0f;  // horizontal margin in px (at scale 1.0) from chosen corner
        float radarOffsetY      = 22.0f;  // vertical margin in px (at scale 1.0) from chosen corner
        float compassPosX       = 0.5f;   // 0..1 normalized horizontal compass position (0.5 = centered)
        float compassPosY       = -1.0f;  // 0..1 normalized vertical compass position (-1 = legacy top default)
        float storagePosX       = -1.0f;  // 0..1 normalized personal storage overlay X (-1 = resolution-relative default)
        float storagePosY       = -1.0f;  // 0..1 normalized personal storage overlay Y (-1 = resolution-relative default)
        float storageSizeW      = -1.0f;  // 0..1 normalized personal storage overlay W (-1 = resolution-relative default)
        float storageSizeH      = -1.0f;  // 0..1 normalized personal storage overlay H (-1 = resolution-relative default)
        bool  mapShowAutoPins   = true;   // show automatic pins (chests/resources/creatures/collectibles) on World Map without deleting them
        int   mapLayerFilter    = 0;      // 0=Auto (Pywel <1500m, Abyss >=1500m), 1=Pywel, 2=Abyss, 3=All
        bool  nextMissingAllCats = false; // false = prioritized (Sets, Tier 3+, Abyss, AbyssGear), true = all checklist categories
    };

    // Persistent world map pins and tactical radar configuration.
    namespace MapPins
    {
        uint64_t Version();
        const char* KindName(PinKind kind);

        void Load();
        bool Save(bool force = false);
        void SaveIfDirty(bool force = false);

        // Adds a pin. When dedupRadius > 0, skips adding if an existing pin of the same
        // kind and name/itemKey lies within that 3D distance. Returns the new or matching id.
        uint32_t AddPin(float x, float y, float z, PinKind kind, uint32_t itemKey,
                        const char* name, const char* note = "", float dedupRadius = 0.0f);
        bool     RemovePin(uint32_t id);
        void     ClearAutoPins();

        std::vector<MapPin> Snapshot();
        bool FindPin(uint32_t id, MapPin* out);

        RadarOptions GetOptions();
        void         SetOptions(const RadarOptions& opts);
        void         FollowPin(uint32_t id);
    }

    // Pure helpers shared by the World Map overlay and unit tests.
    namespace MapOverlayUtil
    {
        // Selects the best obtainment segment from a '|'-delimited itemsources.tsv string.
        // Skips a leading self-referential upgrade/refinement crafting recipe (EN or PT-BR)
        // when a later segment exists, falling back to segment 0 if no other segment exists.
        std::string SelectTooltipSourceSegment(const std::string& rawSources,
                                               const char* itemNameEn,
                                               const char* itemNamePtBr = nullptr,
                                               const char* itemNameLoc = nullptr);

        struct MapPinCandidate
        {
            size_t   index    = 0;
            uint32_t itemKey  = 0;
            PinKind  kind     = PinKind::Custom;
            bool     followed = false;
            float    distance = 0.0f;
            float    screenX  = 0.0f;
            float    screenY  = 0.0f;
        };

        // Non-destructive Layer A visibility filter for World Map pins.
        // Turning showAutoPins off hides automatic pins (Chest/Resource/Creature/
        // Collectible) without deleting them, while keeping manual Custom pins and
        // the currently followed pin visible.
        inline bool ShouldShowWorldMapPin(PinKind kind, bool followed, bool showAutoPins)
        {
            if (followed) return true;
            if (kind == PinKind::Custom) return true;
            return showAutoPins;
        }

        // Prioritizes followed pins first then closest to player, collapses duplicate pins
        // sharing the same non-zero itemKey into a single winner (never collapsing itemKey==0
        // chests across the map), and deduplicates overlapping markers of the same kind/itemKey
        // within clusterRadiusPx in screen space without ever dropping a followed pin.
        std::vector<size_t> SelectWorldMapPins(std::vector<MapPinCandidate> candidates,
                                               float clusterRadiusPx,
                                               size_t maxVisible);

        struct StoragePanelRect
        {
            float x = 0.0f;
            float y = 0.0f;
            float w = 0.0f;
            float h = 0.0f;
        };

        // Computes clamped pixel rect for the Personal Storage transfer overlay.
        // Negative or non-finite saved normalized coordinates fall back to the
        // resolution-relative default formula; result is always clamped on-screen.
        StoragePanelRect ComputeStoragePanelRect(float displayW, float displayH, float scale,
                                                 float savedNormX, float savedNormY,
                                                 float savedNormW, float savedNormH);

        // Converts live pixel geometry into clamped 0..1 normalized coordinates for persistence.
        void NormalizeStoragePanelRect(float displayW, float displayH,
                                       float x, float y, float w, float h,
                                       float& outNormX, float& outNormY,
                                       float& outNormW, float& outNormH);

        enum class CatalogPinMode : int
        {
            CanPin            = 0, // has nearby live pos or revealed catalog coordinates
            CanRemoveOnly     = 1, // no real coordinates available, but an existing pin can still be removed
            BlockedBySpoilers = 2, // catalog coordinates exist but are hidden while Spoilers are off
            BlockedNoCoords   = 3, // no catalog coordinates and not detected nearby
        };

        inline CatalogPinMode ResolveCatalogPinMode(bool hasRealLoc, int pinCountForKey, bool hiddenBySpoilers)
        {
            if (hasRealLoc) return CatalogPinMode::CanPin;
            if (pinCountForKey > 0) return CatalogPinMode::CanRemoveOnly;
            return hiddenBySpoilers ? CatalogPinMode::BlockedBySpoilers : CatalogPinMode::BlockedNoCoords;
        }

        // Pywel vs. Abyss vertical layer filtering (matches ABYSS_Y_THRESHOLD = 1500.0) & ΔY elevation formatting.
        inline constexpr float   kAbyssAltitudeThreshold = 1500.0f;
        inline constexpr uint8_t kLayerBitPywel = 0x1u;
        inline constexpr uint8_t kLayerBitAbyss = 0x2u;
        inline constexpr uint8_t kLayerBitAll   = 0x3u;

        enum class MapLayerFilter : int
        {
            Auto  = 0,
            Pywel = 1,
            Abyss = 2,
            All   = 3,
        };

        inline bool IsPlayerInAbyss(bool hasPos, float playerY)
        {
            return hasPos && std::isfinite(playerY) && playerY >= kAbyssAltitudeThreshold;
        }

        inline bool IsPinInAbyss(bool hasPinCoord, bool pinCoordIsAbyss, float pinY)
        {
            return hasPinCoord ? pinCoordIsAbyss : (pinY >= kAbyssAltitudeThreshold);
        }

        inline uint8_t ResolveLayerMask(int mapLayerFilter, bool hasPos, float playerY)
        {
            switch (mapLayerFilter)
            {
                case static_cast<int>(MapLayerFilter::Pywel): return kLayerBitPywel;
                case static_cast<int>(MapLayerFilter::Abyss): return kLayerBitAbyss;
                case static_cast<int>(MapLayerFilter::All):   return kLayerBitAll;
                default:
                    return IsPlayerInAbyss(hasPos, playerY) ? kLayerBitAbyss : kLayerBitPywel;
            }
        }

        inline bool MatchesLayerMask(bool isAbyss, uint8_t layerMask)
        {
            const uint8_t bit = isAbyss ? kLayerBitAbyss : kLayerBitPywel;
            return (layerMask & bit) != 0u;
        }

        // Formats vertical elevation delta when |targetY - playerY| >= 20m:
        // "▲ +1173 m" / "▼ -120 m", prefixed with "~" when !yTrusted.
        // Returns empty string when |ΔY| < 20m or inputs are non-finite.
        std::string FormatElevationDelta(float targetY, float playerY, bool yTrusted);
    }
}

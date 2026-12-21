#pragma once
#include <cstdint>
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
}

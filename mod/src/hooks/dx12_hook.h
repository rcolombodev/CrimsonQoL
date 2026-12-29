// Adapted for Master Looter from Trinity (https://github.com/XeTrinityz/Trinity),
// MIT License, Copyright (c) 2026 XeTrinityz. See THIRD_PARTY_NOTICES.md.
// Changes: Master Looter namespaces, logger, settings and menu hooks; icon atlas code removed.
#pragma once

#include <imgui.h>

namespace ml::hooks
{
    // Grabs the DX12 present/queue vtable pointers from a throwaway device and
    // detours them with MinHook. Must be called after MH_Initialize().
    bool InstallDX12Hooks();
    void RemoveDX12Hooks();

    // True once a frame has reached this mod and the menu renderer is up.
    // Until then the menu cannot open, and the menu key is read nowhere else.
    bool MenuHasFrame();

    // Written when no frame has arrived in twenty seconds: who owns each way
    // the game's factory can make a swapchain, and whether this mod's
    // creation detour is still in line and has ever run.
    void LogSwapChainCreationPath();

    // Embedded card/sigil textures loaded into the D3D12 SRV heap (0 if device not ready).
    ImTextureID GetCardObsidianBgTex();
    ImTextureID GetCardObsidianBgWideTex();
    ImTextureID GetCardFiligreeFrameTex();
    ImTextureID GetSigilWeaponTex();
    ImTextureID GetSigilArmorTex();
    ImTextureID GetSigilAccessoryTex();
    ImTextureID GetSigilLoreTex();
    ImTextureID GetSigilMountsPetsTex();
    ImTextureID GetSigilHousingTex();
    ImTextureID GetSigilCookingTex();
    ImTextureID GetSigilMaterialsTex();
    ImTextureID GetCardShatteredGlassTex();
    ImTextureID GetWideBannerFiligreeTex();
    ImTextureID GetMedallionGoldTex();
    ImTextureID GetThumbFrameGoldTex();
    ImTextureID GetTopDiamondEmblemTex();
    ImTextureID GetWinBaroqueCornerTex();
    ImTextureID GetBtnObsidianRectTex();
    ImTextureID GetBtnEmeraldRectTex();
    ImTextureID GetBtnRubyRectTex();
    // variant: 1 = cyan, 2 = orange, 3 = purple (hue-shifted emerald button).
    ImTextureID GetBtnModeHueRectTex(int variant);
    ImTextureID GetBtnSquareObsidianTex();
    ImTextureID GetHeaderStoneTileTexture(int& outW, int& outH);
    ImTextureID GetHeaderCrimsonQoLGlyphsTexture(int& outW, int& outH);
    ImVec2      GetBtnObsidianRectSize();
    ImVec2      GetBtnEmeraldRectSize();
    ImVec2      GetBtnRubyRectSize();
    // Lazily loaded 2D Pywel worldmap texture (CrimsonQoL.worldmap.png next to .asi).
    ImTextureID GetWorldMapTex(int& outW, int& outH);
}

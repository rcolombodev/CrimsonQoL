#pragma once

#include <d3d12.h>
#include <cstdint>
#include "imgui.h"

namespace ml::gui
{
    // Reserve dedicated fixed SRV heap slots (outside the LRU pool) for static UI atlases.
    // Call before IconsInit().
    void IconsSetStaticAtlasSlots(UINT hudAffinitySlot, UINT managementSlot);

    // Initialize the async PAMT/DDS icon loader and GPU SRV cache.
    // Reserves [firstSlot, firstSlot + slotCount) inside srvHeap.
    void IconsInit(ID3D12Device* dev, ID3D12DescriptorHeap* srvHeap, UINT firstSlot, UINT slotCount);

    // Tear down worker thread and release all GPU icon textures and pending upload buffers.
    // Call only after the GPU is idle (WaitForOverlayIdle) and before destroying device/srvHeap.
    void IconsShutdown();

    // Mark frame boundary before gui::Render() so IconsGet() stamps textures with the
    // fence value of the command list about to render them, and reclaims retired buffers.
    void IconsBeginFrame(UINT64 nextSubmitFence, UINT64 completedFence);

    // Record GPU texture uploads for decoded DDS icons (bounded per frame) before ImGui draws.
    void IconsUpload(ID3D12GraphicsCommandList* cmdList, UINT64 nextSubmitFence, UINT64 completedFence);

    // Look up (or asynchronously queue loading of) an item's game .dds icon.
    // Returns 0 while loading or if unmapped; caller draws its vector fallback cleanly.
    ImTextureID IconsGet(uint32_t itemKey);

    // Look up (or asynchronously queue loading of) pinned static UI atlases from 0012/0.pamt.
    // Pinned in dedicated fixed SRV slots so LRU eviction never drops them.
    ImTextureID IconsGetHudAffinityAtlas();
    ImTextureID IconsGetManagementAtlas();

    // Exact count of mapped keys loaded from MasterLooter.itemicons.tsv joined against 0012/0.pamt.
    int IconsMappedCount();
}

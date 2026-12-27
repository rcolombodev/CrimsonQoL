#pragma once

#include <imgui.h>

namespace ml::gui
{
    // Renders the Vínculos / Bonds catalog & manual tracker view (master-detail layout).
    // Manages its own 60/40 split inside the center workspace.
    void DrawBondsTab(float scale, ImFont* headFont, ImFont* smallFont);

    // Resets cached selection/buffers when the active playthrough profile changes.
    void ResetBondsTabState();
}

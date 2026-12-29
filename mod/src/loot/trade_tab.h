#pragma once

struct ImFont;

namespace ml::gui
{
    void DrawTradeTab(float scale, ImFont* headFont, ImFont* smallFont);
    void ResetTradeTabState();
}

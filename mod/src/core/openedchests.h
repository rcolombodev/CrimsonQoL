#pragma once
#include <cstdint>
#include <vector>

namespace ml::OpenedChests
{
    struct Entry
    {
        float    x = 0.0f, y = 0.0f, z = 0.0f;
        uint32_t itemKey = 0;
        int64_t  openedAt = 0;
        char     label[64] = "";
    };

    uint64_t Version();
    void Load();
    bool Save(bool force = false);
    void SaveIfDirty(bool force = false);

    // Records a specific world chest coordinate (x, y, z) as opened/collected.
    // Returns true if newly recorded, false if already within dedupRadius.
    bool MarkOpened(float x, float y, float z, uint32_t itemKey = 0,
                    const char* label = "", float dedupRadius = 4.5f);

    // Returns true if (x, y, z) lies within tolerance of a recorded opened chest.
    bool IsOpened(float x, float y, float z, float tolerance = 4.5f);

    // Removes the nearest opened chest record within maxRadius (returns true if removed).
    bool UnmarkNearest(float x, float y, float z, float maxRadius = 8.0f);
    void ClearAll();

    int Count();
    std::vector<Entry> Snapshot();
}

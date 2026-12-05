#include "openedchests.h"

#include <Windows.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <unordered_map>

#include "log.h"
#include "paths.h"

namespace ml::OpenedChests
{
    namespace
    {
        constexpr float kCellMeters = 50.0f;

        std::mutex                  g_mu;
        std::vector<Entry>          g_entries;
        std::unordered_map<int64_t, std::vector<size_t>> g_grid;
        std::atomic<uint64_t>       g_version{ 1 };
        bool                        g_dirty = false;
        DWORD                       g_dirtySince = 0;

        int32_t Quantize(float v)
        {
            return static_cast<int32_t>(std::floor(v / kCellMeters));
        }

        int64_t CellKey(int32_t cx, int32_t cz)
        {
            return (static_cast<int64_t>(cx) << 32) | static_cast<uint32_t>(cz);
        }

        void RebuildGridLocked()
        {
            g_grid.clear();
            for (size_t i = 0; i < g_entries.size(); ++i)
            {
                const int64_t ck = CellKey(Quantize(g_entries[i].x), Quantize(g_entries[i].z));
                g_grid[ck].push_back(i);
            }
        }

        bool MatchesLocked(const Entry& e, float x, float y, float z, float tol)
        {
            const float dx = e.x - x;
            const float dz = e.z - z;
            if (dx * dx + dz * dz > tol * tol) return false;
            return std::fabs(e.y - y) <= std::max(tol + 1.5f, 6.0f);
        }

        bool IsOpenedLocked(float x, float y, float z, float tol)
        {
            if (g_entries.empty() || tol <= 0.0f) return false;
            const int32_t cx = Quantize(x);
            const int32_t cz = Quantize(z);
            const int32_t r = static_cast<int32_t>(std::ceil(tol / kCellMeters));
            for (int32_t ix = cx - r; ix <= cx + r; ++ix)
            {
                for (int32_t iz = cz - r; iz <= cz + r; ++iz)
                {
                    const auto it = g_grid.find(CellKey(ix, iz));
                    if (it == g_grid.end()) continue;
                    for (size_t idx : it->second)
                    {
                        if (MatchesLocked(g_entries[idx], x, y, z, tol))
                            return true;
                    }
                }
            }
            return false;
        }

        std::wstring FilePath()
        {
            const std::wstring& d = Paths::DataDir();
            return d.empty() ? Paths::File(L"CrimsonQoL.opened_chests.tsv") : (d + L"CrimsonQoL.opened_chests.tsv");
        }

        void SanitizeTabField(const char* src, char* dst, size_t n)
        {
            if (!src || !n) { if (n) dst[0] = 0; return; }
            size_t j = 0;
            for (size_t i = 0; src[i] && j + 1 < n; ++i)
            {
                char c = src[i];
                if (c == '\t' || c == '\r' || c == '\n') c = ' ';
                dst[j++] = c;
            }
            dst[j] = 0;
        }

        bool WriteFileLocked()
        {
            const std::wstring& dir = Paths::DataDir();
            if (!dir.empty()) CreateDirectoryW(dir.c_str(), nullptr);
            const std::wstring path = FilePath();
            const std::wstring tmp  = path + L".tmp";
            FILE* f = _wfopen(tmp.c_str(), L"wb");
            if (!f) return false;

            fputs("# CrimsonQoL Opened Chests\n", f);
            fputs("x\ty\tz\titemKey\topenedAt\tlabel\n", f);
            for (const Entry& e : g_entries)
            {
                fprintf(f, "%.2f\t%.2f\t%.2f\t%u\t%lld\t%s\n",
                        e.x, e.y, e.z, e.itemKey, static_cast<long long>(e.openedAt), e.label);
            }
            fclose(f);
            if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
            {
                DeleteFileW(tmp.c_str());
                return false;
            }
            g_dirty = false;
            return true;
        }
    }

    uint64_t Version()
    {
        return g_version.load(std::memory_order_acquire);
    }

    void Load()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_entries.clear();
        g_grid.clear();
        g_dirty = false;

        FILE* f = _wfopen(FilePath().c_str(), L"rb");
        if (!f)
        {
            g_version.fetch_add(1, std::memory_order_release);
            return;
        }

        char line[512];
        while (fgets(line, sizeof line, f))
        {
            size_t len = strlen(line);
            while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) line[--len] = 0;
            if (!len || line[0] == '#' || strncmp(line, "x\t", 2) == 0) continue;

            char* cols[6] = {};
            int c = 0;
            char* p = line;
            cols[c++] = p;
            while (c < 6 && (p = strchr(p, '\t')) != nullptr) { *p++ = 0; cols[c++] = p; }
            if (c < 3) continue;

            Entry e{};
            e.x = strtof(cols[0], nullptr);
            e.y = strtof(cols[1], nullptr);
            e.z = strtof(cols[2], nullptr);
            if (!std::isfinite(e.x) || !std::isfinite(e.y) || !std::isfinite(e.z)) continue;
            if (c >= 4) e.itemKey  = static_cast<uint32_t>(strtoul(cols[3], nullptr, 10));
            if (c >= 5) e.openedAt = _strtoi64(cols[4], nullptr, 10);
            if (c >= 6) SanitizeTabField(cols[5], e.label, sizeof e.label);
            g_entries.push_back(e);
        }
        fclose(f);
        RebuildGridLocked();
        g_version.fetch_add(1, std::memory_order_release);
        LOG("[chests] loaded %d opened chest record(s)", static_cast<int>(g_entries.size()));
    }

    bool Save(bool force)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (!force && !g_dirty) return true;
        return WriteFileLocked();
    }

    void SaveIfDirty(bool force)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (!g_dirty) return;
        const DWORD now = GetTickCount();
        if (!force && (now - g_dirtySince) < 2500) return;
        WriteFileLocked();
    }

    bool MarkOpened(float x, float y, float z, uint32_t itemKey, const char* label, float dedupRadius)
    {
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
        char cleanLabel[64] = {};
        SanitizeTabField(label ? label : "", cleanLabel, sizeof cleanLabel);

        std::lock_guard<std::mutex> lk(g_mu);
        if (dedupRadius > 0.0f && IsOpenedLocked(x, y, z, dedupRadius))
            return false;

        if (g_entries.size() >= 16384)
        {
            g_entries.erase(g_entries.begin());
            RebuildGridLocked();
        }
        Entry e{};
        e.x = x; e.y = y; e.z = z;
        e.itemKey = itemKey;
        e.openedAt = static_cast<int64_t>(time(nullptr));
        memcpy(e.label, cleanLabel, sizeof e.label);
        const size_t idx = g_entries.size();
        g_entries.push_back(e);
        g_grid[CellKey(Quantize(x), Quantize(z))].push_back(idx);
        g_dirty = true;
        g_dirtySince = GetTickCount();
        g_version.fetch_add(1, std::memory_order_release);
        return true;
    }

    bool IsOpened(float x, float y, float z, float tolerance)
    {
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
        std::lock_guard<std::mutex> lk(g_mu);
        return IsOpenedLocked(x, y, z, tolerance);
    }

    bool UnmarkNearest(float x, float y, float z, float maxRadius)
    {
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || maxRadius <= 0.0f) return false;
        std::lock_guard<std::mutex> lk(g_mu);
        size_t bestIdx = SIZE_MAX;
        float bestD2 = maxRadius * maxRadius;
        for (size_t i = 0; i < g_entries.size(); ++i)
        {
            const float dx = g_entries[i].x - x;
            const float dz = g_entries[i].z - z;
            const float d2 = dx * dx + dz * dz;
            if (d2 <= bestD2 && std::fabs(g_entries[i].y - y) <= std::max(maxRadius + 2.0f, 8.0f))
            {
                bestD2 = d2;
                bestIdx = i;
            }
        }
        if (bestIdx == SIZE_MAX) return false;
        g_entries.erase(g_entries.begin() + static_cast<ptrdiff_t>(bestIdx));
        RebuildGridLocked();
        g_dirty = true;
        g_dirtySince = GetTickCount();
        g_version.fetch_add(1, std::memory_order_release);
        return true;
    }

    void ClearAll()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_entries.empty()) return;
        g_entries.clear();
        g_grid.clear();
        g_dirty = true;
        g_dirtySince = GetTickCount();
        g_version.fetch_add(1, std::memory_order_release);
    }

    int Count()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        return static_cast<int>(g_entries.size());
    }

    std::vector<Entry> Snapshot()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        return g_entries;
    }
}

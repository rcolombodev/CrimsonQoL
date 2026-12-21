#include "mappins.h"

#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>

#include "log.h"
#include "paths.h"

namespace ml::MapPins
{
    static std::mutex          g_mu;
    static std::vector<MapPin> g_pins;
    static RadarOptions        g_opts;
    static uint32_t            g_nextId     = 1;
    static bool                g_dirty      = false;
    static DWORD               g_dirtySince = 0;
    static std::atomic<uint64_t> g_version{ 1 };

    uint64_t Version() { return g_version.load(std::memory_order_acquire); }

    const char* KindName(PinKind kind)
    {
        switch (kind)
        {
            case PinKind::Custom:      return "Custom";
            case PinKind::Chest:       return "Chest / Container";
            case PinKind::Resource:    return "Resource / Node";
            case PinKind::Creature:    return "Creature / Mount";
            case PinKind::Collectible: return "Collectible / Missing";
            default:                   return "Custom";
        }
    }

    static std::wstring PinsPath()
    {
        const std::wstring& d = Paths::DataDir();
        return d.empty() ? Paths::File(L"CrimsonQoL.pins.tsv") : (d + L"CrimsonQoL.pins.tsv");
    }

    static void SanitizeTabField(const char* src, char* dst, size_t n)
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

    void Load()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_pins.clear();
        g_opts = RadarOptions{};
        g_nextId = 1;
        g_dirty = false;

        FILE* f = _wfopen(PinsPath().c_str(), L"rb");
        if (!f) return;

        char line[768];
        bool sawMapItemOptions = false;
        while (fgets(line, sizeof line, f))
        {
            size_t len = strlen(line);
            while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) line[--len] = 0;
            if (!len) continue;
            if (strncmp(line, "#OPT\t", 5) == 0)
            {
                int hud = 1, alert = 1, autoPin = 1;
                float size = 190.0f, range = 55.0f;
                unsigned long follow = 0;
                if (sscanf(line + 5, "%d\t%f\t%f\t%d\t%d\t%lu", &hud, &size, &range, &alert, &autoPin, &follow) >= 5)
                {
                    g_opts.radarHud      = hud != 0;
                    g_opts.hudSize       = (size >= 120.0f && size <= 360.0f) ? size : 190.0f;
                    g_opts.hudRange      = (range >= 15.0f && range <= 200.0f) ? range : 55.0f;
                    g_opts.autoPinChests = autoPin != 0;
                    g_opts.followedPin   = static_cast<uint32_t>(follow);
                }
                continue;
            }
            if (strncmp(line, "#OPT2\t", 6) == 0)
            {
                int ls = 0, ns = 0, sd = 1, dt = 1, tc = 3, th = 1, alg = 0, alm = 0, mint = 0, st1 = 0;
                float ad = 40.0f;
                const int parsed = sscanf(line + 6, "%d\t%d\t%d\t%d\t%d\t%d\t%f\t%d\t%d\t%d\t%d",
                                          &ls, &ns, &sd, &dt, &tc, &th, &ad, &alg, &alm, &mint, &st1);
                if (parsed >= 6)
                {
                    g_opts.listStyle      = (ls == 1) ? 1 : 0;
                    g_opts.noSpoilers     = ns != 0;
                    g_opts.discoveryToast = dt != 0;
                    g_opts.toastCorner    = (tc >= 0 && tc <= 3) ? tc : 3;
                    g_opts.trackerHud     = th != 0;
                    if (parsed >= 8)  g_opts.autoLootGoals     = (alg != 0);
                    if (parsed >= 9)  g_opts.autoLootMissing   = (alm != 0);
                    if (parsed >= 10) g_opts.alwaysLootMinTier = (mint >= 2 && mint <= 5) ? mint : 0;
                    if (parsed >= 11) g_opts.skipTier1Gear     = (st1 != 0);
                }
                continue;
            }
            if (strncmp(line, "#OPT3\t", 6) == 0)
            {
                float radius = 500.0f;
                if (sscanf(line + 6, "%f", &radius) == 1)
                    g_opts.mapItemRadius = (radius >= 300.0f && radius <= 5000.0f) ? radius : 500.0f;
                continue;
            }
            if (strncmp(line, "#OPT4\t", 6) == 0)
            {
                float radius = 500.0f;
                unsigned long mask = (1u << 10) - 1u;
                if (sscanf(line + 6, "%f\t%lu", &radius, &mask) >= 1)
                {
                    g_opts.mapItemRadius = (radius >= 300.0f && radius <= 5000.0f) ? radius : 500.0f;
                    g_opts.mapItemCategoryMask = static_cast<uint32_t>(mask) & ((1u << 10) - 1u);
                }
                sawMapItemOptions = true;
                continue;
            }
            if (strncmp(line, "#OPT5\t", 6) == 0)
            {
                unsigned long mask = (1u << 10) - 1u;
                if (sscanf(line + 6, "%lu", &mask) == 1)
                    g_opts.discoveryCategoryMask = static_cast<uint32_t>(mask) & ((1u << 10) - 1u);
                continue;
            }
            if (strncmp(line, "#OPT6\t", 6) == 0)
            {
                float scale = 1.0f, fScale = 1.0f, cScale = 1.0f;
                int palette = 0;
                const int n = sscanf(line + 6, "%f\t%d\t%f\t%f", &scale, &palette, &fScale, &cScale);
                if (n >= 1)
                {
                    g_opts.menuScale = (scale >= 0.80f && scale <= 1.25f) ? scale : 1.0f;
                    g_opts.menuPalette = (palette >= 0 && palette <= 5) ? palette : 0;
                    if (n >= 3) g_opts.fontScale = (fScale >= 0.93f && fScale <= 1.13f) ? fScale : 0.93f;
                    if (n >= 4) g_opts.cardScale = (cScale >= 0.90f && cScale <= 1.10f) ? cScale : 0.90f;
                }
                continue;
            }
            if (strncmp(line, "#OPT7\t", 6) == 0)
            {
                unsigned long favorites = 0, p0 = 0, p1 = 0, p2 = 0;
                if (sscanf(line + 6, "%lu\t%lu\t%lu\t%lu", &favorites, &p0, &p1, &p2) == 4)
                {
                    constexpr uint32_t validMask = (1u << 10) - 1u;
                    g_opts.mapItemPresetMasks[0] = static_cast<uint32_t>(p0) & validMask;
                    g_opts.mapItemPresetMasks[1] = static_cast<uint32_t>(p1) & validMask;
                    g_opts.mapItemPresetMasks[2] = static_cast<uint32_t>(p2) & validMask;
                }
                continue;
            }
            if (strncmp(line, "#OPT8\t", 6) == 0)
            {
                float size = 22.0f, alpha = 0.92f; int limit = 500;
                if (sscanf(line + 6, "%f\t%f\t%d", &size, &alpha, &limit) == 3)
                {
                    g_opts.mapIconSize = (size >= 12.0f && size <= 40.0f) ? size : 22.0f;
                    g_opts.mapIconAlpha = (alpha >= 0.35f && alpha <= 1.0f) ? alpha : 0.92f;
                    g_opts.mapIconLimit = std::clamp(limit, 50, 1000);
                }
                continue;
            }
            if (strncmp(line, "#OPT9\t", 6) == 0)
            {
                int minTier = 0, alerts = 0; unsigned long rarity = 0x3F;
                if (sscanf(line + 6, "%d\t%lu\t%d", &minTier, &rarity, &alerts) == 3)
                {
                    g_opts.mapRarityMask = static_cast<uint32_t>(rarity) & 0x3Fu;
                    g_opts.milestoneAlerts = alerts != 0;
                }
                continue;
            }
            if (strncmp(line, "#OPT10\t", 7) == 0)
            {
                continue;
            }
            if (strncmp(line, "#OPT11\t", 7) == 0)
            {
                int rot = 1, cmp = 0, st = 1, corner = 0;
                float offX = 18.0f, offY = 22.0f, cmpX = 0.5f, cmpY = -1.0f;
                const int parsed = sscanf(line + 7, "%d\t%d\t%d\t%d\t%f\t%f\t%f\t%f",
                                          &rot, &cmp, &st, &corner, &offX, &offY, &cmpX, &cmpY);
                if (parsed >= 1)
                {
                    g_opts.radarRotateWithPlayer = rot != 0;
                    g_opts.topCompass = cmp != 0;
                    g_opts.radarShowStatic = st != 0;
                    if (parsed >= 4) g_opts.radarCorner  = (corner >= 0 && corner <= 3) ? corner : 0;
                    if (parsed >= 5) g_opts.radarOffsetX = (offX >= 0.0f && offX <= 1200.0f) ? offX : 18.0f;
                    if (parsed >= 6) g_opts.radarOffsetY = (offY >= 0.0f && offY <= 1200.0f) ? offY : 22.0f;
                    if (parsed >= 7 && std::isfinite(cmpX)) g_opts.compassPosX = std::clamp(cmpX, 0.0f, 1.0f);
                    if (parsed >= 8 && std::isfinite(cmpY)) g_opts.compassPosY = (cmpY < 0.0f) ? -1.0f : std::clamp(cmpY, 0.0f, 1.0f);
                }
                continue;
            }
            if (line[0] == '#' || strncmp(line, "id\t", 3) == 0) continue;

            // id \t x \t y \t z \t kind \t itemKey \t created \t name \t note
            char* cols[9] = {};
            int c = 0;
            char* p = line;
            cols[c++] = p;
            while (c < 9 && (p = strchr(p, '\t')) != nullptr) { *p++ = 0; cols[c++] = p; }
            if (c < 8) continue;

            MapPin pin{};
            pin.id      = static_cast<uint32_t>(strtoul(cols[0], nullptr, 10));
            if (!pin.id) continue;
            pin.x       = strtof(cols[1], nullptr);
            pin.y       = strtof(cols[2], nullptr);
            pin.z       = strtof(cols[3], nullptr);
            const int k = atoi(cols[4]);
            pin.kind    = (k >= 0 && k < static_cast<int>(PinKind::Count)) ? static_cast<PinKind>(k) : PinKind::Custom;
            pin.itemKey = static_cast<uint32_t>(strtoul(cols[5], nullptr, 10));
            pin.created = _strtoi64(cols[6], nullptr, 10);
            SanitizeTabField(cols[7], pin.name, sizeof pin.name);
            if (c >= 9) SanitizeTabField(cols[8], pin.note, sizeof pin.note);
            if (pin.id >= g_nextId) g_nextId = pin.id + 1;
            g_pins.push_back(pin);
        }
        fclose(f);
        // Migrate the previous default radius (1.5 km) once, while preserving
        // a radius the player had deliberately changed in the old setting.
        if (!sawMapItemOptions && g_opts.mapItemRadius == 1500.0f)
        {
            g_opts.mapItemRadius = 500.0f;
            g_dirty = true;
        }
        g_version.fetch_add(1, std::memory_order_release);
        LOG("[pins] loaded %d saved map pin(s)", static_cast<int>(g_pins.size()));
    }

    static bool WriteFileLocked()
    {
        const std::wstring& dir = Paths::DataDir();
        if (!dir.empty()) CreateDirectoryW(dir.c_str(), nullptr);
        const std::wstring path = PinsPath();
        const std::wstring tmp  = path + L".tmp";
        FILE* f = _wfopen(tmp.c_str(), L"wb");
        if (!f) return false;

        fputs("# MasterLooter Map Pins\n", f);
        fprintf(f, "#OPT\t%d\t%.1f\t%.1f\t0\t%d\t%u\n",
                g_opts.radarHud ? 1 : 0, g_opts.hudSize, g_opts.hudRange,
                g_opts.autoPinChests ? 1 : 0, g_opts.followedPin);
        fprintf(f, "#OPT2\t%d\t%d\t1\t%d\t%d\t%d\t40.0\t%d\t%d\t%d\t%d\n",
                g_opts.listStyle, g_opts.noSpoilers ? 1 : 0,
                g_opts.discoveryToast ? 1 : 0, g_opts.toastCorner, g_opts.trackerHud ? 1 : 0,
                g_opts.autoLootGoals ? 1 : 0,
                g_opts.autoLootMissing ? 1 : 0, g_opts.alwaysLootMinTier,
                g_opts.skipTier1Gear ? 1 : 0);
        fprintf(f, "#OPT4\t%.0f\t%u\n", g_opts.mapItemRadius, g_opts.mapItemCategoryMask);
        fprintf(f, "#OPT5\t%u\n", g_opts.discoveryCategoryMask);
        fprintf(f, "#OPT6\t%.2f\t%d\t%.2f\t%.2f\n", g_opts.menuScale, g_opts.menuPalette, g_opts.fontScale, g_opts.cardScale);
        fprintf(f, "#OPT7\t0\t%u\t%u\t%u\n",
                g_opts.mapItemPresetMasks[0], g_opts.mapItemPresetMasks[1], g_opts.mapItemPresetMasks[2]);
        fprintf(f, "#OPT8\t%.1f\t%.2f\t%d\n", g_opts.mapIconSize, g_opts.mapIconAlpha, g_opts.mapIconLimit);
        fprintf(f, "#OPT9\t0\t%u\t%d\n", g_opts.mapRarityMask, g_opts.milestoneAlerts ? 1 : 0);
        fprintf(f, "#OPT11\t%d\t%d\t%d\t%d\t%.1f\t%.1f\t%.4f\t%.4f\n",
                g_opts.radarRotateWithPlayer ? 1 : 0,
                g_opts.topCompass ? 1 : 0,
                g_opts.radarShowStatic ? 1 : 0,
                g_opts.radarCorner,
                g_opts.radarOffsetX,
                g_opts.radarOffsetY,
                g_opts.compassPosX,
                g_opts.compassPosY);
        fputs("id\tx\ty\tz\tkind\titemKey\tcreated\tname\tnote\n", f);
        for (const MapPin& p : g_pins)
        {
            fprintf(f, "%u\t%.2f\t%.2f\t%.2f\t%d\t%u\t%lld\t%s\t%s\n",
                    p.id, p.x, p.y, p.z, static_cast<int>(p.kind), p.itemKey,
                    static_cast<long long>(p.created), p.name, p.note);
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

    uint32_t AddPin(float x, float y, float z, PinKind kind, uint32_t itemKey,
                    const char* name, const char* note, float dedupRadius)
    {
        char cleanName[64] = {};
        char cleanNote[96] = {};
        SanitizeTabField(name && name[0] ? name : "Pin", cleanName, sizeof cleanName);
        SanitizeTabField(note, cleanNote, sizeof cleanNote);

        std::lock_guard<std::mutex> lk(g_mu);
        if (dedupRadius > 0.0f)
        {
            const float r2 = dedupRadius * dedupRadius;
            for (const MapPin& e : g_pins)
            {
                if (e.kind != kind) continue;
                const bool sameKey  = itemKey && e.itemKey == itemKey;
                const bool sameName = _stricmp(e.name, cleanName) == 0;
                if (!sameKey && !sameName && kind != PinKind::Chest) continue;
                const float dx = e.x - x, dy = e.y - y, dz = e.z - z;
                if (dx * dx + dy * dy + dz * dz <= r2) return e.id;
            }
        }

        if (g_pins.size() >= 4096)
        {
            if (g_opts.followedPin == g_pins.front().id) g_opts.followedPin = 0;
            g_pins.erase(g_pins.begin());
        }
        MapPin pin{};
        pin.id      = g_nextId++;
        pin.x       = x;
        pin.y       = y;
        pin.z       = z;
        pin.kind    = kind;
        pin.itemKey = itemKey;
        pin.created = static_cast<int64_t>(time(nullptr));
        memcpy(pin.name, cleanName, sizeof pin.name);
        memcpy(pin.note, cleanNote, sizeof pin.note);
        g_pins.push_back(pin);
        g_dirty = true;
        g_dirtySince = GetTickCount();
        g_version.fetch_add(1, std::memory_order_release);
        return pin.id;
    }

    bool RemovePin(uint32_t id)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        for (auto it = g_pins.begin(); it != g_pins.end(); ++it)
        {
            if (it->id != id) continue;
            g_pins.erase(it);
            if (g_opts.followedPin == id) g_opts.followedPin = 0;
            g_dirty = true;
            g_dirtySince = GetTickCount();
            g_version.fetch_add(1, std::memory_order_release);
            return true;
        }
        return false;
    }

    void ClearAutoPins()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        const auto newEnd = std::remove_if(g_pins.begin(), g_pins.end(), [](const MapPin& pin) {
            if (pin.kind == PinKind::Custom) return false;
            if (g_opts.followedPin == pin.id) g_opts.followedPin = 0;
            return true;
        });
        if (newEnd != g_pins.end())
        {
            g_pins.erase(newEnd, g_pins.end());
            g_dirty = true;
            g_dirtySince = GetTickCount();
            g_version.fetch_add(1, std::memory_order_release);
        }
    }

    std::vector<MapPin> Snapshot()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        return g_pins;
    }

    bool FindPin(uint32_t id, MapPin* out)
    {
        if (!id || !out) return false;
        std::lock_guard<std::mutex> lk(g_mu);
        for (const MapPin& p : g_pins)
        {
            if (p.id == id) { *out = p; return true; }
        }
        return false;
    }

    RadarOptions GetOptions()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        return g_opts;
    }

    void SetOptions(const RadarOptions& opts)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        // The active navigation target is controlled only by FollowPin().
        // Settings panels edit snapshots taken earlier in the frame; copying
        // one of those snapshots must not cancel a destination set meanwhile.
        const uint32_t activeFollowedPin = g_opts.followedPin;
        g_opts = opts;
        g_opts.followedPin = activeFollowedPin;
        if (!std::isfinite(g_opts.mapItemRadius)) g_opts.mapItemRadius = 500.0f;
        g_opts.mapItemRadius = std::clamp(g_opts.mapItemRadius, 300.0f, 5000.0f);
        g_opts.mapItemCategoryMask &= (1u << 10) - 1u;
        g_opts.discoveryCategoryMask &= (1u << 10) - 1u;
        for (uint32_t& mask : g_opts.mapItemPresetMasks) mask &= (1u << 10) - 1u;
        g_opts.mapIconSize = std::clamp(g_opts.mapIconSize, 12.0f, 40.0f);
        g_opts.mapIconAlpha = std::clamp(g_opts.mapIconAlpha, 0.35f, 1.0f);
        g_opts.mapIconLimit = std::clamp(g_opts.mapIconLimit, 50, 1000);
        g_opts.mapRarityMask &= 0x3Fu;
        if (!std::isfinite(g_opts.compassPosX)) g_opts.compassPosX = 0.5f;
        g_opts.compassPosX = std::clamp(g_opts.compassPosX, 0.0f, 1.0f);
        if (!std::isfinite(g_opts.compassPosY) || g_opts.compassPosY < 0.0f) g_opts.compassPosY = -1.0f;
        else g_opts.compassPosY = std::clamp(g_opts.compassPosY, 0.0f, 1.0f);
        g_dirty = true;
        g_dirtySince = GetTickCount();
    }

    void FollowPin(uint32_t id)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_opts.followedPin == id) return;
        g_opts.followedPin = id;
        g_dirty = true;
        g_dirtySince = GetTickCount();
        g_version.fetch_add(1, std::memory_order_release);
    }
}

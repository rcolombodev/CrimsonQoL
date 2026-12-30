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
#include <unordered_set>

#include "log.h"
#include "paths.h"

namespace ml::MapPins
{
    static std::mutex          g_mu;
    static std::vector<MapPin> g_pins;
    static RadarOptions        g_opts;
    static uint32_t            g_nextId     = 1;
    static bool                g_pinsDirty  = false;
    static bool                g_uiDirty    = false;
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
        return Paths::ProfileFile(L"CrimsonQoL.pins.tsv");
    }

    static std::wstring RootPinsPath()
    {
        const std::wstring& d = Paths::DataDir();
        return d.empty() ? Paths::File(L"CrimsonQoL.pins.tsv") : (d + L"CrimsonQoL.pins.tsv");
    }

    static std::wstring UiOptionsPath()
    {
        const std::wstring& d = Paths::DataDir();
        return d.empty() ? Paths::File(L"CrimsonQoL.ui.tsv") : (d + L"CrimsonQoL.ui.tsv");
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

    static bool ParseUiOptionLine(const char* line, RadarOptions& dst, bool& sawMapItemOptions)
    {
        if (strncmp(line, "#OPT\t", 5) == 0)
        {
            int hud = 1, alert = 1, autoPin = 1;
            float size = 190.0f, range = 55.0f;
            unsigned long follow = 0;
            if (sscanf(line + 5, "%d\t%f\t%f\t%d\t%d\t%lu", &hud, &size, &range, &alert, &autoPin, &follow) >= 5)
            {
                dst.radarHud      = hud != 0;
                dst.hudSize       = (size >= 120.0f && size <= 360.0f) ? size : 190.0f;
                dst.hudRange      = (range >= 15.0f && range <= 200.0f) ? range : 55.0f;
                dst.autoPinChests = autoPin != 0;
            }
            return true;
        }
        if (strncmp(line, "#OPT2\t", 6) == 0)
        {
            int ls = 0, ns = 0, sd = 1, dt = 1, tc = 3, th = 1, alg = 0, alm = 0, mint = 0, st1 = 0;
            float ad = 40.0f;
            const int parsed = sscanf(line + 6, "%d\t%d\t%d\t%d\t%d\t%d\t%f\t%d\t%d\t%d\t%d",
                                      &ls, &ns, &sd, &dt, &tc, &th, &ad, &alg, &alm, &mint, &st1);
            if (parsed >= 6)
            {
                dst.listStyle      = (ls == 1) ? 1 : 0;
                dst.noSpoilers     = ns != 0;
                dst.discoveryToast = dt != 0;
                dst.toastCorner    = (tc >= 0 && tc <= 3) ? tc : 3;
                dst.trackerHud     = th != 0;
                if (parsed >= 8)  dst.autoLootGoals     = (alg != 0);
                if (parsed >= 9)  dst.autoLootMissing   = (alm != 0);
                if (parsed >= 10) dst.alwaysLootMinTier = (mint >= 2 && mint <= 5) ? mint : 0;
                if (parsed >= 11) dst.skipTier1Gear     = (st1 != 0);
            }
            return true;
        }
        if (strncmp(line, "#OPT3\t", 6) == 0)
        {
            float radius = 500.0f;
            if (sscanf(line + 6, "%f", &radius) == 1)
                dst.mapItemRadius = (radius >= 300.0f && radius <= 5000.0f) ? radius : 500.0f;
            return true;
        }
        if (strncmp(line, "#OPT4\t", 6) == 0)
        {
            float radius = 500.0f;
            unsigned long mask = (1u << 10) - 1u;
            if (sscanf(line + 6, "%f\t%lu", &radius, &mask) >= 1)
            {
                dst.mapItemRadius = (radius >= 300.0f && radius <= 5000.0f) ? radius : 500.0f;
                dst.mapItemCategoryMask = static_cast<uint32_t>(mask) & ((1u << 10) - 1u);
            }
            sawMapItemOptions = true;
            return true;
        }
        if (strncmp(line, "#OPT5\t", 6) == 0)
        {
            unsigned long mask = (1u << 10) - 1u;
            if (sscanf(line + 6, "%lu", &mask) == 1)
                dst.discoveryCategoryMask = static_cast<uint32_t>(mask) & ((1u << 10) - 1u);
            return true;
        }
        if (strncmp(line, "#OPT6\t", 6) == 0)
        {
            float scale = 1.0f, fScale = 1.0f, cScale = 1.0f;
            int palette = 0;
            const int n = sscanf(line + 6, "%f\t%d\t%f\t%f", &scale, &palette, &fScale, &cScale);
            if (n >= 1)
            {
                dst.menuScale = (scale >= 0.80f && scale <= 1.25f) ? scale : 1.0f;
                dst.menuPalette = (palette >= 0 && palette <= 5) ? palette : 0;
                if (n >= 3) dst.fontScale = (fScale >= 0.93f && fScale <= 1.13f) ? fScale : 0.93f;
                if (n >= 4) dst.cardScale = (cScale >= 0.90f && cScale <= 1.10f) ? cScale : 0.90f;
            }
            return true;
        }
        if (strncmp(line, "#OPT7\t", 6) == 0)
        {
            unsigned long favorites = 0, p0 = 0, p1 = 0, p2 = 0;
            if (sscanf(line + 6, "%lu\t%lu\t%lu\t%lu", &favorites, &p0, &p1, &p2) == 4)
            {
                constexpr uint32_t validMask = (1u << 10) - 1u;
                dst.mapItemPresetMasks[0] = static_cast<uint32_t>(p0) & validMask;
                dst.mapItemPresetMasks[1] = static_cast<uint32_t>(p1) & validMask;
                dst.mapItemPresetMasks[2] = static_cast<uint32_t>(p2) & validMask;
            }
            return true;
        }
        if (strncmp(line, "#OPT8\t", 6) == 0)
        {
            float size = 22.0f, alpha = 0.92f; int limit = 500;
            if (sscanf(line + 6, "%f\t%f\t%d", &size, &alpha, &limit) == 3)
            {
                dst.mapIconSize = (size >= 12.0f && size <= 40.0f) ? size : 22.0f;
                dst.mapIconAlpha = (alpha >= 0.35f && alpha <= 1.0f) ? alpha : 0.92f;
                dst.mapIconLimit = std::clamp(limit, 50, 1000);
            }
            return true;
        }
        if (strncmp(line, "#OPT9\t", 6) == 0)
        {
            int minTier = 0, alerts = 0; unsigned long rarity = 0x3F;
            if (sscanf(line + 6, "%d\t%lu\t%d", &minTier, &rarity, &alerts) == 3)
            {
                dst.mapRarityMask = static_cast<uint32_t>(rarity) & 0x3Fu;
                dst.milestoneAlerts = alerts != 0;
            }
            return true;
        }
        if (strncmp(line, "#OPT10\t", 7) == 0)
        {
            return true;
        }
        if (strncmp(line, "#OPT11\t", 7) == 0)
        {
            int rot = 1, cmp = 0, st = 1, corner = 0;
            float offX = 18.0f, offY = 22.0f, cmpX = 0.5f, cmpY = -1.0f;
            const int parsed = sscanf(line + 7, "%d\t%d\t%d\t%d\t%f\t%f\t%f\t%f",
                                      &rot, &cmp, &st, &corner, &offX, &offY, &cmpX, &cmpY);
            if (parsed >= 1)
            {
                dst.radarRotateWithPlayer = rot != 0;
                dst.topCompass = cmp != 0;
                dst.radarShowStatic = st != 0;
                if (parsed >= 4) dst.radarCorner  = (corner >= 0 && corner <= 3) ? corner : 0;
                if (parsed >= 5) dst.radarOffsetX = (offX >= 0.0f && offX <= 1200.0f) ? offX : 18.0f;
                if (parsed >= 6) dst.radarOffsetY = (offY >= 0.0f && offY <= 1200.0f) ? offY : 22.0f;
                if (parsed >= 7 && std::isfinite(cmpX)) dst.compassPosX = std::clamp(cmpX, 0.0f, 1.0f);
                if (parsed >= 8 && std::isfinite(cmpY)) dst.compassPosY = (cmpY < 0.0f) ? -1.0f : std::clamp(cmpY, 0.0f, 1.0f);
            }
            return true;
        }
        if (strncmp(line, "#OPT12\t", 7) == 0)
        {
            int onlyMiss = 0, hideNoSrc = 0, showAuto = 1, layerFilter = 0, nextAll = 0;
            float sx = -1.0f, sy = -1.0f, sw = -1.0f, sh = -1.0f;
            const int parsed = sscanf(line + 7, "%d\t%d\t%f\t%f\t%f\t%f\t%d\t%d\t%d",
                                      &onlyMiss, &hideNoSrc, &sx, &sy, &sw, &sh, &showAuto, &layerFilter, &nextAll);
            if (parsed >= 1) dst.autoLootOnlyMissing = (onlyMiss != 0);
            if (parsed >= 2) dst.hideNoSourceItems   = (hideNoSrc != 0);
            if (parsed >= 3 && std::isfinite(sx)) dst.storagePosX  = (sx < 0.0f) ? -1.0f : std::clamp(sx, 0.0f, 1.0f);
            if (parsed >= 4 && std::isfinite(sy)) dst.storagePosY  = (sy < 0.0f) ? -1.0f : std::clamp(sy, 0.0f, 1.0f);
            if (parsed >= 5 && std::isfinite(sw)) dst.storageSizeW = (sw < 0.0f) ? -1.0f : std::clamp(sw, 0.05f, 1.0f);
            if (parsed >= 6 && std::isfinite(sh)) dst.storageSizeH = (sh < 0.0f) ? -1.0f : std::clamp(sh, 0.05f, 1.0f);
            if (parsed >= 7) dst.mapShowAutoPins    = (showAuto != 0);
            if (parsed >= 8) dst.mapLayerFilter     = (layerFilter >= 0 && layerFilter <= 3) ? layerFilter : 0;
            if (parsed >= 9) dst.nextMissingAllCats = (nextAll != 0);
            return true;
        }
        return false;
    }

    static bool ParseUiOptionsFile(const std::wstring& path, RadarOptions& out, bool& sawAnyOpt, bool& sawMapItemOptions)
    {
        FILE* f = _wfopen(path.c_str(), L"rb");
        if (!f) return false;
        sawAnyOpt = false;
        sawMapItemOptions = false;
        char line[768];
        while (fgets(line, sizeof line, f))
        {
            size_t len = strlen(line);
            while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) line[--len] = 0;
            if (!len) continue;
            if (ParseUiOptionLine(line, out, sawMapItemOptions))
                sawAnyOpt = true;
        }
        fclose(f);
        return true;
    }

    static void LoadGlobalUiOptionsLocked()
    {
        if (g_uiDirty) return; // preserve unsaved in-memory UI edits across profile switches

        RadarOptions parsed{};
        bool sawAny = false, sawMap = false;
        if (ParseUiOptionsFile(UiOptionsPath(), parsed, sawAny, sawMap))
        {
            if (!sawMap && parsed.mapItemRadius == 1500.0f)
            {
                parsed.mapItemRadius = 500.0f;
                g_uiDirty = true;
            }
            g_opts = parsed;
            return;
        }

        // One-time fallback read of global UI options from root CrimsonQoL.pins.tsv
        // when CrimsonQoL.ui.tsv does not exist yet; otherwise preserve g_opts in memory.
        if (ParseUiOptionsFile(RootPinsPath(), parsed, sawAny, sawMap) && sawAny)
        {
            if (!sawMap && parsed.mapItemRadius == 1500.0f)
                parsed.mapItemRadius = 500.0f;
            g_opts = parsed;
            g_uiDirty = true;
            g_dirtySince = GetTickCount();
        }
    }

    void Load()
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_pins.clear();
        g_nextId = 1;
        g_pinsDirty = false;
        if (!g_uiDirty) g_dirtySince = 0;

        LoadGlobalUiOptionsLocked();
        g_opts.followedPin = 0;

        FILE* f = _wfopen(PinsPath().c_str(), L"rb");
        if (!f)
        {
            g_version.fetch_add(1, std::memory_order_release);
            return;
        }

        char line[768];
        while (fgets(line, sizeof line, f))
        {
            size_t len = strlen(line);
            while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) line[--len] = 0;
            if (!len) continue;
            if (strncmp(line, "#FOLLOWED\t", 10) == 0)
            {
                g_opts.followedPin = static_cast<uint32_t>(strtoul(line + 10, nullptr, 10));
                continue;
            }
            if (strncmp(line, "#OPT\t", 5) == 0)
            {
                int hud = 1, alert = 1, autoPin = 1;
                float size = 190.0f, range = 55.0f;
                unsigned long follow = 0;
                if (sscanf(line + 5, "%d\t%f\t%f\t%d\t%d\t%lu", &hud, &size, &range, &alert, &autoPin, &follow) >= 6)
                    g_opts.followedPin = static_cast<uint32_t>(follow);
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
        if (g_opts.followedPin != 0)
        {
            const bool exists = std::any_of(g_pins.begin(), g_pins.end(), [](const MapPin& p) {
                return p.id == g_opts.followedPin;
            });
            if (!exists) g_opts.followedPin = 0;
        }
        g_version.fetch_add(1, std::memory_order_release);
        LOG("[pins] loaded %d saved map pin(s)", static_cast<int>(g_pins.size()));
    }

    static bool WriteUiFileLocked()
    {
        const std::wstring& dir = Paths::DataDir();
        if (!dir.empty()) CreateDirectoryW(dir.c_str(), nullptr);
        const std::wstring path = UiOptionsPath();
        const std::wstring tmp  = path + L".tmp";
        FILE* f = _wfopen(tmp.c_str(), L"wb");
        if (!f) return false;

        fputs("# CrimsonQoL Global UI & HUD Options\n", f);
        fprintf(f, "#OPT\t%d\t%.1f\t%.1f\t0\t%d\t0\n",
                g_opts.radarHud ? 1 : 0, g_opts.hudSize, g_opts.hudRange,
                g_opts.autoPinChests ? 1 : 0);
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
        fprintf(f, "#OPT12\t%d\t%d\t%.4f\t%.4f\t%.4f\t%.4f\t%d\t%d\t%d\n",
                g_opts.autoLootOnlyMissing ? 1 : 0,
                g_opts.hideNoSourceItems ? 1 : 0,
                g_opts.storagePosX,
                g_opts.storagePosY,
                g_opts.storageSizeW,
                g_opts.storageSizeH,
                g_opts.mapShowAutoPins ? 1 : 0,
                std::clamp(g_opts.mapLayerFilter, 0, 3),
                g_opts.nextMissingAllCats ? 1 : 0);
        fclose(f);
        if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
        {
            DeleteFileW(tmp.c_str());
            return false;
        }
        g_uiDirty = false;
        return true;
    }

    static bool WritePinsFileLocked()
    {
        Paths::EnsureProfileDir();
        const std::wstring path = PinsPath();
        const std::wstring tmp  = path + L".tmp";
        FILE* f = _wfopen(tmp.c_str(), L"wb");
        if (!f) return false;

        fputs("# MasterLooter Map Pins\n", f);
        fprintf(f, "#FOLLOWED\t%u\n", g_opts.followedPin);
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
        g_pinsDirty = false;
        return true;
    }

    bool Save(bool force)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        bool ok = true;
        if (force || g_uiDirty)
            ok = WriteUiFileLocked() && ok;
        if (force || g_pinsDirty)
            ok = WritePinsFileLocked() && ok;
        return ok;
    }

    void SaveIfDirty(bool force)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (!g_pinsDirty && !g_uiDirty) return;
        const DWORD now = GetTickCount();
        if (!force && (now - g_dirtySince) < 2500) return;
        if (g_uiDirty)   WriteUiFileLocked();
        if (g_pinsDirty) WritePinsFileLocked();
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
        g_pinsDirty = true;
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
            g_pinsDirty = true;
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
            g_pinsDirty = true;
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
        g_uiDirty = true;
        g_dirtySince = GetTickCount();
    }

    void FollowPin(uint32_t id)
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_opts.followedPin == id) return;
        g_opts.followedPin = id;
        g_pinsDirty = true;
        g_dirtySince = GetTickCount();
        g_version.fetch_add(1, std::memory_order_release);
    }
}

namespace ml::MapOverlayUtil
{
    namespace
    {
        std::string LowerAscii(const std::string& s)
        {
            std::string out = s;
            for (char& ch : out)
            {
                if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
            }
            return out;
        }

        std::string TrimView(const std::string& s)
        {
            size_t a = 0;
            while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
            size_t b = s.size();
            while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
            return s.substr(a, b - a);
        }

        bool StartsWithCI(const std::string& lowerStr, const char* lowerPrefix)
        {
            const size_t n = std::strlen(lowerPrefix);
            return lowerStr.size() >= n && lowerStr.compare(0, n, lowerPrefix) == 0;
        }

        bool IngredientMatchesName(const std::string& lowerSeg, size_t parenPos, const char* rawName)
        {
            if (!rawName || !rawName[0]) return false;
            const std::string needle = LowerAscii(TrimView(rawName));
            if (needle.empty()) return false;

            size_t pos = parenPos;
            while ((pos = lowerSeg.find(needle, pos)) != std::string::npos)
            {
                // Verify ingredient start boundary (preceded by '(', ',' or ';', skipping spaces).
                size_t before = pos;
                while (before > 0 && lowerSeg[before - 1] == ' ') --before;
                const bool startOk = (before > 0) &&
                    (lowerSeg[before - 1] == '(' || lowerSeg[before - 1] == ',' || lowerSeg[before - 1] == ';');

                // Verify ingredient end boundary (end, ',', ')', ';', or " x<digit>").
                const size_t after = pos + needle.size();
                bool endOk = (after == lowerSeg.size()) ||
                             lowerSeg[after] == ',' || lowerSeg[after] == ')' || lowerSeg[after] == ';';
                if (!endOk && after + 2 < lowerSeg.size() &&
                    lowerSeg[after] == ' ' && lowerSeg[after + 1] == 'x' &&
                    lowerSeg[after + 2] >= '0' && lowerSeg[after + 2] <= '9')
                {
                    endOk = true;
                }

                if (startOk && endOk) return true;
                pos += 1;
            }
            return false;
        }

        bool IsSelfReferentialCraftSegment(const std::string& seg,
                                           const char* itemNameEn,
                                           const char* itemNamePtBr,
                                           const char* itemNameLoc)
        {
            const std::string lower = LowerAscii(TrimView(seg));
            if (!StartsWithCI(lower, "fabricar: ") && !StartsWithCI(lower, "craft: "))
                return false;
            const size_t paren = lower.find('(');
            if (paren == std::string::npos) return false;
            return IngredientMatchesName(lower, paren, itemNameEn) ||
                   IngredientMatchesName(lower, paren, itemNamePtBr) ||
                   IngredientMatchesName(lower, paren, itemNameLoc);
        }
    }

    std::string SelectTooltipSourceSegment(const std::string& rawSources,
                                           const char* itemNameEn,
                                           const char* itemNamePtBr,
                                           const char* itemNameLoc)
    {
        if (rawSources.empty()) return {};

        std::vector<std::string> segments;
        size_t pos = 0;
        while (pos <= rawSources.size())
        {
            const size_t sep = rawSources.find('|', pos);
            std::string seg = (sep == std::string::npos)
                ? rawSources.substr(pos)
                : rawSources.substr(pos, sep - pos);
            seg = TrimView(seg);
            if (!seg.empty()) segments.push_back(std::move(seg));
            if (sep == std::string::npos) break;
            pos = sep + 1;
        }
        if (segments.empty()) return {};
        if (segments.size() == 1) return segments[0];

        if (!IsSelfReferentialCraftSegment(segments[0], itemNameEn, itemNamePtBr, itemNameLoc))
            return segments[0];

        for (size_t i = 1; i < segments.size(); ++i)
        {
            if (!IsSelfReferentialCraftSegment(segments[i], itemNameEn, itemNamePtBr, itemNameLoc))
                return segments[i];
        }
        return segments[0];
    }

    std::vector<size_t> SelectWorldMapPins(std::vector<MapPinCandidate> candidates,
                                           float clusterRadiusPx,
                                           size_t maxVisible)
    {
        std::vector<size_t> selected;
        if (candidates.empty()) return selected;

        std::stable_sort(candidates.begin(), candidates.end(),
            [](const MapPinCandidate& a, const MapPinCandidate& b) {
                if (a.followed != b.followed) return a.followed > b.followed;
                if (a.distance != b.distance) return a.distance < b.distance;
                return a.index < b.index;
            });

        const float r = (clusterRadiusPx > 0.0f) ? clusterRadiusPx : 0.0f;
        const float r2 = r * r;
        std::unordered_set<uint32_t> seenKeys;
        seenKeys.reserve(candidates.size());

        struct Kept
        {
            uint32_t itemKey = 0;
            PinKind  kind    = PinKind::Custom;
            float    sx      = 0.0f;
            float    sy      = 0.0f;
        };
        std::vector<Kept> kept;
        kept.reserve(candidates.size());
        selected.reserve(candidates.size());

        for (const MapPinCandidate& c : candidates)
        {
            if (maxVisible > 0 && selected.size() >= maxVisible) break;

            // Single pin per non-zero itemKey (followed > closest). Distinct itemKey==0 chests stay separate.
            if (c.itemKey != 0)
            {
                if (seenKeys.find(c.itemKey) != seenKeys.end()) continue;
            }

            // Screen-space dedup/clustering for overlapping markers of the same kind/itemKey.
            // Followed pins are never dropped by dedup.
            if (!c.followed && r2 > 0.0f)
            {
                bool clustered = false;
                for (const Kept& k : kept)
                {
                    const bool sameGroup = (c.itemKey != 0 && k.itemKey == c.itemKey) || (k.kind == c.kind);
                    if (!sameGroup) continue;
                    const float dx = c.screenX - k.sx;
                    const float dy = c.screenY - k.sy;
                    if (dx * dx + dy * dy <= r2)
                    {
                        clustered = true;
                        break;
                    }
                }
                if (clustered) continue;
            }

            if (c.itemKey != 0) seenKeys.insert(c.itemKey);
            kept.push_back({ c.itemKey, c.kind, c.screenX, c.screenY });
            selected.push_back(c.index);
        }

        return selected;
    }

    StoragePanelRect ComputeStoragePanelRect(float displayW, float displayH, float scale,
                                             float savedNormX, float savedNormY,
                                             float savedNormW, float savedNormH)
    {
        StoragePanelRect r{};
        if (!std::isfinite(displayW) || !std::isfinite(displayH) || displayW <= 1.0f || displayH <= 1.0f)
            return r;

        const float sc = (std::isfinite(scale) && scale > 0.25f) ? scale : 1.0f;
        const float margin = 8.0f;
        const float maxW = std::max(1.0f, displayW - 2.0f * margin);
        const float maxH = std::max(1.0f, displayH - 2.0f * margin);
        const float minW = std::min(160.0f * sc, maxW);
        const float minH = std::min(180.0f * sc, maxH);

        const float defMinW = std::min(175.0f * sc, maxW);
        const float defMaxW = std::max(defMinW, std::min(270.0f * sc, maxW));
        const float defW = std::clamp(displayW * 0.110f, defMinW, defMaxW);
        const float defX = std::clamp(displayW * 0.576f, margin, std::max(margin, displayW - defW - margin));
        const float defY = std::clamp(displayH * 0.178f, margin, std::max(margin, displayH - std::min(120.0f, maxH)));
        const float defMaxH = std::max(minH, std::min(maxH, displayH - defY - 12.0f));
        const float defMinH = std::min(220.0f * sc, defMaxH);
        const float defH = std::clamp(displayH * 0.475f, defMinH, defMaxH);

        float w = (std::isfinite(savedNormW) && savedNormW >= 0.0f) ? (savedNormW * displayW) : defW;
        float h = (std::isfinite(savedNormH) && savedNormH >= 0.0f) ? (savedNormH * displayH) : defH;
        w = std::clamp(w, minW, maxW);
        h = std::clamp(h, minH, maxH);

        float x = (std::isfinite(savedNormX) && savedNormX >= 0.0f) ? (savedNormX * displayW) : defX;
        float y = (std::isfinite(savedNormY) && savedNormY >= 0.0f) ? (savedNormY * displayH) : defY;
        x = std::clamp(x, margin, std::max(margin, displayW - w - margin));
        y = std::clamp(y, margin, std::max(margin, displayH - h - margin));

        r.x = x;
        r.y = y;
        r.w = w;
        r.h = h;
        return r;
    }

    void NormalizeStoragePanelRect(float displayW, float displayH,
                                   float x, float y, float w, float h,
                                   float& outNormX, float& outNormY,
                                   float& outNormW, float& outNormH)
    {
        if (!std::isfinite(displayW) || !std::isfinite(displayH) || displayW <= 1.0f || displayH <= 1.0f)
        {
            outNormX = outNormY = outNormW = outNormH = -1.0f;
            return;
        }
        outNormX = std::isfinite(x) ? std::clamp(x / displayW, 0.0f, 1.0f) : -1.0f;
        outNormY = std::isfinite(y) ? std::clamp(y / displayH, 0.0f, 1.0f) : -1.0f;
        outNormW = std::isfinite(w) ? std::clamp(w / displayW, 0.05f, 1.0f) : -1.0f;
        outNormH = std::isfinite(h) ? std::clamp(h / displayH, 0.05f, 1.0f) : -1.0f;
    }

    std::string FormatElevationDelta(float targetY, float playerY, bool yTrusted)
    {
        if (!std::isfinite(targetY) || !std::isfinite(playerY)) return {};
        const float dy = targetY - playerY;
        if (std::fabs(dy) < 20.0f) return {};
        const long meters = std::lround(std::fabs(dy));
        char buf[40];
        if (dy >= 0.0f)
            std::snprintf(buf, sizeof buf, "%s\xE2\x96\xB2 +%ld m", yTrusted ? "" : "~", meters);
        else
            std::snprintf(buf, sizeof buf, "%s\xE2\x96\xBC -%ld m", yTrusted ? "" : "~", meters);
        return buf;
    }
}

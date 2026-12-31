#include "itemdb.h"

#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <mutex>
#include <unordered_map>

#include "log.h"
#include "paths.h"

namespace ml::ItemDb
{
    static std::vector<Item>                            g_items;
    static std::unordered_map<uint32_t, size_t>         g_byKey;
    static std::unordered_map<std::string, size_t>      g_byName;
    // Placed prefab basename -> item, for the housing-only items alone. See
    // the placed_prefab column in scripts/make_itemdb_tsv.py.
    static std::unordered_map<std::string, size_t>      g_byPlaced;
    static std::vector<int>                             g_byRow; // row -> index, -1 when absent
    static std::vector<std::pair<std::string, int>>     g_classes;
    static std::vector<std::pair<std::string, int>>     g_tags;
    static bool                                         g_loaded = false;
    static int                                          g_healCount = 0;
    static const char*                                  g_source = "none";

    static void Split(const std::string& line, std::vector<std::string>& out)
    {
        out.clear();
        size_t p = 0;
        while (true)
        {
            size_t t = line.find('\t', p);
            if (t == std::string::npos) { out.push_back(line.substr(p)); break; }
            out.push_back(line.substr(p, t - p));
            p = t + 1;
        }
    }

    bool Load()
    {
        std::string text;
        bool fromFile = false;
        if (!Paths::ReadDataText(L"CrimsonQoL.items.tsv", L"ML_ITEMS_TSV", text, &fromFile)) return false;
        g_source = fromFile ? "file next to the plugin" : "built into the plugin";

        std::map<std::string, int> classCount, tagCount;
        std::vector<std::string> cols;
        g_items.clear();
        g_byKey.clear();
        g_byName.clear();
        g_byPlaced.clear();
        int healCount = 0;
        size_t pos = 0;
        bool header = true, hasRow = false;
        int maxRow = -1;
        while (pos < text.size())
        {
            size_t nl = text.find('\n', pos);
            if (nl == std::string::npos) nl = text.size();
            std::string line = text.substr(pos, nl - pos);
            pos = nl + 1;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (header) { header = false; hasRow = line.rfind("row\t", 0) == 0; continue; }
            if (line.empty()) continue;
            Split(line, cols);
            size_t c = 0;
            Item it;
            if (hasRow) { if (cols.size() < 8) continue; it.row = atoi(cols[c++].c_str()); }
            else if (cols.size() < 7) continue;
            it.key       = static_cast<uint32_t>(strtoul(cols[c++].c_str(), nullptr, 10));
            it.stringKey = cols[c++];
            it.name      = cols[c++];
            it.klass     = cols[c++];
            it.tags      = " " + cols[c++] + " ";
            it.tier      = atoi(cols[c++].c_str());
            it.value     = cols[c].empty() ? -1 : atoll(cols[c].c_str());
            const std::string placed = c + 1 < cols.size() ? cols[c + 1] : std::string();
            it.heal      = c + 2 < cols.size() ? std::max(0, atoi(cols[c + 2].c_str())) : 0;
            if (c + 3 < cols.size() && !cols[c + 3].empty())
            {
                char* end = nullptr;
                const long long ms = strtoll(cols[c + 3].c_str(), &end, 10);
                if (end != cols[c + 3].c_str() && ms > 0 && ms < 1000000000000LL && ms <= INT_MAX)
                    it.maxStack = static_cast<int>(ms);
            }
            if (it.heal > 0) ++healCount;
            if (it.row > maxRow) maxRow = it.row;
            classCount[it.klass]++;
            size_t a = 1;
            while (a < it.tags.size())
            {
                size_t b = it.tags.find(' ', a);
                if (b == std::string::npos) break;
                if (b > a) tagCount[it.tags.substr(a, b - a)]++;
                a = b + 1;
            }
            g_byKey[it.key] = g_items.size();
            if (!it.stringKey.empty()) g_byName.emplace(it.stringKey, g_items.size());
            if (!placed.empty()) g_byPlaced.emplace(placed, g_items.size());
            g_items.push_back(std::move(it));
        }
        // X_Pack and X under one English name are a pack and its contents.
        // The table has three pairs, Cogwheel, Small Battery and Lubricant; the
        // copper and silver pouches end in _Pack too but hold no item of
        // their own name, so they get no twin.
        for (Item& pack : g_items)
        {
            const std::string& k = pack.stringKey;
            if (k.size() <= 5 || k.compare(k.size() - 5, 5, "_Pack") != 0) continue;
            auto base = g_byName.find(k.substr(0, k.size() - 5));
            if (base == g_byName.end()) continue;
            Item& held = g_items[base->second];
            if (held.name.empty() || held.name != pack.name) continue;
            pack.twin = held.key;
            held.twin = pack.key;
        }
        g_byRow.assign(maxRow >= 0 ? static_cast<size_t>(maxRow) + 1 : 0, -1);
        for (size_t i = 0; i < g_items.size(); ++i)
            if (g_items[i].row >= 0) g_byRow[g_items[i].row] = static_cast<int>(i);
        g_classes.assign(classCount.begin(), classCount.end());
        std::sort(g_classes.begin(), g_classes.end(), [](const auto& x, const auto& y) { return x.second != y.second ? x.second > y.second : x.first < y.first; });
        g_tags.assign(tagCount.begin(), tagCount.end());
        g_healCount = healCount;
        g_loaded = !g_items.empty();
        if (g_loaded && !hasRow)
            LOG_ERR("CrimsonQoL.items.tsv has no row column; regenerate it with scripts/make_itemdb_tsv.py. Items will be matched by name only.");
        return g_loaded;
    }

    bool Loaded() { return g_loaded; }
    const char* Source() { return g_source; }
    int  Count()  { return static_cast<int>(g_items.size()); }
    int  RowCount() { return static_cast<int>(g_byRow.size()); }
    int  HealCount() { return g_healCount; }

    const Item* Find(uint32_t key)
    {
        auto it = g_byKey.find(key);
        return it == g_byKey.end() ? nullptr : &g_items[it->second];
    }

    // Published once and never freed, so a reader on another thread never
    // sees it change under it. liveAt / liveRowOf distinguish live-verified
    // rows from shipped fallbacks (g_byRow) so any real live key can replace
    // a stale fallback while empty/stale probes never regress verified rows.
    struct Live
    {
        std::vector<int>     itemAt;
        std::vector<uint8_t> liveAt;
        std::vector<int>     rowOf;
        std::vector<uint8_t> liveRowOf;
        int readable = 0;
        int verified = 0;
    };
    static std::atomic<const Live*> g_live{ nullptr };
    static std::mutex g_liveMu;
    static std::vector<std::unique_ptr<Live>> g_livePool;

    const Item* ByRow(int row)
    {
        if (row < 0) return nullptr;
        if (const Live* live = g_live.load(std::memory_order_acquire))
            if (static_cast<size_t>(row) < live->itemAt.size())
            {
                const int i = live->itemAt[row];
                return i < 0 ? nullptr : &g_items[i];
            }
        if (static_cast<size_t>(row) >= g_byRow.size() || g_byRow[row] < 0) return nullptr;
        return &g_items[g_byRow[row]];
    }

    LiveRows SetLiveRows(const std::vector<std::string>& keyByRow)
    {
        std::lock_guard<std::mutex> lk(g_liveMu);
        LiveRows s;
        const Live* prev = g_live.load(std::memory_order_acquire);
        auto next = std::make_unique<Live>();
        const size_t nRows = prev ? std::max(prev->itemAt.size(), keyByRow.size()) : keyByRow.size();
        next->itemAt.assign(nRows, -1);
        next->liveAt.assign(nRows, 0);
        next->rowOf.assign(g_items.size(), -1);
        next->liveRowOf.assign(g_items.size(), 0);
        if (prev)
        {
            for (size_t r = 0; r < prev->itemAt.size(); ++r)
            {
                next->itemAt[r] = prev->itemAt[r];
                next->liveAt[r] = prev->liveAt[r];
            }
            const size_t nItems = std::min(prev->rowOf.size(), next->rowOf.size());
            for (size_t i = 0; i < nItems; ++i)
            {
                next->rowOf[i] = prev->rowOf[i];
                next->liveRowOf[i] = prev->liveRowOf[i];
            }
        }
        bool changed = (prev == nullptr) || (nRows != prev->itemAt.size());
        for (size_t row = 0; row < keyByRow.size(); ++row)
        {
            const std::string& key = keyByRow[row];
            if (key.empty())
            {
                if (!next->liveAt[row] && next->itemAt[row] < 0 && row < g_byRow.size())
                    next->itemAt[row] = g_byRow[row];
                continue;
            }
            ++s.readable;
            auto it = g_byName.find(key);
            if (it == g_byName.end())
            {
                ++s.unknown;
                // A live key not in our table still supersedes any shipped fallback at this row.
                if (!next->liveAt[row] || next->itemAt[row] >= 0)
                {
                    const int oldIdx = next->itemAt[row];
                    if (oldIdx >= 0 && next->rowOf[oldIdx] == static_cast<int>(row))
                    {
                        next->rowOf[oldIdx] = -1;
                        next->liveRowOf[oldIdx] = 0;
                    }
                    next->itemAt[row] = -1;
                    next->liveAt[row] = 1;
                    changed = true;
                }
                continue;
            }
            const int idx = static_cast<int>(it->second);
            const bool wasLive = next->liveAt[row] != 0;
            const int prevIdx = next->itemAt[row];
            if (!wasLive || prevIdx != idx)
            {
                if (prevIdx >= 0 && prevIdx != idx && next->rowOf[prevIdx] == static_cast<int>(row))
                {
                    next->rowOf[prevIdx] = -1;
                    next->liveRowOf[prevIdx] = 0;
                }
                next->itemAt[row] = idx;
                next->liveAt[row] = 1;
                changed = true;
                if (prev) ++s.added;
            }
            if (!next->liveRowOf[it->second] || next->rowOf[it->second] != static_cast<int>(row))
            {
                next->rowOf[it->second] = static_cast<int>(row);
                next->liveRowOf[it->second] = 1;
                changed = true;
                if (prev && wasLive && prevIdx == idx) ++s.added;
            }
            if (g_items[it->second].row == static_cast<int>(row)) ++s.sameRow;
            else ++s.byKey;
        }
        // An item whose row was unreadable keeps the shipped row, but only
        // where no live-verified row has taken that number for another item.
        for (size_t i = 0; i < g_items.size(); ++i)
        {
            const int r = g_items[i].row;
            if (next->liveRowOf[i] || next->rowOf[i] >= 0 || r < 0) continue;
            if (static_cast<size_t>(r) >= next->itemAt.size() ||
                (!next->liveAt[r] && next->itemAt[r] == static_cast<int>(i)))
                next->rowOf[i] = r;
        }
        int verified = 0;
        for (uint8_t v : next->liveAt) if (v) ++verified;
        next->verified = verified;
        next->readable = prev ? std::max(prev->readable, s.readable) : s.readable;
        if (prev && !changed)
            return s;
        const Live* published = next.get();
        g_livePool.push_back(std::move(next));
        g_live.store(published, std::memory_order_release);
        return s;
    }

    const Item* BindLiveRow(int row, const char* stringKey)
    {
        if (!stringKey || !*stringKey) return nullptr;
        auto it = g_byName.find(stringKey);
        if (it == g_byName.end()) return nullptr;
        const int idx = static_cast<int>(it->second);
        const Item* item = &g_items[idx];
        if (row < 0 || row >= 0x10000) return item;

        std::lock_guard<std::mutex> lk(g_liveMu);
        const Live* prev = g_live.load(std::memory_order_acquire);
        if (prev && static_cast<size_t>(row) < prev->itemAt.size() &&
            prev->liveAt[row] && prev->itemAt[row] == idx &&
            prev->liveRowOf[idx] && prev->rowOf[idx] == row)
            return item;

        auto next = std::make_unique<Live>();
        const size_t minRows = std::max(static_cast<size_t>(row) + 1, g_byRow.size());
        const size_t nRows = prev ? std::max(prev->itemAt.size(), minRows) : minRows;
        next->itemAt.assign(nRows, -1);
        next->liveAt.assign(nRows, 0);
        next->rowOf.assign(g_items.size(), -1);
        next->liveRowOf.assign(g_items.size(), 0);
        if (prev)
        {
            for (size_t r = 0; r < prev->itemAt.size(); ++r)
            {
                next->itemAt[r] = prev->itemAt[r];
                next->liveAt[r] = prev->liveAt[r];
            }
            const size_t nItems = std::min(prev->rowOf.size(), next->rowOf.size());
            for (size_t i = 0; i < nItems; ++i)
            {
                next->rowOf[i] = prev->rowOf[i];
                next->liveRowOf[i] = prev->liveRowOf[i];
            }
            next->readable = prev->readable;
            next->verified = prev->verified;
        }
        else
        {
            for (size_t r = 0; r < g_byRow.size(); ++r) next->itemAt[r] = g_byRow[r];
            for (size_t i = 0; i < g_items.size(); ++i)
                if (g_items[i].row >= 0) next->rowOf[i] = g_items[i].row;
        }
        const bool wasLive = next->liveAt[row] != 0;
        const int prevIdx = next->itemAt[row];
        if (prevIdx >= 0 && prevIdx != idx && next->rowOf[prevIdx] == row)
        {
            next->rowOf[prevIdx] = -1;
            next->liveRowOf[prevIdx] = 0;
        }
        next->itemAt[row] = idx;
        next->liveAt[row] = 1;
        if (!wasLive)
        {
            ++next->verified;
            ++next->readable;
        }
        next->rowOf[idx] = row;
        next->liveRowOf[idx] = 1;
        const Live* published = next.get();
        g_livePool.push_back(std::move(next));
        g_live.store(published, std::memory_order_release);
        return item;
    }

    bool HasLiveRows() { return g_live.load(std::memory_order_acquire) != nullptr; }

    bool IsRowLiveVerified(int row)
    {
        if (row < 0) return false;
        const Live* live = g_live.load(std::memory_order_acquire);
        return live && static_cast<size_t>(row) < live->liveAt.size() && live->liveAt[row] != 0;
    }

    bool AllRowsLiveVerified(size_t count)
    {
        if (count == 0) return true;
        const Live* live = g_live.load(std::memory_order_acquire);
        if (!live || live->liveAt.size() < count) return false;
        if (static_cast<size_t>(live->verified) < count) return false;
        for (size_t r = 0; r < count; ++r)
            if (!live->liveAt[r]) return false;
        return true;
    }

    int LiveSnapshotCount()
    {
        std::lock_guard<std::mutex> lk(g_liveMu);
        return static_cast<int>(g_livePool.size());
    }

    int GameRow(const Item& item)
    {
        const Live* live = g_live.load(std::memory_order_acquire);
        if (!live || g_items.empty() || &item < g_items.data() || &item >= g_items.data() + g_items.size()) return item.row;
        return live->rowOf[static_cast<size_t>(&item - g_items.data())];
    }

    const Item* ByStringKey(const char* stringKey)
    {
        if (!stringKey || !*stringKey) return nullptr;
        auto it = g_byName.find(stringKey);
        return it == g_byName.end() ? nullptr : &g_items[it->second];
    }

    const Item* ByPlacedPrefab(const std::string& prefabKey)
    {
        if (prefabKey.empty()) return nullptr;
        auto it = g_byPlaced.find(prefabKey);
        return it == g_byPlaced.end() ? nullptr : &g_items[it->second];
    }

    int PlacedCount() { return static_cast<int>(g_byPlaced.size()); }

    const std::vector<Item>& All() { return g_items; }
    const std::vector<std::pair<std::string, int>>& Classes() { return g_classes; }
    const std::vector<std::pair<std::string, int>>& Tags() { return g_tags; }
}

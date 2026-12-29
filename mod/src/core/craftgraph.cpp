#include "core/craftgraph.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <set>

#include "core/checklist.h"
#include "core/itemdb.h"
#include "core/locpack.h"
#include "core/text.h"

namespace ml
{
namespace CraftGraph
{
    namespace
    {
        struct Ctx
        {
            const RecipesFn* recipes = nullptr;
            const HaveFn*    have    = nullptr;
            const NameFn*    nameOf  = nullptr;
            Limits           limits;
            int              nodes   = 0;
            bool             cycleHit = false;
            bool             truncated = false;
        };

        using Stock = std::map<std::string, long long>; // "k:<key>" / "t:<tag>" -> remaining

        std::string StockId(const Recipes::Ingredient& ing)
        {
            if (ing.key == 0 || !ing.tagSpec.empty()) return "t:" + ing.tagSpec + "#" + ing.name;
            return "k:" + std::to_string(ing.key);
        }

        long long TakeStock(Ctx& c, Stock& stock, const Recipes::Ingredient& ing, long long need)
        {
            const std::string id = StockId(ing);
            auto it = stock.find(id);
            if (it == stock.end())
            {
                long long h = (*c.have) ? (*c.have)(ing) : 0;
                if (h < 0) h = 0;
                it = stock.emplace(id, h).first;
            }
            const long long use = std::min(need, it->second);
            it->second -= use;
            return use;
        }

        const Recipes::Parsed* Pick(const std::vector<Recipes::Parsed>& list, int idx)
        {
            return (idx >= 0 && idx < static_cast<int>(list.size())) ? &list[idx] : nullptr;
        }

        Node Expand(Ctx& c, const Recipes::Ingredient& ing, long long need, Stock& stock,
                    std::set<uint32_t>& path, int depth);

        // Expands every ingredient of `rec` for `times` crafts. Returns total missing raw units.
        long long ExpandRecipe(Ctx& c, const Recipes::Parsed& rec, long long times, Stock& stock,
                               std::set<uint32_t>& path, int depth, std::vector<Node>* out)
        {
            long long missing = 0;
            for (const Recipes::Ingredient& ing : rec.ings)
            {
                const long long n = static_cast<long long>(std::max(1, ing.need)) * times;
                Node child = Expand(c, ing, n, stock, path, depth);
                std::vector<const Node*> stack{ &child };
                while (!stack.empty())
                {
                    const Node* nd = stack.back(); stack.pop_back();
                    if (!nd->crafted) missing += nd->need - nd->fromStock;
                    for (const Node& ch : nd->children) stack.push_back(&ch);
                }
                if (out) out->push_back(std::move(child));
            }
            return missing;
        }

        // Chooses the alternative with fewest missing raw units (ties: lowest index).
        int ChooseRecipe(Ctx& c, const std::vector<Recipes::Parsed>& list, long long times, const Stock& stock,
                         std::set<uint32_t>& path, int depth)
        {
            int best = -1;
            long long bestMissing = 0;
            for (int i = 0; i < static_cast<int>(list.size()); ++i)
            {
                if (list[i].ings.empty()) continue;
                if (best < 0 && list.size() == 1) return i;
                Stock trial = stock;
                const int savedNodes = c.nodes;
                const bool savedCycle = c.cycleHit, savedTrunc = c.truncated;
                const long long m = ExpandRecipe(c, list[i], times, trial, path, depth, nullptr);
                c.nodes = savedNodes; c.cycleHit = savedCycle; c.truncated = savedTrunc;
                if (best < 0 || m < bestMissing) { best = i; bestMissing = m; }
            }
            return best;
        }

        Node Expand(Ctx& c, const Recipes::Ingredient& ing, long long need, Stock& stock,
                    std::set<uint32_t>& path, int depth)
        {
            Node n;
            n.key = ing.key;
            n.tagSpec = ing.tagSpec;
            n.name = ing.name;
            if (n.name.empty() && ing.key && *c.nameOf) n.name = (*c.nameOf)(ing.key);
            n.need = need;
            ++c.nodes;

            n.fromStock = TakeStock(c, stock, ing, need);
            const long long remaining = need - n.fromStock;
            if (remaining <= 0) return n;

            if (ing.key == 0 || !ing.tagSpec.empty() || !*c.recipes) return n; // raw / generic tag
            const std::vector<Recipes::Parsed>* list = (*c.recipes)(ing.key);
            if (!list || list->empty()) return n;

            if (path.count(ing.key)) { n.cycleCut = true; c.cycleHit = true; return n; }
            if (depth >= c.limits.maxDepth || c.nodes >= c.limits.maxNodes)
            {
                n.depthCut = true; c.truncated = true; return n;
            }

            path.insert(ing.key);
            const int idx = ChooseRecipe(c, *list, remaining, stock, path, depth + 1);
            if (const Recipes::Parsed* rec = Pick(*list, idx))
            {
                n.crafted = true;
                n.recipeIndex = idx;
                n.station = rec->station;
                n.toCraft = remaining;
                ExpandRecipe(c, *rec, remaining, stock, path, depth + 1, &n.children);
            }
            path.erase(ing.key);
            return n;
        }

        void Collect(const Node& n, std::map<std::pair<uint32_t, std::string>, RawNeed>& acc, std::vector<std::string>& stations)
        {
            if (n.crafted)
            {
                if (!n.station.empty() && std::find(stations.begin(), stations.end(), n.station) == stations.end())
                    stations.push_back(n.station);
            }
            else
            {
                RawNeed& r = acc[{ n.key, n.key ? std::string() : (n.tagSpec.empty() ? n.name : n.tagSpec) }];
                r.key = n.key;
                if (r.name.empty()) r.name = n.name;
                r.tagSpec = n.tagSpec;
                r.need += n.need;
                r.missing += n.need - n.fromStock;
            }
            for (const Node& ch : n.children) Collect(ch, acc, stations);
        }
    }

    Result Build(uint32_t productKey, int quantity, const RecipesFn& recipes, const HaveFn& have,
                 const NameFn& nameOf, const Limits& limits)
    {
        Result res;
        Ctx c;
        c.recipes = &recipes; c.have = &have; c.nameOf = &nameOf; c.limits = limits;

        res.root.key = productKey;
        res.root.need = std::max(1, quantity);
        if (productKey && nameOf) res.root.name = nameOf(productKey);

        const std::vector<Recipes::Parsed>* list = recipes ? recipes(productKey) : nullptr;
        if (!list || list->empty()) return res;

        Stock stock;
        std::set<uint32_t> path{ productKey };
        const long long times = res.root.need;
        const int idx = ChooseRecipe(c, *list, times, stock, path, 1);
        const Recipes::Parsed* rec = Pick(*list, idx);
        if (!rec) return res;

        res.hasRecipe = true;
        res.root.crafted = true;
        res.root.recipeIndex = idx;
        res.root.station = rec->station;
        res.root.toCraft = times;
        ExpandRecipe(c, *rec, times, stock, path, 1, &res.root.children);

        std::map<std::pair<uint32_t, std::string>, RawNeed> acc;
        Collect(res.root, acc, res.stations);
        for (auto& kv : acc)
        {
            if (!limits.includeSatisfied && kv.second.missing <= 0) continue;
            res.totalMissing += kv.second.missing;
            res.raw.push_back(std::move(kv.second));
        }
        res.cycleHit = c.cycleHit;
        res.truncated = c.truncated;
        return res;
    }

    namespace
    {
        std::string ResolveLiveItemName(uint32_t key)
        {
            if (!key) return std::string();
            std::string loc = LocPack::CopyItemName(key);
            if (!loc.empty()) return loc;
            const char* lang = Text::Language();
            if (lang && _strnicmp(lang, "pt", 2) == 0)
            {
                const std::string& pt = Checklist::PtBrName(key);
                if (!pt.empty()) return pt;
            }
            if (const Item* it = ItemDb::Find(key)) return it->name;
            return std::string();
        }
    }

    Result BuildLive(uint32_t productKey, int quantity, const Limits& limits)
    {
        Recipes::BuildIndex();
        const RecipesFn recipes = [](uint32_t key) -> const std::vector<Recipes::Parsed>* {
            const Recipes::Entry* e = Recipes::Find(key);
            return e ? &e->parsed : nullptr;
        };
        const HaveFn have = [](const Recipes::Ingredient& i) -> long long {
            if (!i.tagSpec.empty()) return Checklist::TagCount(i.tagSpec);
            return i.key ? Checklist::BagCount(i.key) : 0;
        };
        const NameFn nameOf = [](uint32_t key) -> std::string {
            return ResolveLiveItemName(key);
        };
        return Build(productKey, quantity, recipes, have, nameOf, limits);
    }

    std::vector<RawNeed> BuildBatchLive(const std::vector<std::pair<uint32_t, int>>& targets,
                                        const Limits& limits)
    {
        Recipes::BuildIndex();
        const RecipesFn recipes = [](uint32_t key) -> const std::vector<Recipes::Parsed>* {
            const Recipes::Entry* e = Recipes::Find(key);
            return e ? &e->parsed : nullptr;
        };
        const HaveFn have = [](const Recipes::Ingredient& i) -> long long {
            if (!i.tagSpec.empty()) return Checklist::TagCount(i.tagSpec);
            return i.key ? Checklist::BagCount(i.key) : 0;
        };

        const NameFn nameOf = [](uint32_t key) -> std::string {
            return ResolveLiveItemName(key);
        };

        Ctx c;
        c.recipes = &recipes; c.have = &have; c.nameOf = &nameOf; c.limits = limits;
        Stock stock;
        std::map<std::pair<uint32_t, std::string>, RawNeed> acc;
        std::vector<std::string> stations;

        for (const auto& t : targets)
        {
            const uint32_t productKey = t.first;
            if (!productKey) continue;
            const std::vector<Recipes::Parsed>* list = recipes(productKey);
            if (!list || list->empty()) continue;

            std::set<uint32_t> path{ productKey };
            const long long times = std::max(1, t.second);
            const int idx = ChooseRecipe(c, *list, times, stock, path, 1);
            const Recipes::Parsed* rec = Pick(*list, idx);
            if (!rec) continue;

            Node root;
            root.key = productKey;
            root.need = times;
            root.crafted = true;
            root.recipeIndex = idx;
            root.station = rec->station;
            root.toCraft = times;
            ExpandRecipe(c, *rec, times, stock, path, 1, &root.children);
            Collect(root, acc, stations);
        }

        std::vector<RawNeed> raw;
        raw.reserve(acc.size());
        for (auto& kv : acc)
        {
            if (!limits.includeSatisfied && kv.second.missing <= 0) continue;
            raw.push_back(std::move(kv.second));
        }
        return raw;
    }
}
}

#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "core/recipes.h"

namespace ml
{
    // Recursive crafting graph (Phase 2A). Pure: recipes and stock come in through
    // callbacks, so it is unit-testable without the game or the item database.
    //
    // - Cycles (A needs B needs A) are cut: the repeated item is treated as a raw material.
    // - When an item has several recipes, the one with the fewest missing raw units wins;
    //   ties go to the lowest index, so the result is deterministic.
    // - Stock is shared across the whole tree (the same 5 Wood is never counted twice).
    // - Each craft is assumed to yield one unit of its product.
    namespace CraftGraph
    {
        struct Node
        {
            uint32_t    key = 0;
            std::string name;
            std::string tagSpec;       // generic category ingredient (never expanded)
            std::string station;       // chosen recipe station (crafted nodes only)
            int         recipeIndex = -1;
            long long   need    = 0;   // units required at this node
            long long   fromStock = 0; // covered by what the player already has
            long long   toCraft = 0;   // units that must be crafted (need - fromStock) when crafted
            bool        crafted = false;   // expanded through a recipe
            bool        cycleCut = false;  // would have been expanded but is an ancestor
            bool        depthCut = false;
            std::vector<Node> children;

            long long Missing() const { return crafted ? 0 : (need - fromStock); }
        };

        struct RawNeed
        {
            uint32_t    key = 0;
            std::string name;
            std::string tagSpec;
            long long   need    = 0; // total required across the tree
            long long   missing = 0; // still to collect
        };

        struct Result
        {
            Node                 root;
            std::vector<RawNeed> raw;       // consolidated, only missing > 0, sorted (key, tagSpec)
            std::vector<std::string> stations; // stations of the chosen recipes, root first, unique
            bool                 hasRecipe = false;
            bool                 cycleHit  = false;
            bool                 truncated = false; // node budget / depth reached
            long long            totalMissing = 0;
            bool Ready() const { return hasRecipe && totalMissing == 0; }
        };

        using RecipesFn = std::function<const std::vector<Recipes::Parsed>*(uint32_t key)>;
        using HaveFn    = std::function<long long(const Recipes::Ingredient&)>;
        using NameFn    = std::function<std::string(uint32_t key)>;

        struct Limits
        {
            int  maxDepth = 6;
            int  maxNodes = 600;
            bool includeSatisfied = false; // when true, raw keeps leaf needs even if missing == 0
        };

        Result Build(uint32_t productKey, int quantity, const RecipesFn& recipes, const HaveFn& have,
                     const NameFn& nameOf = nullptr, const Limits& limits = Limits{});

        // Convenience bindings to Recipes::Find / Checklist::BagCount / Checklist::TagCount.
        Result BuildLive(uint32_t productKey, int quantity, const Limits& limits = Limits{});

        // Aggregates raw needs across multiple (productKey, quantity) goals sharing one live stock pool.
        std::vector<RawNeed> BuildBatchLive(const std::vector<std::pair<uint32_t, int>>& targets,
                                            const Limits& limits = Limits{});
    }
}

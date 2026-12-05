#pragma once
#include <functional>
#include <string>

#include "core/checklist.h"

namespace ml
{
    // Pure helpers behind the Set Tracker tab (MasterLooter.itemsets.tsv).
    namespace SetTracker
    {
        enum class Filter { All = 0, InProgress, Complete };

        struct Progress
        {
            int owned = 0;
            int total = 0;
            bool  Complete()   const { return total > 0 && owned >= total; }
            bool  InProgress() const { return owned > 0 && owned < total; } // started, not finished
            float Fraction()   const { return total > 0 ? static_cast<float>(owned) / static_cast<float>(total) : 0.0f; }
        };

        inline Progress Compute(const Checklist::ItemSetEntry& set, const std::function<bool(uint32_t)>& isOwned)
        {
            Progress p;
            p.total = static_cast<int>(set.itemKeys.size());
            for (uint32_t k : set.itemKeys)
                if (isOwned && isOwned(k)) ++p.owned;
            return p;
        }

        inline bool PassesFilter(const Progress& p, Filter f)
        {
            switch (f)
            {
            case Filter::InProgress: return p.InProgress();
            case Filter::Complete:   return p.Complete();
            default:                 return true;
            }
        }

        // `foldedQuery` must already be lower-cased / accent-folded with the same `fold`.
        inline bool MatchesQuery(const Checklist::ItemSetEntry& set, const std::string& foldedQuery,
                                 const std::function<std::string(const std::string&)>& fold)
        {
            if (foldedQuery.empty()) return true;
            auto has = [&](const std::string& s) { return !s.empty() && fold(s).find(foldedQuery) != std::string::npos; };
            return has(set.namePtBr) || has(set.effectPtBr) || has(set.setKey);
        }
    }
}

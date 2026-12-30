#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ml
{
    struct Item;

    // Recipe index + real-time craft profit scanner.
    //
    // Recipes come from the "Fabricar: ..." / "Craft: ..." segments of
    // MasterLooter.itemsources.tsv. Ingredients are kept as (key | tagSpec, need)
    // so Phase 2 can expand an ingredient that is itself craftable (Ingredient::key
    // can be looked up again with Recipes::Find).
    namespace Recipes
    {
        struct Ingredient
        {
            uint32_t    key = 0;
            std::string name;
            std::string tagSpec; // non-empty when matching generic category tags (Meat, Vegetable, ...)
            int         need = 1;
        };

        struct Parsed
        {
            std::string             station;
            std::string             note; // optional "[Missao: ...]" suffix
            std::vector<Ingredient> ings;
        };

        // --- text helpers shared with the UI ---------------------------------
        std::string TranslateDisplay(std::string text);
        std::string TranslateItemNameEn(const std::string& enName);
        std::string TranslateCraftBody(const std::string& rawBody);
        std::string TranslateItemListBody(const std::string& rawBody, bool stripTrailingParen);
        std::string TranslateNodeMissionList(const std::string& rawBody);
        uint32_t    FindItemKeyByName(const std::string& rawName);
        std::string ExtractCraftRecipe(uint32_t key); // joined "station (ingredients) ; ..." or empty
        std::vector<Parsed> Parse(const std::string& fullRec);

        // --- pure evaluation (no globals: unit-testable) ---------------------
        struct Evaluation
        {
            int       craftable    = 0;     // units that can be crafted right now
            long long costPerUnit  = 0;     // sum(ingredient list price * need), known prices only
            long long profitPerUnit = 0;    // product list price - costPerUnit
            bool      partialCost  = false; // an ingredient has no list price / is a generic tag
            bool      hasIngredients = false;
        };
        using CountFn = std::function<long long(const Ingredient&)>;
        using ValueFn = std::function<long long(uint32_t key)>; // list price, <= 0 when unknown
        Evaluation Evaluate(const Parsed& recipe, long long productValue, const CountFn& have, const ValueFn& value);

        // --- index (built once after the async boot finishes) ----------------
        enum StationBit : uint8_t
        {
            kStationForge     = 1 << 0,
            kStationKuku      = 1 << 1,
            kStationAlchemy   = 1 << 2,
            kStationCarpentry = 1 << 3,
        };
        struct Entry
        {
            uint32_t            key = 0;
            std::string         recipes;   // joined string (as shown in the UI)
            std::string         loRecipes; // lower-cased + accent-folded for instant search
            uint8_t             stationMask = 0; // language-independent StationBit flags
            bool                isGear = false;
            std::vector<Parsed> parsed;
        };
        void BuildIndex();            // idempotent; rebuilt when the catalog size changes
        bool IndexReady();
        uint64_t IndexGeneration();
        const std::vector<Entry>& Entries();
        const Entry* Find(uint32_t productKey);
        const std::vector<uint32_t>& UsedByIngredient(uint32_t ingKey);
        void GearCraftStats(int* outOwned, int* outTotal);

        // Live-count evaluation helpers (reads Checklist::BagCount / TagCount directly).
        bool EvaluateParsedLive(const std::vector<Parsed>& parsed, long long productValue, Evaluation* outBest);
        bool EvaluateLive(uint32_t productKey, Evaluation* outBest);

        // --- memoized profit scan --------------------------------------------
        struct ProfitRow
        {
            uint32_t  key = 0;
            int       craftableCount = 0;
            long long profitPerUnit  = 0;
            long long profitTotal    = 0; // profitPerUnit * craftableCount
            long long productValue   = 0;
            long long costPerUnit    = 0;
            bool      partialCost    = false;
        };
        // Sorted by profitPerUnit desc (ties: profitTotal desc, key asc). Recomputed only when
        // Checklist::Version() (or the index) changes, never per frame.
        const std::vector<ProfitRow>& ProfitScan();
        const ProfitRow* ProfitFor(uint32_t productKey);
        // How many times the scan has actually been recomputed (diagnostics / tests).
        uint64_t ScanGeneration();

        // Builds the sorted rows from arbitrary data: used by ProfitScan and tests.
        std::vector<ProfitRow> ComputeProfitRows(const std::vector<Entry>& entries,
                                                 const std::function<long long(uint32_t)>& productValue,
                                                 const CountFn& have, const ValueFn& value);
    }
}

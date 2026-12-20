/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// price_search.cpp
//
// RAM mapper, step 2: price search and lower bounds.
// Method: Lagrangian relaxation with a subgradient-like price update
// (M. L. Fisher, Management Science, 1981; see the report).

#include "price_search.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace ram_mapper {

namespace {

const double kPriceStepShrink = 0.97;  // the price step shrinks by this factor every round
const double kMinPrice = 1e-9;         // no price drops to zero
const double kProofTolerance = 1e-7;   // a proof must win by this much (times the target)
const double kBoundSlack = 1e-6;       // rounding slack when a bound in tiles is rounded up

// Which resources exist on the architecture.
typedef std::array<bool, kNumResources> ActiveResources;

// What the price search keeps between rounds.
struct PriceSearchState {
    const CircuitProblem* problem = nullptr;
    PriceSearchResult result;
    bool first = true;          // no prices tried yet
    double bestGuideBound = 0;  // best bound among the prices that may guide the repair step
    Plan current;               // the plan chosen at the last prices
    PerResource need{};         // its tiles per resource (fractions)
};

// Add the tiles that `option` asks for to `need`.
void addTileNeed(PerResource& need, const Option& option) {
    need[kLogicResource] += option.tilesLogic;
    need[kLutramResource] += option.tilesLutram;
    need[bramResource(option.type)] += option.tilesBram;
    for (int r = 0; r < kNumResources; ++r) need[r] += option.extraTiles[r];
}

// The cheapest option of one list at these prices, and the smallest bound
// cost of any option of the list (see Option::boundTilesBram).
void findCheapest(const std::vector<Option>& options, const PerResource& price, int& cheapest, double& cheapestBound) {
    double bestCost = 0;
    for (int j = 0; j < static_cast<int>(options.size()); ++j) {
        const Option& option = options[j];
        double cost = pricedTiles(price, option);
        double boundCost = cost - price[bramResource(option.type)] * (option.tilesBram - option.boundTilesBram);
        if (j == 0 || cost < bestCost) {
            cheapest = j;
            bestCost = cost;
        }
        if (j == 0 || boundCost < cheapestBound) cheapestBound = boundCost;
    }
}

// Every piece takes its cheapest option at these prices; this fills `plan`
// and `need` (tiles per resource). Returns the smallest priced tile total
// that any mapping could have at these prices.
double choosePlanAtPrices(const CircuitProblem& problem, const PerResource& price, Plan& plan, PerResource& need) {
    need = PerResource{};
    need[kLogicResource] = static_cast<double>(problem.circuit->logicBlocks);
    double smallestTotal = price[kLogicResource] * problem.circuit->logicBlocks;
    // Equal pieces have one option list together, so the cheapest option is
    // looked up once per list.
    size_t listCount = problem.optionLists.size();
    std::vector<int> cheapest(listCount, 0);
    std::vector<double> cheapestBoundCost(listCount, 0);
    for (size_t list = 0; list < listCount; ++list) {
        findCheapest(problem.optionLists[list], price, cheapest[list], cheapestBoundCost[list]);
    }
    plan.choice.resize(problem.pieces.size());
    for (size_t i = 0; i < problem.pieces.size(); ++i) {
        int list = problem.listOf[i];
        plan.choice[i] = cheapest[list];
        smallestTotal += cheapestBoundCost[list];
        addTileNeed(need, problem.optionLists[list][cheapest[list]]);
    }
    finishPlan(problem, plan);
    return smallestTotal;
}

// The checker rounds the LUTRAM tile need down, so a bound in tiles gives up
// to one LUTRAM-priced tile back.
double lutramRoundingSlack(const Architecture& arch, const PerResource& price) {
    if (arch.lutramType < 0) return 0;
    const RamType& lutram = arch.types[arch.lutramType];
    bool roundsDown = lutram.logicBlocksPerGroup % lutram.ramsPerGroup != 0;
    return roundsDown ? price[kLutramResource] : 0;
}

// Resources that exist on this architecture.
ActiveResources activeResources(const Architecture& arch) {
    ActiveResources active{};
    active[kLogicResource] = true;
    for (int typeIndex = 0; typeIndex < static_cast<int>(arch.types.size()); ++typeIndex) {
        active[arch.types[typeIndex].isLutram ? kLutramResource : bramResource(typeIndex)] = true;
    }
    return active;
}

// The same price for every resource that exists; the prices add up to 1.
PerResource evenPrices(const ActiveResources& active) {
    int activeCount = static_cast<int>(std::count(active.begin(), active.end(), true));
    PerResource price{};
    for (int r = 0; r < kNumResources; ++r) price[r] = active[r] ? 1.0 / activeCount : 0.0;
    return price;
}

// Multiply each price by exp(push), then scale the prices to add up to 1.
void pushPrices(PerResource& price, const PerResource& push, const ActiveResources& active) {
    double total = 0;
    for (int r = 0; r < kNumResources; ++r) {
        if (!active[r]) continue;
        price[r] = std::max(price[r] * std::exp(push[r]), kMinPrice);
        total += price[r];
    }
    for (int r = 0; r < kNumResources; ++r) price[r] /= total;
}

// Price search: the push for each price, in proportion to how far its
// resource's need is below the largest need (the largest need gets none).
PerResource pushTowardLargestNeed(const PerResource& need, double step) {
    double largestNeed = *std::max_element(need.begin(), need.end());
    PerResource push{};
    for (int r = 0; r < kNumResources; ++r) push[r] = step * (need[r] / largestNeed - 1.0);
    return push;
}

// Try one set of prices: choose the plan at these prices, and keep the best
// bound and the best plan. `asGuide`: these prices may be kept to guide the
// repair step later.
void tryPrices(PriceSearchState& state, const PerResource& price, bool asGuide) {
    const CircuitProblem& problem = *state.problem;
    PriceSearchResult& result = state.result;
    double bound =
        choosePlanAtPrices(problem, price, state.current, state.need) - lutramRoundingSlack(*problem.arch, price);
    logSearch(problem, "price", asGuide ? "loop" : "one", bound, state.current.tiles, resourceText(price), "|",
              resourceText(state.need));
    result.lowerBoundTiles = std::max(result.lowerBoundTiles, bound);
    if (asGuide && (result.atBestPrices.choice.empty() || bound > state.bestGuideBound)) {
        state.bestGuideBound = bound;
        result.bestPrices = price;
        result.atBestPrices = state.current;
    }
    if (state.first || state.current.tiles < result.best.tiles) result.best = state.current;
    state.first = false;
}

// Blocks come in whole numbers. On a chip of `tiles` tiles each resource can
// hold only a whole number of blocks; this returns that limit, written as the
// tile need it stands for (often a little less than `tiles`).
PerResource tileLimitsFor(const Architecture& arch, long tiles) {
    PerResource limit{};
    limit[kLogicResource] = static_cast<double>(tiles);
    for (int typeIndex = 0; typeIndex < static_cast<int>(arch.types.size()); ++typeIndex) {
        const RamType& type = arch.types[typeIndex];
        long perGroup = type.logicBlocksPerGroup;
        long rams = type.ramsPerGroup;
        if (type.isLutram) {
            long mostBlocks = ((tiles + 1) * rams - 1) / (perGroup + rams);  // checker rounds this need down
            limit[kLutramResource] = static_cast<double>(mostBlocks) * (perGroup + rams) / rams;
        } else {
            long mostBlocks = tiles * rams / perGroup;
            limit[bramResource(typeIndex)] = static_cast<double>(mostBlocks) * perGroup / rams;
        }
    }
    return limit;
}

// The sum over the resources of price x amount.
double pricedTotal(const PerResource& price, const PerResource& amount) {
    double total = 0;
    for (int r = 0; r < kNumResources; ++r) total += price[r] * amount[r];
    return total;
}

}  // namespace

// The tiles an option asks for, each resource weighted by its price.
double pricedTiles(const PerResource& price, const Option& option) {
    double total = price[kLogicResource] * option.tilesLogic + price[kLutramResource] * option.tilesLutram +
                   price[bramResource(option.type)] * option.tilesBram;
    if (!option.extraGroups.empty()) {
        for (int r = 0; r < kNumResources; ++r) total += price[r] * option.extraTiles[r];
    }
    return total;
}

// Price search. Each resource gets a price. Every RAM takes its cheapest
// option at those prices. The resource that needs the most tiles gets more
// expensive, and we repeat. For any prices, (price x tiles) summed over the
// resources is a lower bound on the tiles any mapping needs.
PriceSearchResult priceSearch(const CircuitProblem& problem, int iterations) {
    ActiveResources active = activeResources(*problem.arch);
    PriceSearchState state;
    state.problem = &problem;
    // First "only one resource costs anything". This already proves, for
    // example, that the chip needs at least the circuit's own logic blocks.
    for (int r = 0; r < kNumResources; ++r) {
        if (!active[r]) continue;
        PerResource onlyOne{};
        onlyOne[r] = 1.0;
        tryPrices(state, onlyOne, false);
    }
    PerResource price = evenPrices(active);
    double step = 1.0;
    for (int iteration = 0; iteration < iterations; ++iteration) {
        tryPrices(state, price, true);
        pushPrices(price, pushTowardLargestNeed(state.need, step), active);
        step *= kPriceStepShrink;
    }
    return state.result;
}

// Try to prove that no mapping fits in `target` tiles. If for some prices
// even the cheapest choices cost more than the limits allow, the target is
// impossible. `nearMiss` gets the plan with the fewest tiles seen on the way.
bool provesTargetImpossible(const CircuitProblem& problem, long target, int iterations, Plan& nearMiss) {
    ActiveResources active = activeResources(*problem.arch);
    PerResource limit = tileLimitsFor(*problem.arch, target);
    PerResource price = evenPrices(active);
    Plan current;
    PerResource need{};
    double step = 1.0;
    for (int iteration = 0; iteration < iterations; ++iteration) {
        double cheapest = choosePlanAtPrices(problem, price, current, need);
        double allowed = pricedTotal(price, limit);
        if (cheapest > allowed + kProofTolerance * target) {
            logSearch(problem, "proof", target, iteration, cheapest, allowed, resourceText(price), "|",
                      resourceText(limit));
            return true;
        }
        if (iteration == 0 || current.tiles < nearMiss.tiles) nearMiss = current;
        PerResource push{};
        for (int r = 0; r < kNumResources; ++r) push[r] = step * (need[r] - limit[r]) / target;
        pushPrices(price, push, active);
        step *= kPriceStepShrink;
    }
    return false;
}

// The smallest whole tile count allowed by a lower bound in (fractional) tiles.
long tilesFromBound(double boundTiles) { return std::max(1L, static_cast<long>(std::ceil(boundTiles - kBoundSlack))); }

}  // namespace ram_mapper

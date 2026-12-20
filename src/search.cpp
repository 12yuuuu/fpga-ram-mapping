/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// search.cpp
//
// RAM mapper, steps 3 and 4: binary search on the tile count
// (long and short search), and whole-number proofs.

#include "search.h"

#include <algorithm>
#include <iomanip>
#include <sstream>
#include <vector>

#include "price_search.h"
#include "repair.h"

namespace ram_mapper {

namespace {

// One try of a binary search on the tile count: the range [low, high] and
// the tile count tried.
struct Probe {
    long low = 0;
    long high = 0;
    long target = 0;
};

// Trace line for one repair: where it started ("best" = the best plan so far,
// "prices" = the plan chosen at the best prices, "near" = the near miss of a
// failed proof, "long_best" = see compareWithLong), the target, whether it
// reached it, how many kicks did not help, then the excess after every change
// (a kick is written with a leading "k").
void logRepair(const CircuitProblem& problem, const char* start, long target, bool reached) {
    if (problem.searchLog == nullptr || problem.repairPath == nullptr) return;
    std::ostringstream path;
    path << std::fixed << std::setprecision(1);
    for (const auto& [excess, kind] : problem.repairPath->points) {
        if (kind == 'k') path << 'k';
        path << excess << ' ';
    }
    logSearch(problem, "repair", start, target, reached ? 1 : 0, problem.repairPath->failedKicks, "|", path.str());
}

// Trace line for one try of the binary search: the range, the target, the
// result, the tiles of the plan after the repair step, how many pieces the
// repair step changed, and the tiles each resource needs.
void logProbe(const CircuitProblem& problem, const Probe& probe, const char* result, const Plan& before,
              const Plan& after) {
    if (problem.searchLog == nullptr) return;
    long changed = 0;
    for (size_t i = 0; i < after.choice.size() && i < before.choice.size(); ++i) {
        if (before.choice[i] != after.choice[i]) ++changed;
    }
    Needs needs = computeNeeds(*problem.arch, problem.circuit->logicBlocks, after.usage);
    logSearch(problem, "probe", probe.low, probe.high, probe.target, result, after.tiles, changed, "|",
              resourceText(needs.tiles));
}

// One try of the binary search (see searchOnce): can the repair step bring a
// plan down to `probe.target` tiles? Two starting points: the best plan so
// far (`plan`), and the plan chosen at the best prices (nearly the cheapest
// plan; only its balance is off). `plan` gets the result if it has fewer tiles.
bool tryTarget(const CircuitProblem& problem, const PriceSearchResult& search, const Probe& probe, bool thorough,
               Plan& plan) {
    Plan trial = plan;
    const Plan* start = &plan;  // the plan the repair step started from (for the trace)
    bool reached = reachTarget(problem, probe.target, trial, search.bestPrices, thorough);
    logRepair(problem, "best", probe.target, reached);
    if (!reached) {
        Plan second = search.atBestPrices;
        reached = reachTarget(problem, probe.target, second, search.bestPrices, thorough);
        logRepair(problem, "prices", probe.target, reached);
        if (second.tiles < trial.tiles) {
            trial = second;
            start = &search.atBestPrices;
        }
    }
    logProbe(problem, probe, reached ? "fits" : "nofit", *start, trial);
    if (trial.tiles < plan.tiles) plan = trial;
    return reached;
}

// Price search, then binary search on the tile count, using the repair step
// to test each target. The guide prices are the ones that gave the best lower bound.
SearchOutcome searchOnce(const CircuitProblem& problem, int priceIterations, bool thoroughRepair) {
    PriceSearchResult search = priceSearch(problem, priceIterations);
    SearchOutcome outcome;
    outcome.lowerBoundTiles = search.lowerBoundTiles;
    outcome.guidePrices = search.bestPrices;
    outcome.plan = search.best;
    Probe probe;
    probe.low = tilesFromBound(search.lowerBoundTiles);
    probe.high = outcome.plan.tiles;
    logSearch(problem, "range", probe.low, probe.high);
    while (probe.low < probe.high) {
        probe.target = probe.low + (probe.high - probe.low) / 2;
        bool reached = tryTarget(problem, search, probe, thoroughRepair, outcome.plan);
        if (!reached) probe.low = probe.target + 1;
        probe.high = outcome.plan.tiles;
    }
    return outcome;
}

// --trace only, when the short search wins: repair the best plan of the long
// search, with its prices, to the tile count the short search reached, and
// write the result like a try ("compare <T> <result> <plan tiles> | needs").
// It shows what the long search's own plan does there. Changes nothing.
void compareWithLong(const CircuitProblem& problem, const SearchOutcome& longSearch, long target, bool thoroughRepair) {
    if (problem.searchLog == nullptr) return;
    Plan trial = longSearch.plan;
    bool reached = reachTarget(problem, target, trial, longSearch.guidePrices, thoroughRepair);
    logRepair(problem, "long_best", target, reached);
    Needs needs = computeNeeds(*problem.arch, problem.circuit->logicBlocks, trial.usage);
    logSearch(problem, "compare", target, reached ? "fits" : "nofit", trial.tiles, "|", resourceText(needs.tiles));
}

// The option of the list with the smallest own area: its blocks plus the
// logic blocks its extra LUTs fill.
int smallestOwnArea(const Architecture& arch, const std::vector<Option>& options) {
    int best = 0;
    double bestArea = 0;
    for (int j = 0; j < static_cast<int>(options.size()); ++j) {
        const RamType& type = arch.types[options[j].type];
        double blockArea = type.isLutram ? kLutramLogicBlockArea : type.area;
        double ownArea =
            options[j].blocks() * blockArea + options[j].extraLuts * arch.logicBlockArea() / kLutsPerLogicBlock;
        if (j == 0 || ownArea < bestArea) {
            best = j;
            bestArea = ownArea;
        }
    }
    return best;
}

// Whole-number step, after a target was not proven impossible: repair the
// near miss of the failed proof to the target, with the guide prices.
void repairNearMiss(const CircuitProblem& problem, const Probe& probe, const PerResource& guidePrices, bool thorough,
                    Plan& nearMiss) {
    Plan before = (problem.searchLog != nullptr) ? nearMiss : Plan();  // only kept for the trace
    bool reached = reachTarget(problem, probe.target, nearMiss, guidePrices, thorough);
    logRepair(problem, "near", probe.target, reached);
    logProbe(problem, probe, reached ? "fits" : "nofit", before, nearMiss);
}

}  // namespace

// Strategy "simple": every RAM takes the option with the smallest own area.
Plan simplePlan(const CircuitProblem& problem) {
    std::vector<int> bestOfList;
    for (const std::vector<Option>& options : problem.optionLists) {
        bestOfList.push_back(smallestOwnArea(*problem.arch, options));
    }
    Plan plan;
    for (int list : problem.listOf) plan.choice.push_back(bestOfList[list]);
    finishPlan(problem, plan);
    return plan;
}

// Every strategy except "simple" uses this. The search is not exact: a short
// search sometimes ends on a smaller chip than a long one. So at full effort
// both are run and the plan with fewer tiles is kept (a multi-start method;
// see the report). The lower bound is the better one of the two.
SearchOutcome balancedPlan(const CircuitProblem& problem, const MapperSettings& settings) {
    logSearch(problem, "phase", "long_search");
    SearchOutcome outcome = searchOnce(problem, settings.priceIterations, settings.thoroughRepair);
    if (!settings.alsoShortSearch) return outcome;
    logSearch(problem, "phase", "short_search");
    SearchOutcome shortSearch = searchOnce(problem, kShortSearchIterations, false);
    outcome.lowerBoundTiles = std::max(outcome.lowerBoundTiles, shortSearch.lowerBoundTiles);
    if (shortSearch.plan.tiles < outcome.plan.tiles) {
        compareWithLong(problem, outcome, shortSearch.plan.tiles, settings.thoroughRepair);
        outcome.plan = shortSearch.plan;
    }
    return outcome;
}

// Strategy "whole". Blocks come in whole numbers, so a chip of T tiles has a
// firm limit for every resource. Start from the balanced plan. Then, for tile
// counts between the lower bound and that plan, either prove the count is
// impossible or try to build a plan that fits it.
// `provenTiles` gets the smallest tile count that was not proven impossible.
Plan wholeNumberPlan(const CircuitProblem& problem, const MapperSettings& settings, long& provenTiles) {
    SearchOutcome balanced = balancedPlan(problem, settings);
    Plan plan = balanced.plan;
    Probe probe;
    probe.low = tilesFromBound(balanced.lowerBoundTiles);
    probe.high = plan.tiles;
    logSearch(problem, "phase", "whole_number");
    logSearch(problem, "range", probe.low, probe.high);
    while (probe.low < probe.high) {
        probe.target = probe.low + (probe.high - probe.low) / 2;
        Plan nearMiss;
        if (provesTargetImpossible(problem, probe.target, settings.priceIterations, nearMiss)) {
            logSearch(problem, "probe", probe.low, probe.high, probe.target, "impossible", -1, 0, "|");
            probe.low = probe.target + 1;
            continue;
        }
        repairNearMiss(problem, probe, balanced.guidePrices, settings.thoroughRepair, nearMiss);
        if (nearMiss.tiles < plan.tiles) plan = nearMiss;
        probe.high = std::min(probe.target, plan.tiles);
    }
    provenTiles = std::min(probe.low, plan.tiles);
    return plan;
}

}  // namespace ram_mapper

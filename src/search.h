/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// search.h
//
// RAM mapper, steps 3 and 4: the searches that make one plan
// for one circuit. Binary search on the tile count with the repair step
// (long and short search), then whole-number proofs.

#ifndef RAM_MAPPER_SEARCH_H
#define RAM_MAPPER_SEARCH_H

#include <string>

#include "constants.h"
#include "problem.h"

namespace ram_mapper {

const int kLongSearchIterations = 150;  // price rounds of the long search
const int kShortSearchIterations = 40;  // price rounds of the short search (and of --fast)

// How the mapper searches, and which side files it writes.
struct MapperSettings {
    std::string strategy = "stacked";  // "simple", "balanced", "shared", "split", "wide", "whole", "mixed" or "stacked"
    int priceIterations = kLongSearchIterations;
    bool thoroughRepair = true;   // see reachTarget
    bool alsoShortSearch = true;  // also run a short search and keep the smaller plan
    std::string optionsFile;      // "" means do not write it (see writeOptions)
    std::string traceFile;        // "" means do not write it (see logSearch)
};

// What a search gives back.
struct SearchOutcome {
    Plan plan;
    double lowerBoundTiles = 0;  // no mapping of this problem needs fewer tiles
    PerResource guidePrices{};   // prices of the long search that gave its best lower bound
};

// Strategy "simple": every RAM takes the option with the smallest own area.
Plan simplePlan(const CircuitProblem& problem);

// Every strategy except "simple" uses this: the long search, and at full
// effort also the short search; the plan with fewer tiles is kept.
SearchOutcome balancedPlan(const CircuitProblem& problem, const MapperSettings& settings);

// Strategy "whole" and later: the balanced plan, then whole-number proofs.
// `provenTiles` gets the smallest tile count that was not proven impossible.
Plan wholeNumberPlan(const CircuitProblem& problem, const MapperSettings& settings, long& provenTiles);

}  // namespace ram_mapper

#endif  // RAM_MAPPER_SEARCH_H

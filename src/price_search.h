/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// price_search.h
//
// RAM mapper, step 2: the price search (Lagrangian
// relaxation). Every resource gets a price, every piece takes its cheapest
// option at those prices, and the prices move toward the resource that needs
// the most tiles. It also gives lower bounds on the tiles of any mapping.

#ifndef RAM_MAPPER_PRICE_SEARCH_H
#define RAM_MAPPER_PRICE_SEARCH_H

#include "constants.h"
#include "options.h"
#include "problem.h"

namespace ram_mapper {

// What one price search finds.
struct PriceSearchResult {
    Plan best;          // plan needing the fewest tiles seen during the search
    Plan atBestPrices;  // plan chosen at the prices that gave the best bound
    PerResource bestPrices{};
    double lowerBoundTiles = 0;
};

// The tiles an option asks for, each resource weighted by its price.
double pricedTiles(const PerResource& price, const Option& option);

// Price search with `iterations` rounds. For any prices, (price x tiles)
// summed over the resources is a lower bound on the tiles any mapping needs.
PriceSearchResult priceSearch(const CircuitProblem& problem, int iterations);

// Try to prove that no mapping fits in `target` tiles (`iterations` rounds of
// prices). `nearMiss` gets the plan with the fewest tiles seen on the way.
bool provesTargetImpossible(const CircuitProblem& problem, long target, int iterations, Plan& nearMiss);

// The smallest whole tile count allowed by a lower bound in (fractional) tiles.
long tilesFromBound(double boundTiles);

}  // namespace ram_mapper

#endif  // RAM_MAPPER_PRICE_SEARCH_H

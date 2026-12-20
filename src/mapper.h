/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// mapper.h
//
// RAM mapper: mapping all circuits with one strategy, and the
// final mapping of each circuit (which physical RAMs hold which logical RAM).
//
// Eight strategies, each one adds one idea to the one before (-s <name>):
//   simple    every RAM takes the option with the smallest own area
//   balanced  make the whole chip small: no resource may need far more
//             tiles than the others
//   shared    balanced + two small one-port RAMs may share one block RAM
//   split     shared + a wide RAM may be cut across two RAM types
//   wide      split + a deep one-port RAM may share with a shallow one
//   whole     wide + blocks come in whole numbers: prove which tile counts
//             are impossible and try the ones that are left
//   mixed     whole + the word of any RAM may be cut unevenly across two or
//             three RAM types, so that no block is left half empty
//   stacked   mixed + a RAM may be a stack in depth: block RAMs of different
//             depths and types, then LUTRAM rows, one after the other
//             (default). The lab handout shows such a stack in its Figure 4.

#ifndef RAM_MAPPER_MAPPER_H
#define RAM_MAPPER_MAPPER_H

#include <vector>

#include "architecture.h"
#include "circuit.h"
#include "options.h"
#include "search.h"
#include "usage.h"

namespace ram_mapper {

// The strategy names, simplest first.
const char* const kStrategyNames[] = {"simple", "balanced", "shared", "split", "wide", "whole", "mixed", "stacked"};

// One group of identical physical RAMs that holds part (or all) of a logical RAM.
struct Leaf {
    Option option;
    long logicalWidth = 0;      // bits of the logical word stored in this group
    std::vector<Option> under;  // groups stacked under this one; they hold the next rows
};

// The physical RAMs of one logical RAM.
struct RamMapping {
    std::vector<Leaf> leaves;  // more than one when the RAM is split across RAM types
    long extraLuts = 0;
};

// The final mapping of one circuit and what it costs.
struct CircuitResult {
    const Circuit* circuit = nullptr;
    std::vector<RamMapping> mappings;  // one per logical RAM
    Usage usage;
    long tiles = 0;
    double area = 0;
    long lowerBoundTiles = 0;  // 0 when the strategy gives no bound
    double lowerBoundArea = 0;
};

// What a strategy may do (see the list at the top of this file).
struct StrategyRules {
    Sharing sharing = Sharing::None;
    bool allowSplitting = false;  // cut a wide RAM into equal slices
    bool allowMixing = false;     // cut the word unevenly across RAM types
    bool allowStacks = false;     // stacks in depth
    bool proveTargets = false;    // prove tile counts impossible (wholeNumberPlan)
};

// The rules of one strategy.
StrategyRules rulesFor(const std::string& strategy);

// Maps every circuit on this architecture with the settings' strategy.
std::vector<CircuitResult> mapAllCircuits(const Architecture& arch, const std::vector<Circuit>& circuits,
                                          const MapperSettings& settings);

// Geometric mean of positive values.
double geometricMean(const std::vector<double>& values);

// Geometric mean of the circuits' areas (the lab's score).
double geometricMeanArea(const std::vector<CircuitResult>& results);

}  // namespace ram_mapper

#endif  // RAM_MAPPER_MAPPER_H

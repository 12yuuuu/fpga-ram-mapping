/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// problem.h
//
// RAM mapper: the mapping problem of one circuit (its RAM
// pieces and their option lists), plans (one option per piece), and the
// search trace that --trace writes.

#ifndef RAM_MAPPER_PROBLEM_H
#define RAM_MAPPER_PROBLEM_H

#include <iomanip>
#include <map>
#include <ostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "architecture.h"
#include "circuit.h"
#include "options.h"
#include "stacks.h"
#include "usage.h"

namespace ram_mapper {

const int kTraceDigits = 6;  // significant digits of the numbers in the trace

// A logical RAM, or one slice of its word when the RAM is split.
struct Piece {
    int ramIndex = 0;  // which logical RAM of the circuit this piece belongs to
    long width = 0;    // bits of the word this piece holds
};

// --trace only: the path of one repair (see reachTarget). Every point is the
// excess above the target after one change; kind 's' = the start, 'm' = one
// change, 'k' = a kick. Kicks that did not help are left out and counted.
struct RepairPath {
    std::vector<std::pair<double, char>> points;
    long failedKicks = 0;
};

// The mapping problem of one circuit: its pieces and the options of each.
struct CircuitProblem {
    const Architecture* arch = nullptr;
    const Circuit* circuit = nullptr;
    std::vector<Piece> pieces;                     // most RAMs are one piece
    std::vector<std::vector<Option>> optionLists;  // ways to build a piece; equal pieces use one list
    std::vector<int> listOf;                       // listOf[i] = index into optionLists for piece i
    std::ostream* searchLog = nullptr;             // where the search steps go (--trace), or nullptr
    RepairPath* repairPath = nullptr;              // the current repair path (--trace), or nullptr

    // The options of piece `piece`.
    const std::vector<Option>& optionsOf(size_t piece) const { return optionLists[listOf[piece]]; }
};

// One option for every piece, and what that uses.
struct Plan {
    std::vector<int> choice;  // choice[i] = index into the options of piece i
    Usage usage;
    long tiles = 0;
};

// What the mixed options need to know: whether stacks may be used, and the
// stacks already worked out for every RAM mode and depth seen so far. (Stacks
// do not depend on the width, and many RAMs have the same depth.)
struct MixingBook {
    bool allowStacks = false;
    std::map<std::pair<RamMode, long>, std::vector<PartShape>> stacksOf;
};

// Write one line of the search trace (the parts separated by spaces), if this circuit is traced.
template <typename... Parts>
void logSearch(const CircuitProblem& problem, const Parts&... parts) {
    if (problem.searchLog == nullptr) return;
    ((*problem.searchLog << parts << ' '), ...);
    *problem.searchLog << '\n';
}

// The numbers of one per-resource array, separated by spaces.
template <typename Array>
std::string resourceText(const Array& values) {
    std::ostringstream text;
    text << std::setprecision(kTraceDigits);
    for (auto value : values) text << value << ' ';
    return text.str();
}

// Builds the pieces and option lists of one circuit. With `allowSplitting` a
// very wide RAM is cut into slices; with a `mixing` book the mixed options
// are built too (nullptr: not).
CircuitProblem buildProblem(const Architecture& arch, const Circuit& circuit, Sharing sharing, bool allowSplitting,
                            MixingBook* mixing);

// Counts the usage and tiles of `plan` from its choices.
void finishPlan(const CircuitProblem& problem, Plan& plan);

}  // namespace ram_mapper

#endif  // RAM_MAPPER_PROBLEM_H

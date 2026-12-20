/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// mapper.cpp
//
// RAM mapper: the steps for one circuit put together (options,
// search, step 5 second try with a smaller list), and the final mapping of
// each logical RAM.

#include "mapper.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <string>

#include "option_files.h"
#include "price_search.h"
#include "problem.h"

namespace ram_mapper {

namespace {

// The side files of one mapper run (all optional).
struct SideFiles {
    std::ofstream options;  // --options
    std::ofstream trace;    // --trace
    RepairPath repairPath;  // --trace: filled by reachTarget, written by logRepair
};

// One group of an option as an option of its own (no extra groups).
Option groupAsOption(const ExtraGroup& extra) {
    Option group;
    group.type = extra.type;
    group.width = extra.width;
    group.depth = extra.depth;
    group.series = extra.series;
    return group;
}

// True if both use blocks of the same RAM type and shape, as many in depth.
bool sameBlocks(const Option& a, const Option& b) {
    return a.type == b.type && a.width == b.width && a.series == b.series;
}

// Add one group, which holds `bits` bits of the word, with the groups `under`
// it, to the leaves of its RAM. Slices that chose the same blocks join one leaf.
void addLeaf(std::vector<Leaf>& leaves, const Option& group, long bits, const std::vector<Option>& under) {
    auto sameShape = std::find_if(leaves.begin(), leaves.end(), [&](const Leaf& leaf) {
        return sameBlocks(leaf.option, group) && leaf.under.size() == under.size() &&
               std::equal(under.begin(), under.end(), leaf.under.begin(), sameBlocks);
    });
    if (sameShape == leaves.end()) {
        leaves.push_back({group, bits, under});
    } else {
        sameShape->logicalWidth += bits;
    }
}

// Add the groups of one chosen option to the leaves of its RAM. Every group
// that is not a tail starts a leaf; the tails after it go under it.
void addToLeaves(const Option& option, std::vector<Leaf>& leaves) {
    Option firstGroup = option;  // the first group alone, without the extra groups
    firstGroup.extraGroups.clear();
    firstGroup.extraTiles = PerResource{};
    const std::vector<ExtraGroup>& extras = option.extraGroups;
    size_t next = 0;  // next extra group to place
    while (true) {
        const Option group = (next == 0) ? firstGroup : groupAsOption(extras[next - 1]);
        long bits = (next == 0) ? option.bits : extras[next - 1].bits;
        std::vector<Option> under;  // the groups stacked under this one
        while (next < extras.size() && extras[next].isTail) under.push_back(groupAsOption(extras[next++]));
        addLeaf(leaves, group, bits, under);
        if (next == extras.size()) break;
        ++next;
    }
}

// Set the blocks side by side and the extra LUTs of one leaf from its final
// width, and add its blocks to `usage`. Returns its extra LUTs.
long finishLeaf(const Architecture& arch, RamMode mode, Leaf& leaf, Usage& usage) {
    Option& option = leaf.option;
    option.parallel = ceilDiv(leaf.logicalWidth, option.width);
    long blocksInStack = option.series;
    for (Option& below : leaf.under) {
        below.parallel = ceilDiv(leaf.logicalWidth, below.width);
        blocksInStack += below.series;
        applyOption(arch, usage, below, +1);
    }
    option.extraLuts = extraLutsFor(blocksInStack, leaf.logicalWidth, mode);
    applyOption(arch, usage, option, +1);
    return option.extraLuts;
}

// Turn the chosen options into the final mapping, and count the blocks, the
// extra LUTs, the tiles and the area again from that mapping.
CircuitResult finishResult(const CircuitProblem& problem, const Plan& plan) {
    const Architecture& arch = *problem.arch;
    CircuitResult result;
    result.circuit = problem.circuit;
    result.mappings.resize(problem.circuit->rams.size());
    for (size_t i = 0; i < problem.pieces.size(); ++i) {
        addToLeaves(problem.optionsOf(i)[plan.choice[i]], result.mappings[problem.pieces[i].ramIndex].leaves);
    }
    for (size_t ramIndex = 0; ramIndex < result.mappings.size(); ++ramIndex) {
        RamMapping& mapping = result.mappings[ramIndex];
        RamMode mode = problem.circuit->rams[ramIndex].mode;
        for (Leaf& leaf : mapping.leaves) mapping.extraLuts += finishLeaf(arch, mode, leaf, result.usage);
    }
    result.tiles = computeNeeds(arch, problem.circuit->logicBlocks, result.usage).required;
    result.area = chipArea(arch, result.tiles);
    return result;
}

// The plan of the chosen strategy as a final mapping, with its lower bound
// in tiles (0 for "simple", which gives none).
CircuitResult mapWithStrategy(const CircuitProblem& problem, const MapperSettings& settings,
                              const StrategyRules& rules) {
    if (settings.strategy == "simple") return finishResult(problem, simplePlan(problem));
    if (rules.proveTargets) {
        long provenTiles = 0;
        CircuitResult result = finishResult(problem, wholeNumberPlan(problem, settings, provenTiles));
        result.lowerBoundTiles = provenTiles;
        return result;
    }
    SearchOutcome outcome = balancedPlan(problem, settings);
    CircuitResult result = finishResult(problem, outcome.plan);
    result.lowerBoundTiles = tilesFromBound(outcome.lowerBoundTiles);
    return result;
}

// Step 5, for strategies "wide" and later: a second try with a smaller list.
// More options should never hurt, but the search is not exact. So also map
// with the smaller option set of "split" and keep that plan when it needs
// fewer tiles. Every option of that set is in the full set (or the full set
// has one that is not worse), so the lower bound stays valid.
void retryWithSmallerOptionSet(const CircuitProblem& problem, const MapperSettings& settings,
                               const StrategyRules& rules, CircuitResult& result) {
    CircuitProblem smaller =
        buildProblem(*problem.arch, *problem.circuit, Sharing::HalfDepth, rules.allowSplitting, nullptr);
    smaller.searchLog = problem.searchLog;
    smaller.repairPath = problem.repairPath;
    logSearch(problem, "retry", "smaller_option_set");
    CircuitResult other = finishResult(smaller, balancedPlan(smaller, settings).plan);
    if (other.tiles < result.tiles) result = other;
}

// Map one circuit with the given strategy.
CircuitResult mapOneCircuit(const CircuitProblem& problem, const MapperSettings& settings, const StrategyRules& rules) {
    const Circuit& circuit = *problem.circuit;
    logSearch(problem, "circuit", circuit.number, circuit.logicBlocks, circuit.rams.size());
    CircuitResult result = mapWithStrategy(problem, settings, rules);
    long lowerBoundTiles = result.lowerBoundTiles;
    // Step 5 runs only while the plan is not proved optimal: a plan with as
    // many tiles as the lower bound cannot be beaten by the smaller set.
    bool provedOptimal = result.tiles <= lowerBoundTiles;
    if (rules.sharing == Sharing::AnyDepth && !provedOptimal) {
        retryWithSmallerOptionSet(problem, settings, rules, result);
    }
    result.lowerBoundTiles = lowerBoundTiles;
    result.lowerBoundArea = chipArea(*problem.arch, lowerBoundTiles);
    logSearch(problem, "final", result.tiles, lowerBoundTiles);
    return result;
}

// Open the side files that the settings ask for. Throws if one cannot be written.
void openSideFiles(const MapperSettings& settings, const Architecture& arch, SideFiles& files) {
    if (!settings.optionsFile.empty()) {
        files.options.open(settings.optionsFile);
        if (!files.options) throw std::runtime_error("cannot write " + settings.optionsFile);
        writeOptionsHeader(files.options, arch);
    }
    if (!settings.traceFile.empty()) {
        files.trace.open(settings.traceFile);
        if (!files.trace) throw std::runtime_error("cannot write " + settings.traceFile);
    }
}

}  // namespace

// The rules of one strategy: each strategy allows everything the one before it does.
StrategyRules rulesFor(const std::string& strategy) {
    StrategyRules rules;
    rules.allowStacks = strategy == "stacked";
    rules.allowMixing = strategy == "mixed" || rules.allowStacks;
    rules.proveTargets = strategy == "whole" || rules.allowMixing;
    rules.allowSplitting = strategy == "split" || strategy == "wide" || rules.proveTargets;
    if (strategy == "shared" || strategy == "split") rules.sharing = Sharing::HalfDepth;
    if (strategy == "wide" || rules.proveTargets) rules.sharing = Sharing::AnyDepth;
    return rules;
}

// Maps every circuit on this architecture with the settings' strategy, and
// writes the side files the settings ask for.
std::vector<CircuitResult> mapAllCircuits(const Architecture& arch, const std::vector<Circuit>& circuits,
                                          const MapperSettings& settings) {
    StrategyRules rules = rulesFor(settings.strategy);
    MixingBook mixing;
    mixing.allowStacks = rules.allowStacks;
    SideFiles files;
    openSideFiles(settings, arch, files);
    std::vector<CircuitResult> results;
    for (const Circuit& circuit : circuits) {
        CircuitProblem problem =
            buildProblem(arch, circuit, rules.sharing, rules.allowSplitting, rules.allowMixing ? &mixing : nullptr);
        if (files.trace.is_open()) {
            problem.searchLog = &files.trace;
            problem.repairPath = &files.repairPath;
        }
        if (files.options.is_open()) writeOptions(files.options, problem);
        results.push_back(mapOneCircuit(problem, settings, rules));
    }
    return results;
}

// Geometric mean of positive values.
double geometricMean(const std::vector<double>& values) {
    double sumOfLogs = 0;
    for (double value : values) sumOfLogs += std::log(value);  // adding logs avoids overflow
    return std::exp(sumOfLogs / values.size());
}

// Geometric mean of the circuits' areas (the lab's score).
double geometricMeanArea(const std::vector<CircuitResult>& results) {
    std::vector<double> areas;
    for (const CircuitResult& result : results) areas.push_back(result.area);
    return geometricMean(areas);
}

}  // namespace ram_mapper

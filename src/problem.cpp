/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// problem.cpp
//
// RAM mapper: building the mapping problem of one circuit.

#include "problem.h"

#include <numeric>
#include <stdexcept>
#include <tuple>

#include "mixing.h"

namespace ram_mapper {

namespace {

// Equal pieces (same mode, depth, width and number of slices) share one option list.
typedef std::tuple<RamMode, long, long, size_t> ListKey;

// What buildProblem keeps while it builds the option lists of one circuit.
struct ProblemBuilder {
    CircuitProblem problem;
    Sharing sharing = Sharing::None;
    std::map<ListKey, int> built;  // -> index into problem.optionLists
};

// A very wide RAM is cut into equal slices of its word, so that some slices
// can go to one RAM type and the rest to another. The slice width is a
// multiple of every physical width the RAM could use, so slicing wastes no bits.
std::vector<long> sliceWidths(const Architecture& arch, const LogicalRam& ram, const std::vector<PartShape>* stacks) {
    long slice = 1;
    for (const Option& option : singleTypeOptions(arch, ram, Sharing::None)) slice = std::lcm(slice, option.width);
    if (stacks != nullptr) {
        for (const PartShape& stack : *stacks) {
            for (const Rows& rows : stack) slice = std::lcm(slice, rows.width);
        }
    }
    if (ram.width < 2 * slice) return {ram.width};
    std::vector<long> widths(ram.width / slice, slice);
    if (ram.width % slice != 0) widths.push_back(ram.width % slice);
    return widths;
}

// Decoder LUTs of an option when a group and the groups stacked under it
// have one decoder together.
long stackDecoderLuts(const Option& option, RamMode mode) {
    long decoderLuts = 0;
    long blocksInStack = option.series;
    for (const ExtraGroup& group : option.extraGroups) {
        if (group.isTail) {
            blocksInStack += group.series;
        } else {
            decoderLuts += decoderLutsFor(blocksInStack, mode);
            blocksInStack = group.series;
        }
    }
    return decoderLuts + decoderLutsFor(blocksInStack, mode);
}

// The search charges every slice its own decoder. Slices that end up in the
// same group share one decoder, so in the fractional tile count (used for the
// lower bound) each slice is charged only its share.
void shareDecoderCost(std::vector<Option>& options, RamMode mode, size_t sliceCount) {
    for (Option& option : options) {
        option.tilesLogic -= stackDecoderLuts(option, mode) * (1.0 - 1.0 / sliceCount) / kLutsPerLogicBlock;
    }
}

// The stacks worth trying for `ram`, worked out once per mode and depth and
// kept in the book. nullptr when there is no book (no mixed options).
const std::vector<PartShape>* stacksFor(const Architecture& arch, const LogicalRam& ram, MixingBook* mixing) {
    if (mixing == nullptr) return nullptr;
    auto known = mixing->stacksOf.find({ram.mode, ram.depth});
    if (known == mixing->stacksOf.end()) {
        std::vector<PartShape> worthTrying;
        if (mixing->allowStacks) worthTrying = stackedShapes(arch, ram, partShapes(arch, ram));
        known = mixing->stacksOf.emplace(std::make_pair(ram.mode, ram.depth), std::move(worthTrying)).first;
    }
    return &known->second;
}

// Index of the option list for one piece of `ram`, `width` bits wide, one of
// `sliceCount` slices. A new list is built if no equal piece came before.
int optionListFor(ProblemBuilder& builder, const LogicalRam& ram, long width, size_t sliceCount,
                  const std::vector<PartShape>* stacks) {
    ListKey key = std::make_tuple(ram.mode, ram.depth, width, sliceCount);
    auto known = builder.built.find(key);
    if (known != builder.built.end()) return known->second;
    CircuitProblem& problem = builder.problem;
    LogicalRam piece = ram;
    piece.width = width;
    bool isWholeRam = sliceCount == 1;  // slices of a split RAM do not share
    std::vector<Option> options =
        enumerateOptions(*problem.arch, piece, isWholeRam ? builder.sharing : Sharing::None, stacks);
    if (options.empty()) {
        throw std::runtime_error("circuit " + std::to_string(problem.circuit->number) + " RAM " +
                                 std::to_string(ram.ramId) + " cannot be built on this architecture");
    }
    if (sliceCount > 1) shareDecoderCost(options, ram.mode, sliceCount);
    int list = static_cast<int>(problem.optionLists.size());
    builder.built.emplace(key, list);
    problem.optionLists.push_back(std::move(options));
    return list;
}

}  // namespace

// Builds the pieces and option lists of one circuit. With `allowSplitting` a
// very wide RAM is cut into slices; with a `mixing` book the mixed options
// are built too (nullptr: not).
CircuitProblem buildProblem(const Architecture& arch, const Circuit& circuit, Sharing sharing, bool allowSplitting,
                            MixingBook* mixing) {
    ProblemBuilder builder;
    builder.problem.arch = &arch;
    builder.problem.circuit = &circuit;
    builder.sharing = sharing;
    for (int ramIndex = 0; ramIndex < static_cast<int>(circuit.rams.size()); ++ramIndex) {
        const LogicalRam& ram = circuit.rams[ramIndex];
        const std::vector<PartShape>* stacks = stacksFor(arch, ram, mixing);
        std::vector<long> widths = {ram.width};
        if (allowSplitting) widths = sliceWidths(arch, ram, stacks);
        for (long width : widths) {
            builder.problem.pieces.push_back({ramIndex, width});
            builder.problem.listOf.push_back(optionListFor(builder, ram, width, widths.size(), stacks));
        }
    }
    return std::move(builder.problem);
}

// Counts the usage and tiles of `plan` from its choices.
void finishPlan(const CircuitProblem& problem, Plan& plan) {
    plan.usage = Usage();
    for (size_t i = 0; i < plan.choice.size(); ++i) {
        applyOption(*problem.arch, plan.usage, problem.optionsOf(i)[plan.choice[i]], +1);
    }
    plan.tiles = computeNeeds(*problem.arch, problem.circuit->logicBlocks, plan.usage).required;
}

}  // namespace ram_mapper

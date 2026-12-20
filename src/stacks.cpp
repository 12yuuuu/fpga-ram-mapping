/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// stacks.cpp
//
// RAM mapper, step 1b: part shapes and stacks.

#include "stacks.h"

#include <algorithm>
#include <map>
#include <utility>

#include "options.h"

namespace ram_mapper {

namespace {

const size_t kMaxStacksPerRam = 24;     // stacks tried for one RAM; more makes the search too slow
const double kBlocksTolerance = 1e-12;  // when two block counts per bit count as equal
const double kShareTolerance = 1e-9;    // when a sum of shares counts as one

// What the stack search keeps while it runs (see growStacks).
struct StackSearch {
    const Architecture* arch = nullptr;
    RamMode mode = RamMode::SinglePort;
    std::vector<PartShape> found;  // complete stacks
};

// For one RAM type: for every series count, the widest shape that needs that
// many blocks in depth for this RAM.
std::map<long, Rows> widestOfEachSeries(const RamType& type, int typeIndex, const LogicalRam& ram) {
    std::map<long, Rows> widest;  // sorted by series count
    for (auto [width, depth] : shapesFor(type, ram.mode)) {
        long series = ceilDiv(ram.depth, depth);
        if (series > kMaxSeries) continue;
        Rows& entry = widest[series];
        if (width > entry.width) entry = {typeIndex, width, depth, series};
    }
    return widest;
}

// `exact` plus one block of the shallowest shape in `shapes` (sorted deepest
// first) that holds all `rowsLeft` rows. Returns false if no shape is deep enough.
bool finishWithOneBlock(const PartShape& exact, const std::vector<std::pair<long, long>>& shapes, long rowsLeft,
                        int typeIndex, PartShape& choice) {
    for (size_t last = shapes.size(); last-- > 0;) {
        auto [width, depth] = shapes[last];
        if (depth < rowsLeft) continue;
        choice = exact;
        if (!choice.empty() && choice.back().width == width) {
            ++choice.back().series;
        } else {
            choice.push_back({typeIndex, width, depth, 1});
        }
        return true;
    }
    return false;
}

// Ways to hold `rowCount` rows in blocks of one RAM type. The most exact way
// takes the deepest shape that fits as often as it fits, then the next
// shallower shape, and so on; one block of the shallowest shape holds the rows
// still left. Every other way stops earlier and rounds up with one deeper
// block: fewer blocks in depth, but more rows wasted.
std::vector<PartShape> coverChoices(const Architecture& arch, int typeIndex, RamMode mode, long rowCount) {
    std::vector<std::pair<long, long>> shapes = shapesFor(arch.types[typeIndex], mode);
    std::sort(shapes.begin(), shapes.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::vector<PartShape> choices;
    PartShape exact;  // blocks chosen so far; they waste no rows
    long rowsLeft = rowCount;
    for (size_t next = 0; next <= shapes.size() && rowsLeft > 0; ++next) {
        PartShape choice;  // stop here and round up
        if (finishWithOneBlock(exact, shapes, rowsLeft, typeIndex, choice)) choices.push_back(choice);
        if (next == shapes.size()) break;
        auto [width, depth] = shapes[next];
        if (depth > rowsLeft) continue;
        exact.push_back({typeIndex, width, depth, rowsLeft / depth});
        rowsLeft %= depth;
    }
    if (rowsLeft == 0) choices.push_back(exact);
    return choices;
}

// Depth of the shallowest shape of this RAM type in this mode (0: it has none).
long shallowestDepth(const RamType& type, RamMode mode) {
    long shallowest = 0;
    for (auto [width, depth] : shapesFor(type, mode)) {
        if (shallowest == 0 || depth < shallowest) shallowest = depth;
    }
    return shallowest;
}

// `top` with `bottom` under it.
PartShape joined(const PartShape& top, const PartShape& bottom) {
    PartShape both = top;
    both.insert(both.end(), bottom.begin(), bottom.end());
    return both;
}

// Add to `search.found` every stack that continues `stack` (the rows placed so
// far, `rowsLeft` rows still to place, at most `blocksLeft` more blocks in depth).
// Each RAM type not used yet either holds all rows left, which completes a
// stack, or holds some of them without waste and another RAM type goes on.
void growStacks(StackSearch& search, const PartShape& stack, long rowsLeft, long blocksLeft, unsigned typesUsed) {
    const Architecture& arch = *search.arch;
    for (int type = 0; type < static_cast<int>(arch.types.size()); ++type) {
        if (typesUsed & (1U << type)) continue;
        long shallowest = shallowestDepth(arch.types[type], search.mode);
        if (shallowest == 0) continue;  // this RAM type cannot be used in this mode
        for (const PartShape& cover : coverChoices(arch, type, search.mode, rowsLeft)) {
            if (blocksInDepth(cover) <= blocksLeft) search.found.push_back(joined(stack, cover));
        }
        for (long rows = shallowest; rows < rowsLeft; rows += shallowest) {
            const PartShape exact = coverChoices(arch, type, search.mode, rows).back();
            if (rowsHeldBy(exact) != rows || blocksInDepth(exact) >= blocksLeft) continue;
            growStacks(search, joined(stack, exact), rowsLeft - rows, blocksLeft - blocksInDepth(exact),
                       typesUsed | (1U << type));
        }
    }
}

// True if shape `a` needs no more blocks of any RAM type than `b`, and no
// more blocks in depth.
bool asGoodAs(const PartShape& a, const PartShape& b) {
    std::array<double, kMaxRamTypes> blocksA = blocksPerBit(a);
    std::array<double, kMaxRamTypes> blocksB = blocksPerBit(b);
    for (int type = 0; type < kMaxRamTypes; ++type) {
        if (blocksA[type] > blocksB[type] + kBlocksTolerance) return false;
    }
    return blocksInDepth(a) <= blocksInDepth(b);
}

// How many block RAM types (LUTRAM not counted) the shape uses.
int blockRamTypesIn(const Architecture& arch, const PartShape& shape) {
    std::array<double, kMaxRamTypes> blocks = blocksPerBit(shape);
    int count = 0;
    for (int type = 0; type < static_cast<int>(arch.types.size()); ++type) {
        count += (type != arch.lutramType && blocks[type] > 0) ? 1 : 0;
    }
    return count;
}

// Fewest blocks per bit of block RAM type `type` among the stacks in `kept`
// that use this one block RAM type only and no more LUTRAM than `blocks`
// (blocks per bit of a stack). `kept` lists those stacks first. Starts from
// `fewest` (0: none known yet).
double fewestInOneTypeStacks(const Architecture& arch, int type, const std::array<double, kMaxRamTypes>& blocks,
                             const std::vector<PartShape>& kept, double fewest) {
    const int lutramType = arch.lutramType;
    for (const PartShape& other : kept) {
        if (blockRamTypesIn(arch, other) != 1) break;  // no more of them follow
        std::array<double, kMaxRamTypes> otherBlocks = blocksPerBit(other);
        bool noMoreLutram = lutramType < 0 || otherBlocks[lutramType] <= blocks[lutramType] + kBlocksTolerance;
        bool fewer = fewest == 0 || otherBlocks[type] < fewest;
        if (otherBlocks[type] > 0 && noMoreLutram && fewer) fewest = otherBlocks[type];
    }
    return fewest;
}

// A stack of several RAM types competes with cutting the word instead (some
// bits built one way, the other bits another way), which needs no extra
// logic. The stack is only worth it when it uses less than every such cut:
// its shares of the blocks that each RAM type would need without the other
// types must add up to less than one.
// "Without the other types" means the RAM type alone (`aloneBlocksPerBit`,
// 0 if it cannot hold this RAM alone). For a stack of two block RAM types it
// also means: a stack in `kept` of one of these block RAM types with no more
// LUTRAM rows than this stack has. `kept` lists those stacks first.
bool stackSavesBlocks(const Architecture& arch, const PartShape& stack,
                      const std::array<double, kMaxRamTypes>& aloneBlocksPerBit, const std::vector<PartShape>& kept) {
    std::array<double, kMaxRamTypes> blocks = blocksPerBit(stack);
    bool oneRamType = stack.front().type == stack.back().type;
    bool twoBlockRamTypes = blockRamTypesIn(arch, stack) >= 2;
    double shareOfAlone = 0;    // against each RAM type alone
    double shareOfOneType = 0;  // block RAM types only, against stacks of one block RAM type
    for (int type = 0; type < static_cast<int>(arch.types.size()); ++type) {
        if (blocks[type] == 0) continue;
        double fewest = aloneBlocksPerBit[type];
        if (fewest > 0) shareOfAlone += blocks[type] / fewest;
        if (!twoBlockRamTypes || type == arch.lutramType) continue;
        fewest = fewestInOneTypeStacks(arch, type, blocks, kept, fewest);
        if (fewest > 0) shareOfOneType += blocks[type] / fewest;
    }
    if (!oneRamType && shareOfAlone > 1 - kShareTolerance) return false;
    if (twoBlockRamTypes && shareOfOneType > 1 - kShareTolerance) return false;
    return true;
}

// Fewest blocks per bit each RAM type needs when it holds this RAM alone
// (0 if it cannot); `plain` are the RAM's one-shape choices.
std::array<double, kMaxRamTypes> aloneBlocksPerBit(const std::vector<PartShape>& plain) {
    std::array<double, kMaxRamTypes> fewest{};
    for (const PartShape& shape : plain) {
        int type = shape[0].type;
        double blocks = blocksPerBit(shape)[type];
        if (fewest[type] == 0 || blocks < fewest[type]) fewest[type] = blocks;
    }
    return fewest;
}

// True if some shape in `shapes` is as good as `stack` in every way.
bool anyAsGoodAs(const std::vector<PartShape>& shapes, const PartShape& stack) {
    return std::any_of(shapes.begin(), shapes.end(), [&](const PartShape& other) { return asGoodAs(other, stack); });
}

// Sort the stacks simplest first: fewest block RAM types, then fewest blocks in depth.
void sortSimplestFirst(const Architecture& arch, std::vector<PartShape>& stacks) {
    std::stable_sort(stacks.begin(), stacks.end(), [&](const PartShape& a, const PartShape& b) {
        return std::make_pair(blockRamTypesIn(arch, a), blocksInDepth(a)) <
               std::make_pair(blockRamTypesIn(arch, b), blocksInDepth(b));
    });
}

}  // namespace

// Blocks one after the other in depth (all entries together).
long blocksInDepth(const PartShape& shape) {
    long blocks = 0;
    for (const Rows& rows : shape) blocks += rows.series;
    return blocks;
}

// Rows (words) of the RAM that the shape holds.
long rowsHeldBy(const PartShape& shape) {
    long held = 0;
    for (const Rows& rows : shape) held += rows.series * rows.depth;
    return held;
}

// Blocks of each RAM type that `shape` needs for one bit of the word (a fraction).
std::array<double, kMaxRamTypes> blocksPerBit(const PartShape& shape) {
    std::array<double, kMaxRamTypes> blocks{};
    for (const Rows& rows : shape) blocks[rows.type] += static_cast<double>(rows.series) / rows.width;
    return blocks;
}

// Extra LUTs when `shape` holds `bits` bits of the word.
long shapeLutsFor(const PartShape& shape, long bits, RamMode mode) {
    return extraLutsFor(blocksInDepth(shape), bits, mode);
}

// For each RAM type, the one-shape choices worth using for part of a word: for
// every series count only the widest shape, and only if it stores more bits
// per block than the shapes with fewer blocks in series (those need less logic).
std::vector<PartShape> partShapes(const Architecture& arch, const LogicalRam& ram) {
    std::vector<PartShape> kept;
    for (int typeIndex = 0; typeIndex < static_cast<int>(arch.types.size()); ++typeIndex) {
        double mostBitsPerBlock = 0;
        for (const auto& [series, rows] : widestOfEachSeries(arch.types[typeIndex], typeIndex, ram)) {
            double bitsPerBlock = static_cast<double>(rows.width) / series;
            if (bitsPerBlock <= mostBitsPerBlock) continue;
            kept.push_back({rows});
            mostBitsPerBlock = bitsPerBlock;
        }
    }
    return kept;
}

// The stacks worth trying for one RAM. A stack is blocks of one RAM type in
// shapes of different depths (2560 rows = 2048 + 512), and under them possibly
// rows of other RAM types. With LUTRAM rows at the end, part of a RAM that is
// too deep for LUTRAM alone can still live in LUTRAM. `plain` are the
// one-shape choices of the same RAM.
std::vector<PartShape> stackedShapes(const Architecture& arch, const LogicalRam& ram,
                                     const std::vector<PartShape>& plain) {
    StackSearch search;
    search.arch = &arch;
    search.mode = ram.mode;
    growStacks(search, PartShape(), ram.depth, kMaxSeries, 0U);
    std::vector<PartShape> candidates = std::move(search.found);
    std::array<double, kMaxRamTypes> alone = aloneBlocksPerBit(plain);
    // Stacks of one block RAM type first: they are needed to judge the others.
    std::stable_sort(candidates.begin(), candidates.end(), [&](const PartShape& a, const PartShape& b) {
        return blockRamTypesIn(arch, a) < blockRamTypesIn(arch, b);
    });
    std::vector<PartShape> kept;
    for (const PartShape& stack : candidates) {
        if (stack.size() < 2 || blocksInDepth(stack) > kMaxSeries) continue;
        if (!stackSavesBlocks(arch, stack, alone, kept)) continue;
        // Drop a stack when another shape is as good in every way.
        if (anyAsGoodAs(plain, stack) || anyAsGoodAs(kept, stack)) continue;
        auto beatenByStack = [&](const PartShape& other) { return asGoodAs(stack, other); };
        kept.erase(std::remove_if(kept.begin(), kept.end(), beatenByStack), kept.end());
        kept.push_back(stack);
    }
    // On some architectures very many stacks are left, and the search would
    // run out of memory. Keep the simplest ones.
    sortSimplestFirst(arch, kept);
    if (kept.size() > kMaxStacksPerRam) kept.resize(kMaxStacksPerRam);
    return kept;
}

}  // namespace ram_mapper

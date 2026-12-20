/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// options.cpp
//
// RAM mapper, step 1a: options that use blocks of one RAM
// type, the extra LUTs they need, and the tiles they ask for.

#include "options.h"

#include <algorithm>
#include <iterator>

namespace ram_mapper {

namespace {

const long kRamsPerSharedGroup = 2;  // two one-port RAMs share one group of blocks

// (width, depth) of one LUTRAM block.
const std::pair<long, long> kLutramShapes[] = {{10, 64}, {20, 32}};

// Tiles per RAM of this type: for block RAM the logic blocks that come with
// one RAM; for LUTRAM the plain blocks that come with one LUTRAM-capable block.
double tilesPerRam(const RamType& type) { return static_cast<double>(type.logicBlocksPerGroup) / type.ramsPerGroup; }

// Tiles of the first group of a LUTRAM option (`lutTiles` = tiles of its extra LUTs).
void setLutramTiles(const RamType& type, double lutTiles, Option& option) {
    option.tilesLogic = option.blocks() + lutTiles;
    option.tilesLutram = option.blocks() * (1.0 + tilesPerRam(type));
    option.tilesBram = 0;
    option.boundTilesBram = 0;
}

// Tiles of the first group of a block RAM option (`lutTiles` = tiles of its extra LUTs).
void setBramTiles(const RamType& type, double lutTiles, Option& option) {
    double searchBlocks = static_cast<double>(option.blocks());
    double boundBlocks = searchBlocks;
    if (option.shared) {
        // Two RAMs can share a group, so each one costs at least half of it.
        // A RAM that fills more than half the depth may find no partner,
        // so the search charges it the whole group.
        boundBlocks = option.blocks() / static_cast<double>(kRamsPerSharedGroup);
        bool anyTwoFit = option.depth >= kRamsPerSharedGroup * option.logicalDepth;
        if (anyTwoFit) searchBlocks = boundBlocks;
    }
    option.tilesLogic = lutTiles;
    option.tilesLutram = 0;
    option.tilesBram = searchBlocks * tilesPerRam(type);
    option.boundTilesBram = boundBlocks * tilesPerRam(type);
}

// Tiles the extra groups of `option` ask for, per resource.
PerResource extraGroupTiles(const Architecture& arch, const Option& option) {
    PerResource tiles{};
    for (const ExtraGroup& group : option.extraGroups) {
        const RamType& groupType = arch.types[group.type];
        double ratio = tilesPerRam(groupType);
        if (groupType.isLutram) {
            tiles[kLogicResource] += group.blocks();
            tiles[kLutramResource] += group.blocks() * (1.0 + ratio);
        } else {
            tiles[bramResource(group.type)] += group.blocks() * ratio;
        }
    }
    return tiles;
}

// Keep only options that are not beaten in both block count and LUT count.
void keepBestTradeoffs(std::vector<Option>& options) {
    std::sort(options.begin(), options.end(), [](const Option& a, const Option& b) {
        if (a.blocks() != b.blocks()) return a.blocks() < b.blocks();
        return a.extraLuts < b.extraLuts;
    });
    std::vector<Option> kept;
    for (const Option& option : options) {
        if (kept.empty() || option.extraLuts < kept.back().extraLuts) kept.push_back(option);
    }
    options = kept;
}

// One option per shape of RAM type `typeIndex`: as many blocks as needed in
// depth (at most kMaxSeries) and side by side. Only the best tradeoffs are kept.
std::vector<Option> plainOptions(const RamType& type, int typeIndex, const LogicalRam& ram) {
    std::vector<Option> options;
    for (auto [width, depth] : shapesFor(type, ram.mode)) {
        Option option;
        option.type = typeIndex;
        option.width = width;
        option.depth = depth;
        option.series = ceilDiv(ram.depth, depth);
        option.parallel = ceilDiv(ram.width, width);
        option.bits = ram.width;
        if (option.series > kMaxSeries) continue;
        option.extraLuts = extraLutsFor(option.series, ram.width, ram.mode);
        options.push_back(option);
    }
    keepBestTradeoffs(options);
    return options;
}

// Shapes in which a one-port RAM can share its blocks with another one-port
// RAM. The blocks are put in true-dual-port mode and each RAM gets one port.
//   HalfDepth: only the widest shape where the RAM needs at most half the
//              depth, so any two RAMs of that shape fit together.
//   AnyDepth:  every shape with room left, so a deep RAM can pair with a
//              shallow one.
std::vector<Option> sharedOptions(const RamType& type, int typeIndex, const LogicalRam& ram, Sharing sharing) {
    std::vector<Option> options;
    if (sharing == Sharing::None || type.isLutram) return options;
    if (ram.mode != RamMode::Rom && ram.mode != RamMode::SinglePort) return options;
    for (long width = type.maxWidth / 2; width >= 1; width /= 2) {  // one port: half the widest word
        long depth = type.bits / width;
        bool deepEnough =
            (sharing == Sharing::HalfDepth) ? depth >= kRamsPerSharedGroup * ram.depth : depth > ram.depth;
        if (!deepEnough) continue;
        long parallel = ceilDiv(ram.width, width);
        if (parallel > kMaxSharedParallel) break;  // narrower shapes need even more blocks
        Option option;
        option.type = typeIndex;
        option.width = width;
        option.depth = depth;
        option.parallel = parallel;
        option.bits = ram.width;
        option.shared = true;
        option.logicalDepth = ram.depth;
        options.push_back(option);
        if (sharing == Sharing::HalfDepth) break;
    }
    return options;
}

// True if `alone` (one block in depth) has a shared option of the same width.
bool hasSharedTwin(const Option& alone, const std::vector<Option>& shared) {
    if (alone.series != 1) return false;
    for (const Option& twin : shared) {
        if (twin.width == alone.width) return true;
    }
    return false;
}

// Add the shared options of one RAM type to its plain options `ofThisType`.
void addSharedOptions(std::vector<Option>& ofThisType, std::vector<Option> shared, Sharing sharing) {
    if (sharing == Sharing::HalfDepth && !shared.empty()) {
        bool cheaper =
            ofThisType.empty() || shared.front().parallel < kRamsPerSharedGroup * ofThisType.front().blocks();
        if (!cheaper) shared.clear();
    }
    if (sharing == Sharing::AnyDepth) {
        // A shape that can be shared replaces the same shape used alone:
        // it costs the same when no partner is found.
        auto replaced = [&](const Option& alone) { return hasSharedTwin(alone, shared); };
        ofThisType.erase(std::remove_if(ofThisType.begin(), ofThisType.end(), replaced), ofThisType.end());
    }
    ofThisType.insert(ofThisType.end(), shared.begin(), shared.end());
}

}  // namespace

// log2 of `value`, rounded down.
int log2Floor(long value) {
    int result = 0;
    while (value > 1) {
        value /= 2;
        ++result;
    }
    return result;
}

// Decoder LUTs for `blocks` physical RAMs one after the other in depth: one
// LUT per block (one LUT is enough for two blocks). A TrueDualPort RAM has
// two ports, so it needs this twice.
long decoderLutsFor(long blocks, RamMode mode) {
    if (blocks <= 1) return 0;
    long onePort = (blocks == 2) ? 1 : blocks;
    return (mode == RamMode::TrueDualPort) ? 2 * onePort : onePort;
}

// Extra LUTs for `blocks` physical RAMs placed one after the other in depth,
// by the recipe of the lab handout (section 4.4.3):
//   - a decoder (see decoderLutsFor);
//   - for every bit of the word a `blocks`:1 multiplexer, built as a tree of
//     4:1 multiplexers that take one LUT each. A tree with k multiplexers has
//     room for 3k + 1 inputs, so it needs (blocks - 1) / 3 of them, rounded up.
// A TrueDualPort RAM has two ports, so it needs all of this twice.
// The checker asks for one LUT less per bit at 11, 14 and 15 blocks; the
// mapper keeps the handout's count, which the checker also accepts.
long extraLutsFor(long blocks, long logicalWidth, RamMode mode) {
    if (blocks <= 1) return 0;
    long muxLutsPerBit = ceilDiv(blocks - 1, kMuxInputsPerLut - 1);
    long muxLuts = logicalWidth * muxLutsPerBit;
    return decoderLutsFor(blocks, mode) + ((mode == RamMode::TrueDualPort) ? 2 * muxLuts : muxLuts);
}

// Fills in the tiles that `option` asks for (tilesLogic and the fields after it).
void setTileUsage(const Architecture& arch, Option& option) {
    const RamType& type = arch.types[option.type];
    double lutTiles = option.extraLuts / static_cast<double>(kLutsPerLogicBlock);
    if (type.isLutram) {
        setLutramTiles(type, lutTiles, option);
    } else {
        setBramTiles(type, lutTiles, option);
    }
    option.extraTiles = extraGroupTiles(arch, option);
}

// Physical shapes (width, depth) that one RAM type offers in this mode.
// LUTRAM cannot be true dual port; a true-dual-port block RAM offers half its
// widest word on each port.
std::vector<std::pair<long, long>> shapesFor(const RamType& type, RamMode mode) {
    std::vector<std::pair<long, long>> shapes;
    if (type.isLutram) {
        if (mode == RamMode::TrueDualPort) return shapes;
        shapes.assign(std::begin(kLutramShapes), std::end(kLutramShapes));
        return shapes;
    }
    long widest = (mode == RamMode::TrueDualPort) ? type.maxWidth / 2 : type.maxWidth;
    for (long width = 1; width <= widest; width *= 2) shapes.push_back({width, type.bits / width});
    return shapes;
}

// The options for `ram` that use blocks of one RAM type only, with their tile usage set.
std::vector<Option> singleTypeOptions(const Architecture& arch, const LogicalRam& ram, Sharing sharing) {
    std::vector<Option> all;
    for (int typeIndex = 0; typeIndex < static_cast<int>(arch.types.size()); ++typeIndex) {
        const RamType& type = arch.types[typeIndex];
        std::vector<Option> ofThisType = plainOptions(type, typeIndex, ram);
        addSharedOptions(ofThisType, sharedOptions(type, typeIndex, ram, sharing), sharing);
        for (Option& option : ofThisType) {
            setTileUsage(arch, option);
            all.push_back(option);
        }
    }
    return all;
}

}  // namespace ram_mapper

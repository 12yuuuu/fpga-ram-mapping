/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// usage.cpp
//
// RAM mapper: counting blocks, shared groups and tiles.

#include "usage.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace ram_mapper {

namespace {

// Fewest groups for these RAMs when a group holds one RAM, or two RAMs whose
// depths together fit. Pair the shallowest with the deepest; if even that
// pair does not fit, the deepest one stays alone.
long groupsNeeded(const SharedShape& shape) {
    static thread_local std::vector<std::pair<long, long>> left;  // (depth, RAMs not placed yet)
    left.assign(shape.ramsOfDepth.begin(), shape.ramsOfDepth.end());
    if (left.empty()) return 0;
    long groups = 0;
    size_t shallow = 0;
    size_t deep = left.size() - 1;
    while (shallow < deep) {
        if (left[shallow].second == 0) {
            ++shallow;
        } else if (left[deep].second == 0) {
            --deep;
        } else if (left[shallow].first + left[deep].first <= shape.physicalDepth) {
            long pairs = std::min(left[shallow].second, left[deep].second);
            groups += pairs;
            left[shallow].second -= pairs;
            left[deep].second -= pairs;
        } else {
            groups += left[deep].second;
            left[deep].second = 0;
        }
    }
    bool twoFit = 2 * left[shallow].first <= shape.physicalDepth;
    long count = left[shallow].second;
    return groups + (twoFit ? (count + 1) / 2 : count);
}

// Add `blocks` blocks of RAM type `type` (LUTRAM or block RAM) to the usage.
void addBlocks(const Architecture& arch, Usage& usage, int type, long blocks) {
    if (arch.types[type].isLutram) {
        usage.lutramBlocks += blocks;
    } else {
        usage.bramBlocks[type] += blocks;
    }
}

// Add (sign = +1) or remove (sign = -1) a shared option: its RAM is put in or
// taken out of its shared shape, and the groups of that shape are counted again.
void applySharedOption(Usage& usage, const Option& option, int sign) {
    SharedShape& shape = usage.sharedShapes[sharedShapeKey(option)];
    shape.physicalDepth = option.depth;
    shape.ramsOfDepth[option.logicalDepth] += sign;
    long groups = groupsNeeded(shape);
    usage.bramBlocks[option.type] += (groups - shape.groups) * option.blocks();
    shape.groups = groups;
}

}  // namespace

// The shared shape (RAM type, width and blocks side by side) of a shared option.
int sharedShapeKey(const Option& option) {
    int shape = log2Floor(option.width) * kMaxSharedParallel + static_cast<int>(option.parallel - 1);
    return option.type * kShareClasses + shape;
}

// Add (sign = +1) or remove (sign = -1) one option.
void applyOption(const Architecture& arch, Usage& usage, const Option& option, int sign) {
    usage.smoothTiles[kLogicResource] += sign * option.tilesLogic;
    usage.smoothTiles[kLutramResource] += sign * option.tilesLutram;
    usage.smoothTiles[bramResource(option.type)] += sign * option.tilesBram;
    usage.extraLuts += sign * option.extraLuts;
    for (const ExtraGroup& group : option.extraGroups) addBlocks(arch, usage, group.type, sign * group.blocks());
    if (!option.extraGroups.empty()) {
        for (int r = 0; r < kNumResources; ++r) usage.smoothTiles[r] += sign * option.extraTiles[r];
    }
    if (option.shared && !arch.types[option.type].isLutram) {
        applySharedOption(usage, option, sign);
    } else {
        addBlocks(arch, usage, option.type, sign * option.blocks());
    }
}

// Tiles needed for `usage` plus the circuit's own logic blocks. Same rounding
// as the checker (measured with the checker).
Needs computeNeeds(const Architecture& arch, long circuitLogicBlocks, const Usage& usage) {
    Needs needs;
    needs.tiles[kLogicResource] = circuitLogicBlocks + usage.lutramBlocks + logicBlocksForLuts(usage.extraLuts);
    for (int typeIndex = 0; typeIndex < static_cast<int>(arch.types.size()); ++typeIndex) {
        const RamType& type = arch.types[typeIndex];
        if (type.isLutram) {
            needs.tiles[kLutramResource] =
                usage.lutramBlocks * (type.logicBlocksPerGroup + type.ramsPerGroup) / type.ramsPerGroup;
        } else {
            needs.tiles[bramResource(typeIndex)] =
                ceilDiv(usage.bramBlocks[typeIndex] * type.logicBlocksPerGroup, type.ramsPerGroup);
        }
    }
    needs.required = *std::max_element(needs.tiles.begin(), needs.tiles.end());
    return needs;
}

}  // namespace ram_mapper

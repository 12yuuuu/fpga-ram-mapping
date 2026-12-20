/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// usage.h
//
// RAM mapper: counting what the chosen options of a circuit use
// and how many tiles that needs (the same rounding as the checker).

#ifndef RAM_MAPPER_USAGE_H
#define RAM_MAPPER_USAGE_H

#include <array>
#include <map>

#include "architecture.h"
#include "constants.h"
#include "options.h"

namespace ram_mapper {

// One-port RAMs that use the same shared shape of the same RAM type.
struct SharedShape {
    long physicalDepth = 0;
    std::map<long, long> ramsOfDepth;  // logical depth -> number of RAMs
    long groups = 0;                   // groups of blocks these RAMs need
};

// What a set of chosen options uses.
struct Usage {
    long lutramBlocks = 0;
    long extraLuts = 0;
    std::array<long, kMaxRamTypes> bramBlocks{};  // whole blocks, shared groups included
    std::map<int, SharedShape> sharedShapes;      // key: see sharedShapeKey
    // The same use counted in fractions of a tile (a shared RAM can count as
    // half a group). The repair step uses it to see progress before a whole block is freed.
    PerResource smoothTiles{};
};

// The tiles a usage needs.
struct Needs {
    std::array<long, kNumResources> tiles{};  // tiles each resource alone needs
    long required = 0;                        // the largest of them
};

// The shared shape (RAM type, width and blocks side by side) of a shared option.
int sharedShapeKey(const Option& option);

// Add (sign = +1) or remove (sign = -1) one option.
void applyOption(const Architecture& arch, Usage& usage, const Option& option, int sign);

// Tiles needed for `usage` plus the circuit's own logic blocks.
Needs computeNeeds(const Architecture& arch, long circuitLogicBlocks, const Usage& usage);

}  // namespace ram_mapper

#endif  // RAM_MAPPER_USAGE_H

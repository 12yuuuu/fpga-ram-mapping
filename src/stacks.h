/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// stacks.h
//
// RAM mapper, step 1b: part shapes, the ways to build some
// bits of one RAM to its full depth, and stacks (blocks of different depths
// and RAM types one after the other in depth).

#ifndef RAM_MAPPER_STACKS_H
#define RAM_MAPPER_STACKS_H

#include <array>
#include <vector>

#include "architecture.h"
#include "circuit.h"
#include "constants.h"

namespace ram_mapper {

// Blocks of one physical shape, `series` of them stacked in depth.
struct Rows {
    int type = 0;
    long width = 0;
    long depth = 0;
    long series = 1;
};

// A way to build some bits of one RAM to its full depth. Usually it has one
// entry: blocks of one shape. With more entries it is a stack: every entry
// holds the next rows of the RAM. The lab handout shows a stack in its
// Figure 4: blocks 8192 words deep, then one row of LUTRAM for the last 8 words.
typedef std::vector<Rows> PartShape;

// True if the shape is a stack (more than one entry).
inline bool isStack(const PartShape& shape) { return shape.size() > 1; }

// Blocks one after the other in depth (all entries together).
long blocksInDepth(const PartShape& shape);

// Rows (words) of the RAM that the shape holds.
long rowsHeldBy(const PartShape& shape);

// Blocks of each RAM type that `shape` needs for one bit of the word (a fraction).
std::array<double, kMaxRamTypes> blocksPerBit(const PartShape& shape);

// Extra LUTs when `shape` holds `bits` bits of the word.
long shapeLutsFor(const PartShape& shape, long bits, RamMode mode);

// For each RAM type, the one-shape choices worth using for part of a word.
std::vector<PartShape> partShapes(const Architecture& arch, const LogicalRam& ram);

// The stacks worth trying for one RAM; `plain` are its one-shape choices (see partShapes).
std::vector<PartShape> stackedShapes(const Architecture& arch, const LogicalRam& ram,
                                     const std::vector<PartShape>& plain);

}  // namespace ram_mapper

#endif  // RAM_MAPPER_STACKS_H

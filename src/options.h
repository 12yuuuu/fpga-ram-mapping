/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// options.h
//
// RAM mapper, step 1a: the ways ("options") to build one
// logical RAM from blocks of one RAM type, and what each option costs.

#ifndef RAM_MAPPER_OPTIONS_H
#define RAM_MAPPER_OPTIONS_H

#include <utility>
#include <vector>

#include "architecture.h"
#include "circuit.h"
#include "constants.h"

namespace ram_mapper {

// Shared options: at most this many blocks side by side (the widest shared group we try).
const int kMaxSharedParallel = 4;
// The widest physical word is 2^16 bits.
const int kMaxWidthLog2 = 16;
// Number of different shared shapes of one RAM type (see sharedShapeKey).
const int kShareClasses = (kMaxWidthLog2 + 1) * kMaxSharedParallel;

// A second or third group of blocks, used when the word of one RAM is cut
// across RAM types.
struct ExtraGroup {
    int type = 0;
    long width = 0;
    long depth = 0;
    long series = 1;
    long parallel = 1;
    long bits = 0;        // bits of the word stored in this group
    bool isTail = false;  // true: stacked under the group before it (same bits, the next rows)

    // Physical RAMs in this group.
    long blocks() const { return series * parallel; }
};

// One way to build a logical RAM (or one slice of its word).
struct Option {
    int type = 0;
    long width = 0;                       // physical word width
    long depth = 0;                       // physical number of words
    long series = 1;                      // blocks stacked to make it deeper (needs extra logic)
    long parallel = 1;                    // blocks side by side to make it wider (free)
    long bits = 0;                        // bits of the word stored in this (first) group
    std::vector<ExtraGroup> extraGroups;  // empty unless the word is cut across RAM types
    long extraLuts = 0;                   // of all groups together
    bool shared = false;                  // this RAM may share its blocks with one other one-port RAM
    long logicalDepth = 0;                // words of the logical RAM (only used when shared)
    // Tiles this option asks for, used while searching (fractions allowed).
    double tilesLogic = 0;
    double tilesLutram = 0;
    double tilesBram = 0;  // charged to the resource of `type`
    // Fewest block RAM tiles this option could cost in any mapping. Used for the
    // lower bound. It differs from tilesBram only for some shared options.
    double boundTilesBram = 0;
    PerResource extraTiles{};  // tiles the extra groups ask for, per resource

    // Physical RAMs in the first group.
    long blocks() const { return series * parallel; }
};

// Which one-port RAMs may share their blocks with another one (strategies
// "shared" and "split" use HalfDepth, "wide" and later use AnyDepth).
enum class Sharing { None, HalfDepth, AnyDepth };

// log2 of `value`, rounded down.
int log2Floor(long value);

// Decoder LUTs for `blocks` physical RAMs one after the other in depth.
long decoderLutsFor(long blocks, RamMode mode);

// Extra LUTs (decoder and multiplexers) for `blocks` physical RAMs one after
// the other in depth, for a word of `logicalWidth` bits.
long extraLutsFor(long blocks, long logicalWidth, RamMode mode);

// Fills in the tiles that `option` asks for (tilesLogic and the fields after it).
void setTileUsage(const Architecture& arch, Option& option);

// Physical shapes (width, depth) that one RAM type offers in this mode.
std::vector<std::pair<long, long>> shapesFor(const RamType& type, RamMode mode);

// The options for `ram` that use blocks of one RAM type only, with their tile usage set.
std::vector<Option> singleTypeOptions(const Architecture& arch, const LogicalRam& ram, Sharing sharing);

}  // namespace ram_mapper

#endif  // RAM_MAPPER_OPTIONS_H

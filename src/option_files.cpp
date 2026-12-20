/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// option_files.cpp
//
// RAM mapper: the side files for the exact check.

#include "option_files.h"

#include <array>
#include <cmath>

#include "usage.h"

namespace ram_mapper {

namespace {

const double kRoundingSlack = 1e-6;  // added before a LUT count in tenths of a tile is rounded down

// One option line: "O", extra LUTs; extra LUTs if all slices of the RAM
// shared one decoder; the sharing class (-1: does not share) with its
// physical depth, the RAM's depth, RAM type and blocks per group; then the
// blocks used of each RAM type.
void writeOptionLine(std::ostream& out, const Architecture& arch, const Option& option) {
    std::array<long, kMaxRamTypes> blocks{};
    if (!option.shared) blocks[option.type] += option.blocks();
    for (const ExtraGroup& group : option.extraGroups) blocks[group.type] += group.blocks();
    long lutramBlocks = 0;
    for (size_t type = 0; type < arch.types.size(); ++type) {
        if (arch.types[type].isLutram) lutramBlocks += blocks[type];
    }
    double lutTiles = option.tilesLogic + option.extraTiles[kLogicResource] - lutramBlocks;
    out << "O " << option.extraLuts << " "
        << static_cast<long>(std::floor(kLutsPerLogicBlock * lutTiles + kRoundingSlack)) << " "
        << (option.shared ? sharedShapeKey(option) : -1) << " " << option.depth << " " << option.logicalDepth << " "
        << option.type << " " << (option.shared ? option.blocks() : 0);
    for (size_t type = 0; type < arch.types.size(); ++type) out << " " << blocks[type];
    out << "\n";
}

}  // namespace

// First lines of the options file: "A <number of RAM types>", then one line
// per type: "T <is LUTRAM> <logic blocks per group> <RAMs per group>".
void writeOptionsHeader(std::ostream& out, const Architecture& arch) {
    out << "A " << arch.types.size() << "\n";
    for (const RamType& type : arch.types) {
        out << "T " << (type.isLutram ? 1 : 0) << " " << type.logicBlocksPerGroup << " " << type.ramsPerGroup << "\n";
    }
}

// Write every option of every piece of one circuit as whole numbers, so that
// the exact check of the report can solve the same choice with an integer program.
// One line per circuit (C), per piece (P) and per option (O, see writeOptionLine).
void writeOptions(std::ostream& out, const CircuitProblem& problem) {
    out << "C " << problem.circuit->number << " " << problem.circuit->logicBlocks << "\n";
    for (size_t piece = 0; piece < problem.pieces.size(); ++piece) {
        out << "P " << problem.pieces[piece].ramIndex << " " << problem.pieces[piece].width << "\n";
        for (const Option& option : problem.optionsOf(piece)) writeOptionLine(out, *problem.arch, option);
    }
}

}  // namespace ram_mapper

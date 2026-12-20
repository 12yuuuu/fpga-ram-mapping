/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// architecture.h
//
// RAM mapper: the FPGA memory architecture (LUTRAM and block
// RAM types) and the area model of the handout.

#ifndef RAM_MAPPER_ARCHITECTURE_H
#define RAM_MAPPER_ARCHITECTURE_H

#include <string>
#include <vector>

namespace ram_mapper {

// The Stratix-IV-like architecture of the lab, in the checker's flags.
constexpr char kStratixFourLikeFlags[] = "-l 1 1 -b 8192 32 10 1 -b 131072 128 300 1";

// One kind of RAM on the chip: LUTRAM or one block RAM type.
struct RamType {
    bool isLutram = false;
    long bits = 0;
    long maxWidth = 0;
    // Block RAM: one group of `ramsPerGroup` RAMs for every `logicBlocksPerGroup` tiles.
    // LUTRAM: `logicBlocksPerGroup` plain blocks for every `ramsPerGroup` LUTRAM-capable blocks.
    long logicBlocksPerGroup = 1;
    long ramsPerGroup = 1;
    double area = 0;  // area of one block RAM (not used for LUTRAM)
};

// The memory architecture: up to three RAM types.
struct Architecture {
    std::vector<RamType> types;  // types[i] is "Type i+1" in the mapping file
    int lutramType = -1;         // index of the LUTRAM type, or -1

    // Average area of one tile (plain and LUTRAM-capable logic blocks mixed).
    double logicBlockArea() const;
};

// Area of one block RAM by the handout's model (the checker rounds the square root up).
double blockRamArea(long bits, long maxWidth);

// Adds LUTRAM: `capableBlocks` of every `plainBlocks + capableBlocks` logic blocks can be LUTRAM.
void addLutram(Architecture& arch, long plainBlocks, long capableBlocks);

// Adds a block RAM type: `rams` RAMs of `bits` bits for every `logicBlocks` logic blocks.
void addBlockRam(Architecture& arch, long bits, long maxWidth, long logicBlocks, long rams);

// The Stratix-IV-like architecture (option -d).
Architecture stratixFourLikeArchitecture();

// The architecture in the checker's flags, for example "-l 1 1 -b 8192 32 10 1 ".
std::string architectureFlags(const Architecture& arch);

// Reads checker-style flags ("-l 3 1 -b 4096 16 12 1") into an architecture.
Architecture architectureFromFlags(const std::string& flags);

// Chip area for a chip with this many tiles. Block RAMs come with the tiles.
double chipArea(const Architecture& arch, long tiles);

// Why the mapper cannot use this architecture, or "" if it can. Rules: 1 to 3
// RAM types with at most one LUTRAM (part (g) of the handout), ratios of at
// least 1, and block RAM widths that are powers of two (the checker's rule).
std::string architectureProblem(const Architecture& arch);

}  // namespace ram_mapper

#endif  // RAM_MAPPER_ARCHITECTURE_H

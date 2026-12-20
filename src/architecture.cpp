/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// architecture.cpp
//
// RAM mapper: building architectures and the area model.

#include "architecture.h"

#include <cmath>
#include <sstream>
#include <stdexcept>

#include "constants.h"

namespace ram_mapper {

// Average area of one tile (plain and LUTRAM-capable logic blocks mixed).
double Architecture::logicBlockArea() const {
    if (lutramType < 0) return kPlainLogicBlockArea;
    const RamType& lutram = types[lutramType];
    double plain = static_cast<double>(lutram.logicBlocksPerGroup);
    double capable = static_cast<double>(lutram.ramsPerGroup);
    return (plain * kPlainLogicBlockArea + capable * kLutramLogicBlockArea) / (plain + capable);
}

// Area of one block RAM by the handout's model (the checker rounds the square root up).
double blockRamArea(long bits, long maxWidth) {
    double rootBits = std::ceil(std::sqrt(static_cast<double>(bits)));
    return kBramBaseArea + kBramAreaPerBit * bits + kBramAreaPerRootBit * rootBits +
           kBramAreaPerPortBit * kBramPorts * maxWidth;
}

// Adds LUTRAM: `capableBlocks` of every `plainBlocks + capableBlocks` logic blocks can be LUTRAM.
void addLutram(Architecture& arch, long plainBlocks, long capableBlocks) {
    RamType type;
    type.isLutram = true;
    type.bits = kLutramBits;
    type.maxWidth = kLutramMaxWidth;
    type.logicBlocksPerGroup = plainBlocks;
    type.ramsPerGroup = capableBlocks;
    arch.lutramType = static_cast<int>(arch.types.size());
    arch.types.push_back(type);
}

// Adds a block RAM type: `rams` RAMs of `bits` bits for every `logicBlocks` logic blocks.
void addBlockRam(Architecture& arch, long bits, long maxWidth, long logicBlocks, long rams) {
    RamType type;
    type.bits = bits;
    type.maxWidth = maxWidth;
    type.logicBlocksPerGroup = logicBlocks;
    type.ramsPerGroup = rams;
    type.area = blockRamArea(bits, maxWidth);
    arch.types.push_back(type);
}

// The Stratix-IV-like architecture (option -d).
Architecture stratixFourLikeArchitecture() { return architectureFromFlags(kStratixFourLikeFlags); }

// The architecture in the checker's flags, for example "-l 1 1 -b 8192 32 10 1 ".
std::string architectureFlags(const Architecture& arch) {
    std::ostringstream text;
    for (const RamType& type : arch.types) {
        if (type.isLutram) {
            text << "-l " << type.logicBlocksPerGroup << " " << type.ramsPerGroup << " ";
        } else {
            text << "-b " << type.bits << " " << type.maxWidth << " " << type.logicBlocksPerGroup << " "
                 << type.ramsPerGroup << " ";
        }
    }
    return text.str();
}

// Reads checker-style flags ("-l 3 1 -b 4096 16 12 1") into an architecture.
Architecture architectureFromFlags(const std::string& flags) {
    Architecture arch;
    std::istringstream words(flags);
    std::string flag;
    while (words >> flag) {
        long a = 0;
        long b = 0;
        long c = 0;
        long d = 0;
        if (flag == "-l" && words >> a >> b) {
            addLutram(arch, a, b);
        } else if (flag == "-b" && words >> a >> b >> c >> d) {
            addBlockRam(arch, a, b, c, d);
        } else {
            throw std::runtime_error("cannot read architecture flags: " + flags);
        }
    }
    return arch;
}

namespace {

// True if `value` is 1, 2, 4, 8, ...
bool isPowerOfTwo(long value) { return value > 0 && (value & (value - 1)) == 0; }

}  // namespace

// Why the mapper cannot use this architecture, or "" if it can.
std::string architectureProblem(const Architecture& arch) {
    if (arch.types.empty()) return "no RAM types: give -d, or -l and -b flags";
    if (arch.types.size() > static_cast<size_t>(kMaxRamTypes)) {
        return "at most 3 RAM types (or 2 block RAM types + LUTRAM), as in part (g) of the handout";
    }
    int lutramCount = 0;
    for (const RamType& type : arch.types) {
        if (type.isLutram) {
            ++lutramCount;
            if (type.logicBlocksPerGroup < 0 || type.ramsPerGroup < 1) return "-l <A> <B> needs A >= 0 and B >= 1";
            continue;
        }
        if (type.logicBlocksPerGroup < 1 || type.ramsPerGroup < 1) {
            return "-b <bits> <width> <A> <B> needs A >= 1 and B >= 1";
        }
        if (!isPowerOfTwo(type.maxWidth)) return "the widest word of a block RAM must be a power of two";
        if (type.maxWidth > type.bits) return "a block RAM cannot be wider than its number of bits";
    }
    if (lutramCount > 1) return "give -l only once";
    return "";
}

// Chip area for a chip with this many tiles. Block RAMs come with the tiles.
double chipArea(const Architecture& arch, long tiles) {
    double area = tiles * arch.logicBlockArea();
    for (const RamType& type : arch.types) {
        if (type.isLutram) continue;
        long blocksOnChip = tiles * type.ramsPerGroup / type.logicBlocksPerGroup;  // rounded down
        area += blocksOnChip * type.area;
    }
    return area;
}

}  // namespace ram_mapper

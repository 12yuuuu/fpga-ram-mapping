/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// output.cpp
//
// RAM mapper: writing the mapping file, the table, the CSV
// file and the summary.

#include "output.h"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>

#include "usage.h"

namespace ram_mapper {

namespace {

// Widths of the columns of the -t table.
const int kCircuitColumn = 9;
const int kNumberColumn = 10;
const int kRegularColumn = 11;
const int kBoundColumn = 12;

const int kGapDigits = 3;                 // digits after the point of the gap in percent
const int kSecondsDigits = 2;             // digits after the point of the CPU time
const double kSameAreaTolerance = 1e-12;  // relative; an area this close to its bound is at the bound

// Checker format for one group: "LW .. LD .. ID .. S .. P .. Type .. Mode .. W .. D ..".
std::string leafText(const LogicalRam& ram, const Leaf& leaf, long groupId, const char* physicalMode) {
    const Option& option = leaf.option;
    std::ostringstream text;
    text << "LW " << leaf.logicalWidth << " LD " << ram.depth << " ID " << groupId << " S " << option.series << " P "
         << option.parallel << " Type " << option.type + 1 << " Mode " << physicalMode << " W " << option.width << " D "
         << option.depth;
    return text.str();
}

// Checker format for a stack: "series <first rows> <the rows under them>".
// `entry` is the group of the stack to start from (0 is the top one) and
// `rowsLeft` the rows of the RAM not yet held by the groups above it.
std::string stackText(const LogicalRam& ram, const Leaf& leaf, size_t entry, long rowsLeft, long& nextGroupId) {
    Leaf here;  // the blocks of this entry alone
    here.option = (entry == 0) ? leaf.option : leaf.under[entry - 1];
    here.logicalWidth = leaf.logicalWidth;
    bool isLast = entry == leaf.under.size();
    LogicalRam rowsHere = ram;
    rowsHere.depth = isLast ? rowsLeft : here.option.series * here.option.depth;
    std::string text = leafText(rowsHere, here, nextGroupId++, modeName(ram.mode));
    if (isLast) return text;
    return "LW " + std::to_string(leaf.logicalWidth) + " LD " + std::to_string(rowsLeft) + " series " + text + " " +
           stackText(ram, leaf, entry + 1, rowsLeft - rowsHere.depth, nextGroupId);
}

// Checker format for a RAM split across RAM types: "parallel <first group> <the rest>".
std::string splitText(const LogicalRam& ram, const std::vector<Leaf>& leaves, size_t first, long& nextGroupId) {
    std::string here = leaves[first].under.empty() ? leafText(ram, leaves[first], nextGroupId++, modeName(ram.mode))
                                                   : stackText(ram, leaves[first], 0, ram.depth, nextGroupId);
    if (first + 1 == leaves.size()) return here;
    long widthFromHere = 0;
    for (size_t i = first; i < leaves.size(); ++i) widthFromHere += leaves[i].logicalWidth;
    return "LW " + std::to_string(widthFromHere) + " LD " + std::to_string(ram.depth) + " parallel " + here + " " +
           splitText(ram, leaves, first + 1, nextGroupId);
}

// Writes the lines of one circuit in the checker's format, one per logical
// RAM, and numbers the groups of physical RAMs.
class CircuitWriter {
  public:
    // A writer for one circuit; group IDs continue from `nextGroupId`.
    CircuitWriter(const CircuitResult& result, long& nextGroupId)
        : result_(result), circuit_(*result.circuit), nextGroupId_(nextGroupId), lines_(circuit_.rams.size()) {}

    void write(std::ostream& output);

  private:
    std::string prefix(int ramIndex) const;
    std::string sharedLine(int ramIndex, long groupId, bool hasPartner) const;
    void pairSharedRams(std::vector<int>& rams);

    const CircuitResult& result_;
    const Circuit& circuit_;
    long& nextGroupId_;               // the next free group ID (of the whole file)
    std::vector<std::string> lines_;  // one per logical RAM
};

// Start of the line of one RAM: circuit number, RAM ID and extra LUTs.
std::string CircuitWriter::prefix(int ramIndex) const {
    return std::to_string(circuit_.number) + " " + std::to_string(circuit_.rams[ramIndex].ramId) + " " +
           std::to_string(result_.mappings[ramIndex].extraLuts) + " ";
}

// The line of a RAM that shares blocks. Both RAMs of a pair use one group ID
// and the mode TrueDualPort; a RAM without a partner keeps its own mode.
std::string CircuitWriter::sharedLine(int ramIndex, long groupId, bool hasPartner) const {
    const LogicalRam& ram = circuit_.rams[ramIndex];
    const char* mode = hasPartner ? "TrueDualPort" : modeName(ram.mode);
    return prefix(ramIndex) + leafText(ram, result_.mappings[ramIndex].leaves.front(), groupId, mode);
}

// RAMs that share blocks of one shape are paired the same way groupsNeeded
// counts them: the shallowest with the deepest.
void CircuitWriter::pairSharedRams(std::vector<int>& rams) {
    std::sort(rams.begin(), rams.end(), [&](int a, int b) { return circuit_.rams[a].depth < circuit_.rams[b].depth; });
    long physicalDepth = result_.mappings[rams.front()].leaves.front().option.depth;
    int shallow = 0;
    int deep = static_cast<int>(rams.size()) - 1;
    while (shallow < deep) {
        if (circuit_.rams[rams[shallow]].depth + circuit_.rams[rams[deep]].depth <= physicalDepth) {
            lines_[rams[shallow]] = sharedLine(rams[shallow], nextGroupId_, true);
            lines_[rams[deep]] = sharedLine(rams[deep], nextGroupId_, true);
            ++nextGroupId_;
            ++shallow;
        } else {
            lines_[rams[deep]] = sharedLine(rams[deep], nextGroupId_++, false);
        }
        --deep;
    }
    if (shallow == deep) lines_[rams[shallow]] = sharedLine(rams[shallow], nextGroupId_++, false);
}

// Writes the lines of the circuit, in RAM order. RAMs that do not share get
// their group IDs first; then the shared RAMs, one shared shape at a time.
void CircuitWriter::write(std::ostream& output) {
    std::map<int, std::vector<int>> ramsOfSharedShape;  // shared shape -> RAM indexes
    for (int ramIndex = 0; ramIndex < static_cast<int>(circuit_.rams.size()); ++ramIndex) {
        const std::vector<Leaf>& leaves = result_.mappings[ramIndex].leaves;
        if (leaves.front().option.shared) {
            ramsOfSharedShape[sharedShapeKey(leaves.front().option)].push_back(ramIndex);
        } else {
            lines_[ramIndex] = prefix(ramIndex) + splitText(circuit_.rams[ramIndex], leaves, 0, nextGroupId_);
        }
    }
    for (auto& [shapeKey, rams] : ramsOfSharedShape) pairSharedRams(rams);
    for (const std::string& line : lines_) output << line << "\n";
}

// Blocks of RAM type `t` in the usage (LUTRAM or block RAM).
long blocksOfType(const Architecture& arch, const Usage& usage, size_t t) {
    return arch.types[t].isLutram ? usage.lutramBlocks : usage.bramBlocks[t];
}

// One row of the -t table.
void printTableRow(const Architecture& arch, const CircuitResult& result) {
    const Usage& usage = result.usage;
    std::cout << std::left << std::setw(kCircuitColumn) << result.circuit->number;
    for (size_t t = 0; t < arch.types.size(); ++t) {
        std::cout << std::setw(kNumberColumn) << blocksOfType(arch, usage, t);
    }
    long regularBlocks = result.circuit->logicBlocks + logicBlocksForLuts(usage.extraLuts);
    std::cout << std::setw(kRegularColumn) << regularBlocks << std::setw(kNumberColumn) << result.tiles
              << std::setw(kBoundColumn) << result.lowerBoundTiles << std::scientific << std::setprecision(kAreaDigits)
              << result.area << std::defaultfloat << "\n";
}

// Name of the resource that needs the most tiles, as the CSV file writes it.
std::string limitingResourceName(const Needs& needs) {
    int limiting = static_cast<int>(std::max_element(needs.tiles.begin(), needs.tiles.end()) - needs.tiles.begin());
    if (limiting == kLogicResource) return "logic";
    if (limiting == kLutramResource) return "lutram_share";
    return "type" + std::to_string(limiting - 1);  // the type number the checker uses
}

// One line of the CSV file.
void writeCsvRow(std::ostream& csv, const Architecture& arch, const CircuitResult& result) {
    const Circuit& circuit = *result.circuit;
    const Usage& usage = result.usage;
    csv << circuit.number << "," << circuit.logicBlocks << "," << circuit.rams.size();
    for (int t = 0; t < kMaxRamTypes; ++t) {
        bool exists = t < static_cast<int>(arch.types.size());
        csv << "," << (exists ? blocksOfType(arch, usage, t) : 0);
    }
    Needs needs = computeNeeds(arch, circuit.logicBlocks, usage);
    csv << "," << usage.extraLuts << "," << result.tiles << "," << result.lowerBoundTiles << "," << std::scientific
        << std::setprecision(kFileDigits) << result.area << std::defaultfloat << "," << limitingResourceName(needs)
        << "\n";
}

// Blocks of this RAM type on a chip of `tiles` tiles. For LUTRAM: blocks that
// can be LUTRAM (the checker rounds this need down), and only in the tiles
// the circuit's own logic leaves free.
long blocksOnChip(const RamType& type, long tiles, long circuitLogicBlocks) {
    long blocks = tiles * type.ramsPerGroup / type.logicBlocksPerGroup;
    if (!type.isLutram) return blocks;
    long capable = ((tiles + 1) * type.ramsPerGroup - 1) / (type.logicBlocksPerGroup + type.ramsPerGroup);
    return std::min(capable, tiles - circuitLogicBlocks);
}

// The fewest tiles that any mapping at all could use for one circuit. The chip
// needs a tile for every logic block of the circuit, and its RAM blocks must
// together have at least one bit for every bit of the circuit's RAMs. Every
// other rule is ignored, so no mapper, with any method, can go below this.
long capacityBoundTiles(const Architecture& arch, const Circuit& circuit) {
    long bitsNeeded = 0;
    for (const LogicalRam& ram : circuit.rams) bitsNeeded += ram.depth * ram.width;
    for (long tiles = circuit.logicBlocks;; ++tiles) {
        long bitsOnChip = 0;
        for (const RamType& type : arch.types) bitsOnChip += blocksOnChip(type, tiles, circuit.logicBlocks) * type.bits;
        if (bitsOnChip >= bitsNeeded) return tiles;
    }
}

// The line with the lower bound of the strategy's option set and the gap to it.
void printBoundLine(const std::vector<CircuitResult>& results) {
    std::vector<double> bounds;
    int atBound = 0;
    for (const CircuitResult& result : results) {
        bounds.push_back(result.lowerBoundArea);
        if (result.area <= result.lowerBoundArea * (1 + kSameAreaTolerance)) ++atBound;
    }
    double bound = geometricMean(bounds);
    std::cout << "Lower bound for this option set: " << std::scientific << std::setprecision(kAreaDigits) << bound
              << std::defaultfloat << "  (gap " << std::fixed << std::setprecision(kGapDigits)
              << 100.0 * (geometricMeanArea(results) / bound - 1.0) << "%, " << atBound << " of " << results.size()
              << " circuits exactly at the bound)\n"
              << std::defaultfloat;
}

}  // namespace

// Writes the mapping file in the checker's format. Group IDs count up over the whole file.
void writeMappingFile(const std::string& path, const std::vector<CircuitResult>& results) {
    std::ofstream output(path);
    if (!output) throw std::runtime_error("cannot write " + path);
    long nextGroupId = 0;
    for (const CircuitResult& result : results) CircuitWriter(result, nextGroupId).write(output);
}

// Prints one table row per circuit (option -t): blocks of each RAM type,
// plain logic blocks, tiles, the lower bound in tiles, and the area.
void printTable(const Architecture& arch, const std::vector<CircuitResult>& results) {
    std::cout << std::left << std::setw(kCircuitColumn) << "Circuit";
    for (size_t t = 0; t < arch.types.size(); ++t) {
        std::cout << std::setw(kNumberColumn) << ("Type " + std::to_string(t + 1));
    }
    std::cout << std::setw(kRegularColumn) << "RegularLB" << std::setw(kNumberColumn) << "Tiles"
              << std::setw(kBoundColumn) << "BoundTiles" << "Area\n";
    for (const CircuitResult& result : results) printTableRow(arch, result);
}

// Saves one line per circuit, for making charts (option --csv). Block counts
// are listed by RAM type number, the same numbers the checker uses.
void writeCircuitCsv(const std::string& path, const Architecture& arch, const std::vector<CircuitResult>& results) {
    std::ofstream csv(path);
    if (!csv) throw std::runtime_error("cannot write " + path);
    csv << "circuit,logic_blocks,logical_rams,type1_blocks,type2_blocks,type3_blocks,extra_luts,tiles,"
           "bound_tiles,area,limiting_resource\n";
    for (const CircuitResult& result : results) writeCsvRow(csv, arch, result);
}

// Prints the strategy, the geometric average area, the bounds and the CPU time.
void printSummary(const Architecture& arch, const MapperSettings& settings, const std::vector<CircuitResult>& results,
                  double seconds) {
    std::cout << "Strategy: " << settings.strategy << "\n";
    std::cout << "Geometric average area: " << std::scientific << std::setprecision(kAreaDigits)
              << geometricMeanArea(results) << std::defaultfloat << "\n";
    if (settings.strategy != "simple") printBoundLine(results);
    std::vector<double> capacityAreas;
    for (const CircuitResult& result : results) {
        capacityAreas.push_back(chipArea(arch, capacityBoundTiles(arch, *result.circuit)));
    }
    std::cout << "Capacity bound for any mapping: " << std::scientific << std::setprecision(kAreaDigits)
              << geometricMean(capacityAreas) << std::defaultfloat << "  (bits and logic blocks only)\n";
    std::cout << "CPU time: " << std::fixed << std::setprecision(kSecondsDigits) << seconds << " s\n"
              << std::defaultfloat;
}

}  // namespace ram_mapper

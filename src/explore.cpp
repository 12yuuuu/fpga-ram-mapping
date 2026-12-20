/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// explore.cpp
//
// RAM mapper: hill climbing over architectures (part g).

#include "explore.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <utility>

#include "evaluate.h"
#include "output.h"

namespace ram_mapper {

namespace {

// A step keeps every block RAM type within these limits.
const long kMinBramBits = 512;
const long kMaxBramBits = 1048576;
const long kMinBramWidth = 2;
const long kMaxBramWidth = 512;

const int kMaxClimbSteps = 200;            // steps of one climb at most
const double kClimbMinGain = 1e-5;         // a step must lower the area by more than this fraction
const size_t kFullClimbs = 3;              // --explore-many: full-mapper climbs from this many quick results
const int kStartColumn = 52;               // width of the start column of the --explore-many table
const double kRatioSteps[] = {1.08, 1.3};  // a step multiplies or divides logic blocks per RAM by these

// LUTRAM shares (plain : LUTRAM-capable), from few LUTRAM blocks to many.
const std::pair<long, long> kLutramShares[] = {{15, 1}, {7, 1}, {5, 1}, {3, 1}, {2, 1}, {1, 1}, {1, 2}, {1, 3}};
const std::pair<long, long> kEvenShare = {1, 1};  // where a step starts from an unknown share

const char* const kSearchRules =
    "One step changes one thing of one RAM type: its size (x2 or /2), its widest\n"
    "word (x2 or /2), its logic blocks per RAM (x or / 1.08 and 1.3), or the LUTRAM\n"
    "share (the next one in 15:1 7:1 5:1 3:1 2:1 1:1 1:2 1:3). A climb takes the best\n"
    "step and stops when no step lowers the area by more than 0.001%.\n";

// --explore-many: the start architectures, very different from each other.
const char* const kStartArchitectures[] = {
    kStratixFourLikeFlags,  // the lab's example architecture
    "-l 3 1 -b 4096 16 12 1 -b 32768 32 38 1",
    "-l 3 1 -b 2048 8 5 1 -b 32768 32 60 1",
    "-l 3 1 -b 4096 16 10 1 -b 65536 64 120 1",
    "-l 7 1 -b 1024 8 4 1 -b 16384 32 20 1",
    "-l 1 1 -b 16384 32 11 1",
    "-l 3 1 -b 8192 16 7 1",
    "-b 8192 32 6 1",
    "-b 2048 8 4 1 -b 32768 32 40 1",
    "-b 1024 8 3 1 -b 8192 32 12 1 -b 131072 128 300 1",
    "-b 512 4 2 1 -b 4096 16 8 1 -b 65536 64 150 1",
};

// Areas of architectures already tried (by their flags), so no architecture is mapped twice.
typedef std::map<std::string, double> AreaCache;

// One hill climb: how its architectures are mapped (the quick search or the
// full mapper), the areas found so far, and whether every step is printed.
struct Climb {
    const std::vector<Circuit>* circuits = nullptr;
    MapperSettings settings;
    AreaCache cache;
    bool printSteps = false;
};

// A climb that maps with `settings`.
Climb makeClimb(const std::vector<Circuit>& circuits, const MapperSettings& settings, bool printSteps) {
    Climb climb;
    climb.circuits = &circuits;
    climb.settings = settings;
    climb.printSteps = printSteps;
    return climb;
}

// Set the area of every block RAM type again after its size or width changed.
void recomputeAreas(Architecture& arch) {
    for (RamType& type : arch.types) {
        if (!type.isLutram) type.area = blockRamArea(type.bits, type.maxWidth);
    }
}

// True if every block RAM type stays within the limits of a step.
bool isValidArchitecture(const Architecture& arch) {
    for (const RamType& type : arch.types) {
        if (type.isLutram) continue;
        if (type.bits < kMinBramBits || type.bits > kMaxBramBits) return false;
        if (type.maxWidth < kMinBramWidth || type.maxWidth > kMaxBramWidth) return false;
        if (type.maxWidth * 2 > type.bits) return false;  // at least two words deep
        if (type.logicBlocksPerGroup < 1) return false;
    }
    return true;
}

// Add `changed` to the neighbours if it is valid.
void addIfValid(std::vector<Architecture>& neighbours, Architecture changed) {
    if (!isValidArchitecture(changed)) return;
    recomputeAreas(changed);
    neighbours.push_back(changed);
}

// Position of a LUTRAM share in kLutramShares (its size if it is not there).
int sharePosition(const std::pair<long, long>& share) {
    return static_cast<int>(std::find(std::begin(kLutramShares), std::end(kLutramShares), share) -
                            std::begin(kLutramShares));
}

// Steps of LUTRAM type `t`: the next share with fewer and with more LUTRAM blocks.
void addLutramNeighbours(const Architecture& arch, size_t t, std::vector<Architecture>& neighbours) {
    const int shareCount = static_cast<int>(std::size(kLutramShares));
    int position = sharePosition({arch.types[t].logicBlocksPerGroup, arch.types[t].ramsPerGroup});
    if (position == shareCount) position = sharePosition(kEvenShare);  // unknown share: step from 1 : 1
    for (int next : {position - 1, position + 1}) {
        if (next < 0 || next >= shareCount) continue;
        Architecture changed = arch;
        changed.types[t].logicBlocksPerGroup = kLutramShares[next].first;
        changed.types[t].ramsPerGroup = kLutramShares[next].second;
        addIfValid(neighbours, changed);
    }
}

// Steps of block RAM type `t`, down and then up: its size, its widest word,
// and its logic blocks per RAM (by each factor of kRatioSteps).
void addBramNeighbours(const Architecture& arch, size_t t, std::vector<Architecture>& neighbours) {
    const RamType& type = arch.types[t];
    for (bool up : {false, true}) {
        Architecture changed = arch;
        changed.types[t].bits = up ? type.bits * 2 : type.bits / 2;
        addIfValid(neighbours, changed);
        changed = arch;
        changed.types[t].maxWidth = up ? type.maxWidth * 2 : type.maxWidth / 2;
        addIfValid(neighbours, changed);
        for (double factor : kRatioSteps) {
            changed = arch;
            long ratio = type.logicBlocksPerGroup;
            long scaled = std::lround(up ? ratio * factor : ratio / factor);
            if (scaled == ratio) scaled += up ? 1 : -1;
            changed.types[t].logicBlocksPerGroup = scaled;
            addIfValid(neighbours, changed);
        }
    }
}

// All architectures one small step away: one size, width or ratio changed.
std::vector<Architecture> neighbourArchitectures(const Architecture& arch) {
    std::vector<Architecture> neighbours;
    for (size_t t = 0; t < arch.types.size(); ++t) {
        if (arch.types[t].isLutram) {
            addLutramNeighbours(arch, t, neighbours);
        } else {
            addBramNeighbours(arch, t, neighbours);
        }
    }
    return neighbours;
}

// Areas of these architectures; only the ones not in the climb's cache are mapped.
std::vector<double> cachedAreas(const std::vector<Architecture>& architectures, Climb& climb) {
    std::vector<Architecture> fresh;
    for (const Architecture& arch : architectures) {
        if (!climb.cache.count(architectureFlags(arch))) fresh.push_back(arch);
    }
    std::vector<double> freshAreas = evaluateArchitectures(fresh, *climb.circuits, climb.settings);
    for (size_t i = 0; i < fresh.size(); ++i) climb.cache[architectureFlags(fresh[i])] = freshAreas[i];
    std::vector<double> areas;
    for (const Architecture& arch : architectures) areas.push_back(climb.cache[architectureFlags(arch)]);
    return areas;
}

// The first neighbour with the smallest area below `area`, and that area.
// With no such neighbour: `area` and an empty architecture.
std::pair<double, Architecture> bestNeighbour(const std::vector<Architecture>& neighbours,
                                              const std::vector<double>& areas, double area) {
    std::pair<double, Architecture> best = {area, Architecture()};
    for (size_t i = 0; i < neighbours.size(); ++i) {
        if (areas[i] < best.first) best = {areas[i], neighbours[i]};
    }
    return best;
}

// Start from the given architecture and keep taking the best small step
// (see neighbourArchitectures) until no step makes the geometric average area
// smaller by more than 0.001%. `bestArea` gets the area it ends on.
Architecture climbFrom(Architecture arch, Climb& climb, double& bestArea) {
    bestArea = cachedAreas({arch}, climb).front();
    if (climb.printSteps) {
        std::cout << "start  " << std::scientific << std::setprecision(kAreaDigits) << bestArea << "  "
                  << architectureFlags(arch) << std::endl;
    }
    for (int round = 1; round <= kMaxClimbSteps; ++round) {
        std::vector<Architecture> neighbours = neighbourArchitectures(arch);
        std::pair<double, Architecture> next = bestNeighbour(neighbours, cachedAreas(neighbours, climb), bestArea);
        if (next.first > bestArea * (1 - kClimbMinGain)) break;
        arch = next.second;
        bestArea = next.first;
        if (!climb.printSteps) continue;
        std::cout << "step " << std::left << std::setw(3) << round << std::scientific << std::setprecision(kAreaDigits)
                  << bestArea << "  " << architectureFlags(arch) << std::endl;
    }
    return arch;
}

// Climb again from `start`, this time mapping every architecture with the
// full mapper (`full`). Returns the architecture it ends on; `area` gets its area.
Architecture climbWithFullMapper(const Architecture& start, Climb& full, double& area) {
    Architecture best = climbFrom(start, full, area);
    std::cout << "end    " << std::scientific << std::setprecision(kAreaDigits) << area << "  "
              << architectureFlags(best) << std::defaultfloat << "\n\n";
    return best;
}

// --explore-many, step 1: a quick climb from every start architecture. The
// results, best first.
std::vector<std::pair<double, Architecture>> climbFromEveryStart(Climb& quick) {
    std::vector<std::pair<double, Architecture>> found;
    for (const char* start : kStartArchitectures) {
        double area = 0;
        Architecture best = climbFrom(architectureFromFlags(start), quick, area);
        found.push_back({area, best});
        std::cout << "from " << std::left << std::setw(kStartColumn) << start << " -> " << std::scientific
                  << std::setprecision(kAreaDigits) << area << "  " << architectureFlags(best) << std::endl;
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    return found;
}

// --explore-many, step 2: a full-mapper climb from the best different results
// of step 1. Returns (area, flags) of where each climb ends, best first.
std::vector<std::pair<double, std::string>> climbFromBestResults(
    const std::vector<std::pair<double, Architecture>>& found, Climb& full) {
    std::vector<std::string> started;  // several starts can end on the same architecture
    std::vector<std::pair<double, std::string>> finals;
    for (const auto& [quickArea, arch] : found) {
        std::string flags = architectureFlags(arch);
        bool alreadyStarted = std::find(started.begin(), started.end(), flags) != started.end();
        if (started.size() == kFullClimbs || alreadyStarted) continue;
        started.push_back(flags);
        double area = 0;
        Architecture best = climbWithFullMapper(arch, full, area);
        finals.push_back({area, architectureFlags(best)});
    }
    std::sort(finals.begin(), finals.end());
    return finals;
}

}  // namespace

// Part (g): improve one architecture. First with the quick search, then from
// where that ends with the full mapper.
void exploreArchitecture(const Architecture& start, const std::vector<Circuit>& circuits,
                         const MapperSettings& settings) {
    std::cout << kSearchRules << "\nQuick search:\n";
    double area = 0;
    Climb quick = makeClimb(circuits, fastSettings(settings), true);
    Architecture best = climbFrom(start, quick, area);
    std::cout << "\nFull mapper:\n";
    Climb full = makeClimb(circuits, settings, true);
    best = climbWithFullMapper(best, full, area);
    std::cout << "Best found: " << architectureFlags(best) << "\n"
              << "Geometric average area (full mapper): " << std::scientific << std::setprecision(kAreaDigits) << area
              << std::defaultfloat << "\n";
}

// Part (g), wider search: climb from several very different architectures,
// because one climb only finds the best architecture near its start.
void exploreManyStarts(const std::vector<Circuit>& circuits, const MapperSettings& settings) {
    std::cout << kSearchRules << "\nStep 1. Quick search: climb from " << std::size(kStartArchitectures)
              << " start architectures.\n";
    Climb quick = makeClimb(circuits, fastSettings(settings), false);
    std::vector<std::pair<double, Architecture>> found = climbFromEveryStart(quick);
    std::cout << "\nStep 2. Full mapper: climb again from the three best different results of step 1.\n";
    Climb full = makeClimb(circuits, settings, true);
    std::vector<std::pair<double, std::string>> finals = climbFromBestResults(found, full);
    std::cout << "Results of step 2 (full mapper), best first:\n";
    for (const auto& [area, flags] : finals) {
        std::cout << std::scientific << std::setprecision(kAreaDigits) << area << "  " << flags << std::defaultfloat
                  << "\n";
    }
    std::cout << "Architectures mapped: " << quick.cache.size() << " with the quick search, " << full.cache.size()
              << " with the full mapper.\n";
}

}  // namespace ram_mapper

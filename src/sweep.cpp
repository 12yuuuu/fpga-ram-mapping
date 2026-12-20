/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// sweep.cpp
//
// RAM mapper: the single block RAM sweep (Tables 2 and 3).

#include "sweep.h"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <utility>

#include "evaluate.h"
#include "output.h"

namespace ram_mapper {

namespace {

const long kSmallestBits = 1024;   // block RAM sizes tried: 1k,
const long kLargestBits = 131072;  //   2k, ... up to 128k bits
const long kNarrowestWidth = 2;    // widest words tried: 2,
const long kWidestWidth = 256;     //   4, ... up to 256 bits
const long kMinWordsDeep = 4;      // the widest word must leave at least 4 words of depth
const int kQuickRatioStride = 3;   // the quick search first tries every third ratio,
const int kQuickRefineRounds = 2;  //   then looks closer around the best ratio this often
const size_t kFinalists = 3;       // best trials of the quick search mapped again with the full mapper
const int kBitsColumn = 10;        // widths of the columns of the printed table
const int kWidthColumn = 11;

// Logic blocks per block RAM that the sweep tries.
const long kSweepRatios[] = {1,  2,  3,  4,  5,  6,   7,   8,   10,  12,  14,  16,  18,  20,  24,   28,   32,  36,
                             40, 48, 56, 64, 80, 100, 125, 150, 200, 250, 300, 400, 500, 700, 1000, 1500, 2000};

// One architecture of the sweep: the widest word and an index into kSweepRatios.
typedef std::pair<long, int> SweepChoice;
// Areas of the architectures tried so far.
typedef std::map<SweepChoice, double> SweepAreas;

// An architecture with one block RAM type (and 50% LUTRAM if asked).
Architecture singleBramArchitecture(bool withLutram, long bits, long maxWidth, long logicBlocksPerRam) {
    Architecture arch;
    if (withLutram) addLutram(arch, 1, 1);
    addBlockRam(arch, bits, maxWidth, logicBlocksPerRam, 1);
    return arch;
}

// The choice with the smallest area.
SweepChoice smallestArea(const SweepAreas& areas) {
    return std::min_element(areas.begin(), areas.end(),
                            [](const auto& a, const auto& b) { return a.second < b.second; })
        ->first;
}

// The best few choices of the quick search (see kFinalists).
std::vector<SweepChoice> finalists(const SweepAreas& quickAreas) {
    std::vector<std::pair<double, SweepChoice>> ranked;
    for (const auto& [choice, area] : quickAreas) ranked.push_back({area, choice});
    std::sort(ranked.begin(), ranked.end());
    std::vector<SweepChoice> best;
    for (size_t i = 0; i < std::min<size_t>(ranked.size(), kFinalists); ++i) best.push_back(ranked[i].second);
    return best;
}

// The sweep of one block RAM size.
class BramSizeSweep {
  public:
    // A sweep of block RAMs of `bits` bits; every trial is written to `csv`.
    BramSizeSweep(const std::vector<Circuit>& circuits, bool withLutram, long bits, std::ostream& csv)
        : circuits_(circuits), withLutram_(withLutram), bits_(bits), csv_(csv) {}

    SweepAreas quickSearch(const MapperSettings& fast);
    SweepChoice fullSearch(const SweepAreas& quickAreas, const MapperSettings& settings, double& bestArea);

  private:
    bool isValid(const SweepChoice& choice) const;
    void writeCsvLine(const SweepChoice& choice, const char* search, double area);
    void mapChoices(const std::vector<SweepChoice>& wanted, const MapperSettings& settings, const char* search,
                    SweepAreas& areas);
    SweepAreas quickSearchOfWidth(long width, const MapperSettings& fast);

    const std::vector<Circuit>& circuits_;
    bool withLutram_;
    long bits_;  // size of the block RAM
    std::ostream& csv_;
};

// True if the choice is a width and ratio the sweep tries for this size.
bool BramSizeSweep::isValid(const SweepChoice& choice) const {
    return choice.first >= kNarrowestWidth && choice.first <= kWidestWidth && choice.first * kMinWordsDeep <= bits_ &&
           choice.second >= 0 && choice.second < static_cast<int>(std::size(kSweepRatios));
}

// One line of the CSV file: the architecture, how its area was found ("quick" or "full"), and the area.
void BramSizeSweep::writeCsvLine(const SweepChoice& choice, const char* search, double area) {
    csv_ << (withLutram_ ? 1 : 0) << "," << bits_ << "," << choice.first << "," << kSweepRatios[choice.second] << ","
         << search << "," << std::scientific << std::setprecision(kFileDigits) << area << std::defaultfloat << "\n";
}

// Map the choices in `wanted` that are valid and not yet in `areas`, and add
// their areas to `areas`. Every new area is also written to the CSV file.
void BramSizeSweep::mapChoices(const std::vector<SweepChoice>& wanted, const MapperSettings& settings,
                               const char* search, SweepAreas& areas) {
    std::vector<SweepChoice> fresh;
    std::vector<Architecture> architectures;
    for (const SweepChoice& choice : wanted) {
        if (!isValid(choice) || areas.count(choice)) continue;
        fresh.push_back(choice);
        architectures.push_back(singleBramArchitecture(withLutram_, bits_, choice.first, kSweepRatios[choice.second]));
    }
    std::vector<double> found = evaluateArchitectures(architectures, circuits_, settings);
    for (size_t i = 0; i < fresh.size(); ++i) {
        areas[fresh[i]] = found[i];
        writeCsvLine(fresh[i], search, found[i]);
    }
}

// Quick search for one widest word: try every third ratio, then twice look
// closer around the best ratio so far (two ratios down and two up).
SweepAreas BramSizeSweep::quickSearchOfWidth(long width, const MapperSettings& fast) {
    SweepAreas areas;
    std::vector<SweepChoice> everyThird;
    for (int index = 0; index < static_cast<int>(std::size(kSweepRatios)); index += kQuickRatioStride) {
        everyThird.push_back({width, index});
    }
    mapChoices(everyThird, fast, "quick", areas);
    for (int round = 0; round < kQuickRefineRounds; ++round) {
        int best = smallestArea(areas).second;
        mapChoices({{width, best - 2}, {width, best - 1}, {width, best + 1}, {width, best + 2}}, fast, "quick", areas);
    }
    return areas;
}

// Quick search for this block RAM size: every widest word (see quickSearchOfWidth).
SweepAreas BramSizeSweep::quickSearch(const MapperSettings& fast) {
    SweepAreas all;
    for (long width = kNarrowestWidth; width <= kWidestWidth && width * kMinWordsDeep <= bits_; width *= 2) {
        SweepAreas areas = quickSearchOfWidth(width, fast);
        all.insert(areas.begin(), areas.end());
    }
    return all;
}

// The quick search only ranks the trials. Its best ones are mapped again with
// the full mapper. Then the best of those is improved with the full mapper:
// try the next ratio up and down and the next width up and down, move to the
// best one, until none is better.
SweepChoice BramSizeSweep::fullSearch(const SweepAreas& quickAreas, const MapperSettings& settings, double& bestArea) {
    SweepAreas fullAreas;
    mapChoices(finalists(quickAreas), settings, "full", fullAreas);
    while (true) {
        SweepChoice best = smallestArea(fullAreas);
        size_t known = fullAreas.size();
        mapChoices({{best.first, best.second - 1},
                    {best.first, best.second + 1},
                    {best.first / 2, best.second},
                    {best.first * 2, best.second}},
                   settings, "full", fullAreas);
        bool nothingNew = fullAreas.size() == known;
        if (nothingNew || smallestArea(fullAreas) == best) break;
    }
    SweepChoice best = smallestArea(fullAreas);
    bestArea = fullAreas[best];
    return best;
}

}  // namespace

// Tables 2 and 3: one block RAM type, every size from 1k to 128k bits.
// Every trial is saved in the CSV file. Column `search` says how its area was
// found: "quick" (only used to rank the trials) or "full" (the real mapper).
// The table printed here holds the smallest "full" area of each size.
void runSingleBramSweep(const std::vector<Circuit>& circuits, bool withLutram, const MapperSettings& settings,
                        const std::string& csvPath) {
    std::ofstream csv(csvPath);
    if (!csv) throw std::runtime_error("cannot write " + csvPath);
    csv << "lutram,bits,max_width,logic_blocks_per_bram,search,geomean_area\n";
    std::cout << (withLutram ? "With 50% LUTRAM" : "Without LUTRAM") << " (all trials are saved in " << csvPath
              << ")\n";
    std::cout << std::left << std::setw(kBitsColumn) << "BRAM bits" << std::setw(kWidthColumn) << "Max width"
              << std::setw(kWidthColumn) << "LBs/BRAM" << "Geomean area\n";
    for (long bits = kSmallestBits; bits <= kLargestBits; bits *= 2) {
        BramSizeSweep sweep(circuits, withLutram, bits, csv);
        SweepAreas quickAreas = sweep.quickSearch(fastSettings(settings));
        double area = 0;
        SweepChoice best = sweep.fullSearch(quickAreas, settings, area);
        std::cout << std::left << std::setw(kBitsColumn) << bits << std::setw(kWidthColumn) << best.first
                  << std::setw(kWidthColumn) << kSweepRatios[best.second] << std::scientific
                  << std::setprecision(kAreaDigits) << area << std::defaultfloat << std::endl;
    }
}

}  // namespace ram_mapper

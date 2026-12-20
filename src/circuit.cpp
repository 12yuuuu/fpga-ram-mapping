/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// circuit.cpp
//
// RAM mapper: reading the benchmark circuits.

#include "circuit.h"

#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

namespace ram_mapper {

namespace {

// Mode names, in the order of RamMode.
const char* const kModeNames[] = {"ROM", "SinglePort", "SimpleDualPort", "TrueDualPort"};
const RamMode kModes[] = {RamMode::Rom, RamMode::SinglePort, RamMode::SimpleDualPort, RamMode::TrueDualPort};

// True if the line holds nothing but spaces and tabs.
bool isBlank(const std::string& line) { return line.find_first_not_of(" \t\r") == std::string::npos; }

// Reads the logical RAMs ("circuit RAM-id mode depth width" per line) into
// `byNumber`. Returns N of the first line, "Num_Circuits N".
long readRamLines(std::istream& input, std::map<int, Circuit>& byNumber) {
    std::string line;
    std::getline(input, line);
    std::istringstream header(line);
    std::string title;
    long circuitCount = 0;
    if (!(header >> title >> circuitCount) || title != "Num_Circuits") {
        throw std::runtime_error("the RAM file must start with \"Num_Circuits N\"");
    }
    std::getline(input, line);  // column names
    while (std::getline(input, line)) {
        if (isBlank(line)) continue;
        std::istringstream fields(line);
        int circuitNumber = 0;
        LogicalRam ram;
        std::string modeText;
        if (!(fields >> circuitNumber >> ram.ramId >> modeText >> ram.depth >> ram.width)) {
            throw std::runtime_error("cannot read this line of the RAM file: " + line);
        }
        if (!parseMode(modeText, ram.mode)) throw std::runtime_error("unknown RAM mode " + modeText);
        if (ram.depth < 1 || ram.width < 1) {
            throw std::runtime_error("a RAM needs a depth and width of 1 or more: " + line);
        }
        byNumber[circuitNumber].number = circuitNumber;
        byNumber[circuitNumber].rams.push_back(ram);
    }
    return circuitCount;
}

// Reads the logic block counts ("circuit blocks" per line) into `byNumber`.
// Returns the numbers of the circuits it found.
std::set<int> readLogicLines(std::istream& input, std::map<int, Circuit>& byNumber) {
    std::set<int> found;
    std::string line;
    std::getline(input, line);  // column names
    while (std::getline(input, line)) {
        if (isBlank(line)) continue;
        std::istringstream fields(line);
        int circuitNumber = 0;
        long logicBlocks = 0;
        if (!(fields >> circuitNumber >> logicBlocks) || logicBlocks < 0) {
            throw std::runtime_error("cannot read this line of the logic block file: " + line);
        }
        byNumber[circuitNumber].number = circuitNumber;
        byNumber[circuitNumber].logicBlocks = logicBlocks;
        found.insert(circuitNumber);
    }
    return found;
}

}  // namespace

// The name of a mode as the input and mapping files write it.
const char* modeName(RamMode mode) { return kModeNames[static_cast<int>(mode)]; }

// Reads `text` as a mode name. Returns false if it is not one.
bool parseMode(const std::string& text, RamMode& mode) {
    for (RamMode candidate : kModes) {
        if (text != modeName(candidate)) continue;
        mode = candidate;
        return true;
    }
    return false;
}

// Reads the RAM file and the logic block file of the lab; one circuit each,
// sorted by circuit number. Like the checker, it expects circuits 0 to N-1,
// and every circuit needs a logic block count.
std::vector<Circuit> readCircuits(const std::string& ramFile, const std::string& logicFile) {
    std::ifstream ramInput(ramFile);
    std::ifstream logicInput(logicFile);
    if (!ramInput) throw std::runtime_error("cannot open " + ramFile);
    if (!logicInput) throw std::runtime_error("cannot open " + logicFile);

    std::map<int, Circuit> byNumber;
    long circuitCount = readRamLines(ramInput, byNumber);
    std::set<int> withLogicCount = readLogicLines(logicInput, byNumber);
    if (static_cast<long>(byNumber.size()) != circuitCount) {
        throw std::runtime_error("Num_Circuits is " + std::to_string(circuitCount) + ", but the files hold " +
                                 std::to_string(byNumber.size()) + " circuits");
    }
    for (const auto& entry : byNumber) {
        int number = entry.first;
        if (number < 0 || number >= circuitCount) {
            throw std::runtime_error("circuit " + std::to_string(number) + " is outside 0 to Num_Circuits - 1");
        }
        if (withLogicCount.count(number) == 0) {
            throw std::runtime_error("circuit " + std::to_string(number) + " has no logic block count");
        }
    }
    std::vector<Circuit> circuits;
    for (auto& entry : byNumber) circuits.push_back(std::move(entry.second));
    return circuits;
}

}  // namespace ram_mapper

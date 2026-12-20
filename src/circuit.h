/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// circuit.h
//
// RAM mapper: the input data (benchmark circuits and their
// logical RAMs) and how it is read.

#ifndef RAM_MAPPER_CIRCUIT_H
#define RAM_MAPPER_CIRCUIT_H

#include <string>
#include <vector>

namespace ram_mapper {

// The four RAM modes of the handout.
enum class RamMode { Rom, SinglePort, SimpleDualPort, TrueDualPort };

// One logical RAM of a circuit.
struct LogicalRam {
    int ramId = 0;
    RamMode mode = RamMode::SinglePort;
    long depth = 0;  // number of words
    long width = 0;  // bits per word
};

// One benchmark circuit.
struct Circuit {
    int number = 0;
    long logicBlocks = 0;  // logic blocks used by normal logic
    std::vector<LogicalRam> rams;
};

// The name of a mode as the input and mapping files write it.
const char* modeName(RamMode mode);

// Reads `text` as a mode name. Returns false if it is not one.
bool parseMode(const std::string& text, RamMode& mode);

// Reads the RAM file and the logic block file of the lab; one circuit each.
// Throws if a file cannot be read, or if the circuits are not numbered 0 to
// N-1 (N from "Num_Circuits N") with a logic block count for each.
std::vector<Circuit> readCircuits(const std::string& ramFile, const std::string& logicFile);

}  // namespace ram_mapper

#endif  // RAM_MAPPER_CIRCUIT_H

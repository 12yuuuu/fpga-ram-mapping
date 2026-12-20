/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// command_line.h
//
// RAM mapper: the command line (flags, help text).

#ifndef RAM_MAPPER_COMMAND_LINE_H
#define RAM_MAPPER_COMMAND_LINE_H

#include <string>
#include <vector>

#include "architecture.h"
#include "search.h"

namespace ram_mapper {

// Everything the command line asks for.
struct CommandLine {
    Architecture arch;
    MapperSettings settings;
    bool printTable = false;
    bool fastSearch = false;  // map with the quick search that the experiments rank with
    bool explore = false;
    bool exploreMany = false;
    std::string circuitCsv;  // "" means do not write it
    std::string sweepKind;   // "", "none" or "lutram"
    std::string sweepCsv;
    std::vector<std::string> files;  // RAM file, logic block file, then the mapping file if given
    bool helpAsked = false;          // -h
    std::string problem;             // why the command line cannot run ("" if it can)
};

// Prints the help text.
void printHelp();

// Reads the command line. Returns false if it asks for help (-h) or cannot
// run; then `command.problem` says why (it is empty for -h). Throws if a flag
// value is not a whole number.
bool parseCommandLine(int argc, char* argv[], CommandLine& command);

}  // namespace ram_mapper

#endif  // RAM_MAPPER_COMMAND_LINE_H

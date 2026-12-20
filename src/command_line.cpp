/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// command_line.cpp
//
// RAM mapper: reading the command line.

#include "command_line.h"

#include <algorithm>
#include <iostream>
#include <iterator>
#include <stdexcept>

#include "constants.h"
#include "mapper.h"

namespace ram_mapper {

namespace {

// `text` read as a whole number. Throws if it is not one (for example "8k").
long wholeNumber(const char* text) {
    const std::string word = text;
    size_t used = 0;
    long value = 0;
    try {
        value = std::stol(word, &used);
    } catch (const std::exception&) {
        used = 0;
    }
    if (used == 0 || used != word.size()) throw std::runtime_error("not a whole number: " + word);
    return value;
}

// What one flag does with the values that follow it on the command line.
typedef void (*FlagAction)(CommandLine& command, char* values[]);

// One flag: its name, how many values follow it, and what it sets.
struct FlagRule {
    const char* name;
    int valueCount;
    FlagAction apply;
};

// Every flag except -h (see printHelp for what each one means).
const FlagRule kFlagRules[] = {
    {"-d", 0, [](CommandLine& c, char**) { c.arch = stratixFourLikeArchitecture(); }},
    {"-l", 2, [](CommandLine& c, char** v) { addLutram(c.arch, wholeNumber(v[0]), wholeNumber(v[1])); }},
    {"-b", 4,
     [](CommandLine& c, char** v) {
         addBlockRam(c.arch, wholeNumber(v[0]), wholeNumber(v[1]), wholeNumber(v[2]), wholeNumber(v[3]));
     }},
    {"-s", 1, [](CommandLine& c, char** v) { c.settings.strategy = v[0]; }},
    {"-t", 0, [](CommandLine& c, char**) { c.printTable = true; }},
    {"--explore", 0, [](CommandLine& c, char**) { c.explore = true; }},
    {"--explore-many", 0, [](CommandLine& c, char**) { c.exploreMany = true; }},
    {"--csv", 1, [](CommandLine& c, char** v) { c.circuitCsv = v[0]; }},
    {"--fast", 0, [](CommandLine& c, char**) { c.fastSearch = true; }},
    {"--options", 1, [](CommandLine& c, char** v) { c.settings.optionsFile = v[0]; }},
    {"--trace", 1, [](CommandLine& c, char** v) { c.settings.traceFile = v[0]; }},
    {"--sweep", 2,
     [](CommandLine& c, char** v) {
         c.sweepKind = v[0];
         c.sweepCsv = v[1];
     }},
};

// The rule of a flag, or nullptr if `word` is not a flag (then it is a file name).
const FlagRule* findFlagRule(const std::string& word) {
    for (const FlagRule& rule : kFlagRules) {
        if (word == rule.name) return &rule;
    }
    return nullptr;
}

// Why the command line cannot run, or "" if it can: it needs a known strategy,
// the two input files (and at most a mapping file after them), and an
// architecture the mapper can use (the sweep and --explore-many make their own).
std::string commandLineProblem(const CommandLine& command) {
    const std::string& strategy = command.settings.strategy;
    if (std::find(std::begin(kStrategyNames), std::end(kStrategyNames), strategy) == std::end(kStrategyNames)) {
        return "unknown strategy: " + strategy;
    }
    if (!command.sweepKind.empty() && command.sweepKind != "none" && command.sweepKind != "lutram") {
        return "--sweep takes none or lutram, not " + command.sweepKind;
    }
    for (const std::string& file : command.files) {
        if (file.size() > 1 && file[0] == '-') return "unknown flag: " + file;
    }
    if (command.files.size() < 2) return "give the logical RAM file and the logic block file";
    if (command.files.size() > 3) return "too many file names: " + command.files[3];
    bool archNeeded = command.sweepKind.empty() && !command.exploreMany;
    return archNeeded ? architectureProblem(command.arch) : "";
}

}  // namespace

// Prints the help text.
void printHelp() {
    std::cout << "Usage: ram_mapper [options] <logical_rams.txt> <logic_block_count.txt> [mapping output file]\n"
                 "Architecture (same flags as the checker; types are numbered in the order given):\n";
    std::cout << "  -d                         Stratix-IV-like: " << kStratixFourLikeFlags << "\n";
    std::cout << "  -l <A> <B>                 LUTRAM: B of every A+B logic blocks can be LUTRAM\n"
                 "  -b <bits> <width> <A> <B>  block RAM: B RAMs for every A logic blocks\n"
                 "                             (up to 3 RAM types, or 2 block RAM types + LUTRAM;\n"
                 "                             the width must be a power of two, as for the checker)\n"
                 "Mapping:\n"
                 "  -s <strategy>              simple | balanced | shared | split | wide | whole |\n"
                 "                             mixed | stacked (default)\n"
                 "  -t                         print one table row per circuit\n"
                 "  --csv <file>               also save one line per circuit for charts\n"
                 "  --options <file>           also save every option of every RAM (exact check of the report)\n"
                 "  --fast                     map with the quick search the experiments use for ranking\n"
                 "  --trace <file>             also save every step of the search, for show_mapping.py\n"
                 "Experiments (no mapping file is written):\n"
                 "  --sweep none|lutram <csv>  Table 2 (none) or Table 3 (lutram): one block RAM size at a time\n"
                 "  --explore                  improve the given architecture step by step (part g)\n"
                 "  --explore-many             the same from 11 built-in start architectures (slow)\n";
}

// Reads the command line. Returns false if it asks for help (-h) or cannot
// run; then `command.problem` says why (it is empty for -h).
bool parseCommandLine(int argc, char* argv[], CommandLine& command) {
    for (int i = 1; i < argc; ++i) {
        std::string word = argv[i];
        if (word == "-h") {
            command.helpAsked = true;
            return false;
        }
        const FlagRule* rule = findFlagRule(word);
        if (rule == nullptr) {
            command.files.push_back(word);
        } else if (i + rule->valueCount < argc) {
            rule->apply(command, argv + i + 1);
            i += rule->valueCount;
        } else {
            command.problem = word + " needs " + std::to_string(rule->valueCount) + " values after it";
            return false;
        }
    }
    command.problem = commandLineProblem(command);
    return command.problem.empty();
}

}  // namespace ram_mapper

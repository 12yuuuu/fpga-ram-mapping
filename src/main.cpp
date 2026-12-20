/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// main.cpp
//
// RAM mapper.
// It reads the logical RAMs of every benchmark circuit and an FPGA memory
// architecture, picks physical RAMs for each logical RAM, writes a mapping
// file for the course checker, and reports the FPGA area.
//
// Build:  make            (g++ -std=c++17 -O2 -pthread -ffp-contract=off src/*.cpp -o ram_mapper)
// Run:    ./ram_mapper -d logical_rams.txt logic_block_count.txt mapping.txt
// Help:   ./ram_mapper -h
//
// How the mapper works, one circuit at a time (the strategies are listed in mapper.h):
//   1. List the ways ("options") to build every logical RAM.
//        options.cpp  one RAM type; sharing one block RAM between two RAMs
//        stacks.cpp   stacks in depth (blocks of different depths and types)
//        mixing.cpp   the word cut across RAM types; the full option list
//        problem.cpp  the pieces of a circuit and their option lists
//   2. Price search: every resource (logic, LUTRAM, each block RAM type)
//      gets a price, every RAM takes its cheapest option, and the resource
//      that needs the most tiles gets more expensive. Repeat.  (price_search.cpp)
//   3. Binary search on the number of tiles. A repair step tests each count:
//      it changes one RAM at a time until no resource needs more tiles.
//      Done twice, a long and a short search; the better plan is kept.  (search.cpp, repair.cpp)
//   4. Whole numbers: prove which tile counts are impossible and try the
//      ones that are left.  (search.cpp)
//   5. Second try with a smaller list, only while the plan is not proved
//      optimal (more tiles than the lower bound): map again with the smaller
//      option set of "split" and keep the plan with fewer tiles.  (mapper.cpp)
//   The final mapping is counted again from the chosen options (usage.cpp,
//   mapper.cpp) and written in the checker's format (output.cpp).
//
// Rules from the lab handout (section 4.4.3) that the mapper keeps:
//   - at most 16 physical RAMs in depth for any bit of a logical RAM;
//   - extra LUTs are counted by the handout's recipe (see extraLutsFor).
//
// Experiments for the architecture part of the lab:
//   --sweep none|lutram <csv>   try one block RAM size at a time     (sweep.cpp)
//   --explore                   improve an architecture step by step (explore.cpp)
//   --explore-many              the same from 11 built-in start architectures
// Checking the search (option_files.cpp; the integer-program check itself is
// a separate script, described in the report, and not part of the mapper):
//   --options <file>            save every option of every RAM
// The words used in all files are explained in constants.h.

#include <ctime>
#include <exception>
#include <iostream>
#include <vector>

#include "circuit.h"
#include "command_line.h"
#include "evaluate.h"
#include "explore.h"
#include "mapper.h"
#include "output.h"
#include "sweep.h"

namespace ram_mapper {

namespace {

// Maps all circuits and writes the results the command line asks for. The
// CPU time printed covers the mapping only (not reading and writing files).
void runMapper(CommandLine& command, const std::vector<Circuit>& circuits) {
    if (command.fastSearch) command.settings = fastSettings(command.settings);
    std::clock_t start = std::clock();
    std::vector<CircuitResult> results = mapAllCircuits(command.arch, circuits, command.settings);
    double seconds = static_cast<double>(std::clock() - start) / CLOCKS_PER_SEC;
    if (command.files.size() >= 3) writeMappingFile(command.files[2], results);
    if (command.printTable) printTable(command.arch, results);
    if (!command.circuitCsv.empty()) writeCircuitCsv(command.circuitCsv, command.arch, results);
    printSummary(command.arch, command.settings, results, seconds);
}

// Runs what the command line asks for: one of the experiments, or the mapper.
void run(CommandLine& command) {
    std::vector<Circuit> circuits = readCircuits(command.files[0], command.files[1]);
    if (!command.sweepKind.empty()) {
        runSingleBramSweep(circuits, command.sweepKind == "lutram", command.settings, command.sweepCsv);
    } else if (command.explore) {
        exploreArchitecture(command.arch, circuits, command.settings);
    } else if (command.exploreMany) {
        exploreManyStarts(circuits, command.settings);
    } else {
        runMapper(command, circuits);
    }
}

}  // namespace

}  // namespace ram_mapper

// Reads the command line and runs it. Returns 0 when done or after -h, and 1
// on an error or a command line that cannot run (the error is printed).
int main(int argc, char* argv[]) {
    ram_mapper::CommandLine command;
    try {
        if (!ram_mapper::parseCommandLine(argc, argv, command)) {
            ram_mapper::printHelp();
            if (command.helpAsked) return 0;
            std::cerr << "Error: " << command.problem << "\n";
            return 1;
        }
        ram_mapper::run(command);
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << "\n";
        return 1;
    }
    return 0;
}

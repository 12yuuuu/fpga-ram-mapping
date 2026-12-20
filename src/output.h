/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// output.h
//
// RAM mapper: the mapping file for the checker, the table and
// CSV file per circuit, and the summary printed at the end.

#ifndef RAM_MAPPER_OUTPUT_H
#define RAM_MAPPER_OUTPUT_H

#include <string>
#include <vector>

#include "architecture.h"
#include "mapper.h"
#include "search.h"

namespace ram_mapper {

const int kAreaDigits = 5;  // digits after the point when an area is printed (scientific)
const int kFileDigits = 6;  // the same in CSV files

// Writes the mapping file in the checker's format.
void writeMappingFile(const std::string& path, const std::vector<CircuitResult>& results);

// Prints one table row per circuit (option -t).
void printTable(const Architecture& arch, const std::vector<CircuitResult>& results);

// Saves one line per circuit, for making charts (option --csv).
void writeCircuitCsv(const std::string& path, const Architecture& arch, const std::vector<CircuitResult>& results);

// Prints the strategy, the geometric average area, the bounds and the CPU time.
void printSummary(const Architecture& arch, const MapperSettings& settings, const std::vector<CircuitResult>& results,
                  double seconds);

}  // namespace ram_mapper

#endif  // RAM_MAPPER_OUTPUT_H

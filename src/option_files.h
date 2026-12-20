/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// option_files.h
//
// RAM mapper: the side file for the exact check of the report
// (an integer-program script that is not part of the mapper). --options
// writes every option of every piece as whole numbers.

#ifndef RAM_MAPPER_OPTION_FILES_H
#define RAM_MAPPER_OPTION_FILES_H

#include <ostream>

#include "architecture.h"
#include "problem.h"

namespace ram_mapper {

// First lines of the options file: the RAM types of the architecture.
void writeOptionsHeader(std::ostream& out, const Architecture& arch);

// Every option of every piece of one circuit (see option_files.cpp).
void writeOptions(std::ostream& out, const CircuitProblem& problem);

}  // namespace ram_mapper

#endif  // RAM_MAPPER_OPTION_FILES_H

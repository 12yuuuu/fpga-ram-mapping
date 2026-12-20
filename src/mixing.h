/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// mixing.h
//
// RAM mapper, step 1c: options that cut the word of one RAM
// across RAM types, and the full list of options for one RAM.

#ifndef RAM_MAPPER_MIXING_H
#define RAM_MAPPER_MIXING_H

#include <vector>

#include "architecture.h"
#include "circuit.h"
#include "options.h"
#include "stacks.h"

namespace ram_mapper {

// All options for one RAM. With `stacks` given (may be an empty list), the
// mixed options (word cut across RAM types, parts may be stacks) are added too.
std::vector<Option> enumerateOptions(const Architecture& arch, const LogicalRam& ram, Sharing sharing,
                                     const std::vector<PartShape>* stacks);

}  // namespace ram_mapper

#endif  // RAM_MAPPER_MIXING_H

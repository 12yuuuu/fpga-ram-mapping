/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// sweep.h
//
// RAM mapper, Tables 2 and 3 of the lab: architectures with one
// block RAM type, one size at a time from 1k to 128k bits (--sweep).

#ifndef RAM_MAPPER_SWEEP_H
#define RAM_MAPPER_SWEEP_H

#include <string>
#include <vector>

#include "circuit.h"
#include "search.h"

namespace ram_mapper {

// For every block RAM size, finds the best widest word and logic blocks per
// RAM, with (`withLutram`) or without 50% LUTRAM. Every trial is saved in the
// CSV file; the table printed holds the best area of each size.
void runSingleBramSweep(const std::vector<Circuit>& circuits, bool withLutram, const MapperSettings& settings,
                        const std::string& csvPath);

}  // namespace ram_mapper

#endif  // RAM_MAPPER_SWEEP_H

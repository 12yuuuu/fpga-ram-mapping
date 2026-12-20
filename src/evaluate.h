/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// evaluate.h
//
// RAM mapper, architecture experiments (Part B of the lab):
// the area of an architecture over all circuits, several architectures at a
// time on separate processor cores.

#ifndef RAM_MAPPER_EVALUATE_H
#define RAM_MAPPER_EVALUATE_H

#include <vector>

#include "architecture.h"
#include "circuit.h"
#include "search.h"

namespace ram_mapper {

// Geometric average area of each architecture (infinity if some RAM cannot be
// built on it). Only the architecture experiments use more than one core.
std::vector<double> evaluateArchitectures(const std::vector<Architecture>& architectures,
                                          const std::vector<Circuit>& circuits, const MapperSettings& settings);

// The quick search the experiments use to rank architectures (and --fast).
MapperSettings fastSettings(const MapperSettings& settings);

}  // namespace ram_mapper

#endif  // RAM_MAPPER_EVALUATE_H

/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// explore.h
//
// RAM mapper, part (g) of the lab: improving an architecture
// step by step (hill climbing), from one start (--explore) or from several
// very different starts (--explore-many).

#ifndef RAM_MAPPER_EXPLORE_H
#define RAM_MAPPER_EXPLORE_H

#include <vector>

#include "architecture.h"
#include "circuit.h"
#include "search.h"

namespace ram_mapper {

// Part (g): improve one architecture. First with the quick search, then from
// where that ends with the full mapper.
void exploreArchitecture(const Architecture& start, const std::vector<Circuit>& circuits,
                         const MapperSettings& settings);

// Part (g), wider search: climb from several very different architectures,
// because one climb only finds the best architecture near its start.
void exploreManyStarts(const std::vector<Circuit>& circuits, const MapperSettings& settings);

}  // namespace ram_mapper

#endif  // RAM_MAPPER_EXPLORE_H

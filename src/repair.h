/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// repair.h
//
// RAM mapper, step 3a: the repair step. It changes the plan
// one piece at a time until no resource needs more than a target number of
// tiles (local search, with kicks out of dead ends).

#ifndef RAM_MAPPER_REPAIR_H
#define RAM_MAPPER_REPAIR_H

#include "constants.h"
#include "problem.h"

namespace ram_mapper {

// Repair step. Change the plan until no resource needs more than `target`
// tiles. Returns false if it gets stuck. `price` says how much each resource
// costs (the guide prices of the price search). `thorough` also allows
// changes that only even out the load, and kicks out of dead ends.
bool reachTarget(const CircuitProblem& problem, long target, Plan& plan, const PerResource& price, bool thorough);

}  // namespace ram_mapper

#endif  // RAM_MAPPER_REPAIR_H

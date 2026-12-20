/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// evaluate.cpp
//
// RAM mapper: the area of architectures, in parallel.

#include "evaluate.h"

#include <algorithm>
#include <future>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <thread>

#include "mapper.h"

namespace ram_mapper {

namespace {

const unsigned kMaxThreads = 8;  // cores the architecture experiments may use

// Strategies that take much longer than "split" (far longer on chips with
// small block RAMs); the experiments rank architectures with "split" instead.
const char* const kSlowStrategies[] = {"wide", "whole", "mixed", "stacked"};

// Geometric average area on this architecture. If some RAM cannot be built
// on it at all, the answer is "infinitely large", so the search skips it.
double evaluateArchitecture(const Architecture& arch, const std::vector<Circuit>& circuits,
                            const MapperSettings& settings) {
    try {
        MapperSettings quiet = settings;
        quiet.optionsFile.clear();  // many architectures are mapped at once here
        quiet.traceFile.clear();
        return geometricMeanArea(mapAllCircuits(arch, circuits, quiet));
    } catch (const std::runtime_error&) {
        return std::numeric_limits<double>::infinity();
    }
}

// Start mapping one architecture on a thread of its own.
std::future<double> startEvaluation(const Architecture& arch, const std::vector<Circuit>& circuits,
                                    const MapperSettings& settings) {
    return std::async(std::launch::async,
                      [&arch, &circuits, &settings] { return evaluateArchitecture(arch, circuits, settings); });
}

}  // namespace

// Geometric average area of each architecture, several at a time on separate
// processor cores.
std::vector<double> evaluateArchitectures(const std::vector<Architecture>& architectures,
                                          const std::vector<Circuit>& circuits, const MapperSettings& settings) {
    std::vector<double> areas(architectures.size());
    size_t atOnce = std::min(kMaxThreads, std::max(1U, std::thread::hardware_concurrency()));
    for (size_t first = 0; first < architectures.size(); first += atOnce) {
        size_t end = std::min(architectures.size(), first + atOnce);
        std::vector<std::future<double>> running;
        for (size_t i = first; i < end; ++i) running.push_back(startEvaluation(architectures[i], circuits, settings));
        for (size_t i = first; i < end; ++i) areas[i] = running[i - first].get();
    }
    return areas;
}

// The quick search the experiments use to rank architectures: a short price
// search, no thorough repair, no second search. The slow strategies are
// replaced by "split"; the best architectures are always mapped again with
// the real strategy.
MapperSettings fastSettings(const MapperSettings& settings) {
    MapperSettings fast = settings;
    fast.priceIterations = kShortSearchIterations;
    fast.thoroughRepair = false;
    fast.alsoShortSearch = false;
    auto isSlow = [&](const char* name) { return fast.strategy == name; };
    if (std::any_of(std::begin(kSlowStrategies), std::end(kSlowStrategies), isSlow)) fast.strategy = "split";
    return fast;
}

}  // namespace ram_mapper

/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// repair.cpp
//
// RAM mapper, step 3a: the repair step (local search with
// kicks out of dead ends).

#include "repair.h"

#include <algorithm>
#include <array>
#include <set>
#include <utility>
#include <vector>

#include "price_search.h"
#include "usage.h"

namespace ram_mapper {

namespace {

const long kRepairStepsBase = 2000;     // changes one repair may make: this many,
const long kRepairStepsPerPiece = 4;    //   plus this many per piece
const size_t kKicksTried = 12;          // kicks tried at one dead end
const int kMaxKicks = 40;               // dead ends one repair may kick out of
const double kExcessTolerance = 1e-9;   // smaller changes of the excess count as none
const double kSpreadTolerance = 1e-12;  // smaller changes of the load spread count as none

// One change of the plan: piece `ram` takes option `option`.
struct Move {
    int ram = -1;
    int option = -1;
    double costPerGain = 0;  // priced tiles paid per unit of improvement; smaller is better
};

// One kind of change: a piece with option list `list` goes from choice `from`
// to choice `to`. Equal pieces make the same kind of change.
struct MoveKind {
    int list = -1;
    int from = -1;
    int to = -1;
};

// What a change adds: blocks of each block RAM type, then LUTRAM blocks, then LUTs.
typedef std::array<long, kMaxRamTypes + 2> UseChange;

// A kick: one change that takes load off a resource that overflows, even
// though it puts more load somewhere else.
struct Kick {
    Move move;
    double costPerRelief = 0;  // priced tiles paid per tile of relief; smaller is better
    UseChange change{};
};

// Of kicks that change the resource use in the same way, only the first one.
std::vector<Kick> differentKicks(const std::vector<Kick>& kicks) {
    std::set<UseChange> seen;
    std::vector<Kick> different;
    for (const Kick& kick : kicks) {
        if (seen.insert(kick.change).second) different.push_back(kick);
    }
    return different;
}

// One run of the repair step: bring a plan down to `target` tiles.
class Repair {
  public:
    // A repair of plans of `problem` to `target` tiles, guided by `price`.
    Repair(const CircuitProblem& problem, long target, const PerResource& price)
        : problem_(problem),
          arch_(*problem.arch),
          logicBlocks_(problem.circuit->logicBlocks),
          target_(target),
          price_(price),
          stepsLeft_(kRepairStepsPerPiece * static_cast<long>(problem.pieces.size()) + kRepairStepsBase) {}

    bool run(Plan& plan, bool thorough);

  private:
    Needs needsOf(const Plan& plan) const;
    double smoothLoad(const Usage& usage, int resource) const;
    double tilesOver(long tiles, double smooth) const;
    double excessOf(const Usage& usage, const Needs& needs) const;
    double spreadOf(const Usage& usage) const;
    bool typeOverflows(int type, const Needs& needs) const;
    bool usesOverflowingResource(const Option& option, const Needs& needs) const;
    double priceChange(const Plan& plan, int piece, int option) const;
    void applyMove(Plan& plan, const Move& move) const;
    void notePath(const Plan& plan, char kind) const;
    template <typename Visit>
    void forEachChange(Plan& plan, const Needs& needs, bool overflowingRamsOnly, Visit visit);
    bool findBestMove(Plan& plan, const Needs& needs, bool overflowingRamsOnly, const MoveKind& forbidden, Move& best);
    void improveStepByStep(Plan& plan, bool allowBalancingMoves, const MoveKind& forbidden);
    double overflowExcess(const Needs& now, const Needs& trial, const Usage& usage) const;
    Kick makeKick(const Plan& plan, const Usage& before, int piece, int option, double relief) const;
    std::vector<Kick> kicksFor(Plan& plan, const Needs& needs);
    void forgetFailedKick(size_t pathMark) const;
    bool tryKick(Plan& plan, const Kick& kick, double excessBefore);
    bool kickOutOfDeadEnd(Plan& plan);

    const CircuitProblem& problem_;
    const Architecture& arch_;
    long logicBlocks_;  // the circuit's own logic blocks
    long target_;       // tiles the plan must fit in
    const PerResource& price_;
    long stepsLeft_;  // changes this repair may still make
};

// Tiles the plan needs now.
Needs Repair::needsOf(const Plan& plan) const { return computeNeeds(arch_, logicBlocks_, plan.usage); }

// The load on one resource in fractions of a tile, the circuit's own logic blocks included.
double Repair::smoothLoad(const Usage& usage, int resource) const {
    return usage.smoothTiles[resource] + (resource == kLogicResource ? logicBlocks_ : 0);
}

// How far one resource is above the target, counted once in whole tiles
// (`tiles`) and once in fractions of a tile (`smooth`).
double Repair::tilesOver(long tiles, double smooth) const {
    return std::max(0L, tiles - target_) + std::max(0.0, smooth - target_);
}

// How far the plan is from fitting in the target: tiles above the target,
// summed over the resources (see tilesOver).
double Repair::excessOf(const Usage& usage, const Needs& needs) const {
    double excess = 0;
    for (int r = 0; r < kNumResources; ++r) excess += tilesOver(needs.tiles[r], smoothLoad(usage, r));
    return excess;
}

// Sum of the squared loads (as fractions of the target); smaller is more even.
double Repair::spreadOf(const Usage& usage) const {
    double spread = 0;
    for (int r = 0; r < kNumResources; ++r) {
        double load = smoothLoad(usage, r) / target_;
        spread += load * load;
    }
    return spread;
}

// True if blocks of RAM type `type` use a resource above the target.
bool Repair::typeOverflows(int type, const Needs& needs) const {
    bool logicOver = needs.tiles[kLogicResource] > target_;
    if (arch_.types[type].isLutram) return logicOver || needs.tiles[kLutramResource] > target_;
    return needs.tiles[bramResource(type)] > target_;
}

// True if the option uses a resource above the target.
bool Repair::usesOverflowingResource(const Option& option, const Needs& needs) const {
    bool logicOver = needs.tiles[kLogicResource] > target_;
    if (option.extraLuts > 0 && logicOver) return true;
    if (typeOverflows(option.type, needs)) return true;
    return std::any_of(option.extraGroups.begin(), option.extraGroups.end(),
                       [&](const ExtraGroup& group) { return typeOverflows(group.type, needs); });
}

// Priced tiles that piece `piece` pays more when it takes option `option`.
double Repair::priceChange(const Plan& plan, int piece, int option) const {
    const std::vector<Option>& options = problem_.optionsOf(piece);
    return pricedTiles(price_, options[option]) - pricedTiles(price_, options[plan.choice[piece]]);
}

// Make one change of the plan.
void Repair::applyMove(Plan& plan, const Move& move) const {
    const std::vector<Option>& options = problem_.optionsOf(move.ram);
    applyOption(arch_, plan.usage, options[plan.choice[move.ram]], -1);
    plan.choice[move.ram] = move.option;
    applyOption(arch_, plan.usage, options[move.option], +1);
}

// --trace only: add one point to the repair path.
void Repair::notePath(const Plan& plan, char kind) const {
    if (problem_.repairPath == nullptr) return;
    problem_.repairPath->points.push_back({excessOf(plan.usage, needsOf(plan)), kind});
}

// Calls visit(piece, option) for every single change of the plan (one piece
// takes another option), with that change already applied to plan.usage.
// Equal pieces that made the same choice have the same changes, so only the
// first piece of each such group is visited. With `overflowingRamsOnly` only
// pieces that use a resource above the target are visited.
template <typename Visit>
void Repair::forEachChange(Plan& plan, const Needs& needs, bool overflowingRamsOnly, Visit visit) {
    std::set<std::pair<int, int>> seen;  // (option list, current choice)
    for (int i = 0; i < static_cast<int>(problem_.pieces.size()); ++i) {
        const std::vector<Option>& options = problem_.optionsOf(i);
        const Option& current = options[plan.choice[i]];
        if (overflowingRamsOnly && !usesOverflowingResource(current, needs)) continue;
        if (!seen.insert({problem_.listOf[i], plan.choice[i]}).second) continue;
        applyOption(arch_, plan.usage, current, -1);
        for (int j = 0; j < static_cast<int>(options.size()); ++j) {
            if (j == plan.choice[i]) continue;
            applyOption(arch_, plan.usage, options[j], +1);
            visit(i, j);
            applyOption(arch_, plan.usage, options[j], -1);
        }
        applyOption(arch_, plan.usage, current, +1);
    }
}

// Find the best single change (one RAM to another option). A change must
// lower the excess above the target, or keep it and even out the load.
// Among those, take the one that pays the fewest priced tiles per unit gained,
// so RAMs that are almost as cheap elsewhere move first.
// Changes of the kind `forbidden` are skipped.
bool Repair::findBestMove(Plan& plan, const Needs& needs, bool overflowingRamsOnly, const MoveKind& forbidden,
                          Move& best) {
    best = Move();
    double excessNow = excessOf(plan.usage, needs);
    double spreadNow = spreadOf(plan.usage);
    bool bestLowersExcess = false;
    forEachChange(plan, needs, overflowingRamsOnly, [&](int i, int j) {
        bool isForbidden =
            problem_.listOf[i] == forbidden.list && plan.choice[i] == forbidden.from && j == forbidden.to;
        if (isForbidden) return;
        double excess = excessOf(plan.usage, needsOf(plan));
        double spread = spreadOf(plan.usage);
        bool lowersExcess = excess < excessNow - kExcessTolerance;
        bool evensLoad =
            !lowersExcess && excess < excessNow + kExcessTolerance && spread < spreadNow - kSpreadTolerance;
        if (!lowersExcess && (!evensLoad || bestLowersExcess)) return;
        double gain = lowersExcess ? excessNow - excess : spreadNow - spread;
        double costPerGain = priceChange(plan, i, j) / gain;
        bool better = best.ram < 0 || (lowersExcess && !bestLowersExcess) || costPerGain < best.costPerGain;
        if (!better) return;
        best = {i, j, costPerGain};
        bestLowersExcess = lowersExcess;
    });
    return best.ram >= 0;
}

// Change one RAM at a time until no resource needs more than the target,
// or until no single change helps.
void Repair::improveStepByStep(Plan& plan, bool allowBalancingMoves, const MoveKind& forbidden) {
    while (stepsLeft_-- > 0) {
        Needs needs = needsOf(plan);
        if (needs.required <= target_) break;
        Move move;
        bool found = findBestMove(plan, needs, true, forbidden, move);
        if (!found && allowBalancingMoves) found = findBestMove(plan, needs, false, forbidden, move);
        if (!found) break;
        applyMove(plan, move);
        notePath(plan, 'm');
    }
}

// Excess counted only on the resources that overflow in `now`: the tiles of
// `trial` and the fractional load of `usage` above the target.
double Repair::overflowExcess(const Needs& now, const Needs& trial, const Usage& usage) const {
    double part = 0;
    for (int r = 0; r < kNumResources; ++r) {
        if (now.tiles[r] <= target_) continue;
        part += tilesOver(trial.tiles[r], smoothLoad(usage, r));
    }
    return part;
}

// The kick "piece `piece` takes option `option`", whose usage is already in
// `plan` (`before` is the usage without it); it gives `relief` tiles of relief.
Kick Repair::makeKick(const Plan& plan, const Usage& before, int piece, int option, double relief) const {
    Kick kick;
    kick.move.ram = piece;
    kick.move.option = option;
    kick.costPerRelief = priceChange(plan, piece, option) / relief;
    for (int t = 0; t < kMaxRamTypes; ++t) kick.change[t] = plan.usage.bramBlocks[t] - before.bramBlocks[t];
    kick.change[kMaxRamTypes] = plan.usage.lutramBlocks - before.lutramBlocks;
    kick.change[kMaxRamTypes + 1] = plan.usage.extraLuts - before.extraLuts;
    return kick;
}

// All kicks for this plan, the cheapest first. Of kicks that change the
// resource use in the same way only the cheapest is kept.
std::vector<Kick> Repair::kicksFor(Plan& plan, const Needs& needs) {
    const Usage before = plan.usage;
    double overflowNow = overflowExcess(needs, needs, plan.usage);
    std::vector<Kick> kicks;
    forEachChange(plan, needs, true, [&](int i, int j) {
        double relief = overflowNow - overflowExcess(needs, needsOf(plan), plan.usage);
        if (relief > kExcessTolerance) kicks.push_back(makeKick(plan, before, i, j, relief));
    });
    std::stable_sort(kicks.begin(), kicks.end(),
                     [](const Kick& a, const Kick& b) { return a.costPerRelief < b.costPerRelief; });
    return differentKicks(kicks);
}

// --trace only: forget the path of a kick that did not help (the points
// after `pathMark`) and count it.
void Repair::forgetFailedKick(size_t pathMark) const {
    if (problem_.repairPath == nullptr) return;
    problem_.repairPath->points.resize(pathMark);
    ++problem_.repairPath->failedKicks;
}

// Apply one kick to a copy of the plan, then improve step by step again (the
// kick itself may not be undone). Keeps the result in `plan` and returns true
// if it ends with less excess than `excessBefore`.
bool Repair::tryKick(Plan& plan, const Kick& kick, double excessBefore) {
    Plan trial = plan;
    MoveKind undo;  // the change that would take the kick back
    undo.list = problem_.listOf[kick.move.ram];
    undo.from = kick.move.option;
    undo.to = plan.choice[kick.move.ram];
    size_t pathMark = problem_.repairPath ? problem_.repairPath->points.size() : 0;  // --trace
    applyMove(trial, kick.move);
    notePath(trial, 'k');
    improveStepByStep(trial, true, undo);
    if (excessOf(trial.usage, needsOf(trial)) < excessBefore - kExcessTolerance) {
        plan = trial;
        return true;
    }
    forgetFailedKick(pathMark);
    return false;
}

// A dead end: no single change helps, but two or more changes together may.
// Try the cheapest kicks and keep the first one that ends with less excess
// than before (see tryKick).
bool Repair::kickOutOfDeadEnd(Plan& plan) {
    Needs needs = needsOf(plan);
    double excessNow = excessOf(plan.usage, needs);
    std::vector<Kick> kicks = kicksFor(plan, needs);
    if (kicks.size() > kKicksTried) kicks.resize(kKicksTried);
    for (const Kick& kick : kicks) {
        if (stepsLeft_ <= 0) break;
        if (tryKick(plan, kick, excessNow)) return true;
    }
    return false;
}

// Change the plan until no resource needs more than the target. Returns
// false if it gets stuck. `thorough` also allows changes that only even out
// the load, and kicks out of dead ends.
bool Repair::run(Plan& plan, bool thorough) {
    if (problem_.repairPath != nullptr) *problem_.repairPath = RepairPath();  // --trace
    notePath(plan, 's');
    improveStepByStep(plan, thorough, MoveKind());
    for (int kick = 0; thorough && kick < kMaxKicks; ++kick) {
        if (needsOf(plan).required <= target_) break;
        if (!kickOutOfDeadEnd(plan)) break;
    }
    plan.tiles = needsOf(plan).required;
    return plan.tiles <= target_;
}

}  // namespace

// Repair step: see repair.h.
bool reachTarget(const CircuitProblem& problem, long target, Plan& plan, const PerResource& price, bool thorough) {
    Repair repair(problem, target, price);
    return repair.run(plan, thorough);
}

}  // namespace ram_mapper

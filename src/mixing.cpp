/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// mixing.cpp
//
// RAM mapper, step 1c: mixed options (the word of one RAM cut
// across two or three shapes of different RAM types, each part possibly a
// stack), and the full list of options for one RAM.

#include "mixing.h"

#include <algorithm>
#include <array>
#include <numeric>
#include <set>
#include <utility>

namespace ram_mapper {

namespace {

// What an option uses: LUTRAM blocks, LUTs, then blocks of each block RAM type.
typedef std::array<long, 2 + kMaxRamTypes> ResourceUse;
const int kUseLutramBlocks = 0;
const int kUseLuts = 1;
const int kUseFirstBram = 2;

// One part of a mixed option: a shape and the bits of the word it holds.
typedef std::pair<const PartShape*, long> Part;

// The mixed options of one RAM, collected while they are built.
struct MixList {
    const LogicalRam* ram = nullptr;
    std::vector<Option> found;
};

// Add the groups of blocks that hold `bits` bits of the word in `shape`.
void appendGroups(std::vector<ExtraGroup>& groups, const PartShape& shape, long bits) {
    for (size_t entry = 0; entry < shape.size(); ++entry) {
        const Rows& rows = shape[entry];
        ExtraGroup group;
        group.type = rows.type;
        group.width = rows.width;
        group.depth = rows.depth;
        group.series = rows.series;
        group.parallel = ceilDiv(bits, rows.width);
        group.bits = bits;
        group.isTail = entry > 0;
        groups.push_back(group);
    }
}

// What `option` uses of each resource (see ResourceUse).
ResourceUse resourceUse(const Architecture& arch, const Option& option) {
    ResourceUse use{};
    auto count = [&](int type, long blocks) {
        use[arch.types[type].isLutram ? kUseLutramBlocks : kUseFirstBram + type] += blocks;
    };
    count(option.type, option.blocks());
    for (const ExtraGroup& group : option.extraGroups) count(group.type, group.blocks());
    use[kUseLuts] = option.extraLuts;
    return use;
}

// True if `other` uses no more of anything than `use`.
bool usesNoMore(const ResourceUse& other, const ResourceUse& use) {
    for (size_t k = 0; k < use.size(); ++k) {
        if (other[k] > use[k]) return false;
    }
    return true;
}

// Keep a mixed option only if no other option uses the same or less of everything.
std::vector<Option> keepUsefulMixes(const Architecture& arch, std::vector<Option> mixes,
                                    const std::vector<Option>& single) {
    auto total = [](const ResourceUse& use) { return std::accumulate(use.begin(), use.end(), 0L); };
    // Cheapest first: an option can only be beaten by one that comes before it.
    std::sort(mixes.begin(), mixes.end(), [&](const Option& a, const Option& b) {
        return total(resourceUse(arch, a)) < total(resourceUse(arch, b));
    });
    std::vector<ResourceUse> keptUse;
    for (const Option& option : single) {
        if (!option.shared) keptUse.push_back(resourceUse(arch, option));
    }
    std::vector<Option> kept;
    for (const Option& mix : mixes) {
        ResourceUse use = resourceUse(arch, mix);
        auto beats = [&](const ResourceUse& other) { return usesNoMore(other, use); };
        if (std::any_of(keptUse.begin(), keptUse.end(), beats)) continue;
        kept.push_back(mix);
        keptUse.push_back(use);
    }
    return kept;
}

// Add the option made of `parts`, in order. The first group of the first part
// becomes the option's own group, all other groups its extra groups.
void addMix(MixList& mixes, const std::vector<Part>& parts) {
    std::vector<ExtraGroup> groups;
    Option option;
    for (const Part& part : parts) {
        appendGroups(groups, *part.first, part.second);
        option.extraLuts += shapeLutsFor(*part.first, part.second, mixes.ram->mode);
    }
    option.type = groups[0].type;
    option.width = groups[0].width;
    option.depth = groups[0].depth;
    option.series = groups[0].series;
    option.parallel = groups[0].parallel;
    option.bits = groups[0].bits;
    option.extraGroups.assign(groups.begin() + 1, groups.end());
    mixes.found.push_back(option);
}

// Bit counts below `ramWidth` that fill whole blocks of `shape` (of any of its entries).
std::set<long> wholeBlockBits(const PartShape& shape, long ramWidth) {
    std::set<long> wholeBits;
    for (const Rows& rows : shape) {
        for (long bits = rows.width; bits < ramWidth; bits += rows.width) wholeBits.insert(bits);
    }
    return wholeBits;
}

// Three parts: nearly everything in `first`; the bits left over are cut once
// more over `middle` and `last`.
void addThreePartMixes(MixList& mixes, const PartShape& first, const PartShape& middle, const PartShape& last) {
    long ramWidth = mixes.ram->width;
    long firstWidth = first[0].width;
    long mostBlocks = (ramWidth - 1) / firstWidth;
    for (long blocks = std::max(1L, mostBlocks - 1); blocks <= mostBlocks; ++blocks) {
        long left = ramWidth - blocks * firstWidth;
        for (long middleBlocks = 1; middleBlocks * middle[0].width < left; ++middleBlocks) {
            long middleBits = middleBlocks * middle[0].width;
            addMix(mixes, {{&first, blocks * firstWidth}, {&middle, middleBits}, {&last, left - middleBits}});
        }
    }
}

// All mixes that start with `first` and end with `last`; `firstBits` are the
// bit counts that fill whole blocks of `first` (see wholeBlockBits).
void addMixesOf(MixList& mixes, const std::vector<PartShape>& shapes, const PartShape& first, const PartShape& last,
                const std::set<long>& firstBits) {
    // Two parts: `first` holds whole blocks, `last` holds the bits left over.
    for (long bits : firstBits) addMix(mixes, {{&first, bits}, {&last, mixes.ram->width - bits}});
    for (const PartShape& middle : shapes) {
        if (&middle == &first || &middle == &last) continue;
        if (isStack(first) + isStack(middle) + isStack(last) > 1) continue;  // keeps the list short
        addThreePartMixes(mixes, first, middle, last);
    }
}

// Options that cut one RAM into parts for different RAM types, so that no
// block has to be left half empty: the word is cut across two or three
// shapes, and each part may be a stack (see PartShape). `single` are the
// one-type options and `stacks` the stacks worth trying for this RAM.
std::vector<Option> mixedOptions(const Architecture& arch, const LogicalRam& ram, const std::vector<Option>& single,
                                 const std::vector<PartShape>& stacks) {
    std::vector<PartShape> shapes = partShapes(arch, ram);
    shapes.insert(shapes.end(), stacks.begin(), stacks.end());
    MixList mixes;
    mixes.ram = &ram;
    for (const PartShape& first : shapes) {
        if (isStack(first)) addMix(mixes, {{&first, ram.width}});  // the whole word in one stack
        std::set<long> firstBits = wholeBlockBits(first, ram.width);
        for (const PartShape& last : shapes) {
            if (&last == &first) continue;
            bool bothPlain = !isStack(first) && !isStack(last);
            if (bothPlain && last[0].type == first[0].type) continue;  // two shapes of one RAM type gain nothing
            addMixesOf(mixes, shapes, first, last, firstBits);
        }
    }
    return keepUsefulMixes(arch, mixes.found, single);
}

}  // namespace

// All options for one RAM. With `stacks` given (may be an empty list), the
// mixed options are added too.
std::vector<Option> enumerateOptions(const Architecture& arch, const LogicalRam& ram, Sharing sharing,
                                     const std::vector<PartShape>* stacks) {
    std::vector<Option> all = singleTypeOptions(arch, ram, sharing);
    if (stacks == nullptr) return all;
    for (Option& option : mixedOptions(arch, ram, all, *stacks)) {
        setTileUsage(arch, option);
        all.push_back(option);
    }
    return all;
}

}  // namespace ram_mapper

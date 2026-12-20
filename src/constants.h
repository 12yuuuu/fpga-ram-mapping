/*
 * GenAI use: I discussed my ideas for the first version of this design with
 * Claude Opus 5.5. Claude wrote the later versions, including this file,
 * during debugging and code review, after I confirmed each change, and I
 * checked each of them. I code-reviewed the complete file and all comments
 * myself (with wording suggested by Claude).
 */
// constants.h
//
// RAM mapper: the numbers of the lab handout, and the list of
// resources that every step of the mapper counts.
//
// Words used in all files:
//   logic block  = 10 look-up tables (LUTs); the chip is a grid of tiles
//   block RAM    = a fixed-size RAM block on the chip
//   LUTRAM       = a logic block used as a small RAM
//   tiles        = number of logic-block tiles the chip must have
//   resource     = something a mapping uses up: logic blocks, LUTRAM-capable
//                  logic blocks, or the blocks of one block RAM type

#ifndef RAM_MAPPER_CONSTANTS_H
#define RAM_MAPPER_CONSTANTS_H

#include <array>

namespace ram_mapper {

// --- Rules of the lab handout (section 4.4.3) ---
const long kMaxSeries = 16;          // at most 16 physical RAMs in depth (no multiplexer larger than 16:1)
const long kLutsPerLogicBlock = 10;  // one logic block holds 10 LUTs
const long kMuxInputsPerLut = 4;     // one LUT is a 4:1 multiplexer

// --- Area model of the handout (minimum-width transistor areas) ---
const double kPlainLogicBlockArea = 35000.0;
const double kLutramLogicBlockArea = 40000.0;
const double kBramBaseArea = 9000.0;       // area of one block RAM: this,
const double kBramAreaPerBit = 5.0;        //   plus this per bit,
const double kBramAreaPerRootBit = 90.0;   //   plus this per square root of the bits (rounded up),
const double kBramAreaPerPortBit = 600.0;  //   plus this per bit of the widest word on each port
const double kBramPorts = 2.0;             //   (a block RAM has two ports)

// --- LUTRAM: a logic block used as a 640-bit RAM, 64 x 10 or 32 x 20 ---
const long kLutramBits = 640;
const long kLutramMaxWidth = 20;

// --- Resources ---
// Every count per resource is an array: logic, LUTRAM share, then one entry
// per block RAM type.
const int kMaxRamTypes = 3;     // up to 3 RAM types, or 2 block RAM types + LUTRAM (part (g) of the handout)
const int kLogicResource = 0;   // tiles needed by logic blocks
const int kLutramResource = 1;  // tiles needed so enough blocks can be LUTRAM
const int kFirstBramResource = 2;
const int kNumResources = kFirstBramResource + kMaxRamTypes;

// One number per resource (a price, a tile need or a tile limit).
typedef std::array<double, kNumResources> PerResource;

// The resource that counts the blocks of block RAM type `typeIndex`.
inline int bramResource(int typeIndex) { return kFirstBramResource + typeIndex; }

// `count` divided by `size`, rounded up (both positive).
inline long ceilDiv(long count, long size) { return (count + size - 1) / size; }

// Logic blocks that `luts` extra LUTs fill (rounded up).
inline long logicBlocksForLuts(long luts) { return ceilDiv(luts, kLutsPerLogicBlock); }

}  // namespace ram_mapper

#endif  // RAM_MAPPER_CONSTANTS_H

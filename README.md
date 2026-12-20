# PriceMap: Lagrangian FPGA RAM Mapping with Optimality Proofs

![C++17](https://img.shields.io/badge/C%2B%2B-17-00599c)
![No dependencies](https://img.shields.io/badge/dependencies-none-555555)
![Optimization](https://img.shields.io/badge/method-Lagrangian%20relaxation%20%2B%20local%20search-7b42bc)
![Result](https://img.shields.io/badge/area-%E2%88%9225.4%25%20vs.%20greedy-2ea44f)
![Proofs](https://img.shields.io/badge/proved%20optimal-58%20of%2069%20circuits-2ea44f)

An FPGA must be large enough for whichever resource its memories use up first, and choosing how to build thousands of logical RAMs from a few kinds of RAM block is NP-hard. I wrote PriceMap, a C++ mapper that puts a price on each resource (Lagrangian relaxation), repairs the plan until it fits, and proves a lower bound on the chip size. On 69 circuits it makes the FPGA 25.4% smaller than a greedy mapping, proves 58 plans optimal in under one second, and found a RAM architecture 4.8% smaller than the Stratix-IV-like one.

![Per-circuit results](docs/figures/per_circuit.png)

*Fig. 1. (a) FPGA area of each of the 69 circuits with this mapper vs. a greedy mapping (no circuit gets larger). (b) The proposed RAM architecture vs. the Stratix-IV-like one.*

## 1. Problem and research questions

A circuit has many logical RAMs (depth × width, and a mode: ROM, single-port, simple or true dual-port). The FPGA offers logic blocks, LUTRAM in some of the logic blocks, and one or more block RAM types that come at fixed ratios (for example one 8K BRAM every 10 logic blocks). The mapper chooses how to build every logical RAM, and the FPGA must have enough tiles for every resource:

```
T = max( N + L + ceil(E/10),   floor(L (A+B) / B),   max_k ceil(n_k a_k / b_k) )
     logic blocks              LUTRAM               block RAMs of type k
```

N is the circuit's own logic, L the logic blocks used as LUTRAM, E the extra LUTs for decoders and output multiplexers, n_k the block RAMs of type k. The area grows with T, so the goal is the smallest T. Choosing one option per RAM to keep the largest need small is NP-hard in general (with two resources it is the partition problem).

| | Research question | Short answer |
|---|---|---|
| RQ1 | How small can a mapper make the FPGA, and how far is it from the best? | Geometric average area **1.96813 × 10⁸**, 25.4% below greedy. The mapper's own bound is 0.013% below its result and proves **58 of 69** plans optimal; an integer program confirms all 69 are optimal for its options. |
| RQ2 | Which part of the mapper matters most? | Balancing the resources with prices: **−24.1%** with the same options. All extra kinds of option together give another −1.7%. |
| RQ3 | Which single block RAM size is best, with and without LUTRAM? | **8 kbit** in both cases (2.13275 × 10⁸ without LUTRAM, 1.96905 × 10⁸ with 50% LUTRAM). Small BRAMs pay too much fixed overhead, large BRAMs stay mostly empty. |
| RQ4 | Can the mapper find a better RAM architecture? | Yes: LUTRAM in 1 of 6 logic blocks, a 4 kbit and a 32 kbit BRAM give **1.87404 × 10⁸**, 4.78% below the Stratix-IV-like architecture and 1.7% below what *any* mapper could reach on it. |
| RQ5 | How does the run time grow? | O(n (n + u·a) log T) ⊆ O(n³ log T) in the worst case, about O(n² log T) in practice; **0.92 s** for all 69 circuits. |

## 2. Method

![Flow of the mapper](docs/figures/flow.png)

*Fig. 2. Steps of the mapper for one circuit. The dashed frame runs twice (long and short search).*

**Step 1: list the ways to build each RAM.** An *option* is one legal way to build a logical RAM: one RAM type in one shape, two ROM or single-port RAMs sharing a true dual-port block, the word split across two or three RAM types, or a stack in depth that mixes types (for example BRAMs for most words and LUTRAM for the last few). Options that need at least as much of every resource as another option are dropped. Very wide RAMs are cut into equal *pieces* so that one RAM can use two types. The 15,249 logical RAMs become 15,577 pieces of 1,310 kinds, with 7.1 options per kind on average.

![Four options of a 512x32 RAM](docs/figures/options_512x32.png)

*Fig. 3. Four options of a 512 × 32 RAM: two 8K BRAMs side by side, two in depth (+33 LUTs, so never useful), one 128K BRAM (1/8 used), or 32 LUTRAMs (+104 LUTs).*

**Step 2: price search.** Every resource r gets a price π_r ≥ 0 (prices sum to 1), and every piece takes its cheapest option on its own. The resource that is needed most gets more expensive (multiplicative weights), so pieces move away from it. Each price vector gives a provable lower bound:

```
B(pi) = pi_logic · N + sum over pieces of min over options of sum_r pi_r · t_r(o)  ≤  T of any plan
```

because T, the largest need, is at least any weighted average of the needs (proof in the report, Appendix A).

![Price search of circuit 36](docs/figures/search_c36.png)

*Fig. 4. Circuit 36. (a) The bound rises to 4,589 tiles, close to the final 4,640, but the plans at these prices jump between 7,040 and 12,300 tiles. (b) The prices. (c) Every chip size tried in Steps 3 and 4.*

**Step 3: binary search with a repair step.** The answer lies between the bound and the best plan. For each chip size T in the middle, a repair step moves one piece at a time to another option, always taking the change with the smallest Δ(priced cost)/Δ(excess above T). At a dead end the thorough repair tries a *kick*: it moves a piece off the overflowing resource even if another resource goes over, and keeps the kick only if the excess ends lower. Steps 2–3 run twice, from a long (150 price rounds, kicks) and a short (40 rounds) start, and the better plan is kept.

**Step 4: close the gap.** A chip size between the bound and the best plan is either proved impossible (prices under which even the cheapest options need more than a T-tile chip can give, counting whole blocks), or repaired again. If the plan reaches the bound, it is the best plan these options can build.

**Step 5: second try.** Plans that are not proved optimal are mapped again with a smaller option list, because the one-way repair step can be led to a dead end by an option that looked good early.

![Search viewer](docs/figures/viewer_c55.png)

*Fig. 5. The search viewer (`show_mapping.py`) on circuit 55, where the long search gets stuck 24 logic tiles above T = 10,498 and the short search finds a plan that fits.*

## 3. Results

### RQ1: Stratix-IV-like architecture

LUTRAM in half the logic blocks (640 bits, up to 20 bits wide), one 8K BRAM (up to 32 bits wide) every 10 logic blocks and one 128K BRAM (up to 128 bits wide) every 300.

| Item | Result |
|---|---|
| Command | `./ram_mapper -d logical_rams.txt logic_block_count.txt mapping.txt` |
| Geometric average area | **1.96813 × 10⁸** minimum-width transistor areas; the course checker passes all 69 circuits and reports the same area |
| CPU time | **0.92 s** for the whole program (one thread, Intel i7-11700) |
| Proved optimal by the mapper | 58 of 69 circuits; bound 0.013% below the result |
| Exact check | each circuit solved as an integer program with all of the mapper's options (HiGHS in SciPy): all 69 optimal answers equal the mapper's tile counts |
| Bound for any mapping | counting only bits and logic blocks, no mapper can go below 1.90717 × 10⁸; the result is 3.2% above it |

Per-circuit results are in [`results/circuits_stratix4.csv`](results/circuits_stratix4.csv).

### RQ2: What each part adds (`-s` strategies)

Each row allows everything of the rows above it. All rows are legal for all 69 circuits.

| `-s` | What it adds | Geometric average area | vs. row above |
|---|---|---:|---:|
| `simple` | greedy: each RAM takes its own smallest-area option of one type, no search | 2.63712 × 10⁸ | – |
| `balanced` | price search + binary search with the repair step (same options) | 2.00259 × 10⁸ | **−24.06%** |
| `shared` | two RAMs share one true dual-port block | 1.98823 × 10⁸ | −0.72% |
| `split` | very wide RAMs cut into equal pieces | 1.97874 × 10⁸ | −0.48% |
| `wide` | sharing in every shape with room; Step 5 | 1.97849 × 10⁸ | −0.013% |
| `whole` | whole-number check (Step 4) | 1.97849 × 10⁸ | 0 |
| `mixed` | the word split unevenly across two or three shapes | 1.97429 × 10⁸ | −0.21% |
| `stacked` | depth stacks of mixed types (default) | **1.96813 × 10⁸** | −0.31% |

The greedy mapping puts many large RAMs in 128K BRAMs, and since there is only one every 300 tiles, they limit 23 circuits. After balancing, the 128K BRAMs limit only 2 circuits and 56 are limited by logic, which the circuit needs anyway. Without the 128K BRAM the average is 2.02% larger: the 39 circuits that use it would grow by 8.1%, but the other 30 would shrink by 5.4%, because they pay for a 128K BRAM every 300 tiles and never use it.

### RQ3: One block RAM size at a time (with `--sweep`)

For each size the search tried every power-of-two width from 2 to 256 and ratios from 1 to 2,000 logic blocks per BRAM.

| BRAM size | No LUTRAM: best width, LBs/BRAM | Area (×10⁸) | 50% LUTRAM: best width, LBs/BRAM | Area (×10⁸) |
|---|---|---:|---|---:|
| 1 kbit | 4, 1 | 2.49738 | 4, 2 | 2.36216 |
| 2 kbit | 8, 2 | 2.27264 | 4, 2 | 2.14710 |
| 4 kbit | 16, 4 | 2.17032 | 8, 4 | 2.02612 |
| **8 kbit** | **32, 6** | **2.13275** | **16, 7** | **1.96905** |
| 16 kbit | 32, 8 | 2.19669 | 32, 14 | 1.97176 |
| 32 kbit | 64, 14 | 2.37401 | 64, 24 | 2.04014 |
| 64 kbit | 64, 18 | 2.75652 | 64, 36 | 2.16447 |
| 128 kbit | 128, 28 | 3.40184 | 128, 64 | 2.37542 |

![BRAM size sweep](docs/figures/bram_size_sweep.png)

*Fig. 6. (a) Best area for each BRAM size. (b) Area per BRAM bit, and per bit actually stored.*

The area is U-shaped. A small BRAM pays a fixed overhead (decoder, 1,200 per bit of port width) that does not shrink with it: a 1 kbit BRAM costs 21.3 per bit although its cells cost 5. A large BRAM is mostly empty: most logical RAMs are small (11,963 of 15,249 hold at most 4 kbit), so a 128 kbit BRAM is only 7.9% full and each stored bit costs 82. With LUTRAM, the small and shallow RAMs leave the BRAMs, the large BRAMs become fuller, and the gain grows from 5.4% (1 kbit) to 30.2% (128 kbit), even though every LUTRAM-capable logic block costs 7.1% more.

### RQ4: Proposed architecture (`--explore`)

```
-l 5 1 -b 4096 16 13 1 -b 32768 32 38 1
```

| RAM type | Max bits | Max width | Logic blocks per RAM |
|---|---:|---:|---|
| LUTRAM | 640 | 20 | 1 in 6 logic blocks is LUTRAM-capable |
| Block RAM 1 | 4,096 | 16 | 13 |
| Block RAM 2 | 32,768 | 32 | 38 |

| Architecture | Geometric average area | Proposed is smaller by |
|---|---:|---:|
| **Proposed** | **1.87404 × 10⁸** | – |
| Stratix-IV-like | 1.96813 × 10⁸ | 4.78% |
| Best single BRAM with 50% LUTRAM (8 kbit) | 1.96905 × 10⁸ | 4.82% |
| Best single BRAM without LUTRAM (8 kbit) | 2.13275 × 10⁸ | 12.13% |
| Lowest area *any* mapper can reach on Stratix-IV-like | 1.90717 × 10⁸ | 1.73% |

The last row means the gain does not come from this mapper alone. The search is a local climb (one parameter of one RAM type at a time) from 11 different starts, 1,236 architectures with a fast mapper and 123 with the full one, so this is the best architecture found, not a proven optimum. It wins for four reasons: LUTRAM holds only 3–4% of the bits, so 1 in 6 logic blocks is enough; a 32K BRAM holds the large RAMs with much less waste than the 128K (49.3% full); a 4K BRAM fits the 78% of RAMs that hold at most 4 kbit; and each tile becomes 8.0% cheaper. 60 circuits get smaller (up to −12.1%) and 9 get larger (up to +30.1%), because they need much of one RAM type.

### RQ5: Run time

| Step | CPU time | Share |
|---|---:|---:|
| 1. Options (depth stacks, splits, removing dominated options) | 0.853 s | 64.5% |
| 2–3. Long search (price search 0.066 s, repair 0.181 s) | 0.247 s | 18.7% |
| 2–3. Short search | 0.066 s | 5.0% |
| 4. Whole-number check | 0.078 s | 5.9% |
| 5. Second try (11 circuits) | 0.077 s | 5.8% |

(Measured on a slower machine than the 0.92 s above; compare the shares.) The repair step dominates the growth with n, but on these benchmarks a circuit has only 19 kinds of piece on average and the repair makes about two changes per piece, so Step 1, with about 1,785 depth stacks per (mode, depth) pair, takes most of the time.

## 4. Limitations

- "Optimal" means optimal among the mapper's own options; a tool with other kinds of option could still do better.
- The proposed architecture was found by a local search on the same 69 circuits it is evaluated on; it should be checked on new benchmarks.
- The area model and the extra-LUT rules are the course's; a few unclear cases are handled as listed in the report (Table a1), and all of them pass the course checker.
- Widths must be powers of two, and at most three RAM types (or two block RAM types and LUTRAM) are supported.

## 5. Future work

- **Faster Step 1.** It takes 64% of the time; depth stacks could be built lazily or cached across architectures, which would speed up architecture search the most.
- **Exact mapping for the 11 open circuits.** Use the integer program only where the bound and the plan differ, inside the tool.
- **Power and timing.** Add dynamic power (as in Tessier et al.) or a delay cost for deep stacks to the priced cost.
- **Global architecture search.** Replace the local climb with a search that also proposes the number of RAM types, and check the result on memory-rich subsets and new benchmarks.
- **Open-source flow.** Emit the mapping for Yosys `memory_libmap` and VTR to compare with a real packer and router.

## 6. Build and run

Needs only a C++17 compiler (and Python 3 for the optional viewer and plot). The course inputs `logical_rams.txt`, `logic_block_count.txt` and the `checker` binary are not included.

```
make
./ram_mapper -d logical_rams.txt logic_block_count.txt mapping.txt
./ram_mapper -h
```

Expected: `Geometric average area: 1.96813e+08`, and `mapping.txt` with md5 `ae4e3f2ac215fb979bb213561832bdd7` (also in [`results/mapping_stratix4.txt`](results/mapping_stratix4.txt)). The build uses `-ffp-contract=off`, so x86 and ARM machines give the same mapping.

```
./ram_mapper -d -s simple ...                          greedy baseline (RQ2), also: balanced shared split wide whole mixed
./ram_mapper --sweep none table2.csv ...               RQ3 without LUTRAM (--sweep lutram for 50% LUTRAM)
./ram_mapper -l 5 1 -b 4096 16 13 1 -b 32768 32 38 1 ...   proposed architecture (RQ4)
./ram_mapper -d --explore ...                          architecture search from the given architecture
make trace && make view                                search viewer (see README_viewer.txt)
python3 analysis/plot_results.py docs/figures/per_circuit.png
```

## Repository layout

```
src/                    the mapper, one file per step (main.cpp has the overview)
Makefile                build, run, check, trace and view
show_mapping.py         search viewer: writes a self-contained viewer.html
viewer_template.html    the viewer page
results/                per-circuit CSV files and the Stratix-IV-like mapping
analysis/plot_results.py    Fig. 1
docs/figures/           figures of this README
```

| File | Step |
|---|---|
| `options.cpp`, `stacks.cpp`, `mixing.cpp`, `problem.cpp` | 1: options of one RAM type, sharing, depth stacks, word splits, pieces |
| `price_search.cpp` | 2: prices and lower bounds |
| `repair.cpp`, `search.cpp` | 3–4: repair with kicks, long and short search, whole-number proofs |
| `mapper.cpp`, `output.cpp` | 5 and the mapping file |
| `usage.cpp` | counting blocks and tiles with the checker's rounding |
| `evaluate.cpp`, `sweep.cpp`, `explore.cpp` | architecture experiments, in parallel threads |

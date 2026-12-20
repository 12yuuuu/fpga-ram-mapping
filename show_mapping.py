# GenAI use: I discussed my ideas for the first version of this design with
# Claude Opus 5.5. Claude wrote the later versions, including this file,
# during debugging and code review, after I confirmed each change, and I
# checked each of them. I code-reviewed the complete file and all comments
# myself (with wording suggested by Claude).

"""Replay how the Lab 3 RAM mapper searches for the smallest chip, in the web browser.

Optional tool: the mapper does not need it. It reads the course inputs, the
mapping file and the search trace, puts what the viewer needs into one HTML
file (viewer.html) and opens it. The page itself is viewer_template.html (same
folder): the binary search on the chip size, the repair step of every try (from
the repair lines of the trace), the price search, and the final result of every
circuit.

Usage (make the trace first: make trace):
  python3 show_mapping.py logical_rams.txt logic_block_count.txt mapping.txt trace.txt
  python3 show_mapping.py ... --circuit 36            open circuit 36 first (default 55)
  python3 show_mapping.py ... --out page.html --no-open   write the page only (e.g. without a display)
trace.txt comes from: ram_mapper -d --trace trace.txt logical_rams.txt logic_block_count.txt mapping.txt
"""

import argparse
import json
import math
import sys
import webbrowser
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path

# --- Area model of the lab handout (minimum-width transistor areas) ---
PLAIN_LOGIC_BLOCK_AREA = 35000.0
LUTRAM_LOGIC_BLOCK_AREA = 40000.0
BRAM_BASE_AREA = 9000  # area of one block RAM: this,
BRAM_AREA_PER_BIT = 5  #   plus this per bit,
BRAM_AREA_PER_ROOT_BIT = 90  #   plus this per square root of the bits (rounded up),
BRAM_AREA_PER_WIDTH_BIT = 1200  #   plus this per bit of the widest word (600 on each of the two ports)

# --- Architecture ---
LUTRAM_BITS = 640  # a logic block used as LUTRAM holds 64 x 10 or 32 x 20 bits
LUTRAM_MAX_WIDTH = 20
LUTS_PER_LOGIC_BLOCK = 10
BITS_PER_KBIT = 1024
BYTES_PER_KB = 1024
STRATIX_FOUR_LIKE_FLAGS = "-l 1 1 -b 8192 32 10 1 -b 131072 128 300 1"  # what -d stands for
FLAG_VALUES = {"-l": 2, "-b": 4}  # numbers after each architecture flag

# --- Input files ---
RAM_FILE_FIELDS = 5  # circuit, RAM ID, mode, depth, width
LOGIC_FILE_FIELDS = 2  # circuit, logic blocks
MAPPING_HEAD_WORDS = 4  # "LW <width> LD <depth>" starts every mapping
LEAF_PAIRS = 7  # then a leaf has ID, S, P, Type, Mode, W and D, each followed by its value

# --- Rounding of the numbers put on the page ---
TILE_DIGITS = 1  # tiles, tile needs and the excess above T
PROOF_DIGITS = 2  # the two totals of a proof
PRICE_DIGITS = 4

# --- The page ---
DEFAULT_CIRCUIT = 55  # on -d the short search wins here, so both searches are worth watching
LOGIC_COLOR = "#A9A9AE"  # colours of the resources (soft tones of the handout's Figure 4)
LUTRAM_COLOR = "#CFAE62"
BLOCK_RAM_COLORS = ["#76A08A", "#6684A8", "#C08B62"]  # first, second, third block RAM type
TEMPLATE = Path(__file__).with_name("viewer_template.html")
DATA_MARK = "__DATA__"  # where the template takes the data


# ---------------------------------------------------------------------------
# Architecture
# ---------------------------------------------------------------------------


@dataclass
class RamType:
    """One RAM type of the architecture (LUTRAM or a block RAM type)."""

    is_lutram: bool
    bits: int
    max_width: int
    logic_blocks: int  # A: for every A logic blocks ...
    rams: int  # B: ... there are B RAMs (or B LUTRAM-capable blocks)

    def name(self):
        """Short name for the page, such as "8K BRAM"."""
        return "LUTRAM" if self.is_lutram else f"{self.bits // BITS_PER_KBIT}K BRAM"

    def area(self):
        """Area of one block RAM, by the handout formula (the checker rounds the root up)."""
        return (
            BRAM_BASE_AREA
            + BRAM_AREA_PER_BIT * self.bits
            + BRAM_AREA_PER_ROOT_BIT * math.ceil(math.sqrt(self.bits))
            + BRAM_AREA_PER_WIDTH_BIT * self.max_width
        )


def ram_type_from_flag(flag, values):
    """One RAM type from a checker flag ("-l" or "-b") and the numbers after it."""
    if flag == "-l":
        return RamType(True, LUTRAM_BITS, LUTRAM_MAX_WIDTH, values[0], values[1])
    bits, width, logic_blocks, rams = values
    return RamType(False, bits, width, logic_blocks, rams)


def parse_architecture(flags):
    """Read checker-style flags such as "-l 1 1 -b 8192 32 10 1" ("-d" for the Stratix-IV-like one)."""
    words = flags.split()
    if words == ["-d"]:
        words = STRATIX_FOUR_LIKE_FLAGS.split()
    types = []
    i = 0
    while i < len(words):
        count = FLAG_VALUES.get(words[i])
        if count is None:
            raise ValueError(f"cannot read architecture flag {words[i]}")
        types.append(ram_type_from_flag(words[i], [int(w) for w in words[i + 1 : i + 1 + count]]))
        i += 1 + count
    return types


def lutram_type(types):
    """Number of the LUTRAM type (from 1, like the checker), or None."""
    return next((n for n, t in enumerate(types, start=1) if t.is_lutram), None)


def block_ram_types(types):
    """Numbers of the block RAM types (from 1, like the checker)."""
    return [n for n, t in enumerate(types, start=1) if not t.is_lutram]


def lutram_capable(ram_type, tiles):
    """LUTRAM blocks a chip of `tiles` tiles can hold (the checker rounds this need down)."""
    return ((tiles + 1) * ram_type.rams - 1) // (ram_type.logic_blocks + ram_type.rams)


def block_slots(ram_type, tiles):
    """Block RAMs that come with a chip of `tiles` tiles."""
    return tiles * ram_type.rams // ram_type.logic_blocks


def chip_area(types, tiles):
    """Area of a chip of `tiles` tiles: the logic blocks and the block RAMs that come with them."""
    lutram = lutram_type(types)
    if lutram is None:
        logic_area = PLAIN_LOGIC_BLOCK_AREA
    else:
        plain, capable = types[lutram - 1].logic_blocks, types[lutram - 1].rams
        logic_area = (plain * PLAIN_LOGIC_BLOCK_AREA + capable * LUTRAM_LOGIC_BLOCK_AREA) / (plain + capable)
    return tiles * logic_area + sum(
        block_slots(types[n - 1], tiles) * types[n - 1].area() for n in block_ram_types(types)
    )


# ---------------------------------------------------------------------------
# Input files
# ---------------------------------------------------------------------------


@dataclass
class LogicalRam:
    """One logical RAM of a circuit."""

    circuit: int
    ram_id: int
    mode: str
    depth: int
    width: int


def table_rows(path, header_lines):
    """The rows of a text table, each split into words, after its first `header_lines` lines."""
    with open(path) as lines:
        return [line.split() for line in list(lines)[header_lines:]]


def read_logical_rams(path):
    """The logical RAMs of every circuit, by (circuit, RAM ID)."""
    rams = {}
    for fields in table_rows(path, 2):  # "Num_Circuits N", then the column names
        if len(fields) < RAM_FILE_FIELDS:
            continue
        ram = LogicalRam(int(fields[0]), int(fields[1]), fields[2], int(fields[3]), int(fields[4]))
        rams[(ram.circuit, ram.ram_id)] = ram
    return rams


def read_logic_blocks(path):
    """The logic blocks of every circuit, by circuit number."""
    blocks = {}
    for fields in table_rows(path, 1):  # the column names
        if len(fields) >= LOGIC_FILE_FIELDS:
            blocks[int(fields[0])] = int(fields[1])
    return blocks


# ---------------------------------------------------------------------------
# Mapping file: one binary tree per logical RAM
# ---------------------------------------------------------------------------


@dataclass
class Leaf:
    """A group of identical physical RAMs (a leaf of the mapping tree)."""

    width: int  # LW: bits of the word held here
    depth: int  # LD: rows held here
    group_id: int  # ID: same ID in two RAMs = they share the blocks
    series: int  # S
    parallel: int  # P
    ram_type: int  # Type, numbered from 1 like the checker


@dataclass
class Split:
    """A node of the mapping tree with two parts."""

    kind: str  # "series" splits the rows, "parallel" splits the bits
    first: object
    second: object


@dataclass
class RamMapping:
    """The mapping of one logical RAM: its extra LUTs and its tree."""

    extra_luts: int
    tree: object


def read_words(path):
    """Every word of the mapping file. Text after // is a comment."""
    words = []
    with open(path) as lines:
        for line in lines:
            words.extend(line.split("//")[0].split())
    return words


def read_tree(words, at):
    """Read one mapping (a leaf, or "series"/"parallel" with two mappings) from words[at]. Returns (tree, next)."""
    width, depth, word = int(words[at + 1]), int(words[at + 3]), words[at + MAPPING_HEAD_WORDS]
    if word in ("series", "parallel"):
        first, at = read_tree(words, at + MAPPING_HEAD_WORDS + 1)
        second, at = read_tree(words, at)
        return Split(word, first, second), at
    if word != "ID":
        raise ValueError(f"expected ID, series or parallel, found {word}")
    start, end = at + MAPPING_HEAD_WORDS, at + MAPPING_HEAD_WORDS + 2 * LEAF_PAIRS
    fields = {words[i]: words[i + 1] for i in range(start, end, 2)}  # "ID" -> its value, ...
    leaf = Leaf(width, depth, int(fields["ID"]), int(fields["S"]), int(fields["P"]), int(fields["Type"]))
    return leaf, end


def read_mapping_file(path):
    """The mapping of every logical RAM, by (circuit, RAM ID)."""
    words = read_words(path)
    mappings = {}
    at = 0
    while at < len(words):
        circuit, ram_id, extra_luts = int(words[at]), int(words[at + 1]), int(words[at + 2])
        tree, at = read_tree(words, at + 3)
        mappings[(circuit, ram_id)] = RamMapping(extra_luts, tree)
    return mappings


def leaves_of(tree):
    """The leaves of a mapping tree, left to right."""
    if isinstance(tree, Leaf):
        return [tree]
    return leaves_of(tree.first) + leaves_of(tree.second)


def all_leaves(keys, mappings):
    """Every leaf of the mappings of these RAMs, in order."""
    return [leaf for key in keys for leaf in leaves_of(mappings[key].tree)]


# ---------------------------------------------------------------------------
# Final result of one circuit (same rules as the checker)
# ---------------------------------------------------------------------------


@dataclass
class FinalResult:
    """The final mapping of one circuit, counted again from the mapping file."""

    tiles: int = 0
    area: float = 0.0
    limiting: str = ""
    blocks: dict = field(default_factory=dict)  # RAM type number -> blocks used
    extra_luts: int = 0
    needs: dict = field(default_factory=dict)  # resource -> tiles it needs
    stored_bits: dict = field(default_factory=dict)  # RAM type number -> bits of the RAMs it holds
    bits_needed: int = 0
    kinds: dict = field(default_factory=dict)  # how the RAMs are built -> how many
    shared_groups: int = 0


def count_blocks(keys, mappings):
    """Blocks of each RAM type. Leaves with the same ID are counted once (shared)."""
    blocks, seen = {}, set()
    for leaf in all_leaves(keys, mappings):
        if leaf.group_id in seen:
            continue
        seen.add(leaf.group_id)
        blocks[leaf.ram_type] = blocks.get(leaf.ram_type, 0) + leaf.series * leaf.parallel
    return blocks


def tiles_needed(types, logic_blocks, blocks, extra_luts):
    """Tiles each resource alone would need; the chip must give the largest."""
    lutram = lutram_type(types)
    lutram_blocks = blocks.get(lutram, 0) if lutram else 0
    needs = {"logic": logic_blocks + lutram_blocks + math.ceil(extra_luts / LUTS_PER_LOGIC_BLOCK)}
    if lutram:
        t = types[lutram - 1]
        needs["lutram"] = lutram_blocks * (t.logic_blocks + t.rams) // t.rams
    for n in block_ram_types(types):
        t = types[n - 1]
        needs[f"t{n}"] = math.ceil(blocks.get(n, 0) * t.logic_blocks / t.rams)
    return needs


def ram_kind(mapping):
    """How one RAM is built: "split" (several RAM types), "t<n>" or "t<n>_stack"."""
    used = {leaf.ram_type for leaf in leaves_of(mapping.tree)}
    if len(used) > 1:
        return "split"
    number = next(iter(used))
    return f"t{number}" + ("_stack" if isinstance(mapping.tree, Split) else "")


def describe_rams(keys, mappings, result):
    """Fill in the bits each RAM type holds, how the RAMs are built, and the shared groups."""
    rams_per_group = Counter()
    for key in keys:
        leaves = leaves_of(mappings[key].tree)
        for leaf in leaves:
            result.stored_bits[leaf.ram_type] = result.stored_bits.get(leaf.ram_type, 0) + leaf.width * leaf.depth
        for group in {leaf.group_id for leaf in leaves}:
            rams_per_group[group] += 1
        kind = ram_kind(mappings[key])
        result.kinds[kind] = result.kinds.get(kind, 0) + 1
    result.shared_groups = sum(1 for count in rams_per_group.values() if count > 1)


def final_result(inputs, keys, logic_blocks):
    """The final result of the circuit whose RAMs are `keys`, from the mapping file."""
    result = FinalResult()
    result.blocks = count_blocks(keys, inputs.mappings)
    result.extra_luts = sum(inputs.mappings[k].extra_luts for k in keys)
    result.needs = tiles_needed(inputs.types, logic_blocks, result.blocks, result.extra_luts)
    result.limiting = max(result.needs, key=result.needs.get)
    result.tiles = result.needs[result.limiting]
    result.area = chip_area(inputs.types, result.tiles)
    result.bits_needed = sum(inputs.rams[k].depth * inputs.rams[k].width for k in keys)
    describe_rams(keys, inputs.mappings, result)
    return result


# ---------------------------------------------------------------------------
# Search trace (ram_mapper --trace)
# ---------------------------------------------------------------------------


def numbers(words):
    """The words as numbers."""
    return [float(w) for w in words]


def rounded(values, digits):
    """The numbers rounded to `digits` digits after the point."""
    return [round(v, digits) for v in values]


def split_at_bar(words):
    """Words before and after the "|" of a trace line."""
    bar = words.index("|")
    return words[:bar], words[bar + 1 :]


def new_phase(name):
    """An empty phase of the search (long search, short search or whole-number proofs)."""
    return {
        "name": name,
        "bound": [],
        "tiles": [],
        "range": None,
        "probes": [],
        "one_bound": None,
        "one_tiles": None,
        "best_bound": -math.inf,
        "prices": None,
        "fewest": math.inf,
        "start_needs": None,
    }


def read_price_line(phase, words):
    """Add one price line to the phase.

    The line is: price loop|one <bound> <plan tiles> <prices...> | <tiles each resource needs...>
    """
    head, tail = split_at_bar(words)
    bound, tiles, prices = float(head[2]), int(head[3]), numbers(head[4:])
    if head[1] == "loop":
        phase["bound"].append(round(bound, TILE_DIGITS))
        phase["tiles"].append(tiles)
    else:  # one resource priced alone, before the rounds
        if phase["one_bound"] is None or bound > phase["one_bound"]:
            phase["one_bound"] = round(bound, TILE_DIGITS)
        if phase["one_tiles"] is None or tiles < phase["one_tiles"]:
            phase["one_tiles"] = tiles
    if bound > phase["best_bound"]:
        phase["best_bound"], phase["prices"] = bound, rounded(prices, PRICE_DIGITS)
    if tiles < phase["fewest"]:
        phase["fewest"], phase["start_needs"] = tiles, rounded(numbers(tail), TILE_DIGITS)


def read_probe_line(words, proof):
    """One try of a binary search; `proof` is the proof line just before it, or None.

    The line is: probe <low> <high> <T> <result> <plan tiles> <changed> | <tiles each resource needs...>
    """
    head, tail = split_at_bar(words)
    probe = {
        "low": int(head[1]),
        "high": int(head[2]),
        "T": int(head[3]),
        "result": head[4],
        "tiles": int(head[5]),
        "changed": int(head[6]),
        "needs": rounded(numbers(tail), TILE_DIGITS) or None,
    }
    if probe["result"] == "impossible" and proof and proof["T"] == probe["T"]:
        probe["proof"] = proof
    return probe


def read_repair_line(words):
    """One repair: where it started, whether it reached T, and the excess after every change.

    The line is: repair <start> <T> <reached 0|1> <kicks that did not help> | <excess after every change>
    ("k" before a value marks a kick).
    """
    head, tail = split_at_bar(words)
    path, kicks = [], []
    for i, word in enumerate(tail):
        if word.startswith("k"):
            kicks.append(i)
            word = word[1:]
        value = round(float(word), TILE_DIGITS)
        path.append(int(value) if value == int(value) else value)
    return {"start": head[1], "reached": head[3] == "1", "failed_kicks": int(head[4]), "path": path, "kicks": kicks}


def read_compare_line(words):
    """The long search's plan repaired at the short search's answer.

    The line is: compare <T> <result> <plan tiles> | <tiles each resource needs...>
    """
    head, tail = split_at_bar(words)
    return {"T": int(head[1]), "result": head[2], "tiles": int(head[3]), "needs": rounded(numbers(tail), TILE_DIGITS)}


def read_proof_line(words):
    """A tile count proven impossible.

    The line is: proof <T> <iteration> <cheapest> <allowed> <prices...> | <whole-number limits in tiles...>
    """
    head, tail = split_at_bar(words)
    return {
        "T": int(head[1]),
        "cheapest": round(float(head[3]), PROOF_DIGITS),
        "allowed": round(float(head[4]), PROOF_DIGITS),
        "prices": rounded(numbers(head[5:]), PRICE_DIGITS),
        "limits": rounded(numbers(tail), TILE_DIGITS),
    }


class TraceReader:
    """Reads the search trace line by line and keeps the phases of every circuit.

    Only the main run of each circuit is kept; the safety-net run (the smaller
    option set, after a "retry" line) is left out.
    """

    def __init__(self):
        """Start with no circuit."""
        self.circuits = {}
        self.circuit = None
        self.phase = None
        self.in_main_run = True
        self.proof = None  # the proof line before the next try, if any
        self.repairs = []  # the repair lines before the next try (or comparison)
        self.run_lines = {"circuit": self.on_circuit, "retry": self.on_retry, "final": self.on_final}
        self.search_lines = {
            "phase": self.on_phase,
            "price": self.on_price,
            "range": self.on_range,
            "proof": self.on_proof,
            "repair": self.on_repair,
            "probe": self.on_probe,
            "compare": self.on_compare,
        }

    def read_line(self, words):
        """Read one line (split into words). Lines of the safety-net run are skipped."""
        handler = self.run_lines.get(words[0])
        if handler is None and self.in_main_run:
            handler = self.search_lines.get(words[0])
        if handler is not None:
            handler(words)

    def on_circuit(self, words):
        """Line "circuit <number> <logic blocks> <RAMs>": a new circuit starts."""
        self.circuit, self.in_main_run = int(words[1]), True
        self.circuits[self.circuit] = {"phases": [], "final": None}

    def on_retry(self, words):  # noqa: ARG002 (every line handler takes the words)
        """Line "retry ...": the safety-net run starts."""
        self.in_main_run = False

    def on_final(self, words):
        """Line "final <tiles> <lower bound>": the result of the circuit."""
        self.circuits[self.circuit]["final"] = [int(words[1]), int(words[2])]

    def on_phase(self, words):
        """Line "phase <name>": a new phase of the search."""
        self.phase = new_phase(words[1])
        self.circuits[self.circuit]["phases"].append(self.phase)

    def on_price(self, words):
        """Line "price ...": one round of the price search (see read_price_line)."""
        read_price_line(self.phase, words)

    def on_range(self, words):
        """Line "range <L> <U>": the range the binary search starts with."""
        self.phase["range"] = [int(words[1]), int(words[2])]

    def on_proof(self, words):
        """Line "proof ...": kept for the try that follows (see read_proof_line)."""
        self.proof = read_proof_line(words)

    def on_repair(self, words):
        """Line "repair ...": kept for the try that follows (see read_repair_line)."""
        self.repairs.append(read_repair_line(words))

    def on_probe(self, words):
        """Line "probe ...": one try, with the proof and repairs before it."""
        probe = read_probe_line(words, self.proof)
        if self.repairs:
            probe["repairs"] = self.repairs
        self.phase["probes"].append(probe)
        self.proof, self.repairs = None, []

    def on_compare(self, words):
        """Line "compare ...": the comparison after the short search wins, with its repair."""
        self.phase["compare"] = dict(read_compare_line(words), repairs=self.repairs)
        self.repairs = []

    def finish(self):
        """The circuits read, with the range each try keeps."""
        for record in self.circuits.values():
            for phase in record["phases"]:
                add_kept_ranges(phase)
                del phase["best_bound"], phase["fewest"]
        return self.circuits


def read_trace(path):
    """Phases of the main run of every circuit, by circuit number."""
    reader = TraceReader()
    with open(path) as lines:
        for words in filter(None, (line.split() for line in lines)):
            reader.read_line(words)
    return reader.finish()


def range_after(phase_name, probe):
    """Tile counts still possible after one try, by the rules of the mapper's two binary searches."""
    low, high, target, tiles = probe["low"], probe["high"], probe["T"], probe["tiles"]
    if phase_name == "whole_number":
        if probe["result"] == "impossible":
            return [target + 1, high]
        return [low, min(target, tiles)]
    # "tiles" is the plan the repair step reached; the best plan so far keeps the old high if it is better.
    if probe["result"] == "fits":
        return [low, min(high, tiles)]
    return [target + 1, min(high, tiles)]


def add_kept_ranges(phase):
    """Give every try the range it keeps (the next try's range), and the phase its end range."""
    probes = phase["probes"]
    for i, probe in enumerate(probes):
        if i + 1 < len(probes):
            probe["next"] = [probes[i + 1]["low"], probes[i + 1]["high"]]
        else:
            low, high = range_after(phase["name"], probe)
            probe["next"] = [min(low, high), high]
    phase["end"] = probes[-1]["next"] if probes else phase["range"]


# ---------------------------------------------------------------------------
# Data for the page
# ---------------------------------------------------------------------------


@dataclass
class ViewerInputs:
    """Everything the page is made from."""

    flags: str  # architecture flags
    types: list  # RAM types of the architecture
    rams: dict  # logical RAMs, by (circuit, RAM ID)
    logic_blocks: dict  # logic blocks, by circuit
    mappings: dict  # mappings, by (circuit, RAM ID)
    trace: dict  # search phases, by circuit


def resource_list(types):
    """Resources in the order of the trace's need lists: logic, LUTRAM share, then each RAM type."""
    resources = [{"id": "logic", "kind": "logic", "idx": 0, "name": "Logic", "color": LOGIC_COLOR}]
    lutram = lutram_type(types)
    if lutram:
        t = types[lutram - 1]
        resources.append(
            {
                "id": "lutram",
                "kind": "lutram",
                "idx": 1,
                "type": lutram,
                "name": "LUTRAM",
                "color": LUTRAM_COLOR,
                "a": t.logic_blocks,
                "b": t.rams,
            }
        )
    for rank, n in enumerate(block_ram_types(types)):
        t = types[n - 1]
        color = BLOCK_RAM_COLORS[rank % len(BLOCK_RAM_COLORS)]
        resources.append(
            {
                "id": f"t{n}",
                "kind": "bram",
                "idx": 1 + n,
                "type": n,
                "name": t.name(),
                "color": color,
                "a": t.logic_blocks,
                "b": t.rams,
                "bits": t.bits,
            }
        )
    return resources


def usage_on_final_chip(types, result):
    """How much of each resource the final chip uses, against what it has."""
    tiles = result.tiles
    usage = [{"id": "logic", "used": result.needs["logic"], "cap": tiles}]
    lutram = lutram_type(types)
    if lutram:
        usage.append(
            {"id": "lutram", "used": result.blocks.get(lutram, 0), "cap": lutram_capable(types[lutram - 1], tiles)}
        )
    for n in block_ram_types(types):
        usage.append({"id": f"t{n}", "used": result.blocks.get(n, 0), "cap": block_slots(types[n - 1], tiles)})
    return usage


def final_data(types, result):
    """The "final" part of a circuit's data."""
    bits = [
        {"type": n, "stored": result.stored_bits.get(n, 0), "capacity": result.blocks.get(n, 0) * types[n - 1].bits}
        for n in range(1, len(types) + 1)
    ]
    return {
        "tiles": result.tiles,
        "area": round(result.area),
        "limiting": result.limiting,
        "usage": usage_on_final_chip(types, result),
        "extra_luts": result.extra_luts,
        "bits": bits,
        "bits_needed": result.bits_needed,
        "kinds": result.kinds,
        "shared": result.shared_groups,
    }


def circuit_data(inputs, number):
    """The data of one circuit: its search phases and its final result."""
    keys = sorted(k for k in inputs.rams if k[0] == number)
    logic_blocks = inputs.logic_blocks[number]
    result = final_result(inputs, keys, logic_blocks)
    record = inputs.trace.get(number, {"phases": [], "final": [result.tiles, result.tiles]})
    return {
        "id": number,
        "logic": logic_blocks,
        "rams": len(keys),
        "phases": record["phases"],
        "bound": record["final"][1] if record["final"] else result.tiles,
        "final": final_data(inputs.types, result),
    }


def build_data(inputs, start):
    """All data of the page; `start` is the circuit it opens on."""
    circuits = [circuit_data(inputs, n) for n in sorted(inputs.logic_blocks)]
    logs = [math.log(c["final"]["area"]) for c in circuits]
    types = [
        {
            "name": t.name(),
            "lutram": t.is_lutram,
            "bits": t.bits,
            "width": t.max_width,
            "a": t.logic_blocks,
            "b": t.rams,
        }
        for t in inputs.types
    ]
    return {
        "flags": inputs.flags,
        "types": types,
        "resources": resource_list(inputs.types),
        "geomean": math.exp(sum(logs) / len(logs)),
        "start": start,
        "circuits": circuits,
    }


def write_page(data, out_path):
    """Write the page: the template with the data in place of its data mark."""
    payload = json.dumps(data, separators=(",", ":")).replace("</", "<\\/")
    template = TEMPLATE.read_text(encoding="utf-8")
    if template.count(DATA_MARK) != 1:
        sys.exit(f"show_mapping.py: {TEMPLATE.name} must hold the {DATA_MARK} mark once")
    out_path.write_text(template.replace(DATA_MARK, payload), encoding="utf-8")


# ---------------------------------------------------------------------------
# Command line
# ---------------------------------------------------------------------------


def parse_command_line(argv):
    """Read the command line."""
    parser = argparse.ArgumentParser(description="Replay the RAM mapper's search in the web browser.")
    parser.add_argument("logical_rams")
    parser.add_argument("logic_block_count")
    parser.add_argument("mapping")
    parser.add_argument("trace", help="file written by ram_mapper --trace")
    parser.add_argument("--arch", default="-d", help='architecture flags, e.g. "-l 1 1 -b 8192 32 10 1" (default -d)')
    parser.add_argument("--circuit", type=int, default=None, help="circuit to open first")
    parser.add_argument("--out", default="viewer.html", help="HTML file to write (default viewer.html)")
    parser.add_argument("--no-open", action="store_true", help="write the page but do not open the browser")
    return parser.parse_args(argv)


def check_input_files(args):
    """Stop with a hint if an input file or the template is missing."""
    hints = {args.trace: "make it with: make trace", args.mapping: "make it with: make run"}
    for name in (args.logical_rams, args.logic_block_count, args.mapping, args.trace, TEMPLATE):
        if Path(name).is_file():
            continue
        hint = hints.get(name, "")
        sys.exit(f"show_mapping.py: cannot find {name}" + (f" ({hint})" if hint else ""))


def has_tries(trace, number):
    """True if the search of this circuit has at least one try to watch."""
    return any(phase["probes"] for phase in trace.get(number, {}).get("phases", []))


def first_circuit_with_tries(trace, logic_blocks):
    """Open on circuit 55 if it has tries, else on the first circuit whose search has something to watch."""
    if has_tries(trace, DEFAULT_CIRCUIT):
        return DEFAULT_CIRCUIT
    return next((number for number in sorted(logic_blocks) if has_tries(trace, number)), min(logic_blocks))


def main(argv):
    """Read the files, write the page and open it."""
    args = parse_command_line(argv)
    check_input_files(args)
    types = parse_architecture(args.arch)
    logic_blocks = read_logic_blocks(args.logic_block_count)
    rams = read_logical_rams(args.logical_rams)
    trace = read_trace(args.trace)
    inputs = ViewerInputs(args.arch, types, rams, logic_blocks, read_mapping_file(args.mapping), trace)
    start = args.circuit if args.circuit is not None else first_circuit_with_tries(trace, logic_blocks)
    out_path = Path(args.out)
    write_page(build_data(inputs, start), out_path)
    print(f"wrote {out_path} ({out_path.stat().st_size // BYTES_PER_KB} KB)")
    if not args.no_open:
        webbrowser.open(out_path.resolve().as_uri())
        print("opened it in the web browser (if nothing opened, double-click the file)")


if __name__ == "__main__":
    main(sys.argv[1:])

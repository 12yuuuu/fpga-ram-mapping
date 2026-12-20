Lab 3 search viewer (optional)
==============================

This viewer is an extra. The mapper, its mapping file and the report do not
need it. It replays, in the web browser, how the mapper searched for the
smallest chip of each circuit: every chip size T it tried, how the repair step
went at each T, the price search, and the final result. Figure 4 of the report
is a screenshot of it.

Files
  show_mapping.py         reads the inputs, mapping.txt and trace.txt; writes viewer.html
  viewer_template.html    the page (HTML, CSS and JavaScript); show_mapping.py fills in the data
Needs Python 3.7 or later and nothing else (no extra packages).

Run it (on the UG machines or any computer with the files)
  1. make trace     maps again with -d and also writes every search step to trace.txt
                    (mapping.txt comes out the same)
  2. make view      writes viewer.html and opens it in the web browser
viewer.html works on its own: double-click it later, or copy it to another
computer. Without a display (for example over ssh), write the page only and
open viewer.html elsewhere:
  python3 show_mapping.py logical_rams.txt logic_block_count.txt mapping.txt trace.txt --no-open
Other options:  --circuit 36   open circuit 36 first (default 55, where the short search wins)
                --out page.html   write the page to another file

Controls (top bar)
  < > and the menu ("Circuit 36 · 228 RAMs"): pick a circuit (or click a bar in
  "All 69 circuits"). Player: play all circuits from the first, one step back,
  play / pause, one step forward, the step slider (marks = start of each phase,
  and the comparison step) and the speed button (5x -> 10x -> 1x -> 2x).
  Play goes on by itself into the next circuit, up to the last one.
  Keys: Space play / pause, Left / Right one step, Up / Down change circuit.
  The "i" button on each card explains it.

The cards
  Binary search on chip size T
    Phases: long search, short search, proof (whole-number proof), answer.
    Click one to jump to it.
    Tries: one circle per T tried in this phase, and below it the range [L, U]
    still searched. The dot is T; the dark part is the range kept.
      green   fits      the repaired plan fits: U moves down to its size
      red     stuck     the repair got stuck: L moves up (no proof)
      purple  proof     whole blocks prove T impossible: L moves up
      orange  no proof  T could not be proven impossible: U moves down to T
    Repair chart: the repair step at this T. It changes one RAM at a time; the
    line is the overflow above T after each change (tiles over T, added over
    all resources, log scale). At 0 the plan fits. A line that stops above 0
    is stuck (a local minimum). Amber marks are kicks. Black = repair from the
    best plan so far, gray = from the plan at the best prices. After the short
    search wins (circuits 7 and 55 on -d) one more step shows the long search's
    best plan repaired at the short search's answer.
    Status line: what happened in this step, in one sentence.
  Does it fit at T?
    Need / have of each resource on a chip of T tiles (logic in tiles, RAMs in
    blocks). Past the 100% line it does not fit (red stripes). Proof steps show
    the cheapest choice of every RAM (weighted tiles) against what the chip allows.
  Price search
    The lower bound L round by round (black), the best plan U (light gray) and
    the final answer (orange dashes).
  Final result
    Chip size, area, limiting resource, "Proven smallest" (or the lower bound),
    how much of each resource the chip uses, and how the logical RAMs are built.
  All 69 circuits
    Bar height = area (log scale); the dark bar is the circuit on screen. Hover
    for numbers, click to open. Geomean = the geometric average area the
    checker prints.

GenAI use: I discussed my ideas for the first version of this design with
Claude Opus 5.5. Claude wrote the later versions, including this file,
during debugging and code review, after I confirmed each change, and I
checked each of them. I code-reviewed the complete file and all comments
myself (with wording suggested by Claude).

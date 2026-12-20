#!/usr/bin/env python3
"""Per-circuit area changes from the CSV files in results/ (written by ram_mapper --csv).

(a) this mapper vs. the greedy baseline (-s simple), Stratix-IV-like architecture
(b) the proposed architecture of part (g) vs. the Stratix-IV-like architecture

Usage:  python3 analysis/plot_results.py docs/figures/per_circuit.png
"""
import csv
import math
import os
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

HERE = os.path.dirname(os.path.abspath(__file__))
RES = os.path.join(HERE, "..", "results")


def load(name):
    return {r["circuit"]: float(r["area"]) for r in csv.DictReader(open(os.path.join(RES, name)))}


def geomean(v):
    return math.exp(sum(math.log(x) for x in v) / len(v))


def main(out):
    mapper = load("circuits_stratix4.csv")
    greedy = load("circuits_stratix4_greedy.csv")
    prop = load("circuits_proposed_g.csv")
    a = sorted(100 * (mapper[c] / greedy[c] - 1) for c in mapper)
    b = sorted(100 * (prop[c] / mapper[c] - 1) for c in mapper)
    ga = 100 * (geomean(mapper.values()) / geomean(greedy.values()) - 1)
    gb = 100 * (geomean(prop.values()) / geomean(mapper.values()) - 1)

    plt.rcParams.update({"font.size": 10, "axes.edgecolor": "#666666", "xtick.color": "#666666",
                         "ytick.color": "#666666", "axes.labelcolor": "#191919"})
    fig, axes = plt.subplots(1, 2, figsize=(9.6, 3.5), dpi=200, sharey=False)
    for ax, v, g, title, color in (
            (axes[0], a, ga, "(a) this mapper vs. greedy mapping", "#257de0"),
            (axes[1], b, gb, "(b) proposed architecture vs. Stratix-IV-like", "#f47230")):
        ax.bar(range(len(v)), v, width=0.8, color=color, zorder=3)
        ax.axhline(0, color="#666666", lw=0.8, zorder=4)
        ax.axhline(g, color="#191919", lw=1.2, ls="--", zorder=5)
        ax.text(len(v) - 1, g, f"geometric mean {g:+.1f}%", ha="right", va="bottom", fontsize=9,
                color="#191919", zorder=6, bbox=dict(facecolor="white", edgecolor="none", pad=1.5))
        ax.set_title(title, fontsize=10, loc="left", color="#191919")
        ax.set_xlabel("circuits, sorted by change")
        ax.set_xticks([])
        ax.grid(axis="y", color="#e6e6e6", lw=0.8, zorder=0)
        for s in ("top", "right"):
            ax.spines[s].set_visible(False)
    axes[0].set_ylabel("FPGA area change (%)")
    fig.tight_layout()
    fig.savefig(out, facecolor="white")
    print(f"wrote {out}: (a) {ga:+.2f}%, (b) {gb:+.2f}%")


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "per_circuit.png")

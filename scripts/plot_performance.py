"""
plot_performance.py — reads results/benchmark.csv produced by hft_benchmark
and generates a multi-panel performance chart saved to results/performance.png.

Usage:
    python3 scripts/plot_performance.py
    python3 scripts/plot_performance.py --csv path/to/benchmark.csv
    python3 scripts/plot_performance.py --show          # display instead of save
"""

import argparse
import os
import sys
from pathlib import Path

import numpy as np
import pandas as pd
import matplotlib
import matplotlib.pyplot as plt
import matplotlib.ticker as ticker

# ── Config ────────────────────────────────────────────────────────────────────

matplotlib.rcParams.update({
    "font.family":  "monospace",
    "font.size":    11,
    "axes.titlesize": 12,
    "axes.labelsize": 11,
    "legend.fontsize": 10,
    "figure.dpi":   150,
})

BLUE   = "#2563EB"
ORANGE = "#EA580C"
GREEN  = "#16A34A"
PURPLE = "#7C3AED"
GRAY   = "#6B7280"

# ── Load CSV ──────────────────────────────────────────────────────────────────

def load_csv(path: str) -> pd.DataFrame:
    if not os.path.exists(path):
        print(f"[ERROR] CSV not found: {path}")
        print("  Run ./hft_benchmark first to generate benchmark data.")
        sys.exit(1)
    df = pd.read_csv(path)
    required = {"n", "basic_add", "opt_add", "basic_modify", "opt_modify",
                "basic_delete", "opt_delete", "basic_lookup", "opt_lookup"}
    missing = required - set(df.columns)
    if missing:
        print(f"[ERROR] CSV missing columns: {missing}")
        sys.exit(1)
    return df

# ── Throughput helpers ────────────────────────────────────────────────────────

def throughput(n_col, t_col, df):
    """Returns ops/second series."""
    return df[n_col] / df[t_col]

# ── Plot ──────────────────────────────────────────────────────────────────────

def build_figure(df: pd.DataFrame) -> plt.Figure:
    fig = plt.figure(figsize=(16, 12))
    fig.suptitle(
        "Phase 5 — HFT Order Book  ·  Performance Analysis",
        fontsize=15, fontweight="bold", y=0.98,
    )

    gs = fig.add_gridspec(3, 2, hspace=0.45, wspace=0.35)

    ax_add    = fig.add_subplot(gs[0, 0])
    ax_modify = fig.add_subplot(gs[0, 1])
    ax_delete = fig.add_subplot(gs[1, 0])
    ax_lookup = fig.add_subplot(gs[1, 1])
    ax_comp   = fig.add_subplot(gs[2, 0])
    ax_lat    = fig.add_subplot(gs[2, 1])

    ns = df["n"]

    # ── Helper ────────────────────────────────────────────────────────────────
    def plot_op(ax, basic_col, opt_col, title):
        basic_tp = throughput("n", basic_col, df) / 1e6
        opt_tp   = throughput("n", opt_col,   df) / 1e6
        ax.plot(ns, basic_tp, marker="o", color=BLUE,   label="Basic",     linewidth=2)
        ax.plot(ns, opt_tp,   marker="s", color=ORANGE, label="Optimised", linewidth=2)
        ax.set_title(title)
        ax.set_xlabel("Order count")
        ax.set_ylabel("Throughput (M ops/s)")
        ax.xaxis.set_major_formatter(ticker.FuncFormatter(lambda x, _: f"{int(x):,}"))
        ax.yaxis.set_major_formatter(ticker.FormatStrFormatter("%.1f"))
        ax.legend()
        ax.grid(True, alpha=0.35)
        ax.set_xlim(left=0)

    plot_op(ax_add,    "basic_add",    "opt_add",    "Add throughput")
    plot_op(ax_modify, "basic_modify", "opt_modify", "Modify throughput")
    plot_op(ax_delete, "basic_delete", "opt_delete", "Delete throughput")
    plot_op(ax_lookup, "basic_lookup", "opt_lookup", "Lookup throughput")

    # ── Speedup comparison bar chart ──────────────────────────────────────────
    ops     = ["add", "modify", "delete", "lookup"]
    colors  = [BLUE, ORANGE, GREEN, PURPLE]
    speedups = [
        (df[f"basic_{op}"] / df[f"opt_{op}"]).mean()
        for op in ops
    ]
    bars = ax_comp.bar(ops, speedups, color=colors, edgecolor="white", linewidth=1.2)
    ax_comp.axhline(1.0, color=GRAY, linestyle="--", linewidth=1, label="No speedup")
    for bar, val in zip(bars, speedups):
        ax_comp.text(bar.get_x() + bar.get_width() / 2, val + 0.02,
                     f"{val:.2f}×", ha="center", va="bottom", fontsize=10)
    ax_comp.set_title("Mean speedup: Optimised vs Basic")
    ax_comp.set_ylabel("Speedup factor")
    ax_comp.set_ylim(bottom=0)
    ax_comp.legend()
    ax_comp.grid(True, axis="y", alpha=0.35)

    # ── Average latency comparison (ns/op) ───────────────────────────────────
    def avg_lat_ns(t_col):
        return (df[t_col] / df["n"] * 1e9)  # seconds → nanoseconds

    x = np.arange(len(ops))
    width = 0.35
    basic_lats = [avg_lat_ns(f"basic_{op}").mean() for op in ops]
    opt_lats   = [avg_lat_ns(f"opt_{op}").mean()   for op in ops]

    ax_lat.bar(x - width/2, basic_lats, width, label="Basic",     color=BLUE,   alpha=0.85)
    ax_lat.bar(x + width/2, opt_lats,   width, label="Optimised", color=ORANGE, alpha=0.85)
    ax_lat.set_xticks(x)
    ax_lat.set_xticklabels(ops)
    ax_lat.set_title("Mean latency per operation")
    ax_lat.set_ylabel("Latency (ns/op)")
    ax_lat.legend()
    ax_lat.grid(True, axis="y", alpha=0.35)

    return fig

# ── Entry point ───────────────────────────────────────────────────────────────

def main():
    parser = argparse.ArgumentParser(description="Generate HFT Order Book performance chart")
    parser.add_argument("--csv",  default="results/benchmark.csv",
                        help="Path to benchmark CSV (default: results/benchmark.csv)")
    parser.add_argument("--out",  default="results/performance.png",
                        help="Output PNG path (default: results/performance.png)")
    parser.add_argument("--show", action="store_true",
                        help="Display the chart instead of saving")
    args = parser.parse_args()

    df  = load_csv(args.csv)
    fig = build_figure(df)

    if args.show:
        plt.show()
    else:
        Path(args.out).parent.mkdir(parents=True, exist_ok=True)
        fig.savefig(args.out, bbox_inches="tight")
        print(f"Chart saved to {args.out}")


if __name__ == "__main__":
    main()

import csv
import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

BLUE, ORANGE = "#257de0", "#f47230"
INK, INK2, GRID = "#191919", "#666666", "#e6e6e6"
SCALE = 10


def load(path):
    with open(path) as f:
        rows = [r for r in csv.DictReader(f)]
    t0 = float(rows[0]["t"])
    out = {k: [] for k in ("min", "soc", "cell_max", "cell_min", "current", "ccl", "dcl")}
    for r in rows:
        out["min"].append((float(r["t"]) - t0) * SCALE / 60)
        out["soc"].append(float(r["soc"]))
        out["cell_max"].append(float(r["cell_max"]))
        out["cell_min"].append(float(r["cell_min"]))
        out["current"].append(abs(float(r["current"])))
        out["ccl"].append(float(r["ccl"]) if r["ccl"] else None)
        out["dcl"].append(float(r["dcl"]) if r["dcl"] else None)
    return out


def style(ax, ylabel):
    ax.set_ylabel(ylabel, color=INK2, fontsize=9)
    ax.grid(axis="y", color=GRID, linewidth=0.8)
    ax.set_axisbelow(True)
    for s in ("top", "right"):
        ax.spines[s].set_visible(False)
    for s in ("left", "bottom"):
        ax.spines[s].set_color("#bbbbbb")
    ax.tick_params(colors=INK2, labelsize=8.5)


def ref(ax, x, y, label, ha="right"):
    ax.axhline(y, color="#999999", linewidth=1, linestyle=(0, (4, 3)))
    ax.text(x, y, f" {label} ", color=INK2, fontsize=8, va="bottom", ha=ha)


def column(axes, d, kind):
    t = d["min"]
    cell = d["cell_max"] if kind == "charge" else d["cell_min"]
    limit = d["ccl"] if kind == "charge" else d["dcl"]
    a = axes[0]
    a.plot(t, cell, color=BLUE, linewidth=2)
    style(a, "highest cell (V)" if kind == "charge" else "lowest cell (V)")
    if kind == "charge":
        ref(a, t[-1], 3.65, "BMS trips 3.65 V")
        ref(a, t[-1], 3.55, "cell-full limit 3.55 V")
        ref(a, t[-1], 3.40, "taper starts 3.40 V")
        a.set_ylim(3.30, 3.72)
    else:
        ref(a, t[0], 3.05, "taper starts 3.05 V", "left")
        ref(a, t[0], 2.85, "bridge stops 2.85 V", "left")
        ref(a, t[0], 2.70, "BMS trips 2.70 V", "left")
        a.set_ylim(2.6, 3.3)
    a.set_title("Charge to full · 100 Ah LFP, 16S" if kind == "charge" else "Discharge to empty · 110 A load", loc="left", color=INK, fontsize=11, fontweight="bold")

    b = axes[1]
    b.plot(t, d["current"], color=BLUE, linewidth=2, label="battery current")
    b.plot(t, [v if v is not None else float("nan") for v in limit], color=ORANGE, linewidth=2, label="limit sent on CAN")
    style(b, "amps")
    b.legend(frameon=False, fontsize=8.5, loc="upper right", labelcolor=INK)
    b.set_ylim(0, 130)

    c = axes[2]
    c.plot(t, d["soc"], color=BLUE, linewidth=2)
    style(c, "state of charge (%)")
    c.set_xlabel("minutes (simulated battery time)", color=INK2, fontsize=9)


def main(charge, discharge, out):
    fig, axes = plt.subplots(3, 2, figsize=(12, 7.6), sharex="col", gridspec_kw={"hspace": 0.18, "wspace": 0.22})
    fig.patch.set_facecolor("white")
    column(axes[:, 0], load(charge), "charge")
    column(axes[:, 1], load(discharge), "discharge")
    fig.text(0.012, 0.012, "Simulated: the real bridge binary on a virtual CAN bus, driven by a battery model, Daly BMS emulator and inverter emulator (10× speed; charge ends after 10 s of absorption).", color=INK2, fontsize=8.5)
    fig.subplots_adjust(left=0.06, right=0.985, top=0.95, bottom=0.1)
    fig.savefig(out, dpi=150)


if __name__ == "__main__":
    main(*sys.argv[1:4])

#!/usr/bin/env python3
"""Замеры для отчёта по lab4: время выполнения и число записей в shuffle.

График 1: время vs число партиций P (уровни 1 и 2), среднее из REPEATS прогонов.
График 2: число записей в shuffle на уровнях 1, 2 и 4.

Запуск:  ./measure.py           (замеры + графики)
         ./measure.py --plot-only  (только графики из results.csv)
"""
import csv
import os
import re
import statistics
import subprocess
import sys
import time



HERE = os.path.dirname(os.path.abspath(__file__))
LAB4 = os.path.dirname(HERE)
HARNESS = os.path.join(LAB4, "harness.py")
WORKER = os.path.join(HERE, "out", "worker")
RESULTS = os.path.join(HERE, "results.csv")

PARTITIONS = [1, 2, 4, 8, 16, 32]
REPEATS = 10
LEVELS = [1, 2, 4]


def run_once(level, partitions):
    cmd = ["python3", HARNESS, "--level", str(level),
           "--partitions", str(partitions), "--cmd", WORKER]
    start = time.monotonic()
    proc = subprocess.run(cmd, capture_output=True, text=True, cwd=LAB4)
    elapsed = time.monotonic() - start
    if proc.returncode != 0:
        sys.exit(f"FAIL: level={level} partitions={partitions}\n{proc.stdout}\n{proc.stderr}")
    shuffle = int(re.search(r"shuffle=(\d+)", proc.stdout).group(1))
    return elapsed, shuffle


def measure():
    done = set()
    if os.path.exists(RESULTS):
        with open(RESULTS, encoding="utf-8") as fh:
            for row in csv.DictReader(fh):
                done.add((int(row["level"]), int(row["partitions"])))
    rows = []
    for level in LEVELS:
        for partitions in PARTITIONS:
            if (level, partitions) in done:
                continue  # точка уже замерена ранее
            for i in range(REPEATS):
                elapsed, shuffle = run_once(level, partitions)
                rows.append({"level": level, "partitions": partitions,
                             "run": i + 1, "time_s": round(elapsed, 3), "shuffle": shuffle})
                print(f"level={level} P={partitions} run={i + 1}: "
                      f"{elapsed:.2f} s, shuffle={shuffle}", flush=True)
    if rows:
        new_file = not os.path.exists(RESULTS)
        with open(RESULTS, "a", newline="", encoding="utf-8") as fh:
            writer = csv.DictWriter(fh, fieldnames=["level", "partitions", "run", "time_s", "shuffle"])
            if new_file:
                writer.writeheader()
            writer.writerows(rows)


def plot():
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    with open(RESULTS, encoding="utf-8") as fh:
        rows = [{k: (int(v) if k != "time_s" else float(v)) for k, v in row.items()}
                for row in csv.DictReader(fh)]

    def samples(level, partitions):
        return [r["time_s"] for r in rows
                if r["level"] == level and r["partitions"] == partitions]

    def avg_shuffle(level, partitions):
        vals = [r["shuffle"] for r in rows
                if r["level"] == level and r["partitions"] == partitions]
        return statistics.mean(vals)

    # График 1: свечи mplfinance — три прогона при каждом P как OHLC-свеча.
    # Open = 1-й прогон, Close = 3-й, High/Low = max/min, пунктир — среднее.
    # Уровни 1 и 2 — в двух панелях с общей осью времени и времени выполнения.
    import pandas as pd
    import mplfinance as mpf

    def ohlc(level):
        data = {"Open": [], "High": [], "Low": [], "Close": []}
        medians, runs = [], []
        for p in PARTITIONS:
            ts = samples(level, p)
            q1, _, q3 = statistics.quantiles(ts, n=4)  # тело = межквартильный размах
            data["Open"].append(q1)
            data["Close"].append(q3)
            data["High"].append(max(ts))
            data["Low"].append(min(ts))
            medians.append(statistics.median(ts))
            runs.append(ts)
        return (pd.DataFrame(data,
                             index=pd.date_range("2026-01-01", periods=len(PARTITIONS), freq="D")),
                medians, runs)

    xlabels = [f"2^{i}" for i in range(len(PARTITIONS))]
    levels_spec = [(1, "#e74c3c", "Level 1 (без Combiner)"),
                   (2, "#2ecc71", "Level 2 (с Combiner)")]
    fig, (ax_top, ax_bottom) = plt.subplots(
        2, 1, figsize=(9, 7), sharex=True,
        gridspec_kw={"height_ratios": [1, 1], "hspace": 0.12})
    for ax, (level, fill, label) in zip((ax_top, ax_bottom), levels_spec):
        df, medians, runs = ohlc(level)
        mc = mpf.make_marketcolors(up=fill, down=fill, edge="#2c3e50",
                                   wick="#2c3e50", inherit=True)
        style = mpf.make_mpf_style(base_mpf_style="yahoo", marketcolors=mc)
        mpf.plot(df, type="candle", ax=ax, style=style,
                 show_nontrading=False)
        # Все individual прогоны — точками со случайным горизонтальным джиттером.
        import random
        rng = random.Random(42)
        for x, ts in zip(range(len(PARTITIONS)), runs):
            ax.scatter([x + rng.uniform(-0.18, 0.18) for _ in ts], ts,
                       s=12, color=fill, alpha=0.55, edgecolors="none", zorder=4)
        ax.plot(range(len(PARTITIONS)), medians, linestyle="--", linewidth=1.2,
                color="#2c3e50", alpha=0.7, label=label)
        ax.scatter(range(len(PARTITIONS)), medians, marker="o", s=18,
                   color="white", edgecolors="#2c3e50", linewidths=1.0, zorder=5)
        ax.set_xlim(-0.6, len(PARTITIONS) - 0.4)
        ax.set_ylim(df["Low"].min() * 0.96, df["High"].max() * 1.04)
        ax.set_xticks(range(len(PARTITIONS)))
        ax.set_xticklabels(xlabels)
        ax.tick_params(axis="x", rotation=0)
        ax.set_ylabel("время, с")
        ax.grid(True, linestyle=":", alpha=0.5)
        ax.legend(fontsize=9, loc="upper left")
    ax_bottom.set_xlabel("число партиций P")
    fig.suptitle("Свечки: тело — Q1–Q3, тени — min/max, кружок — медиана, точки — все 10 прогонов",
                 fontsize=10)
    fig.tight_layout()
    fig.savefig(os.path.join(HERE, "scaling.png"), dpi=150)

    # График 2: число записей в shuffle на уровнях 1, 2, 4 (при P=4).
    partitions = 4
    fig, ax = plt.subplots(figsize=(8, 5))
    levels = [1, 2, 4]
    ys = [avg_shuffle(lvl, partitions) for lvl in levels]
    bars = ax.bar([f"Level {lvl}" for lvl in levels], ys,
                  color=["#e74c3c", "#2ecc71", "#3498db"])
    for bar, y in zip(bars, ys):
        ax.text(bar.get_x() + bar.get_width() / 2, y, f"{y:.0f}",
                ha="center", va="bottom")
    ax.set_xlabel(f"уровень задания (партиции = {partitions})")
    ax.set_ylabel("записей в журнале shuffle")
    ax.grid(True, axis="y", linestyle=":", alpha=0.5)
    fig.tight_layout()
    fig.savefig(os.path.join(HERE, "traffic.png"), dpi=150)
    print(f"графики: {HERE}/scaling.png, {HERE}/traffic.png")


if __name__ == "__main__":
    if "--plot-only" not in sys.argv:
        measure()
    plot()
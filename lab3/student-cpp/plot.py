#!/usr/bin/env python3
"""Builds the report graphs from results/*.csv into img/. Requires matplotlib."""
import csv
import os
import statistics

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

HERE = os.path.dirname(os.path.abspath(__file__))
RESULTS = os.path.join(HERE, "results")
IMG = os.path.join(HERE, "img")

TITLES = {"1": "Q1 DYX→CDG (тяжёлый)", "2": "Q2 WQU→IST (тяжёлый)",
          "6": "Q6 BEC→LHR (тяжёлый)", "12": "Q12 TNL→LSJ (лёгкий)"}
IMPL_NAMES = {"static": "static: std::thread, статичные блоки", "pool": "pool: атомарный счётчик задач"}
THREAD_TICKS = [1, 2, 4, 8, 16, 18, 36]
CHUNK_TICKS = [1, 4, 16, 64, 256, 1024, 4096, 16384, 1000000]
RATE_TICKS = [10, 20, 50, 100, 200, 400]


def read(name):
    with open(os.path.join(RESULTS, name)) as f:
        return list(csv.DictReader(f))


def log2_axis(ticks, xlabel):
    plt.xscale("log", base=2)
    plt.xticks(ticks, [str(t) for t in ticks])
    plt.xlabel(xlabel)
    plt.grid(True, which="both", alpha=0.3)


def save(fig, name):
    os.makedirs(IMG, exist_ok=True)
    path = os.path.join(IMG, name)
    fig.savefig(path, bbox_inches="tight")
    plt.close(fig)
    print("wrote", path)


def speedup_plots():
    rows = read("stage1_speedup.csv")
    seq = {}   # query -> [ms]
    par = {}   # (impl, threads, query) -> [ms]
    for r in rows:
        if r["impl"] == "seq":
            seq.setdefault(r["query"], []).append(float(r["ms"]))
        else:
            par.setdefault((r["impl"], int(r["threads"]), r["query"]), []).append(float(r["ms"]))
    for q in sorted(seq, key=int):
        fig = plt.figure(figsize=(8, 4.7))
        plt.plot(THREAD_TICKS, THREAD_TICKS, "--", color="gray", label="идеальное ускорение")
        for impl in ("static", "pool"):
            points = sorted((t, statistics.median(seq[q]) / statistics.median(ms))
                            for (i, t, qq), ms in par.items() if i == impl and qq == q)
            xs = [p[0] for p in points]
            ys = [p[1] for p in points]
            plt.plot(xs, ys, marker="o", label=IMPL_NAMES[impl])
        log2_axis(THREAD_TICKS, "потоки (log2)")
        plt.ylabel("ускорение к последовательной версии")
        plt.title("Ускорение от числа потоков, " + TITLES.get(q, "Q" + q))
        plt.legend(loc="upper left")
        save(fig, "speedup-q%s.svg" % q)


def threshold_plot():
    rows = read("stage1_threshold.csv")
    med = {}   # (chunk, query) -> [ms]
    for r in rows:
        med.setdefault((int(r["chunk"]), r["query"]), []).append(float(r["ms"]))
    fig = plt.figure(figsize=(8, 4.7))
    for q in sorted({r["query"] for r in rows}, key=int):
        points = sorted((c, statistics.median(ms)) for (c, qq), ms in med.items() if qq == q)
        xs = [p[0] for p in points]
        ys = [p[1] for p in points]
        plt.plot(xs, ys, marker="o", label=TITLES.get(q, "Q" + q))
    log2_axis(CHUNK_TICKS, "порог деления: рейсов f2 на задачу (log2)")
    plt.ylabel("медиана времени запроса, мс")
    plt.ylim(bottom=0)
    plt.title("Время запроса от размера задачи (pool, 18 потоков)")
    plt.legend()
    save(fig, "threshold.svg")


def work_plot():
    rows = read("stage1_work.csv")
    busy = {(r["impl"], int(r["thread"])): float(r["busy_ms"]) for r in rows}
    threads = sorted({t for _, t in busy})
    names = {"static": "static (наивное деление)", "pool": "pool (порог 64)"}
    fig = plt.figure(figsize=(8, 4.7))
    for i, impl in enumerate(("static", "pool")):
        ys = [busy[(impl, t)] for t in threads]
        xs = [t + (i - 0.5) * 0.4 for t in threads]
        plt.bar(xs, ys, width=0.4, label=names[impl])
    plt.xticks(threads)
    plt.xlabel("поток")
    plt.ylabel("занятость потока, мс")
    plt.grid(True, axis="y", alpha=0.3)
    plt.title("Работа каждого потока внутри Q1 (%d потоков)" % len(threads))
    plt.legend()
    save(fig, "work-q1.svg")


def stage2_plot(rows, labels, name, field, hline, hline_label, title, ylabel, ylim):
    fig = plt.figure(figsize=(8, 4.7))
    for label in labels:
        points = sorted((float(r["rate"]), float(r[field])) for r in rows if r["label"] == label)
        xs = [p[0] for p in points]
        ys = [p[1] for p in points]
        plt.plot(xs, ys, marker="o", label=label)
    plt.axhline(hline, color="red", ls="--", lw=1.2, label=hline_label)
    log2_axis(RATE_TICKS, "поисков в секунду (log2)")
    plt.ylabel(ylabel)
    plt.ylim(*ylim)
    plt.title(title)
    plt.legend(loc="lower left")
    save(fig, name)


def stage2_plots():
    rows = read("stage2.csv")
    for r in rows:
        opts = r["opts"].replace("--opt;", "").replace("--opt ", "").replace(";", " ")
        r["label"] = r["impl"] + (" " + opts if opts else "")
    order = {"coro": 0, "blocking pool=64": 1, "blocking pool=256": 2, "blocking pool=512": 3}
    labels = sorted({r["label"] for r in rows}, key=lambda l: order.get(l, 9))
    stage2_plot(rows, labels, "stage2-p99.svg", "p99", 300, "дедлайн 300 мс",
                "Частота поисков → p99 времени ответа", "p99, мс", (265, 303))
    stage2_plot(rows, labels, "stage2-answered.svg", "answered", 98, "порог 98 %",
                "Частота поисков → answered%", "answered, %", (0, 105))
    stage2_plot(rows, [l for l in labels if l.startswith("blocking")], "stage2-pools.svg",
                "answered", 98, "порог 98 %", "Блокирующая версия: размер пула сдвигает предел",
                "answered, %", (0, 105))


if __name__ == "__main__":
    speedup_plots()
    threshold_plot()
    work_plot()
    stage2_plots()

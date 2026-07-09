#!/usr/bin/env python
"""Plot Pigeon experiment-grid CSVs in a Primrose-style layout."""

import argparse
import csv
from pathlib import Path


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", required=True)
    parser.add_argument("--out-dir", required=True)
    parser.add_argument("--fixed-clusters", type=int, default=512)
    parser.add_argument("--fixed-records", type=int, default=16000)
    parser.add_argument("--fixed-batch", type=int, default=1000)
    return parser.parse_args()


def load_rows(path: str) -> list[dict]:
    rows = []
    with open(path, "r", encoding="utf-8", newline="") as handle:
        for row in csv.DictReader(handle):
            for key in [
                "records",
                "clusters",
                "target_batch",
                "measured_queries",
                "top_k",
                "embedding_dim",
            ]:
                row[key] = int(row[key])
            for key in ["kqps", "comm_mb_per_query", "total_comm_mb"]:
                row[key] = float(row[key])
            rows.append(row)
    if not rows:
        raise ValueError("CSV has no rows")
    return rows


def require_matplotlib():
    try:
        import matplotlib.pyplot as plt
    except ImportError as exc:
        raise SystemExit("install matplotlib first: python -m pip install matplotlib") from exc
    return plt


def series(rows: list[dict], x_key: str, y_key: str, filters: dict) -> tuple[list[int], list[float]]:
    filtered = [
        row
        for row in rows
        if all(row.get(key) == value for key, value in filters.items())
    ]
    filtered.sort(key=lambda row: row[x_key])
    return [row[x_key] for row in filtered], [row[y_key] for row in filtered]


def plot_fig5(rows: list[dict], out_dir: Path, fixed_clusters: int, fixed_records: int, fixed_batch: int) -> None:
    plt = require_matplotlib()
    out_dir.mkdir(parents=True, exist_ok=True)

    fig, axes = plt.subplots(2, 3, figsize=(13, 7), constrained_layout=True)
    batches = sorted({row["target_batch"] for row in rows})
    clusters = sorted({row["clusters"] for row in rows})

    ax = axes[0][0]
    for batch in batches:
        x, y = series(rows, "records", "kqps", {"clusters": fixed_clusters, "target_batch": batch})
        if x:
            ax.plot(x, y, marker="o", label=f"m={batch:g}")
    ax.set_title("(a) TP vs. Database Size")
    ax.set_xlabel("|DB|")
    ax.set_ylabel("TP (kQPS)")
    ax.legend(fontsize=8)

    ax = axes[0][1]
    for cluster in clusters:
        x, y = series(rows, "target_batch", "kqps", {"records": fixed_records, "clusters": cluster})
        if x:
            ax.plot(x, y, marker="o", label=f"K={cluster}")
    ax.set_title("(b) TP vs. Query Size")
    ax.set_xlabel("m")
    ax.set_ylabel("TP (kQPS)")
    ax.legend(fontsize=8)

    ax = axes[0][2]
    for batch in batches:
        x, y = series(rows, "clusters", "kqps", {"records": fixed_records, "target_batch": batch})
        if x:
            ax.plot(x, y, marker="o", label=f"m={batch:g}")
    ax.set_title("(c) TP vs. Number of Clusters")
    ax.set_xlabel("K")
    ax.set_ylabel("TP (kQPS)")
    ax.legend(fontsize=8)

    ax = axes[1][0]
    for batch in batches:
        x, y = series(rows, "records", "comm_mb_per_query", {"clusters": fixed_clusters, "target_batch": batch})
        if x:
            ax.plot(x, y, marker="o", label=f"m={batch:g}")
    ax.set_title("(d) Comm vs. Database Size")
    ax.set_xlabel("|DB|")
    ax.set_ylabel("Comm (MB/query)")
    ax.legend(fontsize=8)

    ax = axes[1][1]
    for cluster in clusters:
        x, y = series(rows, "target_batch", "comm_mb_per_query", {"records": fixed_records, "clusters": cluster})
        if x:
            ax.plot(x, y, marker="o", label=f"K={cluster}")
    ax.set_title("(e) Comm vs. Query Size")
    ax.set_xlabel("m")
    ax.set_ylabel("Comm (MB/query)")
    ax.legend(fontsize=8)

    ax = axes[1][2]
    for batch in batches:
        x, y = series(rows, "clusters", "comm_mb_per_query", {"records": fixed_records, "target_batch": batch})
        if x:
            ax.plot(x, y, marker="o", label=f"m={batch:g}")
    ax.set_title("(f) Comm vs. Number of Clusters")
    ax.set_xlabel("K")
    ax.set_ylabel("Comm (MB/query)")
    ax.legend(fontsize=8)

    fig.suptitle("Pigeon Text Benchmark Grid")
    fig.savefig(out_dir / "fig5_primrose_style.png", dpi=220)
    fig.savefig(out_dir / "fig5_primrose_style.pdf")


def main() -> int:
    args = parse_args()
    rows = load_rows(args.input)
    plot_fig5(rows, Path(args.out_dir), args.fixed_clusters, args.fixed_records, args.fixed_batch)
    print(f"wrote plots to {args.out_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

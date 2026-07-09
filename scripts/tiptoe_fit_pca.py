#!/usr/bin/env python
"""Fit Tiptoe-style PCA projection for msmarco-distilbert-base-tas-b.

Input is a UTF-8 text file with one document or metadata string per line. The
output is a plain-text projection file consumed by the C++ embedding backend:

TIPTOE_PCA <raw_dim> <output_dim>
mean <raw_dim floats>
component 0 <raw_dim floats>
...
"""

import argparse
import os
import sys
from pathlib import Path

import numpy as np


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", required=True, help="one document per line")
    parser.add_argument("--output", required=True)
    parser.add_argument(
        "--model",
        default="sentence-transformers/msmarco-distilbert-base-tas-b",
        help="SentenceTransformers model name or local model path.",
    )
    parser.add_argument("--components", type=int, default=192)
    parser.add_argument("--max-tokens", type=int, default=512)
    parser.add_argument("--batch-size", type=int, default=32)
    return parser.parse_args()


def configure_network_env() -> None:
    proxy = os.environ.get("PIGEON_PROXY", "")
    if not proxy:
        current = " ".join(
            os.environ.get(name, "")
            for name in ("HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY", "http_proxy", "https_proxy", "all_proxy")
        )
        if "127.0.0.1:9" in current:
            proxy = "http://127.0.0.1:7897"
    if not proxy:
        proxy = windows_proxy_from_registry()
    if proxy:
        for name in ("HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY", "http_proxy", "https_proxy", "all_proxy"):
            os.environ[name] = proxy
        os.environ.setdefault("NO_PROXY", "localhost,127.0.0.1,::1")
        os.environ.setdefault("no_proxy", "localhost,127.0.0.1,::1")
    os.environ.pop("PIP_NO_INDEX", None)
    os.environ.setdefault("HF_HUB_DISABLE_SYMLINKS_WARNING", "1")


def windows_proxy_from_registry() -> str:
    if os.name != "nt":
        return ""
    try:
        import winreg

        with winreg.OpenKey(
            winreg.HKEY_CURRENT_USER,
            r"Software\Microsoft\Windows\CurrentVersion\Internet Settings",
        ) as key:
            enabled = winreg.QueryValueEx(key, "ProxyEnable")[0]
            server = str(winreg.QueryValueEx(key, "ProxyServer")[0])
    except OSError:
        return ""
    if not enabled or not server:
        return ""
    first = server.split(";")[0]
    if "=" in first:
        first = first.split("=", 1)[1]
    if "://" not in first:
        first = "http://" + first
    return first


def load_corpus(path: str) -> list[str]:
    lines = []
    with open(path, "r", encoding="utf-8") as handle:
        for line in handle:
            line = line.strip()
            if line:
                lines.append(line)
    if not lines:
        raise ValueError("PCA corpus is empty")
    return lines


def pad_components(components: np.ndarray, target_rows: int, raw_dim: int) -> np.ndarray:
    if components.shape[0] >= target_rows:
        return components[:target_rows]

    padded = np.zeros((target_rows, raw_dim), dtype=np.float64)
    padded[: components.shape[0]] = components
    for row in range(components.shape[0], target_rows):
        padded[row, row % raw_dim] = 1.0
    print(
        f"warning: only {components.shape[0]} PCA components were available; "
        f"padded to {target_rows}. Use a larger corpus to match Tiptoe.",
        file=sys.stderr,
    )
    return padded


def write_projection(path: str, mean: np.ndarray, components: np.ndarray) -> None:
    output = Path(path)
    output.parent.mkdir(parents=True, exist_ok=True)
    with output.open("w", encoding="utf-8", newline="\n") as handle:
        handle.write(f"TIPTOE_PCA {mean.shape[0]} {components.shape[0]}\n")
        handle.write("mean " + " ".join(f"{float(value):.12g}" for value in mean) + "\n")
        for row, component in enumerate(components):
            handle.write(
                f"component {row} "
                + " ".join(f"{float(value):.12g}" for value in component)
                + "\n"
            )


def main() -> int:
    args = parse_args()
    configure_network_env()
    os.environ.setdefault("TOKENIZERS_PARALLELISM", "false")

    try:
        from sentence_transformers import SentenceTransformer
    except ImportError as exc:
        print(
            "missing dependency: install sentence-transformers and torch first",
            file=sys.stderr,
        )
        raise exc

    corpus = load_corpus(args.input)
    model = SentenceTransformer(args.model)
    model.max_seq_length = args.max_tokens
    embeddings = model.encode(
        corpus,
        batch_size=args.batch_size,
        convert_to_numpy=True,
        normalize_embeddings=False,
        show_progress_bar=True,
    ).astype(np.float64)

    mean = embeddings.mean(axis=0)
    centered = embeddings - mean
    _, _, vt = np.linalg.svd(centered, full_matrices=False)
    components = pad_components(vt, args.components, embeddings.shape[1])
    write_projection(args.output, mean, components)
    print(
        f"wrote PCA projection: raw_dim={embeddings.shape[1]}, "
        f"output_dim={components.shape[0]}, documents={len(corpus)}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

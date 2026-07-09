#!/usr/bin/env python
"""Precompute Tiptoe-compatible embeddings for a Pigeon corpus file.

Input format: one text document per line.
Output format consumed by C++:
PIGEON_EMBEDDINGS <dimension>
<fnv64_hex> <v0> <v1> ...
"""

import argparse
import os
import re
from pathlib import Path

import numpy as np


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--pca", required=True)
    parser.add_argument(
        "--model",
        default="sentence-transformers/msmarco-distilbert-base-tas-b",
    )
    parser.add_argument("--batch-size", type=int, default=32)
    parser.add_argument("--max-tokens", type=int, default=512)
    parser.add_argument("--max-text-chars", type=int, default=2048)
    parser.add_argument("--limit", type=int, default=0)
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


def fnv1a64(text: str) -> int:
    value = 1469598103934665603
    for byte in text.encode("utf-8"):
        value ^= byte
        value = (value * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return value


def normalize_text(text: str, max_text_chars: int) -> str:
    text = re.sub(r"\s+", " ", text).strip()
    if max_text_chars > 0:
        text = text[:max_text_chars]
    return text


def load_texts(path: str, max_text_chars: int, limit: int) -> list[str]:
    texts = []
    with open(path, "r", encoding="utf-8", errors="ignore") as handle:
        for line in handle:
            text = normalize_text(line, max_text_chars)
            if not text:
                continue
            texts.append(text)
            if limit and len(texts) >= limit:
                break
    return texts


def load_pca(path: str) -> tuple[np.ndarray, np.ndarray]:
    with open(path, "r", encoding="utf-8") as handle:
        header = handle.readline().strip().split()
        if len(header) != 3 or header[0] != "TIPTOE_PCA":
            raise ValueError("invalid PCA header")
        raw_dim = int(header[1])
        out_dim = int(header[2])

        mean_parts = handle.readline().strip().split()
        if not mean_parts or mean_parts[0] != "mean":
            raise ValueError("missing PCA mean row")
        mean = np.array([float(value) for value in mean_parts[1:]], dtype=np.float64)
        if mean.shape[0] != raw_dim:
            raise ValueError("PCA mean dimension mismatch")

        components = []
        for row in range(out_dim):
            parts = handle.readline().strip().split()
            if len(parts) < 3 or parts[0] != "component" or int(parts[1]) != row:
                raise ValueError("PCA component row mismatch")
            component = np.array([float(value) for value in parts[2:]], dtype=np.float64)
            if component.shape[0] != raw_dim:
                raise ValueError("PCA component dimension mismatch")
            components.append(component)
    return mean, np.vstack(components)


def l2_normalize(matrix: np.ndarray) -> np.ndarray:
    norms = np.linalg.norm(matrix, axis=1, keepdims=True)
    norms[norms == 0.0] = 1.0
    return matrix / norms


def main() -> int:
    args = parse_args()
    configure_network_env()
    try:
        from sentence_transformers import SentenceTransformer
    except ImportError as exc:
        raise SystemExit("install dependency first: python -m pip install sentence-transformers torch") from exc

    texts = load_texts(args.input, args.max_text_chars, args.limit)
    if not texts:
        raise SystemExit("no usable input texts")

    mean, components = load_pca(args.pca)
    model = SentenceTransformer(args.model)
    model.max_seq_length = args.max_tokens

    output = Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)

    with output.open("w", encoding="utf-8", newline="\n") as out:
        out.write(f"PIGEON_EMBEDDINGS {components.shape[0]}\n")
        for start in range(0, len(texts), args.batch_size):
            batch = texts[start:start + args.batch_size]
            raw = model.encode(
                batch,
                batch_size=args.batch_size,
                convert_to_numpy=True,
                normalize_embeddings=False,
                show_progress_bar=False,
            ).astype(np.float64)
            projected = (raw - mean) @ components.T
            projected = l2_normalize(projected)
            for text, vector in zip(batch, projected):
                out.write(f"{fnv1a64(text):016x} ")
                out.write(" ".join(f"{float(value):.9g}" for value in vector))
                out.write("\n")
            print(f"embedded {min(start + len(batch), len(texts))}/{len(texts)}")

    print(f"wrote {len(texts)} embeddings to {output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

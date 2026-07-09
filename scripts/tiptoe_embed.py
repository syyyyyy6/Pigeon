#!/usr/bin/env python
"""Emit one Tiptoe text embedding as whitespace-separated floats.

The C++ prototype calls this script when built with
PIGEON_USE_TIPTOE_EMBEDDING=ON. The model is the one used by Tiptoe for text
search: sentence-transformers/msmarco-distilbert-base-tas-b. The script leaves
normalization and PCA projection to the C++ layer.
"""

import argparse
import base64
import os
import sys


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--model",
        default="sentence-transformers/msmarco-distilbert-base-tas-b",
        help="SentenceTransformers model name or local model path.",
    )
    parser.add_argument("--max-tokens", type=int, default=512)
    parser.add_argument("--text", default=None)
    parser.add_argument("--text-b64", default=None)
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


def main() -> int:
    args = parse_args()
    if args.text is None and args.text_b64 is None:
        print("one of --text or --text-b64 is required", file=sys.stderr)
        return 2

    text = args.text
    if args.text_b64 is not None:
        text = base64.b64decode(args.text_b64.encode("ascii")).decode("utf-8")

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

    model = SentenceTransformer(args.model)
    model.max_seq_length = args.max_tokens
    vector = model.encode(
        [text],
        batch_size=1,
        convert_to_numpy=True,
        normalize_embeddings=False,
        show_progress_bar=False,
    )[0]
    print(" ".join(f"{float(value):.9g}" for value in vector))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

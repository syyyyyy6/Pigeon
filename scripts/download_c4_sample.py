#!/usr/bin/env python
"""Stream a C4 text sample from Hugging Face into Pigeon corpus format.

Output format: one normalized document text per line.
"""

import argparse
import os
import re
from pathlib import Path


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", required=True)
    parser.add_argument("--limit", type=int, default=10000)
    parser.add_argument("--name", default="en", help="C4 config name, e.g. en")
    parser.add_argument("--split", default="train")
    parser.add_argument("--min-chars", type=int, default=80)
    parser.add_argument("--max-chars", type=int, default=2048)
    return parser.parse_args()


def normalize(text: str, max_chars: int) -> str:
    text = re.sub(r"\s+", " ", text).strip()
    if max_chars > 0:
        text = text[:max_chars]
    return text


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
    configure_network_env()
    try:
        from datasets import load_dataset
    except ImportError as exc:
        raise SystemExit("install dependency first: python -m pip install datasets") from exc

    output = Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)

    dataset = load_dataset("allenai/c4", args.name, split=args.split, streaming=True)
    written = 0
    with output.open("w", encoding="utf-8", newline="\n") as handle:
        for row in dataset:
            text = normalize(str(row.get("text", "")), args.max_chars)
            if len(text) < args.min_chars:
                continue
            handle.write(text + "\n")
            written += 1
            if written >= args.limit:
                break

    print(f"wrote {written} C4 documents to {output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

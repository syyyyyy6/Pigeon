#!/usr/bin/env python
"""Prepare C4-style JSONL files for Pigeon text benchmarks.

The output format is intentionally simple: one normalized document text per
line. The C++ benchmark can read this file directly with --corpus.
"""

import argparse
import gzip
import json
import re
from pathlib import Path
from typing import Iterable, TextIO


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", nargs="+", required=True, help="JSONL/TXT files or directories")
    parser.add_argument("--output", required=True)
    parser.add_argument("--limit", type=int, default=0, help="maximum output documents; 0 means no limit")
    parser.add_argument("--min-chars", type=int, default=80)
    parser.add_argument("--max-chars", type=int, default=2048)
    return parser.parse_args()


def iter_paths(inputs: list[str]) -> Iterable[Path]:
    for item in inputs:
        path = Path(item)
        if path.is_dir():
            for child in sorted(path.rglob("*")):
                if child.is_file() and child.suffix.lower() in {".jsonl", ".gz", ".txt"}:
                    yield child
        else:
            yield path


def open_text(path: Path) -> TextIO:
    if path.suffix.lower() == ".gz":
        return gzip.open(path, "rt", encoding="utf-8", errors="ignore")
    return path.open("r", encoding="utf-8", errors="ignore")


def normalize(text: str, max_chars: int) -> str:
    text = re.sub(r"\s+", " ", text).strip()
    if max_chars > 0:
        text = text[:max_chars]
    return text


def extract_text(line: str) -> str:
    line = line.strip()
    if not line:
        return ""
    if line.startswith("{"):
        try:
            value = json.loads(line)
        except json.JSONDecodeError:
            return ""
        return str(value.get("text", ""))
    if "\t" in line:
        return line.split("\t", 1)[1]
    return line


def main() -> int:
    args = parse_args()
    output = Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)

    written = 0
    with output.open("w", encoding="utf-8", newline="\n") as out:
        for path in iter_paths(args.input):
            with open_text(path) as handle:
                for line in handle:
                    text = normalize(extract_text(line), args.max_chars)
                    if len(text) < args.min_chars:
                        continue
                    out.write(text + "\n")
                    written += 1
                    if args.limit and written >= args.limit:
                        print(f"wrote {written} documents to {output}")
                        return 0
    print(f"wrote {written} documents to {output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

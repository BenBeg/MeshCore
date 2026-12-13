#!/usr/bin/env python3
"""Print the largest project-owned GCC .su stack frames."""
from __future__ import annotations

import argparse
from pathlib import Path


def collect(paths: list[Path]) -> list[tuple[int, str, str]]:
    rows: list[tuple[int, str, str]] = []
    seen: set[tuple[str, int, str]] = set()
    for root in paths:
        files = [root] if root.is_file() else sorted(root.rglob("*.su"))
        for file in files:
            try:
                lines = file.read_text(encoding="utf-8", errors="replace").splitlines()
            except OSError:
                continue
            for line in lines:
                parts = line.rsplit("\\t", 2)
                if len(parts) != 3:
                    continue
                source, frame_text, qualifier = parts
                if not (source.startswith("src/") or source.startswith("examples/simple_repeater/")):
                    continue
                try:
                    frame = int(frame_text)
                except ValueError:
                    continue
                key = (source, frame, qualifier)
                if key in seen:
                    continue
                seen.add(key)
                rows.append((frame, source, qualifier))
    return sorted(rows, key=lambda row: (-row[0], row[1]))


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("paths", nargs="+", type=Path)
    parser.add_argument("--limit", type=int, default=40)
    args = parser.parse_args()
    rows = collect(args.paths)
    print("## Largest project-owned static stack frames")
    print()
    print("Compiler -fstack-usage per-function estimates; not call-chain or runtime high-water measurements.")
    print()
    for frame, source, qualifier in rows[:max(0, args.limit)]:
        print(f"{source}\\t{frame}\\t{qualifier}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

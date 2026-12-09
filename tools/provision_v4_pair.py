#!/usr/bin/env python3
"""Generate a private pair of ESP-IDF NVS provisioning CSVs. No flashing."""
import argparse
import csv
import os
from pathlib import Path
import secrets
import sys


def create_pair(directory: Path, node_a: int = 1, node_b: int = 2) -> None:
    if not (1 <= node_a <= 65534 and 1 <= node_b <= 65534 and node_a != node_b):
        raise ValueError("invalid distinct node IDs")
    directory = directory.expanduser().absolute()
    # Refuse repository-local storage even if ignored. Parent must exist.
    parent = directory.parent.resolve(strict=True)
    if any((p / ".git").exists() for p in (parent, *parent.parents)):
        raise ValueError("credential directory must be outside a Git checkout")
    directory = parent / directory.name
    # Atomic exclusive creation; never overwrite a previous credential set.
    directory.mkdir(mode=0o700, exist_ok=False)
    root = secrets.token_bytes(32)
    while not any(root):
        root = secrets.token_bytes(32)
    for local, peer in ((node_a, node_b), (node_b, node_a)):
        path = directory / f"node{local}.csv"
        fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        with os.fdopen(fd, "w", encoding="ascii", newline="") as f:
            w = csv.writer(f, lineterminator="\n")
            w.writerow(("key", "type", "encoding", "value"))
            w.writerow(("ltv_auth", "namespace", "", ""))
            w.writerow(("schema", "data", "u8", "1"))
            w.writerow(("local_id", "data", "u16", local))
            w.writerow(("peer_id", "data", "u16", peer))
            w.writerow(("root", "data", "hex2bin", root.hex()))
    # No root, hash, or CSV contents printed.


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--out", type=Path, required=True, help="new private directory outside Git")
    p.add_argument("--nodes", type=int, nargs=2, default=(1, 2))
    a = p.parse_args()
    try:
        create_pair(a.out, *a.nodes)
    except (OSError, ValueError):
        print("Provisioning failed: check new directory, permissions and node IDs. Do not reuse partial output.", file=sys.stderr)
        return 1
    print("Created two private NVS CSV files. No device was flashed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

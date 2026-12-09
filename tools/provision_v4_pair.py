#!/usr/bin/env python3
"""Generate a private pair of ESP-IDF NVS provisioning CSVs. No flashing."""
import argparse
import csv
import os
from pathlib import Path
import secrets
import subprocess
import sys


def require_outside_git(parent: Path) -> None:
    """Check actual repository discovery, not merely an orphan .git marker."""
    # Ignore overrides that could redirect discovery or hide ancestor repos.
    env = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}
    env["LC_ALL"] = "C"
    env["GIT_DISCOVERY_ACROSS_FILESYSTEM"] = "1"
    # Probe ancestor markers independently as well, so an invalid nested
    # marker cannot hide a valid enclosing repository.
    candidates = [parent, *(p for p in parent.parents if
                             (p / ".git").exists() or (p / "HEAD").exists())]
    for candidate in candidates:
        result = subprocess.run(
            ["git", "-C", str(candidate), "rev-parse", "--absolute-git-dir"],
            env=env, capture_output=True, text=True, check=False,
        )
        if result.returncode == 0:
            raise ValueError("credential directory must be outside a Git checkout")
        if (result.returncode != 128 or
                not result.stderr.startswith("fatal: not a git repository")):
            raise ValueError("unable to verify Git repository boundary")


def create_pair(directory: Path, node_a: int = 1, node_b: int = 2) -> None:
    if not (1 <= node_a <= 65534 and 1 <= node_b <= 65534 and node_a != node_b):
        raise ValueError("invalid distinct node IDs")
    directory = directory.expanduser().absolute()
    # Refuse repository-local storage even if ignored. Parent must exist.
    parent = directory.parent.resolve(strict=True)
    require_outside_git(parent)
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
    except ValueError as exc:
        print(f"Provisioning failed: {exc}. Do not reuse partial output.", file=sys.stderr)
        return 1
    except OSError as exc:
        print(f"Provisioning failed: {exc.strerror or type(exc).__name__}. Do not reuse partial output.", file=sys.stderr)
        return 1
    print("Created two private NVS CSV files. No device was flashed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""Operate one supervised authenticated V4.3 DTN session; no flash or firmware changes."""
import argparse
from datetime import datetime
import os
from pathlib import Path
import re
import sys
import time

import serial

class Node:
    def __init__(self, number, path, directory):
        self.number = number
        self.path = path
        self.port = serial.Serial(port=None, baudrate=115200, timeout=0,
                                  write_timeout=1, exclusive=True)
        self.port.dtr = False
        self.port.rts = False
        self.port.port = path
        self.log = None
        try:
            self.port.open()
            self.log = (directory / f"node{number}.raw.log").open("wb")
        except BaseException:
            self.port.close()
            raise
        self.buf = bytearray()
        self.status = None
        self.auto_status = None
        self.armed = False
        self.result = None

    def send(self, cmd):
        data = (cmd + "\n").encode("ascii")
        if self.port.write(data) != len(data):
            raise RuntimeError(f"Short write to NODE {self.number}")
        print(f"> NODE {self.number}: {cmd}", flush=True)

    def poll(self):
        data = self.port.read(4096)
        if not data:
            return
        self.log.write(data)
        self.log.flush()
        self.buf.extend(data)
        while b"\n" in self.buf:
            raw, _, rest = self.buf.partition(b"\n")
            self.buf = bytearray(rest)
            line = re.sub(r"\x1b\[[0-9;]*[A-Za-z]", "", raw.decode("utf-8", "replace")).strip()
            print(f"[NODE {self.number}] {line}", flush=True)
            if "AUTH_STATUS " in line:
                self.status = dict(re.findall(r"(\w+)=(-?\d+)", line))
            if "AUTH_AUTO_STATUS " in line:
                self.auto_status = dict(re.findall(r"(\w+)=(-?\d+)", line))
            if "AUTH_ARMED " in line and f"node={self.number} " in line:
                self.armed = True
            if "AUTH_RESULT " in line:
                self.result = line
        if len(self.buf) > 65536:
            raise RuntimeError(f"Unterminated console data from NODE {self.number}")

    def close(self):
        self.port.close()
        if self.log:
            self.log.close()

def pump(nodes):
    for n in nodes:
        n.poll()
    time.sleep(0.01)

def until(nodes, predicate, seconds):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        pump(nodes)
        if predicate():
            return True
    return False

def check_idle(nodes, auto=False):
    for n in nodes:
        n.status = None
        n.auto_status = None
        n.send("STATUS")
    if not until(nodes, lambda: all(n.status is not None and
                                    (not auto or n.auto_status is not None)
                                    for n in nodes), 5):
        raise RuntimeError("Missing STATUS reply; no session started")
    for n in nodes:
        expected = {"node": str(n.number), "armed": "0", "used": "0", "state": "0",
                    "attempts": "0", "tx_ok": "0", "denied": "0", "errors": "0",
                    "timeouts": "0", "unique": "0", "purge": "0",
                    "sessions": "0", "physical_tx": "0", "physical_rx": "0",
                    "sack_tx": "0", "sack_rx": "0", "security_errors": "0"}
        bad = {k: (n.status.get(k), v) for k, v in expected.items()
               if n.status.get(k) != v}
        if auto:
            auto_expected = {"auto": "1", "completed": "0", "active_peer": "0",
                             "charged_us": "0", "airtime_denied": "0",
                             "credit_us": "10000000"}
            bad.update({k: (n.auto_status.get(k), v) for k, v in auto_expected.items()
                        if n.auto_status.get(k) != v})
        elif n.auto_status and n.auto_status.get("auto") == "1":
            raise RuntimeError("Automatic firmware requires --auto")
        if bad or n.result:
            raise RuntimeError(f"NODE {n.number} not in clean bench state: {bad}; result={n.result}")

def abort(nodes):
    for n in nodes:
        if n.result is None:
            try:
                n.send("ABORT")
            except Exception as exc:
                print(f"ABORT write failed NODE {n.number}: {exc}", file=sys.stderr)
    try:
        until(nodes, lambda: all(n.result is not None for n in nodes), 5)
    except Exception as exc:
        print(f"Abort capture failed: {exc}", file=sys.stderr)

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--node1", required=True, help="Verified stable device path for node 1")
    parser.add_argument("--node2", required=True, help="Verified stable device path for node 2")
    parser.add_argument("--logs", type=Path, default=Path.home() / "lora-bench-logs")
    parser.add_argument("--status-only", action="store_true", help="Verify both idle nodes without ARM/START")
    parser.add_argument("--auto", action="store_true",
                        help="Supervised two-encounter automatic bench; both images must match")
    args = parser.parse_args()
    os.umask(0o077)
    p1, p2 = args.node1, args.node2
    if os.path.realpath(p1) == os.path.realpath(p2):
        raise RuntimeError("Both node paths resolve to the same device")
    directory = args.logs / datetime.now().strftime(("6F4_" if args.auto else "5F1_") + "%Y%m%d_%H%M%S_%f")
    directory.mkdir(mode=0o700, parents=True, exist_ok=False)
    (directory / "ports.txt").write_text(f"NODE 1: {p1}\nNODE 2: {p2}\n")
    print(f"Logs: {directory}", flush=True)
    nodes = []
    started = False
    try:
        nodes.append(Node(1, p1, directory))
        nodes.append(Node(2, p2, directory))
        # Drain startup/old console output. Query current state; never reset.
        until(nodes, lambda: False, 0.5)
        check_idle(nodes, args.auto)
        if args.status_only:
            print("Both authenticated bench nodes idle; no RF authorized.")
            return 0
        scope = "dois encontros automáticos em até 60 s" if args.auto else "uma única sessão"
        print("\nConfirme pessoalmente: antenas compatíveis conectadas, maior separação, "
              f"autorização para {scope} em bancada supervisionada na faixa de 915 MHz.")
        if input("Digite AUTORIZO para iniciar; qualquer outra resposta cancela: ").strip() != "AUTORIZO":
            print("Cancelado antes de ARM/START.")
            return 2
        check_idle(nodes, args.auto)
        started = True
        if args.auto:
            # Higher ID is passive until receiving an authenticated OFFER.
            nodes[1].send("ARM_AUTO")
            if not until(nodes, lambda: nodes[1].armed or nodes[1].result is not None, 3):
                raise RuntimeError("NODE 2 did not confirm ARM_AUTO")
            if nodes[1].result:
                raise RuntimeError("NODE 2 ended before NODE 1 ARM_AUTO")
            nodes[0].send("ARM_AUTO")
        else:
            nodes[0].send("ARM")
            if not until(nodes, lambda: nodes[0].armed or nodes[0].result is not None, 3):
                raise RuntimeError("NODE 1 did not confirm ARM")
            if nodes[0].result:
                raise RuntimeError("NODE 1 ended before START")
            nodes[1].send("START")
        end = time.monotonic() + 65
        while time.monotonic() < end:
            pump(nodes)
            if any(n.result and "AUTH_RESULT FAIL" in n.result for n in nodes):
                abort(nodes)
                break
            if all(n.result for n in nodes):
                break
        else:
            print("Host deadline reached; sending ABORT.", flush=True)
            abort(nodes)
        passed = all(n.result and "AUTH_RESULT PASS" in n.result and
                     "standby=0" in n.result and "RF_LOCKED=1" in n.result for n in nodes)
        if args.auto:
            passed = passed and all(n.auto_status and n.auto_status.get("auto") == "1" and
                n.auto_status.get("completed") == "2" and n.auto_status.get("active_peer") == "0" and
                n.auto_status.get("airtime_denied") == "0" and n.status and
                n.status.get("sessions") == "2" and n.status.get("unique") == "3" and
                n.status.get("armed") == "0" for n in nodes)
        summary = "\n".join(f"NODE {n.number}: {n.result or 'NO RESULT'}" for n in nodes)
        (directory / "summary.txt").write_text(summary + "\n")
        print(summary)
        print(f"SESSION {'PASS' if passed else 'FAIL/INCOMPLETE'}; logs: {directory}")
        return 0 if passed else 1
    except BaseException as exc:
        if started:
            abort(nodes)
        print(f"Stopped: {exc}; logs: {directory}", file=sys.stderr)
        return 1
    finally:
        for n in nodes:
            n.close()

if __name__ == "__main__":
    sys.exit(main())

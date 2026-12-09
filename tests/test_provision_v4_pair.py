import csv
import os
from pathlib import Path
import tempfile
import unittest
from tools.provision_v4_pair import create_pair


class ProvisionV4Tests(unittest.TestCase):
    def test_pair_identity_and_permissions(self):
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "pair"
            create_pair(p)
            self.assertEqual(p.stat().st_mode & 0o777, 0o700)
            rows = []
            for local, peer in ((1, 2), (2, 1)):
                f = p / f"node{local}.csv"
                self.assertEqual(f.stat().st_mode & 0o777, 0o600)
                with f.open(newline="") as stream:
                    r = {v["key"]: v for v in csv.DictReader(stream)}
                self.assertEqual(r["local_id"]["value"], str(local))
                self.assertEqual(r["peer_id"]["value"], str(peer))
                self.assertEqual(r["root"]["encoding"], "hex2bin")
                self.assertEqual(len(bytes.fromhex(r["root"]["value"])), 32)
                self.assertTrue(any(bytes.fromhex(r["root"]["value"])))
                rows.append(r["root"]["value"])
            self.assertEqual(*rows)
            with self.assertRaises(FileExistsError):
                create_pair(p)
            q = Path(tmp) / "other"
            create_pair(q)
            with (q / "node1.csv").open(newline="") as stream:
                new = {v["key"]: v["value"] for v in csv.DictReader(stream)}
            self.assertNotEqual(rows[0], new["root"])

    def test_reject_checkout_and_invalid_ids(self):
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp)
            (p / ".git").mkdir()
            with self.assertRaises(ValueError):
                create_pair(p / "pair")
            for a, b in ((0, 2), (1, 1), (1, 65535)):
                with self.assertRaises(ValueError):
                    create_pair(p / "bad", a, b)
            self.assertFalse((p / "pair").exists())
            self.assertFalse((p / "bad").exists())


if __name__ == "__main__":
    unittest.main()

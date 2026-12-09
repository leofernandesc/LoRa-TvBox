import unittest
from tvbox_daemon.bench_serial import run_smoke, exchange
from tvbox_daemon.cobs_bridge import (
    MSG_PING, MSG_PONG, MSG_CACHE_IMPORT, MSG_CACHE_ACK,
    pack_tvb_frame, unpack_tvb_frame, unpack_record,
)

class FakePort:
    def __init__(self):
        self.items = {}
        self.buf = bytearray()
    def write(self, wire):
        kind, seq, body = unpack_tvb_frame(wire)
        if kind == MSG_PING:
            reply = pack_tvb_frame(MSG_PONG, seq)
        elif kind == MSG_CACHE_IMPORT:
            key = unpack_record(body)[:3]
            old = self.items.setdefault(key, body)
            reply = pack_tvb_frame(MSG_CACHE_ACK, seq, bytes([old == body]) + body)
        else:
            raise AssertionError("Unexpected message")
        self.buf.extend(reply)
        return len(wire)
    def read(self, size):
        chunk = bytes(self.buf[:min(size, 7)])
        del self.buf[:len(chunk)]
        return chunk

class BenchSerialTests(unittest.TestCase):
    def test_fragmented_serial_replies(self):
        port = FakePort()
        run_smoke(port)
        self.assertEqual(len(port.items), 1)
    def test_wrong_body_rejected(self):
        with self.assertRaises(RuntimeError):
            exchange(FakePort(), MSG_PING, 1, b"", MSG_PONG, b"wrong")

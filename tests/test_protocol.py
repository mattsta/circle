import random
import unittest

from circle.protocol import (
    ACK_PAYLOAD,
    ACK_REQUIRED,
    MAX_FRAME,
    MAX_PAYLOAD,
    OVERHEAD,
    Frame,
    Kind,
    Receiver,
    ReliableSender,
    ReplayWindow,
    SerialDecoder,
    cobs_decode,
    cobs_encode,
    newer,
    serial_packet,
)


def frame(sequence=0, payload=b"", **changes):
    fields = dict(
        kind=Kind.STATE,
        app=256,
        sender=1,
        session=123,
        sequence=sequence,
        tick_ms=0xFFFFFFFF,
        payload=payload,
    )
    fields.update(changes)
    return Frame(**fields)


class WireTests(unittest.TestCase):
    def test_payload_budget_and_corruption(self):
        self.assertEqual(OVERHEAD, 24)
        packet = frame(payload=bytes(range(MAX_PAYLOAD)))
        encoded = packet.encode()
        self.assertEqual(len(encoded), MAX_FRAME)
        self.assertEqual(Frame.decode(encoded), packet)
        with self.assertRaises(ValueError):
            frame(payload=b"x" * (MAX_PAYLOAD + 1)).encode()
        for index in range(len(encoded)):
            corrupt = bytearray(encoded)
            corrupt[index] ^= 1
            with self.assertRaises(ValueError):
                Frame.decode(bytes(corrupt))

    def test_unknown_versions_flags_and_truncation_fail_closed(self):
        with self.assertRaises(ValueError):
            frame(flags=2).encode()
        with self.assertRaises(ValueError):
            frame(kind=Kind.ACK, flags=ACK_REQUIRED).encode()
        with self.assertRaises(ValueError):
            frame(sequence=65536).encode()
        encoded = frame().encode()
        for length in range(len(encoded)):
            with self.assertRaises(ValueError):
                Frame.decode(encoded[:length])

    def test_stream_resync_and_bounded_noise(self):
        decoder = SerialDecoder()
        decoder.feed(b"x" * 100000)
        self.assertLessEqual(len(decoder.buffer), MAX_FRAME + 1)
        packet = frame(payload=b"\0\0\xff\0")
        stream = b"\0" + serial_packet(packet)
        actual = []
        for value in stream:
            actual.extend(decoder.feed(bytes([value])))
        self.assertEqual(actual, [packet])
        self.assertEqual(decoder.errors, 1)

    def test_random_cobs_roundtrips(self):
        rng = random.Random(42)
        for size in range(MAX_FRAME + 1):
            data = rng.randbytes(size)
            encoded = cobs_encode(data)
            self.assertNotIn(0, encoded)
            self.assertEqual(cobs_decode(encoded), data)
        for invalid in (b"", b"\0", b"\x05a"):
            with self.assertRaises(ValueError):
                cobs_decode(invalid)

    def test_reordering_wrap_reboots_and_bounded_sessions(self):
        window = ReplayWindow(capacity=2)
        for number in (65534, 0, 65535, 1):
            self.assertTrue(window.accept(frame(number)))
        self.assertFalse(window.accept(frame(65535)))
        self.assertFalse(window.accept(frame(65400)))
        self.assertTrue(window.accept(frame(0, session=124)))
        self.assertTrue(window.accept(frame(0, sender=2)))
        self.assertEqual(len(window.streams), 2)
        self.assertTrue(newer(0, 65535))
        self.assertFalse(newer(0, 32768))

    def test_app_and_boot_session_isolation(self):
        receiver = Receiver(256)
        receiver.bind_peer(1, 123)
        self.assertTrue(receiver.accept(frame()))
        self.assertFalse(receiver.accept(frame(1, app=257)))
        receiver.bind_peer(1, 124)
        self.assertFalse(receiver.accept(frame(2)))
        self.assertTrue(receiver.accept(frame(0, session=124)))

    def test_retries_are_bounded_and_ack_is_scoped(self):
        sender = ReliableSender(capacity=1, timeout_ms=100, max_attempts=3)
        command = frame(7, kind=Kind.COMMAND, flags=ACK_REQUIRED)
        sender.enqueue(2, command, 0)
        with self.assertRaises(ValueError):
            sender.enqueue(2, frame(8, flags=ACK_REQUIRED), 0)
        retries, failures = sender.poll(100)
        self.assertEqual(retries[0].frame, command)
        self.assertFalse(failures)
        self.assertFalse(
            sender.acknowledge(frame(kind=Kind.ACK, sender=3, payload=ACK_PAYLOAD.pack(123, 7)))
        )
        self.assertTrue(
            sender.acknowledge(frame(kind=Kind.ACK, sender=2, payload=ACK_PAYLOAD.pack(123, 7)))
        )
        self.assertFalse(sender.poll(1000)[0])
        sender.enqueue(2, command, 2000)
        sender.poll(2100)
        sender.poll(2200)
        retries, failures = sender.poll(2300)
        self.assertFalse(retries)
        self.assertEqual(failures[0].frame, command)
        self.assertFalse(sender.pending)

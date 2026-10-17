import unittest
from unittest.mock import MagicMock, patch

from circle.protocol import Frame, Kind
from circle.transports import MemoryLink, UdpTransport


class TransportTests(unittest.TestCase):
    def test_memory_link_reports_backpressure_and_preserves_packets(self):
        link = MemoryLink(capacity=1)
        frame = Frame(Kind.STATE, 256, 1, 123, 0, 0, b"state")
        self.assertTrue(link.send(frame))
        self.assertFalse(link.send(frame))
        self.assertEqual(link.receive(), [frame])
        self.assertTrue(link.send(frame))

    def test_udp_preserves_datagram_boundary_and_rejects_junk(self):
        frame = Frame(Kind.STATE, 256, 1, 123, 0, 0, b"state")
        sock = MagicMock()
        sock.recvfrom.side_effect = [
            (b"x" * 251, ("127.0.0.1", 1)),
            (b"junk", ("127.0.0.1", 1)),
            (frame.encode(), ("127.0.0.1", 2)),
            BlockingIOError(),
        ]
        sock.sendto.side_effect = BlockingIOError()
        with patch("circle.transports.socket.socket", return_value=sock):
            with UdpTransport() as transport:
                self.assertFalse(transport.send(("127.0.0.1", 2), frame))
                self.assertEqual(transport.receive(), [(("127.0.0.1", 2), frame)])
                self.assertEqual(transport.errors, 2)
            sock.close.assert_called_once()

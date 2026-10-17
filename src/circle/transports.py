"""Bounded host adapters carrying the same Circle Wire frames."""

import socket
from collections import deque
from contextlib import AbstractContextManager

from circle.protocol import MAX_FRAME, Frame, SerialDecoder, serial_packet


class MemoryLink:
    """Deterministic bounded datagram adapter for tests and simulations."""

    def __init__(self, capacity: int = 32):
        if capacity < 1:
            raise ValueError("Queue capacity must be positive")
        self.capacity = capacity
        self.queue: deque[bytes] = deque()

    def send(self, frame: Frame) -> bool:
        if len(self.queue) >= self.capacity:
            return False
        self.queue.append(frame.encode())
        return True

    def receive(self, limit: int = 32) -> list[Frame]:
        if limit < 1:
            raise ValueError("Receive budget must be positive")
        return [Frame.decode(self.queue.popleft()) for _ in range(min(limit, len(self.queue)))]


class UdpTransport(AbstractContextManager):
    """One wire frame per UDP datagram; pairing and authentication are separate."""

    def __init__(self, bind: tuple[str, int] = ("127.0.0.1", 0)):
        self.socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        try:
            self.socket.bind(bind)
            self.socket.setblocking(False)
        except BaseException:
            self.socket.close()
            raise
        self.errors = 0

    def send(self, peer: tuple[str, int], frame: Frame) -> bool:
        data = frame.encode()
        try:
            return self.socket.sendto(data, peer) == len(data)
        except BlockingIOError:
            return False

    def receive(self, limit: int = 32) -> list[tuple[tuple[str, int], Frame]]:
        if limit < 1:
            raise ValueError("Receive budget must be positive")
        output = []
        for _ in range(limit):
            try:
                data, peer = self.socket.recvfrom(MAX_FRAME + 1)
            except BlockingIOError:
                break
            try:
                output.append((peer, Frame.decode(data)))
            except ValueError:
                self.errors += 1
        return output

    def __exit__(self, *args):
        self.socket.close()


class SerialTransport(AbstractContextManager):
    """Binary protocol adapter, separate from the human-readable demo monitor.

    The caller owns the per-device operation lock and passes a serial-resolved port.
    Only use against firmware configured for Circle Wire, never the factory demo.
    """

    def __init__(self, port: str):
        import serial

        self.decoder = SerialDecoder()
        self.stream = serial.Serial(
            port=None, baudrate=115200, timeout=0, write_timeout=0.1, exclusive=True
        )
        self.stream.dtr = self.stream.rts = False
        self.stream.port = port
        self.stream.open()

    def send(self, frame: Frame) -> bool:
        import serial

        data = serial_packet(frame)
        try:
            if self.stream.write(data) == len(data):
                return True
        except serial.SerialTimeoutException:
            pass
        # A partial packet must terminate before another complete frame is sent.
        try:
            self.stream.write(b"\0")
        except serial.SerialTimeoutException:
            pass
        return False

    def receive(self) -> list[Frame]:
        return self.decoder.feed(self.stream.read(min(1024, self.stream.in_waiting)))

    def __exit__(self, *args):
        self.stream.close()

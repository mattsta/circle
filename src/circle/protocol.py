"""Circle Wire v1: bounded datagrams, explicit schemas, and serial framing.

Frames fit the ESP-NOW v1 250-byte application-data limit. CRC detects corruption;
it is not authentication. All integers use little-endian encoding.
"""

import binascii
import struct
from collections import OrderedDict
from dataclasses import dataclass
from enum import IntEnum

VERSION = 1
MAX_FRAME = 250
HEADER = struct.Struct("<2sBBBBHHIHIH")
OVERHEAD = HEADER.size + 2
MAX_PAYLOAD = MAX_FRAME - OVERHEAD
ACK_REQUIRED = 1


class Kind(IntEnum):
    HELLO = 1
    INPUT = 2
    STATE = 3
    COMMAND = 4
    ACK = 5
    CLOCK = 6
    HEARTBEAT = 7
    ERROR = 8


@dataclass(frozen=True)
class Frame:
    kind: Kind
    app: int
    sender: int
    session: int
    sequence: int
    tick_ms: int
    payload: bytes = b""
    flags: int = 0

    def encode(self) -> bytes:
        if len(self.payload) > MAX_PAYLOAD:
            raise ValueError(f"Payload exceeds {MAX_PAYLOAD} bytes; use a bulk transport.")
        if self.flags & ~ACK_REQUIRED:
            raise ValueError("Unknown protocol flags")
        if self.kind == Kind.ACK and self.flags:
            raise ValueError("ACK frames cannot request an ACK")
        try:
            header = HEADER.pack(
                b"CR",
                VERSION,
                Kind(self.kind),
                self.flags,
                0,
                self.app,
                self.sender,
                self.session,
                self.sequence,
                self.tick_ms,
                len(self.payload),
            )
        except (struct.error, TypeError) as exc:
            raise ValueError(f"Invalid frame fields: {exc}") from exc
        body = header + self.payload
        return body + struct.pack("<H", binascii.crc_hqx(body, 0xFFFF))

    @classmethod
    def decode(cls, data: bytes) -> "Frame":
        if not OVERHEAD <= len(data) <= MAX_FRAME:
            raise ValueError("Invalid frame length")
        magic, version, kind, flags, reserved, app, sender, session, seq, tick, length = (
            HEADER.unpack_from(data)
        )
        if magic != b"CR" or version != VERSION or reserved != 0:
            raise ValueError("Unsupported frame header")
        if length != len(data) - OVERHEAD:
            raise ValueError("Payload length mismatch")
        if binascii.crc_hqx(data[:-2], 0xFFFF) != struct.unpack_from("<H", data, len(data) - 2)[0]:
            raise ValueError("CRC mismatch")
        frame = cls(Kind(kind), app, sender, session, seq, tick, data[HEADER.size : -2], flags)
        frame.encode()  # Check enum and flag invariants on received frames too.
        return frame


def newer(sequence: int, previous: int) -> bool:
    """RFC-1982-style half-range comparison for a wrapping 16-bit counter."""
    return 0 < (sequence - previous) % 65536 < 32768


class ReplayWindow:
    """Accept out-of-order events within a 64-packet window, bounded to 32 streams.

    This is duplicate suppression, not cryptographic replay protection. Application
    commands still need idempotency and application ACKs after successful handling.
    """

    def __init__(self, capacity: int = 32):
        if capacity < 1:
            raise ValueError("Stream capacity must be positive")
        self.capacity = capacity
        self.streams: OrderedDict[tuple[int, int, int], tuple[int, int]] = OrderedDict()

    def accept(self, frame: Frame) -> bool:
        key = (frame.app, frame.sender, frame.session)
        previous = self.streams.pop(key, None)
        if previous is None:
            state, accepted = (frame.sequence, 1), True
        else:
            latest, mask = previous
            if newer(frame.sequence, latest):
                delta = (frame.sequence - latest) % 65536
                state = (frame.sequence, ((mask << delta) | 1) & ((1 << 64) - 1))
                accepted = True
            else:
                age = (latest - frame.sequence) % 65536
                accepted = age < 64 and not (mask & (1 << age))
                state = (latest, mask | (1 << age)) if accepted else previous
        self.streams[key] = state
        while len(self.streams) > self.capacity:
            self.streams.popitem(last=False)
        return accepted


class Receiver:
    """An app-scoped receiver with explicitly established peer boot sessions.

    The transport/pairing layer establishes identity before bind_peer is called.
    This helper does not authenticate a HELLO or authorize a business command.
    """

    def __init__(self, app: int, capacity: int = 32):
        self.app = app
        self.window = ReplayWindow(capacity)
        self.sessions: dict[int, int] = {}

    def bind_peer(self, sender: int, session: int) -> None:
        if not 0 <= sender <= 65535 or not 0 <= session <= 0xFFFFFFFF:
            raise ValueError("Invalid peer identity")
        if sender not in self.sessions and len(self.sessions) >= self.window.capacity:
            raise ValueError("Peer capacity reached")
        self.sessions[sender] = session

    def accept(self, frame: Frame) -> bool:
        if frame.app != self.app or self.sessions.get(frame.sender) != frame.session:
            return False
        return self.window.accept(frame)


def cobs_encode(data: bytes) -> bytes:
    """COBS encoding without the trailing zero delimiter."""
    output = bytearray([0])
    code_index, code = 0, 1
    for value in data:
        if value == 0:
            output[code_index] = code
            code_index, code = len(output), 1
            output.append(0)
        else:
            output.append(value)
            code += 1
            if code == 255:
                output[code_index] = code
                code_index, code = len(output), 1
                output.append(0)
    output[code_index] = code
    return bytes(output)


def cobs_decode(data: bytes) -> bytes:
    if not data or 0 in data:
        raise ValueError("Malformed COBS packet")
    output, index = bytearray(), 0
    while index < len(data):
        code = data[index]
        index += 1
        end = index + code - 1
        if end > len(data):
            raise ValueError("Truncated COBS packet")
        output.extend(data[index:end])
        index = end
        if code != 255 and index < len(data):
            output.append(0)
    return bytes(output)


class SerialDecoder:
    """Incremental bounded-memory stream decoder; resync on the next zero."""

    def __init__(self):
        self.buffer = bytearray()
        self.discarding = False
        self.errors = 0

    def feed(self, data: bytes) -> list[Frame]:
        frames = []
        for value in data:
            if value == 0:
                if self.buffer and not self.discarding:
                    try:
                        frames.append(Frame.decode(cobs_decode(bytes(self.buffer))))
                    except ValueError:
                        self.errors += 1
                self.buffer.clear()
                self.discarding = False
            elif not self.discarding:
                if len(self.buffer) >= MAX_FRAME + 1:
                    self.buffer.clear()
                    self.discarding = True
                    self.errors += 1
                else:
                    self.buffer.append(value)
        return frames


def serial_packet(frame: Frame) -> bytes:
    return cobs_encode(frame.encode()) + b"\0"


ACK_PAYLOAD = struct.Struct("<IH")


@dataclass
class Pending:
    peer: int
    frame: Frame
    deadline_ms: int
    attempts: int = 1


class ReliableSender:
    """Bounded application-level retries. Caller sends frames and handles failures.

    Enqueue counts the initial send. Retries reuse the exact same session/sequence;
    receivers must ACK only successfully handled commands, including handled duplicates.
    """

    def __init__(self, capacity: int = 8, timeout_ms: int = 100, max_attempts: int = 3):
        if not 1 <= capacity <= 64 or timeout_ms <= 0 or max_attempts < 1:
            raise ValueError("Invalid retry policy")
        self.capacity, self.timeout_ms, self.max_attempts = capacity, timeout_ms, max_attempts
        self.pending: dict[tuple[int, int, int, int], Pending] = {}

    def enqueue(self, peer: int, frame: Frame, now_ms: int) -> None:
        frame.encode()
        key = (peer, frame.app, frame.session, frame.sequence)
        if not frame.flags & ACK_REQUIRED or frame.kind == Kind.ACK:
            raise ValueError("Reliable frames must request an application ACK")
        if key in self.pending or len(self.pending) >= self.capacity:
            raise ValueError("Duplicate pending command or full retry queue")
        self.pending[key] = Pending(peer, frame, now_ms + self.timeout_ms)

    def acknowledge(self, frame: Frame) -> bool:
        if frame.kind != Kind.ACK or len(frame.payload) != ACK_PAYLOAD.size:
            return False
        session, sequence = ACK_PAYLOAD.unpack(frame.payload)
        return self.pending.pop((frame.sender, frame.app, session, sequence), None) is not None

    def poll(self, now_ms: int) -> tuple[list[Pending], list[Pending]]:
        retries, failures = [], []
        for key, pending in list(self.pending.items()):
            if now_ms < pending.deadline_ms:
                continue
            if pending.attempts >= self.max_attempts:
                failures.append(self.pending.pop(key))
            else:
                pending.attempts += 1
                pending.deadline_ms = now_ms + self.timeout_ms
                retries.append(pending)
        return retries, failures

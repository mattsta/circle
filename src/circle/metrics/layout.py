"""Typed dashboard composition, independent of observations and display resolution."""

import struct
from dataclasses import dataclass

from circle.metrics.model import text

PAGE = struct.Struct("<BIBBBB3B10s")
KINDS = {"system": 1, "network": 2}


@dataclass(frozen=True)
class Page:
    title: str
    kind: str
    slots: tuple[int, ...]

    def __post_init__(self):
        if not text(self.title, 10) or not isinstance(self.kind, str) or self.kind not in KINDS:
            raise ValueError("Dashboard title must fit 10 characters; kind is system or network")
        if (
            len(self.slots) not in (2, 3)
            or any(type(s) is not int or not 0 <= s < 8 for s in self.slots)
            or len(set(self.slots)) != len(self.slots)
        ):
            raise ValueError(
                "Dashboard needs distinct valid CPU/memory[/disk] or RX/TX[/Wi-Fi RSSI] slots"
            )

    def packet(self, epoch: int, index: int, total: int) -> bytes:
        return PAGE.pack(
            1,
            epoch,
            index,
            total,
            KINDS[self.kind],
            len(self.slots),
            *self.slots,
            *([0] * (3 - len(self.slots))),
            self.title.encode().ljust(10, b"\0"),
        )


@dataclass(frozen=True)
class BoardLayout:
    metrics: tuple[str, ...]
    pages: tuple[Page, ...] = ()
    initial_page: int | None = None


def parse_layout(data: dict) -> dict[str, BoardLayout]:
    if not isinstance(data, dict):
        raise ValueError("Layout must map inventory IDs to metric lists or dashboard definitions")
    result = {}
    for board, body in data.items():
        if isinstance(body, list):
            body = {"metrics": body}
        if not isinstance(body, dict) or set(body) - {"metrics", "pages", "initial_page"}:
            raise ValueError("Unknown board layout fields")
        ids = body.get("metrics")
        if (
            not isinstance(ids, list)
            or not 1 <= len(ids) <= 8
            or any(not isinstance(i, str) for i in ids)
            or len(set(ids)) != len(ids)
        ):
            raise ValueError("Each board binds 1–8 distinct metric IDs")
        pages = body.get("pages", [])
        if not isinstance(pages, list) or len(pages) > 4:
            raise ValueError("At most four dashboard pages per board")
        parsed = []
        for page in pages:
            if (
                not isinstance(page, dict)
                or set(page) != {"title", "kind", "slots"}
                or not isinstance(page["slots"], list)
            ):
                raise ValueError("Pages specify title, kind and slots")
            item = Page(page["title"], page["kind"], tuple(page["slots"]))
            if max(item.slots) >= len(ids):
                raise ValueError("Dashboard refers to an unbound metric slot")
            parsed.append(item)
        initial = body.get("initial_page")
        if initial is not None and (type(initial) is not int or not 0 <= initial < len(parsed)):
            raise ValueError("Initial page is outside the dashboard")
        result[board] = BoardLayout(tuple(ids), tuple(parsed), initial)
    return result

"""Small synchronous SDK for producers; credentials stay in the local host process."""

import json
from dataclasses import asdict
from urllib.parse import urlsplit
from urllib.request import ProxyHandler, Request, build_opener

from circle.metrics.model import MetricSpec, now_ms


class Client:
    def __init__(self, token: str, url: str = "http://127.0.0.1:8844"):
        parsed = urlsplit(url)
        if (
            parsed.scheme != "http"
            or parsed.hostname not in ("127.0.0.1", "localhost")
            or parsed.username
            or parsed.password
            or parsed.query
            or parsed.fragment
            or parsed.path not in ("", "/")
        ):
            raise ValueError("The metrics SDK supports loopback HTTP endpoints only")
        self.token, self.url = token, url.rstrip("/")
        self.opener = build_opener(ProxyHandler({}))

    def request(self, path: str, body=None):
        wire = None if body is None else json.dumps(body, allow_nan=False).encode()
        request = Request(
            self.url + path,
            wire,
            headers={"Authorization": "Bearer " + self.token, "Content-Type": "application/json"},
        )
        with self.opener.open(request, timeout=3) as response:
            return json.load(response)

    def define(self, spec: MetricSpec):
        return self.request("/v1/metrics", asdict(spec))

    def push(
        self,
        metric: str,
        value: str | int | None,
        *,
        timestamp_ms: int | None = None,
        quality: str = "ok",
    ):
        return self.request(
            "/v1/samples",
            {
                "samples": [
                    {
                        "id": metric,
                        "value": value,
                        "timestamp_ms": now_ms() if timestamp_ms is None else timestamp_ms,
                        "quality": quality,
                    }
                ]
            },
        )

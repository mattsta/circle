"""Bounded, authenticated loopback JSON API; serial is owned by the main service loop."""

import hmac
import json
import socket
import sqlite3
from http.server import BaseHTTPRequestHandler, HTTPServer
from urllib.parse import parse_qs, urlsplit

from circle.metrics.model import MetricSpec


def server(store, token: str, port: int = 8844, devices=lambda: {}) -> HTTPServer:
    class Handler(BaseHTTPRequestHandler):
        def setup(self):
            super().setup()
            self.connection.settimeout(1)

        def log_message(self, *_):
            pass

        def reply(self, code, payload):
            wire = json.dumps(payload, allow_nan=False).encode()
            self.send_response(code)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(wire)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.end_headers()
            self.wfile.write(wire)

        def authorized(self):
            host = self.headers.get("Host", "")
            valid_hosts = {
                f"127.0.0.1:{self.server.server_port}",
                f"localhost:{self.server.server_port}",
            }
            if host not in valid_hosts or self.headers.get("Origin"):
                self.reply(403, {"error": "Loopback service clients only"})
                return False
            if not hmac.compare_digest(self.headers.get("Authorization", ""), "Bearer " + token):
                self.reply(401, {"error": "Bearer token required"})
                return False
            return True

        def do_GET(self):
            if not self.authorized():
                return
            route = urlsplit(self.path)
            query = parse_qs(route.query)
            try:
                if route.path == "/v1/health":
                    payload = {"status": "ok", "metrics": len(store.specs())}
                elif route.path == "/v1/metrics":
                    payload = {"metrics": [store.latest(s.id) for s in store.specs()]}
                elif route.path == "/v1/devices":
                    payload = devices()
                elif route.path == "/v1/series":
                    payload = store.envelope(
                        query["id"][0], int(query.get("window_ms", [60000])[0])
                    )
                else:
                    self.reply(404, {"error": "Unknown route"})
                    return
                self.reply(200, payload)
            except (ValueError, KeyError, TypeError) as error:
                self.reply(400, {"error": str(error)})

        def do_POST(self):
            if not self.authorized():
                return
            try:
                length = int(self.headers.get("Content-Length", "0"))
                if (
                    not 0 < length <= 32768
                    or self.headers.get_content_type() != "application/json"
                    or self.headers.get("Transfer-Encoding")
                ):
                    raise ValueError("Send 1–32768 bytes of JSON with Content-Length")
                raw = self.rfile.read(length)
                if len(raw) != length:
                    raise ValueError("Incomplete request body")
                payload = json.loads(raw)
                if self.path == "/v1/metrics":
                    store.define(MetricSpec(**payload))
                    result = {"status": "defined"}
                elif self.path == "/v1/samples":
                    if not isinstance(payload, dict) or set(payload) != {"samples"}:
                        raise ValueError("Expected samples batch")
                    result = store.push(payload["samples"])
                elif self.path == "/v1/shutdown" and payload == {}:
                    self.server.stop_requested = True
                    result = {"status": "stopping"}
                else:
                    self.reply(404, {"error": "Unknown route"})
                    return
                self.reply(200, result)
            except (ValueError, KeyError, TypeError, socket.timeout) as error:
                self.reply(400, {"error": str(error)})
            except sqlite3.Error:
                self.reply(
                    507,
                    {"error": "Observation store unavailable or at capacity; batch not accepted"},
                )

    result = HTTPServer(("127.0.0.1", port), Handler)
    result.timeout = 0.03
    result.stop_requested = False
    return result

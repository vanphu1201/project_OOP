"""Local Web Presentation Server for Logistics-FCL (C++17).

Zero external dependencies (Python 3 stdlib only).
Drives the real compiled `web/build/logistics_fcl.exe` process via stdin/stdout pipes
and reads persisted state from `data/demo/` (or `data/runtime/`).
"""

from __future__ import annotations

import json
import os
import queue
import re
import shutil
import subprocess
import threading
import time
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[1]
WEB_DIR = Path(__file__).resolve().parent
EXE_PATH = WEB_DIR / "build" / ("logistics_fcl.exe" if os.name == "nt" else "logistics_fcl")
SEED_DIR = ROOT / "data" / "seed"
DEMO_DIR = ROOT / "data" / "demo"
RUNTIME_DIR = ROOT / "data" / "runtime"

MAIN_PROMPT_MARKER = "0. Luu du lieu & Thoat\nChon: "
MAIN_PROMPT_MARKER_CRLF = "0. Luu du lieu & Thoat\r\nChon: "

CODEC_FILES = [
    "customers.txt",
    "bookings.txt",
    "shipments.txt",
    "customer_operations.txt",
    "containers.txt",
    "shipping_lines.txt",
    "shipping_routes.txt",
    "tariffs.txt",
    "debit_notes.txt",
]


def split_escaped(text: str, sep: str) -> list[str]:
    """Split line by separator respecting backslash escapes."""
    out: list[str] = []
    cur: list[str] = []
    i = 0
    n = len(text)
    while i < n:
        ch = text[i]
        if ch == "\\" and i + 1 < n:
            nxt = text[i + 1]
            if nxt == "n":
                cur.append("\n")
            elif nxt == "r":
                cur.append("\r")
            else:
                cur.append(nxt)
            i += 2
        elif ch == sep:
            out.append("".join(cur))
            cur = []
            i += 1
        else:
            cur.append(ch)
            i += 1
    out.append("".join(cur))
    return out


def read_rows(path: Path) -> list[list[str]]:
    if not path.exists():
        return []
    rows: list[list[str]] = []
    for raw in path.read_text(encoding="utf-8", errors="replace").splitlines():
        line = raw.strip("\r\n")
        if not line.strip():
            continue
        rows.append(split_escaped(line, "|"))
    return rows


def load_data_snapshot(data_dir: Path) -> dict[str, Any]:
    customers = [
        {"id": r[0], "name": r[1], "phone": r[2]}
        for r in read_rows(data_dir / "customers.txt")
        if len(r) >= 3
    ]
    shipping_lines = [
        {"id": r[0], "name": r[1], "routes": [x for x in r[2].split(";") if x]}
        for r in read_rows(data_dir / "shipping_lines.txt")
        if len(r) >= 3
    ]
    shipping_routes = [
        {
            "id": r[0],
            "name": r[1],
            "distanceKm": r[2],
            "lines": [x for x in r[3].split(";") if x],
        }
        for r in read_rows(data_dir / "shipping_routes.txt")
        if len(r) >= 4
    ]
    containers = [
        {
            "id": r[0],
            "status": r[1],
            "routeId": r[2] if len(r) > 2 else "",
            "shipmentId": r[3] if len(r) > 3 else "",
        }
        for r in read_rows(data_dir / "containers.txt")
        if len(r) >= 2
    ]
    bookings = []
    for r in read_rows(data_dir / "bookings.txt"):
        if len(r) >= 7:
            items = []
            if len(r) > 7 and r[7]:
                for chunk in split_escaped(r[7], ";"):
                    parts = split_escaped(chunk, ",")
                    if len(parts) >= 2:
                        items.append({"name": parts[0], "amount": parts[1]})
            bookings.append(
                {
                    "id": r[0],
                    "customerId": r[1],
                    "lineId": r[2],
                    "routeId": r[3],
                    "status": r[4],
                    "bookingDate": r[5],
                    "cutOffTime": r[6],
                    "items": items,
                }
            )
    shipments = []
    for r in read_rows(data_dir / "shipments.txt"):
        if len(r) >= 6:
            surcharges = []
            if len(r) > 11 and r[11]:
                for chunk in split_escaped(r[11], ";"):
                    parts = split_escaped(chunk, ",")
                    if len(parts) >= 3:
                        surcharges.append(
                            {
                                "type": parts[0],
                                "amount": parts[1],
                                "recordedAt": parts[2],
                                "desc": parts[3] if len(parts) > 3 else "",
                            }
                        )
            shipments.append(
                {
                    "id": r[0],
                    "lineId": r[1],
                    "routeId": r[2],
                    "containerId": r[3],
                    "status": r[4],
                    "createdAt": r[5],
                    "departedAt": r[6] if len(r) > 6 else "",
                    "arrivedAt": r[7] if len(r) > 7 else "",
                    "completedAt": r[8] if len(r) > 8 else "",
                    "cancelledAt": r[9] if len(r) > 9 else "",
                    "cancellationFee": r[10] if len(r) > 10 else "",
                    "surcharges": surcharges,
                }
            )
    customer_operations = [
        {
            "bookingId": r[0],
            "customerId": r[1],
            "status": r[2],
            "issuedDebitNoteId": r[3] if len(r) > 3 else "",
        }
        for r in read_rows(data_dir / "customer_operations.txt")
        if len(r) >= 3
    ]
    tariffs = [
        {
            "lineId": r[0],
            "routeId": r[1],
            "effectiveFrom": r[2],
            "effectiveTo": r[3],
            "freightRatePerKm": r[4],
            "demFreeDays": r[5],
            "detFreeDays": r[6],
            "demTiers": r[7] if len(r) > 7 else "",
            "detTiers": r[8] if len(r) > 8 else "",
            "surcharges": r[9] if len(r) > 9 else "",
            "cancelFees": r[10] if len(r) > 10 else "",
        }
        for r in read_rows(data_dir / "tariffs.txt")
        if len(r) >= 7
    ]
    debit_notes = []
    for r in read_rows(data_dir / "debit_notes.txt"):
        if len(r) >= 4:
            fees = []
            if len(r) > 6 and r[6]:
                for chunk in split_escaped(r[6], ";"):
                    parts = split_escaped(chunk, ",")
                    if len(parts) >= 3:
                        fees.append({"id": parts[0], "label": parts[1], "amount": parts[2]})
            adjs = []
            if len(r) > 7 and r[7]:
                for chunk in split_escaped(r[7], ";"):
                    parts = split_escaped(chunk, ",")
                    if len(parts) >= 6:
                        adjs.append(
                            {
                                "id": parts[0],
                                "debitNoteId": parts[1],
                                "feeId": parts[2],
                                "amount": parts[3],
                                "reason": parts[4],
                                "createdAt": parts[5],
                            }
                        )
            debit_notes.append(
                {
                    "id": r[0],
                    "shipmentId": r[1],
                    "status": r[2],
                    "createdAt": r[3],
                    "issuedAt": r[4] if len(r) > 4 else "",
                    "sourceDraftId": r[5] if len(r) > 5 else "",
                    "fees": fees,
                    "adjustments": adjs,
                }
            )
    audit_logs = []
    for r in read_rows(data_dir / "audit.log"):
        if len(r) >= 8:
            audit_logs.append(
                {
                    "role": r[0],
                    "timestamp": r[1],
                    "operation": r[2],
                    "correlationId": r[3],
                    "actionKind": r[4],
                    "succeeded": r[5] == "1",
                    "reason": r[6],
                    "objects": r[7],
                }
            )
    csv_files = sorted(f"data/demo/{p.name}" for p in DEMO_DIR.glob("*.csv"))
    return {
        "customers": customers,
        "shippingLines": shipping_lines,
        "shippingRoutes": shipping_routes,
        "containers": containers,
        "bookings": bookings,
        "shipments": shipments,
        "customerOperations": customer_operations,
        "tariffs": tariffs,
        "debitNotes": debit_notes,
        "auditLogs": list(reversed(audit_logs)),
        "csvFiles": csv_files,
    }


class FclSession:
    """Thread-safe wrapper around a live `logistics_fcl.exe` subprocess."""

    def __init__(self) -> None:
        self.lock = threading.Lock()
        self.proc: subprocess.Popen[bytes] | None = None
        self.out_q: queue.Queue[str] = queue.Queue()
        self.reader_thread: threading.Thread | None = None
        self.mode = "demo"
        self.data_dir = DEMO_DIR
        self.current_role = "NVDH"
        self.clock_mode = "Demo (SimulatedClock)"
        self.clock_time = "2026-12-20 08:00:00"
        self.last_output = ""

    def _reader(self, pipe) -> None:
        try:
            while True:
                chunk = pipe.read(1)
                if not chunk:
                    break
                self.out_q.put(chunk.decode("utf-8", errors="replace"))
        except Exception:
            pass

    def _drain_until(self, markers: tuple[str, ...], timeout: float = 8.0) -> str:
        buf: list[str] = []
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            remaining = max(0.05, deadline - time.monotonic())
            try:
                ch = self.out_q.get(timeout=min(0.15, remaining))
                buf.append(ch)
                joined = "".join(buf)
                if any(joined.endswith(m) for m in markers):
                    return joined
            except queue.Empty:
                if self.proc is None or self.proc.poll() is not None:
                    break
        return "".join(buf)

    def _parse_banner(self, text: str) -> None:
        m_role = re.search(r"Vai tro hien tai:\s*(.+)", text)
        if m_role:
            val = m_role.group(1).strip()
            self.current_role = "" if val == "(trong)" else val
        m_mode = re.search(r"Che do dong ho\s*:\s*(.+)", text)
        if m_mode:
            self.clock_mode = m_mode.group(1).strip()
        m_time = re.search(r"Thoi gian\s*:\s*(.+)", text)
        if m_time:
            self.clock_time = m_time.group(1).strip()

    def stop(self) -> None:
        if self.proc is not None:
            try:
                if self.proc.poll() is None:
                    self.proc.kill()
                    self.proc.wait(timeout=3)
            except Exception:
                pass
            self.proc = None

    def start(self, mode: str = "demo", reset_seed: bool = False, start_time: str = "") -> str:
        with self.lock:
            self.stop()
            if not EXE_PATH.exists():
                raise FileNotFoundError(f"Chưa tìm thấy {EXE_PATH}. Hãy biên dịch trước.")

            self.mode = "runtime" if mode == "runtime" else "demo"
            self.data_dir = RUNTIME_DIR if self.mode == "runtime" else DEMO_DIR
            self.data_dir.mkdir(parents=True, exist_ok=True)

            if self.mode == "demo":
                if reset_seed:
                    for fname in CODEC_FILES:
                        src = SEED_DIR / fname
                        if src.exists():
                            shutil.copy2(src, DEMO_DIR / fname)
                    audit = DEMO_DIR / "audit.log"
                    if audit.exists():
                        audit.unlink()
                else:
                    for fname in CODEC_FILES:
                        dst = DEMO_DIR / fname
                        src = SEED_DIR / fname
                        if not dst.exists() and src.exists():
                            shutil.copy2(src, dst)

            self.out_q = queue.Queue()
            self.proc = subprocess.Popen(
                [str(EXE_PATH)],
                cwd=str(ROOT),
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                bufsize=0,
            )
            self.reader_thread = threading.Thread(target=self._reader, args=(self.proc.stdout,), daemon=True)
            self.reader_thread.start()

            banner = self._drain_until(("Chon: ",), timeout=5.0)
            if self.mode == "demo":
                self._send_line("2")
                prompt_time = self._drain_until(("): ",), timeout=5.0)
                self._send_line(start_time.strip())
                menu_out = self._drain_until((MAIN_PROMPT_MARKER, MAIN_PROMPT_MARKER_CRLF, "Chon: "), timeout=8.0)
                full = banner + prompt_time + menu_out
            else:
                self._send_line("1")
                menu_out = self._drain_until((MAIN_PROMPT_MARKER, MAIN_PROMPT_MARKER_CRLF, "Chon: "), timeout=8.0)
                full = banner + menu_out

            self._parse_banner(full)
            self.last_output = full
            return full

    def _send_line(self, line: str) -> None:
        assert self.proc is not None and self.proc.stdin is not None
        payload = (line + "\n").encode("utf-8")
        self.proc.stdin.write(payload)
        self.proc.stdin.flush()

    def _drain_idle(self, idle_sec: float = 0.28, max_wait: float = 8.0) -> str:
        """Read all bytes until stdout goes quiet for `idle_sec` (after at least 1 byte arrives)."""
        buf: list[str] = []
        start = time.monotonic()
        last_rx = start
        got_any = False
        while time.monotonic() - start < max_wait:
            try:
                ch = self.out_q.get(timeout=0.08)
                buf.append(ch)
                last_rx = time.monotonic()
                got_any = True
                # Drain any immediately queued bytes without sleeping
                while True:
                    try:
                        buf.append(self.out_q.get_nowait())
                        last_rx = time.monotonic()
                    except queue.Empty:
                        break
            except queue.Empty:
                if got_any and (time.monotonic() - last_rx) >= idle_sec:
                    return "".join(buf)
                if self.proc is None or self.proc.poll() is not None:
                    break
        return "".join(buf)

    def run_lines(self, lines: list[str], auto_persist: bool = True) -> dict[str, Any]:
        with self.lock:
            if self.proc is None or self.proc.poll() is not None:
                return {"ok": False, "output": "Phiên C++17 chưa khởi động hoặc đã thoát.", "state": self.get_state_unlocked()}

            chunks: list[str] = []
            for line in lines:
                self._send_line(str(line))
                out = self._drain_idle(idle_sec=0.22, max_wait=6.0)
                chunks.append(out)
                self._parse_banner(out)

            if auto_persist:
                self._send_line("9")
                persist_out = self._drain_idle(idle_sec=0.22, max_wait=4.0)
                chunks.append(persist_out)
                self._parse_banner(persist_out)

            output = "".join(chunks)
            self.last_output = output
            return {"ok": True, "output": output, "state": self.get_state_unlocked()}

    def get_state_unlocked(self) -> dict[str, Any]:
        running = self.proc is not None and self.proc.poll() is None
        data = load_data_snapshot(self.data_dir)
        return {
            "sessionRunning": running,
            "mode": self.mode,
            "dataDir": str(self.data_dir.relative_to(ROOT)).replace("\\", "/"),
            "currentRole": self.current_role,
            "clockMode": self.clock_mode,
            "clockTime": self.clock_time,
            "lastOutput": self.last_output,
            **data,
        }

    def get_state(self) -> dict[str, Any]:
        with self.lock:
            return self.get_state_unlocked()


SESSION = FclSession()


class Handler(BaseHTTPRequestHandler):
    def log_message(self, fmt: str, *args: Any) -> None:
        pass

    def _send_json(self, payload: dict[str, Any], status: int = HTTPStatus.OK) -> None:
        raw = json.dumps(payload, ensure_ascii=False).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(raw)))
        self.end_headers()
        self.wfile.write(raw)

    def _read_json(self) -> dict[str, Any]:
        length = int(self.headers.get("Content-Length", "0"))
        if length <= 0:
            return {}
        return json.loads(self.rfile.read(length).decode("utf-8"))

    def do_GET(self) -> None:
        if self.path == "/" or self.path.startswith("/index.html"):
            html = (WEB_DIR / "index.html").read_bytes()
            self.send_response(HTTPStatus.OK)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(html)))
            self.end_headers()
            self.wfile.write(html)
            return
        if self.path == "/api/state":
            self._send_json(SESSION.get_state())
            return
        self._send_json({"error": "Not found"}, status=HTTPStatus.NOT_FOUND)

    def do_POST(self) -> None:
        try:
            body = self._read_json()
            if self.path == "/api/session/start":
                mode = str(body.get("mode", "demo"))
                reset_seed = bool(body.get("reset", False))
                start_time = str(body.get("startTime", ""))
                out = SESSION.start(mode=mode, reset_seed=reset_seed, start_time=start_time)
                self._send_json({"ok": True, "output": out, "state": SESSION.get_state()})
                return
            if self.path == "/api/action":
                lines = body.get("lines", [])
                auto_persist = bool(body.get("persist", True))
                if not isinstance(lines, list):
                    self._send_json({"ok": False, "error": "lines must be a list"}, status=400)
                    return
                res = SESSION.run_lines([str(x) for x in lines], auto_persist=auto_persist)
                self._send_json(res)
                return
            if self.path == "/api/raw":
                raw_text = str(body.get("text", ""))
                lines = raw_text.splitlines()
                auto_persist = bool(body.get("persist", True))
                res = SESSION.run_lines(lines, auto_persist=auto_persist)
                self._send_json(res)
                return
            self._send_json({"error": "Not found"}, status=HTTPStatus.NOT_FOUND)
        except Exception as ex:
            self._send_json({"ok": False, "error": str(ex)}, status=500)


def main() -> None:
    port = int(os.environ.get("PORT", "8080"))
    print(f"Logistics-FCL Web Demo starting at http://127.0.0.1:{port}")
    print(f"Using C++17 binary: {EXE_PATH}")
    try:
        SESSION.start(mode="demo", reset_seed=False)
        print("Auto-started C++17 Demo session (SimulatedClock, data/demo).")
    except Exception as ex:
        print(f"Warning: could not auto-start session: {ex}")
    server = ThreadingHTTPServer(("127.0.0.1", port), Handler)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nShutting down...")
    finally:
        SESSION.stop()
        server.server_close()


if __name__ == "__main__":
    main()

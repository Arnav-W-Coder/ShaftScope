"""Local condition monitor. Only the acquisition process can select a device."""
import argparse
import contextlib
import json
import math
import signal
import sqlite3
import statistics
import subprocess
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit

ROOT = Path(__file__).resolve().parent
METRICS = ("Overall", "Shaft", "Second harmonic")


def decode(line, expected):
    numbers = list(map(float, line.split(",")))
    if (len(numbers) != 205 or numbers[0] != expected
            or any(not math.isfinite(v) or v < 0 for v in numbers)):
        raise ValueError("Invalid or discontinuous spectrum")
    return numbers[1:]


class Detector:
    """Freeze a robust reference, require persistence in both directions."""
    def __init__(self, baseline):
        self.limits = []
        for col in zip(*baseline):
            center = statistics.median(col)
            mad = statistics.median(abs(x-center) for x in col)
            self.limits.append(center + max(.015, .5*center, 6*1.4826*mad))
        if len(self.limits) != 3 or len(baseline) < 5:
            raise ValueError("Need five or more reference windows")
        self.streak = [0]*3
        self.active = set()
        self.clean = [0]*3

    def update(self, values):
        for i, limit in enumerate(self.limits):
            above = values[i] > limit
            self.streak[i] = self.streak[i]+1 if above else 0
            self.clean[i] = self.clean[i]+1 if values[i] < .9*limit else 0
            if self.streak[i] >= 3:
                self.active.add(i)
            if self.clean[i] >= 3:
                self.active.discard(i)
        if self.active:
            return "Alert", ", ".join(METRICS[i] for i in sorted(self.active))
        return ("Watch", "") if any(self.streak) else ("Stable", "")


def initialize(db):
    db.executescript("""
    PRAGMA journal_mode=WAL;
    CREATE TABLE IF NOT EXISTS runs(
      id INTEGER PRIMARY KEY, started REAL, source TEXT, rpm REAL, limits TEXT);
    CREATE TABLE IF NOT EXISTS frames(
      run INTEGER, n INTEGER, stamp REAL, rms REAL, shaft REAL, harmonic REAL,
      peak REAL, state TEXT, reason TEXT, PRIMARY KEY(run,n));
    CREATE INDEX IF NOT EXISTS retention ON frames(stamp);
    """)


def consume(db, source, rpm, lines, shared):
    with db:
        run = db.execute("INSERT INTO runs(started,source,rpm) VALUES(?,?,?)",
                         (time.time(), source, rpm)).lastrowid
    baseline = []
    detector = None
    for i, line in enumerate(lines):
        n = 2048+i*1024
        values = decode(line, n)
        if detector is None:
            baseline.append(values[:3])
            state, reason = "Learning", ""
            if len(baseline) == 7:
                detector = Detector(baseline)
        else:
            state, reason = detector.update(values)
        now = time.time()
        with db:
            if i == 6:
                db.execute("UPDATE runs SET limits=? WHERE id=?",
                           (json.dumps(detector.limits), run))
            db.execute("INSERT INTO frames VALUES(?,?,?,?,?,?,?,?,?)",
                       (run, n, now, *values[:4], state, reason))
            if i % 256 == 0:
                db.execute("DELETE FROM frames WHERE stamp<?", (now-30*86400,))
                db.execute("DELETE FROM runs WHERE id!=? AND NOT EXISTS "
                           "(SELECT 1 FROM frames WHERE run=runs.id)", (run,))
        shared["latest"] = (run, n, values[4:])


def snapshot(db, selected, shared):
    db.row_factory = sqlite3.Row
    db.execute("BEGIN")
    runs = [dict(r) for r in db.execute("SELECT * FROM runs ORDER BY id DESC LIMIT 50")]
    selected = selected or (runs[0]["id"] if runs else 0)
    rows = [dict(r) for r in db.execute(
        "SELECT * FROM frames WHERE run=? ORDER BY n DESC LIMIT 240", (selected,))]
    run, n, bins = shared.get("latest", (0, 0, []))
    current = rows and selected == run and rows[0]["n"] == n
    return dict(runs=runs, rows=rows[::-1], spectrum=bins if current else [],
                error=shared.get("error"), now=time.time())


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.headers.get("Host") != self.server.host:
            return self.send_error(403)
        url = urlsplit(self.path)
        if url.path == "/api":
            if url.query and (not url.query.isdecimal() or len(url.query)>18):
                return self.send_error(400)
            with contextlib.closing(sqlite3.connect(self.server.path)) as db:
                body = json.dumps(snapshot(db, int(url.query or 0), self.server.shared)).encode()
            mime = "application/json"
        elif url.path == "/":
            body = (ROOT/"dashboard.html").read_bytes()
            mime = "text/html"
        else:
            return self.send_error(404)
        self.send_response(200)
        self.send_header("Content-Type", mime+"; charset=utf-8")
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--device", default="demo")
    parser.add_argument("--rpm", type=float, default=1800)
    parser.add_argument("--db", default="shaftscope.sqlite")
    parser.add_argument("--port", type=int, default=8766)
    parser.add_argument("--healthy-start", action="store_true")
    args = parser.parse_args()
    if not 300 <= args.rpm <= 11000:
        parser.error("Use 300–11000 RPM")
    if args.device != "demo" and not (args.device.startswith("/dev/spidev") and args.healthy_start):
        parser.error("Use /dev/spidev… and --healthy-start only at a known healthy operating point")
    server = ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
    server.host = f"127.0.0.1:{server.server_port}"
    server.shared = {}
    server.path = args.db
    with contextlib.closing(sqlite3.connect(args.db)) as db:
        initialize(db)
    proc = subprocess.Popen([ROOT/"shaftscope", "stream", args.device, str(args.rpm)],
                            stdout=subprocess.PIPE, text=True)

    def worker():
        try:
            with contextlib.closing(sqlite3.connect(args.db)) as db:
                consume(db, args.device, args.rpm, proc.stdout, server.shared)
            server.shared["error"] = "Acquisition stopped. Check the terminal."
        except Exception as exc:
            server.shared["error"] = str(exc)
            proc.terminate()

    thread = threading.Thread(target=worker)
    thread.start()
    signal.signal(signal.SIGTERM, signal.default_int_handler)
    print("Open http://"+server.host, flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
        proc.terminate()
        try:
            proc.wait(timeout=4)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()
        thread.join()


if __name__ == "__main__":
    main()

"""Session-persistent `puya serve` backend client.

The puya backend is a Python process whose interpreter+import startup
(several seconds; networkx/structlog/ir.optimize imports dominate) dwarfs
the actual per-contract compile work. The harness pays that startup once
per contract on a backend-cache miss. puya ships a service mode
(`puya serve`): a pygls JsonRPCServer speaking JSON-RPC 2.0 with LSP
Content-Length framing over stdio, whose `compile` method runs the same
`awst_to_teal` + artifact writing as the CLI. This module keeps ONE such
server alive per test process and routes backend compiles through it, so
the startup tax is paid once per session instead of once per miss.

Trust model: a COMPLETED compile is authoritative either way. Success
(no error/critical logs, artifacts verified) is used as-is; a completed
compile that reports error/critical diagnostics is returned as a
`ServeResult("diagnostic")` that the caller turns into the same
CompileError the one-shot subprocess would raise (same exit status, same
diagnostic lines), so expect-compile-error tests pay one backend compile,
not two. Only a TRANSPORT failure — spawn failure, timeout, EOF/garbled
framing, a JSON-RPC error response, a locationless critical (a backend
crash), or a "success" whose artifacts fail verification — falls back to
the classic one-shot subprocess. framework/test_puya_serve_parity.py
checks that serve and one-shot agree on known-bad AWSTs. Artifacts
produced via serve are byte-identical to subprocess output (verified:
.teal/.arc56.json/.bin), so backend-cache entries are interchangeable.

PUYA_SOL_SERVE_DIAGNOSTICS=oneshot is the reference mode: a serve
diagnostic is re-run through the one-shot subprocess, which then decides
(the pre-T7 behaviour). Counters (server starts, compiles, diagnostics,
transport failures by reason, fallbacks) are appended as one JSON line per
process to <CACHE_DIR>/puya_serve.stats.jsonl at exit.

The step the one-shot run performs after the backend and the server does
not (the artifact checks, the record of each `--child-programs-via-box`
child's program, the backend-complete manifest)
is the driver's own: `puya-sol --finish-backend` runs it on the folder
(`finalize_backend_artifacts`).

Set PUYA_SOL_NO_SERVE=1 to disable the server and force the subprocess
path for every compile.

xdist note: each worker is a separate process with its own module state,
hence its own server — no cross-worker coordination needed.
"""

from __future__ import annotations

import atexit
import json
import os
import signal
import subprocess
import sys
import threading
import time
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from concurrent.futures import TimeoutError as FuturesTimeout
from dataclasses import dataclass
from pathlib import Path

from .paths import CACHE_DIR, COMPILER, PUYA

_DISABLED = os.environ.get("PUYA_SOL_NO_SERVE") == "1"
# "oneshot": a serve diagnostic is re-run through the one-shot subprocess (reference mode).
_ONESHOT_DIAGNOSTICS = os.environ.get("PUYA_SOL_SERVE_DIAGNOSTICS") == "oneshot"
# A server that keeps dying is not restarted forever: the session falls back to one-shot.
_MAX_STARTS = 3

STATS: Counter = Counter()
# Test ids (PYTEST_CURRENT_TEST) whose compile ended in a serve diagnostic / a one-shot fallback.
STAT_TESTS: dict[str, list[str]] = {"diagnostic_tests": [], "fallback_tests": []}


def note_test(kind: str) -> None:
    test = os.environ.get("PYTEST_CURRENT_TEST", "").rsplit(" (", 1)[0]
    if test:
        STAT_TESTS[kind].append(test)


def _dump_stats() -> None:
    if not STATS:
        return
    try:
        CACHE_DIR.mkdir(parents=True, exist_ok=True)
        line = json.dumps({"pid": os.getpid(), "time": time.strftime("%Y-%m-%dT%H:%M:%S"),
                           **dict(sorted(STATS.items())),
                           **{k: v for k, v in STAT_TESTS.items() if v}})
        with open(CACHE_DIR / "puya_serve.stats.jsonl", "a") as stream:
            stream.write(line + "\n")
    except OSError:
        pass


atexit.register(_dump_stats)


@dataclass(frozen=True)
class ServeResult:
    """Outcome of one serve compile.

    status: "ok" (verified artifacts), "diagnostic" (the compile completed
    and reported errors: authoritative), or "unavailable" (transport
    failure; the caller falls back to the one-shot subprocess).
    """
    status: str
    exit_code: int = 0
    text: str = ""
    reason: str = ""

    def __bool__(self) -> bool:
        return self.status == "ok"


class _ServeClient:
    """One `puya serve` child process + LSP-framed JSON-RPC over its stdio."""

    def __init__(self) -> None:
        self._proc: subprocess.Popen | None = None
        self._dead = False  # set when the server cannot be spawned at all
        self._starts = 0
        self._atexit = False
        self._next_id = 0
        self._lock = threading.Lock()
        # Single transport thread so a whole request (write AND read) can be
        # awaited with one deadline; if it passes we kill the server, and the
        # blocked write or read unblocks with EPIPE/EOF.
        self._transport = ThreadPoolExecutor(max_workers=1)

    # ── process lifecycle ────────────────────────────────────────────────
    def _ensure_started(self) -> bool:
        if self._proc is not None and self._proc.poll() is None:
            return True
        if self._dead or self._starts >= _MAX_STARTS:
            return False
        self._starts += 1
        try:
            CACHE_DIR.mkdir(parents=True, exist_ok=True)
            stderr_log = open(CACHE_DIR / "puya_serve.stderr.log", "ab")  # noqa: SIM115
            # Strip PYTHONPATH for the same reason compile.py does for the
            # subprocess path: a user-site puya would shadow puya/.venv.
            env = {k: v for k, v in os.environ.items() if k != "PYTHONPATH"}
            # Own process group, so a kill reaps anything the server started.
            self._proc = subprocess.Popen(
                [str(PUYA), "serve", "--log-level", "warning"],
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE,
                stderr=stderr_log,
                env=env,
                start_new_session=True,
            )
            stderr_log.close()
        except Exception:
            STATS["server_start_failures"] += 1
            self._dead = True
            return False
        STATS["server_starts"] += 1
        if not self._atexit:
            atexit.register(self._shutdown)
            self._atexit = True
        return True

    def _kill(self) -> None:
        """Kill the server's process group and reap it; a later request may restart it."""
        proc, self._proc = self._proc, None
        if proc is None:
            return
        for sig in (signal.SIGTERM, signal.SIGKILL):
            try:
                if os.getpgid(proc.pid) == proc.pid:
                    os.killpg(proc.pid, sig)
                else:
                    proc.send_signal(sig)
            except OSError:
                pass
            try:
                proc.wait(timeout=2)
                break
            except subprocess.TimeoutExpired:
                continue
        # The transport thread may still sit in a read on the dead pipe; it
        # returns with EOF now. A fresh executor serves the next server.
        self._transport.shutdown(wait=False, cancel_futures=True)
        self._transport = ThreadPoolExecutor(max_workers=1)

    def _shutdown(self) -> None:
        if self._proc is None or self._proc.poll() is not None:
            return
        try:
            self._proc.stdin.close()  # pygls exits on stdin EOF
            self._proc.wait(timeout=2)
        except Exception:
            self._kill()

    # ── framing ──────────────────────────────────────────────────────────
    @staticmethod
    def _read_message_matching(proc: subprocess.Popen, want_id: int) -> dict:
        """Blocking-read messages until the response with `want_id` arrives.

        Skips server-initiated notifications (no matching id). Runs on the
        reader thread; raises on EOF/garbage, which the caller maps to
        'server unavailable'.
        """
        stdout = proc.stdout
        while True:
            headers: dict[bytes, bytes] = {}
            while True:
                line = stdout.readline()
                if not line:
                    raise EOFError("puya serve closed stdout")
                line = line.strip()
                if not line:
                    break
                key, _, value = line.partition(b":")
                headers[key.strip().lower()] = value.strip()
            body = stdout.read(int(headers[b"content-length"]))
            msg = json.loads(body)
            if msg.get("id") == want_id:
                return msg

    def _exchange(self, proc: subprocess.Popen, framed: bytes, want_id: int) -> dict:
        """Write one request and read its response (runs on the transport thread)."""
        proc.stdin.write(framed)
        proc.stdin.flush()
        return self._read_message_matching(proc, want_id)

    def request(self, method: str, params: dict, timeout: float) -> dict | None:
        """One JSON-RPC round-trip. Returns the response message, or None if
        the server is/became unavailable (spawn failure, transport error,
        timeout). A JSON-RPC *error response* is returned as-is — that is an
        answer, not a transport failure."""
        with self._lock:
            if not self._ensure_started():
                STATS["unavailable_no_server"] += 1
                return None
            self._next_id += 1
            req_id = self._next_id
            body = json.dumps(
                {"jsonrpc": "2.0", "id": req_id, "method": method, "params": params}
            ).encode()
            framed = f"Content-Length: {len(body)}\r\n\r\n".encode() + body
            proc = self._proc
            try:
                # One deadline for the write and the read: a server that stops
                # reading stdin must not block the caller on a full pipe.
                future = self._transport.submit(self._exchange, proc, framed, req_id)
                return future.result(timeout=timeout)
            except FuturesTimeout:
                STATS["transport_timeouts"] += 1
                self._kill_if(proc)
                return None
            except Exception:
                # BrokenPipe on write, EOF/garbage on read. Kill so the next
                # request starts a clean server (within _MAX_STARTS).
                STATS["transport_errors"] += 1
                self._kill_if(proc)
                return None
            except BaseException:
                # Cancellation (KeyboardInterrupt, a pytest timeout): the
                # exchange is half done, so the server cannot be reused.
                STATS["cancelled"] += 1
                self._kill_if(proc)
                raise

    def _kill_if(self, proc: subprocess.Popen | None) -> None:
        if proc is not None and self._proc is proc:
            self._kill()


_CLIENT: _ServeClient | None = None


def _client() -> _ServeClient:
    global _CLIENT
    if _CLIENT is None:
        _CLIENT = _ServeClient()
    return _CLIENT


# Set when the compiler binary has no --finish-backend (an older build under PUYA_SOL_COMPILER): nothing can finish
# a served folder then, so the rest of the process compiles one-shot instead of running the backend twice.
_NO_FINISH_MODE = False


def finalize_backend_artifacts(out_dir: Path) -> bool:
    """Run the driver's own step after the backend (`puya-sol --finish-backend`) on a folder whose backend outputs
    the server or the backend cache wrote: the artifact checks, the records of box-provisioned children's programs
    and the backend-complete manifest. False when the driver refuses the folder."""
    global _NO_FINISH_MODE
    env = {k: v for k, v in os.environ.items() if k != "PYTHONPATH"}
    try:
        finished = subprocess.run(
            [str(COMPILER), "--finish-backend", "--output-dir", str(out_dir)],
            capture_output=True, env=env, timeout=60)
    except (OSError, subprocess.TimeoutExpired):
        return False
    _NO_FINISH_MODE = finished.returncode == 2 and b"Unknown option: --finish-backend" in finished.stderr
    return finished.returncode == 0


def render_log(log: dict, base_path: str) -> str:
    """One serve log as puya's console renderer prints it (without colours)."""
    level, message = log.get("level", "info"), log.get("message", "")
    location = log.get("location") or {}
    file = location.get("file")
    if not file:
        return f"{level}: {message}"
    prefix = base_path.rstrip(os.path.sep) + os.path.sep
    if file.startswith(prefix):
        file = file[len(prefix):]
    column = location.get("column")
    link = f"{file}:{location.get('line') or 1}" + (f":{column + 1}" if column else "")
    return f"{link} {level}: {message}"


def compile_via_server(out_dir: Path, timeout: float) -> ServeResult:
    """Compile the AWST already sitting in `out_dir` via the persistent server.

    Reads the stage-1 frontend outputs (awst.json/options.json), sends a
    `compile` RPC, and lets the server write the artifacts (it runs the same
    awst_to_teal artifact-writing as the CLI, into the absolute paths in
    options.json's compilation_set — which already point at `out_dir`).

    "ok": verified success (no error/critical logs, artifacts verified).
    "diagnostic": the compile completed and reported error/critical logs;
    `exit_code` is the puya CLI's (2 with a critical, else 1) and `text`
    the rendered logs. "unavailable": anything else; the caller falls back
    to the one-shot subprocess.
    """
    def unavailable(reason: str) -> ServeResult:
        STATS[f"unavailable_{reason}"] += 1
        return ServeResult("unavailable", reason=reason)

    if _DISABLED or _NO_FINISH_MODE:
        return ServeResult("unavailable", reason="disabled")
    awst_path = out_dir / "awst.json"
    options_path = out_dir / "options.json"
    if not awst_path.is_file() or not options_path.is_file():
        return unavailable("no_frontend_output")
    try:
        awst = json.loads(awst_path.read_text())
        options = json.loads(options_path.read_text())
    except (OSError, json.JSONDecodeError):
        return unavailable("no_frontend_output")

    base_path = str(Path.cwd())
    STATS["compile_requests"] += 1
    resp = _client().request(
        "compile",
        {
            "awst": awst,
            "options": options,
            # The subprocess backend inherits the harness cwd; base_path is
            # pushd()'d by the server for the compile, so this keeps any
            # cwd-relative rendering identical between the two paths.
            "base_path": base_path,
            # Warnings too: the CLI path prints them, this one must not hide them.
            "log_level": "warning",
            "source_annotations": {},
        },
        timeout=timeout,
    )
    if resp is None:
        return unavailable("transport")
    if "result" not in resp:
        return unavailable("rpc_error")
    logs = resp["result"].get("logs") or []
    failing = [log for log in logs if log.get("level") in ("error", "critical")]
    if failing:
        # A critical without a source location is a backend crash, not a
        # diagnostic about the program: let the one-shot reference decide.
        if any(log.get("level") == "critical" and not (log.get("location") or {}).get("file")
               for log in failing):
            return unavailable("backend_crash")
        STATS["diagnostics"] += 1
        note_test("diagnostic_tests")
        exit_code = 2 if any(log.get("level") == "critical" for log in failing) else 1
        text = "".join(render_log(log, base_path) + "\n" for log in logs)
        return ServeResult("diagnostic", exit_code=exit_code, text=text)
    for log in logs:
        if log.get("level") == "warning":
            print(f"puya warning: {log.get('message')} ({log.get('location')})", file=sys.stderr)
    if not any(out_dir.glob("*.arc56.json")):
        return unavailable("no_artifacts")  # server claimed success but wrote nothing usable
    if not finalize_backend_artifacts(out_dir):
        return unavailable("unverified_artifacts")
    STATS["compiled"] += 1
    return ServeResult("ok")

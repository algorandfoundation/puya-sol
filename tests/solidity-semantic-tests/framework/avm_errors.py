"""Classify algod/AVM error text: platform limit vs genuine contract revert.

Stdlib only, no package-relative imports: the chainwide lane loads this file
by path under the EVM venv (no algosdk), so it must not pull in `framework`.

algod appends a disassembly window to EVERY logic-eval error, e.g.

    logic eval error: assert failed pc=88. Details: app=1002, pc=88,
    opcodes=intc_0 // 0\\n==\\nassert

so a bare "opcode" match calls every AVM-only revert a platform limit.
Matching runs on the text with each `opcodes=` window removed, and only on
the error kinds below.
"""
from __future__ import annotations

import hashlib
import json
import re

# `opcodes=` up to the next `. Details:` (nested inner-txn errors), newline
# or end. algod escapes the newlines inside the window.
_OPCODES_WINDOW = re.compile(r"opcodes=.*?(?=\.\s*details:|\n|$)", re.IGNORECASE)


# A transaction id (52 base32 characters) or an address (58) is random text: one that happens to spell "BUDGET"
# is not a budget error (seen once: a contract revert in transaction KL22...D5BUDGETLA read as a platform limit).
_IDENTIFIERS = re.compile(r"\b[A-Z2-7]{58}\b|\b[A-Z2-7]{52}\b")


def error_kind_text(reason: str) -> str:
    """Lower-cased error text with algod's disassembly windows, transaction ids and addresses removed."""
    return _OPCODES_WINDOW.sub("opcodes=", _IDENTIFIERS.sub("", str(reason or ""))).lower()


# `Details: app=<id>, pc=<pc>`: the first names the innermost failing program (an inner call's failure wraps the
# caller's).
_FAILING_PROGRAM = re.compile(r"details: app=(\d+), pc=(\d+)", re.IGNORECASE)


def failing_program(reason) -> tuple[int, int] | None:
    """The application whose program failed and the program counter it failed at; None when the text names none."""
    match = _FAILING_PROGRAM.search(str(reason or ""))
    return (int(match.group(1)), int(match.group(2))) if match else None


# The messages of an approval program's asserts, by program counter: its ARC-56 `sourceInfo`, registered by
# application id when the harness deploys it, and by program bytes for every program it compiles (a child that a
# contract creates, a delegate copy).
_CHECKS: dict[int, dict[int, str]] = {}
_PROGRAM_CHECKS: dict[str, dict[int, str]] = {}


def register_checks(app_id: int, checks: dict[int, str]) -> None:
    _CHECKS[app_id] = dict(checks)


def register_program_checks(program: bytes, checks: dict[int, str]) -> None:
    _PROGRAM_CHECKS[hashlib.sha256(program).hexdigest()] = dict(checks)


def arc56_checks(arc56: dict) -> dict[int, str]:
    """The approval program's assert messages by program counter, from an ARC-56 document."""
    entries = ((arc56.get("sourceInfo") or {}).get("approval") or {}).get("sourceInfo") or []
    return {pc: entry["errorMessage"] for entry in entries if entry.get("errorMessage") for pc in entry.get("pc", [])}


def register_artifact_checks(arc56_path) -> None:
    """Register a compiled contract's approval program (`<name>.approval.bin` beside its ARC-56)."""
    from pathlib import Path
    arc56_path = Path(arc56_path)
    program = arc56_path.with_name(arc56_path.name.replace(".arc56.json", ".approval.bin"))
    if program.is_file():
        register_program_checks(program.read_bytes(), arc56_checks(json.loads(arc56_path.read_text())))


def failed_check(reason, program: bytes | None = None) -> str | None:
    """The message of the assert the program failed at (ARC-56 `sourceInfo`): from the failing program's bytes when
    they are known (only a compiled program with exactly those bytes has those program counters), else from the
    application's id; None when neither is known, or the instruction names no message (an opcode trap, such as an
    overflow)."""
    found = failing_program(reason)
    if found is None:
        return None
    checks = _PROGRAM_CHECKS.get(hashlib.sha256(program).hexdigest()) if program is not None else _CHECKS.get(found[0])
    return (checks or {}).get(found[1])


def is_budget_error(reason) -> bool:
    """Opcode budget or inner-txn cap. A bigger pool of app calls raises the
    opcode budget; the inner-transaction cap is 256 per group whatever the pool
    (self-calls run through copies: about 8 inner transactions each).
    """
    m = error_kind_text(reason)
    return ("budget" in m or "dynamic cost" in m
            or "too many inner transactions" in m)


def is_resource_error(reason) -> bool:
    """Reference-array overflow (>8 foreign refs per txn): a pooled group,
    which carries 8 more refs per txn, can fix it."""
    m = error_kind_text(reason)
    return ("invalid box reference" in m or "unavailable box" in m
            or "invalid app reference" in m or "unavailable resource" in m
            or "unavailable account" in m or "unavailable app" in m)


def is_fee_error(reason) -> bool:
    """Inner-txn fee shortfall; the pooled outer fee must cover it."""
    m = error_kind_text(reason)
    return "fee" in m and "too small" in m


# algod's "group fee X too small (needs Y more)" prints amounts as MicroAlgos.String() does: "0.0A", "<n>uA",
# "<n>mA", "<n>.<3 digits>mA", "<n>A" or "<n>.<6 digits>A".
_FEE_SHORTFALL = re.compile(r"needs (\d+)(?:\.(\d+))?(uA|mA|A) more")
_MICROALGOS_PER = {"uA": 1, "mA": 1_000, "A": 1_000_000}


def fee_shortfall(reason) -> int | None:
    """The microAlgos an inner group's fees are short by, or None when the text does not say."""
    match = _FEE_SHORTFALL.search(str(reason or ""))
    if not match:
        return None
    whole, fraction, unit = match.groups()
    scale = _MICROALGOS_PER[unit]
    digits = len(str(scale)) - 1
    return int(whole) * scale + (int(fraction.ljust(digits, "0")[:digits]) if fraction and digits else 0)


def is_platform_limit(reason) -> bool:
    """An AVM limit the EVM does not have: not a miscompile, but it forks state.

    A bare invalid-box error is NOT one (it may be a wrong key derivation);
    only proven discovery/packing exhaustion is.
    """
    m = error_kind_text(reason)
    return ("budget" in m or "dynamic cost" in m
            or "resource discovery exhausted" in m or "box reference capacity" in m
            or "account reference capacity" in m
            or "unavailable resource" in m or "max_group_size" in m
            or ("exceed" in m and "group" in m)
            or "extra_pages" in m or "8kb" in m
            # App-account min balance grows with box count on long replays.
            or "below min" in m or "min balance" in m or "overspend" in m
            # 256 inner txns per group (batch airdrop, multicall).
            or "too many inner transactions" in m
            # One ApplicationArgs entry caps at 4096 bytes.
            or ("applicationargs" in m and "too long" in m)
            # 1024 bytes of logs per app call; an EVM-profile return rides
            # in a log.
            or "logs too large" in m)


# What a failed call failed on. "revert" is a failure of the program itself: the contract's own (`assert`, `err`,
# a rejecting approval program) or an AVM trap on a value (overflow, a range, a division by zero), which compiled
# code relies on. Every other class is a limit or rule of the platform that the EVM does not have; a test that
# expects a revert must not pass on one of those unless it names it. First match wins; each entry lists
# substrings that must all occur in the error text (disassembly windows removed).
_PLATFORM_CLASSES = (
    ("fee", ("fee", "too small")),
    ("balance", ("overspend",)),
    ("balance", ("below min",)),
    ("balance", ("min balance",)),
    ("budget", ("dynamic cost",)),
    ("budget", ("budget",)),
    ("inner-transactions", ("too many inner transactions",)),
    ("call-depth", ("appl depth",)),
    ("logs", ("logs too large",)),
    ("logs", ("too many log calls",)),
    ("self-call", ("attempt to self-call",)),
    ("re-entry", ("attempt to re-enter",)),
    ("missing-application", ("app ", " does not exist")),
    # An application id beyond the ledger's integer range fails inside the node's lookup.
    ("missing-application", ("getcreator()",)),
    ("references", ("invalid box reference",)),
    ("references", ("invalid app reference",)),
    ("references", ("unavailable",)),
    ("asset-rule", ("clawback not allowed",)),
    ("arguments", ("applicationargs", "too long")),
)
PLATFORM_CLASSES = tuple(dict.fromkeys(name for name, _ in _PLATFORM_CLASSES))


def failure_class(reason) -> str:
    """"revert", one of PLATFORM_CLASSES, or "unknown" (not a program failure at all: a client or node error)."""
    m = error_kind_text(reason)
    for name, needles in _PLATFORM_CLASSES:
        if all(needle in m for needle in needles):
            return name
    if "logic eval error" in m or "rejected by approvalprogram" in m:
        return "revert"
    return "unknown"

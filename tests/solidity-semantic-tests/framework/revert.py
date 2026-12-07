"""Revert reason classifiers used in test expectations.

Solidity reverts encode the reason as ABI-encoded calldata:
    keccak("Error(string)")[:4]  ++ abi.encode(string)   → ErrorString
    keccak("Panic(uint256)")[:4] ++ abi.encode(uint256)  → Panic
    (anything else, including empty)                     → RawRevert

`Reverted` is a catch-all for tests that only care that the call
reverted, regardless of reason.

As `expect_revert=` (one, or a tuple accepting any of them), each says what the call must have failed on
(`accepts`): a failed call names the assert it stopped at through the app's ARC-56 `sourceInfo`
(`Result.failed_check`), carries the revert data the contract logged (`Result.revert_data`) and algod's error text.
- `Panic(code)`: that panic's data, a check of its family (PANIC_CHECKS: puya-sol logs no Panic data for most,
  the check's message says which it is), or the AVM trap that implements it (PANIC_TRAPS).
- `ErrorString(message)`: the `Error(string)` data of `message`.
- `RawRevert(data)`: exactly that revert data (a custom error's); `RawRevert(b"")` is a failure of the program
  with no data and no named check (`revert()`, `require(c)`).
- `Check(message)`: the assert with that message: one of puya-sol's own (`not payable`), or a custom error's,
  whose assert carries the error's name.
- `Trap(text)`: an AVM opcode failure whose error text contains `text` (`invalid applicationargs index 0`).
"""
from __future__ import annotations

import re
from dataclasses import dataclass

from .avm_errors import error_kind_text


ERROR_SELECTOR = bytes.fromhex("08c379a0")  # keccak256("Error(string)")[:4]
PANIC_SELECTOR = bytes.fromhex("4e487b71")  # keccak256("Panic(uint256)")[:4]


# The checks puya-sol emits for each panic, and the AVM traps that stand for one.
PANIC_CHECKS = {
    0x01: {"assertion failed"},
    0x11: {"overflow", "underflow", "signed arithmetic overflow", "signed negation overflow", "signed exp overflow",
           "signed division overflow"},
    0x12: {"division by zero (Panic 0x12)", "modulo by zero"},
    0x21: {"enum out of range"},
    0x22: {"invalid bytes storage encoding (Panic 0x22)", "invalid storage byte array encoding"},
    0x31: {"pop from empty array"},
    0x32: {"array index out of bounds", "bytes index out of range"},
    0x41: {"allocation size exceeds uint64", "allocation exceeds modeled EVM memory", "storage array copy too large",
           "allocation exceeds AVM value capacity", "storage bytes push past 2^64 - 1 bytes (Panic 0x41)",
           "storage array push past 2^64 - 1 elements (Panic 0x41)"},
    0x51: {"invalid function pointer"},
}
PANIC_TRAPS = {
    0x11: (r"[-+*] (would result negative|overflowed)", r"\d+\^\d+ overflow", r"math attempted on large byte-array"),
    0x12: (r"[/%] 0\b",),
}
# algod's error kind of a failure of the program itself, as opposed to an opcode that could not run: an assert, an
# `err`, or the program ending with 0.
_PROGRAM_FAILURES = ("assert failed", "err opcode executed", "rejected by approvalprogram")


def _kind(result) -> str:
    """algod's error text without the `Details:` windows."""
    return error_kind_text(result.fail_message).split("details:")[0]


@dataclass(frozen=True)
class Reverted:
    """Marker: call must revert, reason doesn't matter."""
    def matches(self, _data: bytes) -> bool:
        return True

    def accepts(self, _result) -> bool:
        return True


@dataclass(frozen=True)
class ErrorString:
    """Marker: call must revert with Error(string) carrying `message`."""
    message: str

    def matches(self, data: bytes) -> bool:
        return _decode_error_string(data) == self.message

    def accepts(self, result) -> bool:
        return self.matches(result.revert_data)


@dataclass(frozen=True)
class Panic:
    """Marker: call must revert with Panic(uint256) carrying `code`.

    Standard codes:
        0x01 = assert(false)
        0x11 = arithmetic overflow/underflow
        0x12 = divide-by-zero
        0x21 = invalid enum conversion
        0x22 = invalid storage byte array access
        0x31 = pop on empty array
        0x32 = array index out of bounds
        0x41 = out of memory / too much memory allocated
        0x51 = call to zero-initialized fn pointer
    """
    code: int

    def matches(self, data: bytes) -> bool:
        return _decode_panic_code(data) == self.code

    def accepts(self, result) -> bool:
        return (self.matches(result.revert_data) or result.failed_check in PANIC_CHECKS.get(self.code, ())
                or any(re.search(trap, _kind(result)) for trap in PANIC_TRAPS.get(self.code, ())))

    def __str__(self):
        return f"Panic(0x{self.code:02x})"


@dataclass(frozen=True)
class RawRevert:
    """Marker: call must revert with raw bytes equal to `data`."""
    data: bytes

    def matches(self, data: bytes) -> bool:
        return data == self.data

    def accepts(self, result) -> bool:
        if self.data:
            return result.revert_data == self.data
        return (not result.revert_data and result.failed_check in (None, "revert")
                and any(failure in _kind(result) for failure in _PROGRAM_FAILURES))


@dataclass(frozen=True)
class Check:
    """Expectation: the program failed at the assert with this message (ARC-56 `sourceInfo`)."""
    message: str

    def accepts(self, result) -> bool:
        return result.failed_check == self.message


@dataclass(frozen=True)
class Trap:
    """Expectation: an AVM opcode failed, with `text` in algod's error."""
    text: str

    def accepts(self, result) -> bool:
        return self.text.lower() in _kind(result)


def _decode_error_string(data: bytes) -> str | None:
    if len(data) < 4 + 64 or data[:4] != ERROR_SELECTOR:
        return None
    # offset (32) + length (32) + chunks
    length = int.from_bytes(data[4 + 32 : 4 + 64], "big")
    raw = data[4 + 64 : 4 + 64 + length]
    try:
        return raw.decode("utf-8", errors="strict")
    except UnicodeDecodeError:
        return None


def _decode_panic_code(data: bytes) -> int | None:
    if len(data) < 4 + 32 or data[:4] != PANIC_SELECTOR:
        return None
    return int.from_bytes(data[4 : 4 + 32], "big")


def classify_revert(data: bytes) -> Reverted | ErrorString | Panic | RawRevert:
    """Pick the most specific revert classifier for the given bytes."""
    msg = _decode_error_string(data)
    if msg is not None:
        return ErrorString(msg)
    code = _decode_panic_code(data)
    if code is not None:
        return Panic(code)
    return RawRevert(data)


EXPECTATIONS = (Reverted, ErrorString, Panic, RawRevert, Check, Trap)


def expectations(expect_revert) -> tuple | None:
    """The expectations `expect_revert` names, or None when it names none (True, or platform classes)."""
    items = expect_revert if isinstance(expect_revert, tuple) else (expect_revert,)
    found = tuple(item for item in items if isinstance(item, EXPECTATIONS))
    return found or None


def failed_on(result) -> str:
    """What a failed call stopped at, for a message."""
    parts = [f"check {result.failed_check!r}" if result.failed_check else None,
             f"revert data {result.revert_data.hex()}" if result.revert_data else None,
             _kind(result).strip() or None]
    return "; ".join(part for part in parts if part) or "<no message>"

"""Platform-limit vs revert classification on algod-shaped error text.

algod appends `opcodes=<disassembly>` to every logic-eval error, so a plain
contract revert must not read as a platform limit because of that suffix.
"""
import pytest

from framework.avm_errors import (PLATFORM_CLASSES, error_kind_text, failed_check, failing_program, failure_class,
                                  fee_shortfall, is_budget_error, is_fee_error, is_platform_limit, is_resource_error,
                                  register_checks)

POOL = "TransactionPool.Remember: transaction TXID: "
DETAILS = ". Details: app=1002, pc={pc}, opcodes={ops}"


def avm(kind: str, ops: str = r"intc_0 // 0\n==\nassert", pc: int = 88) -> str:
    return POOL + "logic eval error: " + kind + DETAILS.format(pc=pc, ops=ops)


REVERTS = {
    "assert": avm("assert failed pc=88"),
    "err": avm("err opcode executed", ops=r"log\nerr", pc=412),
    "inner assert": ("logic eval error: logic eval error: assert failed pc=12. Details: "
                     r"app=1003, pc=12, opcodes=pushint 1\n!\nassert. Details: app=1002, "
                     "pc=567, opcodes=itxn_submit"),
    # Constants inside the disassembly window are program data, not error kinds.
    "window constant": avm("assert failed pc=40",
                           ops=r'pushbytes 0x627564676574 // "budget"\nassert', pc=40),
    "window over group": avm("assert failed pc=40",
                             ops=r'pushbytes "exceeds group"\nlog\nerr', pc=40),
    "bare invalid box": "logic eval error: invalid Box reference 0x" + "00" * 32,
    "no text": "",
}

LIMITS = {
    "dynamic cost": avm("dynamic cost budget exceeded, executing keccak256: "
                        "local program cost was 700", ops="keccak256", pc=1543),
    "inner dynamic cost": ("logic eval error: logic eval error: dynamic cost budget exceeded, "
                           "executing sha256: local program cost was 700. Details: app=1003, "
                           "pc=9, opcodes=sha256. Details: app=1002, pc=567, opcodes=itxn_submit"),
    "inner txn cap": avm("too many inner transactions 1 with 0 left", ops="itxn_submit"),
    "logs too large": avm("logs too large. 1056 bytes > 1024 bytes limit", ops="log"),
    "min balance": "account ABC balance 100000 below min 128500 (2 assets)",
    "overspend": "TXID: overspend (account ABC, data {_struct:{} Status:Offline ...})",
    "app args": "transaction TXID: ApplicationArgs total length is too long, max len 4096 bytes",
    "group": "group size 17 exceeds maximum 16 (max_group_size)",
    "unavailable resource": avm("unavailable resource 0x00ab"),
    "discovery": ("resource discovery exhausted after 3 attempts with 3 named refs; "
                  "last VM error: invalid Box reference 0x00"),
    "box capacity": "box reference capacity exhausted (8 per txn)",
    "account capacity": "account reference capacity exhausted",
    "extra pages": "tx.ExtraProgramPages exceeds MaxExtraAppProgramPages = 3 (extra_pages)",
}


@pytest.mark.parametrize("name", sorted(REVERTS))
def test_contract_reverts_are_not_platform_limits(name):
    assert not is_platform_limit(REVERTS[name])
    assert not is_budget_error(REVERTS[name])


@pytest.mark.parametrize("name", sorted(LIMITS))
def test_platform_limits(name):
    assert is_platform_limit(LIMITS[name])


@pytest.mark.parametrize("name", ["dynamic cost", "inner dynamic cost", "inner txn cap"])
def test_budget_errors(name):
    assert is_budget_error(LIMITS[name])


def test_opcodes_window_is_removed_but_kind_kept():
    text = error_kind_text(REVERTS["inner assert"])
    assert "assert failed pc=12" in text
    assert "pushint" not in text and "itxn_submit" not in text
    assert text.count("opcodes=") == 2


def test_resource_and_fee_errors():
    assert is_resource_error(REVERTS["bare invalid box"])
    assert not is_resource_error(REVERTS["assert"])
    assert is_fee_error("fee too small: 1000 < 3000")
    assert not is_fee_error(REVERTS["err"])


@pytest.mark.parametrize("amount,microalgos", [
    ("999uA", 999), ("1mA", 1_000), ("1.500mA", 1_500), ("12.005mA", 12_005), ("2A", 2_000_000),
    ("1.000250A", 1_000_250)])
def test_fee_shortfall_reads_every_unit(amount, microalgos):
    """algod prints the shortfall as MicroAlgos.String(): micro-, milli- or whole Algos, with a fraction."""
    message = f"logic eval error: group fee 0.0A too small (needs {amount} more) []transactions.SignedTxnWithAD{{...}}"
    assert fee_shortfall(RuntimeError(avm(message[len("logic eval error: "):]))) == microalgos
    assert fee_shortfall(message) == microalgos


def test_fee_shortfall_absent():
    assert fee_shortfall("fee too small: 1000 < 3000") is None
    assert fee_shortfall(REVERTS["assert"]) is None


def test_accepts_exceptions():
    assert is_budget_error(RuntimeError(LIMITS["dynamic cost"]))
    assert not is_platform_limit(RuntimeError(REVERTS["assert"]))


# What a failed call failed on: the program itself ("revert"), a named platform limit or rule, or nothing a
# program does ("unknown").
CLASSES = {
    "revert": [REVERTS["assert"], REVERTS["err"], REVERTS["inner assert"], REVERTS["window constant"],
               REVERTS["window over group"], avm("- would result negative", ops="-"),
               avm("math attempted on large byte-array", ops="b+"), avm("18446744073709551615^2 overflow", ops="exp"),
               "transaction TXID: transaction rejected by ApprovalProgram"],
    "fee": ["logic eval error: group fee 0.0A too small (needs 1mA more) []transactions.SignedTxnWithAD{...}",
            "fee too small: 1000 < 3000"],
    "balance": [LIMITS["min balance"], LIMITS["overspend"]],
    "budget": [LIMITS["dynamic cost"], LIMITS["inner dynamic cost"]],
    "inner-transactions": [LIMITS["inner txn cap"]],
    "call-depth": [avm("inner tx 0 failed: logic eval error: appl depth (8) exceeded", ops="itxn_submit")],
    "logs": [LIMITS["logs too large"]],
    "self-call": [avm("attempt to self-call", ops="itxn_submit")],
    "re-entry": [avm("inner tx 0 failed: logic eval error: attempt to re-enter 106901", ops="itxn_submit")],
    "missing-application": [avm("app 4626 does not exist", ops="itxn_submit"),
                            "logic eval error: roundCowBase.getCreator() cidx: 18446744073709551615 ctype: 1 err: sql: "
                            "converting argument $1 type: uint64 values with high bit set are not supported"],
    "references": [REVERTS["bare invalid box"], LIMITS["unavailable resource"],
                   avm("inner tx 0 failed: logic eval error: unavailable App 21", ops="itxn_submit")],
    "asset-rule": [avm("inner tx 0 failed: clawback not allowed: sender ABC", ops="itxn_submit")],
    "arguments": [LIMITS["app args"]],
    "unknown": ["", "Connection reset by peer", LIMITS["group"]],
}


@pytest.mark.parametrize("name", sorted(CLASSES))
def test_failure_class(name):
    for text in CLASSES[name]:
        assert failure_class(text) == name, text
        assert failure_class(RuntimeError(text)) == name


def test_every_platform_class_has_an_example():
    assert set(PLATFORM_CLASSES) == set(CLASSES) - {"revert", "unknown"}


def test_identifiers_are_not_error_kinds():
    """A transaction id or an address is random base32 text and may spell an error kind."""
    txid = "KL22TKQMMZEPSRK2SGGZYWYPZYRT4HUEEHCV2M2LL2D5BUDGETLA"
    address = "OVERSPEND" + "A" * 49
    assert len(txid) == 52 and len(address) == 58
    revert = (f"transaction {txid}: logic eval error: err opcode executed. Details: app=619662, pc=788, "
              "opcodes=pushbytes 0xe07c8dba // 0xe07c8dba; log; err; label19:")
    assert failure_class(revert) == "revert"
    assert not is_budget_error(revert) and not is_platform_limit(revert)
    assert txid.lower() not in error_kind_text(revert)
    rule = f"logic eval error: inner tx 0 failed: clawback not allowed: sender {address}"
    assert failure_class(rule) == "asset-rule" and not is_platform_limit(rule)
    # The kinds themselves are still read from the same messages.
    assert failure_class(f"transaction {txid}: logic eval error: dynamic cost budget exceeded") == "budget"
    assert failure_class(f"transaction {txid}: overspend (account {address}, data {{}})") == "balance"


def test_failing_program_is_the_innermost():
    """An inner call's failure wraps the caller's: the first `Details:` names the program that failed."""
    assert failing_program(REVERTS["assert"]) == (1002, 88)
    assert failing_program(REVERTS["inner assert"]) == (1003, 12)
    assert failing_program("node error without details") is None


def test_failed_check_is_the_assert_message_at_the_failing_pc():
    register_checks(1003, {12: "invalid number of bytes for arc4.uint64"})
    register_checks(1002, {40: "budget"})
    assert failed_check(REVERTS["inner assert"]) == "invalid number of bytes for arc4.uint64"
    assert failed_check(REVERTS["assert"]) is None  # pc 88 of app 1002 names no message
    assert failed_check(avm("assert failed pc=40", pc=40)) == "budget"
    assert failed_check(avm("assert failed pc=12").replace("app=1002", "app=999")) is None  # not deployed here

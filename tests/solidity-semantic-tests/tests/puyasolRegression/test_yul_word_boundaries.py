"""What inline assembly writes, and what reads it, across the boundaries solc moves a value through.

- A narrow value assembly wrote (`uint8 x; assembly { x := 0x1ff }`, `bool b := 2`, an internal function pointer
  `f := 0x10000000000000005`) keeps its whole Yul word wherever solc moves it without cleaning it: copies, same-type
  conversions, conditionals (also between tuples), assignments, internal call arguments and results (direct, virtual,
  `super`, library, through a pointer, a user-defined operator), modifier and base constructor arguments, returned tuples. Each case reads the word back in
  assembly. solc's legacy codegen cleans the value a bound function is called on, via-IR does not. A conversion from
  another type (`uint32(b)` of a `bytes4 b`, a `uint16` passed as a `uint32`) cleans: its value is what a parameter,
  local or result that holds the word gets.
- Under --storage-hash sha256 a slot number that no state variable is declared at (`sload(keccak256(0))` written as
  its value) is refused: sha256 moves the slot solc derives there.
- A precompile ignores its gas operand only: `gas()` in another operand needs --allow-divergence gasleft.
- Solady's boolean call address runs ecrecover only when the address is 1: address 0 succeeds with no return data
  whatever the input.

Expectations: solc 0.8.38 (1835d247) on py-evm, optimizer off, both pipelines, the same in both unless a row says.
"""
import pytest

from framework.compile import CompileError, compile_sol
from framework.dual import compile_app, compile_source, invoke
from framework.revert import Panic

MAX = 2**256 - 1
POINTER_WORD = 0x10000000000000005
REVERTS = object()

WORD_BOUNDARIES = (  # signature, arguments, solc under legacy, solc under via-IR
    ("seen()", (), 511, 511),
    ("localCopy()", (), 511, 511),
    ("conditional(bool)", (True,), 511, 511),
    ("conditional(bool)", (False,), 3, 3),
    ("sameTypeConversion()", (), 511, 511),
    ("parenthesized()", (), 511, 511),
    ("tupleAssign()", (), 511, 511),
    ("tupleConditionalDeclared(bool)", (True,), 511, 511),
    ("tupleConditionalDeclared(bool)", (False,), 3, 3),
    ("tupleConditionalAssigned(bool)", (True,), 511, 511),
    # via-IR converts a branch of another tuple type, `(x, 2)` to `(uint8, uint8)`, as a whole: every component cleaned
    ("tupleConditionalReturned(bool)", (True,), 511, 255),
    ("tupleConditionalReturned(bool)", (False,), 3, 3),
    ("tupleConditionalMixed(bool)", (True,), 511, 255),
    ("tupleConditionalMixed(bool)", (False,), 3, 3),
    ("tupleConditionalNested(bool,bool)", (True, True), 511, 511),
    ("tupleConditionalNested(bool,bool)", (True, False), 3, 3),
    ("tupleConditionalNested(bool,bool)", (False, True), 3, 3),
    ("tupleConditionalSwapped(bool)", (True,), 511, 511),
    ("tupleConditionalSwapped(bool)", (False,), 511, 511),
    ("callArgument()", (), 511, 511),
    ("callResult()", (), 511, 511),
    ("identity()", (), 511, 511),
    ("returnStatement()", (), 511, 511),
    ("namedAssigned()", (), 511, 511),
    ("resultAsArgument()", (), 511, 511),
    ("tupleReturn()", (), 511, 511),
    ("tupleReturnLocals()", (), 511, 511),
    ("tupleAssignFromCall()", (), 511, 511),
    ("boolArg()", (), 2, 2),
    ("signedArg()", (), 383, 383),
    ("wideArg()", (), MAX, MAX),
    ("bytesArg()", (), 511, 511),
    ("addressArg()", (), MAX, MAX),
    ("namedArgument()", (), 511, 511),
    ("conditionalArgument(bool)", (True,), 511, 511),
    ("conditionalArgument(bool)", (False,), 3, 3),
    ("assignmentArgument()", (), 511, 511),
    ("conversionArgument()", (), 511, 511),
    ("virtualCall()", (), 511, 511),
    ("superCall()", (), 511, 511),
    ("libraryCall()", (), 511, 511),
    ("boundCall()", (), 255, 511),
    ("libraryIdentity()", (), 511, 511),
    ("pointerArgument()", (), 511, 511),
    ("pointerResult()", (), 511, 511),
    ("modifierArgument()", (), 255, 255),
    ("cleanUse()", (), 255, 255),
    ("enumArgument()", (), 257, 257),
    ("valueTypeArgument()", (), 511, 511),
    ("operatorArgument()", (), 511, 511),
    ("unaryOperatorArgument()", (), 511, 511),
    ("operatorCleanUse()", (), 255, 255),
    ("operatorFunctionCalled()", (), 511, 511),
    ("wordParameter()", (), 0x1FFFFFFFF, 0x1FFFFFFFF),
    # A conversion from another type cleans; its value is what the word parameter, local or result holds.
    ("otherTypeArgument()", (), 0x12345678, 0x12345678),
    ("otherTypeWidened()", (), 0xFFFF, 0xFFFF),
    ("otherTypeLocal()", (), 0x12345678, 0x12345678),
    ("wordResult()", (), 0x1FFFF, 0x1FFFF),
    ("otherTypeReturned()", (), 0xABCD, 0xABCD),
    ("pointerWord()", (), POINTER_WORD, POINTER_WORD),
    ("pointerCopy()", (), POINTER_WORD, POINTER_WORD),
    ("pointerPassed()", (), POINTER_WORD, POINTER_WORD),
    # legacy: an invalid jump; via-IR: Panic(0x51)
    ("pointerCall()", (), REVERTS, REVERTS),
    ("pointerRoundTrip()", (), 7, 7),
)


def outcome(harness, app, profile, sig, args, expected):
    """The row's result, or the error the harness raised when the call did otherwise."""
    try:
        if expected is REVERTS:
            invoke(harness, app, profile, sig, args, reverts=Panic(0x51))
            return REVERTS
        return invoke(harness, app, profile, sig, args)[0]
    except Exception as error:  # the harness raises on another outcome than the row's
        return f"{type(error).__name__}: {error}"[:300]


def test_yul_word_boundaries(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "yul_word_boundaries", via_ir, profile), "YulWordBoundaries")
    wrong = []
    for sig, args, legacy, ir in WORD_BOUNDARIES:
        expected = ir if via_ir else legacy
        got = outcome(harness, app, profile, sig, args, expected)
        if got != expected:
            wrong.append((sig, args, got, expected))
    assert not wrong, (len(wrong), wrong)


LITERAL_SLOTS = "puyasolRegression/contracts/yul_storage_literal_slots.sol"


def test_literal_keccak_slots_read_the_derived_slots(harness, via_ir, profile):
    """Under keccak (the default) a slot number is solc's: element 0 of `arr` and `m[0]`."""
    app = harness.deploy(compile_app(harness, "yul_storage_literal_slots", via_ir, profile), "YulStorageLiteralSlots")
    assert invoke(harness, app, profile, "readElement()") == (0,)
    invoke(harness, app, profile, "push()", returns=())
    assert invoke(harness, app, profile, "readElement()") == (5,)
    assert invoke(harness, app, profile, "readMapping()") == (6,)


def test_literal_slots_outside_the_layout_are_refused_under_sha256(harness, tmp_path):
    with pytest.raises(CompileError, match="--storage-hash sha256 cannot be used here"):
        compile_sol(harness.resolve_sol_path(LITERAL_SLOTS), tmp_path / "out", extra_args=["--storage-hash", "sha256"])


def test_literal_slots_of_declared_variables_compile_under_sha256(tmp_path):
    """Slot 1 is `b`'s and slot 2 the length of `xs`: the same numbers under either hash."""
    source = tmp_path / "declared_slots.sol"
    source.write_text("pragma solidity ^0.8.20; contract C { uint256 a; uint256 b; uint256[] xs; "
                      "function f() external returns (uint256 r) { "
                      "assembly { sstore(1, 7) r := add(sload(1), sload(2)) } } }")
    compile_sol(source, tmp_path / "out", extra_args=["--storage-hash", "sha256"])


GAS_IN_OUTPUT_SIZE = """contract C {
    function f() external view returns (uint256 r) {
        assembly {
            mstore(0, 0)
            pop(staticcall(gas(), 4, 0, 32, 0, and(gas(), 0)))
            r := mload(0)
        }
    }
}
"""
GAS_IN_GAS_OPERAND = """contract C {
    function f() external view returns (uint256 r) {
        assembly {
            mstore(0, 7)
            pop(staticcall(sub(gas(), 2000), 4, 0, 32, 32, 32))
            r := mload(32)
        }
    }
}
"""


def test_gas_outside_a_precompiles_gas_operand_needs_the_opt_in(tmp_path):
    """The output size here is `and(gas(), 0)`: its value decides what the call copies. Compiled without the
    harness, which acknowledges every research divergence (gasleft among them)."""
    for folder in ("refused", "allowed"):
        (tmp_path / folder).mkdir()
    refused, _, _ = compile_source(tmp_path / "refused", GAS_IN_OUTPUT_SIZE)
    assert refused.returncode != 0
    assert "unapproved EVM divergence: gasleft" in refused.stdout + refused.stderr
    allowed, _, _ = compile_source(tmp_path / "allowed", GAS_IN_OUTPUT_SIZE, extra=("--allow-divergence", "gasleft"))
    assert allowed.returncode == 0, allowed.stdout + allowed.stderr


def test_gas_inside_a_precompiles_gas_operand_needs_no_opt_in(tmp_path):
    """snarkjs's verifiers pass `sub(gas(), 2000)`: a precompile ignores the gas operand."""
    result, _, _ = compile_source(tmp_path, GAS_IN_GAS_OPERAND)
    assert result.returncode == 0, result.stdout + result.stderr


HASH = bytes.fromhex("11" * 32)


def test_boolean_address_zero_runs_no_ecrecover(harness, via_ir, profile):
    """`v` = 27, `r` = 5, `s` = 1 are in ecrecover's range and no key recovers from them (no curve point has x = 5):
    with 64 bytes the address is 0, which succeeds with no return data (solc: 1, 0)."""
    app = harness.deploy(compile_app(harness, "yul_boolean_address_input", via_ir, profile), "YulBooleanAddressInput")
    signature = "probe(uint256,bytes32,uint256,uint256,uint256)"
    assert invoke(harness, app, profile, signature, [64, HASH, 27, 5, 1], ["uint256", "uint256"]) == (1, 0)
    assert invoke(harness, app, profile, signature, [64, HASH, 0, 0, 0], ["uint256", "uint256"]) == (1, 0)

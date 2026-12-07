"""Every operand of an expression is evaluated where solc evaluates it.

An operand whose value stayed inline ran when the whole expression ran, after the statements its siblings queue.
Whether that could be told apart was decided per construct, and each decision had a gap:

- the base of `word[i]` on a `bytes32` was read after the index ran (`word[setWord()]`, `w[uint256(w = v) & 0]`);
- the keys of `grid[a][b]` ran inner key last, so `grid[fail(1)][fail(2)]` reported the second key's error;
- `return (pointer().arr, total - 1)` read `total` before the call that gives the storage reference wrote it;
- under `--codegen legacy` two operands that queue nothing ran left to right (`failOne() + failTwo()`), where
  solc's legacy pipeline evaluates the right operand of a binary operation first.

The other functions hold the order that was already right, in the pipeline where it differs.

Every function sets the state it reads, so a value does not depend on the calls before it. Expected values: solc
0.8.38 on py-evm, `--via-ir` and the legacy pipeline each.
"""
from framework.dual import compile_app, dual_call, invoke
from framework.revert import Check

UINT2 = ("uint256", "uint256")
WORD_A = bytes([0xAA]) + bytes(31)
WORD_B = bytes([0xBB]) + bytes(31)

# signature, arguments, result types, solc's results: the same under both pipelines
SAME = (
    ("byteOfWord()", (), ("bytes1",), (b"\x11",)),
    ("byteOfLocal(bytes32,bytes32)", (WORD_A, WORD_B), ("bytes1",), (b"\xaa",)),
    ("cell(uint256,uint256)", (0, 0), ("uint256",), (0,)),
    ("keyThenKey(uint256)", (5,), ("uint256",), (5,)),
    ("viaPointer()", (), ("uint256[]", "uint256"), ((3,), 8)),
    ("viaPointerValue()", (), UINT2, (4, 8)),
    ("sum(uint256,uint256)", (0, 0), ("uint256",), (0,)),
    ("compound()", (), ("uint256",), (18,)),
    ("indexAfterValue()", (), UINT2, (1, 0)),
)
# signature, result types, solc's results under (legacy, via-IR): the legacy pipeline evaluates the right operand
# of a binary operation first
BY_PIPELINE = (
    ("writeThenRead()", ("uint256",), ((18,), (17,))),
    ("readThenWrite()", ("uint256",), ((17,), (18,))),
    ("localWrite()", ("uint256",), ((4,), (3,))),
    ("compare()", ("bool",), ((True,), (False,))),
    ("element()", ("uint256",), ((30,), (40,))),
    ("conditional()", ("uint256",), ((19,), (18,))),
    ("shortCircuit()", ("bool",), ((False,), (True,))),
)
# signature, arguments, the code of the Stop error solc reverts with under (legacy, via-IR)
FAILURES = (
    ("cell(uint256,uint256)", (1, 2), (1, 1)),
    ("cell(uint256,uint256)", (0, 2), (2, 2)),
    ("cell(uint256,uint256)", (1, 0), (1, 1)),
    ("failures()", (), (2, 1)),
    ("failuresCompared()", (), (2, 1)),
    ("sum(uint256,uint256)", (1, 2), (2, 1)),
    ("sum(uint256,uint256)", (0, 2), (2, 2)),
    ("sum(uint256,uint256)", (1, 0), (1, 1)),
)


def _app(harness, via_ir, profile):
    return harness.deploy(compile_app(harness, "operand_evaluation_order", via_ir, profile),
                          "OperandEvaluationOrder")


def test_operands_with_one_order(harness, via_ir, profile):
    app = _app(harness, via_ir, profile)
    results = {(signature, arguments): invoke(harness, app, profile, signature, arguments, returns)
               for signature, arguments, returns, _ in SAME}
    assert results == {(signature, arguments): expected for signature, arguments, _, expected in SAME}


def test_operands_in_the_order_of_the_pipeline(harness, via_ir, profile):
    app = _app(harness, via_ir, profile)
    results = {signature: invoke(harness, app, profile, signature, (), returns)
               for signature, returns, _ in BY_PIPELINE}
    assert results == {signature: expected[via_ir] for signature, _, expected in BY_PIPELINE}


def test_the_first_operands_failure_is_reported(harness, via_ir, profile):
    app = _app(harness, via_ir, profile)
    codes = {}
    for signature, arguments, _ in FAILURES:
        result = dual_call(harness, app, profile, signature, arguments, raw=True, reverts=Check('Stop'))
        assert result.reverted, signature
        # The body of Stop(code); its selector differs between the profiles.
        data = result.revert_data
        assert len(data) == 36, (signature, arguments, data.hex())
        codes[(signature, arguments)] = int.from_bytes(data[4:], "big")
    assert codes == {(signature, arguments): expected[via_ir] for signature, arguments, expected in FAILURES}

"""`return f(...)` into a return list whose memory results are not all held the same way, and results that alias
or are written after the body returned.

solc binds a memory result to the returned reference and reads it when the function exits, where the ABI encoder
copies it. The builder holds a named result as a local that can alias, and an unnamed result of a function only
reached externally as that copy, taken at the return statement. Two failures came from the second rule:

- a call's results forwarded into such a mixed list (`returns (T[] memory a, U[] memory) { return f(); }`) left
  the unnamed one as the callee's memory offset where the signature holds the array: the backend refused the
  program ("invalid return type");
- a modifier that writes the object after the body returned (`_; m[0] = 99;` on a memory argument) was not seen
  by an unnamed result: the call returned the contents as of the `return`, where solc returns them as written.
  Under a modifier that runs code after its placeholder the result is now one more name of the returned object,
  read at the exit, unless nothing can write that object (the routes are in test_late_result_routes.py).

Expected values are solc 0.8.38's on py-evm, the same on both pipelines.
"""
import pytest

from framework.dual import compile_app, compile_source

RETURNS = {
    **dict.fromkeys((
        'namedFirst', 'namedLast', 'fromPrivate', 'fromLibrary', 'fromFree', 'shared', 'chosen', 'chosenLiteral'
    ), ('uint256[]', 'uint160[]')),
    **dict.fromkeys(('threeFirst', 'threeLast', 'threeMiddle'), ('uint256[]', 'uint256', 'uint160[]')),
    **dict.fromkeys(('textsFirst', 'textsLast'), ('bytes', 'string')),
    **dict.fromkeys(('shapesFirst', 'shapesLast'), ('(uint256,uint64)', 'uint256[3]')),
    **dict.fromkeys(('nestedFirst', 'nestedLast'), ('uint256[][]', 'bytes[]')),
    **dict.fromkeys((
        'storageFirst', 'storageLast', 'aliased', 'lateFirst', 'lateLast', 'lateBoth'
    ), ('uint256[]', 'uint256[]')),
    **dict.fromkeys(('calldataFirst', 'calldataLast'), ('bytes', 'uint256[]')),
    **dict.fromkeys(('lateUnnamed', 'lateNamed'), ('uint256[]',)),
    **dict.fromkeys(('lateLiteral',), ('uint256[]', 'uint256')),
    **dict.fromkeys(('viaShared',), ('uint256',)),
}

CASES = (  # signature, arguments, solc's results
    ("namedFirst(uint256)", [0], [[], []]),
    ("namedFirst(uint256)", [3], [[1, 2, 3], [100, 101, 102]]),
    ("namedLast(uint256)", [0], [[], []]),
    ("namedLast(uint256)", [3], [[1, 2, 3], [100, 101, 102]]),
    ("fromPrivate(uint256)", [0], [[], []]),
    ("fromPrivate(uint256)", [3], [[1, 2, 3], [100, 101, 102]]),
    ("fromLibrary(uint256)", [0], [[], []]),
    ("fromLibrary(uint256)", [3], [[1, 2, 3], [100, 101, 102]]),
    ("fromFree(uint256)", [0], [[], []]),
    ("fromFree(uint256)", [3], [[1, 2, 3], [100, 101, 102]]),
    ("threeFirst(uint256)", [0], [[], 0, []]),
    ("threeFirst(uint256)", [3], [[1, 2, 3], 9, [100, 101, 102]]),
    ("threeLast(uint256)", [0], [[], 0, []]),
    ("threeLast(uint256)", [3], [[1, 2, 3], 9, [100, 101, 102]]),
    ("threeMiddle(uint256)", [0], [[], 0, []]),
    ("threeMiddle(uint256)", [3], [[1, 2, 3], 9, [100, 101, 102]]),
    ("textsFirst(uint256)", [0], [b'', '<>']),
    ("textsFirst(uint256)", [3], [b'ABC', '<ABC>']),
    ("textsLast(uint256)", [0], [b'', '<>']),
    ("textsLast(uint256)", [3], [b'ABC', '<ABC>']),
    ("nestedFirst(uint256)", [0], [[], []]),
    ("nestedFirst(uint256)", [3], [[[10], [0, 11], [0, 0, 12]], [b'', b'\x00', b'\x00\x00']]),
    ("nestedLast(uint256)", [0], [[], []]),
    ("nestedLast(uint256)", [3], [[[10], [0, 11], [0, 0, 12]], [b'', b'\x00', b'\x00\x00']]),
    ("shared(uint256)", [0], [[], []]),
    ("shared(uint256)", [3], [[1, 2, 3], [100, 101, 102]]),
    ("viaShared(uint256)", [2], [152]),
    ("shapesFirst()", [], [[5, 6], [1, 2, 3]]),
    ("shapesLast()", [], [[5, 6], [1, 2, 3]]),
    ("storageFirst()", [], [[7, 8], [9]]),
    ("storageLast()", [], [[7, 8], [9]]),
    ("chosen(bool,uint256)", [True, 2], [[1, 2], [100, 101]]),
    ("chosen(bool,uint256)", [False, 2], [[1, 2, 3], [100, 101, 102]]),
    ("chosenLiteral(bool,uint256)", [True, 2], [[1, 2], [100, 101]]),
    ("chosenLiteral(bool,uint256)", [False, 2], [[0], [0, 0]]),
    ("calldataFirst(bytes,uint256)", [b'', 0], [b'', []]),
    ("calldataFirst(bytes,uint256)", [b'\x01\x02\x03', 2], [b'\x01\x02\x03', [0, 0]]),
    ("calldataLast(bytes,uint256)", [b'', 0], [b'', []]),
    ("calldataLast(bytes,uint256)", [b'\x01\x02\x03', 2], [b'\x01\x02\x03', [0, 0]]),
    ("aliased(uint256[])", [[1, 2, 3]], [[42, 2, 3], [42, 2, 3]]),
    ("lateUnnamed(uint256[])", [[1, 2, 3]], [[99, 2, 3]]),
    ("lateNamed(uint256[])", [[1, 2, 3]], [[99, 2, 3]]),
    ("lateFirst(uint256[])", [[1, 2, 3]], [[99, 2, 3], [99, 2, 3]]),
    ("lateLast(uint256[])", [[1, 2, 3]], [[99, 2, 3], [99, 2, 3]]),
    ("lateBoth(uint256[])", [[1, 2, 3]], [[99, 2, 3], [99, 2, 3]]),
    ("lateLiteral(uint256[])", [[1, 2, 3]], [[99, 2, 3], 1]),
)


# late_written_results.sol, in call order (`countedCall` and `writerInTheMiddle` each add one to `calls`).
LATE_RETURNS = {
    **dict.fromkeys((
        'viaLocal', 'viaConditional', 'elementResult', 'throughCall', 'inBranch', 'rawWrite', 'inherited',
        'twoModifiers', 'earlyReturn', 'publicOne', 'guarded', 'countedCall', 'freshResult', 'handedOver',
        'writtenByHelper', 'writerInTheMiddle', 'sameObjectTwice'
    ), ('uint256[]',)),
    'bytesResult': ('bytes',),
    'stringResult': ('string',),
    'bagResult': ('(uint256[],uint64)',),
    'memberResult': ('uint256[]', 'uint64'),
    **dict.fromkeys(('inLoop', 'viaPublic'), ('uint256[]', 'uint256')),
    **dict.fromkeys(('twoNames', 'storageResult', 'twoWriters'), ('uint256[]', 'uint256[]')),
    **dict.fromkeys((
        'quoteUnderLock', 'quoteLiteralUnderLock', 'quoteFromLibraryUnderLock', 'quoteFromStorageUnderLock'
    ), ('(uint256,uint256,(uint256,uint8))',)),
    'noteUnderLock': ('(bytes32,uint16,bytes,uint64,bytes)',),
    'pairUnderLock': ('(uint256,uint256,(uint256,uint8))', 'uint256[]', 'uint256'),
    **dict.fromkeys(('calls', 'lockState'), ('uint256',)),
}

LATE_CASES = (
    ("viaLocal(uint256[])", [[1, 2, 3]], [[99, 2, 3]]),
    ("viaConditional(uint256[],bool)", [[1, 2, 3], True], [[99, 2, 3]]),
    ("viaConditional(uint256[],bool)", [[1, 2, 3], False], [[0]]),
    ("bytesResult(bytes)", [b'ABC'], [b'zBC']),
    ("stringResult(bytes)", [b'ABC'], ['zBC']),
    ("bagResult((uint256[],uint64))", [[[1, 2, 3], 9]], [[[77, 2, 3], 5]]),
    ("memberResult((uint256[],uint64))", [[[1, 2, 3], 9]], [[77, 2, 3], 9]),
    ("elementResult(uint256[])", [[1, 2, 3]], [[99, 2, 3]]),
    ("throughCall(uint256[])", [[1, 2, 3]], [[55, 2, 3]]),
    ("inBranch(uint256[],bool)", [[1, 2, 3], True], [[31, 2, 3]]),
    ("inBranch(uint256[],bool)", [[1, 2, 3], False], [[]]),
    ("rawWrite(uint256[])", [[1, 2, 3]], [[66, 2, 3]]),
    ("inherited(uint256[])", [[1, 2, 3]], [[88, 2, 3]]),
    ("twoModifiers(uint256[])", [[1, 2, 3]], [[99, 2, 3]]),
    ("earlyReturn(uint256[],bool)", [[1, 2, 3], True], [[99, 2, 3]]),
    ("earlyReturn(uint256[],bool)", [[1, 2, 3], False], [[0, 2]]),
    ("inLoop(uint256[])", [[1, 2, 3]], [[99, 2, 3], 1]),
    ("inLoop(uint256[])", [[5, 6]], [[99, 6], 2**256 - 1]),
    ("twoNames(uint256[])", [[1, 2, 3]], [[99, 2, 3], [99, 2, 3]]),
    ("publicOne(uint256[])", [[1, 2, 3]], [[99, 2, 3]]),
    ("viaPublic(uint256[])", [[1, 2, 3]], [[99, 2, 3], 99]),
    ("guarded(uint256[])", [[1, 2, 3]], [[1, 2, 3]]),
    ("countedCall(uint256[])", [[1, 2, 3]], [[7, 2, 3]]),
    ("calls()", [], [1]),
    ("freshResult(uint256[])", [[1, 2, 3]], [[1, 0]]),
    ("storageResult(uint256[])", [[1, 2, 3]], [[1, 2, 3], [99, 2, 3]]),
    # Nested modifiers: every one's code after the placeholder runs before the result is read.
    ("handedOver(uint256[])", [[1, 2, 3]], [[44, 2, 3]]),
    ("writtenByHelper(uint256[])", [[1, 2, 3]], [[33, 2, 3]]),
    ("writerInTheMiddle(uint256[])", [[1, 2, 3]], [[99, 2, 3]]),
    ("calls()", [], [2]),
    ("twoWriters(uint256[],uint256[])", [[1, 2, 3], [4, 5]], [[99, 2, 3], [55, 5]]),
    ("sameObjectTwice(uint256[])", [[1, 2, 3]], [[99, 2, 3]]),
    # Under a lock, whose code after the body writes storage only: the result is what the body returned.
    ("quoteUnderLock(uint256)", [10], [[10, 11, [12, 8]]]),
    ("quoteLiteralUnderLock(uint256)", [20], [[20, 21, [22, 8]]]),
    ("quoteFromLibraryUnderLock(uint256)", [30], [[30, 31, [32, 8]]]),
    ("quoteFromStorageUnderLock()", [], [[5, 6, [7, 8]]]),
    ("noteUnderLock(bytes)", [b'ABC'], [[7, 3, b'ABC', 9, b'\x01\x02']]),
    ("pairUnderLock(uint256)", [4], [[4, 5, [6, 8]], [0, 4], 2]),
    ("lockState()", [], [1]),
)


@pytest.mark.parametrize("source, contract, cases, returns", [
    ("mixed_reference_returns", "MixedReferenceReturns", CASES, RETURNS),
    ("late_written_results", "LateWrittenResults", LATE_CASES, LATE_RETURNS),
], ids=["forwarded", "written-late"])
def test_memory_results_are_the_references_solc_returns(
        harness, via_ir, profile, call_values, source, contract, cases, returns):
    app = harness.deploy(compile_app(harness, source, via_ir, profile), contract)
    for sig, args, expected in cases:
        assert call_values(app, sig, args, returns[sig[:sig.index("(")]]) == expected, (sig, args)


@pytest.mark.parametrize("results", ["uint256[] memory a, uint160[] memory", "uint256[] memory, uint160[] memory b"])
@pytest.mark.parametrize("extra", [(), ("--codegen", "legacy", "--contract-abi", "evm")], ids=["default", "legacy-evm"])
def test_a_forwarded_call_compiles_under_a_mixed_return_list(tmp_path, results, extra):
    source = """contract C {
        function pair(uint256 n) internal pure returns (uint256[] memory a, uint160[] memory b) {
            a = new uint256[](n);
            b = new uint160[](n);
        }
        function f(uint256 n) external pure returns (""" + results + """) { return pair(n); }
    }"""
    result, _, _ = compile_source(tmp_path, source, backend=True, extra=extra)
    assert result.returncode == 0, (result.stdout + result.stderr)[-2000:]

"""A public library call run in place copies its memory arguments and results whatever their size.

solc reaches a public library function by DELEGATECALL: the callee has memory of its own, the arguments cross as ABI
data and the caller decodes each result into a fresh object. Every argument and result is then an object of its own,
sharing nothing: `return (a, a)` gives two arrays, as does a struct or an array whose members point at one array, and
the callee does not change the caller's argument. The compiler runs the function in the caller's memory and copies at
the call, but copied an object with reference parts, or any result, only through one AVM value. A result over 4,096
bytes came back as the callee's own object: callers read its offset as the object (an internal compiler error, or
Puya's "IndexExpression.base: expression of WType uint64"), or got one array twice (`twins` gave (2, 2)). An argument
with reference parts over 4,096 bytes compiled to an assert that always fails. A call holds the callee's objects and
the copies in one memory, so these 8 KB objects take more than the default 20 KB: the program gets 48 KB
(`--evm-memory-slots 12`). Expected values are solc 0.8.38's on py-evm, the same on both pipelines.
"""
from framework.dual import dual_call
from framework.revert import Panic

SOURCE = "puyasolRegression/contracts/library_memory_copies.sol"
CALLS = (  # signature, arguments, result types, result
    ("direct(uint256)", (3,), ("uint256",), (7,)),
    ("direct(uint256)", (255,), ("uint256",), (9,)),
    ("direct(uint256)", (0,), ("uint256",), (0,)),
    ("viaLocal(uint256)", (3,), ("uint256",), (7,)),
    ("viaLocal(uint256)", (255,), ("uint256",), (9,)),
    ("viaInternal(uint256)", (3,), ("uint256",), (7,)),
    ("viaInternal(uint256)", (255,), ("uint256",), (9,)),
    ("copies()", (), ("uint256", "uint256"), (99, 7)),  # a fresh array per call
    ("echoed()", (), ("uint256", "uint256"), (0, 5)),  # the argument copied in, the result copied out
    ("boundCall()", (), ("uint256", "uint256", "uint256"), (0, 5, 2)),
    ("tuple()", (), ("uint256", "uint256"), (11, 256)),
    ("smallDirect(uint256)", (3,), ("uint256",), (7,)),
    ("twins()", (), ("uint256", "uint256"), (2, 1)),  # `return (a, a)`: two arrays
    ("sharedMembers()", (), ("uint256", "uint256", "uint8", "bool"), (2, 1, 9, True)),
    ("sharedRows()", (), ("uint256", "uint256", "uint256"), (0, 8, 2)),
    ("sharedBytes()", (), ("uint8", "uint8", "uint256"), (0, 3, 5000)),
    ("sameArgument()", (), ("uint256", "uint256"), (0, 0)),  # f(a, a): two copies, the caller's untouched
    ("dynamicArgument()", (), ("uint256", "uint256"), (203, 0)),  # 6,400 bytes
    ("bytesArgument()", (), ("uint8", "uint256", "uint8"), (7, 5000, 0)),
    ("structArgument()", (), ("uint256", "uint256", "uint256"), (4, 1, 1)),  # two 8 KB members, one array
    ("nestedArgument()", (), ("uint256", "uint256"), (10, 0)),  # rows of 6,400 bytes, two the same
)


def test_a_public_library_call_copies_memory_objects_of_any_size(harness, via_ir, profile):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile, "--evm-memory-slots", "12"])
    app = harness.deploy(artifacts, "LibraryMemoryCopies", fund_wei=20_000_000)
    got = [dual_call(harness, app, profile, signature, arguments, results, budget_pool=16)
           for signature, arguments, results, _ in CALLS]
    assert got == [expected for _, _, _, expected in CALLS]
    # Out of range: solc's panic.
    assert dual_call(harness, app, profile, "direct(uint256)", (256,), ("uint256",), reverts=Panic(0x32),
                     budget_pool=16) is None

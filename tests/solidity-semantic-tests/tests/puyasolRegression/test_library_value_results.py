"""A public library call run in place returns each memory result in the form the library function holds it.

solc reaches a public library function by DELEGATECALL, and the caller decodes each memory result into an object of
its own. The compiler runs the function in the caller's memory: a result the function holds by reference comes back
as the offset of a copy, a result it holds as a value (a literal, a constant, a small fresh object) as that value.
The caller took any `string`, `bytes` or dynamic array result for an offset, because its type has no bound, and
stopped with an internal compiler error ("a memory object that may not fit one AVM value is built as a value") on
`return L.f()`, on `s = L.f()` into a local or into storage, and on a tuple with a result of each kind. And an unnamed
result returned from a variable over 4,096 bytes (`return b;`, `return x;`) was taken as one AVM value and stopped
the call (`relayed`, `echoed`). Expected values are solc 0.8.38's on py-evm, the same on both pipelines.
"""
from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/library_value_results.sol"
CALLS = (  # signature, result types, result
    ("returned()", ("string",), ("abc",)),
    ("local()", ("uint256",), (3,)),
    ("store()", ("string",), ("abc",)),
    ("constantWord()", ("string",), ("abcdefghijklmnopqrstuvwxyz012345",)),
    ("bytesResult()", ("bytes",), (b"\x01\x02",)),
    ("arrayResult()", ("uint256[]",), ((1, 0),)),
    ("shared()", ("string", "string"), ("zbc", "zbc")),  # one object, two names
    ("mixed()", ("uint256", "uint8", "uint256", "uint256"), (2, 121, 130, 5)),  # a value and 4,192 bytes
    ("relayed()", ("string", "uint256", "uint256"), ("abc", 130, 5)),  # each through a second library
    ("echoed()", ("uint256", "uint256", "uint256"), (0, 7, 130)),  # the argument copied in, the result copied out
)


def test_a_public_library_call_returns_each_result_as_the_function_holds_it(harness, via_ir, profile):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, "LibraryValueResults", fund_wei=20_000_000)
    got = [dual_call(harness, app, profile, signature, (), results, budget_pool=16)
           for signature, results, _ in CALLS]
    assert got == [expected for _, _, expected in CALLS]

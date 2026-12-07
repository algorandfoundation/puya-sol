"""`push(x)` copies a value that does not fit one AVM value in place, as an assignment does.

An assignment to storage chooses between storing its source as one AVM value and copying it in place, part by part
(a source in storage whose value, or what its elements convert to, may exceed 4,096 bytes; an object in memory that
may). `push(x)` chose by a ladder of its own, which missed the converting storage array: `rows.push(source)` with
`uint64[300] source` and `uint128[300][] rows` built the 4,800-byte element as one value and failed at run time
("concat produced a too big (4112) byte-array"), where the same assignment worked. Both now take one choice. The
memory sources are pinned beside it. Expected values are solc 0.8.38's on py-evm, the same on both pipelines.
"""
import pytest

from framework.dual import dual_call

SOURCE = "puyasolRegression/contracts/storage_push_copies.sol"
CALLS = (  # contract, signature, arguments, the first call's result, the second's
    ("PushConverting", "push()", (), 1007009, 2007009),
    ("PushSame", "push()", (), 1007009, 2007009),
    ("PushMemoryCall", "push(uint256)", (200,), 1007009, 2007009),
    ("PushMemoryConditional", "push(uint256,bool)", (200, False), 1003004, 2003004),
    ("PushMemoryNew", "push(uint256)", (200,), 1000200, 2000200),
    ("PushStruct", "push(uint256)", (200,), 1005009, 2005009),
)


@pytest.mark.parametrize("contract, signature, arguments, first, second", CALLS, ids=[row[0] for row in CALLS])
def test_push_of_a_value_larger_than_one_avm_value(harness, via_ir, profile, contract, signature, arguments, first,
                                                   second):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifacts, contract, fund_wei=40_000_000)
    got = [dual_call(harness, app, profile, signature, arguments, extra_fee=300_000, budget_pool=16)
           for _ in range(2)]
    assert got == [(first,), (second,)]

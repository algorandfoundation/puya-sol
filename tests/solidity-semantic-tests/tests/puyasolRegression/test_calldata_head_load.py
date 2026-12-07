"""In-bounds calldataload fast path: constant offsets inside the function's static head read the calldata blob
directly; an offset past it keeps EVM's zero padding. Expectations: solc 0.8.34 on the EVM."""
from framework import as_int

FIXTURE = "puyasolRegression/contracts/calldata_head_load.sol"
A, B = (1 << 255) | 7, 0x1122


def test_calldata_head_load(harness):
    app = harness.compile_and_deploy(FIXTURE, "CalldataHeadLoad")
    x, y, z = harness.call(app, "head(uint256,uint256)", A, B).abi_return
    assert (as_int(x), as_int(y), as_int(z)) == (A, B, 0)
    words = A.to_bytes(32, "big") + B.to_bytes(32, "big")
    want = int.from_bytes(words[0x10:0x30], "big")
    assert as_int(harness.call(app, "misaligned(uint256,uint256)", A, B).abi_return) == want

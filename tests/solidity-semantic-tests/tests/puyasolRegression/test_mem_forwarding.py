"""Memory store-to-load forwarding at constant offsets. Expectations: solc 0.8.34 on the EVM."""
from framework import as_int
from framework.values import keccak256

FIXTURE = "puyasolRegression/contracts/mem_forwarding.sol"
A, B = (1 << 255) | 0x1234, 0xABCDEF << 128


def test_mem_forwarding(harness):
    app = harness.compile_and_deploy(FIXTURE, "MemForwarding")
    r, s = harness.call(app, "same(uint256,uint256)", A, B).abi_return
    assert (as_int(r), as_int(s)) == (A, B)
    # mstore(0x10, b) overwrites the low 16 bytes of word 0x00.
    want = int.from_bytes(A.to_bytes(32, "big")[:16] + B.to_bytes(32, "big")[:16], "big")
    assert as_int(harness.call(app, "overlapped(uint256,uint256)", A, B).abi_return) == want
    data = (7).to_bytes(32, "big")
    assert as_int(harness.call(app, "afterCopy(uint256,byte[])", A, data).abi_return) == 7
    assert as_int(harness.call(app, "branched(uint256,uint256,bool)", A, B, True).abi_return) == B
    assert as_int(harness.call(app, "branched(uint256,uint256,bool)", A, B, False).abi_return) == A


def test_mem_store_runs(harness):
    app = harness.compile_and_deploy(FIXTURE, "MemForwarding")
    h, x = harness.call(app, "run(uint256,uint256,uint256)", A, B, 9).abi_return
    words = A.to_bytes(32, "big") + B.to_bytes(32, "big") + (9).to_bytes(32, "big")
    assert bytes(h) == keccak256(words) and as_int(x) == B
    x, y = harness.call(app, "runReading(uint256)", A).abi_return
    assert as_int(x) == int.from_bytes(keccak256(A.to_bytes(32, "big")), "big") and as_int(y) == A

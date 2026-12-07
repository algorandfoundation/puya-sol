"""A declared object's runtime word (a packed lane, a fixed array element, a struct in a fixed array) goes
through the generic entry into its declared page; an object crossing slot 2^16 reaches hashed pages past it."""
from framework import as_int

FIXTURE = "puyasolRegression/contracts/dense_entry.sol"


def test_dense_entry(harness):
    app = harness.compile_and_deploy(FIXTURE, "DenseEntry")
    for i, v in ((0, 1), (7, 200), (31, 33), (39, 255)):
        harness.call(app, "setPacked(uint256,uint8)", i, v)
    assert [as_int(harness.call(app, "getPacked(uint256)", i).abi_return) for i in (0, 7, 8, 31, 39)] == [1, 200, 0, 33, 255]
    for i in range(6):
        harness.call(app, "setWord(uint256,uint256)", i, (i + 1) << 200)
    assert as_int(harness.call(app, "getWord(uint256)", 5).abi_return) == 6 << 200
    assert as_int(harness.call(app, "sumWords()").abi_return) == 21 << 200
    harness.call(app, "setItem(uint256,uint256,uint128,uint128)", 2, 11, 22, 33)
    assert harness.call(app, "getItem(uint256)", 2).abi_return == [11, 22, 33]
    assert harness.call(app, "getItem(uint256)", 1).abi_return == [0, 0, 0]
    harness.call(app, "setM(uint256,uint256)", 9, 99)
    assert as_int(harness.call(app, "m(uint256)", 9).abi_return) == 99


def test_dense_entry_crossing_object(harness):
    app = harness.compile_and_deploy(FIXTURE, "DenseCross")
    for i, v in ((5, 55), (65540, 77), (69999, 88)):
        harness.call(app, "set(uint256,uint256)", i, v)
    assert [as_int(harness.call(app, "get(uint256)", i).abi_return) for i in (5, 65540, 69999, 6)] == [55, 77, 88, 0]

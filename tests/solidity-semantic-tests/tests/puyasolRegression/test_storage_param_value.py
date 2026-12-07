"""Writes through a contract function's fixed-array/bytes/string storage parameter.

The named layout passed these parameters as values, so `setFa(fa, 7)` left fa[1] at 0 (EVM 7) and
`pushBs(bs)` left bs empty. Slot storage passes slot handles and matches EVM (legacy and via-IR
solc 0.8.34: 7, 1, 1; reads 62).
"""
from framework import as_int

WRITES = "puyasolRegression/contracts/storage_param_writes.sol"
READS = "puyasolRegression/contracts/storage_param_reads.sol"


def test_writes_match_evm(harness):
    app = harness.deploy(harness.compile(WRITES), "StorageParamWrites", extra_funding_microalgos=3_000_000)
    assert [as_int(harness.call(app, f"t{i}()").abi_return) for i in (1, 2, 3)] == [7, 1, 1]


def test_reads(harness):
    app = harness.deploy(harness.compile(READS), "StorageParamReads", extra_funding_microalgos=3_000_000)
    assert as_int(harness.call(app, "t()").abi_return) == 62

"""Storage-pointer rebinds share one lowering (scalar, tuple component, slot handle).

`(r = mb)[1] = 5` on a mapping-typed storage local used to return the holder
assignment as a value that the index discarded, so `r` kept pointing at `ma`
. Legacy and via-IR solc 0.8.34 agree on every value.
"""
from framework import as_int


def test_storage_pointer_rebinds(harness):
    app = harness.deploy(harness.compile("puyasolRegression/contracts/storage_pointer_rebind.sol"),
                         "StoragePointerRebind")

    def call(sig, *args):
        return [as_int(x) for x in harness.call(app, sig, *args).abi_return]

    assert call("mp1()") == [0, 5, 6]
    assert call("mp2(bool)", True) == [0, 8]
    assert call("tup()") == [1, 2, 0]

"""Word mode retains objects that raw Yul reaches across frames."""

from framework import as_int


def test_word_memory(harness):
    app = harness.deploy(harness.compile(
        "puyasolRegression/contracts/memory_scratch_mode.sol"), "MemoryScratchMode")
    for method in ("dynamicNeighbor()", "crossFrame()", "calleeObject()"):
        assert as_int(harness.call(app, method).abi_return) == 7, method
    assert as_int(harness.call(app, "temporary()").abi_return) == 192
    assert as_int(harness.call(app, "largeTemporary()").abi_return) == 5184
    assert as_int(harness.call(app, "calleeEncoded()").abi_return) == 39
    assert as_int(harness.call(app, "boundEncoded()").abi_return) == 199

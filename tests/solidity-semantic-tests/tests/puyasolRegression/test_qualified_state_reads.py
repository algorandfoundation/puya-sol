"""A contract-qualified state variable (`C.x`, `Base.x`) reads the same slot as `x`.

Aggregates used as values (`S memory v = C.s`, `return C.arr`) fell through to a
named-cell read that nothing writes: before the fix, 5 of these 9 calls returned
zeros or empty arrays where legacy solc 0.8.34 on py-evm returns the values below.
"""


def test_qualified_state_reads(harness):
    app = harness.deploy(harness.compile("puyasolRegression/contracts/qualified_state_reads.sol"),
                         "QualifiedStateReads")
    harness.call(app, "set()")

    def call(sig, *args):
        return harness.call(app, sig, *args).abi_return

    assert call("structCopy()") == [1, 2]
    assert call("baseStructCopy()") == [10, 20]
    assert call("dynamicArray()") == [7]
    assert call("fixedArray()") == [3, 4]
    assert call("nestedStruct()") == [[5, 6], 8]
    assert bytes(call("byteString()")) == b"\xab\xcd"
    assert call("mappingPointer(uint256)", 3) == 9
    assert call("arrayLength()") == 1

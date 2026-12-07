"""A push onto a storage array at the largest lengths follows the selected solc pipeline.

solc's IR pipeline (storageArrayPushFunction, storageArrayPushZeroFunction) panics with 0x41 when the old length
is not below 2^64; the legacy pipeline (ArrayUtils::incrementDynamicArraySize) increments and writes the element
at keccak256(slot) + 2^64. The length word is set in assembly, so no allocation is needed: at 2^64 - 1 both
pipelines push (length 2^64, the element at word 2^64 - 1); at 2^64 via-IR reverts and leaves the length and the
word alone, legacy stores length 2^64 + 1 and the element at word 2^64. push(value), push() and push() on an
array of mappings. Expected values are solc's on py-evm (0.8.37, both pipelines).
"""
from framework import as_int

SOURCE = "puyasolRegression/contracts/push_length_rule.sol"
LIMIT = 2**64


def test_push_at_the_length_limit(harness, via_ir):
    app = harness.deploy(harness.compile(SOURCE, via_yul_behavior=via_ir), "PushLength",
                         extra_funding_microalgos=2_000_000)

    def call(sig, *args):
        return harness.call(app, sig, *args, extra_fee=40_000, allow_revert=True)

    for sig, args, maps in (("pushValue(uint256)", (7,), False), ("pushEmpty()", (), False), ("pushMap()", (), True)):
        setter = "setMapsLength(uint256)" if maps else "setLength(uint256)"
        call(setter, LIMIT - 1)
        result = call(sig, *args)
        assert as_int(result.abi_return) == LIMIT
        if sig == "pushValue(uint256)":
            assert as_int(call("dataWord(uint256)", LIMIT - 1).abi_return) == 7

        call(setter, LIMIT)
        result = call(sig, *args)
        if via_ir:
            assert result.reverted, sig
            if not maps:
                assert as_int(call("length()").abi_return) == LIMIT
                assert as_int(call("dataWord(uint256)", LIMIT).abi_return) == 0
        else:
            assert as_int(result.abi_return) == LIMIT + 1
            if sig == "pushValue(uint256)":
                assert as_int(call("dataWord(uint256)", LIMIT).abi_return) == 7

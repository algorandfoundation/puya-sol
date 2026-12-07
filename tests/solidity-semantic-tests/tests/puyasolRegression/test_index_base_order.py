"""`v[(v = w).length - 1]`: solc reads the base of an index access before the index expression runs, so an index
that re-points the base's variable still indexes the old object. A base held as a value was read after the index's
effects (the new object). Expectations measured on solc 0.8.38, both pipelines."""

import pytest

from framework.evm import evm_call

FIXTURE = "puyasolRegression/contracts/index_base_order.sol"

MODES = {
    "via-ir": (True, []),
    "legacy": (False, []),
    "no-promotion": (True, ["--no-memory-promotion"]),
}


@pytest.mark.parametrize("mode", MODES)
def test_index_base_is_read_before_the_index(harness, mode):
    via_ir, extra = MODES[mode]
    app = harness.compile_and_deploy(FIXTURE, contract_name="IndexBaseOrder", via_yul_behavior=via_ir,
                                     extra_args=["--contract-abi", "evm", *extra])
    arrays = ["uint256[]", "uint256[]"]
    holders = ["(uint256[],uint256)", "(uint256[],uint256)"]
    assert evm_call(harness, app, "rebind(uint256[],uint256[])", ([1, 2, 3], [7, 8, 9]), types=arrays) == (3,)
    assert evm_call(harness, app, "field((uint256[],uint256),(uint256[],uint256))",
                    (([1, 2, 3], 0), ([7, 8, 9], 2)), types=holders) == (3,)
    assert evm_call(harness, app, "fieldRepoint((uint256[],uint256),(uint256[],uint256))",
                    (([1, 2, 3], 0), ([7, 8], 2)), types=holders) == (2,)
    assert evm_call(harness, app, "nested(uint256[][],uint256[][])", ([[1, 2, 3]], [[7, 8]]),
                    types=["uint256[][]", "uint256[][]"]) == (2,)
    assert evm_call(harness, app, "byteArray(bytes,bytes)", (b"\x01\x02\x03", b"\x07\x08"),
                    types=["bytes", "bytes"], returns=("bytes1",)) == (b"\x02",)
    assert evm_call(harness, app, "fixedArray(uint256[3],uint256[3])", ([10, 20, 30], [2, 8, 9]),
                    types=["uint256[3]", "uint256[3]"]) == (30,)
    assert evm_call(harness, app, "writeOld(uint256[],uint256[])", ([1, 2, 3], [7, 8, 9]), types=arrays,
                    returns=("uint256",) * 3) == (77, 9, 9)
    assert evm_call(harness, app, "elementWrite(uint256[])", ([5, 6, 7],), types=["uint256[]"]) == (2,)
    # The legacy pipeline evaluates the right operand of `+` first (7 + 7); via-IR the left one (1 + 7).
    assert evm_call(harness, app, "sum(uint256[],uint256[])", ([1, 2, 3], [7, 8, 9]), types=arrays) == (
        (8,) if via_ir else (14,))

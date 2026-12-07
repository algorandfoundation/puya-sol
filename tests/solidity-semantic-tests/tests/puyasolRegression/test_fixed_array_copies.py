"""An assignment between two fixed storage arrays copies as solc's does, at any length.

solc copies element by element: a wider element type converts each element (a signed one extends its sign), a
shorter source leaves the destination's tail zero, and an array assigned to itself keeps its values. Three emitters
of their own unrolled these assignments one statement per element and stopped compiling at 65 elements ("converting
array copy exceeds the 64-element unroll capacity"): `uint16[70] = uint8[70]`, an array of 70 structs, and a
converting copy of any length above that. The assignments now take the general storage copy, which converts an
element as it copies it. `overOneValue` copies 130 `uint136` into `uint256`: the source does not fit one AVM value,
so it goes element by element in a loop, as does a converting copy into a dynamic array, whose old elements past
the new length are zeroed. Results are solc 0.8.38's on py-evm, the same under both of its code generators; the
calls run in the order of the table (`dynamicIntoDynamic` reads what `signExtended` stored).
"""
from framework.evm import evm_call

SOURCE = "puyasolRegression/contracts/evm/fixed_array_copies.sol"
CALLS = (  # function, its results' types, the values
    ("sameWords", ("uint256",) * 3, (11, 0, 77)),
    ("widened", ("uint16",) * 4, (1, 0, 200, 255)),
    ("signExtended", ("int16",) * 3, (-1, -128, 127)),
    ("structs", ("uint128",) * 4, (2, 0, 3, 4)),
    ("shorterSource", ("uint16",) * 4, (4, 6, 0, 0)),
    ("overOneValue", ("uint256",) * 4, (1, 0, 2**136 - 1, 3)),
    ("intoDynamic", ("uint256", "uint16", "uint16", "uint16"), (70, 9, 250, 0)),
    ("dynamicIntoDynamic", ("uint256", "uint16", "uint16", "int16", "int16"), (2, 3, 254, -7, 127)),
    ("selfCopy", ("uint256",) * 2, (1, 3)),
)


def test_fixed_storage_array_assignments(harness, via_ir):
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", "evm"],
                                ensure_budget={"overOneValue": 150_000, "widened": 40_000, "signExtended": 40_000,
                                               "structs": 40_000, "intoDynamic": 150_000,
                                               "dynamicIntoDynamic": 100_000})
    app = harness.deploy(artifacts, "FixedArrayCopies")
    wrong = []
    for function, returns, expected in CALLS:
        for run in ("first", "second"):  # the second call starts from the first one's copy
            got = evm_call(harness, app, function + "()", (), returns, extra_fee=600_000, budget_pool=16)
            if got != expected:
                wrong.append((function, run, got, expected))
    assert not wrong, "\n".join(map(repr, wrong))

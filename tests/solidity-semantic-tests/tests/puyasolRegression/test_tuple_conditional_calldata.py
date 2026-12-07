"""A conditional between two tuples with a component in calldata.

`(uint256 x, bytes memory r) = c ? (uint256(0), data[1:]) : (uint256(1), data[2:]);` with `bytes calldata data`.
The conditional's result was typed with the calldata component as a calldata reference (offset, length, data),
whatever its branches held. A function keeps the coordinates of its calldata only when something reads them
(inline assembly, a lazily read parameter); elsewhere its calldata is decoded and both branches hold a value, so
the result's type and its branches disagreed and Puya refused the program ("Tuple type mismatch"). The component
is now carried as its branches hold it: a reference when both are references, a value when both are values.

Before the fix 9 of the 12 functions of the fixture do not compile, on both ABI profiles, both pipelines and
with `--no-memory-promotion`: a declaration, whole parameters, a calldata target, array slices, an assignment, a
conditional inside a branch, three components, structs, a tuple inside the tuple. The `return` form and the two
functions whose assembly reads a coordinate compiled already. Expected values are solc 0.8.38's on py-evm, the
same on both pipelines.
"""

SOURCE = "puyasolRegression/contracts/tuple_conditional_calldata.sol"
CASES = (  # signature, arguments, result types, solc's values
    ("declared(bytes,bool)", [bytes.fromhex("0102030405"), True], ('uint256', 'uint256', 'bytes32'), [0, 4, 0x27e95e6959b7ef1f5bb01e70e92d2fcd324aa43aed431ba127d40cf934463ee0]),
    ("wholeParameters(bytes,bytes,bool)", [bytes.fromhex("0102030405"), bytes.fromhex("0a0b"), True], ('uint256', 'bytes32'), [0, 0x7d87c5ea75f7378bb701e404c50639161af3eff66293e9f375b5f17eb50476f4]),
    ("calldataTarget(bytes,bool)", [bytes.fromhex("0102030405"), True], ('uint256', 'uint256', 'bytes1'), [0, 4, 2]),
    ("arraySlices(uint256[],bool)", [[10, 20, 30, 40], True], ('uint256', 'uint256', 'uint256'), [0, 3, 20]),
    ("assigned(bytes,bool)", [bytes.fromhex("0102030405"), True], ('uint256', 'uint256', 'bytes32'), [0, 4, 0x27e95e6959b7ef1f5bb01e70e92d2fcd324aa43aed431ba127d40cf934463ee0]),
    ("returned(bytes,bool)", [bytes.fromhex("0102030405"), True], ('uint256', 'bytes'), [0, bytes.fromhex("02030405")]),
    ("nestedConditional(bytes,bool,bool)", [bytes.fromhex("0102030405"), True, True], ('uint256', 'uint256'), [0, 4]),
    ("nestedConditional(bytes,bool,bool)", [bytes.fromhex("0102030405"), True, False], ('uint256', 'uint256'), [0, 2]),
    ("threeComponents(bytes,string,bool)", [bytes.fromhex("0102030405"), 'hello', True], ('uint256', 'bytes32', 'bytes32'), [0, 0x27e95e6959b7ef1f5bb01e70e92d2fcd324aa43aed431ba127d40cf934463ee0, 0x1c8aff950685c2ed4bc3174f3472287b56d9517b9c948127319a09a7a36deac8]),
    ("structs((uint256,uint256),(uint256,uint256),bool)", [[1, 2], [3, 4], True], ('uint256', 'uint256', 'uint256'), [0, 1, 2]),
    ("innerTuple(bytes,bool)", [bytes.fromhex("0102030405"), True], ('uint256', 'uint256', 'uint256'), [0, 5, 4]),
    ("withCoordinates(bytes,bool)", [bytes.fromhex("0102030405"), True], ('uint256', 'uint256', 'bytes1'), [0, 4, 2]),
    ("withCoordinatesToMemory(bytes,bool)", [bytes.fromhex("0102030405"), True], ('uint256', 'uint256', 'bytes32'), [5, 4, 0x27e95e6959b7ef1f5bb01e70e92d2fcd324aa43aed431ba127d40cf934463ee0]),
    ("declared(bytes,bool)", [bytes.fromhex("0102030405"), False], ('uint256', 'uint256', 'bytes32'), [1, 3, 0xfe60c754eeb6f4271f086228744a2bb133832435a98f1d79b65583db7d2e406b]),
    ("wholeParameters(bytes,bytes,bool)", [bytes.fromhex("0102030405"), bytes.fromhex("0a0b"), False], ('uint256', 'bytes32'), [1, 0xc0627847d0a456f8c99e0b0d469e3592b0dde7267ab4b2c7b898378ea351a5db]),
    ("calldataTarget(bytes,bool)", [bytes.fromhex("0102030405"), False], ('uint256', 'uint256', 'bytes1'), [1, 3, 3]),
    ("arraySlices(uint256[],bool)", [[10, 20, 30, 40], False], ('uint256', 'uint256', 'uint256'), [1, 2, 30]),
    ("assigned(bytes,bool)", [bytes.fromhex("0102030405"), False], ('uint256', 'uint256', 'bytes32'), [1, 3, 0xfe60c754eeb6f4271f086228744a2bb133832435a98f1d79b65583db7d2e406b]),
    ("returned(bytes,bool)", [bytes.fromhex("0102030405"), False], ('uint256', 'bytes'), [1, bytes.fromhex("030405")]),
    ("nestedConditional(bytes,bool,bool)", [bytes.fromhex("0102030405"), False, True], ('uint256', 'uint256'), [1, 3]),
    ("nestedConditional(bytes,bool,bool)", [bytes.fromhex("0102030405"), False, False], ('uint256', 'uint256'), [1, 3]),
    ("threeComponents(bytes,string,bool)", [bytes.fromhex("0102030405"), 'hello', False], ('uint256', 'bytes32', 'bytes32'), [1, 0x7d87c5ea75f7378bb701e404c50639161af3eff66293e9f375b5f17eb50476f4, 0x1c8aff950685c2ed4bc3174f3472287b56d9517b9c948127319a09a7a36deac8]),
    ("structs((uint256,uint256),(uint256,uint256),bool)", [[1, 2], [3, 4], False], ('uint256', 'uint256', 'uint256'), [1, 3, 4]),
    ("innerTuple(bytes,bool)", [bytes.fromhex("0102030405"), False], ('uint256', 'uint256', 'uint256'), [1, 6, 3]),
    ("withCoordinates(bytes,bool)", [bytes.fromhex("0102030405"), False], ('uint256', 'uint256', 'bytes1'), [1, 3, 3]),
    ("withCoordinatesToMemory(bytes,bool)", [bytes.fromhex("0102030405"), False], ('uint256', 'uint256', 'bytes32'), [6, 3, 0xfe60c754eeb6f4271f086228744a2bb133832435a98f1d79b65583db7d2e406b]),
)


def test_tuple_conditional_with_a_calldata_component(harness, via_ir, profile, call_values):
    artifact = harness.compile(SOURCE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    app = harness.deploy(artifact, "TupleConditionalCalldata")
    wrong = []
    for signature, arguments, kinds, expected in CASES:
        got = call_values(app, signature, arguments, kinds)
        if got != expected:
            wrong.append((signature, arguments, got, expected))
    assert not wrong, wrong

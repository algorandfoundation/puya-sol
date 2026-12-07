"""Calls under the EVM ABI whose calldata ends before the parameters do, or carries a dirty word. solc decodes every
parameter when the function is entered, whether or not the function reads it, so each such call reverts.
Expectations: solc 0.8.38 on an EVM, via-IR and legacy."""
from framework.dual import compile_app
from framework.evm import replay_expectation_lines

CALLDATA_SHORTER_THAN_PARAMETERS = (  # signature, calldata, returned (None: reverts)
    ("used(uint256)", (), None),  # no arguments
    ("used(uint256)", (bytes(31),), None),  # 31 bytes
    ("unusedBool(bool)", (), None),  # no arguments
    ("unusedBool(bool)", (bytes(31),), None),  # 31 bytes
    ("unusedNarrow(uint8)", (), None),  # no arguments
    ("unusedNarrow(uint8)", (bytes(31),), None),  # 31 bytes
    ("unusedAddress(address)", (), None),  # no arguments
    ("unusedAddress(address)", (bytes(31),), None),  # 31 bytes
    ("unusedBytes(bytes)", (), None),  # no arguments
    ("unusedBytes(bytes)", (bytes(31),), None),  # 31 bytes
    ("unusedBytesMemory(bytes)", (), None),  # no arguments
    ("unusedBytesMemory(bytes)", (bytes(31),), None),  # 31 bytes
    ("unusedFixed(uint256[2])", (), None),  # no arguments
    ("unusedFixed(uint256[2])", (bytes(31),), None),  # 31 bytes
    ("firstUnused(uint256,uint256)", (7,), None),  # one word
    ("secondUnused(uint256,uint256)", (7, 8), (7,)),  # two words
    ("unusedBool(bool)", (2,), None),  # dirty word
    ("unusedNarrow(uint8)", (256,), None),  # dirty word
    ("unusedAddress(address)", (2**160,), None),  # dirty word
    ("unusedBytes(bytes)", (64,), None),  # offset past the end
    ("unusedBytes(bytes)", (32, 5), None),  # length past the end
    ("unusedBytesMemory(bytes)", (32, 5), None),  # length past the end
    ("unusedFixed(uint256[2])", (1,), None),  # one word
    ("unused(uint256)", (5,), (2,)),  # canonical
    ("noParameters()", (5,), (11,)),  # with data
)

CALLDATA_SHORTER_THAN_UNREAD_PARAMETERS = (  # signature, calldata, returned (None: reverts)
    ("unnamed(uint256)", (), None),  # no arguments
    ("unnamed(uint256)", (bytes(31),), None),  # 31 bytes
    ("unused(uint256)", (), None),  # no arguments
    ("unused(uint256)", (bytes(31),), None),  # 31 bytes
    ("unusedStruct((uint256,uint256))", (), None),  # no arguments
    ("unusedStruct((uint256,uint256))", (bytes(31),), None),  # 31 bytes
    ("unusedPublic(uint256)", (), None),  # no arguments
    ("unusedPublic(uint256)", (bytes(31),), None),  # 31 bytes
    ("secondUnused(uint256,uint256)", (7,), None),  # one word
    ("unusedStruct((uint256,uint256))", (1,), None),  # one word
)


def test_calldata_shorter_than_parameters(harness, via_ir):
    """The missing or dirty part belongs to a parameter the function reads, or to one whose type has invalid values
    or a tail (bool, uint8, address, bytes, a fixed array)."""
    artifact = compile_app(harness, "evm/calldata_shorter_than_parameters", via_ir, "evm")
    app = harness.deploy(artifact, "CalldataShorterThanParameters")
    replay_expectation_lines(harness, app, CALLDATA_SHORTER_THAN_PARAMETERS)


def test_calldata_shorter_than_unread_parameters(harness, via_ir):
    """The missing part belongs to a parameter the function never reads and whose every word is valid: a uint256,
    named or not, of an external or a public function, the second of two, or a struct of two uint256 in calldata."""
    artifact = compile_app(harness, "evm/calldata_shorter_than_parameters", via_ir, "evm")
    app = harness.deploy(artifact, "CalldataShorterThanParameters")
    replay_expectation_lines(harness, app, CALLDATA_SHORTER_THAN_UNREAD_PARAMETERS)

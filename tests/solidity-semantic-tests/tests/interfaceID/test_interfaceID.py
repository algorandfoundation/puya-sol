"""Tests for the interfaceID category."""

from framework import as_int, arc4_selector

def _xor4(a: bytes, b: bytes) -> bytes:
    return bytes(x ^ y for x, y in zip(a, b))

# docs/src/content/docs/evm/, "Selectors and interface IDs (ARC4 profile)": ERC-165 IDs
# are XORs of ARC-4 selectors (keccak on EVM); type(I).interfaceId and
# f.selector agree on-chain.
ERC165_ID = arc4_selector("supportsInterface(byte[4])bool")
SIMPSON_ID = _xor4(arc4_selector("is2D()bool"), arc4_selector("skinColor()string"))
# ARC-4 signatures spell int256 parameters as uint256.
HELLO_SEL = arc4_selector("hello()void")
WORLD_SEL = arc4_selector("world(uint256)void")
HELLO_WORLD_ID = _xor4(HELLO_SEL, WORLD_SEL)
OTHER_SEL = arc4_selector("other()void")
def _not_an_id(idb: bytes) -> bytes:
    return bytes([idb[0] ^ 0x07]) + idb[1:]


def test_homer(harness):
    app = harness.compile_and_deploy("interfaceID/contracts/homer.sol")
    r = harness.call(app, "supportsInterface(bytes4)", _not_an_id(ERC165_ID))
    assert bool(as_int(r.abi_return)) is False
    r = harness.call(app, "supportsInterface(bytes4)", ERC165_ID)
    assert bool(as_int(r.abi_return)) is True
    r = harness.call(app, "supportsInterface(bytes4)", SIMPSON_ID)
    assert bool(as_int(r.abi_return)) is True
    r = harness.call(app, "supportsInterface(bytes4)", _not_an_id(SIMPSON_ID))
    assert bool(as_int(r.abi_return)) is False

def test_homer_interfaceId(harness):
    app = harness.compile_and_deploy("interfaceID/contracts/homer_interfaceId.sol")
    r = harness.call(app, "supportsInterface(bytes4)", _not_an_id(ERC165_ID))
    assert bool(as_int(r.abi_return)) is False
    r = harness.call(app, "supportsInterface(bytes4)", ERC165_ID)
    assert bool(as_int(r.abi_return)) is True
    r = harness.call(app, "supportsInterface(bytes4)", SIMPSON_ID)
    assert bool(as_int(r.abi_return)) is True
    r = harness.call(app, "supportsInterface(bytes4)", _not_an_id(SIMPSON_ID))
    assert bool(as_int(r.abi_return)) is False

def test_interfaceId_events(harness):
    app = harness.compile_and_deploy("interfaceID/contracts/interfaceId_events.sol")
    # hello_world() -> left(0xc6be8b58)
    r = harness.call(app, "hello_world()")
    assert bytes(r.abi_return) == HELLO_WORLD_ID
    # hello_world_with_event() -> left(0xc6be8b58)
    r = harness.call(app, "hello_world_with_event()")
    assert bytes(r.abi_return) == HELLO_WORLD_ID

def test_interfaces(harness):
    app = harness.compile_and_deploy("interfaceID/contracts/interfaces.sol")
    # hello() -> left(0x19ff1d21)
    r = harness.call(app, "hello()")
    assert bytes(r.abi_return) == HELLO_SEL
    # world() -> left(0xdf419679)
    r = harness.call(app, "world()")
    assert bytes(r.abi_return) == WORLD_SEL
    # ERC165_interfaceId() -> left(0x01ffc9a7)
    r = harness.call(app, "ERC165_interfaceId()")
    assert bytes(r.abi_return) == ERC165_ID
    # hello_world() -> left(0xc6be8b58)
    r = harness.call(app, "hello_world()")
    assert bytes(r.abi_return) == bytes.fromhex("c6be8b58")
    # hello_world_interfaceId() -> left(0xc6be8b58)
    r = harness.call(app, "hello_world_interfaceId()")
    assert bytes(r.abi_return) == HELLO_WORLD_ID
    # ghello_world_interfaceId() -> left(0xc6be8b58)
    r = harness.call(app, "ghello_world_interfaceId()")
    assert bytes(r.abi_return) == HELLO_WORLD_ID
    # other() -> left(0x85295877)
    r = harness.call(app, "other()")
    assert bytes(r.abi_return) == OTHER_SEL
    # hello_world_derived_interfaceId() -> left(0x85295877)
    r = harness.call(app, "hello_world_derived_interfaceId()")
    assert bytes(r.abi_return) == OTHER_SEL

def test_lisa(harness):
    app = harness.compile_and_deploy("interfaceID/contracts/lisa.sol")
    r = harness.call(app, "supportsInterface(bytes4)", _not_an_id(ERC165_ID))
    assert bool(as_int(r.abi_return)) is False
    r = harness.call(app, "supportsInterface(bytes4)", ERC165_ID)
    assert bool(as_int(r.abi_return)) is True
    r = harness.call(app, "supportsInterface(bytes4)", SIMPSON_ID)
    assert bool(as_int(r.abi_return)) is True
    r = harness.call(app, "supportsInterface(bytes4)", _not_an_id(SIMPSON_ID))
    assert bool(as_int(r.abi_return)) is False

def test_lisa_interfaceId(harness):
    app = harness.compile_and_deploy("interfaceID/contracts/lisa_interfaceId.sol")
    r = harness.call(app, "supportsInterface(bytes4)", _not_an_id(ERC165_ID))
    assert bool(as_int(r.abi_return)) is False
    r = harness.call(app, "supportsInterface(bytes4)", ERC165_ID)
    assert bool(as_int(r.abi_return)) is True
    r = harness.call(app, "supportsInterface(bytes4)", SIMPSON_ID)
    assert bool(as_int(r.abi_return)) is True
    r = harness.call(app, "supportsInterface(bytes4)", _not_an_id(SIMPSON_ID))
    assert bool(as_int(r.abi_return)) is False

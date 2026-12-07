"""EIP-1967 slots and proxy-named source bodies keep their source semantics.

There are no proxy-specific native-update folds (the old
`--proxy-adaptation`): these pin that the 1967 coordinates are ordinary
storage and the OZ names ordinary code.
"""

from algosdk.encoding import decode_address

from framework import as_int


def _addr_bytes(abi_return):
    """abi_return of an `address` normalized to its 32 raw bytes."""
    if isinstance(abi_return, str):
        return decode_address(abi_return)
    return bytes(abi_return)[-32:]


def test_erc1967_slots_are_ordinary_storage(harness):
    """All three EIP-1967 coordinates keep ordinary storage semantics."""
    artifacts = harness.compile(
        "puyasolRegression/contracts/erc1967_impl.sol")
    app = harness.deploy(artifacts, "Erc1967Impl")
    for method in ("admin()", "implementation()", "beacon()"):
        assert as_int(harness.call(app, method).abi_return) == 0

    owner = harness.localnet.account
    harness.call(app, "initAdmin(address)", owner.address)
    harness.call(app, "upgradeTo(address)", owner.address)
    harness.call(app, "setBeacon(address)", owner.address)
    for method in ("admin()", "implementation()", "beacon()"):
        assert _addr_bytes(harness.call(app, method).abi_return) == decode_address(owner.address)
    harness.call(app, "setValue(uint256)", 41)
    assert as_int(harness.call(app, "rawValue()").abi_return) == 41


def test_proxy_named_bodies_are_ordinary(harness):
    """UUPS/Proxy/ERC1967Utils names must not trigger source-body replacement."""
    artifacts = harness.compile(
        "puyasolRegression/contracts/proxy_named_bodies.sol")
    app = harness.deploy(artifacts, "ProxyNamedBodies")
    assert as_int(harness.call(app, "check()").abi_return) == 3
    assert as_int(harness.call(app, "delegatedValue()").abi_return) == 37
    assert tuple(as_int(value) for value in harness.call(app, "libraryValues()").abi_return) == (17, 23, 29)
    harness.call(app, "upgradeToAndCall(address,bytes)", harness.localnet.account.address, b"")
    assert as_int(harness.call(app, "count()").abi_return) == 31

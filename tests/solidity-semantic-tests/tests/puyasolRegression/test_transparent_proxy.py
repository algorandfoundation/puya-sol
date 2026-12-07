"""OZ v5 transparent proxy unit under `--delegatable`.

The `--proxy-adaptation` folds that used to make this unit compile are
gone; `--delegatable` runs the proxies' delegatecall itself.
"""

from framework import as_int
from framework.revert import Check


def test_transparent_proxy_unit_compiles_and_impl_runs(harness):
    """puyasolRegression/contracts/transparent_proxy_unit.sol — flattened
    OZ v5 transparent closure (Proxy/ERC1967Proxy/TransparentUpgradeableProxy/
    ProxyAdmin) + implementation + factory, all in one unit."""
    artifacts = harness.compile(
        "puyasolRegression/contracts/transparent_proxy_unit.sol",
        extra_args=["--delegatable", "--delegate-calls", "--allow-divergence", "gasleft"])
    # Every contract of the trio must have compiled to a deployable artifact.
    for name in ("TranspImpl", "TranspFactory", "ProxyAdmin",
                 "TransparentUpgradeableProxy", "ERC1967Proxy"):
        assert name in artifacts.by_contract, name

    # The implementation is an ordinary contract and runs.
    app = harness.deploy(artifacts, "TranspImpl")
    harness.call(app, "setValue(uint256)", 41)
    assert as_int(harness.call(app, "value()").abi_return) == 41

    # A proxy whose implementation has no code reverts in its constructor,
    # as on EVM (ERC1967InvalidImplementation).
    factory = harness.deploy(artifacts, "TranspFactory")
    harness.call(
        factory, "deployProxy(address,address)",
        harness.localnet.account.address, harness.localnet.account.address,
        extra_fee=20_000, expect_revert=Check('ERC1967InvalidImplementation'))

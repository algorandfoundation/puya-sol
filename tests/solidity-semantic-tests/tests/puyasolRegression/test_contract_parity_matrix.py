"""contract/ semantics matrix vs solc — oracle answers pinned 2026-09-02 on
solc 0.8.28 + py-evm:

  DerivedOrder ctor log: [1, 11, 2, 10, 3, 600] — base ctor bodies run
    most-base-first (BaseA(11) before BaseB(10) before Derived), and EVERY
    state initializer has run before the derived body (a+b+d == 600).
  SideEffectArgs ctor log: [8, 7], seen == 23 — LEGACY evaluates the RIGHT
    operand of `bump(7) + bump(8)*2` first; via-IR (0.8.34) logs [7, 8].
  Getter shapes: mapping-of-struct getter returns ONLY value members
    (x, y) — array/mapping members dropped; fixed array getter is indexed;
    nested mapping getter takes both keys.
"""

import pytest

SOURCE = "puyasolRegression/contracts/contract_parity_matrix.sol"


def _log(harness, app):
    n = harness.call(app, "logLen()", extra_fee=10_000).abi_return
    return [harness.call(app, "logAt(uint256)", i, extra_fee=10_000).abi_return
            for i in range(n)]


def test_ctor_order_across_inheritance(harness):
    artifacts = harness.compile(SOURCE)
    app = harness.deploy(artifacts, "DerivedOrder")
    assert _log(harness, app) == [1, 11, 2, 10, 3, 600]


PIPELINES = [pytest.param(True, id="via-ir"), pytest.param(False, id="legacy")]


@pytest.mark.parametrize("via_ir", PIPELINES)
def test_ctor_arg_evaluation_order(harness, via_ir):
    """Oracle (solc 0.8.34): legacy evaluates constructor arguments right to left ([8, 7]), via-IR left to right."""
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir)
    app = harness.deploy(artifacts, "SideEffectArgs")
    assert _log(harness, app) == ([7, 8] if via_ir else [8, 7])
    assert harness.call(app, "seen()", extra_fee=10_000).abi_return == 23


@pytest.mark.parametrize("via_ir", PIPELINES)
def test_virtual_from_base_ctor_initializers(harness, via_ir):
    """Oracle (solc 0.8.34): legacy runs ALL initializers before ANY ctor body, so the override called
    from the base ctor sees v == 42 ([47]); via-IR initializes per contract, so it sees 0 ([5])."""
    artifacts = harness.compile(SOURCE, via_yul_behavior=via_ir)
    app = harness.deploy(artifacts, "VDerived")
    assert _log(harness, app) == ([5] if via_ir else [47])
    assert harness.call(app, "f()", extra_fee=10_000).abi_return == 47


def test_getter_shapes(harness):
    artifacts = harness.compile(SOURCE)
    app = harness.deploy(artifacts, "GetterShapes")
    r = harness.call(app, "items(uint256)", 5, extra_fee=10_000)
    assert list(r.abi_return) == [41, 42]
    assert harness.call(app, "fixedArr(uint256)", 1,
                        extra_fee=10_000).abi_return == 7
    assert harness.call(app, "nested(uint256,bool)", 9, True,
                        extra_fee=10_000).abi_return == 77

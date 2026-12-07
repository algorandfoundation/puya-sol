"""Storage-array push when __postInit never ran.

A proxy-runtime replay deploys the implementation and replays the proxy's
initialize() from history, so the deferred constructor is skipped — and with
it the eager box_create for every top-level dynamic array. The resize has to
materialise its own root box; without that the read asserts "box exists"
(seen on Privacy Pools' Entrypoint.updateRoot).
"""
import pytest
from framework.dual import call_return

SOURCE = "puyasolRegression/contracts/deferred_ctor_array_push.sol"
CID = "Qm" + "a" * 44          # 46 bytes: inside the real contract's 32..64 bound


@pytest.fixture
def deferred(harness):
    artifacts = harness.compile(SOURCE)
    return harness.deploy(artifacts, "DeferredCtorPush", skip_postinit=True)


def test_struct_array_push_creates_its_box(harness, deferred):
    assert call_return(harness, deferred, "updateRoot(uint256,string)", 7, CID) == 0
    assert call_return(harness, deferred, "latestRoot()") == 7


def test_value_array_push_creates_its_box(harness, deferred):
    call_return(harness, deferred, "pushNum(uint256)", 41)
    call_return(harness, deferred, "pushNum(uint256)", 42)
    assert call_return(harness, deferred, "numsLength()") == 2


def test_push_still_works_after_normal_deploy(harness):
    app = harness.compile_and_deploy(SOURCE, "DeferredCtorPush")
    assert call_return(harness, app, "updateRoot(uint256,string)", 9, CID) == 0
    assert call_return(harness, app, "latestRoot()") == 9

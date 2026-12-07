"""What code the constructor reaches sees while it runs.

Expectations are legacy and via-IR solc 0.8.34 on py-evm (they agree): CtorCodeMeta h = hDirect =
keccak256(""), n = nDirect = 0, nowLen 1; CtorData lenInCtor 0, sigInCtor 0, lenDirect 0,
hashInCtor keccak256("").
"""
import pytest
from Crypto.Hash import keccak
from framework.dual import compile_app, invoke

SOURCE = "constructor_code_view"  # puyasolRegression/contracts/<SOURCE>.sol
PROFILES = pytest.mark.parametrize("profile", ["arc4", "evm"])
EMPTY_HASH = int.from_bytes(keccak.new(digest_bits=256, data=b"").digest(), "big")


@PROFILES
def test_constructor_reached_code_metadata_is_empty(harness, profile):
    """Self has no code while its constructor runs, also in functions it calls."""
    app = harness.deploy(compile_app(harness, SOURCE, None, profile), "CtorCodeMeta", postinit_inner_txns=8)
    get = lambda sig, kind="uint256": invoke(harness, app, profile, sig, (), [kind])[0]
    assert get("h()", "bytes32") == EMPTY_HASH.to_bytes(32, "big")
    assert get("hDirect()", "bytes32") == EMPTY_HASH.to_bytes(32, "big")
    assert (get("n()"), get("nDirect()")) == (0, 0)
    assert get("nowLen()") == 1
    assert get("nowHashed()", "bool") == 1


@PROFILES
def test_constructor_reached_message_data_is_empty(harness, profile):
    """No calldata while the constructor runs (not __postInit's), also in modifiers and
    functions it calls; runtime reads are unchanged."""
    app = harness.deploy(compile_app(harness, SOURCE, None, profile), "CtorData", ctor_args=[5])
    get = lambda sig, kind="uint256": invoke(harness, app, profile, sig, (), [kind])[0]
    assert get("lenInCtor()") == 0
    assert get("sigInCtor()", "bytes4") == bytes(4)
    assert get("lenDirect()") == 0
    assert get("hashInCtor()", "bytes32") == EMPTY_HASH.to_bytes(32, "big")
    assert get("sigNow()", "bool") == 1
    assert invoke(harness, app, profile, "lenNow(uint256)", [7])[0] > 0

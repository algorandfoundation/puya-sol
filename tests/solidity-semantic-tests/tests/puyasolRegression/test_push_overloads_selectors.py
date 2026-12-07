"""A nested push in an assignment, overloads over user-defined value types, a getter that overrides one overload,
and `abi.encodeWithSelector` calldata. Expectations are solc 0.8.34 legacy and via-IR on py-evm (they agree).

NestedPushAssignment: t (2,5,6); plain (3,2,9); nestedBytes (2,0x0a,0x0b); structMember (1,7), called in this order.
GetterOverride: x() 42, x(5) 12.
UdvtOverloads: f(uint8) 3 -> 4, f(uint64) 3 -> 5, g(int256) -3 -> -4, g(uint256) 3 -> 4.
SelectorProbe: s1 true, s2 (100,100), h3 true, viaSelector/viaCall(5) 6, viaVariableAddress true, sameBytes true,
selfSelector (true, 42).
"""
import pytest
from framework.dual import invoke
from framework.compile import CompileError

SOURCE = "puyasolRegression/contracts/{}.sol"
PROFILES = pytest.mark.parametrize("profile", ["arc4", "evm"])
VIA_IR = pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])


def compiled(harness, unit, profile, via_ir=False, routes=False):
    return harness.compile(SOURCE.format(unit), via_yul_behavior=via_ir, extra_args=["--contract-abi", profile]
                           + (["--evm-calldata-routes"] if routes else []))


@VIA_IR
@PROFILES
def test_nested_push_assignment(harness, profile, via_ir):
    """`aa.push().push() = v` assigns v to the inner array's new element, not the outer push."""
    app = harness.deploy(compiled(harness, "nested_push_assignment", profile, via_ir), "NestedPushAssignment")
    get = lambda sig, kinds: invoke(harness, app, profile, sig, (), kinds)
    assert get("t()", ["uint256"] * 3) == (2, 5, 6)
    assert get("plain()", ["uint256"] * 3) == (3, 2, 9)
    assert get("nestedBytes()", ["uint256", "bytes1", "bytes1"]) == (2, b"\x0a", b"\x0b")
    assert get("structMember()", ["uint256"] * 2) == (1, 7)


@PROFILES
def test_public_variable_overrides_one_overload(harness, profile):
    """`uint public override x` replaces the base x(), next to the inherited x(uint256)."""
    app = harness.deploy(compiled(harness, "getter_overrides_overload", profile), "GetterOverride")
    assert invoke(harness, app, profile, "x()") == (42,)
    assert invoke(harness, app, profile, "x(uint256)", [5]) == (12,)


def test_arc4_signature_collision_diagnostic(harness):
    """ARC-4 publishes uint8/uint64, int256/uint256 and UDVTs over one type with one signature."""
    with pytest.raises(CompileError) as error:
        compiled(harness, "udvt_overloads", "arc4")
    message = error.value.stdout + error.value.stderr
    for pair, signature in ((("f(uint8)", "f(uint64)"), "f(uint64)uint256"),
                            (("g(int256)", "g(uint256)"), "g(uint256)uint256"),
                            (("h(UD60x18)", "h(SD59x18)"), "h(uint256)uint256")):
        assert f"`{pair[0]}` and `{pair[1]}` of contract `UdvtOverloads` share the ARC-4 method " \
               f"signature `{signature}`" in message
    assert "--contract-abi evm" in message
    assert "duplicate ARC-4 method signatures" not in message


def test_evm_profile_keeps_overloads(harness):
    artifacts = compiled(harness, "udvt_overloads", "evm")
    app = harness.deploy(artifacts, "UdvtOverloads")
    assert invoke(harness, app, "evm", "f(uint8)", [3]) == (4,)
    assert invoke(harness, app, "evm", "f(uint64)", [3]) == (5,)
    assert invoke(harness, app, "evm", "g(int256)", [-3], ["int256"]) == (-4,)
    assert invoke(harness, app, "evm", "g(uint256)", [3]) == (4,)


def selector_app(harness, mode):
    profile = "evm" if mode == "evm" else "arc4"
    artifacts = compiled(harness, "encode_with_selector_calldata", profile, routes=mode == "arc4-routes")
    app = harness.deploy(artifacts, "SelectorProbe", fund_wei=30_000_000)
    sink = harness.deploy(artifacts, "SelectorSink", fund_wei=30_000_000)
    return profile, app, sink.app_id.to_bytes(32, "big")


@pytest.mark.parametrize("mode", ["arc4", "arc4-routes", "evm"])
def test_encode_with_selector_is_evm_calldata(harness, mode):
    """abi.encodeWithSelector(X.f.selector, ...) carries solc's selector, as abi.encodeCall does:
    through an opaque `.call(data)` native ARC-4 routes reject it (it used to run them on an EVM
    ABI body, fail-open for `address`), EVM calldata routes serve it."""
    profile, app, address = selector_app(harness, mode)
    native = mode == "arc4"
    call = lambda sig, args, kinds=("uint256",): invoke(harness, app, profile, sig, args, kinds, reverts=native)
    for name in ("viaSelector", "viaCall"):
        assert call(name + "(address,uint256)", [address, 5]) == (None if native else (6,))
    assert call("h3(address)", [address], ["bool"]) == (None if native else (True,))
    # An ABI address word is the whole account under algorand addresses, so the account
    # round-trips through the EVM calldata routes too.
    assert call("s1(address)", [address], ["bool"]) == (None if native else (True,))
    assert call("s2(address)", [address], ["uint256"] * 2) == (None if native else (100, 100))
    assert invoke(harness, app, profile, "sameBytes()", returns=["bool"]) == (True,)
    # The self-call copy takes EVM calldata in every mode.
    assert invoke(harness, app, profile, "selfSelector()", returns=["bool", "bytes"]) == (
        True, (42).to_bytes(32, "big"))


def test_selector_value_keeps_its_arc4_head(harness):
    """Documented (evm/ other entries): an ARC-4 `.selector` that reaches the payload through a variable keeps its
    ARC-4 head, so the native route runs on the EVM ABI body. One `address` argument is one 32-byte word, the whole
    account: the call returns true, as on EVM."""
    profile, app, address = selector_app(harness, "arc4")
    assert invoke(harness, app, profile, "viaVariableAddress(address)", [address], ["bool"]) == (True,)

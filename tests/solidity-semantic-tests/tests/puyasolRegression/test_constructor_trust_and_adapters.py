"""Constructor trust boundaries and scalar adapters; solc is the value oracle."""

import pytest

from framework.deploy import DeployError, evm_lifecycle_app_args, lifecycle_routes
from framework.paths import TESTS_DIR
from framework.dual import compile_app, invoke
from framework.revert import Check, Panic, RawRevert


def word(value, width=32):
    return (value % (1 << (8 * width))).to_bytes(width, "big")


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_constructor_create_scalars(harness, via_ir, profile):
    # Ctor args ride __postInit. ARC-4: int8 sign-extends into a uint64 carrier
    # and int96 travels as its uint96 wire, as any ARC4 parameter does; the EVM
    # profile's route takes the typed EVM body.
    artifacts = compile_app(harness, "core_constructor_ingress", via_ir, profile)
    evm = profile == "evm"

    def deploy(name, values):
        return harness.deploy(artifacts, name, ctor_args=values)

    def signed(small, wide):
        return [small, wide] if evm else [small % (1 << 64), wide % (1 << 96)]

    def rejected(name, values):
        """Dirty ARC-4 carrier words __postInit rejects on ingress; the EVM body
        cannot encode them (test_constructor_deferred_scalars sends them raw)."""
        if evm:
            return
        with pytest.raises(DeployError, match="__postInit failed"):
            deploy(name, values)

    app = deploy("ScalarIngress", [7, True, 1])
    assert invoke(harness, app, profile, "seen()") == (1107,)
    for values in ((256, False, 0), (0, False, 2), (1 << 63, False, 0)):
        rejected("ScalarIngress", list(values))
    for small, wide in ((-128, -(1 << 95)), (-1, -1), (127, (1 << 95) - 1)):
        app = deploy("SignedIngress", signed(small, wide))
        # ARC4 signed return values use uint256 two's-complement carriers.
        expected = (small, wide) if profile == "evm" else (small % (1 << 256), wide % (1 << 256))
        assert invoke(harness, app, profile, "small()", returns=["int256"]) == (expected[0],)
        assert invoke(harness, app, profile, "wide()", returns=["int256"]) == (expected[1],)
    for values in ([128, 0], [255, 0]):
        rejected("SignedIngress", values)
    app = deploy("UnsignedIngress", [(1 << 96) - 1])
    # Dirty uint96 is not ABI-encodable here; test_constructor_deferred_scalars sends it raw.
    assert invoke(harness, app, profile, "seen()") == ((1 << 96) - 1,)


@pytest.mark.one_program("ends the construction with a plain call")
@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_constructor_deferred_scalars(harness, via_ir, profile):
    artifacts = compile_app(harness, "core_constructor_ingress", via_ir, profile)
    evm = profile == "evm"

    def pending(name):
        """The pending app, its `__postInit` route (EVM profile) and selector."""
        app = harness.deploy(artifacts, name, defer_postinit=True)
        if evm:
            route = lifecycle_routes(artifacts.by_contract[name]["arc56"], name)["__postInit"]
            return app, route, bytes.fromhex(route["selector"][2:])
        method = next(m for m in app.app_spec.methods if m.name == "__postInit").to_abi_method()
        return app, None, method.get_selector()

    def rejected(app, selector, args, reason):
        """Dirty wire words: ARC-4 arguments, or one EVM body of 32-byte words."""
        harness.call_raw(app, selector, extra_args=[b"".join(args)] if evm else args,
                         expect_revert=reason, budget_pool=8)

    plain = RawRevert(b"")
    unsigned_padding = Check("invalid EVM ABI unsigned integer padding")
    uint96_bytes = Check("invalid number of bytes for arc4.uint96")

    def finished(app, route, *values):
        if evm:
            selector, *body = evm_lifecycle_app_args(route, list(values))
            return not harness.call_raw(app, selector, extra_args=body).reverted
        return not harness.call(app, "__postInit", *values).reverted

    app, route, selector = pending("ScalarIngress")
    for number, choice, evm_reason in ((256, 0, unsigned_padding), (0, 2, Panic(0x21)), (1 << 63, 0, unsigned_padding)):
        rejected(app, selector, [word(number), word(0), word(choice)] if evm
                 else [word(number, 8), b"\x00", word(choice, 8)], evm_reason if evm else plain)
    assert finished(app, route, 7, True, 1)
    assert invoke(harness, app, profile, "seen()") == (1107,)

    app, route, selector = pending("SignedIngress")
    for small, wide in ((128, 0), (255, 0), (0, 1 << 96)):
        rejected(app, selector, [word(small), word(wide)] if evm
                 else [word(small, 8), word(wide, 12 if wide < 1 << 96 else 32)],
                 Check("invalid EVM ABI signed integer padding") if evm else uint96_bytes if wide >> 96 else plain)
    # The ARC-4 wire carries int8/int96 as uintN words; the EVM body is two's complement.
    assert finished(app, route, *((-1, -1) if evm else ((1 << 64) - 1, (1 << 96) - 1)))
    expected = -1 if evm else (1 << 256) - 1
    assert invoke(harness, app, profile, "small()", returns=["int256"]) == (expected,)
    assert invoke(harness, app, profile, "wide()", returns=["int256"]) == (expected,)

    app, route, selector = pending("UnsignedIngress")
    # An oversized value, then an oversized ARC-4 argument / a short EVM body.
    for dirty, reason in (((word(1 << 96), unsigned_padding), (word(1, 16), Check("EVM ABI decode out of bounds"))) if evm
                          else ((word(1 << 96), uint96_bytes), (word(1 << 256, 64), uint96_bytes))):
        rejected(app, selector, [dirty], reason)
    assert finished(app, route, (1 << 96) - 1)
    assert invoke(harness, app, profile, "seen()") == ((1 << 96) - 1,)


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_native_constructor_v1_validates_as_v2(harness, tmp_path, via_ir):
    source = tmp_path / "V1.sol"
    source.write_text((TESTS_DIR / "puyasolRegression/contracts/core_constructor_ingress.sol").read_text()
                      .replace("pragma solidity ^0.8.20;", "pragma solidity ^0.8.20; pragma abicoder v1;"))
    artifacts = harness.compile(source, via_yul_behavior=via_ir)
    # Dirty ctor args revert in both pipelines: `pragma abicoder v1` is validated as v2
    # (docs/src/content/docs/evm/), where solc's legacy v1 decoder cleans.
    for name, args in (("ScalarIngress", [word(263, 8), b"\x80", word(1, 8)]),
                       ("SignedIngress", [word(255, 8), word((1 << 96) - 1, 12)])):
        app = harness.deploy(artifacts, name, defer_postinit=True)
        method = next(m for m in app.app_spec.methods if m.name == "__postInit").to_abi_method()
        assert harness.call_raw(app, method.get_selector(), extra_args=args,
                                expect_revert=RawRevert(b""), budget_pool=8).reverted

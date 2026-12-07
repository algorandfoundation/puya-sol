"""Tests for the ecrecover category."""

from framework import as_int


_ECR_HASH = (0x18c547e4f7b0f325ad1e56f57e26c745b09a3e503d86e00e5255ff7f715d3d1c).to_bytes(32, "big")
_ECR_R = (0x73b1693892219d736caba55bdb67216e485557ea6b6af75f37096c9aa6a5a75f).to_bytes(32, "big")
_ECR_S = (0xeeb940b1d03b21e36b0e47e79769f095fe2ab855bd91e3a38756b7d75a9c4549).to_bytes(32, "big")
_ECR_EXPECTED = 0xa94f5374fce5edbc8e2a8697c15331677e6ebf0b


def test_ecrecover(harness):
    app = harness.compile_and_deploy("ecrecover/contracts/ecrecover.sol")
    r = harness.call(app, "a(bytes32,uint8,bytes32,bytes32)", _ECR_HASH, 28, _ECR_R, _ECR_S)
    assert as_int(r.abi_return) == _ECR_EXPECTED


def test_ecrecover_abiV2(harness):
    app = harness.compile_and_deploy("ecrecover/contracts/ecrecover_abiV2.sol")
    r = harness.call(app, "a(bytes32,uint8,bytes32,bytes32)", _ECR_HASH, 28, _ECR_R, _ECR_S)
    assert as_int(r.abi_return) == _ECR_EXPECTED

def test_failing_ecrecover_invalid_input(harness):
    app = harness.compile_and_deploy("ecrecover/contracts/failing_ecrecover_invalid_input.sol")
    # f() -> 0
    assert as_int(harness.call(app, "f()").abi_return) == 0

def test_failing_ecrecover_invalid_input_asm(harness):
    app = harness.compile_and_deploy("ecrecover/contracts/failing_ecrecover_invalid_input_asm.sol")
    # f() -> 0
    assert as_int(harness.call(app, "f()").abi_return) == 0

def test_failing_ecrecover_invalid_input_proper(harness):
    app = harness.compile_and_deploy("ecrecover/contracts/failing_ecrecover_invalid_input_proper.sol")
    # f() -> 0
    assert as_int(harness.call(app, "f()").abi_return) == 0


def test_ecrecover_range_gates(harness):
    """ecrecover/contracts/ecrecover_range_gates.sol — NOT an o.g. semantic test.

    EVM's precompile returns empty/zero output for v words with
    dirty high bytes and for r/s outside [1, N-1]; AVM's ecdsa_pk_recover panics
    on the latter and the old staticcall shape checked only byte 63 of v — a
    false-accept where EVM rejects. All lowerings now share one range gate
    in the precompile module and validate the full v word.
    """
    app = harness.compile_and_deploy("ecrecover/contracts/ecrecover_range_gates.sol")
    good = 0xA94F5374FCE5EDBC8E2A8697C15331677E6EBF0B
    fee = {"extra_fee": 20000}
    assert as_int(harness.call(app, "builtinBadR()", **fee).abi_return) == 0
    assert as_int(harness.call(app, "builtinBadS()", **fee).abi_return) == 0
    assert as_int(harness.call(app, "builtinGood()", **fee).abi_return) == good
    assert as_int(harness.call(app, "staticcallDirtyV()", **fee).abi_return) == 0
    assert as_int(harness.call(app, "staticcallBadR()", **fee).abi_return) == 0
    assert as_int(harness.call(app, "staticcallGood()", **fee).abi_return) == good

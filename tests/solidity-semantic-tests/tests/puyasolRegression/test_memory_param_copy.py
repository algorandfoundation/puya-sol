"""A callee's mutation of a memory parameter must not reach an argument Solidity copied.

calldata and storage arguments are copied into a memory parameter, and ABI boundaries (`this.f`,
external pointers to this, public library calls) copy memory arguments; only a memory argument of
an internal call shares the object. A promoted (stack-value) parameter used to leak the callee's
mutation into the caller's variable through Puya's mutable-argument write-back. One contract per
shape: another caller passing a memory object can make the parameter pointer-backed and hide it.
Expectations: legacy and via-IR solc 0.8.34 (identical).
"""
import pytest

from framework import as_int

SOURCE = "puyasolRegression/contracts/memory_param_copy.sol"
MODES = [
    pytest.param({}, id="via-ir"),
    pytest.param({"via_yul_behavior": False}, id="legacy"),
    pytest.param({"extra_args": ["--no-memory-promotion"]}, id="no-promotion"),
]
CASES = [
    pytest.param("FromCalldata", "run((uint256,uint256))", [(5, 6)], 77005006, id="calldata-struct"),
    pytest.param("FromCalldataArray", "run(uint256[])", [[3, 4]], 99003, id="calldata-array"),
    pytest.param("FromStorage", "run()", [], 77003004, id="storage"),
    pytest.param("ViaSelfCall", "run()", [], 99001, id="self-call"),
    pytest.param("ViaPublicLibrary", "run()", [], 77001, id="public-library"),
    pytest.param("ViaSelfPointer", "run()", [], 99001, id="self-pointer"),
    pytest.param("FromMemory", "run()", [], 77077, id="memory-shared"),
    pytest.param("Mixed", "run((uint256,uint256))", [(5, 6)], 154005077, id="mixed"),
    pytest.param("ViaModifier", "run((uint256,uint256))", [(5, 6)], 44005, id="modifier"),
    pytest.param("ViaInternalLibrary", "run((uint256,uint256))", [(5, 6)], 55005, id="internal-library"),
    pytest.param("ViaBoundReceiver", "run((uint256,uint256))", [(5, 6)], 55060, id="bound-receiver"),
]


@pytest.mark.parametrize("mode", MODES)
@pytest.mark.parametrize("name,sig,args,expected", CASES)
def test_memory_param_copy(harness, mode, name, sig, args, expected):
    app = harness.deploy(harness.compile(SOURCE, **mode), name, extra_funding_microalgos=1_000_000)
    assert as_int(harness.call(app, sig, *args).abi_return) == expected


@pytest.mark.parametrize("name,sig,args,expected", CASES)
def test_memory_param_copy_evm_profile(harness, name, sig, args, expected):
    from eth_abi import decode, encode
    from framework.values import evm_selector

    types = [sig[sig.index("(") + 1:-1]] if args else []
    app = harness.deploy(harness.compile(SOURCE, extra_args=["--contract-abi", "evm"]), name,
                         extra_funding_microalgos=1_000_000)
    result = harness.call_raw(app, evm_selector(sig), extra_args=(encode(types, args),), extra_fee=20_000)
    prefix = bytes.fromhex("151f7c75")
    assert result.logs and result.logs[-1].startswith(prefix)
    assert decode(["uint256"], result.logs[-1][len(prefix):]) == (expected,)

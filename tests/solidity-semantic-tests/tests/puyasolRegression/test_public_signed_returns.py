"""A public function's small signed result: one carrier for its internal callables and their callers.

abiReturnNativeType publishes a signed integer of 64 bits or less as a 256-bit
two's-complement biguint, while the function body and every Solidity caller hold
the uint64 carrier. Freestanding public library functions declared the biguint
but returned the uint64 (puya: "invalid return type"); internal calls to any
public function (library, host-bound library, contract method, super copy)
handed the biguint to consumers built for the uint64 (puya: "numeric comparison
between different wtypes", "UInt64BinaryOperation.left: expression of WType
biguint"). Values are checked at the type bounds in both ABI profiles.
"""

import pytest
from Crypto.Hash import keccak
from eth_abi import decode, encode

from framework import as_int, as_signed_int

FIXTURE = "puyasolRegression/contracts/public_signed_returns.sol"


def bounds(bits):
    return (-(1 << (bits - 1)), -1, 0, (1 << (bits - 1)) - 1)


def wrap(value, bits):
    half = 1 << (bits - 1)
    return (value + half) % (1 << bits) - half


INT56, INT8, INT24, INT64, INT72, INT256 = map(bounds, (56, 8, 24, 64, 72, 256))


def deploy(harness, name, via_ir, profile):
    artifacts = harness.compile(FIXTURE, via_yul_behavior=via_ir, extra_args=["--contract-abi", profile])
    return harness.deploy(artifacts, name)


def call(harness, app, profile, signature, args, returns):
    """The decoded return tuple of `signature` in either ABI profile."""
    if profile == "arc4":
        result = harness.call(app, signature, *args).abi_return
        values = result if len(returns) > 1 else [result]

        def native(value, kind):
            if kind == "bool":
                return bool(value)
            # ARC-4 publishes every signed return as its sign-extended uint256.
            return as_signed_int(value) if kind.startswith("int") else as_int(value)
        return tuple(native(value, kind) for value, kind in zip(values, returns))
    types = [t for t in signature[signature.index("(") + 1:-1].split(",") if t]
    selector = keccak.new(digest_bits=256, data=signature.encode()).digest()[:4]
    result = harness.call_raw(app, selector, extra_args=(encode(types, list(args)),))
    return tuple(decode(returns, result.logs[-1][4:]))


USES = ["int56", "bool", "bool", "int56", "int256"]


def uses(a):
    """(value, value == a, value < 0, unchecked value - 1, int256(value)) of a call returning a."""
    return (a, True, a < 0, wrap(a - 1, 56), a)


@pytest.mark.parametrize("via_ir", [False, True])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_freestanding_library_returns(harness, via_ir, profile):
    app = deploy(harness, "PublicSignedLibraryCalls", via_ir, profile)
    # A freestanding public library function, called directly and through `using for`:
    # comparison, ordering, unchecked arithmetic and widening of its int56 result.
    for a in INT56:
        for signature in ("freestanding(int56)", "boundCall(int56)"):
            assert call(harness, app, profile, signature, (a,), USES) == uses(a), (signature, a)
    # Named, early, Yul-assigned (clean and only-56-bit) and widened returns; an
    # unnamed return's default.
    for a, c, flip in zip(INT56, INT24, (False, True, False, True)):
        result = call(harness, app, profile, "forms(int56,int24,bool)", (a, c, flip),
                      ["int56", "int56", "int56", "int56", "int56", "bool"])
        assert result == (a, ~a if flip else a, a, a, c, True), (a, c, flip)
    # int8 and int64 are promoted too; int72 and int256 already travel as biguint.
    for a, b, c, d in zip(INT8, INT64, INT72, INT256):
        result = call(harness, app, profile, "edges(int8,int64,int72,int256)", (a, b, c, d),
                      ["int8", "int64", "int72", "int256", "bool"])
        assert result == (a, b, c, d, True), (a, b, c, d)
    # A user-defined value type over int24.
    for a in INT24:
        assert call(harness, app, profile, "udvt(int24)", (a,), ["int24", "bool"]) == (a, True), a


@pytest.mark.parametrize("via_ir", [False, True])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_host_bound_library_returns(harness, via_ir, profile):
    app = deploy(harness, "PublicSignedLibraryCalls", via_ir, profile)
    # Host-bound by a modifier, a function-pointer parameter, a (not taken)
    # self-call, and by calling a self-calling internal function.
    for signature in ("viaModifier(int56)", "viaPointer(int56)", "viaSelf(int56)", "viaClosure(int56)"):
        for a in INT56:
            assert call(harness, app, profile, signature, (a,), USES) == uses(a), (signature, a)
    # Only the low 56 bits assigned in Yul: the result is sign-extended from bit 55.
    for a in INT56:
        assert call(harness, app, profile, "dirtyViaPointer(int56)", (a,), ["int56", "bool"]) == (a, True), a


@pytest.mark.parametrize("via_ir", [False, True])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_library_tuple_and_aggregate_returns(harness, via_ir, profile):
    app = deploy(harness, "PublicSignedLibraryCalls", via_ir, profile)
    for a, b in zip(INT56, INT8):
        # (int56, uint8, int8) freestanding, (int56, int8) host-bound by pointer and by modifier.
        result = call(harness, app, profile, "tuples(int56,int8)", (a, b), ["int56", "uint8", "int8", "bool"])
        assert result == (a, b % 256, b, True), (a, b)
        # int56[2] and a struct with an int8 member.
        result = call(harness, app, profile, "aggregates(int56,int8)", (a, b),
                      ["int56", "int56", "int8", "uint8", "bool"])
        assert result == (a, ~a, b, b % 256, True), (a, b)


@pytest.mark.parametrize("via_ir", [False, True])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_library_small_signed_parameters(harness, via_ir, profile):
    app = deploy(harness, "PublicSignedLibraryCalls", via_ir, profile)
    literals = INT8[0] + INT56[0] + INT24[0]
    for a, b, c in zip(INT8, INT56, INT24):
        result = call(harness, app, profile, "params(int8,int56,int24)", (a, b, c), ["int256"] * 3)
        assert result == (a + b + c, literals, a + b), (a, b, c)


@pytest.mark.parametrize("via_ir", [False, True])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_contract_method_returns(harness, via_ir, profile):
    app = deploy(harness, "PublicSignedMethodCalls", via_ir, profile)
    # An internally called public method (ARC-4: its private carrier; EVM: its
    # entry), one with a modifier, and a super copy.
    for signature in ("viaMethod(int56)", "viaModified(int56)", "viaSuper(int56)"):
        for a in INT56:
            assert call(harness, app, profile, signature, (a,), USES) == uses(a), (signature, a)
    for a, b in zip(INT56, INT8):
        assert call(harness, app, profile, "viaPair(int56,int8)", (a, b), ["int56", "int8", "bool"]) == (a, b, True)

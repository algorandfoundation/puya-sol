"""EVM calldata routes: every method has one, and each result type has its own encoding.

Under the ARC-4 profile with --evm-calldata-routes a method with inline assembly had no EVM route, so a call with EVM
calldata ran fallback() in its place; a Yul `return(p, s)` in such a method answers with the bytes it returns. The
EVM return tails were shared by results whose types have one name (a struct `S` and an enum `E` declared in two
files): the structs stopped the compile with an internal error, the enums shared the first one's range check.
Expected values: solc 0.8.38 on py-evm, the same under legacy and via-IR."""
import pytest

from framework.dual import compile_app, invoke
from framework.evm import evm_call


def test_assembly_methods_take_evm_calldata(harness, via_ir):
    """AsmCaller calls AsmTarget with abi.encodeWithSignature: the method runs, fallback() does not."""
    artifacts = compile_app(harness, "evm_route_arms", via_ir, "arc4", evm_routes=True)
    target = harness.deploy(artifacts, "AsmTarget", fund_wei=30_000_000)
    caller = harness.deploy(artifacts, "AsmCaller", fund_wei=30_000_000)
    address = [target.app_id.to_bytes(32, "big")]
    assert invoke(harness, caller, "arc4", "asmMethod(address)", address,
                  ["bool", "uint256", "uint256"]) == (True, 42, 0)
    # (ok, data.length, the two words, fallback runs): rawWords declares one result and returns two words.
    assert invoke(harness, caller, "arc4", "rawReturn(address)", address,
                  ["bool"] + ["uint256"] * 4) == (True, 64, 5, 7, 0)
    assert invoke(harness, caller, "arc4", "rawVoidReturn(address)", address,
                  ["bool"] + ["uint256"] * 3) == (True, 32, 7, 0)
    # Its ARC-4 route still decodes the first word.
    assert invoke(harness, caller, "arc4", "typedReturn(address)", address) == (6,)


@pytest.mark.parametrize("source,contract,calls", [
    ("evm_route_struct_tails", "SameNamedStructs",
     (("signedStruct()", "(int8)", (-5,)), ("unsignedStruct()", "(uint8)", (200,)))),
    ("evm_route_enum_tails", "SameNamedEnums",
     (("twoMembers()", "uint8", 1), ("threeMembers()", "uint8", 2))),
], ids=["structs", "enums"])
def test_same_named_result_types_keep_their_encodings(harness, via_ir, profile, source, contract, calls):
    """Each call goes in as EVM calldata: the program's router under the EVM profile, its EVM calldata route under
    the ARC-4 one."""
    app = harness.deploy(compile_app(harness, source, via_ir, profile, evm_routes=True), contract)
    for signature, kind, expected in calls:
        assert evm_call(harness, app, signature, (), (kind,)) == (expected,), signature

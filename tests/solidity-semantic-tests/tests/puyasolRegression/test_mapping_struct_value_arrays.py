"""An inline array of value-typed members of a storage struct that holds a mapping, returned from an external
function (`return [d.a, d.b];`): the elements were walked as references to `d`, so the memory-representation pass
asked solc whether the struct is dynamically encoded, and solc asserts on a struct with a mapping (an internal
compiler error; Verity's VerityEvent.getDisputeData in the full-compilation bench). Expectations: Solidity's
semantics, the elements copied by value."""

import pytest

from framework.dual import compile_app
from framework.evm import evm_call


def values(harness, app, profile, signature, returns, arguments=()):
    """The call's return values, a static array as a tuple of ints, under either ABI profile."""
    if profile == "evm":
        result = evm_call(harness, app, signature, arguments, returns)
    else:
        result = harness.call(app, signature, *arguments, extra_fee=40_000).abi_return
        result = (result,) if len(returns) == 1 else result
    return tuple(tuple(int(x) for x in value) if kind.endswith("]") else int(value)
                 for kind, value in zip(returns, result, strict=True))


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_mapping_struct_value_arrays(harness, via_ir, profile):
    artifacts = compile_app(harness, "mapping_struct_value_arrays", via_ir, profile)
    app = harness.deploy(artifacts, "MappingStructValueArrays")
    call = lambda signature, returns, arguments=(): values(harness, app, profile, signature, returns, arguments)
    assert call("getDisputeData()", ["uint256[4]", "uint256"]) == ((0, 0, 0, 0), 0)
    assert call("copies()", ["uint256[2]", "uint256", "uint256"]) == ((1, 7), 9, 2)
    signature = "open(uint256,uint256,uint256,uint256,uint256)"
    if profile == "evm":
        evm_call(harness, app, signature, (5, 1800, 3, 2, 99), returns=())
    else:
        harness.call(app, signature, 5, 1800, 3, 2, 99)
    assert call("getDisputeData()", ["uint256[4]", "uint256"]) == ((5, 1800, 2, 3), 99)
    assert call("amounts()", ["uint256[2]"]) == ((5, 5),)
    assert call("named()", ["uint256[2]"]) == ((3, 2),)
    assert call("seen(uint256)", ["bool"], (3,)) == (1,)

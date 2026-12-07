"""A library function and a free function call an internal function pointer to a contract function that reaches them
inside a struct, inside an array, or from storage.

solc compiles an internal library function and a free function into the contract that calls them, so the pointer's
target is a function of the same code. Here they are members of that contract too. Results are solc 0.8.38's on
py-evm, the same under both of its code generators.
"""
import pytest

from framework.dual import compile_app, invoke


@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_function_pointer_in_an_aggregate(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "function_pointer_in_aggregate", via_ir, profile),
                         "FunctionPointerInAggregate")

    def read(*names):
        return tuple(invoke(harness, app, profile, name + "()")[0] for name in names)

    assert read("throughStruct", "throughArray", "throughFree") == (21, 714, 19)
    invoke(harness, app, profile, "hold(bool)", [False], returns=())
    assert read("throughStorage") == (1007,)
    invoke(harness, app, profile, "hold(bool)", [True], returns=())
    assert read("throughStorage") == (1014,)
    invoke(harness, app, profile, "setTotal(uint256)", [11], returns=())
    assert read("throughStruct", "throughArray", "throughFree", "throughStorage") == (33, 1122, 27, 1022)

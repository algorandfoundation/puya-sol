"""Internal function pointers stored by the constructor, called from a copy of the program that has no constructor.

A contract that calls itself runs the call in a copy of its runtime-only program, which keeps the pointer ids the
deployed program wrote to storage. A target that only the constructor or a state variable initializer names had no
method in that program when its function is overridden or was named through its contract ("call of method
'twice__impl_42' resolves to no method of ConstructorPointerTargets__runtime"). Each pointer is called in the
deployed program (`run`) and in the copy (`viaSelf`). Expected values are solc 0.8.38's on py-evm, the same on
both pipelines.
"""
from framework.dual import compile_app, dual_call
from framework.revert import Panic

X = 4
TARGETS = (  # index in the table, the result for x = 4
    (0, 13),      # an overridden public function, by its contract
    (1, 117),     # `super.f`, an override that calls the function it overrides
    (2, 7),       # an overridden internal function
    (3, 29),      # a payable function, by its contract
    (4, 2009),    # an inherited public function, by its contract
    (5, 39),      # a public function
    (6, 49),      # an internal function
    (7, 40),      # a library function
    (8, 5),       # a free function
    (9, 1009),    # the pointer a state variable initializer stored
)


def test_pointers_stored_by_the_constructor_are_called_in_a_program_copy(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "constructor_pointer_targets", via_ir, profile),
                         "ConstructorPointerTargets")
    for index, expected in TARGETS:
        assert dual_call(harness, app, profile, "run(uint256,uint256)", (index, X)) == (expected,), index
        assert dual_call(harness, app, profile, "viaSelf(uint256,uint256)", (index, X)) == (expected,), index
    for sig in ("runPair(uint256)", "pairViaSelf(uint256)"):
        assert dual_call(harness, app, profile, sig, (X,), ("uint256[]",)) == ((4, 5),), sig
    # The overrides are the contract's own methods; the pointers above are not them.
    assert dual_call(harness, app, profile, "overrides(uint256)", (X,), ("uint256",) * 4) == (33, 41, 49, 57)
    dual_call(harness, app, profile, "run(uint256,uint256)", (len(TARGETS), X), reverts=Panic(0x32))

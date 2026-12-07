"""Assembly in an internal or public function reads the call's calldata, not a blob of that function's parameters.

Under the ARC-4 profile the least calldata length was taken from the function's own parameters, so a constant
`calldataload` offset inside those words was emitted without a bounds check: called from an entry with shorter
calldata it failed at run time ("extraction end 68 is beyond length: 36") where the EVM reads zero. A parameter
with no ABI form (a struct holding an internal function pointer) made the same computation an internal compiler
error. Expected values measured on solc 0.8.38, both pipelines.
"""
from framework.dual import compile_app, dual_call


def test_calldata_read_in_internal_frames(harness, via_ir, profile):
    app = harness.deploy(compile_app(harness, "yul_calldata_internal_frames", via_ir, profile), "CalldataInternalFrames")

    def run(sig, *args):
        return dual_call(harness, app, profile, sig, args)

    # The internal callee has three parameter words; these calls carry one, none and two.
    assert run("run(uint256)", 10) == (13,)
    assert run("runNone()") == (8,)
    assert run("runTwo(uint256,uint256)", 10, 7) == (7019,)
    assert run("runSize(uint256)", 10) == (10049,)
    # A public function: its own call carries its three words, an internal call the caller's one.
    assert run("pub(uint256,uint256,uint256)", 1, 2, 3) == (3006,)
    assert run("runPub(uint256)", 10) == (13,)
    # An external function is only ever called with its own arguments.
    assert run("ext(uint256,uint256,uint256)", 1, 2, 3) == (3006,)
    assert run("runExt(uint256)", 10) == (2013,)
    # A struct holding an internal function pointer is no part of the calldata.
    assert run("runOp(uint256,uint256)", 3, 7) == (29,)

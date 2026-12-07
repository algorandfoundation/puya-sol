"""A later scalar argument can mutate an earlier, otherwise unshared reference."""
import pytest

from framework import as_bytes


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
def test_later_concat_argument_mutates_reference(harness, via_ir):
    app = harness.compile_and_deploy(
        "puyasolRegression/contracts/memory_concat_arguments.sol", "MemoryConcatArguments",
        via_yul_behavior=via_ir)
    assert as_bytes(harness.call(app, "direct()").abi_return) == b"qbq"
    for pick in (False, True):
        assert as_bytes(harness.call(app, "selected(bool)", pick).abi_return) == (b"qbq" if pick else b"cdq")

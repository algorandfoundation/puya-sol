"""--child-programs-via-box with a child program between 8 KiB and 16 KiB: provisioned as four pages, pinned by four
page hashes, created by `new`. Expectation (solc 0.8.34 on the EVM): makeAndCall(5, 9) = f7 + f159 =
((5*10+9) ^ (5>>7) | (9<<7)) + ((5*162+9) ^ (5>>3) | (9<<5)) = 1211 + 819 = 2030.
"""
from pathlib import Path
from framework import as_int

FIXTURE = "puyasolRegression/contracts/via_box_large_child.sol"


def test_large_child_through_the_box(harness):
    compiled = harness.compile(FIXTURE, extra_args=["--child-programs-via-box"])
    teal = Path(compiled.by_contract["LargeChild"]["approval_teal"])
    child = teal.with_name("LargeChild.approval.bin")
    assert 8192 < child.stat().st_size <= 16384, child.stat().st_size
    app = harness.deploy(compiled, "LargeParent")
    assert as_int(harness.call(app, "makeAndCall(uint256,uint256)", 5, 9).abi_return) == 2030

"""An inline array of string literals is `string memory[N]` and solc applies no UTF-8 rule to its elements, so a
non-UTF-8 hex literal is a valid element; puya-sol's conversion check rejected it (an internal type-plumbing error;
LightInTheDark and RedFingerprint in the full-compilation bench). Expectations: Solidity's encoding (string[2] and
bytes[2] encode alike) and the literal's bytes."""

import pytest
from eth_abi import encode

from framework.dual import compile_app, dual_call
from framework.values import evm_selector


@pytest.mark.parametrize("via_ir", [False, True], ids=["legacy", "via-ir"])
@pytest.mark.parametrize("profile", ["arc4", "evm"])
def test_inline_array_string_literals(harness, via_ir, profile):
    artifacts = compile_app(harness, "inline_array_string_literals", via_ir, profile)
    app = harness.deploy(artifacts, "InlineArrayStringLiterals")
    expected = evm_selector("init(bytes[2])") + encode(["bytes[2]"], [[b"\x93\xff\x07", b""]])
    assert dual_call(harness, app, profile, "encoded()", returns=("bytes",)) == (expected,)
    assert dual_call(harness, app, profile, "lengths()", returns=("uint256", "uint256", "bytes1")) == (3, 1, b"\xff")
    assert dual_call(harness, app, profile, "utf8()", returns=("bytes",)) == (encode(["string[2]"], [["abc", "de"]]),)

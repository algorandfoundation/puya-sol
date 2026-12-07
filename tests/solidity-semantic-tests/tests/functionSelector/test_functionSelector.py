"""Tests for the functionSelector category."""

from framework import arc4_selector


def test_function_selector_via_contract_name(harness):
    app = harness.compile_and_deploy("functionSelector/contracts/function_selector_via_contract_name.sol")
    # EVM_DIVERGENCE: sha512_256 ARC-4 selectors include the return type, so A.f and B.f differ.
    expected = [arc4_selector("f()void"), arc4_selector("g(uint256)void"),
                arc4_selector("f()uint256"), arc4_selector("g(uint256)uint256")]
    # test1() -> left(0x26121ff0), left(0xe420264a), left(0x26121ff0), left(0xe420264a)
    r = harness.call(app, "test1()")
    assert [bytes(x) for x in r.abi_return] == expected
    # test2() -> left(0x26121ff0), left(0xe420264a), left(0x26121ff0), left(0xe420264a)
    r = harness.call(app, "test2()")
    assert [bytes(x) for x in r.abi_return] == expected

// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract SelectorSink {
    mapping(address => uint256) public balanceOf;
    function mint(address to) external { balanceOf[to] += 100; }
    function h(address a) external pure returns (address) { return a; }
    function f(uint256 x) external pure returns (uint256) { return x + 1; }
    function t(address to, uint256 v) external pure returns (bool) { return to != address(0) && v > 0; }
}

contract SelectorProbe {
    function helper(address sink, bytes memory data) internal returns (bytes memory) {
        (bool ok, bytes memory r) = sink.call(data);
        require(ok);
        return r;
    }
    function s1(address sink) external returns (bool) {
        address me = msg.sender;
        return abi.decode(helper(sink, abi.encodeWithSelector(SelectorSink.h.selector, me)), (address)) == me;
    }
    function s2(address sink) external returns (uint256, uint256) {
        address me = msg.sender;
        helper(sink, abi.encodeWithSelector(SelectorSink.mint.selector, me));
        uint256 viaHelper = abi.decode(helper(sink, abi.encodeWithSelector(SelectorSink(sink).balanceOf.selector, me)), (uint256));
        return (SelectorSink(sink).balanceOf(me), viaHelper);
    }
    function h3(address sink) external returns (bool) {
        return abi.decode(helper(sink, abi.encodeWithSelector(SelectorSink.t.selector, address(0x1234), 5)), (bool));
    }
    function viaSelector(address sink, uint256 x) external returns (uint256) {
        return abi.decode(helper(sink, abi.encodeWithSelector(SelectorSink.f.selector, x)), (uint256));
    }
    function viaCall(address sink, uint256 x) external returns (uint256) {
        return abi.decode(helper(sink, abi.encodeCall(SelectorSink.f, (x))), (uint256));
    }
    function viaVariableAddress(address sink) external returns (bool) {
        address me = msg.sender;
        bytes4 s = SelectorSink.h.selector;
        return abi.decode(helper(sink, abi.encodeWithSelector(s, me)), (address)) == me;
    }
    function sameBytes() external pure returns (bool) {
        return keccak256(abi.encodeCall(SelectorSink.f, (5)))
            == keccak256(abi.encodeWithSelector(SelectorSink.f.selector, uint256(5)));
    }
    function ping() external pure returns (uint256) { return 42; }
    function selfSelector() external returns (bool, bytes memory) {
        bytes memory payload = abi.encodeWithSelector(this.ping.selector);
        return address(this).call(payload);
    }
}

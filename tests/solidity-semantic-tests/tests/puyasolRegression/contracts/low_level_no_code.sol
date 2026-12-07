// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// solc: a CALL to an address without code succeeds with empty return data and moves any value.
contract LowLevelNoCode {
    function callData(address t) external payable returns (bool ok, uint256 len) {
        bytes memory r;
        (ok, r) = t.call{value: msg.value}(hex"12345678aa");
        len = r.length;
    }
    function callEmpty(address t) external payable returns (bool ok, uint256 len) {
        bytes memory r;
        (ok, r) = t.call{value: msg.value}("");
        len = r.length;
    }
    function callNoValue(address t) external returns (bool ok, uint256 len) {
        bytes memory r;
        (ok, r) = t.call(hex"12345678aa");
        len = r.length;
    }
    function staticNoCode(address t) external view returns (bool ok, uint256 len) {
        bytes memory r;
        (ok, r) = t.staticcall(hex"12345678");
        len = r.length;
    }
    function yulCall(address t) external payable returns (uint256 ok, uint256 n) {
        assembly {
            mstore(128, 0x123456789a000000000000000000000000000000000000000000000000000000)
            ok := call(gas(), t, callvalue(), 128, 5, 512, 32)
            n := returndatasize()
        }
    }
    function balanceOf(address t) external view returns (uint256) { return t.balance; }
}

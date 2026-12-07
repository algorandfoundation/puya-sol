// SPDX-License-Identifier: MIT
pragma solidity ^0.8.28;

// A member that is named and not called has no value. What it is taken from still runs, once.
library Twice {
    function twice(uint256 x) internal pure returns (uint256) { return 2 * x; }
    function isZero(address a) internal pure returns (bool) { return a == address(0); }
    function first(UncalledMembers.S storage s) internal view returns (uint256) { return s.a; }
    function size(uint256[] memory a) internal pure returns (uint256) { return a.length; }
}

contract UncalledMembers {
    using Twice for uint256;
    using Twice for address;
    using Twice for S;
    using Twice for uint256[];
    struct S { uint256 a; }
    uint256 public n;
    uint256[] arr;
    bytes blob;
    S st;

    function ga() internal returns (address) { ++n; return address(this); }
    function gp() internal returns (address payable) { ++n; return payable(address(this)); }
    function gc() internal returns (UncalledMembers) { ++n; return this; }
    function garr() internal returns (uint256[] storage) { ++n; return arr; }
    function gblob() internal returns (bytes storage) { ++n; return blob; }
    function gmem() internal returns (uint256[] memory r) { ++n; r = new uint256[](2); }
    function gfn() internal returns (function() external returns (uint256)) { ++n; return this.ext; }
    function gst() internal returns (S storage) { ++n; return st; }
    function gu() internal returns (uint256) { return ++n; }
    function boom() internal pure returns (address payable) { revert("boom"); }
    function ext() external pure returns (uint256) { return 1; }
    function reset() external { n = 0; }

    function send_() external returns (uint256) { gp().send; return n; }
    function transfer_() external returns (uint256) { gp().transfer; return n; }
    function call_() external returns (uint256) { ga().call; return n; }
    function delegatecall_() external returns (uint256) { ga().delegatecall; return n; }
    function staticcall_() external returns (uint256) { ga().staticcall; return n; }
    function code_() external returns (uint256) { ga().code; return n; }
    function codeLength() external returns (uint256) { ga().code.length; return n; }
    function callOptions() external returns (uint256) { ga().call{value: 0}; return n; }
    function callOptionsValue() external returns (uint256) { ga().call{value: gu()}; return n; }
    function sendReverts() external returns (uint256) { boom().send; return 7; }
    function sendTwice() external returns (uint256) { (gp().send, gp().transfer); return n; }
    function sendParenthesized() external returns (uint256) { (gp().send); return n; }
    function contractFunction() external returns (uint256) { gc().ext; return n; }
    function contractGetter() external returns (uint256) { gc().n; return n; }
    function contractSelector() external returns (uint256) { gc().ext.selector; return n; }
    function contractFunctionAddress() external returns (uint256) { gc().ext.address; return n; }
    function pointerSelector() external returns (uint256) { gfn().selector; return n; }
    function pointerAddress() external returns (uint256) { gfn().address; return n; }
    function pop_() external returns (uint256) { garr().pop; return n; }
    function length_() external returns (uint256) { garr().length; return n; }
    function memoryLength() external returns (uint256) { gmem().length; return n; }
    function bytesLength() external returns (uint256) { gblob().length; return n; }
    function structMember() external returns (uint256) { gst().a; return n; }
    function boundFunction() external returns (uint256) { gu().twice; return n; }
    function boundOnAddress() external returns (uint256) { ga().isZero; return n; }
    function boundOnStruct() external returns (uint256) { gst().first; return n; }
    function boundOnMemory() external returns (uint256) { gmem().size; return n; }
    function boundInTuple() external returns (uint256) { (gu().twice, gu()); return n; }
    function thisFunction() external returns (uint256) { this.ext; return n; }
}

// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// The entry a call reaches by its calldata: empty, one byte, three bytes, an unknown selector, a known one, truncated
// arguments, no arguments and data after the arguments, each with and without a payment, for a contract with receive
// and a payable fallback, with a non-payable fallback only, with receive only, with a fallback that takes and returns
// bytes, and with neither.
contract Both {
    uint256 public marker; bytes public seen; uint256 public paid;
    receive() external payable { marker = marker * 10 + 1; paid += msg.value; }
    fallback() external payable { marker = marker * 10 + 2; seen = msg.data; paid += msg.value; }
    function f(uint256 x) external returns (uint256) { marker = marker * 10 + 3; return x + 1; }
    function p() external payable returns (uint256) { marker = marker * 10 + 4; paid += msg.value; return msg.value; }
}
contract FbOnly {
    uint256 public marker; bytes public seen;
    fallback() external { marker = marker * 10 + 2; seen = msg.data; }
    function f(uint256 x) external returns (uint256) { marker = marker * 10 + 3; return x + 1; }
}
contract RcvOnly {
    uint256 public marker;
    receive() external payable { marker = marker * 10 + 1; }
    function f(uint256 x) external returns (uint256) { marker = marker * 10 + 3; return x + 1; }
}
contract Echo {
    uint256 public marker;
    fallback(bytes calldata input) external payable returns (bytes memory) { marker = marker * 10 + 2; return abi.encodePacked(hex"aa", input, uint8(input.length)); }
    function f(uint256 x) external returns (uint256) { marker = marker * 10 + 3; return x + 1; }
}
contract Neither {
    uint256 public marker;
    function f(uint256 x) external returns (uint256) { marker = marker * 10 + 3; return x + 1; }
}

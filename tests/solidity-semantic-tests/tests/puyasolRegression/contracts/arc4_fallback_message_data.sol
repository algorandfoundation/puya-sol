// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// What a fallback reads of its call: the parameter, `msg.data` in its body and in a function it calls, the
/// assembly call data size and `msg.sig` are one value in Solidity.
contract Arc4FallbackMessageData {
    bytes public input;
    bytes public data;
    bytes public inner;
    uint256 public size;
    bytes4 public sig;

    fallback(bytes calldata d) external returns (bytes memory) {
        uint256 cs;
        assembly { cs := calldatasize() }
        input = d;
        data = msg.data;
        inner = messageData();
        size = cs;
        sig = msg.sig;
        return "";
    }

    function messageData() internal pure returns (bytes memory) {
        return msg.data;
    }
}

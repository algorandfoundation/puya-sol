// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// An application argument holds up to 4,096 bytes (consensus v42), so one calldata `bytes` value can fill an
/// AVM value: an encoding that adds anything to it, or joins two of them, may need more than one.
contract CalldataEncodingBound {
    function encoded(bytes calldata data) external pure returns (uint256, bytes1, bytes1) {
        bytes memory e = abi.encode(data);
        return (e.length, e[63 + data.length], e[e.length - 1]);
    }

    function withSelector(bytes calldata data) external pure returns (uint256, bytes1) {
        bytes memory e = abi.encodeWithSelector(bytes4(0x12345678), data);
        return (e.length, e[67 + data.length]);
    }

    function packedPair(bytes calldata a, bytes calldata b) external pure returns (uint256, bytes1, bytes1) {
        bytes memory e = abi.encodePacked(a, b);
        return (e.length, e[a.length - 1], e[e.length - 1]);
    }
}

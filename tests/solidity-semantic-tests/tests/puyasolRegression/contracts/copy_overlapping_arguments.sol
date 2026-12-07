// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A call the contract makes to itself with calldata it built: the `bytes` arguments of `join` point at one tail,
/// so what they encode to is three times the tail.
contract OverlappingArguments {
    uint256 public joined;
    uint256 public picked;

    function join(bytes calldata a, bytes calldata b, bytes calldata c) external {
        bytes memory all = abi.encodePacked(a, b, c);
        joined = all.length;
        picked = (uint256(uint8(all[0])) << 16) | (uint256(uint8(all[a.length + b.length])) << 8)
            | uint8(all[all.length - 1]);
    }

    function joinTwo(bytes calldata a, bytes calldata b) external {
        bytes memory all = abi.encodePacked(a, b);
        joined = all.length;
        picked = (uint256(uint8(all[0])) << 16) | (uint256(uint8(all[a.length])) << 8) | uint8(all[all.length - 1]);
    }

    /// `join` with its three arguments at the same offset.
    function relayThree(bytes calldata tail) external returns (bool ok) {
        (ok, ) = address(this).call(
            abi.encodePacked(
                bytes4(keccak256("join(bytes,bytes,bytes)")), uint256(0x60), uint256(0x60), uint256(0x60), tail.length, tail
            )
        );
    }

    /// `joinTwo` with its two arguments at the same offset.
    function relayTwo(bytes calldata tail) external returns (bool ok) {
        (ok, ) = address(this).call(
            abi.encodePacked(bytes4(keccak256("joinTwo(bytes,bytes)")), uint256(0x40), uint256(0x40), tail.length, tail)
        );
    }
}

/// The same contract created by `new`: its calls to itself run in a copy of the program its parent published.
contract OverlappingParent {
    OverlappingArguments public child;

    constructor() {
        child = new OverlappingArguments();
    }

    function relayThree(bytes calldata tail) external returns (bool) {
        return child.relayThree(tail);
    }

    function relayTwo(bytes calldata tail) external returns (bool) {
        return child.relayTwo(tail);
    }

    function joined() external view returns (uint256) {
        return child.joined();
    }

    function picked() external view returns (uint256) {
        return child.picked();
    }
}

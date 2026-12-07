// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// EVM profile: a 20-byte packed address read back by Yul is cleaned to 160 bits.
contract PackedAddressCleanup {
    address constant ALICE = address(0xA11CE);
    mapping(address => uint256) public bal;
    function bytesToAddress(bytes memory b) private pure returns (address a) { assembly { a := mload(add(b, 20)) } }
    function fromBytes() public pure returns (bool, bool) {
        address a = bytesToAddress(abi.encodePacked(ALICE));
        return (a == ALICE, a == address(0));
    }
    function keyed() public returns (uint256) { bal[ALICE] = 7; return bal[bytesToAddress(abi.encodePacked(ALICE))]; }
    function zeroGuard() public pure returns (bool) { return bytesToAddress(abi.encodePacked(address(0))) == address(0); }
}

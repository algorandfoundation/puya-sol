// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Index writes whose base is a storage place without being a solc lvalue: a
// conversion, a mapping value through a conversion, and a rebinding assignment.
contract StorageWritePlaces {
    string ss;
    mapping(uint256 => string) ms;
    uint256[] a1;
    uint256[] a2;

    function viaConversion() external returns (bytes32) {
        ss = "abc";
        bytes(ss)[0] = "x";
        return keccak256(bytes(ss));
    }

    function viaMappingValue() external returns (bytes32) {
        ms[1] = "abc";
        bytes(ms[1])[2] = "z";
        return keccak256(bytes(ms[1]));
    }

    function viaDelete() external returns (bytes32) {
        ss = "abc";
        delete bytes(ss)[0];
        return keccak256(bytes(ss));
    }

    function viaRebind() external returns (uint256, uint256) {
        delete a1;
        delete a2;
        a1.push(1);
        a2.push(2);
        uint256[] storage p = a1;
        (p = a2)[0] = 7;
        return (a1[0], a2[0]);
    }
}

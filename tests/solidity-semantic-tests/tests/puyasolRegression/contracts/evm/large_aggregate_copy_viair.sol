// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Memory arrays of structs and of strings copied to storage, element by element as solc's via-IR pipeline copies
// them (legacy solc does not support these copies); elements over 4 KB.
contract LargeMemoryListCopy {
    struct Dyn { uint256[] d; bytes b; uint16 small; }

    Dyn[] internal dyns;
    string[] internal names;

    function toStorageList() external returns (uint256, uint256, uint256, bytes1) {
        Dyn[] memory m = new Dyn[](2);
        m[0].d = new uint256[](130);
        m[0].d[129] = 61;
        m[1].b = new bytes(4100);
        m[1].b[4099] = 0x62;
        dyns = m;
        return (dyns.length, dyns[0].d[129], dyns[1].b.length, dyns[1].b[4099]);
    }

    function toStorageNames() external returns (uint256, uint256, uint256) {
        string[] memory m = new string[](2);
        bytes memory b = new bytes(4100);
        m[1] = string(b);
        names = m;
        return (names.length, bytes(names[0]).length, bytes(names[1]).length);
    }

    // A converted `new` over 4 KB as an element.
    function toStorageConverted() external returns (uint256, uint256) {
        string[] memory m = new string[](1);
        m[0] = string(new bytes(4100));
        names = m;
        return (names.length, bytes(names[0]).length);
    }
}

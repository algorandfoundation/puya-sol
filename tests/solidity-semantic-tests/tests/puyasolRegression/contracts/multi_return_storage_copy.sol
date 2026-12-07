// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// `return (st, f())`: solc converts a storage component to memory at the return, after every component ran.
contract MultiReturnStorageCopy {
    struct Pair { uint256 a; uint256[] list; }

    uint256[] st;
    uint256[] other;
    bytes blob;
    Pair pair;
    mapping(uint256 => uint256[]) lists;

    function pushIt() internal returns (uint256) { st.push(99); return st.length; }
    function reset() internal { delete st; st.push(1); delete other; other.push(5); }

    function inner() internal returns (uint256[] memory, uint256) { return (st, pushIt()); }
    function innerTwo() internal returns (uint256[] memory, uint256[] memory, uint256) {
        return (st, other, grow());
    }
    function grow() internal returns (uint256) { st.push(7); other.push(8); return st.length + other.length; }
    function innerBytes() internal returns (bytes memory, uint256) { return (blob, appendByte()); }
    function appendByte() internal returns (uint256) { blob.push(0x42); return blob.length; }
    function innerStruct() internal returns (Pair memory, uint256) { return (pair, bump()); }
    function bump() internal returns (uint256) { pair.a += 1; pair.list.push(pair.a); return pair.a; }
    function innerMapped(uint256 k) internal returns (uint256[] memory, uint256) { return (lists[k], extend(k)); }
    function extend(uint256 k) internal returns (uint256) { lists[k].push(k); return lists[k].length; }
    function innerQuiet() internal view returns (uint256[] memory, uint256) { return (st, st.length); }

    function bound() external returns (uint256, uint256, uint256) {
        reset();
        (uint256[] memory a, uint256 n) = inner();
        return (a.length, n, a[a.length - 1]);
    }

    function boundTwo() external returns (uint256, uint256, uint256, uint256) {
        reset();
        (uint256[] memory a, uint256[] memory b, uint256 n) = innerTwo();
        return (a.length, b.length, n, a[a.length - 1] * 100 + b[b.length - 1]);
    }

    function boundBytes() external returns (uint256, uint256, bytes1) {
        delete blob;
        blob.push(0x01);
        (bytes memory b, uint256 n) = innerBytes();
        return (b.length, n, b[b.length - 1]);
    }

    function boundStruct() external returns (uint256, uint256, uint256) {
        delete pair;
        (Pair memory p, uint256 n) = innerStruct();
        return (p.a, p.list.length, n);
    }

    function boundMapped(uint256 k) external returns (uint256, uint256) {
        delete lists[k];
        (uint256[] memory a, uint256 n) = innerMapped(k);
        return (a.length, n);
    }

    function boundQuiet() external returns (uint256, uint256) {
        reset();
        (uint256[] memory a, uint256 n) = innerQuiet();
        return (a.length, n);
    }

    function plain() external returns (uint256[] memory, uint256) { reset(); return (st, pushIt()); }
}

/// The function observes the memory layout, so its memory objects stay in the arena.
contract MultiReturnStorageCopyObserved {
    uint256[] st;

    function pushIt() internal returns (uint256) { st.push(99); return st.length; }

    function observed() external returns (uint256[] memory, uint256) {
        delete st;
        st.push(1);
        uint256 p;
        assembly { p := mload(0x40) }
        if (p == 0) revert();
        return (st, pushIt());
    }
}

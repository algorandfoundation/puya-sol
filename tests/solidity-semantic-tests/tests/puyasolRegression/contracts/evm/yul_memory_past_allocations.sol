// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Assembly reads and writes past the end of a Solidity memory object into the next allocation, and unaligned words
// across 4,096-byte boundaries.
contract YulMemoryPastAllocations {
    // read one word past a named dynamic array: the next allocation on the EVM
    function past1() external pure returns (uint256 r) {
        uint256[] memory a = new uint256[](1);
        uint256[2] memory b = [uint256(7), 8];
        assembly { r := mload(add(a, 0x40)) }
        r += b[0];
    }
    // write past a named bytes into the following array, then read it in Solidity
    function past2() external pure returns (uint256 r) {
        bytes memory a = new bytes(32);
        uint256[] memory b = new uint256[](2);
        b[0] = 5;
        assembly { mstore(add(a, 0x60), 9) }
        r = b[0];
    }
    // read the length word of the following object
    function past3(uint256 n) external pure returns (uint256 r) {
        bytes memory a = new bytes(32);
        uint256[] memory b = new uint256[](n);
        assembly { r := mload(add(a, 0x40)) }
        r = r * 1000 + b.length;
    }
    // static head: constant displacement past the head
    function past4() external pure returns (uint256 r) {
        uint256[2] memory a = [uint256(1), 2];
        uint256[2] memory b = [uint256(3), 4];
        assembly { r := mload(add(a, 0x40)) }
        r = r * 1000 + b[1] + a[0];
    }
    // named string, read past its padded payload into a following struct
    struct P { uint256 x; uint256 y; }
    function past5() external pure returns (uint256 r) {
        string memory s = "abc";
        P memory p = P(11, 22);
        assembly { r := mload(add(s, 0x40)) }
        r = r * 1000 + p.y;
    }
    // unaligned word round trips, including across 4096-byte page seams
    function cross(uint256 off, uint256 v) external pure returns (uint256 r, uint256 s, uint256 t) {
        assembly { mstore(off, v) r := mload(off) s := mload(add(off, 1)) t := mload(sub(off, 1)) }
    }
    function m8(uint256 off, uint256 v) external pure returns (uint256 r) {
        assembly { mstore(off, not(0)) mstore8(add(off, 31), v) mstore8(off, v) mstore8(add(off, 5), add(v, 1)) r := mload(off) }
    }
    function mc(uint256 dst, uint256 src, uint256 len) external pure returns (bytes32 h) {
        assembly {
            let p := 0x1000
            for { let i := 0 } lt(i, 0x100) { i := add(i, 0x20) } { mstore(add(sub(p, 0x80), i), add(mul(i, 0x0101010101010101010101010101010101010101010101010101010101010101), 0x0102030405060708)) }
            mcopy(add(sub(p, 0x80), dst), add(sub(p, 0x80), src), len)
            h := keccak256(sub(p, 0x80), 0x120)
        }
    }
    function kec(uint256 off, uint256 len, uint256 v) external pure returns (bytes32 h) {
        assembly { mstore(off, v) mstore(add(off, 0x20), not(v)) mstore(add(off, 0x3f), v) h := keccak256(off, len) }
    }
    function cdl(uint256 off, uint256 pad) external pure returns (uint256 r, uint256 n) { pad; assembly { r := calldataload(off) n := calldatasize() } }
    function cdc(uint256 dst, uint256 off, uint256 len) external pure returns (bytes32 h) {
        assembly { mstore(0x200, not(0)) mstore(0x220, not(0)) mstore(0x240, not(0)) calldatacopy(add(0x200, dst), off, len) h := keccak256(0x200, 0x60) }
    }
    function rdc(uint256 off, uint256 len) external view returns (uint256 ok, uint256 n, bytes32 h) {
        assembly {
            mstore(0x200, 0x1111) mstore(0x220, 0x2222)
            ok := staticcall(gas(), 4, 0x200, 0x40, 0x300, 0x20)
            n := returndatasize()
            mstore(0x400, not(0)) mstore(0x420, not(0))
            returndatacopy(0x400, off, len)
            h := keccak256(0x300, 0x140)
        }
    }
    function lg(uint256 a, uint256 b) external {
        assembly { mstore(0, a) mstore(0x20, b) log0(0, 0x40) log1(0x1f, 2, b) log2(0, 0, a, b) log3(0x20, 0x20, 1, 2, 3) log4(0, 0x21, a, b, a, b) }
    }
}

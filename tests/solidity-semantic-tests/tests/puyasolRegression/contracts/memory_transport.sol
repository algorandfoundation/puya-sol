// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// puyasolRegression: internal reads preserve arena references; compatible
// scalar arrays cross the value/arena boundary without changing their bytes.
contract MemoryTransport {
    function length(bytes memory b) internal pure returns (uint256) { return b.length; }
    function directLength(bytes memory b) internal pure returns (uint256) { return b.length; }

    function largeReadOnly(uint256 n) external pure returns (uint256) {
        return directLength(new bytes(n));
    }

    function localReadOnly(uint256 n) external pure returns (uint256) {
        bytes memory b = new bytes(n);
        return length(b);
    }

    function identity(uint256[] memory a) internal pure returns (uint256[] memory b) { b = a; }

    function namedAlias() external pure returns (uint256) {
        uint256[] memory a = new uint256[](1);
        uint256[] memory b = identity(a);
        b[0] = 9;
        return a[0];
    }

    function setWord(uint256[] memory a) internal pure { a[0] = 17; }
    function setNarrow(uint32[] memory a) internal pure { a[0] = 17; }
    function setSigned(int32[] memory a) internal pure { a[0] = -17; }
    function setBytes(bytes4[] memory a) internal pure { a[0] = 0x11223344; }
    function setFixed(uint32[5] memory a) internal pure { a[0] = 17; }
    function setBool(bool[] memory a) internal pure { a[0] = !a[0]; }

    function words(uint256[] memory a) external pure returns (uint256[] memory) {
        setWord(a); return a;
    }
    function narrow(uint32[] memory a) external pure returns (uint32[] memory) {
        setNarrow(a); return a;
    }
    function signed(int32[] memory a) external pure returns (int32[] memory) {
        setSigned(a); return a;
    }
    function fixedBytes(bytes4[] memory a) external pure returns (bytes4[] memory) {
        setBytes(a); return a;
    }
    function fixedArray(uint32[5] memory a) external pure returns (uint32[5] memory) {
        setFixed(a); return a;
    }
    function bools(bool[] memory a) external pure returns (bool[] memory) {
        setBool(a); return a;
    }
}

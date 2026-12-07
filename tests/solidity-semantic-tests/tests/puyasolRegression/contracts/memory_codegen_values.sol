// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract MemoryCodegenValues {
    uint public evaluations;

    function source() internal returns (bytes memory) {
        evaluations++;
        return abi.encode(evaluations);
    }
    function once() external returns (uint) {
        return bytes.concat(source(), hex"aabb").length;
    }
    function zeros(uint n) external pure returns (uint, uint) {
        uint[] memory a = new uint[](n);
        a[0] = 7;
        return (a[0], a[n - 1]);
    }
    function strings(bytes memory b, string memory s) external pure returns (bytes memory, string memory) {
        b[0] = 0x61;
        bytes(s)[0] = 0x62;
        return (b, s);
    }
    function nested(bytes memory b, string memory s) external pure returns (bytes[] memory, string[] memory) {
        bytes[] memory a = new bytes[](1); a[0] = b;
        string[] memory c = new string[](1); c[0] = s;
        return (a, c);
    }
}

// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract MemoryAbiLarge {
    struct Record { int16 number; bytes data; bool flag; }

    function payload(uint n) internal pure returns (bytes memory a) {
        a = new bytes(n);
        if (n != 0) { a[0] = 0x12; a[n - 1] = 0x34; }
    }

    function take(bytes calldata, uint) external pure {}

    function encoded(uint n, uint kind) internal view returns (bytes memory) {
        bytes memory a = payload(n);
        if (kind == 0) return abi.encode(a, uint16(0x5678));
        if (kind == 1) return abi.encodePacked(bytes2(0xabcd), a, uint16(0x5678));
        if (kind == 2) return abi.encodeWithSelector(this.take.selector, a, uint(0x5678));
        if (kind == 3) return abi.encodeWithSignature("take(bytes,uint256)", a, uint(0x5678));
        return abi.encodeCall(this.take, (a, uint(0x5678)));
    }

    function inspect(uint n, uint kind) external view returns (uint, bytes1, bytes1, bytes1, bytes1) {
        bytes memory a = encoded(n, kind);
        uint start = kind == 1 ? 2 : kind == 0 ? 96 : 100;
        return (a.length, a[start], a[start + n - 1], a[kind == 1 ? n + 2 : kind == 0 ? 62 : 66],
            a[kind == 1 ? n + 3 : kind == 0 ? 63 : 67]);
    }

    function small(uint kind) external view returns (bytes memory) { return encoded(3, kind); }

    function discarded(uint n) external pure returns (uint) {
        abi.encode(payload(n));
        abi.encodePacked(payload(n));
        return 42;
    }

    function arrays(uint n, bool packed) external pure returns (uint, bytes1, bytes1, bytes1, bytes1) {
        uint8[] memory a = new uint8[](n);
        a[0] = 0x12; a[n - 1] = 0x34;
        bytes memory b = packed ? abi.encodePacked(a) : abi.encode(a);
        uint first = packed ? 31 : 95;
        return (b.length, b[first], b[first + 32 * (n - 1)], b[first + 1], b[first + 32 * (n / 2)]);
    }

    function nativeArray(uint8[] calldata a) external pure returns (uint, bytes1, bytes1) {
        bytes memory b = abi.encode(a);
        return (b.length, b[95], b[95 + (a.length - 1) * 32]);
    }

    function nested(uint n) external pure returns (uint, bytes1, bytes1, bytes1, bytes1) {
        Record[] memory records = new Record[](2);
        records[0] = Record(-2, payload(n), true);
        records[1] = Record(0x1234, hex"ab", false);
        bytes memory b = abi.encode(records);
        uint second = 128 + 128 + ((n + 31) / 32) * 32;
        return (b.length, b[159], b[255 + n], b[second + 31], b[second + 128]);
    }
}

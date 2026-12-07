// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract MemoryEncodingRecovery {
    struct Small { uint16 x; uint16[2] pair; bytes3 tag; }

    function take(uint256, int16, bytes3) external pure {}

    function scalars(uint kind, uint256 x, int16 y, bytes3 z) external view returns (bytes memory) {
        if (kind == 0) return abi.encode(x, y, z);
        if (kind == 1) return abi.encodePacked(x, y, z);
        if (kind == 2) return abi.encodeWithSelector(this.take.selector, x, y, z);
        if (kind == 3) return abi.encodeWithSignature("take(uint256,int16,bytes3)", x, y, z);
        return abi.encodeCall(this.take, (x, y, z));
    }

    function literals(bool packed) external pure returns (bytes memory) {
        return packed ? abi.encodePacked("abc", uint16(0x1234), hex"00ff")
            : abi.encode("abc", uint16(0x1234), hex"00ff");
    }

    function concatenate() external pure returns (bytes memory) {
        return bytes.concat(hex"61", bytes2(0x6263), hex"6465");
    }

    function fixedArray(bool packed, uint16 x) external pure returns (bytes memory) {
        uint16[3] memory a = [x, uint16(0x1234), uint16(0xffff)];
        return packed ? abi.encodePacked(a) : abi.encode(a);
    }

    function mutate(Small memory a) internal pure returns (uint8) {
        a.x = 9;
        a.pair[1] = 10;
        return 11;
    }

    function staticEffects() external pure returns (bytes memory) {
        Small memory a = Small(1, [uint16(2), uint16(3)], hex"123456");
        return abi.encode(a, mutate(a));
    }

    function scalarEffects() external pure returns (bytes memory) {
        uint16 x = 0;
        return abi.encode(++x, ++x, ++x);
    }

    function aliasResult() external pure returns (bytes memory, bytes memory) {
        bytes memory a = abi.encode(uint256(7));
        bytes memory b = a;
        b[31] = 0x09;
        return (a, b);
    }

    function boundary(bool withSelector) external pure returns (uint size, bytes1 first, bytes1 last) {
        uint256[128] memory a;
        a[0] = 0x12;
        a[127] = 0x34;
        bytes memory result = withSelector ? abi.encodeWithSelector(bytes4(0x12345678), a) : abi.encode(a);
        return (result.length, result[withSelector ? 35 : 31], result[result.length - 1]);
    }

    function signature(string memory text, uint256 x) external pure returns (bytes memory) {
        return abi.encodeWithSignature(text, x);
    }

    function hashLoop(uint count) external pure returns (bytes32 result) {
        for (uint i = 0; i < count; ++i) result = sha256(abi.encode(result, i, uint16(0x1234)));
    }
}

contract MemoryEncodingForwarding {
    function take(bytes3, uint16, string calldata) external pure {}

    function observedHash(uint kind) external view returns (bytes32 digest, uint extent, bytes32 firstWord) {
        uint before;
        assembly {
            before := mload(0x40)
        }
        if (kind == 0) digest = keccak256(abi.encode(bytes3(0x123456), uint16(0xabcd), "xy"));
        else if (kind == 1) digest = keccak256(abi.encodePacked(bytes3(0x123456), uint16(0xabcd), "xy"));
        else if (kind == 2) digest = keccak256(abi.encodeWithSelector(this.take.selector, bytes3(0x123456), uint16(0xabcd), "xy"));
        else if (kind == 3) digest = keccak256(abi.encodeWithSignature("take(bytes3,uint16,string)", bytes3(0x123456), uint16(0xabcd), "xy"));
        else digest = keccak256(abi.encodeCall(this.take, (bytes3(0x123456), uint16(0xabcd), "xy")));
        assembly {
            extent := sub(mload(0x40), before)
            firstWord := mload(add(before, 32))
        }
    }
}

contract MemoryEncodingForged {
    function forgedPointer(uint offset) external pure returns (bytes32 digest) {
        uint saved;
        assembly { saved := mload(0x40) mstore(0x40, offset) }
        digest = keccak256(abi.encode(uint256(0x12)));
        assembly { mstore(0x40, saved) }
    }
}

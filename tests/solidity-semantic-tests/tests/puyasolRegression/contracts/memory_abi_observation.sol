// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract MemoryAbiObservation {
    function effects() external pure returns (bytes memory, bytes memory) {
        bytes memory a = hex"6162";
        bytes memory first = abi.encode(a, a[0] = 0x71);
        bytes memory second = abi.encodePacked(a, a[1] = 0x72);
        return (first, second);
    }

    function take(bytes calldata, bytes1) external pure {}

    function callEffects() external view returns (bytes memory) {
        bytes memory a = hex"6162";
        return abi.encodeCall(this.take, (a, a[0] = 0x71));
    }

    function rebind() external pure returns (bytes memory) {
        bytes memory a = hex"6162";
        return abi.encodePacked(a, a = hex"6364", a);
    }

    function signatureEffects() external pure returns (bytes memory) {
        string memory signature = "a()";
        return abi.encodeWithSignature(signature, bytes(signature)[0] = 0x62);
    }

    function signatureThenAllocate(string memory signature) external pure returns (bytes1) {
        abi.encodeWithSignature(signature);
        bytes memory a = new bytes(3);
        return a[0];
    }

    function padding(uint kind, uint n) external pure returns (uint size, uint allocation, bytes32 tail, bytes32 nextWord) {
        bytes memory a = new bytes(n);
        uint before;
        assembly {
            before := mload(0x40)
            for { let p := before } lt(p, add(before, 512)) { p := add(p, 32) } { mstore(p, not(0)) }
        }
        bytes memory b;
        if (kind == 0) b = abi.encode(a);
        else if (kind == 1) b = abi.encodePacked(a);
        else if (kind == 2) b = abi.encodeWithSelector(bytes4(0x12345678), a);
        else if (kind == 3) b = abi.encodePacked(uint16(0x1234));
        else b = abi.encodePacked(hex"6162");
        size = b.length;
        assembly {
            allocation := sub(mload(0x40), before)
            tail := mload(add(add(b, 32), mload(b)))
            nextWord := mload(add(add(b, 64), mload(b)))
        }
    }

    function boundary(uint offset, uint n, bool selector) external pure returns (uint size, bytes1 last, uint afterPointer) {
        bytes memory a = new bytes(n);
        a[n - 1] = 0x71;
        assembly { mstore(0x40, offset) }
        bytes memory b = selector ? abi.encodeWithSelector(bytes4(0x12345678), a) : abi.encodePacked(a);
        uint start = selector ? 68 : 0;
        size = b.length; last = b[start + n - 1];
        assembly { afterPointer := mload(0x40) }
    }
}

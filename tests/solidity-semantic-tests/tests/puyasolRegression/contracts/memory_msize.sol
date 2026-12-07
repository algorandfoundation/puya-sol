// SPDX-License-Identifier: MIT
pragma solidity ^0.8.25;
contract MemoryMsize {
    function initial() external pure returns (uint size, uint free) {
        assembly { size := msize() free := mload(0x40) }
    }
    function access(uint offset, uint operation) external pure returns (uint size) {
        assembly {
            switch operation
            case 0 { pop(mload(offset)) }
            case 1 { mstore(offset, 0) }
            case 2 { mstore8(offset, 0) }
            size := msize()
        }
    }
    function movePointer(uint pointer) external pure returns (uint size, uint free) {
        assembly { mstore(0x40, pointer) size := msize() free := mload(0x40) mstore(0x40, 0x80) }
    }
    function hashRange(uint offset, uint length) external pure returns (uint size) {
        assembly { pop(keccak256(offset, length)) size := msize() }
    }
    function calldataRange(uint offset, uint length) external pure returns (uint size) {
        assembly { calldatacopy(offset, 0, length) size := msize() }
    }
    function copy(uint dest, uint source, uint length) external pure returns (uint size) {
        assembly { mcopy(dest, source, length) size := msize() }
    }
    function allocate(uint length, uint kind) external pure returns (uint size, uint free) {
        if (kind == 0) new bytes(length);
        if (kind == 1) new uint[](length);
        if (kind == 2) new bytes[](length);
        assembly { size := msize() free := mload(0x40) }
    }
    function encode(uint x, uint kind) external pure returns (uint size, uint free) {
        bytes memory a;
        if (kind == 0) a = abi.encode(x);
        if (kind == 1) a = abi.encodePacked(uint8(x));
        if (kind == 2) a = abi.encodeWithSelector(bytes4(0x11223344), x);
        if (kind == 3) a = bytes.concat(hex"0102", hex"03");
        assembly { size := msize() free := mload(0x40) }
    }
    function decodeBytes() external pure returns (uint size) {
        bytes memory a = abi.encode(hex"0102");
        bytes memory b = abi.decode(a, (bytes));
        assembly { size := msize() }
    }
    function copyArgument(bytes calldata a) external pure returns (uint size, uint free) {
        bytes memory b = a;
        assembly { size := msize() free := mload(0x40) }
    }
    function argument(bytes memory a) external pure returns (uint size, uint free) {
        assembly { size := msize() free := mload(0x40) }
    }
    function forged(uint offset, uint index, bool write) external pure returns (uint size) {
        bytes memory a; bytes1 value;
        assembly { a := offset mstore(a, 100) }
        if (write) a[index] = 0xff;
        else value = a[index];
        assembly { size := add(mul(msize(), 256), byte(0, value)) }
    }
    function identity(uint source, uint inSize, uint dest, uint outSize) external view returns (uint size) {
        assembly { if iszero(staticcall(gas(), 4, source, inSize, dest, outSize)) { revert(0, 0) } size := msize() }
    }

    function staticTouch() external pure returns (uint size) {
        assembly { pop(mload(4095)) size := msize() }
    }
    function selfStatic() external view returns (uint inside, uint after_) {
        inside = this.staticTouch();
        assembly { after_ := msize() }
    }

    function internalRead(uint offset) external pure returns (uint size) {
        touch(offset);
        assembly { size := msize() }
    }
    function touch(uint offset) private pure { assembly { pop(mload(offset)) } }
    function evaluationOrder(uint offset) external pure returns (uint before_, uint after_) {
        assembly {
            function grow(p) -> r { pop(mload(p)) r := 0 }
            before_ := add(grow(offset), msize())
            after_ := msize()
        }
    }
    function highWater(uint offset) external pure returns (uint size) {
        assembly { pop(mload(offset)) mstore(0, 0) size := msize() }
    }
}

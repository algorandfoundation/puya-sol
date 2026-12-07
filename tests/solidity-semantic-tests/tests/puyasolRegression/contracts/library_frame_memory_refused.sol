// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Assembly that touches memory, reached from a public library call. On EVM the call has a frame of its own: empty
// memory, the free memory pointer at 0x80, the arguments decoded from 0x80 on; unlinked it would run in its
// caller's memory. Every line ending in `// memory` is reported, whatever the block does with the memory: the
// blocks up to `addressOf` give other results in the caller's memory, the ones after it would give the same.
library LayoutReads {
    // poseidon-solidity's PoseidonT3.hash: the argument is read where a fresh frame's ABI decoder puts it.
    function hashPair(uint256[2] memory) public pure returns (uint256) {
        assembly { mstore(0, add(mul(mload(0x80), 1000), mload(0xa0))) return(0, 0x20) } // memory
    }

    function writeFixed(uint256 x) public pure returns (uint256 r) {
        assembly { mstore(0x80, x) r := mload(0x80) } // memory
    }

    function freePointer() public pure returns (uint256 p) {
        assembly { p := mload(0x40) } // memory
    }

    // Memory past the free memory pointer is zero in a fresh frame.
    function pastFreePointer() public pure returns (uint256 v) {
        assembly { v := mload(add(mload(0x40), 0x20)) } // memory
    }

    // An internal function of the library call.
    function fixedWord() internal pure returns (uint256 v) {
        assembly { v := mload(0x80) } // memory
    }

    function viaInternal() public pure returns (uint256) {
        return fixedWord();
    }

    // A modifier of a public library function.
    modifier freePointerAtLeast(uint256 floor) {
        uint256 p;
        assembly { p := mload(0x40) } // memory
        require(p >= floor);
        _;
    }

    function underModifier() public pure freePointerAtLeast(0x80) returns (uint256) {
        return 5;
    }

    // A free function of the library call.
    function viaFree() public pure returns (uint256) {
        return fixedWordAtA0();
    }

    // A public library function reached both by a DELEGATECALL (memory of its own) and by a call by name (its
    // caller's memory): one subroutine serves both.
    function freePointerBothWays() public pure returns (uint256 p) {
        assembly { p := mload(0x40) } // memory
    }

    function freePointerByName() internal pure returns (uint256) {
        return freePointerBothWays();
    }

    // A revert that returns memory its path did not write: the free memory pointer's word among it.
    function revertUnwritten(uint256 x) public pure returns (uint256) {
        assembly { if iszero(x) { mstore(0x00, 1) revert(0x00, 0x60) } } // memory
        return x;
    }

    // A write to the free memory pointer's word on a path that goes on.
    function fixedWriteGoesOn(uint256 x) public pure returns (uint256) {
        assembly { if iszero(x) { mstore(0x40, 0x100) } } // memory
        return x;
    }

    // Temporary space read where it was not written: memory past the free memory pointer is zero in a fresh frame.
    function temporaryUnwritten(uint256 a) public pure returns (uint256 r) {
        assembly { let p := mload(0x40) mstore(p, a) r := keccak256(p, 0x40) } // memory
    }

    // The free memory pointer's value leaves the block.
    function temporaryLeaks(uint256 a) public pure returns (uint256 r) {
        assembly { let p := mload(0x40) mstore(p, a) r := add(p, mload(p)) } // memory
    }

    // Return data of any size copied from address 0, on a path that goes on: it can reach the free memory pointer.
    function returnedAnySize(uint256 x) public view returns (uint256 r) {
        assembly { mstore(0, x) pop(staticcall(gas(), 4, 0, 0x20, 0, 0)) returndatacopy(0, 0, returndatasize()) r := mload(0) } // memory
    }

    // solc's memory-safe mark promises which memory a block touches, not what the block finds there.
    function markedFreePointer() public pure returns (uint256 p) {
        assembly ("memory-safe") { p := mload(0x40) } // memory
    }

    // The scratch words hold what the caller left in them; a fresh frame's are zero.
    function scratchUnwritten() public pure returns (uint256 v) {
        assembly { v := mload(0) } // memory
    }

    function scratchSecondUnwritten() public pure returns (uint256 v) {
        assembly { v := mload(0x20) } // memory
    }

    // The word after a 32-byte argument: zero in a fresh frame, the caller's memory here.
    function pastEnd(bytes memory data) public pure returns (uint256 v) {
        assembly { v := mload(add(data, 0x40)) } // memory
    }

    // The last word of a 33-byte argument: 31 bytes of it are padding, which solc's encoder writes as zeros.
    function padding(bytes memory data) public pure returns (uint256 v) {
        assembly { v := mload(add(data, 0x40)) } // memory
    }

    // A memory variable's value is an address: no memory is read or written.
    function addressOf(bytes memory data) public pure returns (uint256 r) {
        assembly { r := data } // memory
    }

    // From here on: blocks that would give the same result in any memory, refused all the same.
    function markedAllocation(uint256 x) public pure returns (uint256 r) {
        assembly ("memory-safe") { let p := mload(0x40) mstore(p, x) mstore(0x40, add(p, 0x20)) r := mload(p) } // memory
    }

    // The scratch words, written before they are read.
    function scratch(uint256 x) public pure returns (uint256 r) {
        assembly { mstore(0, x) mstore(0x20, 3) r := add(mload(0), mload(0x20)) } // memory
    }

    // Relative to a named memory argument, inside it.
    function namedPair(uint256[2] memory pair) public pure returns (uint256 r) {
        assembly { r := add(mul(mload(pair), 1000), mload(add(pair, 0x20))) } // memory
    }

    // A revert that returns what its path wrote.
    function revertPayload(uint256 x) public pure returns (uint256) {
        assembly { if iszero(x) { mstore(0x00, 0x20) mstore(0x20, 0x0c) revert(0x00, 0x40) } } // memory
        return x + 1;
    }

    // A revert with no data still names a memory range.
    function revertBare(uint256 x) public pure returns (uint256) {
        assembly { if iszero(x) { revert(0, 0) } } // memory
        return x;
    }

    // Memory past the free memory pointer as temporary space, written before it is read.
    function temporarySpace(uint256 a, uint256 b) public pure returns (uint256 r) {
        assembly { let p := mload(0x40) mstore(p, a) mstore(add(p, 0x20), b) r := keccak256(p, 0x40) } // memory
    }

    // Return data copied to the scratch words where a switch on its size says it fits.
    function returnedWord(uint256 x) public view returns (uint256 r) {
        assembly { // memory
            mstore(0, x)
            if iszero(staticcall(gas(), 4, 0, 0x20, 0, 0)) { revert(0, 0) }
            switch returndatasize()
            case 32 {
                returndatacopy(0, 0, returndatasize())
                r := add(mload(0), 1)
            }
            default { revert(0, 0) }
        }
    }

    // A Yul return reads the memory it returns. Linked, it ends the library call and the caller goes on.
    function returnsWord(uint256 x) public pure returns (uint256) {
        assembly { mstore(0, add(x, 40)) return(0, 32) } // memory
    }

    // Called with sizes up to 64: the caller decodes the returned bytes and reverts when they are too short.
    function returnsSized(uint256 size) public pure returns (uint256) {
        uint256[] memory words = new uint256[](2);
        words[0] = 42;
        assembly { return(add(words, 0x20), size) } // memory
    }
}

function fixedWordAtA0() pure returns (uint256 v) {
    assembly { v := mload(0xa0) } // memory
}

contract RefusedLibraryFrameMemory {
    function hashed(uint256 x, uint256 y) external pure returns (uint256) {
        uint256[4] memory pad;
        pad[0] = 9;
        return LayoutReads.hashPair([x, y]) + pad[0];
    }

    function written(uint256 x) external pure returns (uint256) {
        uint256[1] memory a;
        a[0] = 7;
        return LayoutReads.writeFixed(x) * 100 + a[0];
    }

    function pointer() external pure returns (uint256) {
        uint256[4] memory a;
        a[0] = 1;
        return LayoutReads.freePointer() + a[0];
    }

    // The caller's own assembly runs in the caller's frame, as on EVM: it is not reported.
    function past() external pure returns (uint256) {
        assembly { mstore(add(mload(0x40), 0x20), 77) }
        return LayoutReads.pastFreePointer();
    }

    function internalWord() external pure returns (uint256) {
        uint256[2] memory a;
        a[0] = 3;
        return LayoutReads.viaInternal() + a[0];
    }

    function modified() external pure returns (uint256) {
        uint256[8] memory a;
        a[0] = 1;
        return LayoutReads.underModifier() + a[0];
    }

    function freeWord() external pure returns (uint256) {
        uint256[3] memory a;
        a[1] = 4;
        return LayoutReads.viaFree() + a[1];
    }

    function bothWaysCalled() external pure returns (uint256) {
        uint256[4] memory a;
        a[0] = 1;
        return LayoutReads.freePointerBothWays() + a[0];
    }

    function bothWaysByName() external pure returns (uint256) {
        uint256[4] memory a;
        a[0] = 1;
        return LayoutReads.freePointerByName() + a[0];
    }

    function revertedUnwritten(uint256 x) external pure returns (uint256) {
        return LayoutReads.revertUnwritten(x);
    }

    function goesOn(uint256 x) external pure returns (uint256) {
        return LayoutReads.fixedWriteGoesOn(x);
    }

    function unwritten(uint256 a) external pure returns (uint256) {
        uint256[2] memory pad;
        pad[1] = 7;
        assembly { mstore(add(mload(0x40), 0x20), 9) }
        return LayoutReads.temporaryUnwritten(a) ^ pad[1];
    }

    function leaks(uint256 a) external pure returns (uint256) {
        uint256[4] memory pad;
        pad[0] = 1;
        return LayoutReads.temporaryLeaks(a) + pad[0];
    }

    function anySize(uint256 x) external view returns (uint256) {
        return LayoutReads.returnedAnySize(x);
    }

    function markedPointer() external pure returns (uint256) {
        uint256[4] memory a;
        a[0] = 1;
        return LayoutReads.markedFreePointer() + a[0];
    }

    function scratchLeft() external pure returns (uint256) {
        assembly { mstore(0, 0xdead) }
        return LayoutReads.scratchUnwritten();
    }

    function scratchSecondLeft() external pure returns (uint256) {
        assembly { mstore(0x20, 0xbeef) }
        return LayoutReads.scratchSecondUnwritten();
    }

    function pastObject() external pure returns (uint256) {
        bytes memory data = new bytes(32);
        assembly {
            let p := mload(0x40)
            mstore(p, 77) mstore(add(p, 0x20), 77) mstore(add(p, 0x40), 77) mstore(add(p, 0x60), 77)
        }
        return LayoutReads.pastEnd(data);
    }

    // The caller dirties the padding of its own object, then passes it.
    function paddingOfArgument() external pure returns (uint256) {
        bytes memory data = new bytes(33);
        assembly { mstore(add(data, 0x41), 0x4d4d4d4d) }
        return LayoutReads.padding(data);
    }

    function pointerValue() external pure returns (uint256) {
        uint256[4] memory a;
        a[0] = 1;
        bytes memory data = new bytes(32);
        return LayoutReads.addressOf(data) + a[0];
    }

    function markedAllocates(uint256 x) external pure returns (uint256) {
        uint256[2] memory a;
        a[1] = 6;
        return LayoutReads.markedAllocation(x) * 100 + a[1];
    }

    function scratched(uint256 x) external pure returns (uint256) {
        return LayoutReads.scratch(x);
    }

    function named(uint256 x, uint256 y) external pure returns (uint256) {
        uint256[4] memory pad;
        pad[0] = 9;
        return LayoutReads.namedPair([x, y]) + pad[0];
    }

    function reverted(uint256 x) external pure returns (uint256) {
        uint256[3] memory a;
        a[2] = 2;
        return LayoutReads.revertPayload(x) + a[2];
    }

    function bare(uint256 x) external pure returns (uint256) {
        return LayoutReads.revertBare(x);
    }

    function temporary(uint256 x, uint256 y) external pure returns (uint256) {
        uint256[3] memory a;
        a[1] = 5;
        return LayoutReads.temporarySpace(x, y) ^ a[1];
    }

    function returned(uint256 x) external view returns (uint256) {
        uint256[3] memory a;
        a[0] = 3;
        return LayoutReads.returnedWord(x) + a[0];
    }

    function afterReturn(uint256 x) external pure returns (uint256) {
        return LayoutReads.returnsWord(x) + 1000;
    }

    function sized(uint256 size) external pure returns (uint256) {
        return LayoutReads.returnsSized(size) + 1;
    }
}

// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract MemoryObserverContexts {
    uint public immutable constructed;

    constructor() {
        bool[] memory a = new bool[](32752);
        constructed = a.length;
    }

    function compact() external pure returns (uint) {
        bool[] memory a = new bool[](32752);
        a[32751] = true;
        return a.length + (a[32751] ? 1 : 0);
    }

    function observer() external pure returns (uint result) {
        assembly { result := mload(0x40) }
    }

    function allocate() internal pure returns (uint) {
        bytes memory a = new bytes(3);
        a[0] = 0x71;
        return a.length;
    }

    function observeCallee() external pure returns (uint length, bytes1 first, uint extent) {
        uint before;
        assembly { before := mload(0x40) }
        length = allocate();
        assembly {
            first := mload(add(before, 32))
            extent := sub(mload(0x40), before)
        }
    }

    function readAt(uint offset) internal pure returns (uint result) {
        assembly { result := byte(0, mload(offset)) }
    }

    function readNext(uint offset) internal pure returns (uint result) {
        assembly { result := byte(0, mload(add(offset, 1))) }
    }

    function observeCaller(bool next) external pure returns (uint) {
        bytes memory a = new bytes(2);
        a[0] = 0x12;
        a[1] = 0x34;
        function(uint) internal pure returns (uint) read = next ? readNext : readAt;
        return read(160) + a.length * 256;
    }

    modifier observesAllocation() {
        uint before;
        uint afterPointer;
        assembly { before := mload(0x40) }
        _;
        assembly { afterPointer := mload(0x40) }
        require(afterPointer > before);
    }

    function modifierAllocation() external pure observesAllocation returns (uint) {
        bytes memory a = new bytes(3);
        return a.length;
    }
}

contract MemoryObserverBase {
    function read() internal pure virtual returns (uint) { return 0; }
    function run() external pure returns (uint) {
        bytes memory a = new bytes(1);
        a[0] = 0x56;
        return read() + a.length * 256;
    }
}

contract MemoryObserverDerived is MemoryObserverBase {
    function read() internal pure override returns (uint result) {
        assembly { result := byte(0, mload(160)) }
    }
}

contract MemoryCreationBase {
    constructor() {
        bytes memory a = new bytes(3);
        a[0] = 0x71;
    }
}

contract MemoryCreationObserver is MemoryCreationBase {
    uint public immutable baseByte;

    constructor() {
        uint first;
        assembly { first := byte(0, mload(sub(mload(0x40), 32))) }
        baseByte = first;
    }
}

contract MemoryInitializerObserver {
    uint public immutable initializerByte;
    uint public initialized = allocate();

    function allocate() internal pure returns (uint) {
        bytes memory a = new bytes(3);
        a[0] = 0x72;
        return a.length;
    }

    constructor() {
        uint second;
        assembly { second := byte(0, mload(sub(mload(0x40), 32))) }
        initializerByte = second;
    }
}

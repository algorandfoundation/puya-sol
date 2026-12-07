// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// Under the EVM profile an address is a 160-bit field wherever it is stored. Each function sets the words it uses
/// through assembly first, then reads, writes, copies or deletes them through typed code.
contract AddressWordSpans {
    struct Holder { address who; uint256 amount; }

    address[] list;                       // slot 0
    address[2] pair;                      // slots 1, 2
    address[] other;                      // slot 3
    address[2] otherPair;                 // slots 4, 5
    Holder holder;                        // slots 6, 7
    Holder otherHolder;                   // slots 8, 9
    address[5] five;                      // slots 10 to 14
    address[5] otherFive;                 // slots 15 to 19
    mapping(uint256 => Holder) holders;   // slot 20
    mapping(uint256 => address) owners;   // slot 21

    address constant A = address(0x1234);
    address constant B = address(0x5678);
    address constant MAX = address(type(uint160).max);
    // The upper 12 bytes 0xaa, the low 20 bytes 0x11.
    bytes32 constant MIXED = 0xaaaaaaaaaaaaaaaaaaaaaaaa1111111111111111111111111111111111111111;

    function dataSlot(uint256 root) internal pure returns (uint256 slot) {
        assembly {
            mstore(0, root)
            slot := keccak256(0, 32)
        }
    }

    function holderSlot(uint256 key) internal view returns (uint256 slot) {
        assembly {
            mstore(0, key)
            mstore(32, holders.slot)
            slot := keccak256(0, 64)
        }
    }

    function ownerSlot(uint256 key) internal view returns (uint256 slot) {
        assembly {
            mstore(0, key)
            mstore(32, owners.slot)
            slot := keccak256(0, 64)
        }
    }

    function put(uint256 slot, bytes32 word) internal {
        assembly { sstore(slot, word) }
    }

    function fill(uint256 slot) internal {
        put(slot, bytes32(type(uint256).max));
    }

    function wordAt(uint256 slot) internal view returns (bytes32 word) {
        assembly { word := sload(slot) }
    }

    // Whole-array reads take the low 160 bits of each word.
    function wholeReads() external returns (bool dynamicLow, bool pairLow, bool fiveLow, bytes32 hash) {
        uint256 data = dataSlot(0);
        put(0, bytes32(uint256(2)));
        fill(data);
        fill(data + 1);
        fill(1);
        fill(2);
        for (uint256 i = 10; i < 15; i++) fill(i);
        address[] memory a = list;
        address[2] memory p = pair;
        address[5] memory f = five;
        dynamicLow = a[0] == MAX && a[1] == MAX;
        pairLow = p[0] == MAX && p[1] == MAX;
        fiveLow = f[0] == MAX && f[4] == MAX;
        hash = keccak256(abi.encode(list, pair, five));
    }

    // A copy between storage arrays stores each word as the source's low 160 bits, zeros above.
    function wholeCopies() external returns (bytes32, bytes32, bytes32, bytes32, bytes32, bytes32, bytes32) {
        uint256 from = dataSlot(3);
        uint256 to = dataSlot(0);
        put(3, bytes32(uint256(2)));
        put(from, MIXED);
        put(from + 1, MIXED);
        put(0, bytes32(uint256(2)));
        fill(to);
        fill(to + 1);
        fill(1);
        fill(2);
        put(4, MIXED);
        put(5, MIXED);
        for (uint256 i = 10; i < 15; i++) fill(i);
        for (uint256 i = 15; i < 20; i++) put(i, MIXED);
        list = other;
        pair = otherPair;
        five = otherFive;
        return (wordAt(to), wordAt(to + 1), wordAt(1), wordAt(2), wordAt(10), wordAt(14), wordAt(15));
    }

    // A copy from memory does the same, also when assembly left the memory elements dirty.
    function wholeWrites() external returns (bytes32, bytes32, bytes32, bytes32, bytes32, bytes32, bytes32) {
        uint256 data = dataSlot(0);
        put(0, bytes32(uint256(3)));
        fill(data);
        fill(data + 1);
        fill(data + 2);
        fill(1);
        fill(2);
        for (uint256 i = 10; i < 15; i++) fill(i);
        address[] memory l = new address[](2);
        l[0] = A;
        l[1] = B;
        list = l;
        address[2] memory p = [A, B];
        pair = p;
        address[5] memory f = [A, B, A, B, A];
        assembly { mstore(f, not(0)) }
        five = f;
        return (wordAt(data), wordAt(data + 1), wordAt(data + 2), wordAt(1), wordAt(2), wordAt(10), wordAt(14));
    }

    function calldataWrite(address[] calldata value) external returns (bytes32, bytes32) {
        uint256 data = dataSlot(0);
        put(0, bytes32(uint256(2)));
        fill(data);
        fill(data + 1);
        list = value;
        return (wordAt(data), wordAt(data + 1));
    }

    // An element's typed write, push, pop and delete keep the upper 96 bits of its word.
    function elementWrites() external returns (bytes32 pushed, bytes32 assigned, bytes32 popped, bytes32 deleted) {
        uint256 data = dataSlot(0);
        fill(data);
        fill(data + 1);
        fill(data + 2);
        list.push(A);
        list.push(A);
        list[1] = B;
        list.push(B);
        list.pop();
        delete pair[1];
        fill(2);
        delete pair[1];
        return (wordAt(data), wordAt(data + 1), wordAt(data + 2), wordAt(2));
    }

    // A struct's address alone in its word: read, write, copies and delete.
    function structReads() external returns (bool memberLow, bool valueLow) {
        fill(6);
        fill(7);
        memberLow = holder.who == MAX;
        Holder memory value = holder;
        valueLow = value.who == MAX;
    }

    function structWrites() external returns (bytes32 member, bytes32 fromMemory, bytes32 amount, bytes32 copied,
        bytes32 copiedAmount)
    {
        fill(6);
        holder.who = A;
        member = wordAt(6);
        fill(6);
        fill(7);
        holder = Holder(B, 9);
        fromMemory = wordAt(6);
        amount = wordAt(7);
        fill(6);
        fill(7);
        put(8, MIXED);
        put(9, bytes32(uint256(7)));
        holder = otherHolder;
        copied = wordAt(6);
        copiedAmount = wordAt(7);
    }

    function structDelete() external returns (bytes32, bytes32) {
        fill(6);
        fill(7);
        delete holder;
        return (wordAt(6), wordAt(7));
    }

    // In a hashed page: a struct member, and a mapping value written fresh, again, then deleted.
    function hashedWrites() external returns (bytes32 member, bytes32 deleted, bytes32 fresh, bytes32 again,
        bytes32 cleared, bool gone)
    {
        uint256 slot = holderSlot(1);
        fill(slot);
        fill(slot + 1);
        holders[1].who = A;
        member = wordAt(slot);
        delete holders[1];
        deleted = wordAt(slot);
        uint256 owner = ownerSlot(5);
        owners[5] = A;
        fresh = wordAt(owner);
        owners[5] = B;
        again = wordAt(owner);
        delete owners[5];
        cleared = wordAt(owner);
        gone = owners[5] == address(0);
    }

    // Elements of an array's data written below, then past, the words already stored.
    function rangeWrites() external returns (bytes32, bytes32, bytes32) {
        uint256 data = dataSlot(0);
        put(0, bytes32(uint256(2)));
        list[1] = A;
        list[0] = B;
        list.push(A);
        return (wordAt(data), wordAt(data + 1), wordAt(data + 2));
    }
}

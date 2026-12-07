// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// Public getters that return several members of one struct: every member is read at the struct's first slot,
/// reached through a mapping, two mappings, an array or an array inside a mapping.
contract StructGetterSlots {
    struct Three { uint256 a; uint256 b; uint256 c; }
    struct Packed { uint64 a; bytes20 tag; uint32 b; uint256 big; bool flag; }
    struct Texts { uint256 id; string name; uint256 count; }
    struct One { uint256 only; uint256[] hidden; }

    mapping(uint256 => Three) public byId;
    mapping(uint256 => mapping(uint256 => Three)) public nested;
    mapping(uint256 => Packed) public packed;
    mapping(uint256 => Texts) public texts;
    mapping(uint256 => One) public ones;
    Three[] public list;
    Three public single;
    mapping(uint256 => Three[]) public lists;
    Three[3] public fixedList;

    constructor() {
        set(1, 10, 20, 30);
        set(2, 40, 50, 60);
    }

    function set(uint256 id, uint256 a, uint256 b, uint256 c) public returns (uint256) {
        byId[id] = Three(a, b, c);
        nested[id][id + 1] = Three(a + 1, b + 1, c + 1);
        packed[id] = Packed(uint64(a), bytes20(uint160(c)), uint32(b), a + b + c, true);
        texts[id] = Texts(a, "name", c);
        ones[id].only = a + c;
        list.push(Three(a, b, c));
        single = Three(c, b, a);
        lists[id].push(Three(a, a, a));
        lists[id].push(Three(b, b, b));
        fixedList[id % 3] = Three(c, c, c);
        return list.length;
    }
}

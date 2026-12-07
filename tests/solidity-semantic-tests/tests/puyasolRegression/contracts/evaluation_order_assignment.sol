// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);

/// `=` with effects on both sides: the value against the index, key or member path of its target, in a storage
/// array (fixed and dynamic, one and two dimensions), a mapping, a struct member, storage bytes and a memory array;
/// chained assignments; an assignment used as an operand; which side's failure is reported.
/// `next` returns a counter and advances it. Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderAssignment {
    struct Record { uint256 a; uint256 b; }

    uint256 total;
    uint256 zero;
    uint256 cursor;
    uint256[4] slots;
    uint256[] list;
    uint256[3][3] grid;
    mapping(uint256 => uint256) map;
    mapping(uint256 => mapping(uint256 => uint256)) nested;
    Record[3] records;
    bytes raw;

    function burn() internal returns (uint256) { total -= 1; return total; }
    function next() internal returns (uint256) { return cursor++; }
    function fail(uint256 position) internal pure returns (uint256) { revert At(position); }
    function grow() internal returns (uint256) { list.push(7); return 8; }

    function assign_index_next_next() external returns (uint256, uint256, uint256) {
        cursor = 0;
        delete slots;
        slots[next()] = next() + 5;
        return (slots[0], slots[1], cursor);
    }
    function assign_index_read_next() external returns (uint256, uint256, uint256) {
        cursor = 0;
        slots = [uint256(1), 2, 3, 4];
        slots[cursor] = next() + 5;
        return (slots[0], slots[1], cursor);
    }
    function assign_index_sub_call() external returns (uint256, uint256) {
        total = 10;
        delete slots;
        slots[total - 9] = burn();
        return (slots[0], slots[1]);
    }
    function assign_index_call_sub() external returns (uint256, uint256) {
        total = 10;
        delete slots;
        slots[burn() - 8] = total - 1;
        return (slots[0], slots[1]);
    }
    function assign_index_bound_after_value() external returns (uint256) {
        total = 4;
        delete slots;
        slots[total] = burn();
        return slots[3];
    }
    function assign_dynamic_next_next() external returns (uint256, uint256, uint256) {
        cursor = 0;
        list = new uint256[](2);
        list[next()] = next() + 5;
        return (list[0], list[1], cursor);
    }
    function assign_dynamic_last_after_push() external returns (uint256, uint256, uint256) {
        list = new uint256[](2);
        list[list.length - 1] = grow();
        return (list.length, list[1], list[2]);
    }
    function assign_pushed_slot_length() external returns (uint256, uint256) {
        delete list;
        list.push() = list.length + 5;
        return (list.length, list[0]);
    }
    function assign_grid_next_next_next() external returns (uint256, uint256, uint256) {
        cursor = 0;
        delete grid;
        grid[next()][next()] = next() + 5;
        return (grid[0][1], grid[1][2], cursor);
    }
    function assign_mapping_next_next() external returns (uint256, uint256) {
        cursor = 0;
        map[0] = 0;
        map[1] = 0;
        map[next()] = next() + 5;
        return (map[0], map[1]);
    }
    function assign_mapping_call_read() external returns (uint256, uint256) {
        total = 10;
        map[9] = 0;
        map[10] = 0;
        map[burn()] = total;
        return (map[9], map[10]);
    }
    function assign_nested_mapping_next_next_next() external returns (uint256, uint256) {
        cursor = 0;
        nested[0][1] = 0;
        nested[1][2] = 0;
        nested[next()][next()] = next() + 5;
        return (nested[0][1], nested[1][2]);
    }
    function assign_member_next_next() external returns (uint256, uint256) {
        cursor = 0;
        delete records;
        records[next()].b = next() + 5;
        return (records[0].b, records[1].b);
    }
    function assign_struct_next_next_next() external returns (uint256, uint256, uint256, uint256) {
        cursor = 0;
        delete records;
        records[next()] = Record(next() + 5, next() + 5);
        return (records[0].a, records[0].b, records[2].a, records[2].b);
    }
    function assign_bytes_next_next() external returns (bytes memory) {
        cursor = 0;
        raw = "....";
        raw[next()] = bytes1(uint8(next() + 0x41));
        return raw;
    }
    function assign_memory_next_next() external returns (uint256, uint256, uint256) {
        cursor = 0;
        uint256[4] memory m;
        m[next()] = next() + 5;
        return (m[0], m[1], cursor);
    }
    function assign_memory_call_sub() external returns (uint256, uint256) {
        total = 10;
        uint256[4] memory m;
        m[burn() - 8] = total - 1;
        return (m[0], m[1]);
    }
    function assign_memory_member_next_next() external returns (uint256, uint256) {
        cursor = 0;
        Record[2] memory pairs;
        pairs[next()].b = next() + 5;
        return (pairs[0].b, pairs[1].b);
    }

    function assign_chain_call() external returns (uint256 a, uint256 b, uint256) {
        total = 10;
        a = b = burn();
        return (a, b, total);
    }
    function assign_chain_next_next_next() external returns (uint256, uint256, uint256, uint256) {
        cursor = 0;
        delete slots;
        slots[next()] = slots[next()] = next() + 5;
        return (slots[0], slots[1], slots[2], cursor);
    }
    function assign_value_plus_read() external returns (uint256 r, uint256 x) {
        total = 10;
        x = 1;
        r = (x = burn()) + x;
    }
    function assign_read_plus_value() external returns (uint256 r, uint256 x) {
        total = 10;
        x = 1;
        r = x + (x = burn());
    }
    function assign_state_from_read_plus_call() external returns (uint256) {
        total = 10;
        total = total + burn();
        return total;
    }

    // Which failure is reported.
    function assign_fail_fail() external returns (uint256) { slots[fail(1)] = fail(2); return 0; }
    function assign_bound_fail() external returns (uint256) { total = 10; slots[total] = fail(2); return 0; }
    function assign_fail_div() external returns (uint256) { total = 10; slots[fail(1)] = total / zero; return 0; }
    function assign_grid_fail_fail_fail() external returns (uint256) { grid[fail(1)][fail(2)] = fail(3); return 0; }
    function assign_grid_bound_fail() external returns (uint256) { total = 10; grid[total][fail(2)] = 1; return 0; }
    function assign_mapping_fail_fail() external returns (uint256) { map[fail(1)] = fail(2); return 0; }
    function assign_memory_fail_fail() external pure returns (uint256) {
        uint256[4] memory m;
        m[fail(1)] = fail(2);
        return m[0];
    }
    function assign_memory_bound_fail() external returns (uint256) {
        total = 10;
        uint256[4] memory m;
        m[total] = fail(2);
        return m[0];
    }
}

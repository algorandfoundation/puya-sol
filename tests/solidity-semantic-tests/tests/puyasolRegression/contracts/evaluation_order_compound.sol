// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);

/// Every compound assignment: the target's value is read after the right side ran (`total += burn()`), and the
/// right side runs before the target's index (`slots[next()] += next() + 2`); the same on a mapping, a struct
/// member, a dynamic array, a memory array and a local; which side's failure is reported.
/// `next` returns a counter and advances it. Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderCompound {
    struct Record { uint256 a; uint256 b; }

    uint256 total;
    uint256 zero;
    uint256 cursor;
    uint8 small;
    uint256[4] slots;
    uint256[] list;
    uint256[3][3] grid;
    mapping(uint256 => uint256) map;
    Record[3] records;

    function burn() internal returns (uint256) { total -= 1; return total; }
    function bump() internal returns (uint8) { small += 1; return small; }
    function next() internal returns (uint256) { return cursor++; }
    function fail(uint256 position) internal pure returns (uint256) { revert At(position); }
    function fill() internal { cursor = 0; slots = [uint256(12), 24, 36, 48]; }
    function touchSlot() internal returns (uint256) { slots[0] += 10; return 1; }
    function touchList() internal returns (uint256) { list[0] += 10; return 1; }
    function touchMap() internal returns (uint256) { map[0] += 10; return 1; }
    function touchRecord() internal returns (uint256) { records[0].a += 10; return 1; }
    function touchMemory(uint256[4] memory m) internal pure returns (uint256) { m[0] += 10; return 1; }

    // The target is read after the right side ran.
    function add_state_call() external returns (uint256) { total = 10; total += burn(); return total; }
    function sub_state_call() external returns (uint256) { total = 10; total -= burn(); return total; }
    function mul_state_call() external returns (uint256) { total = 10; total *= burn(); return total; }
    function div_state_call() external returns (uint256) { total = 10; total /= burn() - 4; return total; }
    function mod_state_call() external returns (uint256) { total = 10; total %= burn(); return total; }
    function or_state_call() external returns (uint256) { total = 10; total |= burn(); return total; }
    function and_state_call() external returns (uint256) { total = 10; total &= burn(); return total; }
    function xor_state_call() external returns (uint256) { total = 10; total ^= burn(); return total; }
    function shl_state_call() external returns (uint256) { total = 10; total <<= burn() - 8; return total; }
    function shr_state_call() external returns (uint256) { total = 10; total >>= burn() - 8; return total; }
    function add_narrow_state_call() external returns (uint8) { small = 5; small += bump(); return small; }
    function add_slot_writer() external returns (uint256) { fill(); slots[0] += touchSlot(); return slots[0]; }
    function add_list_writer() external returns (uint256) {
        list = new uint256[](1);
        list[0] += touchList();
        return list[0];
    }
    function add_mapping_writer() external returns (uint256) { map[0] = 1; map[0] += touchMap(); return map[0]; }
    function add_member_writer() external returns (uint256) {
        records[0].a = 1;
        records[0].a += touchRecord();
        return records[0].a;
    }
    function add_memory_writer() external pure returns (uint256) {
        uint256[4] memory m;
        m[0] += touchMemory(m);
        return m[0];
    }
    function sub_unchecked_state_call() external returns (uint256) {
        total = 10;
        unchecked { total -= burn(); }
        return total;
    }
    function add_local_assignment() external pure returns (uint256 x) { x = 1; x += (x = 3); }
    function sub_local_post() external pure returns (uint256 x) { x = 5; x -= x++; }

    // The right side runs before the target's index.
    function add_index_next_next() external returns (uint256, uint256) {
        fill();
        slots[next()] += next() + 2;
        return (slots[0], slots[1]);
    }
    function sub_index_next_next() external returns (uint256, uint256) {
        fill();
        slots[next()] -= next() + 2;
        return (slots[0], slots[1]);
    }
    function mul_index_next_next() external returns (uint256, uint256) {
        fill();
        slots[next()] *= next() + 2;
        return (slots[0], slots[1]);
    }
    function div_index_next_next() external returns (uint256, uint256) {
        fill();
        slots[next()] /= next() + 2;
        return (slots[0], slots[1]);
    }
    function mod_index_next_next() external returns (uint256, uint256) {
        fill();
        slots[next()] %= next() + 5;
        return (slots[0], slots[1]);
    }
    function or_index_next_next() external returns (uint256, uint256) {
        fill();
        slots[next()] |= next() + 2;
        return (slots[0], slots[1]);
    }
    function and_index_next_next() external returns (uint256, uint256) {
        fill();
        slots[next()] &= next() + 8;
        return (slots[0], slots[1]);
    }
    function xor_index_next_next() external returns (uint256, uint256) {
        fill();
        slots[next()] ^= next() + 2;
        return (slots[0], slots[1]);
    }
    function shl_index_next_next() external returns (uint256, uint256) {
        fill();
        slots[next()] <<= next() + 2;
        return (slots[0], slots[1]);
    }
    function shr_index_next_next() external returns (uint256, uint256) {
        fill();
        slots[next()] >>= next() + 2;
        return (slots[0], slots[1]);
    }
    function add_index_read_next() external returns (uint256, uint256) {
        fill();
        slots[cursor] += next() + 2;
        return (slots[0], slots[1]);
    }
    function add_index_sub_call() external returns (uint256, uint256) {
        fill();
        total = 10;
        slots[total - 9] += burn();
        return (slots[0], slots[1]);
    }
    function add_index_bound_after_value() external returns (uint256) {
        fill();
        total = 4;
        slots[total] += burn();
        return slots[3];
    }
    function add_dynamic_next_next() external returns (uint256, uint256) {
        cursor = 0;
        list = new uint256[](2);
        list[next()] += next() + 2;
        return (list[0], list[1]);
    }
    function add_grid_next_next_next() external returns (uint256, uint256) {
        cursor = 0;
        delete grid;
        grid[next()][next()] += next() + 2;
        return (grid[0][1], grid[1][2]);
    }
    function add_mapping_next_next() external returns (uint256, uint256) {
        cursor = 0;
        map[0] = 0;
        map[1] = 0;
        map[next()] += next() + 2;
        return (map[0], map[1]);
    }
    function add_member_next_next() external returns (uint256, uint256) {
        cursor = 0;
        delete records;
        records[next()].b += next() + 2;
        return (records[0].b, records[1].b);
    }
    function add_memory_next_next() external returns (uint256, uint256) {
        cursor = 0;
        uint256[4] memory m;
        m[next()] += next() + 2;
        return (m[0], m[1]);
    }
    function sub_unchecked_index_next_next() external returns (uint256, uint256) {
        fill();
        unchecked { slots[next()] -= next() + 2; }
        return (slots[0], slots[1]);
    }

    // Which failure is reported.
    function add_fail_fail() external returns (uint256) { slots[fail(1)] += fail(2); return 0; }
    function add_bound_fail() external returns (uint256) { total = 10; slots[total] += fail(2); return 0; }
    function add_fail_div() external returns (uint256) { total = 10; slots[fail(1)] += total / zero; return 0; }
    function add_mapping_fail_fail() external returns (uint256) { map[fail(1)] += fail(2); return 0; }
    function add_memory_fail_fail() external pure returns (uint256) {
        uint256[4] memory m;
        m[fail(1)] += fail(2);
        return m[0];
    }
}

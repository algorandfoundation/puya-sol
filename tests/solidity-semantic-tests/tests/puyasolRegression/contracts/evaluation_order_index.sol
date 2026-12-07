// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);

/// Index access with effects in the base and in each index (`grid[next()][next()]`), calldata slices
/// (`data[next():total - 6]`), `delete` of an indexed target and `push` with an argument that pushes; which
/// operand's failure is reported. `next` returns a counter and advances it. Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderIndex {
    struct Record { uint256 a; uint256 b; }

    uint256 total;
    uint256 zero;
    uint256 cursor;
    uint256[4] slots;
    uint256[] list;
    bytes32 word;
    uint256[3][3] grid;
    mapping(uint256 => uint256) map;
    mapping(uint256 => mapping(uint256 => uint256)) nested;
    Record[3] records;

    function burn() internal returns (uint256) { total -= 1; return total; }
    function next() internal returns (uint256) { return cursor++; }
    function fail(uint256 position) internal pure returns (uint256) { revert At(position); }
    function grow() internal returns (uint256) { list.push(7); return 8; }
    function pushed() internal returns (uint256) { list.push(7); return list.length - 1; }
    function rewrite() internal returns (uint256) { word = bytes32(uint256(0xbb) << 248); return 0; }
    function restock() internal returns (uint256) { slots[0] = 9; return 0; }
    function number() internal { grid = [[uint256(0), 1, 2], [uint256(10), 11, 12], [uint256(20), 21, 22]]; }
    function row() internal returns (uint256[3] memory r) {
        r = [cursor, cursor + 10, cursor + 20];
        cursor += 1;
    }

    function index_grid_next_next() external returns (uint256) { number(); cursor = 0; return grid[next()][next()]; }
    function index_grid_call_sub() external returns (uint256) {
        number();
        total = 10;
        return grid[burn() - 9][total - 8];
    }
    function index_grid_sub_call() external returns (uint256) {
        number();
        total = 10;
        return grid[total - 9][burn() - 8];
    }
    function index_memory_next_next() external returns (uint256) {
        uint256[3][3] memory m = [[uint256(0), 1, 2], [uint256(10), 11, 12], [uint256(20), 21, 22]];
        cursor = 0;
        return m[next()][next()];
    }
    function index_nested_mapping_next_next() external returns (uint256) {
        nested[0][1] = 1;
        nested[1][0] = 10;
        cursor = 0;
        return nested[next()][next()];
    }
    function index_member_next() external returns (uint256) {
        records[0] = Record(1, 2);
        records[1] = Record(11, 12);
        cursor = 0;
        return records[next()].b * 100 + records[next()].a;
    }
    function index_call_result_next() external returns (uint256) { cursor = 0; return row()[next()]; }
    function index_word_then_writer() external returns (bytes1) {
        word = bytes32(uint256(0xaa) << 248);
        return word[rewrite()];
    }
    function index_local_word_then_assignment() external pure returns (bytes1) {
        bytes32 w = bytes32(uint256(0xaa) << 248);
        return w[uint256(w = bytes32(uint256(0xbb) << 248)) & 0];
    }
    function index_storage_array_then_writer() external returns (uint256) {
        slots = [uint256(1), 2, 3, 4];
        return slots[restock()];
    }
    function index_length_after_pushing_index() external returns (uint256) {
        delete list;
        list.push(1);
        return list[pushed()];
    }
    function index_memory_then_rebinding() external pure returns (uint256) {
        uint256[] memory a = new uint256[](1);
        uint256[] memory b = new uint256[](1);
        a[0] = 1;
        b[0] = 2;
        return a[(a = b).length - 1];
    }
    function index_elements_sum() external returns (uint256) {
        slots = [uint256(1), 2, 3, 4];
        cursor = 0;
        return slots[next()] * 100 + slots[next()] * 10 + slots[next()];
    }
    function index_mapping_call() external returns (uint256) {
        total = 10;
        map[9] = 90;
        map[10] = 100;
        return map[burn()] + total;
    }
    function index_bound_after_call() external returns (uint256) {
        slots = [uint256(1), 2, 3, 4];
        total = 4;
        return burn() * 10 + slots[total];
    }

    // Which failure is reported.
    function index_fail_fail() external view returns (uint256) { return grid[fail(1)][fail(2)]; }
    function index_bound_fail() external returns (uint256) { total = 10; return grid[total][fail(2)]; }
    function index_fail_bound() external returns (uint256) { total = 10; return grid[fail(1)][total]; }
    function index_memory_fail_fail() external pure returns (uint256) {
        uint256[3][3] memory m;
        return m[fail(1)][fail(2)];
    }
    function index_memory_bound_fail() external returns (uint256) {
        uint256[3][3] memory m;
        total = 10;
        return m[total][fail(2)];
    }
    function index_mapping_fail_fail() external view returns (uint256) { return nested[fail(1)][fail(2)]; }

    function slice_next_sub(bytes calldata data) external returns (bytes memory) {
        cursor = 1;
        total = 10;
        return data[next():total - 6];
    }
    function slice_next_next(bytes calldata data) external returns (bytes memory) {
        cursor = 1;
        return data[next():next() + 3];
    }
    function slice_index_next(bytes calldata data) external returns (bytes1) {
        cursor = 1;
        return data[next():next() + 3][next() - 2];
    }
    function slice_array_next_sub(uint256[] calldata values) external returns (uint256[] memory) {
        cursor = 1;
        total = 10;
        return values[next():total - 6];
    }
    function slice_fail_fail(bytes calldata data) external pure returns (bytes memory) { return data[fail(1):fail(2)]; }
    function slice_past_end_fail(bytes calldata data) external returns (bytes memory) {
        total = 10;
        return data[total:fail(2)];
    }

    function delete_index_next() external returns (uint256, uint256, uint256) {
        slots = [uint256(1), 2, 3, 4];
        cursor = 1;
        delete slots[next()];
        return (slots[1], slots[2], cursor);
    }
    function delete_grid_next_next() external returns (uint256, uint256) {
        number();
        cursor = 1;
        delete grid[next()][next()];
        return (grid[1][2], grid[2][1]);
    }
    function delete_grid_call_sub() external returns (uint256, uint256) {
        number();
        total = 3;
        delete grid[burn()][total - 1];
        return (grid[2][1], grid[2][2]);
    }
    function delete_mapping_call() external returns (uint256, uint256) {
        total = 10;
        map[9] = 90;
        map[10] = 100;
        delete map[burn()];
        return (map[9], map[10]);
    }
    function delete_member_next() external returns (uint256, uint256) {
        records[1] = Record(11, 12);
        records[2] = Record(21, 22);
        cursor = 1;
        delete records[next()].b;
        return (records[1].b, records[2].b);
    }
    function delete_memory_next() external returns (uint256, uint256) {
        uint256[4] memory m = [uint256(1), 2, 3, 4];
        cursor = 1;
        delete m[next()];
        return (m[1], m[2]);
    }
    function delete_fail_fail() external returns (uint256) { delete grid[fail(1)][fail(2)]; return 0; }

    function push_value_that_pushes() external returns (uint256, uint256, uint256) {
        delete list;
        list.push(grow());
        return (list.length, list[0], list[1]);
    }
    function push_length_plus_push() external returns (uint256, uint256, uint256) {
        delete list;
        list.push(list.length * 10 + grow());
        return (list.length, list[0], list[1]);
    }
    function increment_element_next() external returns (uint256, uint256, uint256) {
        slots = [uint256(1), 2, 3, 4];
        cursor = 1;
        slots[next()]++;
        return (slots[1], slots[2], cursor);
    }
}

// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);

/// `++`, `--` and assignments inside larger expressions, on a local, a state variable and an index, and the three
/// operands of `addmod` and `mulmod`. Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderIncrements {
    uint256 total;
    uint256 zero;
    uint256 count;
    uint256[4] slots;

    function burn() internal returns (uint256) { total -= 1; return total; }
    function fail(uint256 position) internal pure returns (uint256) { revert At(position); }

    function local_post_plus_read() external pure returns (uint256 r, uint256 i) { i = 5; r = i++ + i; }
    function local_read_plus_post() external pure returns (uint256 r, uint256 i) { i = 5; r = i + i++; }
    function local_post_plus_post() external pure returns (uint256 i) { i = 5; i = i++ + i++; }
    function local_pre_minus_post() external pure returns (uint256 r, uint256 i) { i = 5; r = ++i * 10 - i++; }
    function local_post_times_pre() external pure returns (uint256 r, uint256 i) { i = 5; r = i++ * ++i; }
    function local_decrements() external pure returns (uint256 r, uint256 i) { i = 5; r = i-- * 10 - --i; }
    function local_assignment_plus_read() external pure returns (uint256 r, uint256 i) { i = 5; r = (i = 7) + i; }
    function local_read_plus_assignment() external pure returns (uint256 r, uint256 i) { i = 5; r = i + (i = 7); }
    function local_read_plus_compound() external pure returns (uint256 r, uint256 i) { i = 5; r = i + (i += 2); }
    function local_narrow_post_plus_read() external pure returns (uint8 r, uint8 i) { i = 5; r = i++ + i; }
    function local_unchecked_post_minus_read() external pure returns (uint256 r, uint256 i) {
        i = 5;
        unchecked { r = i++ - i; }
    }

    function state_post_plus_read() external returns (uint256 r, uint256) {
        count = 5;
        r = count++ + count;
        return (r, count);
    }
    function state_read_plus_post() external returns (uint256 r, uint256) {
        count = 5;
        r = count + count++;
        return (r, count);
    }
    function state_post_plus_post() external returns (uint256) { count = 5; count = count++ + count++; return count; }
    function state_pre_minus_post() external returns (uint256 r, uint256) {
        count = 5;
        r = ++count * 10 - count++;
        return (r, count);
    }
    function state_assignment_plus_read() external returns (uint256 r, uint256) {
        count = 5;
        r = (count = 7) + count;
        return (r, count);
    }
    function state_read_plus_compound() external returns (uint256 r, uint256) {
        count = 5;
        r = count + (count += 2);
        return (r, count);
    }
    function state_delete_plus_read() external returns (uint256 r, uint256) {
        count = 5;
        r = clear() + count;
        return (r, count);
    }
    function clear() internal returns (uint256) { delete count; return 1; }

    // An index and a value that share a counter.
    function memory_index_post_value_read() external pure returns (uint256, uint256, uint256) {
        uint256[3] memory a;
        uint256 i = 0;
        a[i++] = i;
        return (a[0], a[1], i);
    }
    function memory_index_read_value_post() external pure returns (uint256, uint256, uint256) {
        uint256[3] memory a;
        uint256 i = 0;
        a[i] = 7 + i++;
        return (a[0], a[1], i);
    }
    function memory_index_post_value_post() external pure returns (uint256, uint256, uint256) {
        uint256[3] memory a;
        uint256 i = 0;
        a[i++] = 7 + i++;
        return (a[0], a[1], i);
    }
    function memory_index_post_compound_read() external pure returns (uint256, uint256, uint256) {
        uint256[3] memory a = [uint256(10), 20, 30];
        uint256 i = 0;
        a[i++] += i;
        return (a[0], a[1], i);
    }
    function storage_index_post_value_read() external returns (uint256, uint256, uint256) {
        delete slots;
        uint256 i = 0;
        slots[i++] = i;
        return (slots[0], slots[1], i);
    }
    function storage_index_state_post_value_read() external returns (uint256, uint256, uint256) {
        delete slots;
        count = 0;
        slots[count++] = 7 + count;
        return (slots[0], slots[1], count);
    }
    function storage_index_state_post_compound_read() external returns (uint256, uint256, uint256) {
        slots = [uint256(10), 20, 30, 40];
        count = 0;
        slots[count++] += count;
        return (slots[0], slots[1], count);
    }
    function storage_element_post_plus_element() external returns (uint256 r, uint256, uint256) {
        slots = [uint256(10), 20, 30, 40];
        count = 0;
        r = slots[count++]++ * 100 + slots[count++];
        return (r, slots[0], slots[1]);
    }

    function addmod_call_sub_sub() external returns (uint256) {
        total = 10;
        return addmod(burn(), total - 1, total - 2);
    }
    function addmod_read_call_read() external returns (uint256) { total = 10; return addmod(total, burn(), total - 2); }
    function addmod_calls() external returns (uint256) { total = 10; return addmod(burn(), burn(), burn()); }
    function addmod_fail_fail_fail() external returns (uint256) {
        total = 10;
        return addmod(fail(1), fail(2), fail(3));
    }
    function addmod_fail_read_zero() external returns (uint256) { total = 10; return addmod(fail(1), total, zero); }
    function addmod_read_fail_zero() external returns (uint256) { total = 10; return addmod(total, fail(2), zero); }
    function addmod_div_fail_fail() external returns (uint256) {
        total = 10;
        return addmod(total / zero, fail(2), fail(3));
    }
    function mulmod_call_sub_sub() external returns (uint256) {
        total = 10;
        return mulmod(burn(), total - 1, total - 2);
    }
    function mulmod_calls() external returns (uint256) { total = 10; return mulmod(burn(), burn(), burn() + 4); }
    function mulmod_fail_fail_fail() external returns (uint256) {
        total = 10;
        return mulmod(fail(1), fail(2), fail(3));
    }
    function mulmod_fail_fail_div() external returns (uint256) {
        total = 10;
        return mulmod(fail(1), fail(2), total / zero);
    }
    function mulmod_fail_read_zero() external returns (uint256) { total = 10; return mulmod(fail(1), total, zero); }
}

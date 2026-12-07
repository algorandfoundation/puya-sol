// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

/// A storage array, storage bytes or a memory array as an operand beside a later operand that writes it: when the
/// operand's value is taken. `grow` pushes to `list` and `extend` to `raw`; both return 8.
/// Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderReferences {
    struct Holder { uint256[] values; uint256 n; }

    uint256[] list;
    bytes raw;
    string name;
    uint256 total;
    Holder holder;

    function grow() internal returns (uint256) { list.push(7); return 8; }
    function extend() internal returns (bytes1) { raw.push(0x37); return 0x38; }
    function rename() internal returns (string memory) { name = "new"; return "+"; }
    function set(uint256[] memory values) internal pure returns (uint256) { values[0] = 5; return 8; }
    function count(uint256[] memory values, uint256 n) internal pure returns (uint256) {
        return values.length * 100 + n;
    }
    function first(uint256[] memory values, uint256 n) internal pure returns (uint256) { return values[0] * 100 + n; }
    function pointer() internal returns (Holder storage) { total -= 1; return holder; }
    function seed() internal { list = new uint256[](2); raw = "ab"; name = "old"; }

    function internal_storage_array_writer() external returns (uint256) { seed(); return count(list, grow()); }
    function internal_memory_array_writer() external pure returns (uint256) {
        uint256[] memory m = new uint256[](1);
        return first(m, set(m));
    }
    function tuple_storage_array_writer() external returns (uint256[] memory, uint256) {
        seed();
        return (list, grow());
    }
    function tuple_storage_bytes_writer() external returns (bytes memory, bytes1) { seed(); return (raw, extend()); }
    function tuple_storage_string_writer() external returns (string memory, string memory) {
        seed();
        return (name, rename());
    }
    function tuple_member_of_pointer_call_sub() external returns (uint256, uint256) {
        total = 10;
        holder.n = 3;
        return (pointer().n, total - 1);
    }
    function tuple_array_of_pointer_call_sub() external returns (uint256[] memory, uint256) {
        total = 10;
        holder.values = new uint256[](2);
        return (pointer().values, total - 1);
    }
    function declare_storage_array_writer() external returns (uint256, uint256) {
        seed();
        (uint256[] memory copy, uint256 n) = (list, grow());
        return (copy.length, n);
    }
    function struct_storage_array_writer() external returns (uint256, uint256) {
        seed();
        Holder memory h = Holder(list, grow());
        return (h.values.length, h.n);
    }
    function array_of_storage_arrays_writer() external returns (uint256, uint256) {
        seed();
        uint256[][2] memory both = [list, new uint256[](grow())];
        return (both[0].length, both[1].length);
    }
    function packed_storage_bytes_writer() external returns (bytes memory) {
        seed();
        return abi.encodePacked(raw, extend());
    }
    function concat_storage_bytes_writer() external returns (bytes memory) {
        seed();
        return bytes.concat(raw, extend());
    }
    function concat_storage_string_writer() external returns (string memory) {
        seed();
        return string.concat(name, rename());
    }
    function keccak_storage_bytes_writer() external returns (bytes32) {
        seed();
        return keccak256(abi.encodePacked(raw, extend()));
    }
    function length_storage_array_writer() external returns (uint256) { seed(); return list.length * 100 + grow(); }
}

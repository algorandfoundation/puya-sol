// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);

interface Mixing {
    function mix(uint256 a, uint256 b) external returns (uint256);
}

/// The elements of an inline array and the operands of `abi.encode`, `abi.encodePacked`,
/// `abi.encodeWithSelector`, `abi.encodeWithSignature`, `abi.encodeCall`, `abi.decode` of an encoding,
/// `bytes.concat`, `string.concat` and a hash of an encoding. Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderEncoding {
    uint256 total;
    uint256 zero;
    uint256 cursor;
    uint8 small;

    function burn() internal returns (uint256) { total -= 1; return total; }
    function bump() internal returns (uint8) { small += 1; return small; }
    function next() internal returns (uint256) { return cursor++; }
    function fail(uint256 position) internal pure returns (uint256) { revert At(position); }
    function tag() internal returns (bytes4) { total -= 1; return bytes4(uint32(total)); }
    function chunk() internal returns (bytes memory) { total -= 1; return abi.encodePacked(uint8(total)); }
    function failChunk(uint256 position) internal pure returns (bytes memory) { revert At(position); }
    function word() internal returns (string memory) { total -= 1; return total % 2 == 1 ? "odd" : "even"; }
    function failWord(uint256 position) internal pure returns (string memory) { revert At(position); }

    function array_call_read_call() external returns (uint256[3] memory) { total = 10; return [burn(), total, burn()]; }
    function array_call_sub_call() external returns (uint256[3] memory) {
        total = 10;
        return [burn(), total - 1, burn()];
    }
    function array_sub_call() external returns (uint256[2] memory) { total = 10; return [total - 1, burn()]; }
    function array_call_div_mod() external returns (uint256[3] memory) {
        total = 10;
        return [burn(), total / 2, total % 7];
    }
    function array_narrow_call_add() external returns (uint8[2] memory) { small = 5; return [bump(), small + 1]; }
    function array_call_conditional() external returns (uint256[2] memory) {
        total = 10;
        return [burn(), total > 9 ? 1 : 2];
    }
    function array_nested() external returns (uint256[2][2] memory) {
        total = 10;
        return [[burn(), total - 1], [total - 1, burn()]];
    }
    function array_element_next() external returns (uint256, uint256) {
        total = 10;
        cursor = 1;
        return ([burn(), total - 1, burn()][next()], cursor);
    }
    function array_fail_fail() external pure returns (uint256[2] memory) { return [fail(1), fail(2)]; }
    function array_fail_div() external returns (uint256[2] memory) { total = 10; return [fail(1), total / zero]; }
    function array_div_fail() external returns (uint256[2] memory) { total = 10; return [total / zero, fail(2)]; }

    function encode_read_call() external returns (bytes memory) { total = 10; return abi.encode(total, burn()); }
    function encode_call_sub() external returns (bytes memory) { total = 10; return abi.encode(burn(), total - 1); }
    function encode_sub_call() external returns (bytes memory) { total = 10; return abi.encode(total - 1, burn()); }
    function encode_call_sub_call() external returns (bytes memory) {
        total = 10;
        return abi.encode(burn(), total - 1, burn());
    }
    function encode_fail_fail() external pure returns (bytes memory) { return abi.encode(fail(1), fail(2)); }
    function encode_fail_div() external returns (bytes memory) { total = 10; return abi.encode(fail(1), total / zero); }
    function encode_div_fail() external returns (bytes memory) { total = 10; return abi.encode(total / zero, fail(2)); }
    function decode_encode_call_sub() external returns (uint256, uint256) {
        total = 10;
        return abi.decode(abi.encode(burn(), total - 1), (uint256, uint256));
    }

    function packed_read_call() external returns (bytes memory) { total = 10; return abi.encodePacked(total, burn()); }
    function packed_call_sub_call() external returns (bytes memory) {
        total = 10;
        return abi.encodePacked(burn(), total - 1, burn());
    }
    function packed_narrow_call_add() external returns (bytes memory) {
        small = 5;
        return abi.encodePacked(bump(), small + 1);
    }
    function packed_fail_fail() external pure returns (bytes memory) { return abi.encodePacked(fail(1), fail(2)); }

    function selector_call_sub() external returns (bytes memory) {
        total = 10;
        return abi.encodeWithSelector(0x12345678, burn(), total - 1);
    }
    function selector_call_call_sub() external returns (bytes memory) {
        total = 10;
        return abi.encodeWithSelector(tag(), burn(), total - 1);
    }
    function selector_sub_call() external returns (bytes memory) {
        total = 10;
        return abi.encodeWithSelector(bytes4(uint32(total - 1)), tag());
    }
    function selector_fail_fail() external pure returns (bytes memory) {
        return abi.encodeWithSelector(bytes4(uint32(fail(1))), fail(2));
    }
    function signature_call_sub() external returns (bytes memory) {
        total = 10;
        return abi.encodeWithSignature("mix(uint256,uint256)", burn(), total - 1);
    }
    function signature_fail_fail() external pure returns (bytes memory) {
        return abi.encodeWithSignature("mix(uint256,uint256)", fail(1), fail(2));
    }
    function encodecall_call_sub() external returns (bytes memory) {
        total = 10;
        return abi.encodeCall(Mixing.mix, (burn(), total - 1));
    }
    function encodecall_sub_call() external returns (bytes memory) {
        total = 10;
        return abi.encodeCall(Mixing.mix, (total - 1, burn()));
    }
    function encodecall_fail_fail() external pure returns (bytes memory) {
        return abi.encodeCall(Mixing.mix, (fail(1), fail(2)));
    }

    function bytes_concat_call_call() external returns (bytes memory) {
        total = 10;
        return bytes.concat(chunk(), chunk());
    }
    function bytes_concat_call_sub() external returns (bytes memory) {
        total = 10;
        return bytes.concat(chunk(), bytes1(uint8(total - 1)));
    }
    function bytes_concat_sub_call() external returns (bytes memory) {
        total = 10;
        return bytes.concat(bytes1(uint8(total - 1)), chunk());
    }
    function bytes_concat_fail_fail() external pure returns (bytes memory) {
        return bytes.concat(failChunk(1), failChunk(2));
    }
    function bytes_concat_fail_div() external returns (bytes memory) {
        total = 10;
        return bytes.concat(failChunk(1), bytes1(uint8(total / zero)));
    }
    function string_concat_call_conditional() external returns (string memory) {
        total = 10;
        return string.concat(word(), total > 9 ? "+" : "-");
    }
    function string_concat_conditional_call() external returns (string memory) {
        total = 10;
        return string.concat(total > 9 ? "+" : "-", word());
    }
    function string_concat_three_calls() external returns (string memory) {
        total = 10;
        return string.concat(word(), "/", word());
    }
    function string_concat_fail_fail() external pure returns (string memory) {
        return string.concat(failWord(1), failWord(2));
    }

    function keccak_encode_call_sub() external returns (bytes32) {
        total = 10;
        return keccak256(abi.encode(burn(), total - 1));
    }
    function keccak_encode_read_call() external returns (bytes32) {
        total = 10;
        return keccak256(abi.encode(total, burn()));
    }
    function keccak_packed_sub_call() external returns (bytes32) {
        total = 10;
        return keccak256(abi.encodePacked(total - 1, burn()));
    }
    function keccak_concat_call_call() external returns (bytes32) {
        total = 10;
        return keccak256(bytes.concat(chunk(), chunk()));
    }
    function keccak_fail_fail() external pure returns (bytes32) { return keccak256(abi.encode(fail(1), fail(2))); }
    function sha256_encode_call_sub() external returns (bytes32) {
        total = 10;
        return sha256(abi.encode(burn(), total - 1));
    }
    function keccak_call_equals_hash() external returns (bool) {
        total = 10;
        return keccak256(abi.encode(burn())) == keccak256(abi.encode(total - zero));
    }
}

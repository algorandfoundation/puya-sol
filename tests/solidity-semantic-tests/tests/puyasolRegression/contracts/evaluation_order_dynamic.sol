// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);
error Text(string message, uint256 count);
error Blob(uint256 count, bytes data);
error Listed(uint256[] values, string message);

/// Operands of dynamic type (`string`, `bytes`, `uint256[]`, `string[]`) in `emit`, in custom errors (`revert`,
/// `require`) and in `abi.encode`, `abi.encodePacked` and `abi.decode`: calls that return them beside reads and calls
/// of other operands, positional, named and indexed, and storage values beside a later operand that writes them. An
/// indexed dynamic event parameter is compared by its topic (the keccak of its value). `word()` gives "odd" or "even"
/// by the parity of `total` after it lowers it. Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderDynamic {
    event Named(string label, uint256 count);
    event Counted(uint256 count, string label);
    event Raw(bytes data, uint256 count);
    event Series(uint256[] values, uint256 count);
    event Mixed(uint256 count, string label, uint256[] values, bytes data);
    event Tagged(string indexed label, uint256 count, bytes indexed data);
    event Grouped(uint256[] indexed values, string label);
    event Words(string[] words, uint256[2] pair);

    uint256 total;
    uint256 zero;
    string label;
    bytes raw;
    uint256[] list;

    function burn() internal returns (uint256) { total -= 1; return total; }
    function vote(bool value) internal returns (bool) { total -= 1; return value; }
    function fail(uint256 position) internal pure returns (uint256) { revert At(position); }
    function word() internal returns (string memory) { total -= 1; return total % 2 == 1 ? "odd" : "even"; }
    function chunk() internal returns (bytes memory) { total -= 1; return abi.encodePacked(uint16(total)); }
    function series() internal returns (uint256[] memory values) {
        total -= 1;
        values = new uint256[](2);
        values[0] = total;
        values[1] = total * 2;
    }
    function wordList() internal returns (string[] memory values) {
        values = new string[](2);
        values[0] = word();
        values[1] = word();
    }
    function failWord(uint256 position) internal pure returns (string memory) { revert At(position); }
    function failChunk(uint256 position) internal pure returns (bytes memory) { revert At(position); }
    function failSeries(uint256 position) internal pure returns (uint256[] memory) { revert At(position); }
    function rename() internal returns (uint256) { label = "renamed"; return 8; }
    function extend() internal returns (uint256) { raw.push(0x37); return 8; }
    function grow() internal returns (uint256) { list.push(7); return 8; }
    function growWord() internal returns (string memory) { list.push(7); return "grown"; }

    function emit_word_sub() external returns (uint256) { total = 10; emit Named(word(), total - 1); return total; }
    function emit_sub_word() external returns (uint256) { total = 10; emit Counted(total - 1, word()); return total; }
    function emit_read_word() external returns (uint256) { total = 10; emit Counted(total, word()); return total; }
    function emit_chunk_call() external returns (uint256) { total = 10; emit Raw(chunk(), burn()); return total; }
    function emit_series_sub() external returns (uint256) {
        total = 10;
        emit Series(series(), total - 1);
        return total;
    }
    function emit_mixed_calls() external returns (uint256) {
        total = 10;
        emit Mixed(burn(), word(), series(), chunk());
        return total;
    }
    function emit_words_pair() external returns (uint256) {
        total = 10;
        emit Words(wordList(), [burn(), total - 1]);
        return total;
    }
    function emit_named_sub_word() external returns (uint256) {
        total = 10;
        emit Named({count: total - 1, label: word()});
        return total;
    }
    function emit_indexed_word_sub_chunk() external returns (uint256) {
        total = 10;
        emit Tagged(word(), total - 1, chunk());
        return total;
    }
    function emit_indexed_series_word() external returns (uint256) {
        total = 10;
        emit Grouped(series(), word());
        return total;
    }
    function emit_storage_string_writer() external returns (uint256) {
        label = "ab";
        emit Named(label, rename());
        return 0;
    }
    function emit_storage_bytes_writer() external returns (uint256) {
        raw = "ab";
        emit Raw(raw, extend());
        return 0;
    }
    function emit_storage_array_writer() external returns (uint256) {
        delete list;
        list.push(1);
        emit Series(list, grow());
        return 0;
    }
    function emit_indexed_storage_writer() external returns (uint256) {
        label = "ab";
        raw = "cd";
        emit Tagged(label, rename(), raw);
        return 0;
    }
    function emit_fail_fail() external returns (uint256) { emit Named(failWord(1), fail(2)); return 0; }
    function emit_fail_div() external returns (uint256) { total = 10; emit Named(failWord(1), total / zero); return 0; }
    function emit_mixed_fail_fail_fail_fail() external returns (uint256) {
        emit Mixed(fail(1), failWord(2), failSeries(3), failChunk(4));
        return 0;
    }
    function emit_indexed_fail_fail_fail() external returns (uint256) {
        emit Tagged(failWord(1), fail(2), failChunk(3));
        return 0;
    }

    function revert_word_sub() external returns (uint256) { total = 10; revert Text(word(), total - 1); }
    function revert_sub_chunk() external returns (uint256) { total = 10; revert Blob(total - 1, chunk()); }
    function revert_series_word() external returns (uint256) { total = 10; revert Listed(series(), word()); }
    function revert_named_sub_word() external returns (uint256) {
        total = 10;
        revert Text({count: total - 1, message: word()});
    }
    function revert_storage_string_writer() external returns (uint256) { label = "ab"; revert Text(label, rename()); }
    function revert_writer_storage_bytes() external returns (uint256) { raw = "ab"; revert Blob(extend(), raw); }
    function revert_storage_array_writer() external returns (uint256) {
        delete list;
        list.push(1);
        revert Listed(list, growWord());
    }
    function revert_fail_fail() external pure returns (uint256) { revert Text(failWord(1), fail(2)); }
    function revert_named_fail_fail() external pure returns (uint256) {
        revert Text({count: fail(2), message: failWord(1)});
    }
    function require_false_word_sub() external returns (uint256) {
        total = 10;
        require(vote(false), Text(word(), total - 1));
        return total;
    }
    function require_true_fail_fail() external returns (uint256) {
        total = 10;
        require(vote(true), Listed(failSeries(2), failWord(3)));
        return total;
    }

    function encode_word_sub() external returns (bytes memory) { total = 10; return abi.encode(word(), total - 1); }
    function encode_sub_word() external returns (bytes memory) { total = 10; return abi.encode(total - 1, word()); }
    function encode_series_chunk() external returns (bytes memory) { total = 10; return abi.encode(series(), chunk()); }
    function encode_storage_bytes_writer() external returns (bytes memory) {
        raw = "ab";
        return abi.encode(raw, extend());
    }
    function encode_storage_string_writer() external returns (bytes memory) {
        label = "ab";
        return abi.encode(label, rename());
    }
    function encode_storage_array_writer() external returns (bytes memory) {
        delete list;
        list.push(1);
        return abi.encode(list, grow());
    }
    function encode_fail_fail() external pure returns (bytes memory) { return abi.encode(failWord(1), failChunk(2)); }
    function packed_word_chunk_sub() external returns (bytes memory) {
        total = 10;
        return abi.encodePacked(word(), chunk(), total - 1);
    }
    function packed_storage_string_writer() external returns (bytes memory) {
        label = "ab";
        return abi.encodePacked(label, rename());
    }
    function decode_encode_word_sub() external returns (string memory, uint256) {
        total = 10;
        return abi.decode(abi.encode(word(), total - 1), (string, uint256));
    }
    function return_word_sub() external returns (string memory, uint256) { total = 10; return (word(), total - 1); }
    function return_series_chunk() external returns (uint256[] memory, bytes memory) {
        total = 10;
        return (series(), chunk());
    }
}

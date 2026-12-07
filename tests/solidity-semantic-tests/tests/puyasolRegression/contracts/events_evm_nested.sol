// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// --events evm: an indexed array or struct with nested dynamic data logs the
// keccak of solc's in-place encoding (elements and members inline with no
// offsets or length words, nested bytes/string right-padded to 32 bytes).
contract EventsEvmNested {
    struct Entry { address target; uint8 action; bytes4[] selectors; }
    struct Mixed { string name; uint256[2] pair; bytes blob; int16[] deltas; }

    event Names(string[] indexed names);
    event Entries(Entry[] indexed entries, uint256 count);
    event One(Mixed indexed value) anonymous;
    event Grid(bytes[2] indexed pair, uint8[][] indexed cells, int16[] indexed signed);

    function names(string[] calldata values) external { emit Names(values); }

    function namesMemory(string calldata a, string calldata b) external {
        string[] memory values = new string[](2);
        values[0] = a;
        values[1] = b;
        emit Names(values);
    }

    function entries(Entry[] calldata values) external { emit Entries(values, values.length); }

    function entriesMemory(address target, bytes4 selector) external {
        Entry[] memory values = new Entry[](2);
        values[0] = Entry(target, 1, new bytes4[](0));
        bytes4[] memory selectors = new bytes4[](2);
        selectors[0] = selector;
        selectors[1] = ~selector;
        values[1] = Entry(address(0), 2, selectors);
        emit Entries(values, 2);
    }

    function one(Mixed calldata value) external { emit One(value); }

    function grid(bytes[2] calldata pair, uint8[][] calldata cells, int16[] calldata signed) external {
        emit Grid(pair, cells, signed);
    }
}

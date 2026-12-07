// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// A modifier's calldata parameter aliases its argument's calldata, whatever
// the argument expression: it is passed on to internal calldata parameters,
// sliced, bound to a calldata local and read in Yul. One modifier applied
// twice binds each link's parameter on its own, apart from the function's
// same-named parameter.
contract CalldataModifierArgs {
    struct Pair { bytes left; bytes right; }

    bytes1 public lastHead;
    bytes32 public lastWord;
    uint256 public lastTail;

    function head(bytes calldata data) internal pure returns (bytes1) { return data[0]; }

    function size(bytes calldata data) internal pure returns (uint256 n) {
        assembly { n := data.length }
    }

    modifier inspect(bytes calldata data, uint256 expected) {
        require(size(data) == expected, "size");
        bytes calldata rest = data[1:];
        lastTail = rest.length;
        bytes32 word;
        assembly { word := calldataload(data.offset) }
        lastWord = word;
        lastHead = head(data);
        _;
    }

    // A struct parameter: members and the whole value read through its calldata.
    modifier pairCheck(Pair calldata p) {
        lastTail = p.right.length;
        lastHead = head(p.left);
        lastWord = keccak256(abi.encode(p));
        _;
    }

    function structured(Pair calldata pair) external pairCheck(pair) returns (bytes1) {
        return lastHead;
    }

    function direct(bytes calldata data) external inspect(data, data.length) returns (uint256) {
        return data.length;
    }

    function sliced(bytes calldata data) external inspect(data[2:], data.length - 2) returns (bytes1) {
        return lastHead;
    }

    function member(Pair calldata pair, bool right)
        external
        inspect(right ? pair.right : pair.left, right ? pair.right.length : pair.left.length)
        returns (bytes1)
    {
        return lastHead;
    }

    function twice(bytes calldata data, bytes calldata other)
        external
        inspect(other, other.length)
        inspect(data, data.length)
        returns (bytes1)
    {
        return lastHead;
    }
}

// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract MemoryAllocationSequences {
    struct S { bytes a; uint[] b; }

    function unusedNew(uint n) external pure returns (uint delta) {
        uint before_; assembly { before_ := mload(0x40) }
        new bytes(n);
        assembly { delta := sub(mload(0x40), before_) }
    }

    function concatenate(uint n) external pure returns (uint first, uint second, uint delta, uint length) {
        uint before_; assembly { before_ := mload(0x40) }
        bytes memory a = new bytes(n);
        bytes memory b = bytes.concat(a, hex"0102");
        assembly { first := sub(a, before_) second := sub(b, before_) delta := sub(mload(0x40), before_) }
        length = b.length;
    }

    function structure(uint n) external pure returns (uint root, uint a, uint b, uint delta) {
        uint before_; assembly { before_ := mload(0x40) }
        S memory s = S(new bytes(n), new uint[](2));
        assembly {
            root := sub(s, before_)
            a := sub(mload(s), before_)
            b := sub(mload(add(s, 32)), before_)
            delta := sub(mload(0x40), before_)
        }
    }

    function inlineArray() external pure returns (uint root, uint a, uint b, uint delta) {
        uint before_; assembly { before_ := mload(0x40) }
        bytes[2] memory xs = [new bytes(1), new bytes(2)];
        assembly {
            root := sub(xs, before_)
            a := sub(mload(xs), before_)
            b := sub(mload(add(xs, 32)), before_)
            delta := sub(mload(0x40), before_)
        }
    }

    function literal() external pure returns (uint offset, uint delta) {
        uint before_; assembly { before_ := mload(0x40) }
        bytes memory a = hex"6162";
        assembly { offset := sub(a, before_) delta := sub(mload(0x40), before_) }
    }

    function emptyConcat() external pure returns (uint offset, uint delta) {
        uint before_; assembly { before_ := mload(0x40) }
        bytes memory a = bytes.concat();
        assembly { offset := sub(a, before_) delta := sub(mload(0x40), before_) }
    }
}

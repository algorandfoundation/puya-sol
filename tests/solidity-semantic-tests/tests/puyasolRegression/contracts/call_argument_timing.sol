// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Call arguments reach the callee as solc encodes them: a negative narrow signed
// value made by arithmetic arrives canonical, and a `bytes memory` argument is
// encoded after the later arguments ran, so their writes to it are visible.
contract SignedChild {
    int256 public v;
    constructor(int8 x) { v = x; }
}

contract SignedWideChild {
    int256 public v;
    constructor(int16 x) { v = x; }
}

contract BytesChild {
    uint256 public first;
    constructor(bytes memory b, uint256) { first = uint8(b[0]); }
    function head(bytes memory b, uint256) external pure returns (uint256) { return uint8(b[0]); }
}

contract CallArgumentTiming {
    BytesChild other;

    function mutate(bytes memory b) internal pure returns (uint256) {
        b[0] = 0x7a;
        return 1;
    }

    function head(bytes memory b, uint256) external pure returns (uint256) {
        return uint8(b[0]);
    }

    function newSigned(int8 a) external returns (int256) {
        return new SignedChild(a - 5).v();
    }

    function newSignedWide(int16 a) external returns (int256) {
        return new SignedWideChild(a - 5).v();
    }

    function newBytes() external returns (uint256) {
        bytes memory b = hex"0102";
        other = new BytesChild(b, mutate(b));
        return other.first();
    }

    function externalBytes() external view returns (uint256) {
        bytes memory b = hex"0102";
        return other.head(b, mutate(b));
    }

    function selfBytes() external view returns (uint256) {
        bytes memory b = hex"0102";
        return this.head(b, mutate(b));
    }
}

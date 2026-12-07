// SPDX-License-Identifier: MIT
pragma solidity >=0.8.28;

// Every successful exit deletes the call's transient boxes; the next call reads zero.
contract TransientExits {
    uint256 transient t;
    uint256 public stored;

    function plain() external returns (uint256) { t = 1; return t; }

    function yulReturn() external returns (uint256) {
        t = 2;
        assembly { mstore(0, 2) return(0, 0x20) }
    }

    function yulStop() external {
        t = 3;
        assembly { stop() }
    }

    function viaInternalReturn() external returns (uint256) { t = 4; return _halt(); }

    function _halt() internal returns (uint256) { assembly { mstore(0, 4) return(0, 0x20) } }

    function rawSlot(uint256 s) external returns (uint256 v) {
        assembly {
            tstore(s, 6)
            v := tload(s)
        }
    }

    function read() external view returns (uint256) { return t; }

    function readRaw(uint256 s) external view returns (uint256 v) { assembly { v := tload(s) } }

    fallback() external payable { t = 5; }
}

contract TransientKill {
    uint256 transient t;

    function kill() external {
        t = 7;
        selfdestruct(payable(msg.sender));
    }

    function read() external view returns (uint256) { return t; }
}

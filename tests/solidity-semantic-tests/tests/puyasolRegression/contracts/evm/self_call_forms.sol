// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Calls a contract makes to itself: msg.sender in the callee, storage the callee writes read by the caller, a Yul
// return and an early return in the callee, block.timestamp and block.number on both sides, dynamic arguments and
// results.
contract SelfCallForms {
    uint256 public x;
    function who() external view returns (address) { return msg.sender; }
    function selfSender() external view returns (bool) { return this.who() == address(this); }
    function setX(uint256 v) external returns (uint256) { x = v; return v + 1; }
    function selfSet(uint256 v) external returns (uint256, uint256) { uint256 r = this.setX(v); return (r, x); }
    function yulRet() external pure returns (uint256) { assembly { mstore(0, 42) return(0, 32) } }
    function selfYul() external view returns (uint256) { return this.yulRet() + 1; }
    function early(uint256 a) external pure returns (uint256) { if (a > 5) return 1; return 2; }
    function selfEarly() external view returns (uint256) { return this.early(9) * 10 + this.early(1); }
    function ts() external view returns (uint256) { return block.timestamp; }
    function sameTs() external view returns (bool) { return this.ts() == block.timestamp; }
    function num() external view returns (uint256) { return block.number; }
    function sameNum() external view returns (bool) { return this.num() == block.number; }
    function dyn(uint256[] calldata a, string calldata s) external pure returns (uint256[] memory, string memory, uint256) {
        return (a, s, a.length);
    }
    function selfDyn() external view returns (uint256, bytes32, uint256) {
        uint256[] memory a = new uint256[](3); a[0] = 7; a[1] = 8; a[2] = 9;
        (uint256[] memory b, string memory s, uint256 n) = this.dyn(a, "hello self call, a string longer than thirty-two bytes!");
        return (b[2], keccak256(bytes(s)), n);
    }
}

// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;
function freeLoop(uint256 n) pure returns (uint256 s) { for (uint256 i = 0; i < n; i++) s += i; }
library BL { function libLoop(uint256 n) internal pure returns (uint256 s) { for (uint256 i = 0; i < n; i++) s += i * 2; } }
contract VBud { function run(uint256 n) external pure returns (uint256) { return freeLoop(n) + BL.libLoop(n); } }

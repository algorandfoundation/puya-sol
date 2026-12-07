// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// No routed function takes value, so one non-payable guard ahead of the router covers every route, the EVM
// compatibility routes of --evm-calldata-routes included.
contract HoistedEntryGuard {
    uint256 public total;
    function deposit(uint256 x) external returns (uint256) { total += x; return total; }
    function withdraw(uint256 x) external returns (uint256) { total -= x; return total; }
    function scaled(uint256 x) external view returns (uint256) { return total * x; }
}

// The same with receive(), which takes value on a bare call ahead of that guard.
contract HoistedEntryGuardReceive {
    uint256 public total;
    receive() external payable { total += 1; }
    function deposit(uint256 x) external returns (uint256) { total += x; return total; }
    function withdraw(uint256 x) external returns (uint256) { total -= x; return total; }
    function scaled(uint256 x) external view returns (uint256) { return total * x; }
}

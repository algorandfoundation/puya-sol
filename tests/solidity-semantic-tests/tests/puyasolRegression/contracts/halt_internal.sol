// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// Yul return in a public function ends the whole call even when the function
// was reached by an internal call: the caller's later code never runs.
contract PublicHalt {
    uint256 public marker;
    uint256 public later;

    function pub(uint256 x) public returns (uint256) { assembly { mstore(0, mul(x, 7)) return(0, 0x20) } }
    function ext(uint256 x) external returns (uint256) { uint256 r = pub(x); later = 1; return r + 1000; }

    modifier post() { marker = 1; _; marker = 2; }
    function viaModifier(uint256 x) external post returns (uint256) { return pub(x); }

    function pair() public returns (uint256, uint256) { assembly { mstore(0, 1) mstore(0x20, 2) return(0, 0x40) } }
    function extPair() external returns (uint256, uint256) { (uint256 a, uint256 b) = pair(); return (a + 10, b + 10); }

    function narrow() external returns (uint8) { return uint8(pub(5) + 1); }
}

// selfdestruct halts like stop(): nothing after it runs.
contract InternalKill {
    uint256 public counter;
    function kill() internal { selfdestruct(payable(msg.sender)); }
    function run() external { kill(); counter = 42; }
    function killValue() internal returns (uint256) { selfdestruct(payable(msg.sender)); }
    function runValue() external returns (uint256) { counter = 1; return killValue() + 5; }
}

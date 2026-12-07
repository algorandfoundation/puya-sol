// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// --link-library Rates: a call to a public function of Rates runs in the library's own program. A call to its
// internal function, and the calls that function makes by name, run in the caller as solc compiles them.
library Rates {
    function bonus(uint256 amount, uint256 bps) public pure returns (uint256) { return amount + amount * bps / 10000; }
    function scaled(uint256 amount) public pure returns (uint256) { return twice(amount) + 1; }
    function twice(uint256 amount) internal pure returns (uint256) { return amount * 2; }
    function withFee(uint256 amount) internal pure returns (uint256) { return bonus(amount, 100); }
    function stored(uint256[] storage values, uint256 value) public returns (uint256) {
        values.push(value);
        return values.length;
    }
}

contract Quoter {
    uint256 public immutable atCreation = Rates.bonus(100, 500);
    uint256[] internal values;

    function quote(uint256 amount) external pure returns (uint256) { return Rates.bonus(amount, 500); }
    function scaled(uint256 amount) external pure returns (uint256) { return Rates.scaled(amount); }
    function withFee(uint256 amount) external pure returns (uint256) { return Rates.withFee(amount); }
    function store(uint256 value) external returns (uint256) { return Rates.stored(values, value); }
    function at(uint256 index) external view returns (uint256) { return values[index]; }
}

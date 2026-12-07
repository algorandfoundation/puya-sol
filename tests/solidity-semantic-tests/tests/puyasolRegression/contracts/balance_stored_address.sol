// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// A contract's balance is the same however its address is held: cast in place,
// stored in an `address` local, or passed as an `address` parameter.
contract Child {
    constructor() payable {}
}

contract BalanceStoredAddress {
    function probe() external payable
        returns (uint256 cast, uint256 stored, uint256 param)
    {
        Child c = new Child{value: address(this).balance / 2}();
        address a = address(c);
        cast = address(c).balance;
        stored = a.balance;
        param = balanceOf(a);
    }

    function balanceOf(address a) internal view returns (uint256) {
        return a.balance;
    }
}

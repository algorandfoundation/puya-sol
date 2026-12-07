// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// CUSTOM (puya-sol): address <-> uint160 casts, EVM profile only (an algorand address is a 32-byte account with no
// exact 160-bit form). Split out of explicit_conversion_matrix.sol.
contract AddressCasts {
    function addressCasts(address a)
        public view returns (uint160, address, address)
    {
        uint160 asInt = uint160(a);        // address -> uint160
        address back = address(asInt);     // uint160 -> address
        address self = address(this);      // contract -> address
        return (asInt, back, self);
    }

    function pAddr(address a) public pure returns (bytes memory) { return abi.encodePacked(a); }
}

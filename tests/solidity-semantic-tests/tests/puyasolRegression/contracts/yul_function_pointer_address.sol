// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

// Inline assembly assigning an external function pointer's `.address`. The AVM pointer holds an application id,
// so the address must name an application (or be zero); any other word reverts instead of being cut to its low
// 64 bits. The address is the whole word in the ARC4 profile and its low 160 bits in the EVM profile.
contract YulFunctionPointerAddress {
    function target() external pure returns (uint256) { return 7; }

    function selfAddress() external view returns (bool same, uint256 result) {
        function() external pure returns (uint256) f = this.target;
        assembly { f.address := address() }
        same = f.address == address(this);
        result = f();
    }

    function readBackInAssembly() external view returns (bool same) {
        function() external pure returns (uint256) f = this.target;
        assembly {
            f.address := address()
            same := eq(f.address, address())
        }
    }

    function bitsAboveTheAddress() external view returns (bool same, uint256 result) {
        function() external pure returns (uint256) f = this.target;
        assembly { f.address := or(shl(160, not(0)), address()) }
        same = f.address == address(this);
        result = f();
    }

    function zeroAddress() external view returns (bool zero) {
        function() external pure returns (uint256) f = this.target;
        assembly { f.address := 0 }
        zero = f.address == address(0);
    }

    function notAnApplication() external view returns (bool zero) {
        function() external pure returns (uint256) f = this.target;
        assembly { f.address := not(0) }
        zero = f.address == address(0);
    }

    function addressOutsideTheIdRange() external view returns (bool zero) {
        function() external pure returns (uint256) f = this.target;
        assembly { f.address := shl(64, 1) }
        zero = f.address == address(0);
    }
}

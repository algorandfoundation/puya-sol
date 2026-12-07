// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// A public library function whose assembly touches memory, called by a contract that also calls itself: --self-calls
/// makes the program delegatable, but linking the library still needs --delegatable.
library SelfCallLayout {
    function stored(uint256 x) public pure returns (uint256 r) {
        assembly {
            mstore(0x80, x) // memory
            r := mload(0x80)
        }
    }
}

contract SelfCallingLibraryUser {
    function viaLibrary(uint256 x) external pure returns (uint256) {
        return SelfCallLayout.stored(x);
    }

    function viaSelf(uint256 x) external view returns (uint256) {
        return this.viaLibrary(x);
    }
}

// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// What replaces the return data where solc emits a call: a public library function (a DELEGATECALL, whose frame
// returns only the encoding of its results, nothing when it has none) and the builtins solc compiles as a STATICCALL
// to a precompile (sha256 to 2, ripemd160 to 3, ecrecover to 1: 32 bytes, none for an invalid ecrecover).
library ReturnDataSourcesLib {
    function callsPrecompile() public view {
        (bool ok, ) = address(0x2).staticcall("abc");
        require(ok);
    }
}

contract ReturnDataSources {
    // The library's own call left 32 bytes; its frame returns none.
    function afterVoidLibrary() external view returns (uint256 size) {
        ReturnDataSourcesLib.callsPrecompile();
        assembly { size := returndatasize() }
    }

    function afterSha256(bytes memory x) external view returns (bytes32 h, uint256 size, bytes32 word) {
        h = sha256(x);
        assembly { size := returndatasize() }
        if (size >= 32) assembly { returndatacopy(0, 0, 32) word := mload(0) }
    }

    function afterRipemd160(bytes memory x) external view returns (bytes20 h, uint256 size, bytes32 word) {
        h = ripemd160(x);
        assembly { size := returndatasize() }
        if (size >= 32) assembly { returndatacopy(0, 0, 32) word := mload(0) }
    }

    function afterRipemd160OfEmpty() external view returns (bytes20 h, uint256 size, bytes32 word) {
        h = ripemd160("");
        assembly { size := returndatasize() }
        if (size >= 32) assembly { returndatacopy(0, 0, 32) word := mload(0) }
    }

    function afterEcrecover(bytes32 hash, uint8 v, bytes32 r, bytes32 s)
        external view returns (uint256 size, bytes32 word, bool same)
    {
        address signer = ecrecover(hash, v, r, s);
        assembly { size := returndatasize() }
        if (size >= 32) assembly { returndatacopy(0, 0, 32) word := mload(0) same := eq(signer, word) }
    }

    // An invalid signature returns no bytes: what the call before it left is gone.
    function afterInvalidEcrecover() external view returns (uint256 before, uint256 size, bool zero) {
        (bool ok, ) = address(0x2).staticcall("abc");
        require(ok);
        assembly { before := returndatasize() }
        address signer = ecrecover(bytes32(uint256(1)), 30, bytes32(uint256(1)), bytes32(uint256(1)));
        assembly { size := returndatasize() }
        zero = signer == address(0);
    }
}

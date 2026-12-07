// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract Precompile3 {
    function viaStaticcall(bytes memory data) external view returns (bool ok, bytes32 word) {
        bytes memory out;
        (ok, out) = address(3).staticcall(data);
        word = abi.decode(out, (bytes32));
    }

    function viaBuiltin(bytes memory data) external pure returns (bytes20) {
        return ripemd160(data);
    }
}

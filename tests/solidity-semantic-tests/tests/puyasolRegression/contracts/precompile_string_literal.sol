// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

contract PrecompileStringLiteral {
    function ecrecoverEmpty() external view returns (bool, bytes memory) {
        return address(1).staticcall("");
    }

    function ecrecoverViaCall() external returns (bool, bytes memory) {
        return address(1).call("");
    }

    function ripemd160Literal() external view returns (bool, bytes memory) {
        return address(3).staticcall("abc");
    }

    function bn254AddEmpty() external view returns (bool, bytes memory) {
        return address(6).staticcall("");
    }

    function bn254MulEmpty() external view returns (bool, bytes memory) {
        return address(7).staticcall("");
    }
}

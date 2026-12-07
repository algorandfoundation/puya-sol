// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// SafeERC20's low-level pattern against another contract: `.call` returns EVM
// ABI data, and `r.length == 0 || abi.decode(r, (bool))` must accept it.
interface IToken {
    function transfer(address to, uint256 amount) external returns (bool);
}

contract Token {
    uint256 public total;
    function transfer(address, uint256 amount) external returns (bool) { total += amount; return true; }
}

contract SafeCaller {
    Token public token;
    constructor() { token = new Token(); }

    function viaSelector(uint256 amount) external returns (uint256, bool) {
        (bool success, bytes memory data) = address(token).call(
            abi.encodeWithSelector(IToken.transfer.selector, address(this), amount));
        require(success && (data.length == 0 || abi.decode(data, (bool))), "SafeERC20: failed");
        return (data.length, abi.decode(data, (bool)));
    }

    function viaEncodeCall(uint256 amount) external returns (uint256, bool) {
        (bool success, bytes memory data) = address(token).call(
            abi.encodeCall(IToken.transfer, (address(this), amount)));
        require(success && (data.length == 0 || abi.decode(data, (bool))), "SafeERC20: failed");
        return (data.length, abi.decode(data, (bool)));
    }

    // A signature string names no declaration: this needs the callee's EVM-calldata routes.
    function viaSignature(uint256 amount) external returns (bool success) {
        (success, ) = address(token).call(abi.encodeWithSignature("transfer(address,uint256)", address(this), amount));
    }

    function total() external view returns (uint256) { return token.total(); }
}

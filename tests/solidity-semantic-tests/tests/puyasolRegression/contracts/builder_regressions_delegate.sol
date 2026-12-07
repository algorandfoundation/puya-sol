// SPDX-License-Identifier: MIT
pragma solidity ^0.8.24;

// Builder regressions, built --delegatable --delegate-calls.

// A constructor's delegatecall (the ERC1967Proxy(impl, initData) shape).
contract Impl {
    uint256 public x;
    function init(uint256 v) external { x = v; }
}

contract ProxyCtor {
    uint256 public x;
    constructor(address impl) {
        (bool ok,) = impl.delegatecall(abi.encodeCall(Impl.init, (7)));
        require(ok);
        x += 34;
    }
}

// A self-call in a state-variable initializer or an inheritance-specifier
// argument finds no code during construction: the deployment reverts.
contract InitSelf {
    uint256 public x = this.seven();
    function seven() external pure returns (uint256) { return 7; }
    function g() external view returns (uint256) { return this.seven() + 1; }
}

contract BaseValue { uint256 public y; constructor(uint256 v) { y = v; } }
contract ArgSelf is BaseValue(ArgSelf(address(this)).seven()) {
    function seven() external pure returns (uint256) { return 7; }
    function g() external view returns (uint256) { return this.seven() + 1; }
}

// Control: the same self-calls after construction.
contract RuntimeSelf {
    uint256 public x = 5;
    function seven() external pure returns (uint256) { return 7; }
    function g() external view returns (uint256) { return this.seven() + x; }
}

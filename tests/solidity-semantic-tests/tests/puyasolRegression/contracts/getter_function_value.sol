// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

contract Store {
    uint256 public x = 7;
}

/// A public getter used as an external function value calls the getter,
/// on this contract (internal dispatch) or another one (inner call).
contract GetterValue {
    uint256 public x = 5;
    mapping(uint256 => uint256) public m;
    int8[] public small;
    function(uint256) external view returns (uint256) stored;

    constructor() {
        m[3] = 33;
        small.push(-4);
    }

    function viaThis() external view returns (uint256) {
        function() external view returns (uint256) g = this.x;
        return g();
    }

    function viaMapping(uint256 k) external view returns (uint256) {
        function(uint256) external view returns (uint256) g = this.m;
        return g(k);
    }

    function viaSigned(uint256 i) external view returns (int8) {
        function(uint256) external view returns (int8) g = this.small;
        return g(i);
    }

    function viaOther(address a) external view returns (uint256) {
        function() external view returns (uint256) g = Store(a).x;
        return g();
    }

    function pointerAddress() external view returns (bool) {
        return this.x.address == address(this) && this.m.address == address(this);
    }

    function storeThenCall(uint256 k) external returns (uint256) {
        stored = this.m;
        return stored(k);
    }
}

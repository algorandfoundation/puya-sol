// SPDX-License-Identifier: MIT
pragma solidity ^0.8.28;

// Implementations sharing a proxy's storage read the same page boxes.
// ImplA/ImplA2 have no raw-slot assembly; ImplB adds one view helper with a
// computed slot, which the one page format serves as well.
contract ImplA {
    struct S { uint256 a; uint256 b; uint256 c; }
    mapping(uint256 => S) m;
    uint256[] list;
    function set(uint256 k, uint256 v) external { m[k] = S(v, v + 1, v + 2); list.push(v); list.push(v + 1); }
    function get(uint256 k) external view returns (uint256, uint256, uint256, uint256, uint256) {
        S storage s = m[k];
        return (s.a, s.b, s.c, list.length, list.length > 1 ? list[1] : 0);
    }
}

contract ImplA2 {
    struct S { uint256 a; uint256 b; uint256 c; }
    mapping(uint256 => S) m;
    uint256[] list;
    function get(uint256 k) external view returns (uint256, uint256, uint256, uint256, uint256) {
        S storage s = m[k];
        return (s.a, s.b, s.c, list.length, list.length > 1 ? list[1] : 0);
    }
}

contract ImplB {
    struct S { uint256 a; uint256 b; uint256 c; }
    mapping(uint256 => S) m;
    uint256[] list;
    function get(uint256 k) external view returns (uint256, uint256, uint256, uint256, uint256) {
        S storage s = m[k];
        return (s.a, s.b, s.c, list.length, list.length > 1 ? list[1] : 0);
    }
    function peek(uint256 x) external view returns (uint256 r) { uint256 t = x; assembly { r := sload(t) } }
}

contract UpgradeProxy {
    bytes32 constant IMPL = 0x360894a13ba1a3210667c828492db98dca3e2076cc3735a920a3ca505d382bbc;
    function upgrade(address i) external { assembly { sstore(IMPL, i) } }
    function impl() internal view returns (address i) { assembly { i := sload(IMPL) } }
    function set(uint256 k, uint256 v) external {
        (bool ok, ) = impl().delegatecall(abi.encodeWithSignature("set(uint256,uint256)", k, v));
        require(ok, "set failed");
    }
    function get(uint256 k) external returns (uint256, uint256, uint256, uint256, uint256) {
        (bool ok, bytes memory r) = impl().delegatecall(abi.encodeWithSignature("get(uint256)", k));
        require(ok, "get failed");
        return abi.decode(r, (uint256, uint256, uint256, uint256, uint256));
    }
}

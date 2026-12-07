// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Internal function pointers: local and conditional pointers, calls of zero pointers held in locals, storage, arrays,
// structs and mappings, equality, pointers passed to library and free functions, virtual and base targets, pointers to
// public functions with dynamic and signed arguments, higher-order and returned pointers, ids forged in assembly.
library L {
    function applyFn(function(uint256) internal pure returns (uint256) f, uint256 x) internal pure returns (uint256) { return f(x); }
    function twice(uint256 x) internal pure returns (uint256) { return 2 * x; }
}
function freeInc(uint256 x) pure returns (uint256) { return x + 1; }
contract Base {
    function v(uint256 x) internal pure virtual returns (uint256) { return x + 100; }
}
contract InternalFunctionPointerForms is Base {
    struct S { function(uint256) internal pure returns (uint256) f; uint256 k; }
    function(uint256) internal pure returns (uint256) stored;
    function(uint256) internal pure returns (uint256)[3] storedArr;
    mapping(uint256 => function(uint256) internal pure returns (uint256)) m;
    S sstruct;
    function dbl(uint256 x) internal pure returns (uint256) { return 2 * x; }
    function sq(uint256 x) internal pure returns (uint256) { return x * x; }
    function v(uint256 x) internal pure override returns (uint256) { return x + 200; }
    function two(uint256 a) public pure returns (uint256, uint256) { return (a, a + 1); }
    function pubOne(uint256 a) public pure returns (uint256) { return a * 3; }
    function pubDyn(uint256[] memory a, string memory s) public pure returns (uint256[] memory, string memory) { a[0] += 1; return (a, s); }
    function pubSigned(int8 a, int16 b) public pure returns (int8, int256) { return (a, int256(b) - 1); }

    function local(uint256 x, bool which) external pure returns (uint256) {
        function(uint256) internal pure returns (uint256) f = which ? dbl : sq;
        return f(x);
    }
    function zeroPtr(uint256 x) external pure returns (uint256) {
        function(uint256) internal pure returns (uint256) f;
        return f(x);
    }
    function storeAndCall(uint256 x) external returns (uint256) { stored = sq; return stored(x); }
    function callStored(uint256 x) external view returns (uint256) { return stored(x); }
    function storedZero(uint256 x) external view returns (uint256) { return storedArr[1](x); }
    function arr(uint256 x, uint256 i) external returns (uint256) { storedArr[0] = dbl; storedArr[2] = sq; return storedArr[i](x); }
    function mem(uint256 x, uint256 i) external pure returns (uint256) {
        function(uint256) internal pure returns (uint256)[] memory fs = new function(uint256) internal pure returns (uint256)[](2);
        fs[0] = dbl; fs[1] = sq;
        return fs[i](x);
    }
    function memZero(uint256 x) external pure returns (uint256) {
        function(uint256) internal pure returns (uint256)[] memory fs = new function(uint256) internal pure returns (uint256)[](2);
        return fs[1](x);
    }
    function structMem(uint256 x) external pure returns (uint256) { S memory s = S(sq, 3); return s.f(x) + s.k; }
    function structSto(uint256 x) external returns (uint256) { sstruct = S(dbl, 4); return sstruct.f(x) + sstruct.k; }
    function mapPtr(uint256 x) external returns (uint256) { m[7] = sq; return m[7](x); }
    function mapZero(uint256 x) external view returns (uint256) { return m[99](x); }
    function eq() external pure returns (bool, bool, bool) {
        function(uint256) internal pure returns (uint256) a = dbl;
        function(uint256) internal pure returns (uint256) b = dbl;
        function(uint256) internal pure returns (uint256) c = sq;
        function(uint256) internal pure returns (uint256) z;
        return (a == b, a == c, z == a);
    }
    function lib(uint256 x) external pure returns (uint256) { return L.applyFn(dbl, x) + L.applyFn(L.twice, x) * 100 + L.applyFn(freeInc, x) * 10000; }
    function virt(uint256 x) external pure returns (uint256) {
        function(uint256) internal pure returns (uint256) f = v;
        function(uint256) internal pure returns (uint256) g = Base.v;
        return f(x) * 1000 + g(x);
    }
    function pubMulti(uint256 x) external pure returns (uint256, uint256) {
        function(uint256) internal pure returns (uint256, uint256) f = two;
        return f(x);
    }
    function pubSingle(uint256 x) external pure returns (uint256) {
        function(uint256) internal pure returns (uint256) f = pubOne;
        return f(x);
    }
    function pubDynPtr(uint256 x) external pure returns (uint256, uint256, bytes32) {
        function(uint256[] memory, string memory) internal pure returns (uint256[] memory, string memory) f = pubDyn;
        uint256[] memory a = new uint256[](2); a[0] = x; a[1] = 5;
        (uint256[] memory b, string memory s) = f(a, "pointer to a public function with dynamic types");
        return (b[0], a[0], keccak256(bytes(s)));
    }
    function pubSignedPtr(int8 a, int16 b) external pure returns (int8, int256) {
        function(int8, int16) internal pure returns (int8, int256) f = pubSigned;
        return f(a, b);
    }
    function hof(function(uint256) internal pure returns (uint256) f, uint256 x) internal pure returns (uint256) { return f(f(x)); }
    function passArg(uint256 x) external pure returns (uint256) { return hof(sq, x); }
    function ret(bool w) internal pure returns (function(uint256) internal pure returns (uint256)) { return w ? dbl : sq; }
    function retCall(uint256 x, bool w) external pure returns (uint256) { return ret(w)(x); }
    function asmId() external pure returns (uint256 a, uint256 b) {
        function(uint256) internal pure returns (uint256) f = dbl;
        function(uint256) internal pure returns (uint256) z;
        assembly { a := iszero(iszero(f)) b := z }
    }
    function asmForge(uint256 id, uint256 x) external pure returns (uint256) {
        function(uint256) internal pure returns (uint256) f;
        assembly { f := id }
        return f(x);
    }
}
contract P4b {
    function extA(uint256 a) external pure returns (uint256) { return a + 7; }
    function extB(uint256 a) external pure returns (uint256) { return a + 8; }
    function extSel() external view returns (bytes4, bool, bool, bool) {
        function(uint256) external pure returns (uint256) f = this.extA;
        return (f.selector, f.address == address(this), f == this.extA, f == this.extB);
    }
    function extCall(uint256 a) external view returns (uint256) { function(uint256) external pure returns (uint256) f = this.extA; return f(a); }
    function extZero() external view returns (uint256) { function(uint256) external pure returns (uint256) f; return f(1); }
    function extZeroSel() external pure returns (bytes4, address) { function(uint256) external pure returns (uint256) f; return (f.selector, f.address); }
    function(uint256) external pure returns (uint256) sf;
    function extStore(uint256 a) external returns (uint256) { sf = this.extB; return sf(a); }
    function extStored(uint256 a) external view returns (uint256, bytes4) { return (sf(a), sf.selector); }
}

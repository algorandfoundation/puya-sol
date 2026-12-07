// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

/// The other constructs that read a memory operand after later operands ran: a call through an external
/// function pointer, `try`, a bound public library function, an indexed event argument, `require` with a custom
/// error, packed encodings and concatenation, a returned tuple, a tuple assignment, a struct constructor, an
/// inline array, call options and named arguments.
contract AbiConstructsTarget {
    function h(uint256[] memory a, uint256 b) external pure returns (uint256) { return a[0] * 100 + b; }
    function hb(bytes memory x, uint256 b) external pure returns (uint256) { return uint256(uint8(x[0])) * 100 + b; }
}

library AbiConstructsLibrary {
    function ph(uint256[] memory a, uint256 b) public pure returns (uint256) { return a[0] * 100 + b; }
    function pb(bytes memory x, uint256 b) public pure returns (uint256) { return uint256(uint8(x[0])) * 100 + b; }
}

contract AbiArgumentConstructs {
    using AbiConstructsLibrary for uint256[];
    AbiConstructsTarget d;
    struct W { uint256[] arr; uint256 n; }
    event Ix(uint256[] indexed a, uint256 b);
    error Er(uint256[] a, uint256 b);

    function mk() external { d = new AbiConstructsTarget(); }
    function one() internal pure returns (uint256[] memory a) { a = new uint256[](1); a[0] = 1; }
    function idArr(uint256[] memory a) internal pure returns (uint256[] memory) { return a; }
    function mut(uint256[] memory a) internal pure returns (uint256) { a[0] = 7; return 5; }
    function idB(bytes memory x) internal pure returns (bytes memory) { return x; }
    function mutB(bytes memory x) internal pure returns (uint256) { x[0] = 0x07; return 5; }
    function mutBB(bytes memory x) internal pure returns (bytes memory) { x[0] = 0x07; return hex"05"; }

    function ptrCall() external returns (uint256) {
        uint256[] memory a = one();
        function(uint256[] memory, uint256) external pure returns (uint256) fp = d.h;
        return fp(idArr(a), mut(a));
    }
    function tryCall() external returns (uint256) {
        uint256[] memory a = one();
        try d.h(idArr(a), mut(a)) returns (uint256 r) { return r; } catch { return 0; }
    }
    function boundPublic() external pure returns (uint256) { uint256[] memory a = one(); return idArr(a).ph(mut(a)); }
    function libraryBytes() external pure returns (uint256) { bytes memory x = hex"01"; return AbiConstructsLibrary.pb(idB(x), mutB(x)); }
    function libraryBytesDirect() external pure returns (uint256) { bytes memory x = hex"01"; return AbiConstructsLibrary.pb(x, mutB(x)); }
    function indexedEvent() external returns (uint256) { uint256[] memory a = one(); emit Ix(idArr(a), mut(a)); return a[0]; }
    function requireError(bool ok) external pure returns (uint256) { uint256[] memory a = one(); require(ok, Er(idArr(a), mut(a))); return a[0]; }
    function packed() external pure returns (bytes memory) { uint256[] memory a = one(); return abi.encodePacked(idArr(a), mut(a)); }
    function concat() external pure returns (bytes memory) { bytes memory x = hex"01"; return bytes.concat(idB(x), mutBB(x)); }
    function concatDirect() external pure returns (bytes memory) { bytes memory x = hex"01"; return bytes.concat(x, mutBB(x)); }
    function hashed() external pure returns (bytes32) { uint256[] memory a = one(); return keccak256(abi.encode(idArr(a), mut(a))); }
    function withSelector() external pure returns (bytes memory) { uint256[] memory a = one(); return abi.encodeWithSelector(0x12345678, idArr(a), mut(a)); }
    function returned() external pure returns (uint256[] memory, uint256) { uint256[] memory a = one(); return (idArr(a), mut(a)); }
    function returnedDirect() external pure returns (uint256[] memory, uint256) { uint256[] memory a = one(); return (a, mut(a)); }
    function inner() internal pure returns (uint256[] memory, uint256) { uint256[] memory a = one(); return (idArr(a), mut(a)); }
    function returnedInner() external pure returns (uint256) { (uint256[] memory x, uint256 y) = inner(); return x[0] * 100 + y; }
    function tupleAssign() external pure returns (uint256) { uint256[] memory a = one(); uint256[] memory x; uint256 y; (x, y) = (idArr(a), mut(a)); return x[0] * 100 + y; }
    function structCtor() external pure returns (uint256) { uint256[] memory a = one(); W memory w = W(idArr(a), mut(a)); return w.arr[0] * 100 + w.n; }
    function structCtorDirect() external pure returns (uint256) { uint256[] memory a = one(); W memory w = W(a, mut(a)); return w.arr[0] * 100 + w.n; }
    function inlineArray() external pure returns (uint256) { uint256[] memory a = one(); uint256[][2] memory m = [idArr(a), idArr(a)]; mut(a); return m[0][0] * 100 + m[1][0]; }
    function valueOption() external returns (uint256) { uint256[] memory a = one(); return d.h{gas: 100000}(idArr(a), mut(a)); }
    function namedArgs() external returns (uint256) { uint256[] memory a = one(); return d.h({b: mut(a), a: idArr(a)}); }
}

// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// Struct constructors with named fields evaluate their arguments in source order, whatever the order of the field
// names: into memory, storage, a return value, a nested struct, an encoding, an event and a revert.
contract StructFieldEvaluationOrder {
    struct S { uint256 b; uint256 a; }
    struct T { S s; uint256 z; uint256 c; }
    error EA(); error EB();
    uint256 public counter;
    S public stored;
    event Made(S s);
    function next() internal returns (uint256) { counter += 1; return counter; }
    function ra(bool r) internal pure returns (uint256) { if (r) revert EA(); return 1; }
    function rb(bool r) internal pure returns (uint256) { if (r) revert EB(); return 2; }
    function mk() external returns (uint256, uint256) {
        S memory s = S(next(), next());
        return (s.b, s.a);
    }
    function mkNamed() external returns (uint256, uint256) {
        S memory s = S({a: next(), b: next()});
        return (s.b, s.a);
    }
    function mkRet() external returns (S memory) { return S(next(), next()); }
    function mkStore() external returns (uint256, uint256) {
        stored = S(next(), next());
        return (stored.b, stored.a);
    }
    function mkNested() external returns (uint256, uint256, uint256, uint256) {
        T memory t = T(S(next(), next()), next(), next());
        return (t.s.b, t.s.a, t.z, t.c);
    }
    function mkEnc() external returns (bytes memory) { return abi.encode(S(next(), next())); }
    function mkEmit() external { emit Made(S(next(), next())); }
    function mkRev() external pure returns (uint256) { S memory s = S(ra(true), rb(true)); return s.a; }
    function mkRevRet() external pure returns (S memory) { return S(ra(true), rb(true)); }
}

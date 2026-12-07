// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// The precompiles through staticcall and call to a constant address: ecrecover (valid, v of 29, dirty v, zero r, s of
// N, high s, short, long and empty input), sha256, identity, modexp, bn256 addition, multiplication and pairing with
// edge inputs; addmod and mulmod; Yul staticcall with output windows shorter and longer than the result.
contract PrecompilesWithConstantTargets {
    function ecr(bytes calldata d) external view returns (bool ok, bytes memory out) { (ok, out) = address(1).staticcall(d); }
    function sha(bytes calldata d) external view returns (bool ok, bytes memory out) { (ok, out) = address(2).staticcall(d); }
    function ident(bytes calldata d) external view returns (bool ok, bytes memory out) { (ok, out) = address(4).staticcall(d); }
    function modexp(bytes calldata d) external view returns (bool ok, bytes memory out) { (ok, out) = address(5).staticcall(d); }
    function ecadd(bytes calldata d) external view returns (bool ok, bytes memory out) { (ok, out) = address(6).staticcall(d); }
    function ecmul(bytes calldata d) external view returns (bool ok, bytes memory out) { (ok, out) = address(7).staticcall(d); }
    function pairing(bytes calldata d) external view returns (bool ok, bytes memory out) { (ok, out) = address(8).staticcall(d); }
    function viaVar(address t, bytes calldata d) external view returns (bool ok, bytes memory out) { (ok, out) = t.staticcall(d); }
    function viaCall(bytes calldata d) external returns (bool ok, bytes memory out) { (ok, out) = address(2).call(d); }
    function ecrBuiltin(bytes32 h, uint8 v, bytes32 r, bytes32 s) external pure returns (address) { return ecrecover(h, v, r, s); }
    function shaBuiltin(bytes calldata d) external pure returns (bytes32) { return sha256(d); }
    function addmodB(uint a, uint b, uint m) external pure returns (uint) { return addmod(a, b, m); }
    function mulmodB(uint a, uint b, uint m) external pure returns (uint) { return mulmod(a, b, m); }
    function yulWin(uint256 target, bytes calldata d, uint256 outSize) external view
        returns (uint256 ok, uint256 rds, bytes32 w0, bytes32 w1, bytes32 w2)
    {
        assembly {
            let p := mload(0x40)
            calldatacopy(p, d.offset, d.length)
            let o := add(p, 0x400)
            mstore(o, not(0)) mstore(add(o, 32), not(0)) mstore(add(o, 64), not(0))
            switch target
            case 1 { ok := staticcall(gas(), 1, p, d.length, o, outSize) }
            case 2 { ok := staticcall(gas(), 2, p, d.length, o, outSize) }
            case 4 { ok := staticcall(gas(), 4, p, d.length, o, outSize) }
            default { ok := 77 }
            rds := returndatasize()
            w0 := mload(o) w1 := mload(add(o, 32)) w2 := mload(add(o, 64))
        }
    }
}

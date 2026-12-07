// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// EIP-2537 BLS12-381 (0x0b-0x11) and EIP-7951 P256VERIFY (0x100).
contract NewPrecompiles {
    function g1add(bytes calldata d) external view returns (bool ok, bytes memory r) { (ok, r) = address(0x0b).staticcall(d); }
    function g1msm(bytes calldata d) external view returns (bool ok, bytes memory r) { (ok, r) = address(0x0c).staticcall(d); }
    function g2add(bytes calldata d) external view returns (bool ok, bytes memory r) { (ok, r) = address(0x0d).staticcall(d); }
    function g2msm(bytes calldata d) external view returns (bool ok, bytes memory r) { (ok, r) = address(0x0e).staticcall(d); }
    function pairing(bytes calldata d) external view returns (bool ok, bytes memory r) { (ok, r) = address(0x0f).staticcall(d); }
    function mapG1(bytes calldata d) external view returns (bool ok, bytes memory r) { (ok, r) = address(0x10).staticcall(d); }
    function mapG2(bytes calldata d) external view returns (bool ok, bytes memory r) { (ok, r) = address(0x11).staticcall(d); }
    function p256(bytes calldata d) external view returns (bool ok, bytes memory r) { (ok, r) = address(0x100).staticcall(d); }
    function yulPairing(bytes memory d) external view returns (bool ok, uint256 r) {
        assembly {
            mstore(0, 7)
            ok := staticcall(gas(), 0x0f, add(d, 32), mload(d), 0, 32)
            r := mload(0)
        }
    }
}

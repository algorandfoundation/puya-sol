// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

// puyasolRegression — NOT an o.g. semantic test.
// `this.f(memory args)` into a function whose Yul reads its calldata
// parameters must see a frame built from those arguments, not the
// transaction body (the SP1 verifier gateway shape), in both ABI profiles.
interface IV { function verifyProof(bytes32 k, bytes calldata pv, bytes calldata pb) external view returns (uint256, uint256, uint256); }

contract VerifierShape {
    function verifyProof(bytes32 k, bytes calldata pv, bytes calldata pb) external view returns (uint256, uint256, uint256) {
        uint256[2] memory inputs;
        inputs[0] = uint256(k);
        inputs[1] = uint256(sha256(pv)) & ((1 << 253) - 1);
        uint256[8] memory proof = abi.decode(pb[4:], (uint256[8]));
        return this.Verify(proof, inputs);
    }
    function Verify(uint256[8] calldata proof, uint256[2] calldata input) public pure returns (uint256 s0, uint256 s1, uint256 p0) {
        assembly {
            s0 := calldataload(input)
            s1 := calldataload(add(input, 0x20))
            p0 := calldataload(proof)
        }
    }
}

contract Forwarder {
    function forward(address v, bytes32 k, bytes calldata pv, bytes calldata pb) external view returns (uint256, uint256, uint256) {
        return IV(v).verifyProof(k, pv, pb);
    }
}

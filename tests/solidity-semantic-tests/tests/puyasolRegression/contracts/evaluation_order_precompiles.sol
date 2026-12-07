// SPDX-License-Identifier: MIT
pragma solidity ^0.8.26;

error At(uint256 position);

/// The four operands of `ecrecover`, and the `gas` option and data operands of a `staticcall` to a precompile.
/// HASH, R and S with v = 27 are SIGNER's signature; with v = 28 they recover OTHER, so a parity read before or after
/// the operand that changes it shows in the recovered address (`signer` gives 1 for SIGNER, 2 for OTHER).
/// `step` appends its digit to `trace`. Every function sets the state it reads.
/// Expected values: solc 0.8.38 on py-evm, one per pipeline (test_evaluation_order.py).
contract EvaluationOrderPrecompiles {
    bytes32 constant HASH = 0x5cef6c400b925cd3e49bc3ee9dfc6e2719bc4a34ec98bdf2a42c9d51a4b5cb22;
    bytes32 constant R = 0x989f5c8558128e6221125ed0fd0942ff2e274a58d33ed3a0d3650e0e3e813244;
    bytes32 constant S = 0x3a607640a86df82233a406a98547312b6810d3c27d90d6d59e1ba720d8156799;
    address constant SIGNER = 0x38fA4E80B2f4Bd0ACeBd69FEb8DF586c84E96314;
    address constant OTHER = 0xd35b478643C93cFd7B10a076786D0FA2bDEC39AF;

    uint256 total;
    uint256 zero;
    uint256 trace;
    uint8 small;
    bytes32[2] hashes;

    function step(uint256 digit) internal returns (uint256) { trace = trace * 10 + digit; return digit; }
    function hash(uint256 digit) internal returns (bytes32) { step(digit); return HASH; }
    function parity(uint256 digit) internal returns (uint8) { step(digit); return 27; }
    function r(uint256 digit) internal returns (bytes32) { step(digit); return R; }
    function s(uint256 digit) internal returns (bytes32) { step(digit); return S; }
    function burnHash() internal returns (bytes32) { total -= 1; return HASH; }
    function burnR() internal returns (bytes32) { total -= 1; return R; }
    function bumpR() internal returns (bytes32) { small -= 1; return R; }
    function fail(uint256 position) internal pure returns (uint256) { revert At(position); }
    function failHash(uint256 position) internal pure returns (bytes32) { revert At(position); }
    function failParity(uint256 position) internal pure returns (uint8) { revert At(position); }
    function failWord(uint256 position) internal pure returns (bytes32) { revert At(position); }
    function signer(address recovered) internal pure returns (uint256) {
        return recovered == SIGNER ? 1 : recovered == OTHER ? 2 : 0;
    }

    function ecrecover_arguments() external returns (uint256, uint256) {
        trace = 0;
        uint256 recovered = signer(ecrecover(hash(1), parity(2), r(3), s(4)));
        return (recovered, trace);
    }
    function ecrecover_call_read() external returns (uint256) {
        total = 28;
        return signer(ecrecover(burnHash(), uint8(total), R, S));
    }
    function ecrecover_read_call() external returns (uint256) {
        total = 28;
        return signer(ecrecover(HASH, uint8(total), burnR(), S));
    }
    function ecrecover_sub_call() external returns (uint256) {
        total = 29;
        return signer(ecrecover(HASH, uint8(total - 1), burnR(), S));
    }
    function ecrecover_narrow_call() external returns (uint256) {
        small = 28;
        return signer(ecrecover(HASH, small + 0, bumpR(), S));
    }
    function ecrecover_index_call() external returns (uint256) {
        total = 1;
        hashes[0] = HASH;
        hashes[1] = keccak256("another message");
        return signer(ecrecover(hashes[total], 27, burnR(), S));
    }
    function ecrecover_fail_fail() external pure returns (uint256) {
        return signer(ecrecover(failHash(1), failParity(2), failWord(3), failWord(4)));
    }
    function ecrecover_fail_div() external returns (uint256) {
        total = 10;
        return signer(ecrecover(failHash(1), uint8(total / zero), R, S));
    }
    function ecrecover_div_fail() external returns (uint256) {
        total = 10;
        return signer(ecrecover(HASH, uint8(total / zero), failWord(3), S));
    }
    function ecrecover_last_fail_fail() external returns (uint256) {
        trace = 0;
        return signer(ecrecover(hash(1), parity(2), failWord(3), failWord(4)));
    }

    function precompile_gas_arguments() external returns (uint256) {
        trace = 0;
        (bool ok, bytes memory out) =
            address(1).staticcall{gas: 100000 + step(1)}(abi.encode(hash(2), parity(3), r(4), s(5)));
        require(ok);
        return signer(abi.decode(out, (address))) * 100000 + trace;
    }
    function precompile_sha256_arguments() external returns (bytes32, uint256) {
        trace = 0;
        (bool ok, bytes memory out) = address(2).staticcall(abi.encodePacked(step(1), step(2), step(3)));
        require(ok);
        return (abi.decode(out, (bytes32)), trace);
    }
    function precompile_fail_fail() external returns (uint256) {
        (bool ok, bytes memory out) =
            address(1).staticcall{gas: fail(1)}(abi.encode(failHash(2), parity(3), R, S));
        require(ok);
        return signer(abi.decode(out, (address)));
    }
}

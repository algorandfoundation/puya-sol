// SPDX-License-Identifier: MIT
pragma solidity ^0.8.0;

/// Inline arrays of value-typed members of a storage struct that holds a mapping, returned from external
/// functions (Verity's VerityEvent.getDisputeData). The memory-representation pass took the struct itself for
/// the array's source and asked solc for its ABI encoding, which asserts on a mapping member
/// ("Internal compiler error: Solidity assertion failed").
contract MappingStructValueArrays {
    struct Dispute {
        uint amount;
        uint timeout;
        uint round;
        uint multiplier;
        mapping(uint => bool) seen;
        uint expiresAt;
        uint[] history;
    }
    Dispute dispute;

    struct Pair {
        uint a;
        uint b;
    }

    function open(uint amount, uint timeout, uint round, uint multiplier, uint expiresAt) external {
        dispute.amount = amount;
        dispute.timeout = timeout;
        dispute.round = round;
        dispute.multiplier = multiplier;
        dispute.expiresAt = expiresAt;
        dispute.seen[round] = true;
        dispute.history.push(amount);
    }

    function getDisputeData() external view returns (uint[4] memory, uint) {
        return ([dispute.amount, dispute.timeout, dispute.multiplier, dispute.round], dispute.expiresAt);
    }

    function amounts() external view returns (uint[2] memory) {
        return [dispute.amount, dispute.history[0]];
    }

    function named() external view returns (uint[2] memory pair) {
        pair = [dispute.round, dispute.multiplier];
    }

    function seen(uint round) external view returns (bool) {
        return dispute.seen[round];
    }

    /// The elements are copies: writes to the array and to the struct stay apart.
    function copies() external pure returns (uint[2] memory values, uint a, uint b) {
        Pair memory p = Pair(1, 2);
        values = [p.a, p.b];
        p.a = 9;
        values[1] = 7;
        return (values, p.a, p.b);
    }
}
